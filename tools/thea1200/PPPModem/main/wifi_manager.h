#pragma once
#include "esp_err.h"
#include "esp_netif.h"
#include "configuration.h"
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Bring up the setup access point (always) and, when credentials are valid,
 * the station uplink with automatic reconnect. Must be called after
 * esp_netif_init() and the default event loop are up. */
esp_err_t wifi_manager_start(const wifi_credentials_t *creds);

/* SSID the station is configured for ("" when none), and its signal. */
const char *wifi_manager_ssid(void);
int wifi_manager_rssi(void);

/* True once the STA has an IPv4 address (upstream is usable). */
bool wifi_manager_is_connected(void);

/* The STA esp-netif (upstream / default route), or NULL before start. */
esp_netif_t *wifi_manager_netif(void);

#ifdef __cplusplus
}
#endif
