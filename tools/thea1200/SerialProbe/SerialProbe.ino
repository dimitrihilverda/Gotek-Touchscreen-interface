// ============================================================================
// SerialProbe — the first test of "route D" (docs/THEA1200.md)
// ============================================================================
//
// Question it answers: can the Amiga inside TheA1200 talk to an ESP32 through
// its serial port? amiberry maps the Amiga serial port to a Linux tty with
// `serial_port=/dev/ttyACM0`. This sketch makes the Webby (XIAO ESP32-S3) or a
// SuperMini show up as exactly such a tty (USB CDC-ACM) and answers on it:
//
//   - every byte that arrives is echoed back (switch off with ATE0)
//   - a line starting with AT is treated as a modem command:
//       AT     -> OK
//       ATI    -> who we are
//       ATI1   -> counters (bytes in/out, baud the host set, DTR/RTS)
//       ATE0/1 -> echo off/on
//       ATT    -> throughput test: 16 KB of text, rate shown on the web page
//     anything else starting with AT -> ERROR
//   - a CR or LF ends a line (AmigaDOS `Echo >SER:` sends LF, terminals CR)
//
// Everything is also visible without the Amiga: join WiFi "OMEGA-Probe"
// (password gotek1234) and open http://192.168.4.1 — line state, the baud the
// host asked for, counters, the last bytes received (hex + text), and a box to
// send text TO the Amiga. That way a silent terminal still tells us which
// direction fails.
//
// This is a probe, not the modem: no SLIP, no NAT, nothing kept between boots.
//
// Build (arduino-cli, TinyUSB so the CDC port is ours):
//   XIAO ESP32S3: esp32:esp32:esp32s3:PSRAM=opi,FlashSize=8M,PartitionScheme=min_spiffs,USBMode=default,CDCOnBoot=default
//   SuperMini:    esp32:esp32:esp32s3:PSRAM=enabled,FlashSize=4M,PartitionScheme=min_spiffs,USBMode=default,CDCOnBoot=default
// .github/workflows/serialprobe.yml builds both and offers the .bin files.

#include <Arduino.h>
#include <WiFi.h>
#include <WebServer.h>
#include "USB.h"
#include "USBCDC.h"

#ifndef PROBE_LED_PIN
#define PROBE_LED_PIN 21          // XIAO ESP32S3 user LED, active low
#endif
#define PROBE_VERSION "0.1"

static const char *AP_SSID = "OMEGA-Probe";
static const char *AP_PASS = "gotek1234";

USBCDC modem;
WebServer web(80);

// ---- state shown on the web page (written from the USB event task) --------
static volatile uint32_t g_baud = 0;
static volatile uint8_t  g_bits = 0, g_parity = 0, g_stop = 0;
static volatile bool     g_dtr = false, g_rts = false, g_connected = false;
static volatile uint32_t g_lineEvents = 0, g_codingEvents = 0;
static uint32_t g_rx = 0, g_tx = 0, g_lines = 0, g_atCmds = 0;
static bool     g_echo = true;
static uint32_t g_ledOffAt = 0;
static uint32_t g_ttBytes = 0, g_ttMs = 0;      // last ATT result
static String   g_lastAt;

// ring of the last bytes received, for the page
static const size_t RING = 512;
static uint8_t g_ring[RING];
static size_t  g_ringHead = 0, g_ringFill = 0;

static void ringPut(uint8_t b) {
  g_ring[g_ringHead] = b;
  g_ringHead = (g_ringHead + 1) % RING;
  if (g_ringFill < RING) g_ringFill++;
}

static void led(bool on) { digitalWrite(PROBE_LED_PIN, on ? LOW : HIGH); }

// ---- writing to the Amiga ---------------------------------------------------
static void say(const char *s) {
  size_t n = strlen(s);
  g_tx += modem.write((const uint8_t *)s, n);
}
static void sayLine(const String &s) {
  say("\r\n");
  say(s.c_str());
  say("\r\n");
}

// ---- USB CDC events -----------------------------------------------------------
static void onUsbEvent(void *, esp_event_base_t, int32_t id, void *data) {
  arduino_usb_cdc_event_data_t *d = (arduino_usb_cdc_event_data_t *)data;
  switch (id) {
    case ARDUINO_USB_CDC_CONNECTED_EVENT:    g_connected = true; break;
    case ARDUINO_USB_CDC_DISCONNECTED_EVENT: g_connected = false; break;
    case ARDUINO_USB_CDC_LINE_STATE_EVENT:
      g_dtr = d->line_state.dtr;
      g_rts = d->line_state.rts;
      g_lineEvents++;
      break;
    case ARDUINO_USB_CDC_LINE_CODING_EVENT:
      g_baud = d->line_coding.bit_rate;
      g_bits = d->line_coding.data_bits;
      g_parity = d->line_coding.parity;
      g_stop = d->line_coding.stop_bits;
      g_codingEvents++;
      break;
    default: break;
  }
}

