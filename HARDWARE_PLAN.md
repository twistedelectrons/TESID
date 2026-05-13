# Hardware Plan

This note captures the current hardware direction for the custom `TESID` PCB
driven from `therapSid`.

Committed custom-board MCU: `STM32H7B0RBT6` in `LQFP-64`.

Production firmware now builds as `genericSTM32H7B0RB` for the `STM32H7B0RBT6`.
The original `FK7B0M1-VBT6` (`STM32H7B0VBT6`) proof-of-concept target remains
available as `genericSTM32H7B0VB`.

This revision uses the socket-side parallel SID bus. `therapSid` drives normal
SID address/data lines and TESID samples the socket `/CS` edge.

The POC and production code-level mappings are implemented in
`Config/tesid_pinmap.h`.

Sources:

- Zephyr board docs:
  https://docs.zephyrproject.org/latest/boards/fanke/fk7b0m1_vbt6/doc/index.html
- STM32H7B0 datasheet:
  https://www.st.com/resource/en/datasheet/stm32h7b0vb.pdf
- ST GPIO note:
  https://www.st.com/resource/en/application_note/an4899-stm32-microcontroller-gpio-configuration-for-hardware-settings-and-lowpower-consumption-stmicroelectronics.pdf
- ATmega1284P datasheet:
  https://www.microchip.com/content/dam/mchp/documents/OTH/ProductDocuments/DataSheets/doc8059.pdf

## Active transport

The active firmware transport is a parallel SID socket bus:

- `A0..A4` connect to the SID address pins
- `D0..D7` connect to the SID data pins
- `/RES` connects to the SID reset pin
- `/CS` selects TESID

`PHI2` is wired but not used as the firmware write strobe. The STM32 captures
address/data on the `/CS` falling edge.

## Future TESID presence detect

For a later custom TESID PCB revision, reserve a passive hardware signature so
`therapSid` can detect `TESID` at boot and only expose TESID-only features
when the replacement actually supports them.

Preferred direction:

- use weak resistor coding on selected SID address lines
- have the AVR sample that pattern during early boot before it starts driving
  the SID bus or clock
- treat this as a board-level capability probe, not an audio/protocol guess

Avoid using `PHI2` as the primary detect strap if the address-bus signature is
available, because the address lines give a cleaner multi-bit identity pattern
without touching the live clock output.

## Recommended socket wiring

- `STM32 PB0..PB7` -> SID socket `D0..D7`
- `STM32 PC0..PC4` -> SID socket `A0..A4`
- `STM32 PC9` -> SID socket `/CS`
- `STM32 PA7` -> SID socket `/RES`
- `STM32 GND` -> socket ground

## Audio output

The committed audio path is external digital audio through `PT8211`, not the
STM32 internal DAC.

- `STM32 PB12` -> `PT8211 WS/LRCK`
- `STM32 PB13` -> `PT8211 BCK`
- `STM32 PB15` -> `PT8211 DIN`

Notes:

- AC-couple the PT8211 analog outputs through DC-blocking capacitors.
- The output stage should provide the final SID-ish level/impedance shaping.
- The old `PA4 / DAC1_OUT1` path is POC/legacy only.

## Clock, Power, and Programming

- Use a `24 MHz` HSE crystal/oscillator plan.
- All STM32 `VDD` pins require `3.3 V`; `VDDA` should be tied to the same
  `3.3 V` rail for the minimal single-supply board, with local analog
  decoupling.
- Tie all `VSS`/`VSSA` pins to board ground.
- Fit required `VCAP` capacitors per the STM32H7B0 datasheet.
- The SID socket provides regulated `5 V`; derive `3.3 V` locally for the STM32
  and other `3.3 V` logic.
- Use SWD as the normal programming/debug path.
- A full reset button is optional if board space is tight; a small reset-to-GND
  solder jumper/pad is acceptable for recovery.

## POC PT8211 Wiring

The current `FK7B0M1-VBT6` proof-of-concept has PT8211 wired as:

- `PB12` -> `WS/LRCK`
- `PB13` -> `BCK`
- `PB15` -> `DIN`

This POC mapping is already reflected in `Config/tesid_pinmap.h`.

## Reserved board resources

Avoid these board-connected pins unless you intentionally repurpose them:

- `PA11`, `PA12`: USB
- `PC1`: blue LED
- `PC13`: `KEY` button
- `PA15`, `PB3`, `PB4`, `PB5`: SPI NOR flash
- `PB6`, `PB2`, `PD11`, `PD12`, `PE2`, `PD13`: QuadSPI NOR flash

## Electrical notes

- `FT` pins on the STM32 are `5 V` tolerant only as digital pins
- do not enable analog mode on incoming SID bus pins
- disable internal pull-up and pull-down resistors on incoming `5 V` lines
- direct hookup is acceptable for bring-up if the STM32 is powered before the
  `5 V` host starts driving the bus
- small series resistors such as `100-220 ohm` on the SID bus inputs are
  reasonable cheap protection
- for final hardware, buffering or bus isolation is still worth considering if
  power-up order can vary
- Re-check every selected `RBT6` SID input pin against the datasheet's
  `5 V`-tolerant pin table before PCB release.

## Legacy note

The earlier SPI transport experiment is still present in the tree, but
`Drivers/sid_bus_gpio.cpp` is now the active socket-side bus path.
