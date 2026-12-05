from __future__ import annotations

import os
import struct
import termios
import threading
import time
import tty

from battery import Pack

START, BMS = 0xA5, 0x01


def checksum(b: bytes) -> int:
    return sum(b) & 0xFF


def frame(cmd: int, data: bytes) -> bytes:
    body = bytes([START, BMS, cmd, 8]) + data.ljust(8, b"\0")
    return body + bytes([checksum(body)])


class DalyBMS:
    def __init__(self, pack: Pack, lock: threading.Lock):
        self.pack = pack
        self.lock = lock
        self.master, slave = os.openpty()
        tty.setraw(self.master)
        attrs = termios.tcgetattr(slave)
        tty.setraw(slave)
        termios.tcsetattr(slave, termios.TCSANOW, attrs)
        self.path = os.ttyname(slave)
        self._slave = slave
        self.silent = False
        self.requests = 0
        self.running = True
        self.thread = threading.Thread(target=self._loop, daemon=True)
        self.thread.start()

    def reply(self, cmd: int) -> bytes | None:
        p = self.pack
        with self.lock:
            v = p.cell_v()
            if cmd == 0x90:
                pv = round(p.pack_v() * 10)
                cur = 30000 + round(p.current_a * 10)
                return frame(cmd, struct.pack(">HHHH", pv, pv, cur, round(p.pack_soc() * 1000)))
            if cmd == 0x91:
                hi, lo = max(v), min(v)
                return frame(cmd, struct.pack(">HBHB", round(hi * 1000), v.index(hi) + 1, round(lo * 1000), v.index(lo) + 1))
            if cmd == 0x92:
                tmax, tmin = p.temp_c()
                return frame(cmd, bytes([round(tmax) + 40, 1, round(tmin) + 40, 2]))
            if cmd == 0x93:
                state = 1 if p.current_a > 0.5 else (2 if p.current_a < -0.5 else 0)
                mah = round(sum(p.q) / p.cells * 1000)
                return frame(cmd, bytes([state, p.charge_mos, p.discharge_mos, 0]) + struct.pack(">I", mah))
            if cmd == 0x94:
                return frame(cmd, bytes([p.cells, 2, 0, 0, 0]) + struct.pack(">H", 42))
            if cmd == 0x98:
                return frame(cmd, bytes(p.faults))
        return None

    def _loop(self) -> None:
        buf = b""
        while self.running:
            try:
                chunk = os.read(self.master, 64)
            except OSError:
                time.sleep(0.01)
                continue
            buf += chunk
            while len(buf) >= 13:
                i = buf.find(bytes([START, 0x40]))
                if i < 0:
                    buf = b""
                    break
                buf = buf[i:]
                if len(buf) < 13:
                    break
                req, buf = buf[:13], buf[13:]
                if checksum(req[:12]) != req[12]:
                    continue
                self.requests += 1
                if self.silent:
                    continue
                out = self.reply(req[2])
                if out:
                    time.sleep(0.008)
                    os.write(self.master, out)

    def close(self) -> None:
        self.running = False
        os.close(self.master)
        os.close(self._slave)
