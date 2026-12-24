/*
 * session_probe.c -- Albert server diagnostic probe (stage 2 only).
 *
 * Split from session_online.c (M4). Sends only the drmHandshake request
 * and dumps IngestBody fields for debugging -- does NOT proceed to
 * deviceActivation, which would trigger FMiP rejection on locked devices.
 */

#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <stdint.h>

#include "compat/plist_compat.h"
#include "activation/session.h"
#include "activation/session_internal.h"
#include "device/device.h"
#include "util/log.h"

#define LOG_TAG "[probe]"

/* Buffer size limits for the lightweight JSON key scanner */
#define JSON_KEY_MAX       128
#define JSON_VALUE_MAX     256
#define LONG_VALUE_THRESH   80   /* truncate opaque blobs longer than this */
#define HEX_DUMP_MAX        64   /* max bytes shown in raw hex dump */

/*
 * Print every key/value from the IngestBody JSON.  Uses a simple
 * key-scan rather than a full JSON parser to avoid adding a dependency.
 * Masks long opaque blobs to keep the output readable.
 */
static void dump_ingest_body(const char *json, size_t len)
{
    const char *p   = json;
    const char *end = json + len;

    printf("\n--- IngestBody fields (inside ECDSA signature) ---\n");

    while (p < end) {
        /* Find next "key": pattern */
        const char *ks = memchr(p, '"', (size_t)(end - p));
        if (!ks) break;
        ks++;
        const char *ke = memchr(ks, '"', (size_t)(end - ks));
        if (!ke) break;

        size_t klen = (size_t)(ke - ks);
        char key[JSON_KEY_MAX] = {0};
        if (klen < sizeof(key))
            memcpy(key, ks, klen);
        else
            memcpy(key, ks, sizeof(key) - 1);

        p = ke + 1;

        /* Skip whitespace and ':' */
        while (p < end && (*p == ' ' || *p == '\t' || *p == ':')) p++;
        if (p >= end) break;

        /* Extract value (string or number) */
        char val[JSON_VALUE_MAX] = {0};
        if (*p == '"') {
            /* String value */
            const char *vs = p + 1;
            const char *ve = memchr(vs, '"', (size_t)(end - vs));
            if (!ve) break;
            size_t vlen = (size_t)(ve - vs);
            if (vlen > LONG_VALUE_THRESH) {
                snprintf(val, sizeof(val), "[%zu bytes, first 16: %.16s...]",
                         vlen, vs);
            } else {
                if (vlen < sizeof(val))
                    memcpy(val, vs, vlen);
            }
            p = ve + 1;
        } else {
            /* Non-string: read until delimiter */
            const char *vs = p;
            while (p < end && *p != ',' && *p != '}' && *p != '\n') p++;
            size_t vlen = (size_t)(p - vs);
            if (vlen < sizeof(val))
                memcpy(val, vs, vlen);
        }

        printf("  %-30s : %s\n", key, val);
    }
    printf("---------------------------------------------------\n\n");
}

