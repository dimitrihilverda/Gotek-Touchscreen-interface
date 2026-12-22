#include "configuration.h"
#include <string.h>
#include "nvs.h"
#include "esp_log.h"

static const char *TAG = "config";

esp_err_t configuration_load_wifi(wifi_credentials_t *out)
{
    memset(out, 0, sizeof(*out));

    nvs_handle_t h;
    esp_err_t err = nvs_open("wifi", NVS_READONLY, &h);
    if (err == ESP_ERR_NVS_NOT_FOUND) {
        ESP_LOGW(TAG, "No Wi-Fi network set yet: use the setup page");
        return ESP_OK;
    }
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "nvs_open failed: %s", esp_err_to_name(err));
        return err;
    }

    size_t ssid_len = sizeof(out->ssid);
    err = nvs_get_str(h, "ssid", out->ssid, &ssid_len);
    if (err == ESP_OK && out->ssid[0] != '\0') {
        size_t pass_len = sizeof(out->password);
        if (nvs_get_str(h, "pass", out->password, &pass_len) != ESP_OK) {
            out->password[0] = '\0';
        }
        out->valid = true;
        /* Never log the password or even its length. */
        ESP_LOGI(TAG, "Wi-Fi network: '%s'", out->ssid);
    } else {
        ESP_LOGW(TAG, "No Wi-Fi network set yet: use the setup page");
    }

    nvs_close(h);
    return ESP_OK;
}

esp_err_t configuration_save_wifi(const char *ssid, const char *password)
{
    if (!ssid || !ssid[0] || strlen(ssid) > 32 ||
        (password && strlen(password) > 63)) {
        return ESP_ERR_INVALID_ARG;
    }
    nvs_handle_t h;
    esp_err_t err = nvs_open("wifi", NVS_READWRITE, &h);
    if (err != ESP_OK) {
        return err;
    }
    err = nvs_set_str(h, "ssid", ssid);
    if (err == ESP_OK) {
        err = nvs_set_str(h, "pass", password ? password : "");
    }
    if (err == ESP_OK) {
        err = nvs_commit(h);
    }
    nvs_close(h);
    ESP_LOGI(TAG, "Saved Wi-Fi network '%s'", ssid);
    return err;
}
