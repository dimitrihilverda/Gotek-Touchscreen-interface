#pragma once
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Shared counters for the status page. With PPP on the USB port the log can
 * no longer go there, so the web page is the only window into the modem. */
typedef struct {
    volatile uint32_t usb_rx_bytes;    /* bytes from the THEA1200 */
    volatile uint32_t usb_tx_bytes;    /* bytes to the THEA1200 */
    volatile uint32_t usb_tx_dropped;  /* bytes dropped: host not reading */
    volatile uint32_t xoff_count;      /* XOFF bytes received from the Amiga */
    volatile bool     xoff;            /* currently held off by the Amiga */
    volatile bool     ppp_up;          /* IPCP done, peer has an address */
    volatile uint32_t ppp_sessions;    /* successful PPP sessions since boot */
    volatile int64_t  last_rx_us;      /* esp_timer time of the last RX byte */
    const char *volatile ppp_phase;    /* last PPP phase name */
} modem_status_t;

extern modem_status_t g_status;

/* Mirror every ESP_LOG line into a RAM ring (and still to the UART console). */
void status_log_init(void);

/* Copy the log ring, oldest first, NUL-terminated. Returns the length. */
size_t status_log_copy(char *out, size_t cap);

/* Last received bytes (for the hex view), oldest first. Returns the count. */
void   status_rx_record(const uint8_t *data, size_t len);
size_t status_rx_copy(uint8_t *out, size_t cap);

/* Drive the status LED: off = no Wi-Fi, slow blink = Wi-Fi up and waiting for
 * the Amiga, on = PPP session running. */
void status_led_start(void);

#ifdef __cplusplus
}
#endif
