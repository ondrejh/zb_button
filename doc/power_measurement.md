# Power measurement: lab sheet

Date: ______  Firmware: default (low-power) build, v1.1.0  Supply: bench PSU 3.00 V on 3V3

## Checklist

### Setup
- [ ] AA cells removed, USB unplugged
- [ ] PSU set to 3.00 V with a 50 mA limit **before** connecting. Output floating
- [ ] PSU+ → DMM (µA range) → 3V3, with the DMM bypass **closed**
- [ ] PSU− → 1 Ω → GND. Scope ground on PSU−, probe on board GND, set to 1×
- [ ] Scope: DC, 20 MHz BW limit, hi-res/avg, 2 mV/div, trigger rising at 2 mV, single

### 1. Boot + rejoin (scope, bypass closed)
- [ ] Scope at 100 ms/div, arm single, then switch on the PSU
- [ ] Save the CSV. Check that the board rejoins (no blue blinking) and a press shows in ZHA

### 2. Button press (scope, bypass closed)
- [ ] Wait more than 3 min after boot, or 15 s after the last press (out of fast poll)
- [ ] Scope at 20 ms/div (the LED flash is 100 ms), arm, press button 1
- [ ] Save the CSV. Repeat 3×

### 3. Idle current (DMM)
- [ ] Wait more than 15 s after the last press (3 min after boot)
- [ ] Open the bypass. Read the minimum stable value between polls (a poll every 60 s makes the reading jump briefly)
- [ ] Take 3 readings, then repeat at 3.6 V and 2.4 V
- [ ] Close the bypass before pressing the button again

### After
- [ ] `python3 tools/charge.py <csv>` on each capture
- [ ] Fill in the table below

## Results

| Quantity | Expected | Measured | Note / CSV |
|---|---|---|---|
| I_idle @ 3.0 V | 2–5 µA (target < 10) | | |
| I_idle @ 3.6 V | ≈ same | | |
| I_idle @ 2.4 V | ≈ same | | |
| Boot + rejoin: peak | 5–15 mA (< 50 mA) | | |
| Boot + rejoin: duration | 0.5–3 s | | |
| Boot + rejoin: charge | 1–5 mC | | |
| Press: peak | 5–15 mA | | |
| Press: radio charge (without the LED) | 30–80 µC | | |
| Press: green LED (100 ms) | 1–3 mA → 100–300 µC | | |
| Press: total charge | 150–400 µC | | |

The expected values are rough estimates for an nRF52840 at 3.0 V with DC/DC on. They are there to catch gross errors.
The polls and battery reports are not measured this time. The test jig will cover them.
