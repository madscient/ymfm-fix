// The phase of the hi-hat and of the top cymbal in rhythm mode, on the OPL and OPLL
// families, against what the real chips answered.
//
// usage: opl_rhythm_check
//
// Both instruments jump between two phases, half a cycle apart, on a bit made from
// bits 2, 3 and 7 of the phase of the hi-hat's operator (h) and bits 3 and 5 of that
// of the cymbal's operator (t). With both keyed on by the same write and at very low
// pitches, h and t are known at every sample, and the output shows the bit.
//
// The table below was read from recordings of a Y8950, a YM3812, a YMF262 and a YM2413
// (one of each, three takes, two pairs of pitches, the same in all of them), by fitting
// a level to each of the 32 combinations. A character per combination, h2 being bit 0
// of the index, then h3, h7, t3 and t5: '+' for the side to which a sine starts.
//
// The size is that of the cymbal against the peak of a sine of the same total level
// (the tom), from the same recordings: 1.00 on the Y8950 and the YM3812, 0.71 on the
// YMF262. The OPLL is left out of this, as its sounds are fixed. The other chips of
// each family are assumed to be like these.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include "ymfm_opl.h"

static char const TABLE[] = "+----+--------------------+----+";

static int s_wrong;

static void report(char const *what, bool ok)
{
	printf("%-78s %s\n", what, ok ? "ok" : "WRONG");
	s_wrong += !ok;
}

template<class Chip>
struct player : ymfm::ymfm_interface
{
	Chip chip;
	// FM samples so far. The YMF278B makes 192 of them for every 171 outputs, and ymfm
	// drops the extra 21
	uint32_t clocks = 0, extra = 0, step;
	player(uint32_t step = 0) : chip(*this), step(step) { chip.reset(); }

	void write(int reg, int data)
	{
		chip.write(0, uint8_t(reg));
		chip.write(1, uint8_t(data));
	}
	int sample()
	{
		typename Chip::output_data o;
		chip.generate(&o, 1);
		clocks++;
		extra += step;
		if (extra >= 171)
		{
			extra -= 171;
			clocks++;
		}
		int sum = 0;
		for (int i = 0; i < int(Chip::OUTPUTS); i++)
			sum += o.data[i];
		return sum;
	}
	void run(int n)
	{
		while (n-- > 0)
			sample();
	}
};

// phase steps per sample for a phase of 20 bits, and the same as FNUMs in block 1 of
// the OPL and block 0 of the OPLL
struct pitches { int h, t; };
static pitches const PAIRS[] = { { 86, 298 }, { 122, 186 } };

// key both operators on and sort the samples by h and t; return the number of
// combinations on the wrong side, and the mean size
template<class Chip>
static int table(player<Chip> &c, int drum_reg, pitches const &p, char *got, double &size)
{
	int const n = 5000;
	int up[32] = {}, down[32] = {};
	double sum = 0;
	c.write(drum_reg, 0x23);
	uint32_t const start = c.clocks;
	for (int i = 0; i < n; i++)
	{
		int out = c.sample();
		uint32_t h = ((c.clocks - start) * uint32_t(p.h * 2)) >> 10, t = ((c.clocks - start) * uint32_t(p.t * 2)) >> 10;
		int k = (h >> 2 & 1) | (h >> 3 & 1) << 1 | (h >> 7 & 1) << 2 | (t >> 3 & 1) << 3 | (t >> 5 & 1) << 4;
		up[k] += out > 0;
		down[k] += out < 0;
		sum += std::abs(out);
	}
	c.write(drum_reg, 0x20);
	int bad = 0;
	for (int k = 0; k < 32; k++)
	{
		// a combination that goes both ways follows some other bit
		got[k] = up[k] + down[k] == 0 ? '0' : up[k] != 0 && down[k] != 0 ? '?' : up[k] != 0 ? '+' : '-';
		bad += got[k] != TABLE[k];
	}
	got[32] = 0;
	size = sum / n;
	return bad;
}

