#pragma once
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Status and setup page on http://192.168.4.1 (setup AP) and on the modem's
 * address in the home network:
 *   GET  /        page (Dutch) that polls /status
 *   GET  /status  JSON: uplink, PPP, USB counters, last RX bytes, log
 *   GET  /scan    JSON list of nearby networks
 *   POST /wifi    ssid=..&pass=.. -> saved to NVS, then reboot */
esp_err_t web_portal_start(void);

#ifdef __cplusplus
}
#endif
