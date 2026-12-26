#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""An FM-1's editor SysEx over the Wi-Fi (fm1-base's Wi-Fi remote, device/wifi_remote.c + net_sysex.c, the builder's
WIFI_REMOTE): UDP port 5959, a request one datagram (F0 .. F7), the replies a byte stream in datagrams of up to 512
bytes that this joins and cuts at F0 / F7. A computer is taken only once paired: the FM-1 shows WI-FI CODE nnnn on its
screen for a minute and the code sent back pairs the computer's address until the FM-1 powers off. USB may stay
plugged in: each answer goes back over the link its question came on.
  fm1_net.py find                 the FM-1s answering on the network (a broadcast; one not paired shows its code)
  fm1_net.py pair IP|find [CODE]  pair this computer: SAVE on the FM-1's SYSTEM > WI-FI lets it in, or give the code
  fm1_drive.py --net IP|find ...  fm1_drive's steps over the network, once paired (fm1_drive.py uses NetIn / NetOut)
NetIn and NetOut stand in for python-rtmidi's MidiIn and MidiOut, with what fm1_drive.py calls of them."""
import socket
import sys
import threading
import time

PORT = 5959                                        # (wifi_remote.c WR_PORT)
INFO = [0xF0, 0x7D, 0x46, 0x4C, 0x01, 0xF7]       # the editor's INFO (site/EDITOR_PROTOCOL.md): every Optimist answers it
WR_PAIR = 0x58                                     # the pairing: FM-1 -> 1 byte; computer -> the code (u16, little-endian)
PAIR_ASK, PAIR_OK, PAIR_WRONG = 0, 1, 2            # the FM-1's pairing answers
WAKE_S = 0.2                                       # a 1-byte datagram this often keeps a Mac's Wi-Fi from dozing


def pack7(data: bytes) -> bytes:
    out, acc, nb = [], 0, 0
    for b in data:
        acc |= b << nb
        nb += 8
        while nb >= 7:
            out.append(acc & 0x7F)
            acc >>= 7
            nb -= 7
    if nb:
        out.append(acc & 0x7F)
    return bytes(out)


def unpack7(s: bytes) -> bytes:
    out, acc, nb = [], 0, 0
    for b in s:
        acc |= (b & 0x7F) << nb
        nb += 7
        while nb >= 8:
            out.append(acc & 0xFF)
            acc >>= 8
            nb -= 8
    return bytes(out)


def frame(cmd: int, body: bytes) -> bytes:
    """a host message in the update's framing (fm1-base ota.c ota_take), as the pairing uses"""
    n = len(body)
    msg = bytes([0x00, 0x59, cmd, n & 0xFF, (n >> 8) & 0xFF, 0]) + body + bytes([~sum(body) & 0xFF])
    return b"\xF0" + pack7(msg) + b"\xF7"


def pair_answer(d: bytes) -> int | None:
    """a datagram that is the FM-1's pairing answer -> its status, else None"""
    if len(d) < 2 or d[0] != 0xF0 or d[-1] != 0xF7:
        return None
    u = unpack7(d[1:-1])
    if len(u) != 8 or u[:3] != bytes([0x00, 0x59, WR_PAIR]) or u[3:6] != b"\x01\x00\x00" or ~u[6] & 0xFF != u[7]:
        return None
    return u[6]


class NetLink:
    """one UDP socket to one paired FM-1: frames out, the reply stream joined into frames in, a wake byte meanwhile"""

    def __init__(self, ip: str) -> None:
        self.ip = ip
        self.sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        self.sock.bind(("", 0))
        self.sock.settimeout(0.2)
        self.callback = None
        self.frames: list = []
        self.buf: list[int] = []
        self.lock = threading.Lock()
        self.stop = False
        self.refused = False                       # the FM-1 answered "not paired" (fm1_net.py pair first)
        self.thread = threading.Thread(target=self._rx, daemon=True)
        self.thread.start()
        self.waker = threading.Thread(target=self._wake, daemon=True)
        self.waker.start()

    def _rx(self) -> None:
        while not self.stop:
            try:
                data, addr = self.sock.recvfrom(2048)
            except socket.timeout:
                continue
            except OSError:
                return
            if addr[0] != self.ip:
                continue
            if pair_answer(data) is not None:      # (only an address not paired gets these)
                if not self.refused:
                    print(f"fm1_net: {self.ip} has not paired this computer: run fm1_net.py pair {self.ip}",
                          file=sys.stderr)
                self.refused = True
                continue
            for b in data:
                if b == 0xF0:
                    self.buf = [b]                  # (a frame cut short before it: dropped here)
                elif self.buf:
                    self.buf.append(b)
                    if b == 0xF7:
                        self._deliver(self.buf)
                        self.buf = []

    def _wake(self) -> None:
        while not self.stop:
            try:
                self.sock.sendto(b"\x00", (self.ip, PORT))   # (a byte the FM-1 ignores: this computer's Wi-Fi kept awake)
            except OSError:
                return
            time.sleep(WAKE_S)

    def _deliver(self, fr: list[int]) -> None:
        cb = self.callback
        if cb:
            cb((fr, 0.0), None)
        else:
            with self.lock:
                self.frames.append(fr)

    def send(self, fr: list[int]) -> None:
        self.sock.sendto(bytes(fr), (self.ip, PORT))

    def close(self) -> None:
        self.stop = True
        self.sock.close()


