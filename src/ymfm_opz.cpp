// BSD 3-Clause License
//
// Copyright (c) 2021, Aaron Giles
// All rights reserved.
//
// Redistribution and use in source and binary forms, with or without
// modification, are permitted provided that the following conditions are met:
//
// 1. Redistributions of source code must retain the above copyright notice, this
//    list of conditions and the following disclaimer.
//
// 2. Redistributions in binary form must reproduce the above copyright notice,
//    this list of conditions and the following disclaimer in the documentation
//    and/or other materials provided with the distribution.
//
// 3. Neither the name of the copyright holder nor the names of its
//    contributors may be used to endorse or promote products derived from
//    this software without specific prior written permission.
//
// THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS"
// AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
// IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
// DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT HOLDER OR CONTRIBUTORS BE LIABLE
// FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL
// DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR
// SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER
// CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY,
// OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
// OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.

#include "ymfm_opz.h"
#include "ymfm_fm.ipp"

#define TEMPORARY_DEBUG_PRINTS (0)

//
// OPZ (aka YM2414)
//
// This chip is not officially documented as far as I know. What I have
// comes from this site:
//
//    http://sr4.sakura.ne.jp/fmsound/opz.html
//
// and from reading the TX81Z operator manual, which describes how a number
// of these new features work.
//
// OPZ appears be bsaically OPM with a bunch of extra features.
//
// For starters, there are two LFO generators, which operate identically.
// Each channel has one PM and one AM sensitivity, as on the OPM, and a bit
// for each that picks the LFO it applies to. The two "sync" bits of $1B
// restart the LFOs at the moment they are written; a key on does not.
//
// At the channel level, there is an additional 8-bit control for how fast the
// total levels move. A total level written with bit 7 clear applies at once;
// one written with bit 7 set is approached by 1/8 of a step every (control + 1)
// samples, as on the YM2164.
//
// At the operator level, there are a number of extra features. First, there
// are 8 different waveforms to choose from. These are different than the
// waveforms introduced in the OPL2 and later chips.
//
// Second, each operator has a "reverb" rate, which replaces its decay,
// sustain and release rates once the envelope of operator 4 has gone down
// to -12dB or -18dB (selectable). It stays in use until a key on of operator
// 1 or 2 (for these two), or of operator 3 or 4 (for the others). A slow rate
// produces a sort of faux reverb effect.
//
// The envelope generator also supports a 2-bit shift value, which can be
// used to reduce the effect of the envelope attenuation. It divides the
// lowest level as well, so an operator with a shift of 1 to 3 does not go
// silent after a key off; it stays at -48, -24 or -12dB.
//
// Two volumes, in $1C and $1E, add to the attenuation of every operator that
// has a sensitivity for them. Each channel takes one of the two. They move
// to a new value in small steps.
//
// OPZ supports a "fixed frequency" mode for each operator, with a 3-bit
// range and 4-bit frequency value, plus a 1-bit enable. Not sure how that
// works at all, so it's not implemented.
//
// There are also several mystery fields in the operators which I have no
// clue about: "fine" (4 bits) and "eg_shift" (2 bits). eg_shift is some
// kind of envelope generator effect, but how it works is unknown.
//
// Also, according to the site above, the panning controls are changed from
// OPM, with a "mono" bit and only one control bit for the right channel.
// Current implementation is just a guess.
//

