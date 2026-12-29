// OPL phase increments: ymfm vs real chips and Nuked-OPL2-Lite / Nuked-OPLL.
//
// usage: opl_pitch_cmp [-v] [chip|vib|low|all]
//   chip:  the values measured on a real Y8950, YM3812 and YMF262. For 7 F-numbers and
//          both vibrato depths, what each of the 8 steps of the vibrato adds to the
//          F-number, one F-number for which the sum exceeds 10 bits, and the pitch of
//          notes in the lowest octaves, where the lowest bit of the F-number is lost.
//          The same for a real YM2413, which has one depth and 9 bits of F-number.
//   vib:   every F-number and block, multiplier 1, vibrato on, both depths, all 8 steps.
//          The YM3812 against Nuked-OPL2-Lite, the YM2413 (one depth) against Nuked-OPLL.
//   low:   every F-number, block and multiplier, vibrato off, same pairs.
// The increments are per sample, with one turn of the phase as 2^20. The control is how
// many of the reference's increments the vibrato or the lost bit changes; it has to be
// more than 0. Exit code 1 if anything differs.
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <algorithm>
#include <string>

extern "C" {
#include "opl2.h"
#include "opll.h"
}

#define private public
#define protected public
#include "ymfm_opl.h"
#undef private
#undef protected

static bool s_verbose = false;

template<class Chip>
struct ymfm_side
{
	ymfm::ymfm_interface intf;
	Chip chip;
	ymfm_side() : chip(intf) { chip.reset(); }
	void write(int reg, int val)
	{
		chip.write(0, uint8_t(reg));
		chip.write(1, uint8_t(val));
	}
	// phase advance of the carrier of channel 1 in one sample, at the given vibrato step
	uint32_t increment(int step)
	{
		auto &regs = chip.m_fm.m_regs;
		auto &op = *chip.m_fm.m_channel[0]->m_op[1];
		// the counter advances once per sample; stay clear of the step's edges
		regs.m_lfo_pm_counter = uint16_t(step * 1024 + 100);
		typename Chip::output_data o;
		chip.generate(&o, 1);
		uint32_t before = op.m_phase;
		chip.generate(&o, 1);
		return op.m_phase - before;
	}
};

struct opl2_side
{
	opl2_chip c;
	opl2_side() { OPL2_Reset(&c, 49716); }
	void write(int reg, int val) { OPL2_WriteReg(&c, uint8_t(reg), uint8_t(val)); }
	uint32_t increment(int step)
	{
		int16_t o[2];
		c.vibpos = uint8_t(step);
		c.timer = 100;
		OPL2_Generate(&c, o);
		uint32_t before = c.slot[3].pg_phase;
		OPL2_Generate(&c, o);
		return (c.slot[3].pg_phase - before) << 1;      // one turn is 2^19
	}
};

struct opll_side
{
	opll_t c;
	opll_side() { OPLL_Reset(&c, opll_type_ym2413); samples(64); }
	void samples(int n)
	{
		int32_t b[2];
		for (int i = 0; i < n * 18; i++)
			OPLL_Clock(&c, b);
	}
	void write(int reg, int val)
	{
		OPLL_Write(&c, 0, uint8_t(reg));
		samples(1);
		OPLL_Write(&c, 1, uint8_t(val));
		samples(2);
	}
	// both operators of all channels use the user instrument, so every slot computes the
	// same increment
	uint32_t increment(int fnum, int block, int step)
	{
		int32_t b[2];
		for (int ch = 0; ch < 9; ch++)
		{
			c.fnum[ch] = uint16_t(fnum);
			c.block[ch] = uint8_t(block);
		}
		for (int i = 0; i < 20; i++)
		{
			c.lfo_vib_counter = uint8_t(step);
			OPLL_Clock(&c, b);
		}
		return c.pg_inc << 1;           // one turn is 2^19
	}
};

static int s_bad = 0;

