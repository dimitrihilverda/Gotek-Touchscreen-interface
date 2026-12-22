#include "wifi_manager.h"
#include "sdkconfig.h"
#include <string.h>
#include "freertos/FreeRTOS.h"
#include "esp_wifi.h"
#include "esp_event.h"
#include "esp_timer.h"
#include "esp_log.h"

static const char *TAG = "wifi";

/* Wait between reconnect attempts. Reconnecting at once keeps the radio
 * scanning, and in AP+STA mode that makes the setup AP hard to use. */
#define RECONNECT_MS    5000

static esp_netif_t       *s_sta_netif;
static volatile bool      s_got_ip;
static bool               s_sta_on;
static char               s_ssid[33];
static esp_timer_handle_t s_retry;

static void retry_cb(void *arg)
{
    esp_wifi_connect();
}

static void on_wifi_event(void *arg, esp_event_base_t base,
                          int32_t id, void *data)
{
    if (id == WIFI_EVENT_STA_START) {
        esp_wifi_connect();
    } else if (id == WIFI_EVENT_STA_DISCONNECTED) {
        wifi_event_sta_disconnected_t *e = data;
        s_got_ip = false;
        ESP_LOGW(TAG, "Wi-Fi '%s' not connected (reason %d), retry in %d s",
                 s_ssid, e ? e->reason : -1, RECONNECT_MS / 1000);
        esp_timer_stop(s_retry);
        esp_timer_start_once(s_retry, (uint64_t)RECONNECT_MS * 1000);
    } else if (id == WIFI_EVENT_AP_STACONNECTED) {
        ESP_LOGI(TAG, "Phone/laptop joined the setup AP");
    }
}

static void on_ip_event(void *arg, esp_event_base_t base,
                        int32_t id, void *data)
{
    if (id == IP_EVENT_STA_GOT_IP) {
        ip_event_got_ip_t *e = (ip_event_got_ip_t *)data;
        ESP_LOGI(TAG, "Wi-Fi up, address " IPSTR, IP2STR(&e->ip_info.ip));
        s_got_ip = true;
    }
}

esp_err_t wifi_manager_start(const wifi_credentials_t *creds)
{
    s_sta_on = creds && creds->valid;
    esp_netif_create_default_wifi_ap();
    if (s_sta_on) {
        s_sta_netif = esp_netif_create_default_wifi_sta();
        /* The uplink carries the default route (NAPT goes out here). */
        esp_netif_set_default_netif(s_sta_netif);
    }

    wifi_init_config_t init = WIFI_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_wifi_init(&init));
    ESP_ERROR_CHECK(esp_wifi_set_storage(WIFI_STORAGE_RAM));

    const esp_timer_create_args_t targs = { .callback = retry_cb, .name = "wifi_retry" };
    ESP_ERROR_CHECK(esp_timer_create(&targs, &s_retry));

    ESP_ERROR_CHECK(esp_event_handler_instance_register(
        WIFI_EVENT, ESP_EVENT_ANY_ID, on_wifi_event, NULL, NULL));
    ESP_ERROR_CHECK(esp_event_handler_instance_register(
        IP_EVENT, IP_EVENT_STA_GOT_IP, on_ip_event, NULL, NULL));

    /* Setup AP: always on, so the page stays reachable even when the home
     * network is wrong or gone. Its channel follows the uplink. */
    wifi_config_t ap = { 0 };
    strlcpy((char *)ap.ap.ssid, CONFIG_THEA_AP_SSID, sizeof(ap.ap.ssid));
    ap.ap.ssid_len = strlen(CONFIG_THEA_AP_SSID);
    strlcpy((char *)ap.ap.password, CONFIG_THEA_AP_PASS, sizeof(ap.ap.password));
    ap.ap.authmode = strlen(CONFIG_THEA_AP_PASS) >= 8 ? WIFI_AUTH_WPA2_PSK
                                                      : WIFI_AUTH_OPEN;
    ap.ap.max_connection = 2;
    ap.ap.channel = 6;

    ESP_ERROR_CHECK(esp_wifi_set_mode(s_sta_on ? WIFI_MODE_APSTA : WIFI_MODE_AP));
    ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_AP, &ap));

    if (s_sta_on) {
        wifi_config_t wc = { 0 };
        strlcpy((char *)wc.sta.ssid, creds->ssid, sizeof(wc.sta.ssid));
        strlcpy((char *)wc.sta.password, creds->password, sizeof(wc.sta.password));
        wc.sta.threshold.authmode =
            creds->password[0] ? WIFI_AUTH_WPA2_PSK : WIFI_AUTH_OPEN;
        ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_STA, &wc));
        strlcpy(s_ssid, creds->ssid, sizeof(s_ssid));
    }

    ESP_ERROR_CHECK(esp_wifi_start());
    esp_wifi_set_max_tx_power(CONFIG_THEA_WIFI_TX_DBM * 4);   /* 0.25 dBm units */

    ESP_LOGI(TAG, "Setup AP '%s' on 192.168.4.1%s%s%s", CONFIG_THEA_AP_SSID,
             s_sta_on ? ", uplink '" : "", s_sta_on ? s_ssid : "",
             s_sta_on ? "'" : " (no uplink set)");
    return ESP_OK;
}

bool wifi_manager_is_connected(void) { return s_got_ip; }

esp_netif_t *wifi_manager_netif(void) { return s_sta_netif; }

const char *wifi_manager_ssid(void) { return s_ssid; }

int wifi_manager_rssi(void)
{
    wifi_ap_record_t r;
    if (s_got_ip && esp_wifi_sta_get_ap_info(&r) == ESP_OK) {
        return r.rssi;
    }
    return 0;
}
