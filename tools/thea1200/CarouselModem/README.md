# OMEGA Modem in de carousel van TheA1200

Op 22 december 2026 getest op een echte TheA1200: Workbench met internet via de
[PPPModem](../PPPModem/README.md) op een ESP32-S3 SuperMini. `MiamiPing 10.77.0.1`,
`1.1.1.1` en `aminet.net` werken.

## Waarom een carousel-item

- In de carousel werkt F10 niet, en de Workbench-modus van TheA1200 negeert wijzigingen
  in `thea1200_system.uae` op de stick (getest: geen F10, `Echo >SER:` kwam nergens aan).
- Een leeg `.adf` met een `.cfg` van dezelfde naam wordt wél een eigen item in de
  carousel, en die `.cfg` wordt gebruikt (truc van
  [szkrawcz/thea1200-real-floppy](https://github.com/szkrawcz/thea1200-real-floppy)).
  `amiberry.open_gui=F10` maakt de GUI bereikbaar.
- Ook als je `thea1200_system.vhd` start vanuit Media Access, wordt de `.uae` genegeerd.
  Je krijgt dan een kale config: alleen System, geen Work, geen RTG (fout `uaegfx.card`)
  en geen F10. Zonder de firmware aan te passen is er dus geen stock Workbench met
  seriële poort.
- Het item staat in Media Access (map Programs). Eigen tegels in de carousel kan de
  stock firmware niet (handleiding 1.0.3: alleen de 25 ingebouwde games en de kaart Media Access).
- De `.cfg` laadt de eigen Workbench-images van TheA1200 van de stick, zodat je dezelfde
  Workbench krijgt, maar met de seriële poort op `/dev/ttyACM0`.

## Wat er op de stick moet

```
<stick>/
  THEA1200/ Games/ Demos/ Programs/   WHDLoad-pakket van Retro Games (verplicht, anders
                                      meldt de carousel "missing the THEA1200 WHDLoad package")
  thea1200_system.vhd                 maakt TheA1200 zelf aan bij de eerste Workbench-start
  thea1200_work.vhd
  Programs/Workbench + Internet.adf           901120 nullen (niet bootbaar, dan boot hij van DH0)
  Programs/Workbench + Internet.cfg           dit bestand
  Tools/MUI/ Tools/MiamiDx/           uitgepakt van Aminet (zie hieronder)
  Tools/MUI-Setup Tools/MiamiDx-Setup AmigaDOS-scripts uit deze map
```

- De stick hangt op `/tmp/mnt/usb0`. In Workbench is hij via de `.cfg` schijf `USB:`.
- De VHD's zijn dynamische VHD's met een RDB: DH0 System (250 MB) en DH1 Work (1 GB), FFS.
- Kickstart: `/usr/share/amiberry/kickstarts/kick40068_A1200.rom` (staat in TheA1200 zelf).
- Snelheid: zonder `cpu_speed=max` is Workbench erg traag.
- JIT staat uit in het gewone item en aan in `Workbench + Internet (JIT)`. Met JIT aan
  startte MiamiDX op TheA1200 niet meer (geen venster, geen melding). Dat JIT de oorzaak
  is, is nog niet bewezen: in WinUAE start MiamiDX met en zonder JIT.

## MUI en MiamiDX

Van Aminet: `util/libs/mui38usr.lha`, `comm/tcp/MiamiDx10cmain.lha` en
`comm/tcp/MiamiDx10c-MUI.lha`. Pak ze uit naar `Tools/` op de stick. MiamiDX is
shareware: zonder sleutel draait hij als demo, en dat is genoeg om te testen.

De installer van MUI 3.8 stopt op deze Workbench met `COPYLIB: Can't open file ""`.
Daarom zijn er twee scripts die hetzelfde doen. Draai ze in een Shell:

```
Execute USB:Tools/MUI-Setup
Execute USB:Tools/MiamiDx-Setup
```

## MiamiDX instellen

| Pagina | Instelling |
|---|---|
| Hardware | type Serial, built-in serial driver (unit 0), 115200, **Xon/Xoff**, MTU 1500, **Use CD aan**, Modem settings → **Null modem** aan |
| Dialer | nieuwe dialer `NULL`, verder leeg |
| Interface | PPP dial-out, Internet, hardware SER, dialer NULL, IP en gateway dynamisch, geen authenticatie |

Valkuilen:
- Met *Null modem* aan betekent **Use CD aan**: geen dial script draaien.
- **Online** in het hoofdvenster werkt alleen op de vetgedrukte *GUI default*-interface.
  De eerste keer: pagina Interfaces → **Onl+GUI**.
- DNS hoef je niet in te vullen: de modem geeft 1.1.1.1 en 1.0.0.1 mee via IPCP.
- Bewaar de instellingen met **Settings → Save as default**. Anders start MiamiDX de
  volgende keer zonder *Null modem*: hij draait dan het belscript en blijft wachten op `CONNECT`.

## Automatisch online

`Internet-Start` en `Internet-Online.rexx` gaan naar `S:`. Zet onderaan `S:User-Startup`:

```
Run >NIL: <NIL: Execute S:Internet-Start
```

Het script start MiamiDX en stuurt `ONLINEGUI ppp0` naar de ARexx-poort `MIAMI.1`. Alleen
`ONLINE` geeft rc 5, omdat er na het laden geen GUI-default is. `ONLINEGUI` geeft ook rc 5
als het lukt; kijk dus naar `ISONLINE` (rc 1 = online). Het verslag staat in
`USB:internet-log.txt`. `Connect` is een IconX-script om opnieuw te verbinden (de demo van
MiamiDX verbreekt de verbinding na een uur).

Getest in WinUAE 6 met kopieën van de VHD's en `slirp` als PPP-server, nog niet op TheA1200.

## Programma's (OS 3.1)

| Programma | Nodig | Getest in WinUAE |
|---|---|---|
| AWeb 3.5.09 + 3.5.091 | ClassAct 3.3, AmiSSL 5 | http werkt; https naar example.com gaf een handshake-fout |
| AmiFTP | ClassAct 3.3, reqtools.library | start |
| AmigaAMP 3.35 | AHI 4.18, asyncio, mpega | start; afspelen niet getest |

Een WebDAV-client voor OS 3 (68k) is niet gevonden op Aminet.

## Controle

- Op de statuspagina van de modem (`OMEGA-Modem` → http://192.168.4.1) gaat
  *Van Amiga* omhoog na `Echo >SER: "hallo"`.
- Na Online staat PPP op *running* en de Amiga heeft 10.77.0.2.