// the multipliers, times 2
static uint32_t const s_mult[16] = { 1, 2, 4, 6, 8, 10, 12, 14, 16, 18, 20, 20, 24, 24, 30, 30 };

static void report(char const *what, uint32_t count, uint32_t wrong, uint32_t control)
{
	printf("%-52s %6u compared, %6u differ (control: %6u)  %s\n", what, count, wrong, control, wrong || !control ? "WRONG" : "ok");
	s_bad += wrong || !control;
}

//---- chip

template<class Chip>
static void chip_values(char const *name)
{
	ymfm_side<Chip> y;
	if (std::string(name) == "ymf262")
	{
		y.chip.write(2, 0x05);
		y.chip.write(3, 0x01);
	}
	y.write(0xc0, 0x31);
	y.write(0x43, 0x00);
	uint32_t count = 0, wrong = 0, moved = 0;

	// F-number, block, depth ($BD bit 6), and what steps 0-7 add to the F-number, counted
	// from the deepest step upwards. Mean of 3 recordings per chip, rounded; none was more
	// than 0.05 away from an integer
	static struct { int fnum, block, depth, add[8]; } const vib[] =
	{
		{  131, 7, 0, { 0, 0, 0,  0,  0,  0, 0, 0 } },
		{  251, 7, 0, { 0, 0, 0,  0,  0,  0, 0, 0 } },
		{  263, 7, 0, { 1, 0, 0,  0, -1,  0, 0, 0 } },
		{  389, 6, 0, { 1, 0, 0,  0, -1,  0, 0, 0 } },
		{  521, 6, 0, { 2, 1, 0, -1, -2, -1, 0, 1 } },
		{  655, 6, 0, { 2, 1, 0, -1, -2, -1, 0, 1 } },
		{  773, 5, 0, { 3, 1, 0, -1, -3, -1, 0, 1 } },
		{  943, 5, 0, { 3, 1, 0, -1, -3, -1, 0, 1 } },
		{  131, 7, 1, { 1, 0, 0,  0, -1,  0, 0, 0 } },
		{  263, 7, 1, { 2, 1, 0, -1, -2, -1, 0, 1 } },
		{  389, 6, 1, { 3, 1, 0, -1, -3, -1, 0, 1 } },
		{  521, 6, 1, { 4, 2, 0, -2, -4, -2, 0, 2 } },
		{  655, 6, 1, { 5, 2, 0, -2, -5, -2, 0, 2 } },
		{  773, 5, 1, { 6, 3, 0, -3, -6, -3, 0, 3 } },
		{  943, 5, 1, { 7, 3, 0, -3, -7, -3, 0, 3 } },
		{ 1019, 5, 1, { 7, 3, 0, -3, -7, -3, 0, 3 } },
	};
	y.write(0x23, 0x62);
	for (auto const &v : vib)
	{
		y.write(0xbd, v.depth << 6);
		y.write(0xa0, v.fnum & 255);
		y.write(0xb0, v.block << 2 | v.fnum >> 8);
		bool bad = false;
		for (int k = 0; k < 8; k++)
		{
			uint32_t want = uint32_t(v.fnum + v.add[k]) * 2 << v.block, got = y.increment(k);
			count++;
			moved += v.add[k] != 0;
			if (got != want)
			{
				wrong++;
				bad = true;
			}
		}
		if (bad && s_verbose)
		{
			printf("   F %4d depth %d:", v.fnum, v.depth);
			for (int k = 0; k < 8; k++)
				printf(" %+.2f", double(y.increment(k)) / (2 << v.block) - v.fnum);
			printf("\n");
		}
	}
	report((std::string(name) + " chip: vibrato").c_str(), count, wrong, moved);

	// F-number, block, multiplier register, and the pitch in Hz of 3 recordings, scaled to
	// the nominal clock with a note in block 4
	static struct { int fnum, block, mult; double hz; } const low[] =
	{
		{ 128, 0, 15, 91.032 }, { 129, 0, 15, 91.032 }, { 1022, 0, 15, 726.837 }, { 1023, 0, 15, 726.838 }, { 129, 1, 15, 183.487 },
		{ 1022, 1, 0, 48.455 }, { 1023, 1, 0, 48.455 }, { 577, 0, 8, 218.478 }, { 576, 0, 8, 218.478 },
	};
	count = wrong = moved = 0;
	y.write(0xbd, 0);
	for (auto const &v : low)
	{
		y.write(0x23, 0x20 | v.mult);
		y.write(0xa0, v.fnum & 255);
		y.write(0xb0, v.block << 2 | v.fnum >> 8);
		double hz = y.increment(0) * (3579545.0 / 72) / (1 << 20);
		count++;
		moved += v.fnum & 1;
		if (hz < v.hz - 0.01 || hz > v.hz + 0.01)
		{
			wrong++;
			if (s_verbose)
				printf("   F %4d block %d multiplier %2d: %.3f Hz, on the chip %.3f\n", v.fnum, v.block, v.mult, hz, v.hz);
		}
	}
	report((std::string(name) + " chip: lowest octaves").c_str(), count, wrong, moved);
}

