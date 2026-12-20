# OMEGA PPP Modem: WiFi in TheA1200 via de native USB van een ESP32-S3

Deze firmware geeft TheA1200 netwerk (route D in [`docs/THEA1200.md`](../../../docs/THEA1200.md)).
In de Amiga draait MiamiDX, en amiberry stuurt `serial.device` door naar de USB-poort.
De ESP32-S3 neemt daar PPP op en stuurt het Amiga-verkeer via NAT over WiFi naar
buiten. Aan TheA1200 zelf verandert niets.

## Herkomst

De PPP- en NAT-kern is van **[DIYTechnologist/thea1200_esp_wifi](https://github.com/DIYTechnologist/thea1200_esp_wifi)**
(MIT, zie [`LICENSE`](LICENSE); gebaseerd op commit `331bfb2`). Dat project is
op een echte TheA1200 getest, met een S3-devboard waarop een CH343-bridgechip
zit. PPP loopt daar over UART0.

**Wat hier anders is:**

| | thea1200_esp_wifi | OMEGA PPP Modem |
|---|---|---|
| PPP over | UART0 → CH343-chip → USB | **USB-Serial/JTAG** van de S3 zelf (CDC-ACM, `303a:1001`) |
| Boards | S3-devkit met CH343 of FTDI | **XIAO ESP32-S3 (Webby), ESP32-S3 SuperMini**, elk S3-board zonder bridgechip |
| Log | USB-Serial/JTAG | UART0 (GPIO43/44) **en** de statuspagina |
| WiFi instellen | `provision.py` + ESP-IDF op de pc | **webpagina** op het eigen netwerk `OMEGA-Modem` (werkt ook nog via `provision.py`) |
| XON/XOFF | hardware van de UART | in software (USB heeft geen UART) |

Kies je in `idf.py menuconfig` → *OMEGA PPP Modem* → *UART*, dan gedraagt de firmware
zich als het origineel (voor boards met CH343).

## Flashen

1. GitHub → **Actions** → *PPPModem* → laatste run → artifact **`pppmodem-esp32s3`**.
2. Flash `omega-ppp-modem-merged.bin` op adres **0x0**, bijvoorbeeld met
   [ESP Web Tool](https://espressif.github.io/esptool-js/) of:
   ```
   esptool --chip esp32s3 write-flash 0x0 omega-ppp-modem-merged.bin
   ```
   Dezelfde bin werkt op de XIAO en op de SuperMini. Een BOOT-knop is meestal niet
   nodig: de USB-Serial/JTAG zet de chip zelf in downloadmodus. Komt er geen
   verbinding, houd dan BOOT ingedrukt terwijl je de USB-kabel insteekt.
3. **Terug naar de Webby:** flash gewoon weer de Webby-firmware.

## WiFi instellen

1. Stop het board in een USB-lader of een pc (alleen voor stroom).
2. Verbind je telefoon met WiFi **`OMEGA-Modem`**, wachtwoord **`gotek1234`**.
3. Open **http://192.168.4.1**, tik *Netwerken zoeken*, kies je netwerk, vul het
   wachtwoord in en tik *Opslaan en herstarten*.
4. Na de herstart knippert de LED langzaam (XIAO): WiFi is verbonden. Hij brandt
   continu zodra de Amiga online is.

Het netwerk `OMEGA-Modem` blijft altijd aan. Daarop staat de **statuspagina**:
uplink, PPP-fase, bytes heen en terug, XOFF, de laatste bytes van de Amiga in hex
en het log. Die pagina is je venster tijdens het testen: het USB-log kan niet
meer, want daar loopt PPP nu over.

## TheA1200 instellen

**amiberry** (F10 → IO Ports, of in de `.uae`/`.cfg`):
```
serial_port=/dev/ttyACM0
serial_hardware_ctsrts=false
serial_translate=false
```

**MiamiDX** (zelfde instellingen als het origineel):

| Instelling | Waarde |
|---|---|
| Device / Unit | `serial.device` / 0 |
| Baud / formaat | 115200 / 8N1 (op USB maakt de baudrate niet uit) |
| Flow control | **XON/XOFF** |
| Modemtype | Nullmodem |
| Protocol / Auth | PPP / geen |
| IP | via PPP (Amiga wordt 10.77.0.2) |
| MTU | 1500 |
| DNS | 1.1.1.1 / 1.0.0.1 |

Dan **Online**, en testen:
```
MiamiPing 10.77.0.1      ; de modem zelf
MiamiPing 1.1.1.1        ; internet via NAT
MiamiPing aminet.net     ; DNS
```

## Als het niet werkt

| Wat je ziet | Betekenis |
|---|---|
| Statuspagina: *USB-host niet verbonden* | TheA1200 ziet het board niet. Kijk met LinuxDump in `ls-tty.txt`: staat er geen `ttyACM0`, dan herkent de kernel de USB-Serial/JTAG niet. Probeer dan SerialProbe (TinyUSB-CDC) om dit te vergelijken. |
| *Van Amiga* blijft 0 | amiberry stuurt niets: controleer `serial_port=` en of MiamiDX online probeert te gaan. |
| Bytes van de Amiga, PPP blijft op *establish (LCP)* | De bytes komen aan, maar LCP komt niet rond. Kijk in de hex: begint het met `7e ff 7d 23 c0 21`, dan is het PPP. Zie je tekst zoals `ATZ`, zet MiamiDX dan op Nullmodem. |
| Board herstart zodra MiamiDX online gaat | amiberry zet DTR/RTS in de combinatie die een S3 reset. Noteer dit: dan moet de transport naar TinyUSB-CDC (zoals SerialProbe). |
| *Weggegooid* loopt op | De host leest de poort niet (amiberry heeft hem niet open). |

Bij het opstarten print de ROM van de S3 een paar regels op de USB-poort. Dat is
geen PPP en wordt genegeerd, want PPP begint pas bij een `7e`.

## Zelf bouwen

```
. $IDF_PATH/export.sh            # ESP-IDF v6.0.1
cd tools/thea1200/PPPModem
idf.py set-target esp32s3
idf.py build
idf.py merge-bin -o omega-ppp-modem-merged.bin
```

`tools/ppp_probe.py` (van het origineel) controleert op een pc of de modem LCP
beantwoordt: `python3 tools/ppp_probe.py /dev/ttyACM0`.
