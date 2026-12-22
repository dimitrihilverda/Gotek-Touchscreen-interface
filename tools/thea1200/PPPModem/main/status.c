#include "status.h"
#include "sdkconfig.h"
#include "wifi_manager.h"
#include <stdio.h>
#include <stdarg.h>
#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"
#include "driver/gpio.h"

modem_status_t g_status;

#define LOG_RING   4096
#define RX_RING    512

static char         s_log[LOG_RING];
static size_t       s_log_head;     /* next write position */
static bool         s_log_full;
static uint8_t      s_rx[RX_RING];
static size_t       s_rx_head;
static bool         s_rx_full;
static portMUX_TYPE s_mux = portMUX_INITIALIZER_UNLOCKED;
static vprintf_like_t s_prev_vprintf;

static void ring_put(char *ring, size_t size, size_t *head, bool *full,
                     const void *src, size_t len)
{
    const uint8_t *p = src;
    if (len > size) {               /* keep only the tail */
        p += len - size;
        len = size;
    }
    for (size_t i = 0; i < len; i++) {
        ring[*head] = (char)p[i];
        if (++*head == size) {
            *head = 0;
            *full = true;
        }
    }
}

static size_t ring_get(const char *ring, size_t size, size_t head, bool full,
                       char *out, size_t cap)
{
    size_t n = full ? size : head;
    size_t start = full ? head : 0;
    if (n > cap) {
        start = (start + (n - cap)) % size;
        n = cap;
    }
    for (size_t i = 0; i < n; i++) {
        out[i] = ring[(start + i) % size];
    }
    return n;
}

static int log_vprintf(const char *fmt, va_list ap)
{
    char line[256];
    va_list copy;
    va_copy(copy, ap);
    int n = vsnprintf(line, sizeof(line), fmt, copy);
    va_end(copy);
    if (n > 0) {
        size_t len = (size_t)n < sizeof(line) ? (size_t)n : sizeof(line) - 1;
        portENTER_CRITICAL(&s_mux);
        ring_put(s_log, LOG_RING, &s_log_head, &s_log_full, line, len);
        portEXIT_CRITICAL(&s_mux);
    }
    return s_prev_vprintf ? s_prev_vprintf(fmt, ap) : n;
}

void status_log_init(void)
{
    s_prev_vprintf = esp_log_set_vprintf(log_vprintf);
}

size_t status_log_copy(char *out, size_t cap)
{
    if (cap == 0) {
        return 0;
    }
    portENTER_CRITICAL(&s_mux);
    size_t n = ring_get(s_log, LOG_RING, s_log_head, s_log_full, out, cap - 1);
    portEXIT_CRITICAL(&s_mux);
    out[n] = '\0';
    return n;
}

void status_rx_record(const uint8_t *data, size_t len)
{
    portENTER_CRITICAL(&s_mux);
    ring_put((char *)s_rx, RX_RING, &s_rx_head, &s_rx_full, data, len);
    portEXIT_CRITICAL(&s_mux);
}

size_t status_rx_copy(uint8_t *out, size_t cap)
{
    portENTER_CRITICAL(&s_mux);
    size_t n = ring_get((const char *)s_rx, RX_RING, s_rx_head, s_rx_full,
                        (char *)out, cap);
    portEXIT_CRITICAL(&s_mux);
    return n;
}

#if CONFIG_THEA_LED_GPIO >= 0
static void led_set(bool on)
{
#if CONFIG_THEA_LED_ACTIVE_LOW
    gpio_set_level(CONFIG_THEA_LED_GPIO, on ? 0 : 1);
#else
    gpio_set_level(CONFIG_THEA_LED_GPIO, on ? 1 : 0);
#endif
}

static void led_task(void *arg)
{
    bool phase = false;
    for (;;) {
        if (g_status.ppp_up) {
            led_set(true);
        } else if (wifi_manager_is_connected()) {
            phase = !phase;
            led_set(phase);
        } else {
            led_set(false);
        }
        vTaskDelay(pdMS_TO_TICKS(500));
    }
}
#endif

void status_led_start(void)
{
#if CONFIG_THEA_LED_GPIO >= 0
    gpio_reset_pin(CONFIG_THEA_LED_GPIO);
    gpio_set_direction(CONFIG_THEA_LED_GPIO, GPIO_MODE_OUTPUT);
    led_set(false);
    xTaskCreate(led_task, "led", 2048, NULL, 1, NULL);
#endif
}
