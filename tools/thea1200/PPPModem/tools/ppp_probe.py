#!/usr/bin/env python3
"""
Minimal PPP liveness probe — verifies the ESP32 PPP *server* responds to LCP
without needing pppd (useful where the environment blocks pppd's flow-control
options). Pure serial I/O: no network interface is created.

It sends a correctly HDLC-framed, ACCM-escaped LCP Configure-Request (with our
async-control-character-map 0x000A0000, matching the firmware) and listens for
any PPP frames coming back. Seeing LCP (protocol 0xC021) frames from the device
proves the server is alive and the UART + framing + XON/XOFF escaping work.

Usage:  python3 ppp_probe.py /dev/ttyACM0
Requires: pyserial
"""
import argparse
import sys
import time

# The asyncmap OPTION we advertise (what we ask the peer to escape to us).
ADVERTISED_ACCM = 0x000A0000   # XON(0x11) + XOFF(0x13)
# How we escape our OWN transmitted bytes. Until the peer's receive-ACCM is
# negotiated, RFC 1662 requires escaping every control char 0x00-0x1F, so a
# pre-negotiation frame uses 0xFFFFFFFF (this is what pppd does too).
TX_ESCAPE_ACCM = 0xFFFFFFFF
FLAG = 0x7E
ESC = 0x7D


def fcs16(data):
    """PPP FCS-16 (RFC 1662), poly 0x8408 reflected, init 0xFFFF, complemented."""
    fcs = 0xFFFF
    for b in data:
        fcs ^= b
        for _ in range(8):
            fcs = (fcs >> 1) ^ 0x8408 if (fcs & 1) else (fcs >> 1)
    return (~fcs) & 0xFFFF


def must_escape(byte):
    if byte in (FLAG, ESC):
        return True
    if byte < 0x20 and (TX_ESCAPE_ACCM & (1 << byte)):
        return True
    return False


def frame(payload):
    """Wrap payload (address..info) with FCS and HDLC flags, applying escaping."""
    fcs = fcs16(payload)
    body = bytes(payload) + bytes([fcs & 0xFF, (fcs >> 8) & 0xFF])
    out = bytearray([FLAG])
    for b in body:
        if must_escape(b):
            out += bytes([ESC, b ^ 0x20])
        else:
            out.append(b)
    out.append(FLAG)
    return bytes(out)


def build_lcp_confreq():
    # LCP: code=1 (Configure-Request), id=1
    opts = bytearray()
    opts += bytes([0x01, 0x04, 0x05, 0xDC])                      # MRU 1500
    opts += bytes([0x02, 0x06, 0x00, 0x0A, 0x00, 0x00])          # ACCM 0x000A0000
    opts += bytes([0x05, 0x06, 0xDE, 0xAD, 0xBE, 0xEF])          # Magic-Number
    lcp = bytearray([0x01, 0x01])
    length = 4 + len(opts)
    lcp += bytes([(length >> 8) & 0xFF, length & 0xFF]) + opts
    # PPP: address 0xFF, control 0x03, protocol 0xC021 (LCP)
    payload = bytes([0xFF, 0x03, 0xC0, 0x21]) + bytes(lcp)
    return frame(payload)


def unframe(buf):
    """Yield raw (de-escaped) frames split on 0x7E."""
    frames, cur, esc = [], bytearray(), False
    for b in buf:
        if b == FLAG:
            if cur:
                frames.append(bytes(cur))
            cur = bytearray()
            esc = False
        elif b == ESC:
            esc = True
        elif esc:
            cur.append(b ^ 0x20)
            esc = False
        else:
            cur.append(b)
    return frames


PROTO = {0xC021: "LCP", 0x8021: "IPCP", 0x0021: "IP", 0xC023: "PAP", 0xC223: "CHAP"}
LCP_CODE = {1: "Conf-Req", 2: "Conf-Ack", 3: "Conf-Nak", 4: "Conf-Rej",
            5: "Term-Req", 6: "Term-Ack", 9: "Echo-Req", 10: "Echo-Rep"}


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("device")
    ap.add_argument("--baud", type=int, default=115200)
    ap.add_argument("--secs", type=float, default=8.0)
    args = ap.parse_args()

    try:
        import serial
    except ImportError:
        sys.exit("pyserial not installed: pip install pyserial")

    port = serial.Serial(args.device, args.baud, timeout=0.3,
                         rtscts=False, xonxoff=False)
    print(f"Opened {args.device}; waiting 3s for board boot after DTR reset...")
    time.sleep(3.0)
    port.reset_input_buffer()

    req = build_lcp_confreq()
    rx = bytearray()
    got_lcp = False
    deadline = time.time() + args.secs
    last_send = 0
    while time.time() < deadline:
        if time.time() - last_send > 2.0:     # retransmit every 2s
            port.write(req)
            port.flush()
            print(f"-> sent LCP Configure-Request ({len(req)} bytes on wire)")
            last_send = time.time()
        chunk = port.read(512)
        if chunk:
            rx += chunk
            # Parse complete frames (between 0x7E flags); retain the trailing
            # partial after the last flag for the next read.
            last_flag = rx.rfind(FLAG)
            if last_flag < 0:
                continue
            for f in unframe(rx[:last_flag + 1]):
                if len(f) < 4:
                    continue
                # Strip optional address/control (FF 03) then read protocol.
                i = 2 if (f[0] == 0xFF and f[1] == 0x03) else 0
                proto = (f[i] << 8) | f[i + 1]
                name = PROTO.get(proto, f"0x{proto:04X}")
                detail = ""
                if proto == 0xC021 and len(f) > i + 2:
                    detail = f" {LCP_CODE.get(f[i+2], f'code={f[i+2]}')}"
                print(f"<- frame: protocol={name}{detail}  ({len(f)} bytes)")
                if proto in (0xC021, 0x8021):
                    got_lcp = True
            rx = rx[last_flag + 1:]

    port.close()
    print()
    if got_lcp:
        print("PASS: ESP32 PPP server responded with PPP/LCP frames.")
        sys.exit(0)
    else:
        print("FAIL: no PPP frames received (showing any raw bytes seen):")
        print("  " + (bytes(rx[:64]).hex() or "<none>"))
        sys.exit(1)


if __name__ == "__main__":
    main()
