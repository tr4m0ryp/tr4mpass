/*
 * session_internal.h -- Shared internals for session_online / session_probe.
 *
 * Not part of the public API; consumed only by activation module sources
 * that need the HTTP transport layer (resp_buf + session_http_post).
 */

#ifndef TR4MPASS_SESSION_INTERNAL_H
#define TR4MPASS_SESSION_INTERNAL_H

#include <stddef.h>
#include <stdint.h>

#define DRM_HANDSHAKE_URL  "https://albert.apple.com/deviceservices/drmHandshake"
#define DEVICE_ACTIV_URL   "https://albert.apple.com/deviceservices/deviceActivation"

struct resp_buf {
    uint8_t *data;
    size_t   len;
};

/*
 * session_http_post -- POST body to url with given content_type.
 * Writes the response into *out (caller owns out->data).
 * Returns 0 on HTTP 200, -1 on any error.
 */
int session_http_post(const char *url,
                      const char *body, size_t body_len,
                      const char *content_type,
                      struct resp_buf *out);

#endif /* TR4MPASS_SESSION_INTERNAL_H */
