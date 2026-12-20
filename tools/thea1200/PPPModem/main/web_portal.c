#include "web_portal.h"
#include "configuration.h"
#include "serial_transport.h"
#include "status.h"
#include "wifi_manager.h"
#include "sdkconfig.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include "esp_http_server.h"
#include "esp_wifi.h"
#include "esp_timer.h"
#include "esp_system.h"
#include "esp_log.h"

static const char *TAG = "web";

static const char PAGE[] =
"<!DOCTYPE html><html lang=nl><head><meta charset=utf-8>"
"<meta name=viewport content='width=device-width,initial-scale=1'>"
"<title>OMEGA PPP Modem</title><style>"
"body{font-family:system-ui,sans-serif;margin:0;background:#1d2733;color:#e8edf2}"
"main{max-width:46rem;margin:auto;padding:1rem}h1{font-size:1.3rem}"
"section{background:#26323f;border-radius:8px;padding:.8rem 1rem;margin:.8rem 0}"
"h2{font-size:1rem;margin:.2rem 0 .6rem}table{border-collapse:collapse;width:100%}"
"td{padding:.2rem .4rem;border-bottom:1px solid #33414f}td:first-child{color:#9fb0c0;width:40%}"
"pre{white-space:pre-wrap;word-break:break-all;font-size:.75rem;background:#151d26;"
"padding:.5rem;border-radius:6px;max-height:18rem;overflow:auto}"
"input,select,button{font:inherit;padding:.4rem;margin:.2rem 0;width:100%;box-sizing:border-box}"
"button{background:#e4572e;color:#fff;border:0;border-radius:6px;cursor:pointer}"
".ok{color:#7bd389}.bad{color:#ff8a7a}</style></head><body><main>"
"<h1>OMEGA PPP Modem &middot; TheA1200</h1>"
"<section><h2>Status</h2><table id=st></table></section>"
"<section><h2>WiFi-netwerk (uplink)</h2>"
"<form method=post action=/wifi>"
"<select id=nets onchange=\"ssid.value=this.value\"><option value=''>Zoek netwerken&hellip;</option></select>"
"<input id=ssid name=ssid placeholder='Netwerknaam (SSID)' maxlength=32 required>"
"<input name=pass type=password placeholder='Wachtwoord (leeg = open netwerk)' maxlength=63>"
"<button>Opslaan en herstarten</button></form>"
"<button type=button onclick=scan() style='background:#3d5a80'>Netwerken zoeken</button></section>"
"<section><h2>Laatste bytes van de Amiga (hex)</h2><pre id=hex></pre></section>"
"<section><h2>Log</h2><pre id=log></pre></section>"
"</main><script>"
"function row(k,v,c){return '<tr><td>'+k+'</td><td'+(c?' class='+c:'')+'>'+v+'</td></tr>'}"
"function esc(s){return String(s).replace(/[&<>]/g,c=>({'&':'&amp;','<':'&lt;','>':'&gt;'}[c]))}"
"async function poll(){try{const s=await(await fetch('/status')).json();"
"let h=row('WiFi-uplink',s.ssid?esc(s.ssid)+(s.wifi?' &middot; '+s.ip+' &middot; '+s.rssi+' dBm':' &middot; niet verbonden'):'nog niet ingesteld',s.wifi?'ok':'bad')"
"+row('USB-host (TheA1200)',s.usb_host?'verbonden':'niet verbonden',s.usb_host?'ok':'bad')"
"+row('PPP',s.ppp_up?'online, Amiga = '+s.peer:'wacht op MiamiDX ('+s.phase+')',s.ppp_up?'ok':'')"
"+row('PPP-sessies',s.sessions)"
"+row('Van Amiga / naar Amiga',s.rx+' / '+s.tx+' bytes')"
"+row('Weggegooid (host las niet)',s.dropped+' bytes')"
"+row('XOFF ontvangen',s.xoff_count+(s.xoff?' (nu vastgehouden)':''))"
"+row('Laatste byte',s.last_rx<0?'nog niets':s.last_rx+' s geleden')"
"+row('Uptime',s.uptime+' s');"
"st.innerHTML=h;hex.textContent=s.hex;log.textContent=s.log;log.scrollTop=1e9}catch(e){}}"
"async function scan(){nets.innerHTML='<option>Zoeken&hellip;</option>';"
"try{const l=await(await fetch('/scan')).json();nets.innerHTML='<option value=\"\">Kies een netwerk ('+l.length+')</option>'+"
"l.map(n=>'<option value=\"'+esc(n.ssid).replace(/\"/g,'&quot;')+'\">'+esc(n.ssid)+' ('+n.rssi+' dBm'+(n.open?', open':'')+')</option>').join('')}"
"catch(e){nets.innerHTML='<option>Zoeken mislukt</option>'}}"
"poll();setInterval(poll,2000)</script></body></html>";