static void opll_chip_values()
{
	ymfm_side<ymfm::ym2413> y;
	uint32_t count = 0, wrong = 0, moved = 0;

	// F-number, block, multiplier register, and what steps 0-7 add to twice the F-number.
	// Mean of 3 recordings, rounded; none was more than 0.07 away from an integer. In block
	// 0 the lowest bit of the sum is lost
	static struct { int fnum, block, mult, add[8]; } const vib[] =
	{
		{  65, 7,  2, { 1, 0, 0,  0, -1,  0, 0, 0 } },
		{ 131, 7,  2, { 2, 1, 0, -1, -2, -1, 0, 1 } },
		{ 194, 6,  2, { 3, 1, 0, -1, -3, -1, 0, 1 } },
		{ 260, 6,  2, { 4, 2, 0, -2, -4, -2, 0, 2 } },
		{ 327, 6,  2, { 5, 2, 0, -2, -5, -2, 0, 2 } },
		{ 386, 5,  2, { 6, 3, 0, -3, -6, -3, 0, 3 } },
		{ 471, 5,  2, { 7, 3, 0, -3, -7, -3, 0, 3 } },
		{ 509, 5,  2, { 7, 3, 0, -3, -7, -3, 0, 3 } },
		{ 510, 5,  2, { 7, 3, 0, -3, -7, -3, 0, 3 } },
		{ 511, 5,  2, { 7, 3, 0, -3, -7, -3, 0, 3 } },
		{ 460, 1, 15, { 7, 3, 0, -3, -7, -3, 0, 3 } },
		{ 460, 0, 15, { 6, 2, 0, -4, -8, -4, 0, 2 } },
		{ 350, 0, 15, { 4, 2, 0, -2, -6, -2, 0, 2 } },
	};
	for (auto const &v : vib)
	{
		y.write(0x01, 0x60 | v.mult);
		y.write(0x10, v.fnum & 255);
		y.write(0x20, v.block << 1 | v.fnum >> 8);
		for (int k = 0; k < 8; k++)
		{
			uint32_t want = (uint32_t(v.fnum * 2 + v.add[k]) << v.block) * s_mult[v.mult] / 2, got = y.increment(k);
			count++;
			moved += v.add[k] != 0;
			if (got != want && wrong++ < 12 && s_verbose)
				printf("   ym2413 F %3d block %d mult %2d step %d: %u, on the chip %u\n", v.fnum, v.block, v.mult, k, got, want);
		}
	}
	report("ym2413 chip: vibrato", count, wrong, moved);

	count = wrong = moved = 0;
	for (int fnum = 510; fnum < 512; fnum++)
	{
		y.write(0x01, 0x20);
		y.write(0x10, fnum & 255);
		y.write(0x20, fnum >> 8);
		double hz = y.increment(0) * (3579545.0 / 72) / (1 << 20);
		count++;
		moved += fnum & 1;
		if (hz < 24.181 - 0.01 || hz > 24.181 + 0.01)
		{
			wrong++;
			if (s_verbose)
				printf("   ym2413 F %d block 0 multiplier 0: %.3f Hz, on the chip 24.181\n", fnum, hz);
		}
	}
	report("ym2413 chip: lowest octave", count, wrong, moved);
}

