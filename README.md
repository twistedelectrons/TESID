# STM32H7 SID Engine Skeleton

This firmware project targets the `STM32H7B0VBT6` and is intended to host a
SID emulation core for an open-source embedded hardware synth.

It is not a C64 emulator and not a SID file player. Another device,
`therapSid`, is expected to generate SID register writes on the normal SID
socket bus. This firmware samples the shared address/data bus on each socket's
`/CS` edge, runs the SID audio engine, and outputs mono audio through the
configured audio output backend.

## Current status

- One socket-side SID target with one active reSID instance
- `ThirdParty/reSID/classic_0_16/` contains the active classic reSID 0.16-style
  core imported from Debian's `goattracker` source package
- `App/sid_engine.cpp` wraps that classic core behind the project-local C API
- Incoming SID writes are queued and drained during audio rendering
- Both `6581` and `8580` models are compiled in and can be switched at runtime
- `Drivers/sid_bus_gpio.cpp` is the active socket-side parallel bus capture path
- `Drivers/sid_bus_spi.cpp` remains in-tree as an abandoned transport experiment
- `Drivers/audio_output.cpp` runs a timer-driven `DAC1_OUT1` mono output path
- Production `STM32H7B0RBT6` upload uses ST-Link
- The `STM32H7B0VBT6` proof-of-concept target still has USB auto-DFU upload
  support

Current production `STM32H7B0RBT6` build size:

- Flash: about `82 KB / 128 KB`
- RAM: about `31 KB / 1.4 MB`

## Source layout

- `src/`
  STM32/board-specific entry and heartbeat LED
- `App/`
  Firmware-facing SID/audio interfaces and the project-local SID wrapper
- `Config/`
  Shared compile-time configuration values and pin maps
- `Drivers/`
  STM32 SID transport and audio output drivers
- `ThirdParty/reSID/`
  Imported third-party GPL reSID code, kept isolated from board code
- `HARDWARE_PLAN.md`
  Current TESID wiring plan and analog-output notes
- `TherapSID_spi.patch`
  Historical host-side patch for the abandoned SPI probe/send experiment

## Build

```sh
pio run -e genericSTM32H7B0RB
```

## Upload

Production `STM32H7B0RBT6` upload is:

```sh
pio run -e genericSTM32H7B0RB -t upload
```

### Production flashing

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

The proof-of-concept `STM32H7B0VBT6` upload path is custom:

1. The host-side script looks for the running firmware's USB CDC port.
2. It sends `dfu\n` at `115200`.
3. The firmware jumps into the STM32 ROM DFU bootloader.
4. The script waits for the STM32 DFU device `0483:df11`.
5. `dfu-util` flashes the new image to `0x08000000:leave`.

Run that path with:

```sh
pio run -e genericSTM32H7B0VB -t upload
```

If the automatic handoff fails, the recovery path is still:

1. Hold `BOOT`
2. Tap `RST`
3. Keep `BOOT` held for about 1 second
4. Release `BOOT`
5. Run `pio run -t upload` again

On the proof-of-concept USB diagnostics build, `KEY` held for about 2 seconds
from running firmware also forces DFU. This is disabled in the production
`STM32H7B0RBT6` build.

## Runtime model switching

When `TESID_ENABLE_USB_DIAGNOSTICS=1`, the firmware accepts runtime SID model
commands over USB CDC. This is disabled in the production `STM32H7B0RBT6`
build, because the production device has no USB port.

- `model?` or `sidmodel?`
  prints the active model
- `model 6581`
  switches to the `6581` model immediately
- `model 8580`
  switches to the `8580` model immediately

The same path is intended to be reused later by `therapSid` preset or control
messages, so model selection is not tied to reflashing.

Socket-side runtime model changes now also accept the ARMSID-compatible config
subset used by `therapSid`:

- `31='D'`, `30='I'`, `29='S'` enters config mode
- `31='6'`, `30='E'` selects `6581`
- `31='8'`, `30='E'` selects `8580`
- `29=0` exits config mode

Real-time SID model switching from `therapSid` requires `therapSid` firmware
`4.0` or newer.

## Runtime waveform options

With `TESID_ENABLE_USB_DIAGNOSTICS=1`, USB CDC commands can also switch
TESID-only alternate waveform modes:

- `wavealt saw|tri|square|noise on|off|toggle`
  controls the saw-to-sine, triangle-to-NES, square-to-big-square, and
  noise-to-NES alternates
- `wavealt?`
  prints the current alternate mask in readable form

Combined SID waveforms, sync, and ring modulation stay on the imported classic
reSID path.

Real-time waveform alternative switching from `therapSid` requires `therapSid`
firmware `4.0` or newer.

## TESID Parallel Transport

The active transport is the normal SID socket bus:

- shared `A0..A4`, `D0..D7`, and `/RES`
- socket `/CS` on `STM32 PC9` selects TESID
- `PA4 / DAC1_OUT1` outputs the mono mix

`PHI2` is wired but is not currently used as the write strobe; firmware captures
address/data on `/CS` falling edges.

Current host-side model:

- TESID is driven from the normal SID socket bus
- one external `/CS` selects the chip replacement

## Hardware plan

The current recommended wiring for `therapSid` is in `HARDWARE_PLAN.md`.

The short version is:

- shared socket `A0..A4` -> `STM32 PC4, PC5, PC8, PC10, PC11`
- shared socket `D0..D7` -> `STM32 PD0, PD1, PD2, PD4, PD5, PD7, PD8, PD9`
- shared socket `/RES` -> `STM32 PA7`
- socket `/CS` -> `STM32 PC9`
- audio -> `PA4 / DAC1_OUT1`

Current TESID bring-up behavior:

- the STM32 outputs silence until the first valid SID socket write arrives
- after the first socket write, TESID switches over to live SID register rendering
- one active reSID instance renders to the DAC output

The current code-level pin map lives in `Config/tesid_pinmap.h`.

## GPL and third-party code

TESID firmware is distributed under the GNU General Public License, version 2
or later. See `LICENSE` and `COPYRIGHT.md`.

The SID core in this tree is `reSID`, imported as third-party GPL-licensed code
and kept isolated under `ThirdParty/reSID/`.

The active firmware image links the classic reSID 0.16-style core under
`ThirdParty/reSID/classic_0_16/`. A newer upstream reSID snapshot is also
vendored under `ThirdParty/reSID/upstream/`, but that modern snapshot does not
fit the current flash budget of this `STM32H7B0VBT6` target as imported.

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
