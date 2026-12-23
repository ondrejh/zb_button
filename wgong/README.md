# WiFi gong (wgong)

The indoor counterpart for the [Zigbee door button](../README.md): an ESP32-C3 + MAX98357A I2S amp + speaker
running ESPHome. Home Assistant listens for the button's `zha_event` and tells the gong which chime to play.
The chimes are stored in the gong's flash, so playback starts immediately and doesn't depend on HA media streaming.

| Button | Chime |
|---|---|
| Button 1 (endpoint 1) | `sounds/chime1.wav`: two-note ding-dong |
| Button 2 (endpoint 2) | `sounds/chime2.wav`: three rising notes |

## Hardware

![Wiring: ESP32-C3 SuperMini, MAX98357A I2S amp, speaker, 5 V USB adapter](doc/wiring.png)

*Boards seen from the component side. Pin order can differ between board makers, so wire by the pin labels, not by position.
Source: [doc/wiring.svg](doc/wiring.svg).*

- **ESP32-C3 SuperMini** (or ESP32-C3-DevKitM-1)
- **MAX98357A** I2S class-D amp breakout
- **Speaker:** 4–8 Ω, ~3 W
- **Power:** 5 V USB adapter, ≥1 A

| MAX98357A | ESP32-C3 |
|---|---|
| VIN | 5V |
| GND | GND |
| LRC | GPIO3 |
| BCLK | GPIO4 |
| DIN | GPIO5 |
| SD | GPIO10 (high = amp on, low = shutdown, so there's no hiss between rings) |
| GAIN | not connected = 9 dB · to GND = 12 dB · 100 kΩ to GND = 15 dB · to VIN = 6 dB · 100 kΩ to VIN = 3 dB |

- Speaker goes across **OUT+ / OUT−**. Neither output may touch GND (it's a bridge-tied output).
- The pins avoid the C3's strapping pins (GPIO2/9) and USB (GPIO18/19). GPIO8 is the onboard LED, used as the status LED.
- Optional: 470 µF across the amp's VIN/GND if you hear pops on loud chimes or the board resets.
- Too loud or distorted? Lower the volume in HA, or the GAIN setting. Too quiet? Tie GAIN to GND (12 dB), or through 100 kΩ to GND (15 dB).

![Prototype](doc/prototype.jpg)

## Firmware (ESPHome)

```sh
cd wgong
cp secrets.yaml.example secrets.yaml   # fill in WiFi, and api_key from: openssl rand -base64 32
esphome run wgong.yaml                 # first time over USB-C, then over WiFi (OTA)
```

The config was checked with ESPHome 2026.12 (`esphome config` / `esphome compile`). Notes:
- The ESP32-C3 has no PSRAM, so the media player buffer is set small (`buffer_size: 8000`) and the audio is 16 kHz mono.
- OTA uses the same encryption key as the API.
- With no WiFi, the gong opens a fallback AP `wgong fallback` with a captive portal.

## Home Assistant

1. HA finds the gong (Settings → Devices → ESPHome). Add it and paste `api_key`.
2. Once the device is connected, the `esphome.wgong_ring` action shows up in HA.
3. Test with the **Ring 1** / **Ring 2** buttons on the device page, or Developer tools → Actions → `esphome.wgong_ring`, `sound: 2`.
4. Add the automation from [`ha/doorbell_automation.yaml`](ha/doorbell_automation.yaml) and replace `device_ieee` with the
   door button's IEEE address (Devices → the button → Zigbee info).

Entities: media player **Gong** (volume, mute), buttons **Ring 1**, **Ring 2**, **Restart**, sensor **WiFi signal**.
The media player can also play anything HA sends it (TTS, other media), as long as it's 16 kHz-friendly.

## Own sounds

Replace `sounds/chime1.wav` / `chime2.wav` with your own files: **WAV, 16-bit, mono, 16 kHz**, a few seconds long
(each second is ~32 kB of flash). Convert with:

```sh
ffmpeg -i input.mp3 -ac 1 -ar 16000 -sample_fmt s16 sounds/chime1.wav
```

To regenerate the built-in chimes: `python3 tools/make_chimes.py` (stdlib only; edit the notes at the bottom of the script).
