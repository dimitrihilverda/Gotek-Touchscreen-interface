#pragma once
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Callback delivering bytes received from the THEA1200. Runs in the RX task. */
typedef void (*serial_rx_cb_t)(const uint8_t *data, size_t len, void *ctx);

/* Bring up the transport chosen in Kconfig:
 *   USB-Serial/JTAG  the S3's own USB port (CDC-ACM on the host); baud rate is
 *                    meaningless there, XON/XOFF is handled in software.
 *   UART             8N1, no RTS/CTS, hardware XON/XOFF, as in upstream. */
esp_err_t serial_transport_init(void);

/* Start the RX task; every received chunk is handed to cb(data,len,ctx). */
esp_err_t serial_transport_start(serial_rx_cb_t cb, void *ctx);

/* Write len bytes. Returns bytes written, or -1 on error. Never blocks for
 * long: with nobody reading the port the bytes are dropped (PPP recovers). */
int serial_transport_write(const uint8_t *data, size_t len);

/* True when a USB host has the port enumerated (always true for UART). */
bool serial_transport_host_connected(void);

#ifdef __cplusplus
}
#endif
