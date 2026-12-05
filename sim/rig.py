from __future__ import annotations

import json
import os
import subprocess
import threading
import time
from dataclasses import dataclass, field

from battery import Pack, ocv
from daly_sim import DalyBMS
from inverter import Inverter

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), ".."))
BRIDGE = os.environ.get("BMS_BRIDGE", os.path.join(ROOT, "linux", "build", "bms-bridge"))


@dataclass
class Rig:
    pack: Pack
    channel: str = "vcan0"
    time_scale: float = 30.0
    bridge_args: tuple = ()
    trace: list = field(default_factory=list)

    def __post_init__(self):
        self.lock = threading.Lock()
        self.bms = DalyBMS(self.pack, self.lock)
        self.inverter = Inverter(self.channel)
        self.bridge = subprocess.Popen(
            [BRIDGE, "-c", self.channel, "-u", self.bms.path, *self.bridge_args], stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True
        )
        self.telemetry: list[dict] = []
        self.running = True
        self.t0 = time.monotonic()
        threading.Thread(target=self._read_bridge, daemon=True).start()
        threading.Thread(target=self._physics, daemon=True).start()

    def _read_bridge(self) -> None:
        for line in self.bridge.stdout:
            try:
                self.telemetry.append(json.loads(line))
            except json.JSONDecodeError:
                pass

    def _physics(self) -> None:
        last = time.monotonic()
        while self.running:
            time.sleep(0.05)
            now = time.monotonic()
            dt = (now - last) * self.time_scale
            last = now
            with self.lock:
                pack_ocv = sum(ocv(s) for s in self.pack.cell_soc())
                i = self.inverter.battery_current(pack_ocv, self.pack.r_cell * self.pack.cells)
                self.pack.step(dt, i)
                v = self.pack.cell_v()
                s, _ = self.inverter.snapshot()
                self.trace.append(
                    {
                        "t": now - self.t0,
                        "soc": self.pack.pack_soc() * 100,
                        "cell_max": max(v),
                        "cell_min": min(v),
                        "pack_v": sum(v),
                        "current": self.pack.current_a,
                        "ccl": s.get("ChargeCurrentLimit"),
                        "dcl": s.get("DischargeCurrentLimit"),
                    }
                )

    def wait(self, cond, timeout: float, step: float = 0.1) -> bool:
        end = time.monotonic() + timeout
        while time.monotonic() < end:
            if cond():
                return True
            if self.bridge.poll() is not None:
                raise RuntimeError(f"bridge exited: {self.bridge.stderr.read()}")
            time.sleep(step)
        return False

    def can(self) -> dict:
        return self.inverter.snapshot()[0]

    def close(self) -> None:
        self.running = False
        self.bridge.terminate()
        try:
            self.bridge.wait(3)
        except subprocess.TimeoutExpired:
            self.bridge.kill()
        self.inverter.close()
        self.bms.close()
