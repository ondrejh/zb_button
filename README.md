# Outdoor Zigbee Battery Button

A Zigbee button for outdoors: a XIAO nRF52840 Sense running on 2× lithium AA cells.

Counterpart: the indoor WiFi gong (ESP32-C3 + MAX98357A, ESPHome) is in [wgong/](wgong/README.md).

![First prototype: XIAO nRF52840 Sense on a panel push button](doc/first_prototype.jpg)

*First prototype: XIAO strapped to an industrial push button.*

## Hardware

![Wiring: XIAO nRF52840 Sense, two panel buttons (second optional), 2×AA holder](doc/wiring.png)

*Wiring idea: buttons switch D1/D2 to GND, the 2×AA holder feeds 3V3/GND directly. Source: [doc/wiring.svg](doc/wiring.svg).*

- **Board:** Seeed XIAO nRF52840 Sense
- **Buttons:** waterproof tactile switches to GND, using the internal pull-up: button 1 on **D1** (P0.03), button 2 on **D2** (P0.28)
- **Battery:** 2× AA lithium (Li-FeS2) wired to **3V3 + GND**, not the BAT pads
  - Works down to -40 °C, gives 3.0–3.6 V, and skips the onboard regulator and charger
  - A ~10 µF capacitor across 3V3/GND helps with radio current spikes
  - ⚠️ Don't plug in USB while the battery is connected (power flows back into it)

## Firmware
- **SDK:** nRF Connect SDK (Zephyr) + Nordic Zigbee add-on (ZBOSS)
- **Board target:** `xiao_ble/nrf52840/sense`
- **Starting point:** Nordic's Zigbee **Light Switch** sample, running as a **Sleepy End Device**
- **Behavior:**
  - Button press → send On/Off **Toggle**
  - Battery level read from the nRF's internal VDD measurement (SAADC), reported via the **Power Configuration** cluster
- **Power saving:**
  - Turn IMU power (P1.08) and mic power (P1.10) off
  - Put the QSPI flash into deep power-down
  - Disable logging and UART in the release build
  - Use a long poll interval

