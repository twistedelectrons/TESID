//  ---------------------------------------------------------------------------
//  This file is part of reSID, a MOS6581 SID emulator engine.
//  Copyright (C) 2004  Dag Lem <resid@nimrod.no>
//
//  This program is free software; you can redistribute it and/or modify
//  it under the terms of the GNU General Public License as published by
//  the Free Software Foundation; either version 2 of the License, or
//  (at your option) any later version.
//
//  This program is distributed in the hope that it will be useful,
//  but WITHOUT ANY WARRANTY; without even the implied warranty of
//  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
//  GNU General Public License for more details.
//
//  You should have received a copy of the GNU General Public License
//  along with this program; if not, write to the Free Software
//  Foundation, Inc., 59 Temple Place, Suite 330, Boston, MA  02111-1307  USA
//  ---------------------------------------------------------------------------
//
//  TESID local modification, 2026-04-22:
//  - Added runtime-selectable alternate waveform paths for saw, triangle,
//    pulse, and noise.

#define __WAVE_CC__
#include "wave.h"

const reg8 WaveformGenerator::nes_triangle_sequence[32] = {
  15, 14, 13, 12, 11, 10, 9, 8,
  7, 6, 5, 4, 3, 2, 1, 0,
  0, 1, 2, 3, 4, 5, 6, 7,
  8, 9, 10, 11, 12, 13, 14, 15
};

const reg12 WaveformGenerator::nes_triangle_tnd_dac[16] = {
  0, 319, 630, 934,
  1231, 1521, 1805, 2082,
  2353, 2619, 2878, 3132,
  3380, 3624, 3862, 4095
};

const unsigned short WaveformGenerator::sine_triangle_quarter[257] = {
  0, 13, 25, 38, 50, 63, 75, 88,
  100, 113, 126, 138, 151, 163, 176, 188,
  201, 213, 226, 238, 251, 263, 276, 288,
  301, 313, 325, 338, 350, 363, 375, 387,
  400, 412, 424, 436, 449, 461, 473, 485,
  498, 510, 522, 534, 546, 558, 570, 582,
  595, 607, 619, 630, 642, 654, 666, 678,
  690, 702, 714, 725, 737, 749, 760, 772,
  784, 795, 807, 818, 830, 841, 853, 864,
  876, 887, 898, 910, 921, 932, 943, 954,
  965, 976, 988, 999, 1009, 1020, 1031, 1042,
  1053, 1064, 1074, 1085, 1096, 1106, 1117, 1127,
  1138, 1148, 1159, 1169, 1179, 1190, 1200, 1210,
  1220, 1230, 1240, 1250, 1260, 1270, 1280, 1289,
  1299, 1309, 1319, 1328, 1338, 1347, 1357, 1366,
  1375, 1385, 1394, 1403, 1412, 1421, 1430, 1439,
  1448, 1457, 1466, 1475, 1483, 1492, 1500, 1509,
  1517, 1526, 1534, 1543, 1551, 1559, 1567, 1575,
  1583, 1591, 1599, 1607, 1615, 1622, 1630, 1637,
  1645, 1652, 1660, 1667, 1674, 1682, 1689, 1696,
  1703, 1710, 1717, 1724, 1730, 1737, 1744, 1750,
  1757, 1763, 1769, 1776, 1782, 1788, 1794, 1800,
  1806, 1812, 1818, 1824, 1829, 1835, 1840, 1846,
  1851, 1857, 1862, 1867, 1872, 1877, 1882, 1887,
  1892, 1897, 1902, 1906, 1911, 1915, 1920, 1924,
  1928, 1932, 1937, 1941, 1945, 1949, 1952, 1956,
  1960, 1963, 1967, 1970, 1974, 1977, 1980, 1984,
  1987, 1990, 1993, 1995, 1998, 2001, 2004, 2006,
  2009, 2011, 2013, 2016, 2018, 2020, 2022, 2024,
  2026, 2028, 2029, 2031, 2033, 2034, 2036, 2037,
  2038, 2039, 2040, 2041, 2042, 2043, 2044, 2045,
  2046, 2046, 2047, 2047, 2047, 2048, 2048, 2048,
  2048
};

bool WaveformGenerator::saw_sine_enabled = false;
bool WaveformGenerator::triangle_nes_enabled = SID_PROJECT_NES_TRIANGLE_DEFAULT != 0u;
bool WaveformGenerator::pulse_big_enabled = false;
bool WaveformGenerator::noise_nes_enabled = false;

