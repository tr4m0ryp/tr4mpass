/* session_online.c -- Online activation stages 2 and 4 via Albert server. */

#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <curl/curl.h>
#include "compat/plist_compat.h"

#include "activation/session.h"
#include "activation/session_internal.h"
#include "device/device.h"
#include "util/log.h"

#define LOG_TAG "[session_online]"

#define ACTIVATION_UA        "iOS Device Activator (MobileActivation-592.103.2)"
#define HTTP_TIMEOUT_SECS    30L

/* Buffer sizes for HTTP transport */
#define HTTP_HEADER_BUF_SIZE  256   /* Content-Type header buffer */
#define HTTP_ERROR_BODY_MAX   512   /* truncation limit for error body logs */

/** CURL write callback: appends received data to a resp_buf. */
static size_t write_cb(void *ptr, size_t size, size_t nmemb, void *ud)
{
    struct resp_buf *b = ud;
    size_t add = size * nmemb;
    uint8_t *tmp = realloc(b->data, b->len + add + 1);
    if (!tmp) {
        free(b->data);
        b->data = NULL;
        b->len  = 0;
        return 0;
    }
    b->data = tmp;
    memcpy(b->data + b->len, ptr, add);
    b->len += add;
    b->data[b->len] = '\0';
    return add;
}

/**
 * session_http_post -- POST body to url with given content_type.
 * Writes the full HTTP response body into *out (caller owns out->data).
 * Returns 0 on HTTP 200, -1 on any curl or HTTP error.
 */
int session_http_post(const char *url,
                      const char *body, size_t body_len,
                      const char *content_type,
                      struct resp_buf *out)
{
    CURL *curl = curl_easy_init();
    if (!curl) return -1;

    struct curl_slist *headers = NULL;
    char ct[HTTP_HEADER_BUF_SIZE];
    snprintf(ct, sizeof(ct), "Content-Type: %s", content_type);
    headers = curl_slist_append(headers, ct);
    headers = curl_slist_append(headers, "Accept: application/xml");

    curl_easy_setopt(curl, CURLOPT_URL,           url);
    curl_easy_setopt(curl, CURLOPT_POST,           1L);
    curl_easy_setopt(curl, CURLOPT_POSTFIELDS,     body);
    curl_easy_setopt(curl, CURLOPT_POSTFIELDSIZE,  (long)body_len);
    curl_easy_setopt(curl, CURLOPT_HTTPHEADER,     headers);
    curl_easy_setopt(curl, CURLOPT_USERAGENT,      ACTIVATION_UA);
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION,  write_cb);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA,      out);
    curl_easy_setopt(curl, CURLOPT_TIMEOUT,        HTTP_TIMEOUT_SECS);
    curl_easy_setopt(curl, CURLOPT_SSL_VERIFYPEER, 1L);

    CURLcode rc = curl_easy_perform(curl);

    long http_code = 0;
    curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &http_code);
    curl_slist_free_all(headers);
    curl_easy_cleanup(curl);

    if (rc != CURLE_OK) {
        log_error(LOG_TAG " Network request to activation server failed: %s. "
                  "Check internet connection. Note: connecting to Apple "
                  "servers may trigger re-lock on bypassed devices.",
                  curl_easy_strerror(rc));
        return -1;
    }
    if (http_code != 200) {
        log_error(LOG_TAG " HTTP %ld from %s", http_code, url);
        if (out->data && out->len > 0)
            log_debug(LOG_TAG " Error body: %.*s",
                      (int)(out->len < HTTP_ERROR_BODY_MAX
                            ? out->len : HTTP_ERROR_BODY_MAX),
                      out->data);
        return -1;
    }
    return 0;
}

int session_drm_handshake_online(device_info_t *dev, plist_t session_info,
                                 plist_t *handshake_response)
{
    char    *xml     = NULL;
    uint32_t xml_len = 0;
    struct resp_buf resp = {NULL, 0};

    (void)dev;

    if (!session_info || !handshake_response) {
        log_error(LOG_TAG " NULL args to drm_handshake_online");
        return -1;
    }
    *handshake_response = NULL;

    /* Albert expects the full session_info XML plist (with CollectionBlob
     * base64-encoded inside it), not just the decoded CollectionBlob bytes.
     * go-ios sends ~44 KB = the ~33 KB CollectionBlob data base64-encoded
     * (~44 KB) plus the surrounding XML plist structure. */
    plist_to_xml(session_info, &xml, &xml_len);
    if (!xml || xml_len == 0) {
        log_error(LOG_TAG " Failed to serialize session_info to XML");
        return -1;
    }

    log_info(LOG_TAG " POST %u bytes -> drmHandshake...", xml_len);

    if (session_http_post(DRM_HANDSHAKE_URL, xml, (size_t)xml_len,
                  "application/x-apple-plist", &resp) != 0) {
        free(xml);
        free(resp.data);
        return -1;
    }
    free(xml);

    log_info(LOG_TAG " Got %zu bytes from drmHandshake", resp.len);

    tp_plist_from_memory((const char *)resp.data, (uint32_t)resp.len,
                      handshake_response, NULL);
    free(resp.data);

    if (!*handshake_response) {
        log_error(LOG_TAG " Failed to parse drmHandshake response");
        return -1;
    }

    log_info(LOG_TAG " drmHandshake OK (online)");
    return 0;
}

int session_device_activation_online(device_info_t *dev,
                                     plist_t activation_info,
                                     plist_t *activation_record)
{
    char    *xml     = NULL;
    uint32_t xml_len = 0;
    char    *encoded = NULL;
    char    *body    = NULL;
    size_t   body_len;
    struct resp_buf resp = {NULL, 0};
    CURL    *curl_esc;

    (void)dev;

    if (!activation_info || !activation_record) {
        log_error(LOG_TAG " NULL args to device_activation_online");
        return -1;
    }
    *activation_record = NULL;

    plist_to_xml(activation_info, &xml, &xml_len);
    if (!xml || xml_len == 0) {
        log_error(LOG_TAG " Failed to serialize activation_info");
        return -1;
    }

    curl_esc = curl_easy_init();
    if (!curl_esc) { free(xml); return -1; }
    encoded = curl_easy_escape(curl_esc, xml, (int)xml_len);
    curl_easy_cleanup(curl_esc);
    free(xml);

    if (!encoded) {
        log_error(LOG_TAG " URL-encode of activation_info failed");
        return -1;
    }

    body_len = strlen("activation-info=") + strlen(encoded);
    body = malloc(body_len + 1);
    if (!body) { curl_free(encoded); return -1; }
    snprintf(body, body_len + 1, "activation-info=%s", encoded);
    curl_free(encoded);

    log_info(LOG_TAG " POST %zu bytes -> deviceActivation...", body_len);

    if (session_http_post(DEVICE_ACTIV_URL, body, body_len,
                  "application/x-www-form-urlencoded", &resp) != 0) {
        free(body);
        free(resp.data);
        return -1;
    }
    free(body);

    log_info(LOG_TAG " Got %zu bytes from deviceActivation", resp.len);

    tp_plist_from_memory((const char *)resp.data, (uint32_t)resp.len,
                      activation_record, NULL);
    free(resp.data);

    if (!*activation_record) {
        log_error(LOG_TAG " Failed to parse deviceActivation response");
        return -1;
    }

    log_info(LOG_TAG " deviceActivation OK (online)");
    return 0;
}