## Steps
1. Install nRF Connect SDK and the Zigbee add-on.
2. Build the Light Switch sample for `xiao_ble/nrf52840/sense` and flash it (SWD debugger recommended, or UF2).
3. Remap the button to the chosen GPIO and enable Sleepy End Device mode.
4. Pair it with Zigbee2MQTT or ZHA and check that the toggle works.
5. Add battery reporting.
6. Measure sleep current (target: under 10 µA) and tune it. See [Power measurement](#power-measurement).

## Expected battery life
Years on 2× lithium AA, depending on how often the button is pressed.

## Build & flash

SDK lives in `~/ncs`: nRF Connect SDK v3.4.2 + Zigbee add-on v1.4.1 (Zigbee 3.0),
Zephyr SDK 1.0.1 (ARM toolchain only), Python 3.12 venv.

```sh
source ~/ncs/.venv/bin/activate
export ZEPHYR_BASE=~/ncs/zephyr
west build -b xiao_ble/nrf52840/sense --sysbuild -d build .   # first time
west build -d build                                           # rebuilds
```

This is the low-power build for running on battery: no logging, console, USB serial or asserts.

Output: `build/zb_button/zephyr/zephyr.uf2` (loads at 0x27000, keeps the UF2 bootloader).

Flash over USB:
1. Use a **data** USB-C cable.
2. **Double-tap reset** → a USB drive called `XIAO-SENSE` appears.
3. Copy the file: `cp build/zb_button/zephyr/zephyr.uf2 /media/$USER/XIAO-SENSE/`
4. The board reboots by itself. `/dev/ttyACM0` doesn't appear with this build.

### Debug build
`debug.conf` turns on logging over USB serial and asserts. Not for battery use.

```sh
west build -b xiao_ble/nrf52840/sense --sysbuild -d build_debug . -- -DEXTRA_CONF_FILE=debug.conf
```
Flash `build_debug/zb_button/zephyr/zephyr.uf2` the same way. Logs: `picocom /dev/ttyACM0` (or `screen /dev/ttyACM0 115200`).

## Firmware behavior

| Input / state | Result |
|---|---|
| Not joined | Blue LED blinks, scans all channels 11–26 for an open network |
| Button 1 press (D1 to GND) | ZCL On/Off **Toggle** from endpoint 1 → HA `zha_event` (`endpoint_id: 1`, `command: toggle`), green flash |
| Button 2 press (D2 to GND) | ZCL On/Off **Toggle** from endpoint 2 → HA `zha_event` (`endpoint_id: 2`, `command: toggle`), green flash. No factory reset on this button |
| Hold ≥ 10 s, within 30 s of power-up | Factory reset: leaves the network and starts pairing again. Later holds just ring (Toggle on release), so visitors can't unpair the door bell. To reset: re-insert the batteries (or press reset), then hold 10 s |
| Remove device in ZHA | The device gets a Leave command and starts pairing again by itself |
| Polling | Every 60 s when idle (`SLOW_POLL_MS`), every 1 s for 3 min after joining or a restart and for 15 s after a press. To reach an idle button from ZHA (Identify, reconfigure, remove), press it first |
| Identify from HA | Red LED blinks |
| Battery | VDD measured at boot, every 30 min and 2 s after each press → Power Configuration `BatteryVoltage` + `BatteryPercentageRemaining` (3.0 V = 100 %, 2.4 V = 0 %) |

On USB the board's 3.3 V regulator feeds VDD, so battery reads ~3.3 V / 100 %.

Flash layout (`boards/xiao_ble_nrf52840_sense.overlay`):

| Range | Use |
|---|---|
| 0x00000–0x27000 | MBR + SoftDevice area (untouched) |
| 0x27000–0xE7000 | Application |
| 0xE7000–0xE9000 | Settings |
| 0xE9000–0xF1000 | ZBOSS NVRAM (network keys, survives reflash) |
| 0xF1000–0xF2000 | ZBOSS product config |
| 0xF4000–0x100000 | UF2 bootloader (untouched) |

## Testing with ZHA
1. HA → Settings → Devices → Zigbee → **Add device**, then plug in or reset the XIAO.
2. The device should appear as `DIY zb_button` with a **Battery** sensor.
3. Developer Tools → Events → listen to `zha_event`, press a button → `command: toggle`, `endpoint_id: 1` or `2`.
4. In automations use an **Event** trigger: type `zha_event`, data `device_ieee: <the button's IEEE>`, `endpoint_id: 1` (or `2`), `command: toggle`.
   (ZHA only offers ready-made "device triggers" for devices that have a quirk.)

### Example: button → script (doorbell lights the entry)
Chain: **button press → `zha_event` → automation → script → light**.

1. **Script** with the action, e.g. `switch.turn_on` on the entry light.
2. **Automation**: Event trigger plus a "run script" action:
   ```yaml
   triggers:
     - trigger: event
       event_type: zha_event
       event_data:
         device_ieee: "xx:xx:xx:xx:xx:xx:xx:xx"   # lowercase, from the device's Zigbee info
         endpoint_id: 1                           # 1 = button 1, 2 = button 2
         command: toggle
   actions:
     - action: script.turn_on
       target:
         entity_id: script.your_script
   ```

## Before running on battery (not done yet)
- LEDs: keep only short flashes
- Measure sleep current (procedure below, results still to fill in)

## Power measurement

Use the default (low-power) build, not the debug one.

### Setup (bench PSU 3.0 V on 3V3)
1. Remove the AA cells and **unplug USB**. USB ground is earthed through the PC, so it would bypass the shunt.
2. PSU at 3.00 V with a 50 mA limit. The output must be floating.
3. Wiring:
   ```
   PSU+ ──[DMM µA, with a bypass switch across it]── XIAO 3V3
   PSU− ──[1 Ω shunt]────────────────────────────── XIAO GND
   Scope: ground clip on PSU−, probe on XIAO GND  →  1 mV = 1 mA
   ```
4. **Close the DMM bypass** during boot, rejoin and button presses. On the µA range the meter's burden
   (often ~1 kΩ) browns the board out at mA peaks. Open the bypass only in steady sleep.
5. Scope: probe at 1×, DC coupling, 20 MHz bandwidth limit, high-res/averaging, 1–2 mV/div,
   trigger on a ~2 mV rising edge, single shot.

The DMM measures the sleep floor (5 µA is only 5 µV across 1 Ω). The scope measures each event's charge.
Export a capture as CSV and run `python3 tools/charge.py capture.csv` to get the peak, width and charge in µC.

### Measurements
Lab sheet for the first session (idle current, boot, button press): [doc/power_measurement.md](doc/power_measurement.md).
M2, M3, M5 and M6 (polls, keep-alive, battery report) are left for the long-term test jig.

Start joined to ZHA and idle for more than 3 min after boot (15 s after a press), so the device is out of fast poll. Capture each event at least 3 times.

| # | Event | Tool / timebase | Result |
|---|---|---|---|
| M1 | Sleep floor between polls | DMM µA | I_sleep = ? µA |
| M2 | Slow data poll (every 60 s, `SLOW_POLL_MS`) | Scope, 2–5 ms/div | Q_poll = ? µC, peak ? mA |
| M3 | Keep-alive (60 s), if separate from the polls | Scope | Q_ka = ? µC |
| M4 | Button press: Toggle + ACK + green LED | Scope, 20–100 ms/div | Q_press = ? µC |
| M5 | Fast poll after a press (1 s for 15 s) | Scope | Q_fastpoll = ? µC |
| M6 | Battery report (ADC + report) | Scope, 20 ms/div | Q_batt = ? µC |
| M7 | Boot + rejoin | Scope, 100 ms/div | peak ? mA |

Extra checks: sweep the PSU 3.6 → 3.0 → 2.4 V and watch `BatteryVoltage`/`%` in ZHA, and check I_sleep at both ends.
The bare nRF52840 should sleep at ~2–3 µA. Anything well above that points at the IMU/mic power-off or the QSPI flash deep power-down.

### Budget
```
I_avg = I_sleep + Q_poll/60 s + Q_ka/60 s + Q_batt/1800 s
        + presses_per_day × (Q_press + Q_batt + 15 × Q_fastpoll) / 86400 s
life  ≈ 0.8 × 3000 mAh / I_avg
```
Work it out for 5 and 50 presses a day. If presses dominate, tune the 15 fast polls after each one
(`FAST_POLL_PRESS_MS`) and the LED flash length.
