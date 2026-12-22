/* Based on thea1200_esp_wifi by DIYTechnologist (MIT); status counters added. */
#include "ppp_server.h"
#include "sdkconfig.h"
#include "serial_transport.h"
#include "status.h"
#include <string.h>

#include "esp_netif.h"
#include "esp_netif_ppp.h"
#include "esp_netif_net_stack.h"   /* esp_netif_get_netif_impl() */
#include "esp_event.h"
#include "esp_log.h"

#include "lwip/netif.h"
#include "netif/ppp/ppp.h"         /* ppp_pcb, ppp_set_asyncmap() */

static const char *TAG = "ppp";

/* ACCM bits for XON (0x11, bit 17) and XOFF (0x13, bit 19). Requesting this in
 * our LCP ConfReq makes the peer escape these bytes when sending to us; the
 * peer's own requested ACCM is honoured automatically on our transmit side. */
#define PPP_ASYNCMAP_XONXOFF  0x000A0000u

#define NETIF_DESC_PPP "thea_ppp"

static esp_netif_t *s_ppp;
static bool         s_napt_on;

/* esp-netif -> serial (PPP output). */
static esp_err_t ppp_transmit(void *h, void *buffer, size_t len)
{
    (void)h;
    serial_transport_write((const uint8_t *)buffer, len);
    return ESP_OK;
}

static esp_netif_driver_ifconfig_t s_driver_cfg = {
    .handle   = (void *)1,   /* singleton driver; just needs to be non-NULL */
    .transmit = ppp_transmit,
};

/* serial -> esp-netif (PPP input). esp_netif_receive copies into a pbuf
 * synchronously, so handing it our transient RX buffer is safe. */
static void ppp_rx(const uint8_t *data, size_t len, void *ctx)
{
    (void)ctx;
    if (s_ppp) {
        esp_netif_receive(s_ppp, (void *)data, len, NULL);
    }
}

static void on_ip_event(void *arg, esp_event_base_t base,
                        int32_t id, void *data)
{
    if (id == IP_EVENT_PPP_GOT_IP) {
        ip_event_got_ip_t *e = (ip_event_got_ip_t *)data;
        if (e->esp_netif != s_ppp) {
            return;
        }
        ESP_LOGI(TAG, "PPP up: peer got " IPSTR, IP2STR(&e->ip_info.ip));
        g_status.ppp_up = true;
        g_status.ppp_sessions++;
        /* Enable NAPT on the downstream (PPP) netif so the THEA1200's packets
         * are masqueraded out the Wi-Fi uplink. Idempotent across sessions. */
        if (!s_napt_on && esp_netif_napt_enable(s_ppp) == ESP_OK) {
            s_napt_on = true;
            ESP_LOGI(TAG, "NAPT enabled on PPP netif");
        }
    } else if (id == IP_EVENT_PPP_LOST_IP) {
        ESP_LOGW(TAG, "PPP down; re-listening for peer");
        g_status.ppp_up = false;
        g_status.xoff = false;
        /* Re-arm the passive server for the next MiamiDX session without a
         * reboot or reflash. */
        esp_netif_action_start(s_ppp, 0, 0, 0);
        esp_netif_action_connected(s_ppp, 0, 0, 0);
    }
}

/* PPP phase and error events, for the log and the status page. */
static const char *const s_phase_names[] = {
    "dead", "master", "holdoff", "initialize", "serialconn", "dormant",
    "establish (LCP)", "authenticate", "callback", "network (IPCP)",
    "running", "terminate", "disconnect",
};

static void on_ppp_status(void *arg, esp_event_base_t base,
                          int32_t id, void *data)
{
    if (id >= NETIF_PP_PHASE_OFFSET) {
        int ph = id - NETIF_PP_PHASE_OFFSET;
        if (ph >= 0 && ph < (int)(sizeof(s_phase_names) / sizeof(s_phase_names[0]))) {
            g_status.ppp_phase = s_phase_names[ph];
            ESP_LOGI(TAG, "PPP phase: %s", s_phase_names[ph]);
        }
    } else if (id != NETIF_PPP_ERRORNONE) {
        ESP_LOGW(TAG, "PPP error %d", (int)id);
    }
}

