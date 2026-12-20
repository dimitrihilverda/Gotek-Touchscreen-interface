#pragma once
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Create the lwIP PPPoS server on the PPP UART and begin listening (passive).
 *   - server IP  = CONFIG_THEA_PPP_LOCAL_IP (default 10.77.0.1)
 *   - peer IP    = CONFIG_THEA_PPP_PEER_IP  (default 10.77.0.2)
 *   - asyncmap   = 0x000A0000 so XON (0x11) / XOFF (0x13) are escaped, keeping
 *                  them out of the PPP byte stream (UART does the flow control)
 *   - no auth, no IPv6; NAPT is enabled automatically once the peer connects.
 * Must be called after esp_netif_init(), the default event loop, and
 * serial_transport_init(). Installs the serial RX path internally. */
esp_err_t ppp_server_start(void);

#ifdef __cplusplus
}
#endif
