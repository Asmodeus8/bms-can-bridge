# BMS CAN bridge

[![ci](https://github.com/Asmodeus8/bms-can-bridge/actions/workflows/ci.yml/badge.svg)](https://github.com/Asmodeus8/bms-can-bridge/actions/workflows/ci.yml)

ESP32 firmware that lets a hybrid inverter manage a lithium battery with a cheap Daly BMS as if it were a Pylontech pack.

Most hybrid inverters can run a lithium battery properly (live charge and discharge current limits, state of charge, protection flags) only when the battery speaks a protocol they know over CAN, usually Pylontech's. Daly BMS boards, common in DIY and locally assembled 48 V packs, only have a UART. Without a bridge the inverter falls back to fixed voltage set points and guesses the state of charge from voltage, and the BMS cuts the pack off with its MOSFETs whenever something goes wrong. The bridge reads the BMS every 150 ms, works out safe limits itself, and sends the inverter a full Pylontech frame set every second.

![Simulated charge to full and discharge to empty](docs/sil-charge-discharge.png)

*From the system-test suite: the real bridge binary on a virtual CAN bus, with a 16-cell LFP battery model, a Daly BMS emulator and an inverter emulator in the loop. The charge limit tapers as the highest cell climbs and charging ends after the constant-voltage stage. The discharge limit tapers to zero as the lowest cell approaches 2.85 V. In both runs the bridge ends the charge or discharge before the BMS has to trip.*

## What it does

| | |
|---|---|
| **BMS side** | Daly UART protocol, 9600 8N1: pack voltage, current and SOC (`0x90`), min/max cell (`0x91`), temperatures (`0x92`), MOSFET state (`0x93`), status (`0x94`), fault bitmap (`0x98`). Checksums, range checks, resync after line noise. |
| **Inverter side** | Pylontech CAN at 500 kbit/s: limits `0x351`, SOC/SOH `0x355`, measurements `0x356`, protection and alarm flags `0x359`, charge/discharge requests `0x35C`, name `0x35E`. Watches the inverter's `0x305` heartbeat. |
| **Charge limit** | Full current up to 3.40 V on the highest cell, linear taper to zero at 3.55 V. The charge also ends after the pack has held the charge voltage limit (CVL) at under 5 % of max current for 60 s. It stays off until the pack has discharged to below 95 % SOC. |
| **Discharge limit** | Full current down to 3.05 V on the lowest cell, linear taper to zero at 2.85 V, latched until it recovers above 3.15 V |
| **Temperature** | Charging capped to 20 % of max below 10 °C and stopped below 0 °C or above 45 °C. Discharging stopped below −10 °C or above 55 °C. |
| **Faults** | Daly level-1 faults become Pylontech alarms and level-2 faults become protections. Over-voltage and charge over-current stop charging, under-voltage and discharge over-current stop discharging, and temperature faults stop both. |
| **Fail-safe** | If SOC, cell or temperature data is older than 5 s, both limits go to zero and the comm-fail alarm is raised, so the inverter stops using the battery |
| **Smoothing** | Limits rise at most 20 A/s and fall instantly |
| **Telemetry** | Optional Wi-Fi/MQTT: full state as JSON on `bms/bridge/state`, and SOC on `gridnest/site/soc` so [gridnest](https://github.com/Asmodeus8/gridnest) can shed loads on battery level |

## How it's built

```
components/bmscore   portable C11: daly.c · pylon.c · limits.c · bridge.c   (no ESP-IDF or OS calls)
firmware/            ESP-IDF v6 app: TWAI driver, UART, task watchdog, status LED, Wi-Fi/MQTT
linux/               the same core on SocketCAN + a serial port, for testing and Raspberry Pi use
sim/                 battery model, Daly BMS emulator, inverter emulator, Pylontech DBC
test/unit            Unity tests for the core, run with ASan + UBSan
test/sil             system tests: the real Linux bridge binary on vcan0 against the emulators
```

All the logic lives in `bmscore`. It takes the time as an argument, so every timer, ramp and stale-data rule is unit-tested without sleeping. A wraparound test starts the clock 4 s before the 32-bit millisecond counter overflows. The ESP32 and Linux builds are thin wrappers: one loop that reads the UART, drains received CAN frames, sends the next BMS poll, and transmits the frame set when it's due.

On the ESP32 the TWAI receive callback runs in IRAM and only copies frames into a queue. Transmit buffers stay alive until the hardware has sent them. If the controller goes bus-off it recovers on its own, at most once every 2 s. A 5 s task watchdog resets the chip if the loop ever stalls.

![Wiring](docs/wiring.svg)

## Tests

**30 unit tests** (`make -C test/unit test`, built with `-Wall -Wextra -Werror -Wconversion` and AddressSanitizer + UBSan):

- Daly: exact request bytes, parsing of every frame type, negative (discharge) current, bad checksum, wrong address, out-of-range values, resync after garbage, `0xA5` start bytes inside a payload
- Pylontech: exact bytes of every frame, round trip, saturation instead of wraparound on out-of-range values
- Limits: ramp up and instant drop, taper near full and empty, full and empty latches with hysteresis, end of charge in the constant-voltage stage and its timer reset, temperature windows, fault mapping, MOSFETs off, stale data, force-charge request
- Bridge: polling order, one frame set per second, stale after 5 s, inverter heartbeat timeout, 32-bit timer wraparound, JSON telemetry

**7 system tests** (`pytest test/sil`) run the compiled Linux binary on a virtual CAN bus. The battery model is 16 LFP cells with a ±3 % capacity spread and a real LFP open-circuit voltage curve. The Daly emulator answers over a pseudo-terminal, and it trips its MOSFETs at 3.65 V or 2.70 V like the real board. The inverter emulator decodes the frames with `cantools` from `sim/pylontech.dbc` and obeys the limits, including its own constant-voltage stage:

| Scenario | Checks |
|---|---|
| Inverter sees a Pylontech battery | `PYLON` name, CVL 55.2 V, DVL 46.4 V, SOC and pack voltage match the battery |
| Charge to full at 100 A | highest cell stays under 3.60 V, the BMS never trips, the charge limit tapers, charging ends above 97 % |
| Discharge to empty at 110 A | lowest cell stays above 2.70 V, the BMS never trips, the inverter stops drawing |
| BMS goes silent | comm-fail alarm and zero limits within 5 s, the inverter stops, normal operation resumes when the BMS answers again |
| Cold battery | 5 °C caps charging at 20 A and −3 °C stops it, while discharge stays at 120 A |
| BMS over-voltage fault | the protection flag reaches the inverter, charging stops, discharging continues |
| Nearly empty | force-charge request bit set below 5 % |

CI runs both suites and builds the firmware for the ESP32, the ESP32 with Wi-Fi/MQTT, and the ESP32-C6. It uploads the flashable binaries and the system-test traces.

## Build and flash

```sh
cd firmware
idf.py set-target esp32
idf.py menuconfig          # BMS CAN bridge: cells, current limits, pins, Wi-Fi/MQTT
idf.py build flash monitor
```

On a Raspberry Pi or any Linux machine with a CAN interface:

```sh
make -C linux
sudo ip link set can0 up type can bitrate 500000
./linux/build/bms-bridge -c can0 -u /dev/ttyUSB0 -n 16 -C 100 -D 120
```

Run the system tests locally (Linux, or Docker with `--privileged`):

```sh
sudo ip link add dev vcan0 type vcan && sudo ip link set up vcan0
pip install -r sim/requirements.txt
make -C linux && pytest test/sil
```

## License

MIT