namespace ymfm
{

//*********************************************************
//  OPZ REGISTERS
//*********************************************************

//-------------------------------------------------
//  opz_registers - constructor
//-------------------------------------------------

opz_registers::opz_registers() :
	m_lfo_counter{ 0, 0 },
	m_noise_lfsr(1),
	m_noise_counter(0),
	m_noise_state(0),
	m_noise_lfo(0),
	m_lfo_am{ 0, 0 },
	m_volume{ 0, 0 },
	m_volume_counter(0)
{
	// create the waveforms
	for (uint32_t index = 0; index < WAVEFORM_LENGTH; index++)
		m_waveform[0][index] = abs_sin_attenuation(index) | (bitfield(index, 9) << 15);

	// we only have the diagrams to judge from, but suspecting waveform 1 (and
	// derived waveforms) are sin^2, based on OPX description of similar wave-
	// forms; since our sin table is logarithmic, this ends up just being
	// 2*existing value
	uint16_t zeroval = m_waveform[0][0];
	for (uint32_t index = 0; index < WAVEFORM_LENGTH; index++)
		m_waveform[1][index] = std::min<uint16_t>(2 * (m_waveform[0][index] & 0x7fff), zeroval) | (bitfield(index, 9) << 15);

	// remaining waveforms are just derivations of the 2 main ones
	for (uint32_t index = 0; index < WAVEFORM_LENGTH; index++)
	{
		m_waveform[2][index] = bitfield(index, 9) ? zeroval : m_waveform[0][index];
		m_waveform[3][index] = bitfield(index, 9) ? zeroval : m_waveform[1][index];
		m_waveform[4][index] = bitfield(index, 9) ? zeroval : m_waveform[0][index * 2];
		m_waveform[5][index] = bitfield(index, 9) ? zeroval : m_waveform[1][index * 2];
		m_waveform[6][index] = bitfield(index, 9) ? zeroval : m_waveform[0][(index * 2) & 0x1ff];
		m_waveform[7][index] = bitfield(index, 9) ? zeroval : m_waveform[1][(index * 2) & 0x1ff];
	}

	// create the LFO waveforms; AM in the low 8 bits, PM in the upper 8
	// the steps are those of YM2414-LLE; see current_lfo_pm() for what a
	// negative PM stands for
	for (uint32_t index = 0; index < LFO_WAVEFORM_LENGTH; index++)
	{
		// waveform 0 is a sawtooth
		uint8_t am = index ^ 0xff;
		uint8_t pm = index;
		m_lfo_waveform[0][index] = am | (pm << 8);

		// waveform 1 is a square wave
		am = bitfield(index, 7) ? 0 : 0xff;
		pm = am ^ 0x80;
		m_lfo_waveform[1][index] = am | (pm << 8);

		// waveform 2 is a triangle wave
		am = bitfield(index, 7) ? (index << 1) : (((index ^ 0xff) << 1) | 1);
		pm = bitfield(index, 6) ? am : ~am;
		m_lfo_waveform[2][index] = am | (pm << 8);

		// waveform 3 is noise; it is filled in dynamically
		m_lfo_waveform[3][index] = 0;
	}
}


//-------------------------------------------------
//  reset - reset to initial state
//-------------------------------------------------

void opz_registers::reset()
{
	std::fill_n(&m_total_level[0], OPERATORS, 0);
	std::fill_n(&m_regdata[0], REGISTERS, 0);
	std::fill_n(&m_phase_substep[0], OPERATORS, 0);
	m_volume[0] = m_volume[1] = 0;
	m_volume_counter = 0;
}


//-------------------------------------------------
//  ch_key_code - return the key code of the
//  channel; while bit 2 of $0A is clear, bits 1-0
//  of $30-$37 move it up 1 (01), down 2 (10) or
//  down 1 (11) semitones, skipping the unused note
//  codes and stopping at the ends of the range, as
//  the key code adder of nukeykt's YM2414-LLE does
//-------------------------------------------------

uint32_t opz_registers::ch_key_code(uint32_t choffs) const
{
	uint32_t kc = byte(0x28, 0, 7, choffs);
	uint32_t km0 = byte(0x30, 0, 1, choffs);
	uint32_t km1 = byte(0x30, 1, 1, choffs);
	if (byte(0x0a, 2, 1) != 0 || (km0 | km1) == 0)
		return kc;

	// 7-bit addend: +1 for 01, -3 for 10, -2 for 11 (-1 on odd note codes);
	// then 1 more when bit 1 of the note code is set, to step over the gaps
	// in the note codes
	uint32_t add = ((km0 & km1) << 1) | ((km0 ^ km1) | (km0 & bitfield(kc, 0)));
	if (km1 != 0)
		add |= 0x7c;
	uint32_t sum = kc + add + bitfield(kc, 1);

	// the carry out of bit 6 tells an overflow from a borrow
	if (km1 != 0)
		return bitfield(sum, 7) ? (sum & 0x7f) : 0;
	return bitfield(sum, 7) ? 0x7f : sum;
}


//-------------------------------------------------
//  save_restore - save or restore the data
//-------------------------------------------------

void opz_registers::save_restore(ymfm_saved_state &state)
{
	state.save_restore(m_lfo_counter);
	state.save_restore(m_lfo_am);
	state.save_restore(m_noise_lfsr);
	state.save_restore(m_noise_counter);
	state.save_restore(m_noise_state);
	state.save_restore(m_noise_lfo);
	state.save_restore(m_total_level);
	state.save_restore(m_regdata);
	state.save_restore(m_phase_substep);

	// the noise waveform is filled in as the LFO runs
	state.save_restore(m_lfo_waveform[3]);

	state.save_restore(m_volume);
	state.save_restore(m_volume_counter);
}


//-------------------------------------------------
//  operator_map - return an array of operator
//  indices for each channel; for OPZ this is fixed
//-------------------------------------------------

void opz_registers::operator_map(operator_mapping &dest) const
{
	// Note that the channel index order is 0,2,1,3, so we bitswap the index.
	//
	// This is because the order in the map is:
	//    carrier 1, carrier 2, modulator 1, modulator 2
	//
	// But when wiring up the connections, the more natural order is:
	//    carrier 1, modulator 1, carrier 2, modulator 2
	static const operator_mapping s_fixed_map =
	{ {
		operator_list(  0, 16,  8, 24 ),  // Channel 0 operators
		operator_list(  1, 17,  9, 25 ),  // Channel 1 operators
		operator_list(  2, 18, 10, 26 ),  // Channel 2 operators
		operator_list(  3, 19, 11, 27 ),  // Channel 3 operators
		operator_list(  4, 20, 12, 28 ),  // Channel 4 operators
		operator_list(  5, 21, 13, 29 ),  // Channel 5 operators
		operator_list(  6, 22, 14, 30 ),  // Channel 6 operators
		operator_list(  7, 23, 15, 31 ),  // Channel 7 operators
	} };
	dest = s_fixed_map;
}


//-------------------------------------------------
//  extended_bits - return the bits of a register
//  that the YM2151 does not have; they are only
//  taken while bit 0 of $15 is set (YM2414-LLE,
//  and for $40-$5F, $80-$9F and $C0-$DF a real
//  YM2414); the TX81Z sets it at power on
//-------------------------------------------------

static uint8_t extended_bits(uint32_t index)
{
	if (index >= 0x40)
	{
		static const uint8_t s_operator_bits[6] = { 0x80, 0x00, 0x20, 0x60, 0x20, 0x00 };
		return s_operator_bits[(index >> 5) - 2];
	}
	if (index >= 0x38)
		return 0x8c;
	if (index == 0x16 || index == 0x17 || index == 0x1c || index == 0x1e)
		return 0xff;
	return (index == 0x1b) ? 0x3c : 0x00;
}


//-------------------------------------------------
//  write - handle writes to the register array
//-------------------------------------------------

bool opz_registers::write(uint16_t index, uint8_t data, uint32_t &channel, uint32_t &opmask)
{
	assert(index < REGISTERS);

	// bits that are not taken keep their values
	if (extended_mode() == 0)
	{
		uint8_t keep = extended_bits(index);
		data = (data & ~keep) | (m_regdata[index] & keep);
	}

	// without the ramp, a new total level applies at once
	if ((index & 0xe0) == 0x60 && bitfield(data, 7) == 0)
		m_total_level[index & 0x1f] = uint16_t(data << 3);

	// special mappings:
	//   0x16 -> 0x188 if bit 7 is set
	//   0x19 -> 0x189 if bit 7 is set
	//   0x40..0x5F -> 0x100..0x11F if bit 7 is set
	//   0xC0..0xDF -> 0x120..0x13F if bit 5 is set
	if (index == 0x17 && bitfield(data, 7) != 0)
		m_regdata[0x188] = data;
	else if (index == 0x19 && bitfield(data, 7) != 0)
		m_regdata[0x189] = data;
	else if ((index & 0xe0) == 0x40 && bitfield(data, 7) != 0)
		m_regdata[0x100 + (index & 0x1f)] = data;
	else if ((index & 0xe0) == 0xc0 && bitfield(data, 5) != 0)
		m_regdata[0x120 + (index & 0x1f)] = data;

	// bits 1-0 of $30-$37 are only taken while bit 0 of $15 is set
	// (YM2414-LLE); the TX81Z sets it at power on
	else if ((index & 0xf8) == 0x30 && bitfield(m_regdata[0x15], 0) == 0)
		m_regdata[index] = uint8_t((data & 0xfc) | (m_regdata[index] & 0x03));
	else if (index < 0x100)
		m_regdata[index] = data;

	// the sync bits restart the LFOs once, when they are written
	if (index == 0x1b)
	{
		m_regdata[0x1b] = data & 0xcf;
		if (bitfield(data, 4) != 0)
			m_lfo_counter[0] = 0;
		if (bitfield(data, 5) != 0)
			m_lfo_counter[1] = 0;
	}

	// handle writes to the key on index; bits 6-3 key the operators of the
	// channel in bits 2-0 on and off. Unlike on the YM2151, bit 4 keys the
	// operator at $68 and bit 5 the one at $70 (a real YM2414B; YM2414-LLE
	// has them as on the YM2151). Bit 6 of $20-$27 enables the envelope
	// interrupt of the channel (see ym2414::check_eg_interrupt). The TX81Z
	// firmware keys a channel off here with bits 6-3 clear, enables its
	// interrupt, and keys it on with bits 6-3 set from its interrupt handler
	if (index == 0x08)
	{
		channel = bitfield(data, 0, 3);
		opmask = bitfield(data, 3) | (bitfield(data, 5) << 1) | (bitfield(data, 4) << 2) | (bitfield(data, 6) << 3);
		return true;
	}
	return false;
}


//-------------------------------------------------
//  clock_noise_and_lfo - clock the noise and LFO,
//  handling clock division, depth, and waveform
//  computations
//-------------------------------------------------

int32_t opz_registers::clock_noise_and_lfo()
{
	clock_volumes();

	// base noise frequency is measured at 2x 1/2 FM frequency; this
	// means each tick counts as two steps against the noise counter
	uint32_t freq = noise_frequency();
	for (int rep = 0; rep < 2; rep++)
	{
		// evidence seems to suggest the LFSR is clocked continually and just
		// sampled at the noise frequency for output purposes; note that the
		// low 8 bits are the most recent 8 bits of history while bits 8-24
		// contain the 17 bit LFSR state
		m_noise_lfsr <<= 1;
		m_noise_lfsr |= bitfield(m_noise_lfsr, 17) ^ bitfield(m_noise_lfsr, 14) ^ 1;

		// compare against the frequency and latch when we exceed it
		if (m_noise_counter++ >= freq)
		{
			m_noise_counter = 0;
			m_noise_state = bitfield(m_noise_lfsr, 17);
		}
	}

	// treat the rate as a 4.4 floating-point step value with implied
	// leading 1; this matches exactly the frequencies in the application
	// manual, though it might not be implemented exactly this way on chip
	uint32_t rate0 = lfo_rate();
	uint32_t rate1 = lfo2_rate();
	m_lfo_counter[0] += (0x10 | bitfield(rate0, 0, 4)) << bitfield(rate0, 4, 4);
	m_lfo_counter[1] += (0x10 | bitfield(rate1, 0, 4)) << bitfield(rate1, 4, 4);

	// a test bit holds both LFOs at the start of their cycles
	if (lfo_reset())
		m_lfo_counter[0] = m_lfo_counter[1] = 0;

	uint32_t lfo0 = bitfield(m_lfo_counter[0], 22, 8);
	uint32_t lfo1 = bitfield(m_lfo_counter[1], 22, 8);

	// fill in the noise entry 1 ahead of our current position; this
	// ensures the current value remains stable for a full LFO clock
	// and effectively latches the running value when the LFO advances; the
	// noise is a random position in the sawtooth, which ties AM to PM
	uint32_t lfo_noise = bitfield(m_noise_lfsr, 17, 8);
	m_lfo_waveform[3][(lfo0 + 1) & 0xff] = m_lfo_waveform[0][lfo_noise];
	m_lfo_waveform[3][(lfo1 + 1) & 0xff] = m_lfo_waveform[0][lfo_noise];

	// fetch the AM values based on the waveform, which are unsigned and encoded
	// in the low 8 bits; apply depth and store for later
	m_lfo_am[0] = ((m_lfo_waveform[lfo_waveform()][lfo0] & 0xff) * lfo_am_depth()) >> 7;
	m_lfo_am[1] = ((m_lfo_waveform[lfo2_waveform()][lfo1] & 0xff) * lfo2_am_depth()) >> 7;

	return current_lfo_pm();
}


//-------------------------------------------------
//  clock_volumes - move the two volumes one step
//  towards their registers, on the samples that
//  do; the steps and their pace are those of
//  nukeykt's YM2414-LLE, and a real YM2414 gets
//  to the same levels at the same times
//-------------------------------------------------

void opz_registers::clock_volumes()
{
	m_volume_counter++;

	// a step is 1/8 of a register step, on 3 of 4 samples
	bool fast = bitfield(m_volume_counter, 0, 2) != 0;

	// with the slow bit set, one that lowers the attenuation is on 1 of 4, and
	// one that raises it on 5 of 256: 4 of them 64 apart, and 1 in between
	bool slow_down = bitfield(m_volume_counter, 0, 2) == 3;
	bool slow_up = bitfield(m_volume_counter, 0, 5) == 31 && (bitfield(m_volume_counter, 5) != 0 || bitfield(m_volume_counter, 6, 2) == 3);

	for (uint32_t which = 0; which < 2; which++)
	{
		uint32_t target = volume_target(which) << 3;
		if (m_volume[which] < target)
			m_volume[which] += (volume_slow(which) ? slow_up : fast) ? 1 : 0;
		else if (m_volume[which] > target)
			m_volume[which] -= (volume_slow(which) ? slow_down : fast) ? 1 : 0;
	}
}


//-------------------------------------------------
//  current_lfo_pm - return the PM values of the
//  two LFOs, with the depth applied, combined
//  into one; the chip has a sign and a
//  magnitude, and a magnitude of 0 can have
//  either sign, so a negative value here is the
//  one's complement of its magnitude
//-------------------------------------------------

int32_t opz_registers::current_lfo_pm() const
{
	// PM is encoded in the upper 8 bits
	int32_t pm0 = m_lfo_waveform[lfo_waveform()][bitfield(m_lfo_counter[0], 22, 8)] >> 8;
	int32_t pm1 = m_lfo_waveform[lfo2_waveform()][bitfield(m_lfo_counter[1], 22, 8)] >> 8;
	int32_t depth0 = lfo_pm_depth();
	int32_t depth1 = lfo2_pm_depth();
	pm0 = (pm0 < 0 && depth0 != 0) ? ~((~pm0 * depth0) >> 7) : ((pm0 * depth0) >> 7);
	pm1 = (pm1 < 0 && depth1 != 0) ? ~((~pm1 * depth1) >> 7) : ((pm1 * depth1) >> 7);
	return (pm0 & 0xff) | (pm1 << 8);
}


//-------------------------------------------------
//  lfo_am_offset - return the AM offset from LFO
//  for the given channel
//-------------------------------------------------

uint32_t opz_registers::lfo_am_offset(uint32_t choffs) const
{
	// shift value for AM sensitivity is [*, 0, 1, 2],
	// mapping to values of [0, 23.9, 47.8, and 95.6dB]
	uint32_t am_sensitivity = ch_lfo_am_sens(choffs);
	if (am_sensitivity == 0)
		return 0;

	// QUESTION: see OPN note below for the dB range mapping; it applies
	// here as well

	// raw LFO AM value on OPZ is 0-FF, which is already a factor of 2
	// larger than the OPN below, putting our staring point at 2x theirs;
	// this works out since our minimum is 2x their maximum
	return m_lfo_am[ch_lfo_am_select(choffs)] << (am_sensitivity - 1);
}


//-------------------------------------------------
//  opz_detune2_delta - return the coarse detune
//  (DT2) delta, in 1/64ths of a semitone
//-------------------------------------------------

static int32_t opz_detune2_delta(uint32_t detune2)
{
	// table uses cents value from manual, converted into 1/64ths
	static const int16_t s_detune2_delta[4] = { 0, (600*64+50)/100, (781*64+50)/100, (950*64+50)/100 };
	return s_detune2_delta[detune2];
}


//-------------------------------------------------
//  cache_operator_data - fill the operator cache
//  with prefetched data
//-------------------------------------------------

void opz_registers::cache_operator_data(uint32_t choffs, uint32_t opoffs, opdata_cache &cache)
{
	// set up the easy stuff
	cache.waveform = &m_waveform[op_waveform(opoffs)][0];

	// get frequency from the channel
	cache.block_freq = ch_block_freq(choffs);

	// phase step, or PHASE_STEP_DYNAMIC if PM is active; detune and the
	// envelope rates are filled in along with it, and it moves them when PM does
	bool pm_active = (ch_lfo_pm_depth(choffs) != 0 && ch_lfo_pm_sens(choffs) != 0);
	cache.lfo_pm = opdata_cache::LFO_PM_UNKNOWN;
	cache.phase_step = compute_phase_step(choffs, opoffs, cache, pm_active ? current_lfo_pm() : 0);
	if (pm_active)
		cache.phase_step = opdata_cache::PHASE_STEP_DYNAMIC;

	// total level, scaled by 8; this is where its ramp has got to
	cache.total_level = m_total_level[opoffs];

	// 4-bit sustain level, but 15 means 31 so effectively 5 bits
	cache.eg_sustain = op_sustain_level(opoffs);
	cache.eg_sustain |= (cache.eg_sustain + 1) & 0x10;
	cache.eg_sustain <<= 1;

	// set the envelope shift; the TX81Z keeps it off for its operator 1, which is
	// the one at $D8-$DF here, but the chip has it for all four (YM2414-LLE, and
	// a real YM2414 for that one)
	cache.eg_shift = op_eg_shift(opoffs);
}


//-------------------------------------------------
//  cache_keycode - fill the parts of the operator
//  cache that depend on the keycode
//-------------------------------------------------

void opz_registers::cache_keycode(uint32_t opoffs, opdata_cache &cache, uint32_t keycode)
{
	// detune adjustment
	cache.detune = detune_adjustment(op_detune(opoffs), keycode);

	// determine KSR adjustment for enevlope rates
	uint32_t ksrval = keycode >> (op_ksr(opoffs) ^ 3);
	cache.eg_rate[EG_ATTACK] = effective_rate(op_attack_rate(opoffs) * 2, ksrval);
	cache.eg_rate[EG_DECAY] = effective_rate(op_decay_rate(opoffs) * 2, ksrval);
	cache.eg_rate[EG_SUSTAIN] = effective_rate(op_sustain_rate(opoffs) * 2, ksrval);

	// a release rate of 0 is played as 11 while bit 0 of $15 is set (YM2414-LLE,
	// and a real YM2414)
	uint32_t release = op_release_rate(opoffs);
	if (release == 0 && extended_release() != 0)
		release = 11;
	cache.eg_rate[EG_RELEASE] = effective_rate(release * 4 + 2, ksrval);

	// the reverb rate is off while bit 0 of $15 is clear, and for a release rate
	// of 0 (YM2414-LLE, and a real YM2414); when it is off, keep the release rate
	// for saved states with operators in the EG_REVERB state
	uint32_t reverb = op_reverb_rate(opoffs);
	cache.eg_reverb = (reverb != 0 && extended_release() != 0 && op_release_rate(opoffs) != 0);
	cache.eg_rate[EG_REVERB] = cache.eg_reverb ? effective_rate(reverb * 4 + 2, ksrval) : cache.eg_rate[EG_RELEASE];
}


//-------------------------------------------------
//  compute_phase_step - compute the phase step,
//  and what else depends on the keycode
//-------------------------------------------------

uint32_t opz_registers::compute_phase_step(uint32_t choffs, uint32_t opoffs, opdata_cache &cache, int32_t lfo_raw_pm)
{
	// the channel picks one of the two LFOs; nothing changes before it takes its
	// next step
	lfo_raw_pm = int8_t(lfo_raw_pm >> (8 * ch_lfo_pm_select(choffs)));
	if (lfo_raw_pm == cache.lfo_pm)
		return cache.lfo_pm_step;
	cache.lfo_pm = lfo_raw_pm;

	// apply the PM and the coarse detune; block_freq is:
	//
	//     BBBCCCCFFFFFF
	//     ^^^^^
	//
	// and the 5-bit keycode is the top 5 bits of the sum (block + top 2 bits
	// of the key code); in fixed frequency mode they do not move the pitch, but
	// they still move the envelope rates (YM2414-LLE)
	uint32_t eff_freq = opm_effective_key_code(cache.block_freq, ch_lfo_pm_sens(choffs), lfo_raw_pm, opz_detune2_delta(op_detune2(opoffs)));
	cache_keycode(opoffs, cache, bitfield(eff_freq, 8, 5));

	// OPZ has a fixed frequency mode; it is unclear whether the
	// detune and multiple parameters affect things

	uint32_t phase_step;
	if (op_fix_mode(opoffs))
	{
		// the base increment is (1200 << range) >> 2, about 16Hz << range at
		// 3.58MHz; the fix frequency multiplies it (0 means 0.5) and fine adds
		// fine/16 of it, each term truncated, as in the phase generator of
		// nukeykt's YM2414-LLE; detune/multiple occupy the same space as
		// fix_range/fix_frequency, so they do not apply in this mode
		uint32_t base = (1200 << op_fix_range(opoffs)) >> 2;
		uint32_t fix = op_fix_frequency(opoffs);
		phase_step = (fix != 0) ? base * fix : base >> 1;
		phase_step += (base * op_fine(opoffs)) >> 4;
	}
	else
	{
		// convert to a frequency number; this translation is the same as OPM so
		// just re-use that helper; there is none in the gaps of the key code
		phase_step = (bitfield(eff_freq, 6, 2) == 3) ? 0 : opm_key_code_to_phase_step(eff_freq, 0);

		// apply detune based on the keycode; the sum has 17 bits, and goes
		// around if the detune is more than there was
		phase_step = (phase_step + cache.detune) & 0x1ffff;

		// apply the multiple (0 means 0.5) and add fine/16 of the frequency;
		// the two terms are truncated separately, as in nukeykt's YM2414-LLE,
		// which differs from a single x.4 multiply by 1 for a multiple of 0;
		// the chip keeps only 20 bits of fine * frequency before the shift, so
		// at the top of the range a large fine wraps and plays low (measured
		// on a real YM2414)
		uint32_t multiple = op_multiple(opoffs);
		uint32_t result = (multiple != 0) ? phase_step * multiple : phase_step >> 1;
		phase_step = result + (((phase_step * op_fine(opoffs)) & 0xfffff) >> 4);
	}
	cache.lfo_pm_step = phase_step;
	return phase_step;
}


//-------------------------------------------------
//  log_keyon - log a key-on event
//-------------------------------------------------

std::string opz_registers::log_keyon(uint32_t choffs, uint32_t opoffs)
{
	uint32_t chnum = choffs;
	uint32_t opnum = opoffs;

	char buffer[256];
	int end = 0;

	end += snprintf(&buffer[end], sizeof(buffer) - end, "%u.%02u", chnum, opnum);

	if (op_fix_mode(opoffs))
		end += snprintf(&buffer[end], sizeof(buffer) - end, " fixfreq=%X fine=%X shift=%X", op_fix_frequency(opoffs), op_fine(opoffs), op_fix_range(opoffs));
	else
		end += snprintf(&buffer[end], sizeof(buffer) - end, " freq=%04X dt2=%u fine=%X", ch_block_freq(choffs), op_detune2(opoffs), op_fine(opoffs));

	end += snprintf(&buffer[end], sizeof(buffer) - end, " dt=%u fb=%u alg=%X mul=%X tl=%02X ksr=%u adsr=%02X/%02X/%02X/%X sl=%X out=%c%c",
		op_detune(opoffs),
		ch_feedback(choffs),
		ch_algorithm(choffs),
		op_multiple(opoffs),
		op_total_level(opoffs),
		op_ksr(opoffs),
		op_attack_rate(opoffs),
		op_decay_rate(opoffs),
		op_sustain_rate(opoffs),
		op_release_rate(opoffs),
		op_sustain_level(opoffs),
		ch_output_0(choffs) ? 'L' : '-',
		ch_output_1(choffs) ? 'R' : '-');

	if (op_eg_shift(opoffs) != 0)
		end += snprintf(&buffer[end], sizeof(buffer) - end, " egshift=%u", op_eg_shift(opoffs));

	uint32_t am_select = ch_lfo_am_select(choffs);
	uint32_t am_depth = (am_select != 0) ? lfo2_am_depth() : lfo_am_depth();
	bool am = (am_depth != 0 && ch_lfo_am_sens(choffs) != 0 && op_lfo_am_enable(opoffs) != 0);
	if (am)
		end += snprintf(&buffer[end], sizeof(buffer) - end, " am%s=%u/%02X", (am_select != 0) ? "2" : "", ch_lfo_am_sens(choffs), am_depth);
	uint32_t pm_select = ch_lfo_pm_select(choffs);
	bool pm = (ch_lfo_pm_depth(choffs) != 0 && ch_lfo_pm_sens(choffs) != 0);
	if (pm)
		end += snprintf(&buffer[end], sizeof(buffer) - end, " pm%s=%u/%02X", (pm_select != 0) ? "2" : "", ch_lfo_pm_sens(choffs), ch_lfo_pm_depth(choffs));
	if ((am && am_select == 0) || (pm && pm_select == 0))
		end += snprintf(&buffer[end], sizeof(buffer) - end, " lfo=%02X/%c", lfo_rate(), "WQTN"[lfo_waveform()]);
	if ((am && am_select != 0) || (pm && pm_select != 0))
		end += snprintf(&buffer[end], sizeof(buffer) - end, " lfo2=%02X/%c", lfo2_rate(), "WQTN"[lfo2_waveform()]);

	if (op_reverb_rate(opoffs) != 0)
		end += snprintf(&buffer[end], sizeof(buffer) - end, " rev=%u", op_reverb_rate(opoffs));
	if (op_waveform(opoffs) != 0)
		end += snprintf(&buffer[end], sizeof(buffer) - end, " wf=%u", op_waveform(opoffs));

	return buffer;
}



//*********************************************************
//  YM2414
//*********************************************************

//-------------------------------------------------
//  ym2414 - constructor
//-------------------------------------------------

ym2414::ym2414(ymfm_interface &intf) :
	m_address(0),
	m_fm(intf)
{
}


//-------------------------------------------------
//  reset - reset the system
//-------------------------------------------------

void ym2414::reset()
{
	// reset the engines
	m_fm.reset();

	// the envelope interrupt drives the IRQ line along with the timers
	m_fm.set_irq_mask(fm_engine::STATUS_TIMERA | fm_engine::STATUS_TIMERB | opz_registers::STATUS_EG_INTERRUPT);
}


//-------------------------------------------------
//  save_restore - save or restore the data
//-------------------------------------------------

void ym2414::save_restore(ymfm_saved_state &state)
{
	m_fm.save_restore(state);
	state.save_restore(m_address);
}


//-------------------------------------------------
//  read_status - read the status register
//-------------------------------------------------

uint8_t ym2414::read_status()
{
	uint8_t result = m_fm.status();
	if (m_fm.intf().ymfm_is_busy())
		result |= fm_engine::STATUS_BUSY;
	return result;
}


//-------------------------------------------------
//  read - handle a read from the device
//-------------------------------------------------

uint8_t ym2414::read(uint32_t offset)
{
	uint8_t result = 0xff;
	switch (offset & 1)
	{
		case 0: // data port (unused)
			debug::log_unexpected_read_write("Unexpected read from YM2414 offset %d\n", offset & 3);
			break;

		case 1: // status port, YM2203 compatible
			result = read_status();
			break;
	}
	return result;
}


//-------------------------------------------------
//  write_address - handle a write to the address
//  register
//-------------------------------------------------

void ym2414::write_address(uint8_t data)
{
	// just set the address
	m_address = data;
}


//-------------------------------------------------
//  write - handle a write to the register
//  interface
//-------------------------------------------------

void ym2414::write_data(uint8_t data)
{
	// write the FM register
	m_fm.write(m_address, data);
	if (TEMPORARY_DEBUG_PRINTS)
	{
		switch (m_address & 0xe0)
		{
			case 0x00:
				printf("CTL %02X = %02X\n", m_address, data);
				break;

			case 0x20:
				switch (m_address & 0xf8)
				{
					case 0x20:	printf("R/FBL/ALG %d = %02X\n", m_address & 7, data);	break;
					case 0x28:	printf("KC %d = %02X\n", m_address & 7, data);	break;
					case 0x30:	printf("KF/M %d = %02X\n", m_address & 7, data);	break;
					case 0x38:	printf("PMS/AMS %d = %02X\n", m_address & 7, data); break;
				}
				break;

			case 0x40:
				if (bitfield(data, 7) == 0)
					printf("DT1/MUL %d.%d = %02X\n", m_address & 7, (m_address >> 3) & 3, data);
				else
					printf("OW/FINE %d.%d = %02X\n", m_address & 7, (m_address >> 3) & 3, data);
				break;

			case 0x60:
				printf("TL %d.%d = %02X\n", m_address & 7, (m_address >> 3) & 3, data);
				break;

			case 0x80:
				printf("KRS/FIX/AR %d.%d = %02X\n", m_address & 7, (m_address >> 3) & 3, data);
				break;

			case 0xa0:
				printf("A/D1R %d.%d = %02X\n", m_address & 7, (m_address >> 3) & 3, data);
				break;

			case 0xc0:
				if (bitfield(data, 5) == 0)
					printf("DT2/D2R %d.%d = %02X\n", m_address & 7, (m_address >> 3) & 3, data);
				else
					printf("EGS/REV %d.%d = %02X\n", m_address & 7, (m_address >> 3) & 3, data);
				break;

			case 0xe0:
				printf("D1L/RR %d.%d = %02X\n", m_address & 7, (m_address >> 3) & 3, data);
				break;
		}
	}

	// special cases
	if (m_address == 0x1b)
	{
		// writes to register 0x1B send the upper 2 bits to the output lines
		m_fm.intf().ymfm_external_write(ACCESS_IO, 0, data >> 6);
	}
	else if (m_address == 0x14 && bitfield(data, 6))
	{
		// the channel field of the status keeps its value (YM2414-LLE)
		m_fm.set_reset_status(0, opz_registers::STATUS_EG_INTERRUPT);
	}

	// mark busy for a bit
	m_fm.intf().ymfm_set_busy_end(32 * m_fm.clock_prescale());
}


//-------------------------------------------------
//  write - handle a write to the register
//  interface
//-------------------------------------------------

void ym2414::write(uint32_t offset, uint8_t data)
{
	switch (offset & 1)
	{
		case 0: // address port
			write_address(data);
			break;

		case 1: // data port
			write_data(data);
			break;
	}
}


//-------------------------------------------------
//  check_eg_interrupt - signal the envelope
//  interrupt when a watched envelope reaches the
//  threshold
//-------------------------------------------------

void ym2414::check_eg_interrupt()
{
	// the flag and the channel field hold until bit 6 of $14 clears the flag;
	// while the enable stays set, the flag comes back on the next sample
	if (m_fm.status() & opz_registers::STATUS_EG_INTERRUPT)
		return;

	// the engine exposes the envelope only through its debug accessors
	auto signal = [this](uint32_t chnum, uint32_t opindex)
	{
		if (m_fm.regs().ch_eg_interrupt_enable(opz_registers::channel_offset(chnum)) == 0)
			return false;
		auto *op = m_fm.debug_channel(chnum)->debug_operator(opindex);

		// 2560 of 4095 in the 12-bit level of the chip, after the EG shift
		if ((op->debug_eg_attenuation() >> op->debug_cache().eg_shift) < 0x280)
			return false;

		// bits 4-2 hold the channel, where the interrupt handler of the TX81Z
		// firmware reads it; bit 6 marking operator 2 is inferred, as
		// YM2414-LLE never fills the latch it loads the field from
		uint8_t field = uint8_t((chnum << 2) | ((opindex == 1) ? 0x40 : 0));
		m_fm.set_reset_status(opz_registers::STATUS_EG_INTERRUPT | field, opz_registers::STATUS_EG_CHANNEL & ~field);
		return true;
	};

	// each channel watches operator 3 (address bits 4-3); with bits 1-0 of
	// $15 both set, channels 6 and 7 watch operator 2 instead; the first
	// match in slot order fills the channel field, and operators 2 come
	// before operators 3 (YM2414-LLE)
	bool alt = (m_fm.regs().eg_interrupt_select() == 3);
	if (alt && (signal(6, 1) || signal(7, 1)))
		return;
	for (uint32_t chnum = 0; chnum < (alt ? 6u : 8u); chnum++)
		if (signal(chnum, 3))
			return;
}


//-------------------------------------------------
//  generate - generate one sample of sound
//-------------------------------------------------

void ym2414::generate(output_data *output, uint32_t numsamples)
{
	for (uint32_t samp = 0; samp < numsamples; samp++, output++)
	{
		// clock the system
		m_fm.clock(fm_engine::ALL_CHANNELS);
		check_eg_interrupt();

		// update the FM content; YM2414 is full 14-bit with no intermediate clipping
		m_fm.output(output->clear(), 0, 32767, fm_engine::ALL_CHANNELS);

		// the sum goes around at 18 bits and is then clamped to 16, as on the
		// YM2151 (a real YM2414); assume that the DAC is like its one as well
		output->wrap(18).roundtrip_fp();
	}
}

}
