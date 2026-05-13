# TESID Firmware

TESID is a drop-in SID replacement firmware for the production
`STM32H7B0RBT6` hardware.

It is not a C64 emulator and not a SID file player. `therapSid` generates SID
register writes on the normal SID socket bus. TESID samples the shared
address/data bus on the socket `/CS` edge, runs the SID audio engine, and
outputs mono audio through the PT8211 audio output.

## Current status

- Production target: `STM32H7B0RBT6`
- PlatformIO environment: `genericSTM32H7B0RB`
- Upload/programming path: ST-Link over SWD
- One socket-side SID target with one active reSID instance
- `ThirdParty/reSID/classic_0_16/` contains the active classic reSID 0.16-style
  core imported from Debian's `goattracker` source package
- `App/sid_engine.cpp` wraps that classic core behind the project-local C API
- Incoming SID writes are queued and drained during audio rendering
- Both `6581` and `8580` models are compiled in and can be switched at runtime
- TESID waveform alternatives can be switched at runtime from `therapSid`
- `Drivers/sid_bus_gpio.cpp` is the active socket-side parallel bus capture path
- `Drivers/audio_output.cpp` outputs mono audio through PT8211

Current production build size:

- Flash: about `82 KB / 128 KB`
- RAM: about `31 KB / 1.4 MB`

## Source layout

- `src/`
  STM32 production entry point and clock setup
- `App/`
  Firmware-facing SID/audio interfaces and the project-local SID wrapper
- `Config/`
  Shared compile-time configuration values and production pin map
- `Drivers/`
  STM32 SID bus capture and audio output drivers
- `ThirdParty/reSID/`
  Imported third-party GPL reSID code, kept isolated from board code
- `HARDWARE_PLAN.md`
  Production TESID wiring plan and hardware notes

## Build

```sh
pio run -e genericSTM32H7B0RB
```

## Upload

```sh
pio run -e genericSTM32H7B0RB -t upload
```

## Production flashing

Production TESID devices have no USB port. Flashing requires an `ST-LINK/V2`
or compatible SWD programmer.

With the SID chip notch facing upward, read the TESID programming port from
left to right:

| Pin | Signal | ST-Link signal |
| --- | --- | --- |
| 1 | `VDD` / `3.3V` | `VTref` / `3.3V` reference |
| 2 | `DATA` | `SWDIO` |
| 3 | `CLOCK` | `SWCLK` |
| 4 | `GROUND` | `GND` |

Use `3.3V` only; do not connect `5V` to this header. The pads use `2.54 mm`
spacing, so pogo pins soldered to perfboard can be used as a solderless
programming adapter.

## Runtime SID model switching

TESID accepts the ARMSID-compatible socket-side config subset used by
`therapSid`:

- `31='D'`, `30='I'`, `29='S'` enters config mode
- `31='6'`, `30='E'` selects the `6581` model
- `31='8'`, `30='E'` selects the `8580` model
- `29=0` exits config mode

Real-time SID model switching from `therapSid` requires `therapSid` firmware
`4.0` or newer.

## Runtime waveform alternatives

TESID supports four TESID-only waveform alternatives:

- saw to sine
- triangle to NES-style stepped triangle
- square/pulse to big-square swarm
- noise to NES-style 15-bit LFSR noise

Combined SID waveforms, sync, and ring modulation stay on the imported classic
reSID path.

Real-time waveform alternative switching from `therapSid` requires `therapSid`
firmware `4.0` or newer.

## TESID parallel transport

The active transport is the normal SID socket bus:

- shared socket `A0..A4` -> `STM32 PC0..PC4`
- shared socket `D0..D7` -> `STM32 PB0..PB7`
- shared socket `/RES` -> `STM32 PA7`
- socket `/CS` -> `STM32 PC9`
- audio -> `PT8211` on `PB12`, `PB13`, and `PB15`

TESID captures address/data on `/CS` falling edges.

Current bring-up behavior:

- the STM32 outputs silence until the first valid SID socket write arrives
- after the first socket write, TESID switches over to live SID register rendering
- one active reSID instance renders to the PT8211 output

The current production pin map lives in `Config/tesid_pinmap.h`.

## GPL and third-party code

TESID firmware is distributed under the GNU General Public License, version 2
or later. See `LICENSE` and `COPYRIGHT.md`.

The SID core in this tree is `reSID`, imported as third-party GPL-licensed code
and kept isolated under `ThirdParty/reSID/`.

The active firmware image links the classic reSID 0.16-style core under
`ThirdParty/reSID/classic_0_16/`. A newer upstream reSID snapshot is also
vendored under `ThirdParty/reSID/upstream/`, but that modern snapshot does not
fit the current flash budget of this `STM32H7B0RBT6` target as imported.

Project hygiene for that import:

- preserve upstream copyright notices
- preserve upstream license headers
- include the GPL license text in the tree
- keep `THIRD_PARTY_NOTICES.md` aligned with vendored third-party code
- keep board-specific code out of `ThirdParty/reSID/`
- record any local changes in `ThirdParty/reSID/README.import`
- keep the project-local wrapper in `App/` so the rest of the firmware does not
  depend directly on reSID internals
- publish the corresponding source when distributing TESID firmware binaries;
  see `SOURCE_DISTRIBUTION.md`

This README is informational only and not legal advice.
