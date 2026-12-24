/*
 * parse_args.c -- CLI argument parsing for tr4mpass.
 *
 * Owns the getopt_long loop for top-level flags.  Bypass-pipeline
 * flags (--ramdisk, --ssh-host, ...) are handled separately by
 * cli_parse_bypass_flags() in cli_flags.c.
 */

#include "cli/parse_args.h"
#include "cli/cli_flags.h"
#include "util/log.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <getopt.h>

#include "tr4mpass.h"

static void print_usage(const char *prog)
{
    printf("Usage: %s [OPTIONS]\n"
           "       %s doctor [-v]      Run environment preflight diagnostics and exit\n\n"
           "Options:\n"
           "  -v, --verbose          Enable debug logging + env summary\n"
           "  -n, --dry-run          Show what would run, do not execute\n"
           "  -d, --detect-only      Detect device and exit\n"
           "      --activate-only    Online activation via Albert (normal mode)\n"
           "      --probe-albert     Dump IngestBody fields + drmHandshake only\n"
           "  -a, --force-path-a     Force Path A (checkm8, A5-A11)\n"
           "  -b, --force-path-b     Force Path B (A12+ session activation, iOS 12-26.1)\n"
           "  -c, --force-path-c     Force Path C (usbliter8, A12/A13, RP2350 required)\n"
           "      --cpid <hex>       Override CPID (e.g. --cpid 0x8960)\n"
           "      --ecid <hex>       Override ECID (e.g. --ecid 0x1F70CB1331C)\n"
           "  -h, --help             Show this help message\n\n",
           prog, prog);
    cli_flags_print_help();
}

int parse_args(int argc, char *argv[], cli_opts_t *opts)
{
    enum {
        OPT_CPID          = 256,
        OPT_ECID          = 257,
        OPT_ACTIVATE_ONLY = 258,
        OPT_PROBE_ALBERT  = 259,
    };

    static const struct option longopts[] = {
        { "verbose",        no_argument,       NULL, 'v' },
        { "dry-run",        no_argument,       NULL, 'n' },
        { "detect-only",    no_argument,       NULL, 'd' },
        { "activate-only",  no_argument,       NULL, OPT_ACTIVATE_ONLY },
        { "probe-albert",   no_argument,       NULL, OPT_PROBE_ALBERT  },
        { "force-path-a",   no_argument,       NULL, 'a' },
        { "force-path-b",   no_argument,       NULL, 'b' },
        { "force-path-c",   no_argument,       NULL, 'c' },
        { "cpid",           required_argument, NULL, OPT_CPID },
        { "ecid",           required_argument, NULL, OPT_ECID },
        { "help",           no_argument,       NULL, 'h' },
        { NULL, 0, NULL, 0 }
    };

    memset(opts, 0, sizeof(*opts));

    /*
     * Silence getopt's own errno print for unknown flags -- the
     * bypass-pipeline long options (handled later by
     * cli_parse_bypass_flags) show up here as '?' and should not
     * abort the program.
     */
    opterr = 0;

    int c;
    while ((c = getopt_long(argc, argv, "vndabch", longopts, NULL)) != -1) {
        switch (c) {
        case 'v': opts->verbose        = 1; break;
        case 'n': opts->dry_run        = 1; break;
        case 'd': opts->detect_only    = 1; break;
        case OPT_ACTIVATE_ONLY:
                  opts->activate_only  = 1; break;
        case OPT_PROBE_ALBERT:
                  opts->probe_albert   = 1; break;
        case 'a': opts->force_path_a   = 1; break;
        case 'b': opts->force_path_b   = 1; break;
        case 'c': opts->force_path_c   = 1; break;
        case OPT_CPID: {
            char *end = NULL;
            unsigned long val = strtoul(optarg, &end, 16);
            if (end == optarg || (end && *end != '\0')) {
                log_error("[cli] --cpid: invalid hex value '%s'. "
                          "Expected format: 0x8960", optarg);
                return -1;
            }
            opts->cpid_override     = (uint32_t)val;
            opts->has_cpid_override = 1;
            break;
        }
        case OPT_ECID: {
            char *end = NULL;
            unsigned long long val = strtoull(optarg, &end, 16);
            if (end == optarg || (end && *end != '\0')) {
                log_error("[cli] --ecid: invalid hex value '%s'. "
                          "Expected format: 0x1F70CB1331C", optarg);
                return -1;
            }
            opts->ecid_override     = (uint64_t)val;
            opts->has_ecid_override = 1;
            break;
        }
        case 'h': print_usage(argv[0]); return 1;
        case '?': /* unknown flag -- defer to cli_parse_bypass_flags */
            break;
        default:  print_usage(argv[0]); return -1;
        }
    }

    if ((opts->force_path_a + opts->force_path_b + opts->force_path_c) > 1) {
        log_error("Cannot force multiple bypass paths simultaneously");
        return -1;
    }

    return 0;
}
