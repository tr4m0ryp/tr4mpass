/*
 * path_a_scp.c -- SCP file transfer helpers for Path A.
 *
 * Extracted from path_a_ssh_helpers.c to keep both files under the
 * 300-line cap.  Contains: ssh_scp_stream, ssh_scp_upload.
 * The ssh_sess_t struct definition is needed here; we include the
 * internal header that declares it and access via the accessor below.
 */

#include "bypass/path_a_ssh_internal.h"
#include "bypass/path_a_scp.h"
#include "util/log.h"

#define LOG_TAG "[path_a_ssh]"

#include <errno.h>
#include <fcntl.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>

#include <libssh2.h>

/*
 * ssh_scp_stream -- Stream a local fd into an open SCP channel.
 * Returns 0 on success, -1 on read or write failure.
 */
int
ssh_scp_stream(LIBSSH2_CHANNEL *ch, int fd)
{
    unsigned char buf[4096];
    for (;;) {
        ssize_t n = read(fd, buf, sizeof(buf));
        if (n < 0) {
            log_error(LOG_TAG " SCP read from local file failed: %s. "
                      "Check disk space and file permissions.",
                      strerror(errno));
            return -1;
        }
        if (n == 0)
            return 0;
        {
            unsigned char *p = buf;
            ssize_t left = n;
            while (left > 0) {
                ssize_t w = libssh2_channel_write(ch, (char *)p, (size_t)left);
                if (w < 0) {
                    log_error(LOG_TAG " SCP channel write failed (%zd). "
                              "Check: SSH connection alive, device not "
                              "disconnected, firewall not blocking port.",
                              w);
                    return -1;
                }
                p    += w;
                left -= w;
            }
        }
    }
}

int
ssh_scp_upload(ssh_sess_t *sess, const char *local_path,
               const char *remote_path, mode_t mode)
{
    LIBSSH2_CHANNEL *ch;
    struct stat st;
    int fd = -1;
    int ok = -1;
    LIBSSH2_SESSION *lsession;

    if (!sess || !local_path || !remote_path) {
        log_error(LOG_TAG " ssh_scp_upload: invalid arguments");
        return -1;
    }

    lsession = ssh_get_session(sess);
    if (!lsession) {
        log_error(LOG_TAG " SCP upload: no active SSH session. "
                  "Check: SSH enabled on device, correct port, no firewall.");
        return -1;
    }

    if (stat(local_path, &st) != 0 || !S_ISREG(st.st_mode)) {
        log_error(LOG_TAG " cannot stat regular file '%s'", local_path);
        return -1;
    }
    fd = open(local_path, O_RDONLY);
    if (fd < 0) {
        log_error(LOG_TAG " open('%s') failed: %s",
                  local_path, strerror(errno));
        return -1;
    }

    ch = libssh2_scp_send64(lsession, remote_path, (int)(mode & 0777),
                            (libssh2_int64_t)st.st_size, 0, 0);
    if (!ch) {
        log_error(LOG_TAG " SCP send to '%s' failed. Check: SSH enabled on "
                  "device, correct port, no firewall blocking connection.",
                  remote_path);
        close(fd);
        return -1;
    }

    ok = ssh_scp_stream(ch, fd);

    libssh2_channel_send_eof(ch);
    libssh2_channel_wait_eof(ch);
    libssh2_channel_wait_closed(ch);
    libssh2_channel_free(ch);
    close(fd);
    return ok;
}
