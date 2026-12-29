// YM2413 register decoding, ymfm vs Nuked-OPLL.
//
// usage: opll_reg_cmp [-v]
//   mirror: random writes to $10-$3F, the addresses without a channel of their own
//        ($19-$1F, $29-$2F and $39-$3F) included. After each write the block, F-number,
//        sustain, key on, instrument and volume of all 9 channels are compared. Prints
//        the number of writes after which any channel differs, and how many of the writes
//        to those addresses changed a channel in Nuked-OPLL, which has to be more than 0.
//
// Exit code 1 if anything differs.
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <random>
#include <string>

extern "C" {
#include "opll.h"
}

#define private public
#define protected public
#include "ymfm_opl.h"
#undef private
#undef protected

static bool s_verbose = false;

struct channel
{
	uint32_t block_freq, sustain, key, instrument, volume;
	bool operator!=(const channel &o) const { return memcmp(this, &o, sizeof(o)) != 0; }
};

struct nuked_side
{
	opll_t c;

	nuked_side() { OPLL_Reset(&c, opll_type_ym2413); samples(64); }
	void samples(int n)
	{
		int32_t b[2];
		for (int i = 0; i < n * 18; i++)
			OPLL_Clock(&c, b);
	}
	// a register write takes effect when its slot comes round, within a sample
	void write(int reg, int val)
	{
		OPLL_Write(&c, 0, uint8_t(reg));
		samples(1);
		OPLL_Write(&c, 1, uint8_t(val));
		samples(2);
	}
	channel state(int ch) const
	{
		return channel{ (uint32_t(c.block[ch]) << 9) | c.fnum[ch], c.son[ch], c.kon[ch], c.inst[ch], c.vol[ch] };
	}
};

struct ymfm_side
{
	ymfm::ymfm_interface intf;
	ymfm::ym2413 chip;

	ymfm_side() : chip(intf) { chip.reset(); }
	void write(int reg, int val)
	{
		chip.write(0, uint8_t(reg));
		chip.write(1, uint8_t(val));
	}
	channel state(int ch)
	{
		auto &r = chip.m_fm.regs();
		uint32_t key = chip.m_fm.debug_channel(ch)->debug_operator(1)->m_keyon_live & 1;
		return channel{ r.ch_block_freq(ch), r.ch_sustain(ch), key, r.ch_instrument(ch), r.op_volume(2 * ch + 1) };
	}
};

static int report_mirror()
{
	nuked_side n;
	ymfm_side y;
	std::mt19937 rng(2413);
	int differ = 0, mirrored = 0, effective = 0;
	const int WRITES = 20000;
	for (int i = 0; i < WRITES; i++)
	{
		int reg = 0x10 + rng() % 0x30, val = rng() & 0xff;
		channel before[9];
		for (int ch = 0; ch < 9; ch++)
			before[ch] = n.state(ch);
		n.write(reg, val);
		y.write(reg, val);
		bool bad = false, moved = false;
		for (int ch = 0; ch < 9; ch++)
		{
			channel a = n.state(ch), b = y.state(ch);
			moved |= a != before[ch];
			if (a != b)
			{
				if (s_verbose && differ < 8)
					printf("      $%02X=%02X ch %d: Nuked %03X %u %u %X %X, ymfm %03X %u %u %X %X\n", reg, val, ch,
						a.block_freq, a.sustain, a.key, a.instrument, a.volume, b.block_freq, b.sustain, b.key, b.instrument, b.volume);
				bad = true;
			}
		}
		differ += bad;
		if ((reg & 0x0f) >= 9)
		{
			mirrored++;
			effective += moved;
		}
	}
	bool ok = differ == 0 && effective > 0;
	printf("mirror   %d of %d writes leave a channel that differs; %d of %d writes to $x9-$xF change a channel in Nuked-OPLL  %s\n",
		differ, WRITES, effective, mirrored, ok ? "ok" : "WRONG");
	return !ok;
}

int main(int argc, char *argv[])
{
	s_verbose = argc > 1 && std::string(argv[1]) == "-v";
	return report_mirror();
}
