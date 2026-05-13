# Hardware Plan

This note captures the current production `TESID` hardware direction for use
from `therapSid`.

Production MCU: `STM32H7B0RBT6` in `LQFP-64`.

Production firmware builds as `genericSTM32H7B0RB`.

TESID uses the socket-side parallel SID bus. `therapSid` drives normal SID
address/data lines and TESID samples the socket `/CS` edge.

The production code-level mapping is implemented in `Config/tesid_pinmap.h`.

Sources:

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

The STM32 captures address/data on the `/CS` falling edge.

## Recommended socket wiring

- `STM32 PB0..PB7` -> SID socket `D0..D7`
- `STM32 PC0..PC4` -> SID socket `A0..A4`
- `STM32 PC9` -> SID socket `/CS`
- `STM32 PA7` -> SID socket `/RES`
- `STM32 GND` -> socket ground

## Audio output

The production audio path is external digital audio through `PT8211`.

- `STM32 PB12` -> `PT8211 WS/LRCK`
- `STM32 PB13` -> `PT8211 BCK`
- `STM32 PB15` -> `PT8211 DIN`

Notes:

- AC-couple the PT8211 analog outputs through DC-blocking capacitors.
- The output stage should provide the final SID-ish level/impedance shaping.

## Clock, power, and programming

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

## Electrical notes

- `FT` pins on the STM32 are `5 V` tolerant only as digital pins.
- Do not enable analog mode on incoming SID bus pins.
- Disable internal pull-up and pull-down resistors on incoming `5 V` lines.
- Direct hookup is acceptable for bring-up if the STM32 is powered before the
  `5 V` host starts driving the bus.
- Small series resistors such as `100-220 ohm` on the SID bus inputs are
  reasonable cheap protection.
- For final hardware, buffering or bus isolation is still worth considering if
  power-up order can vary.
- Re-check every selected `RBT6` SID input pin against the datasheet's
  `5 V`-tolerant pin table before PCB release.
