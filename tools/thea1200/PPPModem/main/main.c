/* OMEGA PPP Modem: Wi-Fi for TheA1200 over the ESP32-S3's native USB.
 *
 * The THEA1200 runs MiamiDX on serial.device; amiberry maps that to
 * /dev/ttyACM0, which is this board's USB-Serial/JTAG port. We answer PPP
 * there and NAT the Amiga's traffic onto Wi-Fi. A setup AP with a status
 * page replaces the USB log, which can no longer share the PPP port.
 *
 * Built on thea1200_esp_wifi by DIYTechnologist (MIT); see README.md. */
#include "sdkconfig.h"
#include "esp_log.h"
#include "nvs_flash.h"
#include "esp_netif.h"
#include "esp_event.h"

#include "configuration.h"
#include "serial_transport.h"
#include "wifi_manager.h"
#include "ppp_server.h"
#include "web_portal.h"
#include "status.h"

static const char *TAG = "main";

void app_main(void)
{
    status_log_init();

    esp_err_t err = nvs_flash_init();
    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        ESP_ERROR_CHECK(nvs_flash_init());
    }

    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());

    wifi_credentials_t creds;
    configuration_load_wifi(&creds);
    ESP_ERROR_CHECK(wifi_manager_start(&creds));
    web_portal_start();

    ESP_ERROR_CHECK(serial_transport_init());
    ESP_ERROR_CHECK(ppp_server_start());
    status_led_start();

    ESP_LOGI(TAG, "OMEGA PPP Modem running");
}
