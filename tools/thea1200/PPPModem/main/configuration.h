#pragma once
#include "esp_err.h"
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Wi-Fi credentials loaded from NVS (namespace "wifi", keys "ssid"/"pass").
 * Entered on the modem's own setup page (web_portal.c), so they never live in
 * the firmware image, the source tree, or any log. The namespace and keys match
 * upstream, so its tools/provision.py works too. */
typedef struct {
    char ssid[33];      /* 32 chars + NUL */
    char password[64];  /* 63 chars + NUL (WPA2 max) */
    bool valid;         /* true only if a non-empty SSID was found */
} wifi_credentials_t;

/* Load Wi-Fi credentials from NVS. Returns ESP_OK and sets out->valid=true when
 * an SSID is present; ESP_OK with out->valid=false when none is provisioned
 * (not an error — the gateway can still serve the local PPP link). */
esp_err_t configuration_load_wifi(wifi_credentials_t *out);

/* Store new credentials (an empty password means an open network). */
esp_err_t configuration_save_wifi(const char *ssid, const char *password);

#ifdef __cplusplus
}
#endif
