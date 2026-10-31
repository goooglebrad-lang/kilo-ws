#ifndef IRR_SHARED_CONTROL_PROVISIONING_H
#define IRR_SHARED_CONTROL_PROVISIONING_H

/*
 * WiFi provisioning state machine (S39), shared C11 and host-testable.
 *
 * Credentials are bounded and validated here; the physical radio/OLED/button
 * drivers remain hardware bring-up items. The state machine distinguishes a
 * network/provisioning problem from a system fault so the local UI can show
 * "disconnected" without pretending the controller is faulty.
 */

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define IRR_PROV_SSID_MAX 32u
#define IRR_PROV_PASS_MAX 64u
#define IRR_PROV_URL_MAX 64u

typedef enum {
    IRR_PROV_NO_WIFI = 0,
    IRR_PROV_CONNECTING = 1,
    IRR_PROV_CONNECTED = 2,
    IRR_PROV_AP_MODE = 3,
    IRR_PROV_CREDENTIALS_SET = 4
} irr_prov_state_t;

typedef struct {
    irr_prov_state_t state;
    char ssid[IRR_PROV_SSID_MAX + 1u];
    char passphrase[IRR_PROV_PASS_MAX + 1u];
    bool have_credentials;
    bool system_fault;      /* hardware fault vs mere network loss */
    char url[IRR_PROV_URL_MAX]; /* current URL/QR text when available */
} irr_provisioning_t;

void irr_provisioning_init(irr_provisioning_t *p);

/* Validate and store credentials. SSID 1..32 chars; passphrase empty (open)
 * or 8..64 chars. Rejects control characters. */
bool irr_provisioning_set_credentials(irr_provisioning_t *p, const char *ssid,
                                      const char *passphrase);

void irr_provisioning_set_state(irr_provisioning_t *p, irr_prov_state_t state);
void irr_provisioning_set_fault(irr_provisioning_t *p, bool fault);
void irr_provisioning_set_url(irr_provisioning_t *p, const char *url);
const char *irr_provisioning_state_str(const irr_provisioning_t *p);

/* Renderable status: "system_fault", "disconnected" or "connected". */
const char *irr_provisioning_status_str(const irr_provisioning_t *p);

/* The URL/QR text, or an empty string when no network is available. */
const char *irr_provisioning_display_url(const irr_provisioning_t *p);

#ifdef __cplusplus
}
#endif

#endif /* IRR_SHARED_CONTROL_PROVISIONING_H */