int session_probe_albert(device_info_t *dev, plist_t session_info)
{
    char    *xml     = NULL;
    uint32_t xml_len = 0;
    struct resp_buf resp = {NULL, 0};
    plist_t  hs_resp = NULL;

    (void)dev;

    if (!session_info) {
        log_error(LOG_TAG " NULL session_info");
        return -1;
    }

    /* ---- 1. Decode CollectionBlob and dump IngestBody ---- */
    {
        plist_t cb = plist_dict_get_item(session_info, "CollectionBlob");
        if (!cb) {
            log_error(LOG_TAG " No CollectionBlob in session_info");
            goto skip_ingest;
        }
        char    *cb_data = NULL;
        uint64_t cb_len  = 0;
        plist_get_data_val(cb, &cb_data, &cb_len);

        if (cb_data && cb_len > 0) {
            /* CollectionBlob bytes are themselves an XML plist */
            plist_t cb_plist = NULL;
            tp_plist_from_memory(cb_data, (uint32_t)cb_len, &cb_plist, NULL);

            if (cb_plist) {
                plist_t ib = plist_dict_get_item(cb_plist, "IngestBody");
                if (ib) {
                    plist_type t = plist_get_node_type(ib);
                    char     *ib_str = NULL;

                    if (t == PLIST_STRING) {
                        plist_get_string_val(ib, &ib_str);
                    } else if (t == PLIST_DATA) {
                        uint64_t ib_len = 0;
                        plist_get_data_val(ib, &ib_str, &ib_len);
                    }

                    if (ib_str) {
                        dump_ingest_body(ib_str, strlen(ib_str));
                        plist_mem_free(ib_str);
                    } else {
                        log_warn(LOG_TAG " IngestBody present but empty");
                    }
                } else {
                    log_warn(LOG_TAG " No IngestBody key in CollectionBlob plist");
                    /* Dump CollectionBlob top-level keys anyway */
                    plist_dict_iter it = NULL;
                    plist_dict_new_iter(cb_plist, &it);
                    char *k = NULL; plist_t v = NULL;
                    printf("\n--- CollectionBlob top-level keys ---\n");
                    while (1) {
                        plist_dict_next_item(cb_plist, it, &k, &v);
                        if (!k) break;
                        printf("  %s\n", k);
                        free(k); k = NULL;
                    }
                    free(it);
                    printf("--------------------------------------\n\n");
                }
                plist_free(cb_plist);
            } else {
                log_warn(LOG_TAG " CollectionBlob is not a plist (raw %llu bytes)",
                         (unsigned long long)cb_len);
                printf(LOG_TAG " First %d bytes of CollectionBlob: ", HEX_DUMP_MAX);
                for (uint64_t i = 0; i < cb_len && i < HEX_DUMP_MAX; i++)
                    printf("%02x", (unsigned char)cb_data[i]);
                printf("\n");
            }
        }
        free(cb_data);
    }

skip_ingest:

    /* ---- 2. Dump HRM size for reference ---- */
    {
        plist_t hrm = plist_dict_get_item(session_info, "HandshakeRequestMessage");
        if (hrm) {
            char    *hbuf = NULL;
            uint64_t hlen = 0;
            plist_get_data_val(hrm, &hbuf, &hlen);
            printf(LOG_TAG " HandshakeRequestMessage: %llu bytes\n",
                   (unsigned long long)hlen);
            plist_mem_free(hbuf);
        }
    }

    /* ---- 3. POST to drmHandshake (stage 2 only, no deviceActivation) ---- */
    printf(LOG_TAG " Sending session_info to Albert drmHandshake...\n");

    plist_to_xml(session_info, &xml, &xml_len);
    if (!xml || xml_len == 0) {
        log_error(LOG_TAG " Failed to serialize session_info");
        return -1;
    }
    printf(LOG_TAG " Payload size: %u bytes\n", xml_len);

    if (session_http_post(DRM_HANDSHAKE_URL, xml, (size_t)xml_len,
                          "application/x-apple-plist", &resp) != 0) {
        free(xml);
        free(resp.data);
        printf(LOG_TAG " drmHandshake: FAILED (HTTP error). "
               "Check internet connection. Note: connecting to Apple "
               "servers may trigger re-lock on bypassed devices.\n");
        return -1;
    }
    free(xml);

    printf(LOG_TAG " drmHandshake: HTTP 200 OK -- %zu bytes received\n",
           resp.len);

    /* Parse and dump top-level keys of the handshake response */
    tp_plist_from_memory((const char *)resp.data, (uint32_t)resp.len,
                      &hs_resp, NULL);
    free(resp.data);

    if (hs_resp) {
        printf(LOG_TAG " Handshake response top-level keys:\n");
        plist_dict_iter it = NULL;
        plist_dict_new_iter(hs_resp, &it);
        char *k = NULL; plist_t v = NULL;
        while (1) {
            plist_dict_next_item(hs_resp, it, &k, &v);
            if (!k) break;
            plist_type t = plist_get_node_type(v);
            const char *tname = (t == PLIST_DATA)   ? "data"   :
                                (t == PLIST_STRING) ? "string" :
                                (t == PLIST_DICT)   ? "dict"   :
                                (t == PLIST_ARRAY)  ? "array"  :
                                (t == PLIST_UINT)   ? "uint"   : "other";
            printf("  %-30s [%s]\n", k, tname);
            free(k); k = NULL;
        }
        free(it);
        plist_free(hs_resp);
    } else {
        printf(LOG_TAG " Could not parse handshake response as plist\n");
        printf("        (response may be binary -- first 32 bytes already logged)\n");
    }

    printf("\n" LOG_TAG " Stopped before deviceActivation "
           "(FMiP check is at that stage).\n");
    return 0;
}
