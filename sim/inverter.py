from __future__ import annotations

import os
import threading
import time

import can
import cantools

DBC = cantools.database.load_file(os.path.join(os.path.dirname(__file__), "pylontech.dbc"))
NAMES = {0x351: "BMS_Limits", 0x355: "BMS_SOC", 0x356: "BMS_Measure", 0x359: "BMS_Flags", 0x35C: "BMS_Request"}


class Inverter:
    def __init__(self, channel: str = "vcan0"):
        self.bus = can.Bus(interface="socketcan", channel=channel, receive_own_messages=False)
        self.lock = threading.Lock()
        self.state: dict = {}
        self.last_rx = 0.0
        self.frames = 0
        self.name = b""
        self.want_charge_a = 0.0
        self.want_load_a = 0.0
        self.running = True
        self.heartbeat = True
        threading.Thread(target=self._rx, daemon=True).start()
        threading.Thread(target=self._tx, daemon=True).start()

    def _rx(self) -> None:
        while self.running:
            msg = self.bus.recv(0.2)
            if msg is None:
                continue
            if msg.arbitration_id == 0x35E:
                self.name = bytes(msg.data)
                continue
            name = NAMES.get(msg.arbitration_id)
            if not name:
                continue
            decoded = DBC.decode_message(name, msg.data, decode_choices=False)
            with self.lock:
                self.state.update(decoded)
                self.last_rx = time.monotonic()
                self.frames += 1

    def _tx(self) -> None:
        n = 0
        while self.running:
            if self.heartbeat:
                data = DBC.encode_message("Inverter_Heartbeat", {"Counter": n % 256})
                try:
                    self.bus.send(can.Message(arbitration_id=0x305, data=data, is_extended_id=False))
                except can.CanError:
                    pass
                n += 1
            time.sleep(1.0)

    def snapshot(self) -> dict:
        with self.lock:
            return dict(self.state), self.last_rx

    def battery_current(self, pack_ocv: float, r_pack: float) -> float:
        s, last = self.snapshot()
        if not s or time.monotonic() - last > 5.0:
            return 0.0
        if self.want_charge_a > 0:
            if not s.get("ChargeEnable"):
                return 0.0
            i = min(self.want_charge_a, max(0.0, s["ChargeCurrentLimit"]))
            cv = max(0.0, (s["ChargeVoltageLimit"] - pack_ocv) / r_pack)
            return min(i, cv)
        if self.want_load_a > 0:
            if not s.get("DischargeEnable"):
                return 0.0
            return -min(self.want_load_a, max(0.0, s["DischargeCurrentLimit"]))
        return 0.0

    def close(self) -> None:
        self.running = False
        time.sleep(0.25)
        self.bus.shutdown()