// ----------------------------------------------------------------------------
// Constructor.
// ----------------------------------------------------------------------------
WaveformGenerator::WaveformGenerator()
{
  sync_source = this;

  set_chip_model(MOS6581);

  reset();
}


// ----------------------------------------------------------------------------
// Set sync source.
// ----------------------------------------------------------------------------
void WaveformGenerator::set_sync_source(WaveformGenerator* source)
{
  sync_source = source;
  source->sync_dest = this;
}


// ----------------------------------------------------------------------------
// Set chip model.
// ----------------------------------------------------------------------------
void WaveformGenerator::set_chip_model(chip_model model)
{
  if (model == MOS6581) {
    wave__ST = wave6581__ST;
    wave_P_T = wave6581_P_T;
    wave_PS_ = wave6581_PS_;
    wave_PST = wave6581_PST;
  }
  else {
    wave__ST = wave8580__ST;
    wave_P_T = wave8580_P_T;
    wave_PS_ = wave8580_PS_;
    wave_PST = wave8580_PST;
  }
}

void WaveformGenerator::use_waveform_alternates(reg8 alternates)
{
  saw_sine_enabled = (alternates & SID_PROJECT_TESID_WAVEFORM_ALT_SAW_SINE) != 0u;
  triangle_nes_enabled = (alternates & SID_PROJECT_TESID_WAVEFORM_ALT_TRIANGLE_NES) != 0u;
  pulse_big_enabled = (alternates & SID_PROJECT_TESID_WAVEFORM_ALT_SQUARE_BIG) != 0u;
  noise_nes_enabled = (alternates & SID_PROJECT_TESID_WAVEFORM_ALT_NOISE_NES) != 0u;
}

void WaveformGenerator::update_pulse_swarm_spread()
{
  const reg32 spread = ((reg32)(pw & 0x0fffu)*(reg32)freq) >> 16;
  pulse_swarm_spread = spread < freq ? spread : 0u;
}


// ----------------------------------------------------------------------------
// Register functions.
// ----------------------------------------------------------------------------
void WaveformGenerator::writeFREQ_LO(reg8 freq_lo)
{
  freq = freq & 0xff00 | freq_lo & 0x00ff;
  update_pulse_swarm_spread();
}

void WaveformGenerator::writeFREQ_HI(reg8 freq_hi)
{
  freq = (freq_hi << 8) & 0xff00 | freq & 0x00ff;
  update_pulse_swarm_spread();
}

void WaveformGenerator::writePW_LO(reg8 pw_lo)
{
  pw = pw & 0xf00 | pw_lo & 0x0ff;
  update_pulse_swarm_spread();
}

void WaveformGenerator::writePW_HI(reg8 pw_hi)
{
  pw = (pw_hi << 8) & 0xf00 | pw & 0x0ff;
  update_pulse_swarm_spread();
}

void WaveformGenerator::writeCONTROL_REG(reg8 control)
{
  waveform = (control >> 4) & 0x0f;
  ring_mod = control & 0x04;
  sync = control & 0x02;

  reg8 test_next = control & 0x08;

  // Test bit set.
  // The accumulator and the shift register are both cleared.
  // NB! The shift register is not really cleared immediately. It seems like
  // the individual bits in the shift register start to fade down towards
  // zero when test is set. All bits reach zero within approximately
  // $2000 - $4000 cycles.
  // This is not modeled. There should fortunately be little audible output
  // from this peculiar behavior.
  if (test_next) {
    accumulator = 0;
    pulse_swarm_accumulator_low = 0;
    pulse_swarm_accumulator_high = 0;
    shift_register = 0;
    nes_noise_register = 1;
  }
  // Test bit cleared.
  // The accumulator starts counting, and the shift register is reset to
  // the value 0x7ffff8.
  // NB! The shift register will not actually be set to this exact value if the
  // shift register bits have not had time to fade to zero.
  // This is not modeled.
  else if (test) {
    shift_register = 0x7ffff8;
    nes_noise_register = 1;
  }

  test = test_next;

  // The gate bit is handled by the EnvelopeGenerator.
}

reg8 WaveformGenerator::readOSC()
{
  return output() >> 4;
}

// ----------------------------------------------------------------------------
// SID reset.
// ----------------------------------------------------------------------------
void WaveformGenerator::reset()
{
  accumulator = 0;
  pulse_swarm_accumulator_low = 0;
  pulse_swarm_accumulator_high = 0;
  pulse_swarm_spread = 0;
  shift_register = 0x7ffff8;
  nes_noise_register = 1;
  freq = 0;
  pw = 0;

  test = 0;
  ring_mod = 0;
  sync = 0;

  msb_rising = false;
}
