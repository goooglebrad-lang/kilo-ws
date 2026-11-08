// Requirements: UI-F-003
#include "unity.h"

#include <string.h>

#include "shared/control/provisioning.h"

void setUp(void) {}
void tearDown(void) {}

static void test_credential_roundtrip(void)
{
    irr_provisioning_t p;
    irr_provisioning_init(&p);
    TEST_ASSERT_EQUAL_INT(IRR_PROV_NO_WIFI, (int)p.state);

    TEST_ASSERT_TRUE(irr_provisioning_set_credentials(&p, "GardenNet",
                                                      "correct-horse"));
    TEST_ASSERT_TRUE(p.have_credentials);
    TEST_ASSERT_EQUAL_STRING("GardenNet", p.ssid);
    TEST_ASSERT_EQUAL_STRING("correct-horse", p.passphrase);
    TEST_ASSERT_EQUAL_INT(IRR_PROV_CREDENTIALS_SET, (int)p.state);
    TEST_ASSERT_EQUAL_STRING("credentials_set", irr_provisioning_state_str(&p));
}

static void test_invalid_ssid_rejected(void)
{
    irr_provisioning_t p;
    irr_provisioning_init(&p);
    TEST_ASSERT_FALSE(irr_provisioning_set_credentials(&p, "", "password"));
    TEST_ASSERT_FALSE(irr_provisioning_set_credentials(
        &p, "this-ssid-is-longer-than-thirty-two-characters", "password"));
    TEST_ASSERT_FALSE(irr_provisioning_set_credentials(&p, "bad\nssid", "password"));
    TEST_ASSERT_FALSE(p.have_credentials);

    /* WPA passphrase must be 8..64 chars (empty means open network). */
    TEST_ASSERT_FALSE(irr_provisioning_set_credentials(&p, "Net", "short"));
    TEST_ASSERT_TRUE(irr_provisioning_set_credentials(&p, "Net", ""));
}

static void test_state_transitions_and_status(void)
{
    irr_provisioning_t p;
    irr_provisioning_init(&p);

    /* AP mode is a distinct provisioning state, not a system fault. */
    irr_provisioning_set_state(&p, IRR_PROV_AP_MODE);
    TEST_ASSERT_EQUAL_STRING("ap_mode", irr_provisioning_state_str(&p));
    TEST_ASSERT_EQUAL_STRING("disconnected", irr_provisioning_status_str(&p));

    irr_provisioning_set_state(&p, IRR_PROV_CONNECTED);
    irr_provisioning_set_url(&p, "http://irrigation.local/");
    TEST_ASSERT_EQUAL_STRING("connected", irr_provisioning_status_str(&p));
    TEST_ASSERT_EQUAL_STRING("http://irrigation.local/",
                             irr_provisioning_display_url(&p));

    /* Disconnected network is not a system fault; a hardware fault is. */
    irr_provisioning_set_state(&p, IRR_PROV_CONNECTING);
    TEST_ASSERT_EQUAL_STRING("", irr_provisioning_display_url(&p));
    TEST_ASSERT_EQUAL_STRING("disconnected", irr_provisioning_status_str(&p));
    irr_provisioning_set_fault(&p, true);
    TEST_ASSERT_EQUAL_STRING("system_fault", irr_provisioning_status_str(&p));
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_credential_roundtrip);
    RUN_TEST(test_invalid_ssid_rejected);
    RUN_TEST(test_state_transitions_and_status);
    return UNITY_END();
}
