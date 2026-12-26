/* wsl_compat.c -- WSL/usbipd compatibility helpers
 *
 * Extracted from checkm8.c (N7) so the usbipd reattach logic can be
 * reused by any module that needs to cycle the DFU USB device on WSL.
 */

#include <stdlib.h>
#include <unistd.h>

#include "util/wsl_compat.h"
#include "util/log.h"

/*
 * Force usbipd to detach and immediately reattach the Apple DFU device.
 * This clears stale kernel URBs and claimed interfaces that remain when
 * a previous libusb process was killed without releasing the handle --
 * a common occurrence on usbipd-win where the vhci_hcd virtual bus
 * does not auto-clear on process death the way native usbfs does.
 *
 * No-op on non-WSL Linux and on any system where powershell.exe is
 * not available in PATH.
 */
void usbipd_force_reattach(void)
{
    int ret;

    if (!getenv("WSL_DISTRO_NAME"))
        return;

    log_info("usbipd: forcing reattach to clear stale USB state...");
    /*
     * Run entirely on the Windows side via powershell.exe.
     * Errors are silenced -- if usbipd isn't installed or the device
     * isn't bound, the subsequent usb_dfu_find will fail gracefully.
     */
    /*
     * Resolve usbipd.exe -- PATH may not contain the install dir when
     * PowerShell runs with -NoProfile, so fall back to the default
     * install location under %ProgramFiles%.
     */
    ret = system("powershell.exe -NoProfile -NonInteractive -Command "
                 "'$u = if (Get-Command usbipd -EA 0) {\"usbipd\"} "
                 "else {\"$env:ProgramFiles\\usbipd-win\\usbipd.exe\"}; "
                 "try { & $u detach --hardware-id " APPLE_DFU_VIDPID
                 " 2>$null } catch {}; "
                 "Start-Sleep -Milliseconds 1500; "
                 "try { & $u attach --hardware-id " APPLE_DFU_VIDPID
                 " --wsl 2>$null } catch {}' "
                 ">/dev/null 2>&1");
    if (ret == -1) {
        log_warn("usbipd: system() fork failed. If on WSL, verify "
                 "powershell.exe is in PATH. Try: which powershell.exe");
    }
    sleep(2); /* wait for vhci_hcd to re-enumerate the virtual device */
}
