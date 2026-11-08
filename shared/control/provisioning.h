#ifndef IRR_SHARED_CONTROL_PROVISIONING_H
#define IRR_SHARED_CONTROL_PROVISIONING_H

/**
 * @file provisioning.h
 * @brief WiFi provisioning state machine (S39), shared C11 and host-testable.
 *
 * @req WC-T-016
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

/** @brief Maximum SSID length (excluding terminator). */
#define IRR_PROV_SSID_MAX 32u
/** @brief Maximum passphrase length (excluding terminator). */
#define IRR_PROV_PASS_MAX 64u
/** @brief Maximum URL/QR text length (including terminator). */
#define IRR_PROV_URL_MAX 64u

/** @brief Provisioning state machine states. */
typedef enum {
    IRR_PROV_NO_WIFI = 0,        /**< No WiFi capability/credentials. */
    IRR_PROV_CONNECTING = 1,     /**< Connecting with stored credentials. */
    IRR_PROV_CONNECTED = 2,      /**< Connected to the configured network. */
    IRR_PROV_AP_MODE = 3,        /**< Access-point provisioning mode. */
    IRR_PROV_CREDENTIALS_SET = 4 /**< Credentials accepted, not yet applied. */
} irr_prov_state_t;

/** @brief Provisioning state and bounded credential/URL storage. */
typedef struct {
    irr_prov_state_t state;                    /**< Current state. */
    char ssid[IRR_PROV_SSID_MAX + 1u];         /**< SSID, NUL-terminated. */
    char passphrase[IRR_PROV_PASS_MAX + 1u];   /**< Passphrase, NUL-terminated. */
    bool have_credentials;                     /**< Valid credentials stored. */
    bool system_fault;                         /**< Hardware fault vs network loss. */
    char url[IRR_PROV_URL_MAX];                /**< Current URL/QR text. */
} irr_provisioning_t;

/**
 * @brief Initialise provisioning to the no-WiFi state.
 * @param p  Provisioning state.
 */
void irr_provisioning_init(irr_provisioning_t *p);

/**
 * @brief Validate and store credentials.
 *
 * SSID 1..32 chars; passphrase empty (open) or 8..64 chars. Rejects control
 * characters.
 *
 * @param p           Provisioning state.
 * @param ssid        SSID.
 * @param passphrase  Passphrase, or "" for an open network.
 * @return            true when the credentials were stored.
 */
bool irr_provisioning_set_credentials(irr_provisioning_t *p, const char *ssid,
                                      const char *passphrase);

/**
 * @brief Set the provisioning state.
 * @param p      Provisioning state.
 * @param state  New state.
 */
void irr_provisioning_set_state(irr_provisioning_t *p, irr_prov_state_t state);

/**
 * @brief Set the system-fault flag.
 * @param p      Provisioning state.
 * @param fault  true for a hardware fault (not mere network loss).
 */
void irr_provisioning_set_fault(irr_provisioning_t *p, bool fault);

/**
 * @brief Set the displayed URL/QR text.
 * @param p    Provisioning state.
 * @param url  URL text (truncated to the bounded buffer).
 */
void irr_provisioning_set_url(irr_provisioning_t *p, const char *url);

/**
 * @brief Short textual state name.
 * @param p  Provisioning state.
 * @return   Static string for the state.
 */
const char *irr_provisioning_state_str(const irr_provisioning_t *p);

/**
 * @brief Renderable status.
 * @param p  Provisioning state.
 * @return   "system_fault", "disconnected" or "connected".
 */
const char *irr_provisioning_status_str(const irr_provisioning_t *p);

/**
 * @brief URL/QR text for display.
 * @param p  Provisioning state.
 * @return   The URL text, or an empty string when no network is available.
 */
const char *irr_provisioning_display_url(const irr_provisioning_t *p);

#ifdef __cplusplus
}
#endif

#endif /* IRR_SHARED_CONTROL_PROVISIONING_H */
