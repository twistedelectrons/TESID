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

- Flash: `105,900 bytes / 128 KiB` (80.8%)
- RAM: `32,984 bytes` reported by PlatformIO; CPU data uses the 128 KiB DTCM
  region and DMA buffers use a separate AHB SRAM region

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

## Web prototype

The repository also includes a browser-side SID tracker prototype under
`web/` with a WASM bridge under `wasm/`.

Build the WASM module:

```sh
./wasm/build.sh
```

Serve the repository root over HTTP and open `web/index.html`:

```sh
python3 -m http.server 8080
```

The browser prototype uses:

- `App/sid_engine.cpp` for TESID-compatible SID register handling
- `sid_engine_clock_sample()` for sample-stepped rendering
- `wasm/sid_wrapper.cpp` as the Emscripten export layer
- `web/worklet.js` for sample-timestamped event application in the audio thread

## Upload

```sh
pio run -e genericSTM32H7B0RB -t upload
```

For a board wired for R/W, use `pio run -e genericSTM32H7B0RB_rw -t upload`.

## Production flashing

Production TESID devices have no USB port. Flashing requires an `ST-LINK/V2`
or compatible SWD programmer.

With the SID chip notch facing upward, read the TESID programming port from
left to right:

| Position | Board pad | Signal | ST-Link signal |
| --- | --- | --- | --- |
| 1 | TP1 | 3.3 V | VTref |
| 2 | TP3 | SWDIO | SWDIO |
| 3 | TP2 | SWCLK | SWCLK |
| 4 | TP4 | Ground | GND |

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

## STM32 pinout

U2 is the STM32H7B0RBT6 in the LQFP64 package. **U2 pin** is the physical
MCU pin number. **SID pin** is the pin number on the 28-pin host socket.
JP1 covers SID pins 1–14 and JP2 covers SID pins 15–28.

| SID signal | SID pin | Board pad | MCU GPIO | U2 pin |
| --- | ---: | --- | --- | ---: |
| /RES | 5 | JP1.5 | PA7 | 23 |
| Φ2 | 6 | JP1.6 | Unconnected | — |
| R/W | 7 | JP1.7 | PC7 | 38 |
| /CS | 8 | JP1.8 | PC9 | 39 |
| A0 | 9 | JP1.9 | PC0 | 8 |
| A1 | 10 | JP1.10 | PC1 | 9 |
| A2 | 11 | JP1.11 | PC2 | 10 |
| A3 | 12 | JP1.12 | PC3 | 11 |
| A4 | 13 | JP1.13 | PC4 | 24 |
| D0 | 15 | JP2.1 | PB0 | 26 |
| D1 | 16 | JP2.2 | PB1 | 27 |
| D2 | 17 | JP2.3 | PB2 | 28 |
| D3 | 18 | JP2.4 | PB3 | 55 |
| D4 | 19 | JP2.5 | PB4 | 56 |
| D5 | 20 | JP2.6 | PB5 | 57 |
| D6 | 21 | JP2.7 | PB6 | 58 |
| D7 | 22 | JP2.8 | PB7 | 59 |
| EXT IN | 26 | JP2.12 | PA0 (ADC1_INP16) | 14 |
| AUDIO OUT | 27 | JP2.13 | PT8211 analog output | — |

| On-board signal | MCU GPIO | U2 pin | Connection |
| --- | --- | ---: | --- |
| PT8211 word select | PB12 | 33 | U1 WS |
| PT8211 bit clock | PB13 | 34 | U1 BCK |
| PT8211 serial data | PB15 | 36 | U1 DIN |
| SWDIO | PA13 | 45 | TP3 |
| SWCLK | PA14 | 49 | TP2 |
| MCU reset | NRST | 7 | R1/SJ1 junction |
| Optional internal DAC output | PA4 | 20 | Alternate firmware backend, unconnected on production PCB |

PC7 is wired on the R3 layout that includes the R/W trace. Check the board
revision before flashing the R/W build. Older boards can use the default
build or be wired for R/W. EXT IN is available on R2 and later. The firmware
pin definitions are in [Config/tesid_pinmap.h](Config/tesid_pinmap.h).

## TESID parallel transport

TESID captures address/data on `/CS` falling edges.
The default firmware supports write-only operation on boards with R/W unconnected.
TherapSID holds the SID R/W pins at ground.

For a board wired from socket R/W (`JP1.7`) to `PC7` (U2 physical pin 38),
build with `pio run -e genericSTM32H7B0RB_rw`. The host must drive R/W or
tie it low. The firmware disables the internal pull resistors for 5 V
tolerant operation. A wired board running this build also accepts TherapSID's
normal writes.