static void parse_ip(const char *s, esp_ip4_addr_t *out)
{
    out->addr = esp_ip4addr_aton(s);
}

esp_err_t ppp_server_start(void)
{
    esp_netif_inherent_config_t base = ESP_NETIF_INHERENT_DEFAULT_PPP();
    base.if_desc = NETIF_DESC_PPP;
    /* Keep Wi-Fi STA as the default route; PPP must not outrank it. */
    base.route_prio = 10;

    esp_netif_config_t cfg = {
        .base   = &base,
        .driver = &s_driver_cfg,
        .stack  = ESP_NETIF_NETSTACK_DEFAULT_PPP,
    };

    s_ppp = esp_netif_new(&cfg);
    if (!s_ppp) {
        ESP_LOGE(TAG, "esp_netif_new(PPP) failed");
        return ESP_FAIL;
    }

    /* Server-mode IP/DNS and passive listen. */
    esp_netif_ppp_config_t pppcfg;
    ESP_ERROR_CHECK(esp_netif_ppp_get_params(s_ppp, &pppcfg));
    parse_ip(CONFIG_THEA_PPP_LOCAL_IP, &pppcfg.ppp_our_ip4_addr);
    parse_ip(CONFIG_THEA_PPP_PEER_IP,  &pppcfg.ppp_their_ip4_addr);
    parse_ip(CONFIG_THEA_PPP_DNS1,     &pppcfg.ppp_dns1_addr);
    parse_ip(CONFIG_THEA_PPP_DNS2,     &pppcfg.ppp_dns2_addr);
    pppcfg.ppp_passive = true;
    pppcfg.ppp_phase_event_enabled = true;
    pppcfg.ppp_error_event_enabled = true;   /* stay silent until MiamiDX initiates */
    ESP_ERROR_CHECK(esp_netif_ppp_set_params(s_ppp, &pppcfg));

    /* No authentication: PAP/CHAP are compiled out, so the server never
     * challenges the peer. Do NOT call esp_netif_ppp_set_auth() here — it
     * aborts when no auth support is built in. (MiamiDX: Authentication = None.) */

    /* Set our requested ACCM on the pcb. The pcb exists after esp_netif_new()
     * and lwIP does not reset lcp_wantoptions at connect/reconnect, so this
     * single call holds for every session. Must precede action_start. */
    struct netif *nif = (struct netif *)esp_netif_get_netif_impl(s_ppp);
    ppp_pcb *pcb = (ppp_pcb *)nif->state;
    ppp_set_asyncmap(pcb, PPP_ASYNCMAP_XONXOFF);

    ESP_ERROR_CHECK(esp_event_handler_instance_register(
        IP_EVENT, IP_EVENT_PPP_GOT_IP, on_ip_event, NULL, NULL));
    ESP_ERROR_CHECK(esp_event_handler_instance_register(
        IP_EVENT, IP_EVENT_PPP_LOST_IP, on_ip_event, NULL, NULL));
    ESP_ERROR_CHECK(esp_event_handler_instance_register(
        NETIF_PPP_STATUS, ESP_EVENT_ANY_ID, on_ppp_status, NULL, NULL));

    /* Feed received UART bytes into PPP, then begin listening. */
    ESP_ERROR_CHECK(serial_transport_start(ppp_rx, NULL));
    esp_netif_action_start(s_ppp, 0, 0, 0);
    esp_netif_action_connected(s_ppp, 0, 0, 0);

    ESP_LOGI(TAG, "PPP server listening: %s <-> %s, asyncmap=0x%08x",
             CONFIG_THEA_PPP_LOCAL_IP, CONFIG_THEA_PPP_PEER_IP,
             PPP_ASYNCMAP_XONXOFF);
    return ESP_OK;
}