class NetIn:
    """python-rtmidi's MidiIn as fm1_drive.py uses it"""

    def __init__(self, link: NetLink) -> None:
        self.link = link

    def ignore_types(self, **_kw) -> None:
        pass

    def set_callback(self, fn) -> None:
        self.link.callback = fn

    def get_message(self):
        with self.link.lock:
            return (self.link.frames.pop(0), 0.0) if self.link.frames else None

    def open_port(self, _k=0) -> None:
        pass

    def close_port(self) -> None:
        self.link.close()


class NetOut:
    """python-rtmidi's MidiOut as fm1_drive.py uses it"""

    def __init__(self, link: NetLink) -> None:
        self.link = link

    def send_message(self, m) -> None:
        self.link.send(list(m))

    def open_port(self, _k=0) -> None:
        pass

    def close_port(self) -> None:
        pass


def find(timeout: float = 1.5) -> list[tuple[str, str]]:
    """(address, the INFO reply's version string, or "not paired") of each FM-1 answering a broadcast of INFO"""
    s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    s.setsockopt(socket.SOL_SOCKET, socket.SO_BROADCAST, 1)
    s.bind(("", 0))
    s.settimeout(0.2)
    s.sendto(bytes(INFO), ("255.255.255.255", PORT))
    found: dict[str, str] = {}
    t_end = time.monotonic() + timeout
    while time.monotonic() < t_end:
        try:
            data, addr = s.recvfrom(2048)
        except socket.timeout:
            continue
        if addr[0] in found and found[addr[0]] != "not paired":
            continue
        if pair_answer(data) is not None:
            found.setdefault(addr[0], "not paired")
        elif data[:1] == b"\xF0":
            txt = bytes(b for b in data[5:40] if 0x20 <= b < 0x7F).decode("ascii", "replace")
            found[addr[0]] = txt.split("  ")[0]
    s.close()
    return sorted(found.items())


def pair(ip: str, code: int | None, timeout: float = 60.0) -> bool:
    """pair this computer's address with the FM-1 at ip: the code its screen shows, or None: SAVE on its Wi-Fi page"""
    s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    s.bind(("", 0))
    s.settimeout(0.2)
    s.sendto(bytes(INFO), (ip, PORT))              # (any datagram: the FM-1 shows a code and asks for it)
    t_end, t_wake, told = time.monotonic() + timeout, 0.0, False
    try:
        while time.monotonic() < t_end:
            now = time.monotonic()
            if now - t_wake > WAKE_S:
                s.sendto(b"\x00", (ip, PORT))
                t_wake = now
            try:
                data, addr = s.recvfrom(2048)
            except socket.timeout:
                continue
            st = pair_answer(data) if addr[0] == ip else None
            if st is None:
                if addr[0] == ip and data[:1] == b"\xF0":
                    print("already paired")        # (an answer to INFO: this address is taken)
                    return True
                continue
            if st == PAIR_OK:
                print("paired")
                return True
            if st == PAIR_WRONG:
                print("wrong code (after three, the FM-1 shows a new one)")
                code = None
                time.sleep(1.0)                    # (one try a second)
            if code is None:
                if not told:
                    print("on the FM-1: SYSTEM > WI-FI, SAVE lets this computer in "
                          f"(or: fm1_net.py pair {ip} CODE, the code its screen shows)", flush=True)
                told = True
                continue
            s.sendto(frame(WR_PAIR, bytes([code & 0xFF, code >> 8 & 0xFF])), (ip, PORT))
        print("not let in" if told else "no answer from the FM-1 (Wi-Fi joined? WIFI_REMOTE in its build?)")
        return False
    finally:
        s.close()


def resolve(arg: str) -> str:
    """an address as given, or "find": the one FM-1 that answers (exits with a message for none or several)"""
    if arg != "find":
        return arg
    got = find()
    if not got:
        sys.exit(f"no FM-1 answered on UDP {PORT} (Wi-Fi joined? WIFI_REMOTE in its build?)")
    if len(got) > 1:
        sys.exit("more than one FM-1 answered, pick one with --net IP: " + ", ".join(f"{a} ({v})" for a, v in got))
    return got[0][0]


def main() -> None:
    a = sys.argv[1:]
    if a == ["find"]:
        got = find()
        print("\n".join(f"{ip}  {v}" for ip, v in got) if got else f"no FM-1 answered on UDP {PORT}")
    elif len(a) in (2, 3) and a[0] == "pair":
        sys.exit(0 if pair(resolve(a[1]), int(a[2]) if len(a) == 3 else None) else 1)
    else:
        sys.exit(__doc__)


if __name__ == "__main__":
    main()
