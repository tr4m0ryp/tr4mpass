/*
 * path_a_ssh_helpers.c -- Thin libssh2 wrappers used by path_a_ssh.c.
 *
 * Encapsulates socket setup, handshake, password auth, command exec,
 * and SCP uploads.  ssh_sess_t is opaque to callers.
 */

#include "bypass/path_a_ssh_internal.h"
#include "util/log.h"

#define LOG_TAG "[path_a_ssh]"

#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>

#include <libssh2.h>

struct ssh_sess {
    int              sock;
    LIBSSH2_SESSION *session;
};

/* Reference-counted global init so multiple ssh_open calls are safe. */
static int g_ssh_init_refcount;

int
ssh_global_init(void)
{
    if (g_ssh_init_refcount == 0) {
        int rc = libssh2_init(0);
        if (rc != 0) {
            log_error(LOG_TAG " libssh2_init failed (rc=%d)", rc);
            return -1;
        }
    }
    g_ssh_init_refcount++;
    return 0;
}

void
ssh_global_exit(void)
{
    if (g_ssh_init_refcount <= 0)
        return;
    g_ssh_init_refcount--;
    if (g_ssh_init_refcount == 0)
        libssh2_exit();
}

static int
ssh_tcp_connect(const char *host, int port)
{
#ifdef TEST_MODE
    /* In-process libssh2 mock: no real sshd on the other end.  Hand
     * back a harmless fd the mock never touches. */
    int sock;
    (void)host; (void)port;
    sock = dup(0);
    return (sock >= 0) ? sock : 0;
#else
    struct sockaddr_in sa;
    int sock = socket(AF_INET, SOCK_STREAM, 0);
    if (sock < 0) {
        log_error(LOG_TAG " socket() failed: %s", strerror(errno));
        return -1;
    }
    memset(&sa, 0, sizeof(sa));
    sa.sin_family = AF_INET;
    sa.sin_port   = htons((uint16_t)port);
    if (inet_pton(AF_INET, host, &sa.sin_addr) != 1) {
        log_error(LOG_TAG " invalid host '%s'", host);
        close(sock);
        return -1;
    }
    if (connect(sock, (struct sockaddr *)&sa, sizeof(sa)) != 0) {
        log_error(LOG_TAG " connect(%s:%d) failed: %s. "
                  "Check: SSH enabled on device, port not blocked by "
                  "firewall, correct host/port.",
                  host, port, strerror(errno));
        close(sock);
        return -1;
    }
    return sock;
#endif
}

int
ssh_open(ssh_sess_t **sess_out, const char *host, int port,
         const char *user, const char *password)
{
    ssh_sess_t *s;

    if (!sess_out || !host || !user || !password) {
        log_error(LOG_TAG " ssh_open: NULL argument");
        return -1;
    }
    *sess_out = NULL;

    if (ssh_global_init() != 0)
        return -1;

    s = calloc(1, sizeof(*s));
    if (!s) {
        ssh_global_exit();
        return -1;
    }
    s->sock = -1;

    s->sock = ssh_tcp_connect(host, port);
    if (s->sock < 0)
        goto fail;

    s->session = libssh2_session_init();
    if (!s->session) {
        log_error(LOG_TAG " libssh2_session_init failed");
        goto fail;
    }

    libssh2_session_set_blocking(s->session, 1);

    if (libssh2_session_handshake(s->session, s->sock) != 0) {
        log_error(LOG_TAG " SSH handshake failed on %s:%d. "
                  "Check: SSH daemon running on device, port correct, "
                  "no firewall blocking.",
                  host, port);
        goto fail;
    }

    if (libssh2_userauth_password(s->session, user, password) != 0) {
        log_error(LOG_TAG " SSH auth failed for user '%s' on %s:%d. "
                  "Check: correct password (default: alpine), SSH enabled.",
                  user, host, port);
        goto fail;
    }

    *sess_out = s;
    return 0;

fail:
    if (s->session) {
        libssh2_session_disconnect(s->session, "open-fail");
        libssh2_session_free(s->session);
    }
    if (s->sock >= 0)
        close(s->sock);
    free(s);
    ssh_global_exit();
    return -1;
}

static int
ssh_drain(LIBSSH2_CHANNEL *ch, char *stdout_buf, size_t stdout_cap)
{
    size_t total = 0;

    if (stdout_buf && stdout_cap > 0) {
        char chunk[512];
        ssize_t n;
        while ((n = libssh2_channel_read(ch, chunk, sizeof(chunk))) > 0) {
            if (total + (size_t)n >= stdout_cap)
                n = (ssize_t)(stdout_cap - total - 1);
            if (n <= 0) break;
            memcpy(stdout_buf + total, chunk, (size_t)n);
            total += (size_t)n;
            if (total + 1 >= stdout_cap) break;
        }
        if (n < 0) return -1;
        stdout_buf[total] = '\0';
    } else {
        char drain[256];
        while (libssh2_channel_read(ch, drain, sizeof(drain)) > 0)
            ;
    }
    return 0;
}

int
ssh_exec(ssh_sess_t *sess, const char *cmd, int *exit_code_out,
         char *stdout_buf, size_t stdout_cap)
{
    LIBSSH2_CHANNEL *ch;

    if (!sess || !sess->session || !cmd) {
        log_error(LOG_TAG " ssh_exec: invalid arguments");
        return -1;
    }

    ch = libssh2_channel_open_session(sess->session);
    if (!ch) {
        log_error(LOG_TAG " channel_open_session failed");
        return -1;
    }
    if (libssh2_channel_exec(ch, cmd) != 0) {
        log_error(LOG_TAG " channel_exec failed for '%s'", cmd);
        libssh2_channel_free(ch);
        return -1;
    }

    if (ssh_drain(ch, stdout_buf, stdout_cap) != 0) {
        log_error(LOG_TAG " channel_read failed");
        libssh2_channel_close(ch);
        libssh2_channel_free(ch);
        return -1;
    }

    libssh2_channel_close(ch);
    if (exit_code_out)
        *exit_code_out = libssh2_channel_get_exit_status(ch);
    libssh2_channel_free(ch);
    return 0;
}

/* ssh_scp_upload and ssh_scp_stream moved to path_a_scp.c */

void *
ssh_get_session(ssh_sess_t *sess)
{
    if (!sess)
        return NULL;
    return (void *)sess->session;
}

void
ssh_close(ssh_sess_t *sess)
{
    if (!sess)
        return;
    if (sess->session) {
        libssh2_session_disconnect(sess->session, "goodbye");
        libssh2_session_free(sess->session);
    }
    if (sess->sock >= 0)
        close(sess->sock);
    free(sess);
    ssh_global_exit();
}