// ---- the AT subset --------------------------------------------------------------
static String g_line;

static void throughputTest() {
  // 16 KB of numbered text lines. modem.write() blocks while the host is not
  // draining, so the elapsed time is roughly what the Amiga side can take.
  const uint32_t total = 16384;
  char buf[64];
  uint32_t sent = 0, n = 0;
  const uint32_t t0 = millis();
  while (sent < total) {
    int len = snprintf(buf, sizeof buf, "OMEGA %05lu ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789\r\n",
                       (unsigned long)n++);
    if (sent + len > total) len = total - sent;
    size_t w = modem.write((const uint8_t *)buf, len);
    if (w == 0) {                       // host gone or stalled: stop, report what got out
      if (millis() - t0 > 30000) break;
      delay(1);
      continue;
    }
    sent += w;
    g_tx += w;
    web.handleClient();                 // keep the page alive during a slow drain
  }
  g_ttBytes = sent;
  g_ttMs = millis() - t0;
  char res[96];
  snprintf(res, sizeof res, "ATT: %lu bytes in %lu ms = %lu bytes/s",
           (unsigned long)g_ttBytes, (unsigned long)g_ttMs,
           (unsigned long)(g_ttMs ? (uint64_t)g_ttBytes * 1000 / g_ttMs : 0));
  sayLine(res);
}

static void handleLine(String line) {
  line.trim();
  g_lines++;
  String up = line;
  up.toUpperCase();
  if (!up.startsWith("AT")) return;      // plain text: the echo was the answer
  g_atCmds++;
  g_lastAt = line;
  if (up == "AT") {
    sayLine("OK");
  } else if (up == "ATI") {
    sayLine("OMEGA Serial Probe " PROBE_VERSION " - TheA1200 route D test");
    sayLine("OK");
  } else if (up == "ATI1") {
    char s[160];
    snprintf(s, sizeof s, "rx=%lu tx=%lu baud=%lu %u%c%u dtr=%d rts=%d lines=%lu",
             (unsigned long)g_rx, (unsigned long)g_tx, (unsigned long)g_baud,
             g_bits, "NOEMS"[g_parity % 5], g_stop == 0 ? 1 : (g_stop == 2 ? 2 : 1),
             g_dtr, g_rts, (unsigned long)g_lines);
    sayLine(s);
    sayLine("OK");
  } else if (up == "ATE0") {
    g_echo = false;
    sayLine("OK");
  } else if (up == "ATE1") {
    g_echo = true;
    sayLine("OK");
  } else if (up == "ATT") {
    throughputTest();
    sayLine("OK");
  } else {
    sayLine("ERROR");
  }
}

static void pumpModem() {
  static bool lastWasCR = false;
  while (modem.available()) {
    int c = modem.read();
    if (c < 0) break;
    uint8_t b = (uint8_t)c;
    g_rx++;
    ringPut(b);
    led(true);
    g_ledOffAt = millis() + 40;
    if (g_echo) {
      if (b == '\r') g_tx += modem.write((const uint8_t *)"\r\n", 2);
      else if (!(b == '\n' && lastWasCR)) g_tx += modem.write(b);
    }
    if (b == '\r' || b == '\n') {
      if (!(b == '\n' && lastWasCR)) {
        handleLine(g_line);
        g_line = "";
      }
      lastWasCR = (b == '\r');
      continue;
    }
    lastWasCR = false;
    if (g_line.length() < 120) g_line += (char)b;
  }
}

// ---- web page --------------------------------------------------------------------
static void handleStatus() {
  String j = "{";
  j += "\"connected\":" + String(g_connected ? "true" : "false");
  j += ",\"dtr\":" + String(g_dtr ? "true" : "false");
  j += ",\"rts\":" + String(g_rts ? "true" : "false");
  j += ",\"baud\":" + String(g_baud);
  j += ",\"bits\":" + String(g_bits) + ",\"parity\":" + String(g_parity) + ",\"stop\":" + String(g_stop);
  j += ",\"line_events\":" + String(g_lineEvents) + ",\"coding_events\":" + String(g_codingEvents);
  j += ",\"rx\":" + String(g_rx) + ",\"tx\":" + String(g_tx);
  j += ",\"lines\":" + String(g_lines) + ",\"at\":" + String(g_atCmds);
  j += ",\"echo\":" + String(g_echo ? "true" : "false");
  j += ",\"att_bytes\":" + String(g_ttBytes) + ",\"att_ms\":" + String(g_ttMs);
  j += ",\"hex\":\"";
  String txt;
  const size_t start = (g_ringHead + RING - g_ringFill) % RING;
  for (size_t i = 0; i < g_ringFill; i++) {
    uint8_t b = g_ring[(start + i) % RING];
    char h[4];
    snprintf(h, sizeof h, "%02x ", b);
    j += h;
    txt += (b >= 32 && b < 127 && b != '"' && b != '\\') ? (char)b : '.';
  }
  j += "\",\"text\":\"" + txt + "\"}";
  web.send(200, "application/json", j);
}