static void say(char const *chip, char const *drum, int pair, char const *got, int bad)
{
	char line[128];
	snprintf(line, sizeof(line), "%-8s %-7s pitches %d: %s, %d of 32 differ", chip, drum, pair + 1, got, bad);
	report(line, bad == 0);
}

template<class Chip>
static void opl(char const *name, double want, uint32_t step = 0)
{
	enum { HH = 0x11, TOM = 0x12, CY = 0x15 };
	player<Chip> c(step);
	c.write(0xbd, 0x20);
	for (int op : { int(HH), int(TOM), int(CY) })
	{
		c.write(0x20 + op, 0x21);
		c.write(0x80 + op, 0x0f);
	}
	char got[33];
	double size, cymbal = 0;
	for (int pair = 0; pair < 2; pair++)
	{
		pitches const &p = PAIRS[pair];
		c.write(0xa7, p.h & 255);
		c.write(0xb7, 1 << 2 | p.h >> 8);
		c.write(0xa8, p.t & 255);
		c.write(0xb8, 1 << 2 | p.t >> 8);
		for (bool hat : { false, true })
		{
			// the other operator is keyed on only to restart its phase; without an
			// attack it stays silent
			c.write(0x60 + HH, hat ? 0xf0 : 0);
			c.write(0x60 + CY, hat ? 0 : 0xf0);
			c.run(2000);
			int bad = table(c, 0xbd, p, got, size);
			say(name, hat ? "hi-hat" : "cymbal", pair, got, bad);
			if (!hat)
				cymbal = size;
		}
	}

	// the tom is a plain sine
	c.write(0x60 + TOM, 0xf0);
	c.write(0xa8, 600 & 255);
	c.write(0xb8, 4 << 2 | 600 >> 8);
	c.run(2000);
	c.write(0xbd, 0x24);
	int peak = 1;
	for (int i = 0; i < 5000; i++)
		peak = std::max(peak, std::abs(c.sample()));
	char line[128];
	snprintf(line, sizeof(line), "%-8s cymbal  %.3f times the peak of the tom, %.3f expected", name, cymbal / peak, want);
	report(line, std::abs(cymbal / peak - want) < 0.01);
}

template<class Chip>
static void opll(char const *name)
{
	char got[33];
	double size;
	for (int pair = 0; pair < 2; pair++)
		for (bool hat : { false, true })
		{
			// a new chip each time: an operator that still sounds is damped first, and
			// the two phases would restart apart
			player<Chip> c;
			pitches const &p = PAIRS[pair];
			c.write(0x0e, 0x20);
			// the bass drum gets a pitch of its own, which must not matter
			c.write(0x16, 0x20);
			c.write(0x26, 0x05);
			c.write(0x17, p.h & 255);
			c.write(0x27, p.h >> 8);
			c.write(0x18, p.t & 255);
			c.write(0x28, p.t >> 8);
			c.write(0x37, hat ? 0x0f : 0xff);
			c.write(0x38, hat ? 0xff : 0xf0);
			c.run(100);
			int bad = table(c, 0x0e, p, got, size);
			say(name, hat ? "hi-hat" : "cymbal", pair, got, bad);
		}
}

int main()
{
	opl<ymfm::ym3526>("ym3526", 1.0);
	opl<ymfm::y8950>("y8950", 1.0);
	opl<ymfm::ym3812>("ym3812", 1.0);
	opl<ymfm::ymf262>("ymf262", std::sqrt(0.5));
	opl<ymfm::ymf289b>("ymf289b", std::sqrt(0.5));
	opl<ymfm::ymf278b>("ymf278b", std::sqrt(0.5), 192 - 171);
	opll<ymfm::ym2413>("ym2413");
	opll<ymfm::ym2423>("ym2423");
	opll<ymfm::ymf281>("ymf281");
	opll<ymfm::ds1001>("ds1001");
	printf("%d wrong\n", s_wrong);
	return s_wrong != 0;
}
