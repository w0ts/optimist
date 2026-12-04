#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""An FM-1's editor SysEx over the Wi-Fi (fm1-base's device/net_sysex.c, the builder's WIFI_REMOTE): UDP port 21928, a
request one datagram (F0 .. F7), the replies a byte stream in datagrams of up to 512 bytes that this joins and cuts at
F0 / F7. The FM-1 answers the network only while no computer has it on USB.
  fm1_net.py find                 the FM-1s answering on the network (a broadcast of the editor's INFO)
  fm1_drive.py --net IP|find ...  fm1_drive's steps over the network (fm1_drive.py uses NetIn / NetOut below)
NetIn and NetOut stand in for python-rtmidi's MidiIn and MidiOut, with what fm1_drive.py calls of them."""
import socket
import sys
import threading
import time

PORT = 21928
INFO = [0xF0, 0x7D, 0x46, 0x4C, 0x01, 0xF7]       # the editor's INFO (site/EDITOR_PROTOCOL.md): every Optimist answers it


class NetLink:
    """one UDP socket to one FM-1: frames out, the reply stream joined into frames in"""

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
        self.thread = threading.Thread(target=self._rx, daemon=True)
        self.thread.start()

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
            for b in data:
                if b == 0xF0:
                    self.buf = [b]                  # (a frame cut short before it: dropped here)
                elif self.buf:
                    self.buf.append(b)
                    if b == 0xF7:
                        self._deliver(self.buf)
                        self.buf = []

    def _deliver(self, frame: list[int]) -> None:
        cb = self.callback
        if cb:
            cb((frame, 0.0), None)
        else:
            with self.lock:
                self.frames.append(frame)

    def send(self, frame: list[int]) -> None:
        self.sock.sendto(bytes(frame), (self.ip, PORT))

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
    """(address, the INFO reply's version string) of each FM-1 answering a broadcast of INFO"""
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
        if addr[0] not in found and data[:1] == b"\xF0":
            txt = bytes(b for b in data[5:40] if 0x20 <= b < 0x7F).decode("ascii", "replace")
            found[addr[0]] = txt.split("  ")[0]
    s.close()
    return sorted(found.items())


def resolve(arg: str) -> str:
    """an address as given, or "find": the one FM-1 that answers (exits with a message for none or several)"""
    if arg != "find":
        return arg
    got = find()
    if not got:
        sys.exit(f"no FM-1 answered on UDP {PORT} (Wi-Fi joined? WIFI_REMOTE in its build? USB unplugged from computers?)")
    if len(got) > 1:
        sys.exit("more than one FM-1 answered, pick one with --net IP: " + ", ".join(f"{a} ({v})" for a, v in got))
    return got[0][0]


def main() -> None:
    if sys.argv[1:] != ["find"]:
        sys.exit(__doc__)
    got = find()
    print("\n".join(f"{a}  {v}" for a, v in got) if got else f"no FM-1 answered on UDP {PORT}")


if __name__ == "__main__":
    main()