/* Append s to out as JSON string content. Returns the new length. */
static size_t json_esc(char *out, size_t pos, size_t cap, const char *s, size_t n)
{
    for (size_t i = 0; i < n && pos + 7 < cap; i++) {
        unsigned char c = (unsigned char)s[i];
        if (c == '"' || c == '\\') {
            out[pos++] = '\\';
            out[pos++] = (char)c;
        } else if (c == '\n') {
            out[pos++] = '\\';
            out[pos++] = 'n';
        } else if (c < 0x20 || c == 0x7f) {     /* UTF-8 passes through */
            pos += (size_t)snprintf(out + pos, cap - pos, "\\u%04x", c);
        } else {
            out[pos++] = (char)c;
        }
    }
    out[pos] = '\0';
    return pos;
}

static esp_err_t h_root(httpd_req_t *req)
{
    httpd_resp_set_type(req, "text/html; charset=utf-8");
    return httpd_resp_send(req, PAGE, sizeof(PAGE) - 1);
}

static esp_err_t h_status(httpd_req_t *req)
{
    const size_t cap = 12 * 1024;
    char *out = malloc(cap);
    char *tmp = malloc(4097);
    if (!out || !tmp) {
        free(out);
        free(tmp);
        return httpd_resp_send_500(req);
    }

    char ip[16] = "-";
    esp_netif_t *sta = wifi_manager_netif();
    esp_netif_ip_info_t info;
    if (sta && wifi_manager_is_connected() &&
        esp_netif_get_ip_info(sta, &info) == ESP_OK) {
        snprintf(ip, sizeof(ip), IPSTR, IP2STR(&info.ip));
    }
    int64_t now = esp_timer_get_time();
    long last = g_status.last_rx_us ? (long)((now - g_status.last_rx_us) / 1000000) : -1;

    size_t p = (size_t)snprintf(out, cap, "{\"ssid\":\"");
    const char *ssid = wifi_manager_ssid();
    p = json_esc(out, p, cap, ssid, strlen(ssid));
    p += (size_t)snprintf(out + p, cap - p,
        "\",\"wifi\":%s,\"ip\":\"%s\",\"rssi\":%d,\"usb_host\":%s,"
        "\"ppp_up\":%s,\"peer\":\"%s\",\"phase\":\"%s\",\"sessions\":%lu,"
        "\"rx\":%lu,\"tx\":%lu,\"dropped\":%lu,\"xoff\":%s,\"xoff_count\":%lu,"
        "\"last_rx\":%ld,\"uptime\":%lld,\"hex\":\"",
        wifi_manager_is_connected() ? "true" : "false", ip, wifi_manager_rssi(),
        serial_transport_host_connected() ? "true" : "false",
        g_status.ppp_up ? "true" : "false", CONFIG_THEA_PPP_PEER_IP,
        g_status.ppp_phase ? g_status.ppp_phase : "-",
        (unsigned long)g_status.ppp_sessions,
        (unsigned long)g_status.usb_rx_bytes, (unsigned long)g_status.usb_tx_bytes,
        (unsigned long)g_status.usb_tx_dropped, g_status.xoff ? "true" : "false",
        (unsigned long)g_status.xoff_count, last, (long long)(now / 1000000));

    uint8_t rx[256];
    size_t n = status_rx_copy(rx, sizeof(rx));
    for (size_t i = 0; i < n && p + 4 < cap; i++) {
        p += (size_t)snprintf(out + p, cap - p, "%02x%s", rx[i],
                              (i % 16 == 15) ? "\\n" : " ");
    }
    p += (size_t)snprintf(out + p, cap - p, "\",\"log\":\"");
    n = status_log_copy(tmp, 4097);
    p = json_esc(out, p, cap, tmp, n);
    snprintf(out + p, cap - p, "\"}");

    httpd_resp_set_type(req, "application/json");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    esp_err_t r = httpd_resp_sendstr(req, out);
    free(out);
    free(tmp);
    return r;
}

