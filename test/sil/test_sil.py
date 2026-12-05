import csv
import os

from battery import Pack

OUT = os.environ.get("SIL_TRACE_DIR")


def save(rig, name):
    if not OUT:
        return
    os.makedirs(OUT, exist_ok=True)
    with open(os.path.join(OUT, f"{name}.csv"), "w", newline="") as f:
        w = csv.DictWriter(f, fieldnames=list(rig.trace[0]))
        w.writeheader()
        w.writerows(rig.trace)


def test_inverter_sees_pylontech_battery(rig_factory):
    rig = rig_factory(Pack(soc=0.6))
    assert rig.wait(lambda: rig.can().get("ChargeEnable") == 1, 8)
    s = rig.can()
    assert rig.inverter.name == b"PYLON   "
    assert abs(s["ChargeVoltageLimit"] - 55.2) < 0.05
    assert abs(s["DischargeVoltageLimit"] - 46.4) < 0.05
    assert abs(s["SOC"] - 60) <= 1
    assert abs(s["Voltage"] - rig.pack.pack_v()) < 0.2
    assert rig.wait(lambda: rig.telemetry and rig.telemetry[-1]["inverter"], 5)
    assert rig.telemetry[-1]["bad_frames"] == 0


def test_charges_to_full_without_tripping_the_bms(rig_factory):
    rig = rig_factory(Pack(soc=0.85), time_scale=10, bridge_args=("-A", "10"))
    rig.inverter.want_charge_a = 100
    assert rig.wait(lambda: rig.pack.current_a > 85, 12)
    assert rig.wait(lambda: rig.can().get("ChargeEnable") == 0, 240)
    save(rig, "charge")
    peak = max(r["cell_max"] for r in rig.trace)
    assert peak < 3.60, peak
    assert rig.pack.trips == []
    assert rig.pack.charge_mos
    assert rig.pack.pack_soc() > 0.97
    tapering = [r["ccl"] for r in rig.trace if r["ccl"] is not None and 0 < r["ccl"] < 99]
    assert len(tapering) > 3


def test_discharges_to_empty_without_tripping_the_bms(rig_factory):
    rig = rig_factory(Pack(soc=0.08), time_scale=10)
    rig.inverter.want_load_a = 110
    assert rig.wait(lambda: rig.pack.current_a < -100, 12)
    assert rig.wait(lambda: rig.can().get("DischargeEnable") == 0, 120)
    save(rig, "discharge")
    low = min(r["cell_min"] for r in rig.trace)
    assert low > 2.70, low
    assert rig.pack.trips == []
    assert rig.wait(lambda: abs(rig.pack.current_a) < 0.01, 3)


def test_silent_bms_stops_the_inverter_then_recovers(rig_factory):
    rig = rig_factory(Pack(soc=0.5), time_scale=1)
    rig.inverter.want_charge_a = 60
    assert rig.wait(lambda: rig.pack.current_a > 55, 12)
    rig.bms.silent = True
    assert rig.wait(lambda: rig.can().get("AlarmInternalCommFail") == 1, 8)
    s = rig.can()
    assert s["ChargeCurrentLimit"] == 0 and s["DischargeCurrentLimit"] == 0
    assert s["ChargeEnable"] == 0 and s["DischargeEnable"] == 0
    assert rig.wait(lambda: rig.pack.current_a == 0, 2)
    rig.bms.silent = False
    assert rig.wait(lambda: rig.pack.current_a > 55, 10)
    assert rig.can().get("AlarmInternalCommFail") == 0


def test_cold_battery_limits_charging_only(rig_factory):
    rig = rig_factory(Pack(soc=0.5, ambient_c=5), time_scale=1)
    rig.inverter.want_charge_a = 80
    assert rig.wait(lambda: rig.can().get("ChargeEnable") == 1, 8)
    assert rig.wait(lambda: abs(rig.can().get("ChargeCurrentLimit", 0) - 20) < 0.5, 8)
    assert rig.wait(lambda: 19 < rig.pack.current_a <= 20.5, 4)
    with rig.lock:
        rig.pack.ambient_c = -3
    assert rig.wait(lambda: rig.can().get("ChargeEnable") == 0, 6)
    s = rig.can()
    assert s["AlarmLowTemp"] == 1
    assert s["DischargeEnable"] == 1
    assert rig.wait(lambda: rig.can().get("DischargeCurrentLimit") == 120, 8)


def test_bms_overvoltage_fault_reaches_the_inverter(rig_factory):
    rig = rig_factory(Pack(soc=0.6), time_scale=1)
    rig.inverter.want_charge_a = 50
    assert rig.wait(lambda: rig.pack.current_a > 45, 12)
    with rig.lock:
        rig.pack.faults[0] = 0x02
    assert rig.wait(lambda: rig.can().get("ProtCellOverVoltage") == 1, 6)
    assert rig.can()["ChargeEnable"] == 0
    assert rig.wait(lambda: rig.pack.current_a == 0, 2)
    assert rig.can()["DischargeEnable"] == 1


def test_force_charge_request_when_nearly_empty(rig_factory):
    rig = rig_factory(Pack(soc=0.03), time_scale=1)
    assert rig.wait(lambda: rig.can().get("ForceChargeRequest") == 1, 8)
