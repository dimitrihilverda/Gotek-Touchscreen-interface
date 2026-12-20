# SerialProbe: eerste test van route D (netwerk via de seriële poort)

Eén vraag: **kan de Amiga in TheA1200 via zijn seriële poort met een ESP32
praten?** Lukt dat, dan kan de ESP32 later modem en router worden (SLIP naar
WiFi). Zie *Route D* in `docs/THEA1200.md`.

Deze firmware maakt van de Webby (XIAO ESP32-S3) of een SuperMini een
USB-serieel apparaat dat antwoord geeft. Hij doet niets met disks: flash hem
tijdelijk en zet daarna de gewone dongle-firmware terug.

## Flashen

- **Kant-en-klaar:** GitHub → Actions → *SerialProbe* → laatste run →
  artifact `serialprobe-xiao` (of `-supermini`). Flash `SerialProbe.ino.merged.bin`
  op adres `0x0` met esptool of de webflasher.
- **Zelf bouwen:** Arduino IDE, board *ESP32S3 Dev Module*, USB Mode
  **USB-OTG (TinyUSB)**, USB CDC On Boot **Disabled**, PSRAM OPI (XIAO), en
  dan uploaden.

## Wat hij doet

| Je stuurt | Antwoord |
|---|---|
| willekeurige tekst | komt terug (echo) |
| `AT` | `OK` |
| `ATI` | naam en versie |
| `ATI1` | tellers, de baudrate die de host zette, DTR/RTS |
| `ATE0` / `ATE1` | echo uit/aan |
| `ATT` | doorvoertest: 16 KB tekst, met het resultaat in B/s |

Hij is ook zonder Amiga te volgen. Ga op je telefoon naar WiFi **OMEGA-Probe**
(wachtwoord `gotek1234`) en open **http://192.168.4.1**. Daar staan de
lijnstatus, de baud die amiberry instelde, de tellers en de laatst ontvangen
bytes (tekst en hex). Er is ook een invoerveld om tekst **naar** de Amiga te
sturen. Zo zie je ook bij een stille terminal welke richting het niet doet.

## Test op TheA1200

1. **Eerst rondneuzen:** draai `LinuxDump` (zie `docs/THEA1200.md`) met de
   probe aangesloten. In `ls-tty.txt` hoort een `ttyACM0` te staan (of
   `ttyACM1` als er al iets anders hangt). Dat is de naam voor stap 2.
2. **Seriële poort koppelen:** in amiberry (F10) → *IO Ports* → *Serial
   Port* → `/dev/ttyACM0`. Of in een `.cfg` naast een ADF op de stick:
   ```
   serial_port=/dev/ttyACM0
   ```
3. **In Workbench, zonder extra software:** open twee Shells.
   - Shell 1: `Type SER:` (wacht op wat binnenkomt)
   - Shell 2: `Echo "ATI" >SER:`

   In Shell 1 hoort de echo plus `OMEGA Serial Probe 0.1 ...` te verschijnen.
   De baud komt uit *Prefs → Serial*. Zet die op 115200, of hoger als het lukt.
4. **Met een terminal** (NComm of Term van Aminet): typ `AT`, `ATI1`, en dan
   `ATT` voor de snelheid.
5. **Noteer:** werkt Amiga → ESP32 (tellers op de webpagina lopen op)? Werkt
   ESP32 → Amiga (tekst uit de webpagina verschijnt in de terminal)? Welke baud
   staat op de pagina? Wat geeft `ATT`?

## Wat de uitkomst betekent

| Uitkomst | Betekenis |
|---|---|
| Geen `ttyACM` in `ls-tty.txt` | geen CDC-ACM-driver: route D (en B) vervalt |
| Wel `ttyACM`, webpagina ziet niets | amiberry opent de poort niet: config-sleutel of pad controleren |
| Alleen één richting | flow control: probeer `serial_hardware_ctsrts=false` |
| Beide richtingen, ±10-25 KB/s | route D werkt: door naar SLIP |