static esp_err_t h_scan(httpd_req_t *req)
{
    wifi_mode_t mode;
    esp_wifi_get_mode(&mode);
    if (mode == WIFI_MODE_AP) {
        esp_wifi_set_mode(WIFI_MODE_APSTA);   /* scanning needs the STA side */
    }
    wifi_scan_config_t sc = { .show_hidden = false };
    esp_err_t err = esp_wifi_scan_start(&sc, true);
    uint16_t count = 20;
    wifi_ap_record_t *recs = calloc(count, sizeof(*recs));
    if (err == ESP_OK && recs) {
        esp_wifi_scan_get_ap_records(&count, recs);
    } else {
        count = 0;
    }
    if (mode == WIFI_MODE_AP) {
        esp_wifi_set_mode(WIFI_MODE_AP);
    }

    char *out = malloc(3072);
    if (!out) {
        free(recs);
        return httpd_resp_send_500(req);
    }
    size_t p = 0;
    out[p++] = '[';
    for (int i = 0; i < count && p < 2900; i++) {
        if (!recs[i].ssid[0]) {
            continue;
        }
        p += (size_t)snprintf(out + p, 3072 - p, "%s{\"ssid\":\"", p > 1 ? "," : "");
        p = json_esc(out, p, 3072, (const char *)recs[i].ssid,
                     strlen((const char *)recs[i].ssid));
        p += (size_t)snprintf(out + p, 3072 - p, "\",\"rssi\":%d,\"open\":%s}",
                              recs[i].rssi,
                              recs[i].authmode == WIFI_AUTH_OPEN ? "true" : "false");
    }
    snprintf(out + p, 3072 - p, "]");
    free(recs);
    httpd_resp_set_type(req, "application/json");
    esp_err_t r = httpd_resp_sendstr(req, out);
    free(out);
    return r;
}

/* Decode one application/x-www-form-urlencoded field into out. */
static void form_field(const char *body, const char *key, char *out, size_t cap)
{
    out[0] = '\0';
    size_t klen = strlen(key);
    const char *p = body;
    while (p && *p) {
        if (strncmp(p, key, klen) == 0 && p[klen] == '=') {
            p += klen + 1;
            size_t o = 0;
            while (*p && *p != '&' && o + 1 < cap) {
                if (*p == '+') {
                    out[o++] = ' ';
                    p++;
                } else if (*p == '%' && isxdigit((unsigned char)p[1]) &&
                           isxdigit((unsigned char)p[2])) {
                    char hx[3] = { p[1], p[2], 0 };
                    out[o++] = (char)strtol(hx, NULL, 16);
                    p += 3;
                } else {
                    out[o++] = *p++;
                }
            }
            out[o] = '\0';
            return;
        }
        p = strchr(p, '&');
        if (p) {
            p++;
        }
    }
}

static void restart_cb(void *arg)
{
    esp_restart();
}

static esp_err_t h_wifi(httpd_req_t *req)
{
    char body[512];
    int len = req->content_len < (int)sizeof(body) - 1 ? req->content_len
                                                       : (int)sizeof(body) - 1;
    int got = 0;
    while (got < len) {
        int r = httpd_req_recv(req, body + got, len - got);
        if (r <= 0) {
            return httpd_resp_send_500(req);
        }
        got += r;
    }
    body[got] = '\0';

    char ssid[33], pass[64];
    form_field(body, "ssid", ssid, sizeof(ssid));
    form_field(body, "pass", pass, sizeof(pass));
    esp_err_t err = configuration_save_wifi(ssid, pass);
    memset(pass, 0, sizeof(pass));
    memset(body, 0, sizeof(body));

    httpd_resp_set_type(req, "text/html; charset=utf-8");
    if (err != ESP_OK) {
        return httpd_resp_sendstr(req,
            "<meta charset=utf-8><p>Opslaan mislukt: controleer de netwerknaam "
            "(1 tot 32 tekens). <a href=/>Terug</a>");
    }
    httpd_resp_sendstr(req,
        "<meta charset=utf-8><meta http-equiv=refresh content='12;url=/'>"
        "<p>Opgeslagen. De modem herstart en verbindt met het netwerk. "
        "Deze pagina blijft bereikbaar via het netwerk " CONFIG_THEA_AP_SSID
        " op 192.168.4.1.");
    static esp_timer_handle_t t;
    const esp_timer_create_args_t a = { .callback = restart_cb, .name = "restart" };
    if (!t && esp_timer_create(&a, &t) == ESP_OK) {
        esp_timer_start_once(t, 1500 * 1000);
    }
    return ESP_OK;
}

esp_err_t web_portal_start(void)
{
    httpd_config_t cfg = HTTPD_DEFAULT_CONFIG();
    cfg.stack_size = 6144;
    httpd_handle_t srv = NULL;
    esp_err_t err = httpd_start(&srv, &cfg);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "httpd_start failed: %s", esp_err_to_name(err));
        return err;
    }
    const httpd_uri_t uris[] = {
        { .uri = "/",       .method = HTTP_GET,  .handler = h_root },
        { .uri = "/status", .method = HTTP_GET,  .handler = h_status },
        { .uri = "/scan",   .method = HTTP_GET,  .handler = h_scan },
        { .uri = "/wifi",   .method = HTTP_POST, .handler = h_wifi },
    };
    for (size_t i = 0; i < sizeof(uris) / sizeof(uris[0]); i++) {
        httpd_register_uri_handler(srv, &uris[i]);
    }
    ESP_LOGI(TAG, "Status page on http://192.168.4.1/");
    return ESP_OK;
}
