/* main.c -- tr4mpass entry point and orchestration. */

#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>

#include "tr4mpass.h"
#include "device/device.h"
#include "device/usb_dfu.h"
#include "device/chip_db.h"
#include "bypass/bypass.h"
#include "bypass/path_a.h"
#include "bypass/path_b.h"
#include "util/log.h"
#include "util/env_config.h"
#include "util/errors.h"
#include "cli/cli_flags.h"
#include "cli/parse_args.h"
#include "cli/subcommands.h"
#include "cli/doctor.h"

static void print_banner(void)
{
    printf("========================================\n"
           "  tr4mpass v%s\n"
           "  Activation lock bypass research tool\n"
           "========================================\n\n", TR4MPASS_VERSION);
}

static int detect_device(device_info_t *dev, const cli_opts_t *opts)
{
    libusb_device_handle *usb_handle = NULL;
    uint8_t iserial = 0;
    memset(dev, 0, sizeof(*dev));

    if (usb_dfu_find(&usb_handle, &iserial) == 0) {
        log_info("Device found in DFU mode (iSerial index: %u)",
                 (unsigned)iserial);
        uint32_t cpid = 0;
        uint64_t ecid = 0;
        char serial[DFU_SERIAL_MAX] = {0};
        int have_manual_ids = opts &&
                              (opts->has_cpid_override || opts->has_ecid_override);
        if (!have_manual_ids) {
            if (usb_dfu_read_info(usb_handle, iserial, &cpid, &ecid,
                                  serial, sizeof(serial)) < 0)
                log_warn("[device] Could not read your phone's identity. "
                         "If this keeps happening, you can provide it manually with --cpid and --ecid");
        } else {
            log_info("Skipping DFU serial probe because manual IDs were supplied");
        }
        dev->cpid          = cpid;
        dev->ecid          = ecid;
        dev->is_dfu_mode   = 1;
        dev->usb           = usb_handle;
        dev->iserial_index = iserial;
        snprintf(dev->serial, sizeof(dev->serial), "%s", serial);
        return 0;
    }

    /* DIAG: improved device-not-found message (P4, P5) */
    log_info("No DFU device found, trying normal mode...");
    if (device_detect(dev) < 0) {
        log_error("[device] No phone was found.\n"
                  "  Step 1: Make sure you are using a data cable (not a charging-only cable).\n"
                  "  Step 2: Put your phone in DFU mode (the screen should be completely black, no Apple logo).\n"
                  "  Step 3: Try a different USB port. Avoid USB hubs.");
#ifdef __linux__
        log_error("[device] On Linux: try running with sudo, or set up USB permissions "
                  "(see the included 99-apple-dfu.rules file).\n"
                  "[device]   On WSL (Windows Subsystem for Linux): share your phone's USB using the USB sharing tool.");
#endif
        return -1;
    }
    if (device_query_info(dev) < 0)
        log_warn("[device] Could not read all phone details, but enough to continue");
    return 0;
}

static void enrich_chip_info(device_info_t *dev)
{
    if (dev->cpid == 0) {
        log_warn("[device] Could not identify your phone's chip. "
                 "You can set it manually with --cpid");
        return;
    }
    const chip_info_t *chip = chip_db_lookup(dev->cpid);
    if (!chip) {
        log_warn("[device] Your phone's chip (ID: 0x%04X) is not recognized. "
                 "This phone may not be supported", dev->cpid);
        snprintf(dev->chip_name, sizeof(dev->chip_name), "Unknown");
        dev->checkm8_vulnerable = 0;
        return;
    }
    snprintf(dev->chip_name, sizeof(dev->chip_name), "%s", chip->name);
    dev->checkm8_vulnerable = chip->checkm8_vulnerable;
    log_debug("Chip: %s (CPID 0x%04X) -- checkm8 %s",
              chip->name, chip->cpid,
              chip->checkm8_vulnerable ? "vulnerable" : "not vulnerable");
}

static void register_modules(void)
{
    if (bypass_register(&path_a_module) < 0)
        log_warn("[bypass] Failed to register Path A module");
    if (bypass_register(&path_b_module) < 0)
        log_warn("[bypass] Failed to register Path B module");
    log_debug("Registered %d bypass module(s)", bypass_count());
}

/* DIAG: improved unsupported-device diagnostics (P3) */
static void print_module_diagnostics(const device_info_t *dev)
{
    log_error("[device] This phone is not compatible with any available bypass method");
    log_error("[device]   CPID=0x%04X Chip=%s DFU=%s checkm8=%s",
              dev->cpid,
              dev->chip_name[0] ? dev->chip_name : "(unknown)",
              dev->is_dfu_mode ? "YES" : "NO",
              dev->checkm8_vulnerable ? "YES" : "NO");

    if (!dev->is_dfu_mode) {
        log_error("[device] Your phone needs to be in DFU mode (black screen, no logo) for this to work.\n"
                  "[device]   See the DFU instructions above, or search online for 'enter DFU mode' + your iPhone model.");
    } else if (!dev->checkm8_vulnerable && dev->cpid != 0) {
        /* A12+ detected but Path B probe rejected it */
        log_error("[device] This iPhone uses an %s chip (A12+). Path B supports A12+ on iOS 12 through 26.1.\n"
                  "[device]   iOS 26.2+ removed the factory activation commands Path B uses.\n"
                  "[device]   Your device was detected as: %s (chip ID: 0x%04X)",
                  dev->chip_name[0] ? dev->chip_name : "unknown chip",
                  dev->chip_name[0] ? dev->chip_name : "unknown chip",
                  dev->cpid);
    } else if (dev->cpid == 0) {
        log_error("[device] Could not read your phone's chip ID.\n"
                  "[device]   Try reconnecting the USB cable and re-entering DFU mode (black screen, no logo).");
    } else if (dev->chip_name[0] == '\0' ||
               strcmp(dev->chip_name, "Unknown") == 0) {
        log_error("[device] Your phone's chip (ID: 0x%04X) is not recognized by this tool.\n"
                  "[device]   This phone model may not be supported yet. Please report your device model.", dev->cpid);
    }
}

