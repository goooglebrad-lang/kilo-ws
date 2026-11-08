/**
 * @file provisioning.c
 * @brief Implementation of the WiFi provisioning state machine (see provisioning.h).
 *
 * @req WC-T-016
 */

#include "shared/control/provisioning.h"

#include <string.h>

/**
 * @brief Validate a bounded text field with no control characters.
 * @param s    Text (may be NULL).
 * @param max  Maximum length.
 * @return     true when valid.
 */
static bool valid_text(const char *s, size_t max)
{
    if (s == NULL) {
        return false;
    }
    size_t n = strlen(s);
    if (n > max) {
        return false;
    }
    for (size_t i = 0; i < n; i++) {
        unsigned char c = (unsigned char)s[i];
        if (c < 0x20u || c == 0x7Fu) {
            return false;
        }
    }
    return true;
}

/** @brief Initialise provisioning to the no-WiFi state. */
void irr_provisioning_init(irr_provisioning_t *p)
{
    memset(p, 0, sizeof(*p));
    p->state = IRR_PROV_NO_WIFI;
}

/** @brief Validate and store SSID/passphrase credentials. */
bool irr_provisioning_set_credentials(irr_provisioning_t *p, const char *ssid,
                                      const char *passphrase)
{
    if (p == NULL || ssid == NULL || ssid[0] == '\0' ||
        !valid_text(ssid, IRR_PROV_SSID_MAX)) {
        return false;
    }
    if (passphrase == NULL) {
        passphrase = "";
    }
    size_t plen = strlen(passphrase);
    if (plen != 0u && (plen < 8u || plen > IRR_PROV_PASS_MAX)) {
        return false;
    }
    if (!valid_text(passphrase, IRR_PROV_PASS_MAX)) {
        return false;
    }
    memset(p->ssid, 0, sizeof(p->ssid));
    memset(p->passphrase, 0, sizeof(p->passphrase));
    memcpy(p->ssid, ssid, strlen(ssid));
    memcpy(p->passphrase, passphrase, plen);
    p->have_credentials = true;
    p->state = IRR_PROV_CREDENTIALS_SET;
    p->system_fault = false;
    return true;
}

/** @brief Set the provisioning state. */
void irr_provisioning_set_state(irr_provisioning_t *p, irr_prov_state_t state)
{
    if (p != NULL) {
        p->state = state;
    }
}

/** @brief Set the system-fault flag (distinct from network loss). */
void irr_provisioning_set_fault(irr_provisioning_t *p, bool fault)
{
    if (p != NULL) {
        p->system_fault = fault;
    }
}

/** @brief Set the displayed URL/QR text (truncated to the bounded buffer). */
void irr_provisioning_set_url(irr_provisioning_t *p, const char *url)
{
    if (p == NULL) {
        return;
    }
    p->url[0] = '\0';
    if (url != NULL) {
        size_t n = strlen(url);
        if (n >= sizeof(p->url)) {
            n = sizeof(p->url) - 1u;
        }
        memcpy(p->url, url, n);
        p->url[n] = '\0';
    }
}

/** @brief Short textual state name. */
const char *irr_provisioning_state_str(const irr_provisioning_t *p)
{
    switch (p == NULL ? IRR_PROV_NO_WIFI : p->state) {
    case IRR_PROV_CONNECTING:
        return "connecting";
    case IRR_PROV_CONNECTED:
        return "connected";
    case IRR_PROV_AP_MODE:
        return "ap_mode";
    case IRR_PROV_CREDENTIALS_SET:
        return "credentials_set";
    case IRR_PROV_NO_WIFI:
    default:
        return "no_wifi";
    }
}

/** @brief Renderable status: system_fault, connected or disconnected. */
const char *irr_provisioning_status_str(const irr_provisioning_t *p)
{
    if (p != NULL && p->system_fault) {
        return "system_fault";
    }
    if (p != NULL && p->state == IRR_PROV_CONNECTED) {
        return "connected";
    }
    return "disconnected";
}

/** @brief URL/QR text for display when connected, otherwise an empty string. */
const char *irr_provisioning_display_url(const irr_provisioning_t *p)
{
    if (p == NULL || p->state != IRR_PROV_CONNECTED) {
        return "";
    }
    return p->url;
}
