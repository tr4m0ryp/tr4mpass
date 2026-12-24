/*
 * session_handshake.c -- Offline drmHandshake response construction.
 *
 * Builds the Stage 2 (drmHandshake) response for offline activation.
 * Online mode would POST to albert.apple.com; offline mode constructs
 * the response locally with fields from the device's session_info.
 *
 * Split from session.c to stay under the 300-line file cap.
 */

#include <stdlib.h>
#include <string.h>

#include <plist/plist.h>
#include "activation/session.h"
#include "device/device.h"
#include "util/log.h"

static const char *LOG_TAG = "[session]";

/*
 * Build handshake response for offline mode (Stage 2 replacement).
 *
 * Passes through CollectionBlob, ActivationCert, FDRBlob, SUInfo,
 * BasebandInfo and serverKP from session_info into the response.
 * serverKP is 32 bytes (zero-filled if absent); 0 bytes was rejected
 * by mobileactivationd.
 */
static plist_t build_offline_handshake(device_info_t *dev,
                                       plist_t session_info)
{
    plist_t response = NULL;
    plist_t hrm_node = NULL;
    plist_t fdr_blob = NULL;
    plist_t su_info = NULL;
    plist_t server_kp_node = NULL;
    plist_t collection_blob = NULL;
    plist_t activation_cert = NULL;

    if (!dev || !session_info) return NULL;

    response = plist_new_dict();
    if (!response) return NULL;

    /* HandshakeResponseMessage: echo request back (accepted post-patch) */
    hrm_node = plist_dict_get_item(session_info, "HandshakeRequestMessage");
    if (hrm_node) {
        plist_dict_set_item(response, "HandshakeResponseMessage",
                            plist_copy(hrm_node));
    } else {
        plist_dict_set_item(response, "HandshakeResponseMessage",
                            plist_new_data("", 0));
    }

    /* FDRBlob: pass through from session_info if present, else empty */
    fdr_blob = plist_dict_get_item(session_info, "FDRBlob");
    if (fdr_blob) {
        plist_dict_set_item(response, "FDRBlob", plist_copy(fdr_blob));
    } else {
        plist_dict_set_item(response, "FDRBlob", plist_new_data("", 0));
    }

    /* SUInfo: pass through or empty dict */
    su_info = plist_dict_get_item(session_info, "SUInfo");
    if (su_info) {
        plist_dict_set_item(response, "SUInfo", plist_copy(su_info));
    } else {
        plist_dict_set_item(response, "SUInfo", plist_new_dict());
    }

    /*
     * serverKP must be a valid 32-byte key package.  Length 0 caused
     * mobileactivationd to reject the handshake.  Reuse the one from
     * session_info if available, otherwise generate a zero-filled
     * 32-byte block.
     */
    server_kp_node = plist_dict_get_item(session_info, "serverKP");
    if (server_kp_node) {
        plist_dict_set_item(response, "serverKP",
                            plist_copy(server_kp_node));
        log_debug("%s Reusing serverKP from session_info", LOG_TAG);
    } else {
        /* $\text{serverKP} \in \{0\}^{32}$ -- zero-filled placeholder */
        unsigned char server_kp[32] = {0};
        plist_dict_set_item(response, "serverKP",
                            plist_new_data((const char *)server_kp,
                                           sizeof(server_kp)));
        log_debug("%s Using generated zero serverKP (32 bytes)", LOG_TAG);
    }

    /* CollectionBlob: FairPlay DRM collection data from device */
    collection_blob = plist_dict_get_item(session_info, "CollectionBlob");
    if (collection_blob) {
        plist_dict_set_item(response, "CollectionBlob",
                            plist_copy(collection_blob));
    } else {
        plist_dict_set_item(response, "CollectionBlob",
                            plist_new_data("", 0));
    }

    /* UniqueDeviceID: prefer dev struct, fall back to session_info */
    if (strlen(dev->udid) > 0) {
        plist_dict_set_item(response, "UniqueDeviceID",
                            plist_new_string(dev->udid));
    } else {
        plist_t udid_node = plist_dict_get_item(session_info,
                                                "UniqueDeviceID");
        if (udid_node)
            plist_dict_set_item(response, "UniqueDeviceID",
                                plist_copy(udid_node));
    }

    /* ActivationCert: device certificate chain for FairPlay */
    activation_cert = plist_dict_get_item(session_info, "ActivationCert");
    if (activation_cert) {
        plist_dict_set_item(response, "ActivationCert",
                            plist_copy(activation_cert));
    } else {
        plist_dict_set_item(response, "ActivationCert",
                            plist_new_data("", 0));
    }

    plist_dict_set_item(response, "ActivationState",
                        plist_new_string("Unactivated"));

    /* BasebandInfo: carrier/modem data if present */
    {
        plist_t bb_info = plist_dict_get_item(session_info, "BasebandInfo");
        if (bb_info)
            plist_dict_set_item(response, "BasebandInfo",
                                plist_copy(bb_info));
    }

    log_info("%s Built offline handshake response", LOG_TAG);
    return response;
}

/* --- Public API --- */

int session_drm_handshake(device_info_t *dev, plist_t session_info,
                          plist_t *handshake_response)
{
    if (!dev || !session_info || !handshake_response) {
        log_error("%s Invalid arguments to session_drm_handshake", LOG_TAG);
        return -1;
    }

    *handshake_response = NULL;

    /*
     * Stage 2: drmHandshake.
     *
     * ONLINE: POST HandshakeRequestMessage (binary) to
     *   albert.apple.com/deviceservices/drmHandshake with headers:
     *     Content-Type: application/x-apple-plist
     *     Accept: application/xml
     *     User-Agent: iOS Device Activator
     *   Timeout 5s. Response is XML plist with handshake data.
     *
     * OFFLINE (this path): construct response locally.
     *   session_info contains:
     *     - CollectionBlob: FairPlay DRM collection data
     *     - HandshakeRequestMessage: device-side handshake initiation
     *     - UniqueDeviceID: device UDID
     */
    *handshake_response = build_offline_handshake(dev, session_info);
    if (!*handshake_response) {
        log_error("%s Failed to build offline handshake response", LOG_TAG);
        return -1;
    }

    log_info("%s drmHandshake completed (offline mode)", LOG_TAG);
    return 0;
}