static const bypass_module_t *select_module(device_info_t *dev,
                                            const cli_opts_t *opts)
{
    if (opts->force_path_a) { log_info("Path A forced"); return &path_a_module; }
    if (opts->force_path_b) { log_info("Path B forced"); return &path_b_module; }
    const bypass_module_t *mod = bypass_select(dev);
    if (!mod) { print_module_diagnostics(dev); return NULL; }
    log_info("Auto-selected module: %s", mod->name);
    return mod;
}

static void cleanup(device_info_t *dev)
{
    if (dev->usb) {
        usb_dfu_close(dev->usb);
        dev->usb = NULL;
    }
    device_free(dev);
    usb_dfu_cleanup();
}

int main(int argc, char *argv[])
{
    cli_opts_t opts;
    device_info_t dev;
    int ret;

    /*
     * `tr4mpass doctor` is a standalone preflight report -- it needs
     * no USB init, no device detect, and no getopt parsing of the
     * normal bypass-pipeline flags. Dispatch to it before anything
     * else in main() runs.
     */
    if (argc >= 2 && strcmp(argv[1], "doctor") == 0) {
        int doctor_verbose = 0;
        for (int i = 2; i < argc; i++) {
            if (strcmp(argv[i], "-v") == 0 || strcmp(argv[i], "--verbose") == 0)
                doctor_verbose = 1;
        }
        return doctor_run(doctor_verbose);
    }

    print_banner();

    /*
     * Apply bypass-pipeline CLI overrides first so argv is still
     * pristine (main.c's getopt_long below will permute argv).
     */
    if (cli_parse_bypass_flags(argc, argv) != 0) {
        log_error("[cli] Could not understand the command-line options. Run with --help to see available options");
        return 1;
    }

    ret = parse_args(argc, argv, &opts);
    if (ret != 0)
        return (ret > 0) ? 0 : 1;
    if (opts.verbose) {
        log_set_level(LOG_DEBUG);
        env_print_tr4mpass_summary();
    }

    if (usb_dfu_init() < 0) {
        log_error("[usb] Could not connect to USB.\n"
                  "[usb]   Make sure the USB software is installed. On Linux: sudo apt install libusb-1.0-0-dev");
        return 1;
    }
    if (detect_device(&dev, &opts) < 0) {
        usb_dfu_cleanup();
        return 1;
    }

    /*
     * Apply CLI overrides for CPID/ECID.  This runs after
     * usb_dfu_read_info() has probed every descriptor index it knows;
     * gating on `dev.<field> == 0` means overrides only fire when the
     * device did not surface the value itself.
     */
    int cpid_from_override = 0;
    int ecid_from_override = 0;
    if (opts.has_cpid_override) {
        if (dev.cpid == 0) {
            dev.cpid = opts.cpid_override;
            log_info("CPID overridden: 0x%04X (from --cpid)", dev.cpid);
            cpid_from_override = 1;
        } else {
            log_info("CPID already detected (0x%04X), ignoring --cpid override",
                     dev.cpid);
        }
    }
    if (opts.has_ecid_override) {
        if (dev.ecid == 0) {
            dev.ecid = opts.ecid_override;
            log_info("ECID overridden: 0x%llX (from --ecid)",
                     (unsigned long long)dev.ecid);
            ecid_from_override = 1;
        } else {
            log_info("ECID already detected (0x%llX), ignoring --ecid override",
                     (unsigned long long)dev.ecid);
        }
    }
    if (cpid_from_override || ecid_from_override)
        log_info("[device] using --cpid=0x%04X --ecid=0x%llX manual override",
                 dev.cpid, (unsigned long long)dev.ecid);

    enrich_chip_info(&dev);
    device_print_info(&dev);

    if (opts.detect_only) {
        log_info("Detect-only mode, exiting");
        cleanup(&dev);
        return 0;
    }

    if (opts.probe_albert) {
        int prc = subcmd_probe_albert(&dev);
        cleanup(&dev);
        return prc;
    }

    if (opts.activate_only) {
        int arc = subcmd_activate_only(&dev);
        cleanup(&dev);
        return arc;
    }

    register_modules();
    bypass_list();

    const bypass_module_t *mod = select_module(&dev, &opts);
    if (!mod) { cleanup(&dev); return 1; }

    if (opts.dry_run) {
        printf("[dry-run] Would execute: %s\n", mod->name);
        printf("[dry-run] Description:   %s\n", mod->description);
        cleanup(&dev);
        return 0;
    }

    log_info("Executing module: %s", mod->name);
    ret = bypass_execute(mod, &dev);
    if (ret == 0)
        printf("\n[+] Done! The bypass completed successfully.\n");
    else
        printf("\n[-] The bypass did not complete (error code: %d). Try again, or check your USB connection.\n", ret);

    cleanup(&dev);
    return (ret == 0) ? 0 : 1;
}