//---- vib and low

static void sweep(bool vib)
{
	uint32_t count = 0, wrong = 0, moved = 0;
	{
		ymfm_side<ymfm::ym3812> y;
		opl2_side n;
		auto both = [&](int r, int v) { y.write(r, v); n.write(r, v); };
		for (int depth = 0; depth < (vib ? 2 : 1); depth++)
			for (int mult = vib ? 1 : 0; mult < (vib ? 2 : 16); mult++)
			{
				both(0xbd, depth << 6);
				both(0x23, (vib ? 0x40 : 0) | mult);
				for (int block = 0; block < 8; block++)
					for (int fnum = 0; fnum < 1024; fnum++)
					{
						both(0xa0, fnum & 255);
						both(0xb0, block << 2 | fnum >> 8);
						// Nuked counts the steps from the middle, ymfm from the deepest one
						for (int k = 0; k < (vib ? 8 : 1); k++)
						{
							uint32_t a = y.increment(k), b = n.increment((k + 2) & 7);
							count++;
							moved += vib ? b != uint32_t(fnum * 2) << block : b != ((uint32_t(fnum) << block) * s_mult[mult]) >> 1;
							if (a != b && wrong++ < 5 && s_verbose)
								printf("   ym3812 F %4d block %d mult %2d depth %d step %d: %u, Nuked %u\n", fnum, block, mult, depth, k, a, b);
						}
					}
			}
		report(vib ? "ym3812 vib: vs Nuked-OPL2-Lite" : "ym3812 low: vs Nuked-OPL2-Lite", count, wrong, moved);
	}
	count = wrong = moved = 0;
	{
		ymfm_side<ymfm::ym2413> y;
		opll_side n;
		for (int mult = vib ? 1 : 0; mult < (vib ? 2 : 16); mult++)
		{
			y.write(0x01, (vib ? 0x40 : 0) | mult);
			n.write(0x00, (vib ? 0x40 : 0) | mult);
			n.write(0x01, (vib ? 0x40 : 0) | mult);
			for (int block = 0; block < 8; block++)
				for (int fnum = 0; fnum < 512; fnum++)
				{
					y.write(0x10, fnum & 255);
					y.write(0x20, block << 1 | fnum >> 8);
					for (int k = 0; k < (vib ? 8 : 1); k++)
					{
						uint32_t a = y.increment(k), b = n.increment(fnum, block, (k + 2) & 7);
						count++;
						moved += vib ? b != uint32_t(fnum * 2) << block : b != ((uint32_t(fnum * 2) << block) * s_mult[mult]) >> 1;
						if (a != b && wrong++ < 5 && s_verbose)
							printf("   ym2413 F %3d block %d mult %2d step %d: %u, Nuked %u\n", fnum, block, mult, k, a, b);
					}
				}
		}
		report(vib ? "ym2413 vib: vs Nuked-OPLL" : "ym2413 low: vs Nuked-OPLL", count, wrong, moved);
	}
}

int main(int argc, char **argv)
{
	std::string mode = "all";
	for (int i = 1; i < argc; i++)
		if (!strcmp(argv[i], "-v"))
			s_verbose = true;
		else
			mode = argv[i];
	if (mode == "chip" || mode == "all")
	{
		chip_values<ymfm::y8950>("y8950");
		chip_values<ymfm::ym3812>("ym3812");
		chip_values<ymfm::ymf262>("ymf262");
		opll_chip_values();
	}
	if (mode == "vib" || mode == "all")
		sweep(true);
	if (mode == "low" || mode == "all")
		sweep(false);
	return s_bad != 0;
}