| Address | Readback |
| --- | --- |
| `0x19` | POTX, fixed `0xFF` |
| `0x1A` | POTY, fixed `0xFF` |
| `0x1B` | OSC3, sampled after each audio block |
| `0x1C` | ENV3, sampled after each audio block |
| All others | `0x00` |

With R/W high and /CS low, TESID drives D0–D7. It releases the bus when
/CS goes high or R/W goes low. This transport requires the host to leave
enough time for the firmware to drive and release the bus. It has no PHI2
qualification. Verify setup time, hold time and bus turnaround on the
target host before relying on readback, particularly on a C64.

Current bring-up behavior:

- the STM32 outputs silence until the first valid SID socket write arrives
- after the first socket write, TESID switches over to live SID register rendering
- one active reSID instance renders to the PT8211 output

## R2 ADC audio input

R2 AUDIO_IN (JP2 pin 12) feeds R5 (22k), the R6/R7 bias divider,
C11 (470pF), D8 rail clamps, then PA0 / ADC1_INP16 (U2 physical pin 14).
The firmware now captures this with TIM3-triggered 12-bit ADC1 and circular
DMA1 Stream0. The 256-byte DMA buffer lives in AHB SRAM at 0x30000000,
not DTCM, with cache maintenance when D-cache is enabled.

The input driver removes DC, scales to signed PCM16 and supplies each sample
to reSID's `SID::input()` before rendering. RES/FILT bit 3 routes EXT IN
through the SID filter; when clear it bypasses the filter. Master volume
still applies, and the normal first-host-write requirement remains.
The web/WASM build retains silence on EXT IN unless a callback is attached.

`SID_PROJECT_AUDIO_INPUT_GAIN_Q8` controls external-input gain before reSID's
mixer/filter. The current value, 384/256 (1.5x, +3.5 dB), recovers part of the
nominal 10.1 dB R5 22k / (R6 20k || R7 20k) attenuation. Both 3.2x and 2x trials
clipped with the connected source, so the default retains more headroom. This
is separate from output trim. DC removal, PCM scaling and gain use wide
arithmetic and saturate at
the signed PCM16 rails. It restores level but cannot restore analog signal
quality lost to attenuation. Stronger sources or high filter resonance may
require a lower input gain.

The nominal rate is 48 kHz. With the existing 64 MHz HSI clock, the PT8211
integer divider produces approximately 47.619 kHz; the ADC timer follows that
actual divider to avoid input/output clock drift. H7B0's fixed ADC /2 divider
is accounted for: acquisition is 387.5 cycles at 32 MHz (about 12.1 us).
PT8211 now uses continuous circular DMA1 Stream1 with two 64-frame halves in
AHB SRAM and explicit cache cleaning. DMA1 Stream0 remains dedicated to ADC1.
The output produces about 744 half-buffer interrupts per second, replacing
about 95,238 individual 16-bit transfer interrupts per second. SID bus capture
retains the higher interrupt priority. Audible quality still needs a listening test.

The input driver exposes sample/error/overrun/underrun getters for instrumentation.
In a debugger, inspect its file-local `samples`, `error`, `overruns`, and
`underruns` variables (unused getters may be removed by the linker). Startup
initialization failures enter Error_Handler. Input buffer overflow can occur
while waiting for the first host write; compare counter increments during
active playback when diagnosing performance.
Input level diagnostics are `input_clipped_samples` (digital input saturation),
`input_peak_abs` (peak after input gain), and `adc_rail_samples` (consumed ADC
samples at 0 or 4095). They reset at initialization. Check output clipping
separately because the filter, voices and output trim can raise the final level.

The 1.5x input-gain build was flashed and verified through ST-LINK. In the
final 20-second observation, input clipping and ADC rail counters stayed at 0,
with a recorded input peak of 28,224/32,768. Output underruns and bus-capture
drops stayed at 0; the startup input-underrun count remained unchanged at 128.
Output samples stayed silent and the host master-volume register read 0 at the
end of that window, so this observation validates input capture/headroom, not
audible output level. The user identified the Apollo source as unusually hot;
future gain calibration should use a known signal level rather than increasing
attenuation to accommodate that particular source setting.

Build with `pio run`; flash with `pio run -t upload` after SWD connects.
Platform/framework/compiler versions are pinned to the locally validated set.
Host routing regression test:

```sh
clang++ -std=c++17 -O2 -IApp -IConfig -IThirdParty/reSID/classic_0_16 \
  '-DVERSION="test"' tests/ext_input.cpp App/sid_engine.cpp \
  ThirdParty/reSID/classic_0_16/*.cpp -o /tmp/tesid-ext-input-test
/tmp/tesid-ext-input-test
```

Input gain regression test (including large DC steps and saturation boundaries):

```sh
clang++ -std=c++17 -O2 -IDrivers -IConfig tests/input_gain.cpp -o /tmp/tesid-input-gain-test
/tmp/tesid-input-gain-test
```

### First-note performance fix

Audio service renders at most one 64-frame block per main-loop pass. Previously,
refill continued until the output ring was full; if rendering fell behind the
interrupt-driven consumer, that loop could indefinitely starve SID bus polling.
Startup still prefills a bounded number of blocks. The build uses `-O2` instead
of `-Os`, without fast-math or changes to the SID sample rate.

DWT cycle timing is enabled in setup. Inspect `g_audio_output.render_last_cycles`,
`render_max_cycles`, `rendered_frames`, and `service_calls` in a debugger.
At 64 MHz, a 64-frame block at the actual PT8211 rate has about 86,016 CPU cycles
available, including interrupt overhead. Compare active-note timing and output
underrun increments with this budget. Target validation is required before
claiming that this fixes sustained playback performance. PT8211 DMA faults
are handled in the main loop rather than restarting transfers inside an ISR.

The capture driver records `g_capture_high_water` (peak queued SID writes),
`g_dropped_writes`, and `g_captured_writes`. Also inspect
`g_sid_engine.instances[0].dropped_writes` to distinguish capture overflow from
the engine's write queue. Debug symbols are included without increasing flash
usage. These file-local variables live in GDB's `(anonymous namespace)`.

On-board validation, 2026-10-19: flash verification passed; continuous DMA and
ADC capture advanced while the CPU ran without debugger halts. During a roughly
two-second live interval, 873 SID writes were processed, capture queue peak was
2, both write-drop counters remained 0, output underruns remained 0, and ADC,
I2S and DMA reported no errors. Rendering was about 38,240 cycles (0.60 ms),
with a recorded peak of 39,697 cycles (0.62 ms) against the 86,016-cycle block
budget. After more than two minutes, 57,493 host writes had been captured with no
dropped writes, no output underruns and no ADC/I2S/DMA errors; capture queue
peak remained 2. The maximum render time had risen to 54,974 cycles (0.86 ms)
as the host state changed, still below the 86,016-cycle budget. This was
available host traffic, not the tester's complex song.

Writes are still drained in order at audio block boundaries, without per-write
playback timestamps. This change addresses scheduling starvation and transport
overhead; it does not establish cycle-accurate replay of dense SID streams.
Replay the reported complex song and compare counter increments before and
after to validate the remaining worst-case behavior.

### Output level trim

`SID_PROJECT_AUDIO_OUTPUT_GAIN_Q8` sets output gain after reSID rendering and
before PT8211/DAC conversion: 256 = unity; the current 362 setting is +3 dB.
This is an initial adjustment for the reported ARMSID level difference, not
an exact calibration from Ableton's pan position. Firmware saturates at the
PCM16 rails instead of wrapping; louder patches can still clip at this gain.
Inspect `g_audio_output.output_clipped_samples` and `output_peak_abs` over SWD.
The master volume and filter behavior inside reSID are unchanged.

The measured pre-adjustment peak of the available sound was 16,853/32,768
(about -5.8 dBFS), leaving room for this trial gain. Compare the same patch and
note at centered pan using interface meters to choose a final trim. Test with
all three voices and high resonance before treating the setting as calibrated.

Gain arithmetic regression test:

```sh
clang++ -std=c++17 -O2 -IDrivers tests/output_gain.cpp -o /tmp/tesid-output-gain-test
/tmp/tesid-output-gain-test
```

### R2 programming ground issue

In the supplied R2 schematic and board, TP4 is the only contact on `DGND`;
that net has no traces or polygons and is separate from MCU `VSS`.
Use JP1 pin 14 (VSS) for ST-LINK ground, or physically bridge TP4 to VSS.
SWCLK is TP2 (U2 pin 49), SWDIO is TP3 (U2 pin 45), and NRST is
U2 pin 7 / the R1-SJ1 junction. The generic EAGLE symbol's port labels
around VCAP/SWD do not match H7B0; verify physical pad numbers against the
[STM32H7B0 datasheet](https://www.st.com/resource/en/datasheet/stm32h7b0vb.pdf).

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
