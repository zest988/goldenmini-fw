# GoldenMini firmware

Open firmware for the **ATS Mini V4** (ESP32-S3 + SI4732), built on the MIT-licensed
[ATS Mini firmware](https://github.com/esp32-si4732/ats-mini) (see `README-upstream.md`)
and extended with a browser receiver modelled on the GOLDENRADIO MINI feature set.
It needs no licence or activation.

## What it adds

Open **http://&lt;radio-ip&gt;/rx** (or `http://192.168.4.1/rx` on the radio's own Wi-Fi):

| Feature | Where it runs |
|---|---|
| Radio audio streamed to the phone, sampled on **GPIO11** at 12 kHz | radio → browser |
| Live spectrum + waterfall, tap to tune (USB/LSB), mode/band/bandwidth/volume controls | browser |
| **FT8 / FT4** decoding ([ft8_lib](https://github.com/kgoba/ft8_lib), MIT) with spot map and distances | radio |
| **WSPR** decoding (own decoder: sync search, Fano, type-1 messages) | radio |
| **JS8** (JS8Call Normal) decoding: heartbeats, CQs, directed messages and text, own decoder on the ft8_lib waterfall | radio |
| **SSTV** Martin M1/M2, Scottie S1/S2 with VIS auto-start | browser |
| **WEFAX** 120/90/60 LPM with start/stop tones, phasing, slant and edge adjust | browser |
| Decode log export: `/api/log.csv` (FT8/FT4/WSPR) and `/api/log.txt` (CW/RTTY/PSK31/NAVTEX) | radio |
| World MAP of decoded stations (radio screen and /rx), land from Natural Earth (public domain) | radio + browser |
| Phone-to-radio clock sync (needed for FT8/WSPR without internet) | radio |
| Speaker off while listening on the phone, GPIO11 WAV capture (`/rx.wav?s=10`) | radio |

FT8/FT4/WSPR need USB mode, which uses the SSB patch the firmware already loads.

## Build

GitHub Actions builds every push (`.github/workflows/build.yml`). Download the
artifact for your board from the run:

* `ospi` – ATS Mini with octal PSRAM (most V4 units, ESP32-S3 N16R8)
* `qspi` – boards with quad PSRAM

Flash `ats-mini.ino.merged.bin` at offset `0x0` (esptool, or https://espressif.github.io/esptool-js/), or
upload `*-ota.bin` from the radio's **Update** page once this firmware is installed.

The receiver page is edited in `web/rx.html`; run `python3 tools/embed_page.py`
to regenerate `ats-mini/PageRx.h`.

## Going back

Keep your full flash backup. Restore it with
`esptool.py --chip esp32s3 write_flash 0x0 backup.bin`.

## Licences of bundled data

* Country flags (`ats-mini/Flags.h`) come from [flag-icons](https://github.com/lipis/flag-icons), MIT
  (`tools/flag-icons-LICENSE.txt`); regenerate with `tools/make_flags.py`.
* The JS8 word dictionary (`ats-mini/src/js8/js8_words.h`, the 32,768 most frequent words) is taken from
  [JS8Call](https://github.com/js8call/js8call), GPL-3.0. Firmware binaries that include it are
  therefore distributed under GPL-3.0. The JS8 decoder itself is original code;
  regenerate the tables with `tools/make_js8_tables.py`.