static const char PAGE[] PROGMEM = R"HTML(<!DOCTYPE html>
<html lang="nl"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<title>OMEGA Serial Probe</title>
<style>
body{font-family:system-ui,sans-serif;margin:16px;background:#111;color:#eee;max-width:760px}
h1{font-size:20px;margin:0 0 12px}
table{border-collapse:collapse;margin-bottom:12px}td{padding:3px 12px 3px 0}
td:first-child{color:#9aa}
.ok{color:#6d6}.no{color:#e66}
pre{background:#000;padding:8px;white-space:pre-wrap;word-break:break-all;font-size:12px;max-height:180px;overflow:auto}
input,button{font-size:15px;padding:6px}input{width:70%}
</style></head><body>
<h1>OMEGA Serial Probe</h1>
<table>
<tr><td>USB-host verbonden</td><td id="c">-</td></tr>
<tr><td>DTR / RTS</td><td id="l">-</td></tr>
<tr><td>Baud (door host gezet)</td><td id="b">-</td></tr>
<tr><td>Ontvangen / verzonden</td><td id="n">-</td></tr>
<tr><td>Regels / AT-commando's</td><td id="a">-</td></tr>
<tr><td>Echo</td><td id="e">-</td></tr>
<tr><td>Laatste ATT</td><td id="t">-</td></tr>
</table>
<div>Laatst ontvangen (tekst):</div><pre id="x"></pre>
<div>Laatst ontvangen (hex):</div><pre id="h"></pre>
<form id="f"><input id="s" placeholder="tekst naar de Amiga sturen"><button>Stuur</button></form>
<script>
const $=id=>document.getElementById(id);
const yn=v=>v?'<span class=ok>ja</span>':'<span class=no>nee</span>';
async function tick(){try{const r=await fetch('/status');const j=await r.json();
$('c').innerHTML=yn(j.connected);$('l').innerHTML=yn(j.dtr)+' / '+yn(j.rts);
$('b').textContent=j.baud?(j.baud+' ('+j.bits+' bits, '+j.coding_events+'x gezet)'):'nog niet gezet';
$('n').textContent=j.rx+' / '+j.tx+' bytes';$('a').textContent=j.lines+' / '+j.at;
$('e').textContent=j.echo?'aan':'uit';
$('t').textContent=j.att_ms?(j.att_bytes+' bytes in '+j.att_ms+' ms = '+Math.round(j.att_bytes*1000/j.att_ms)+' B/s'):'-';
$('x').textContent=j.text;$('h').textContent=j.hex;}catch(e){}}
setInterval(tick,1000);tick();
$('f').onsubmit=async e=>{e.preventDefault();const b=new URLSearchParams({t:$('s').value});
await fetch('/send',{method:'POST',body:b});$('s').value='';};
</script></body></html>)HTML";

static void handleRoot() { web.send_P(200, "text/html", PAGE); }

static void handleSend() {
  String t = web.arg("t");
  t += "\r\n";
  g_tx += modem.write((const uint8_t *)t.c_str(), t.length());
  web.send(204);
}

// ---- setup / loop ----------------------------------------------------------------------
void setup() {
  pinMode(PROBE_LED_PIN, OUTPUT);
  led(true);

  USB.manufacturerName("OMEGAWARE");
  USB.productName("OMEGA Serial Probe");
  modem.onEvent(onUsbEvent);
  modem.setRxBufferSize(2048);
  modem.begin();
  USB.begin();

  // Lower TX power: the Amiga-side 5 V has browned out on WiFi bursts before.
  WiFi.mode(WIFI_AP);
  WiFi.softAP(AP_SSID, AP_PASS);
  WiFi.setTxPower(WIFI_POWER_8_5dBm);

  web.on("/", handleRoot);
  web.on("/status", handleStatus);
  web.on("/send", HTTP_POST, handleSend);
  web.begin();

  led(false);
}

void loop() {
  pumpModem();
  web.handleClient();
  if (g_ledOffAt && (int32_t)(millis() - g_ledOffAt) >= 0) {
    led(false);
    g_ledOffAt = 0;
  }
  delay(1);
}
