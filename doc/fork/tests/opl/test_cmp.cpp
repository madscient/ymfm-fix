// OPL test register ($01), ymfm vs real chips and vs YM3812-LLE and YMF262-LLE. Bit 2 is
// in phase_reset_check.
//
// usage: opl_test_cmp [chip|lle|all]
//   chip: the Y8950, the YM3812 and the YMF262 against values measured on a real chip of
//         each (3 recordings per chip). Channel 1 plays a sine that decays, with AM and
//         vibrato at their full depth, and a bit is set and cleared again. Channel 9 has
//         an instrument but is never keyed on. Levels are relative to a sine at -18 dB:
//           full:  bit 0 gives every operator full volume, past the envelope, the volume
//                  and the AM: 23.0 to 23.5 dB, as the modulator, added at volume 63, is
//                  in phase with the carrier. It has no vibrato and halves that of the
//                  sum. Channel 9 stays silent on the Y8950 and the YM3812, and is at
//                  17.5 dB on the YMF262
//           hold:  bit 7 (bit 1 on the YMF262) stops both LFOs. Afterwards the vibrato
//                  goes through 0, +5.4, +12.2, +4.8, 0, -4.9, -12.4, -4.4 cents in steps
//                  of 1024 samples, and the AM starts at 0 and is deepest in the 7th of
//                  them, 4.2 to 4.4 dB down
//           fast:  bit 3 (bit 4 on the YMF262) runs both LFOs 64 (AM) and 1024 (vibrato)
//                  times as fast: the AM shows as sidebands 236.7 Hz away, 18.7 to 19.6 dB
//                  below the carrier
//           decay: bit 3 of the Y8950 and the YM3812 leaves the envelope alone. Bit 4 of
//                  the YMF262 returns every envelope to full: the note stays at 3.6 dB,
//                  channel 9 plays, and afterwards the note decays as from its key on
//           other: the remaining bits do nothing
//   lle:  the YM3812 against YM3812-LLE and the YMF262 against YMF262-LLE, sample by
//         sample, with each bit in turn, for several notes and drums. The difference is
//         given as a percentage of the level of the LLE core, before, while and after the
//         bit is set, and after a later key off. A bit may add 4 % to what the difference
//         is without it, which is not 0 because the AM of ymfm moves in finer steps, and
//         because it adds the first operator of an additive channel of the YM3812 a
//         sample late (up to 6 %), and because it climbs a slow attack in finer steps
//         (up to 30 % at its foot). The control is how much the bit changes the output of the LLE core.
//         The drums are compared one by one, as those of the YM3812 core do not come out
//         on the same sample as the notes
//
// Known from the LLE cores only, not measured on a chip: the drums with a bit set, a key on
// or off while a bit is set, and that an operator that has run out still modulates with
// bit 0. The noise of ymfm is another sequence, so the hi-hat and the snare drum are
// compared only while a bit holds it. The hi-hat is compared with the cymbal at pitch 0:
// the cores give it the phase the cymbal had a sample before, and ymfm that of the same
// sample.
//
// Exit code 1 if anything differs.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

extern "C" {
#include "fmopl2.h"
#include "fmopl3.h"
// not declared in the headers
void FMOPL2_Clock(fmopl2_t *chip);
void FMOPL3_Clock(fmopl3_t *chip);
}

#define private public
#define protected public
#include "ymfm_opl.h"
#undef private
#undef protected

static const double PI = 3.14159265358979323846;
static int s_bad = 0;

static void report(std::string const &what, bool ok)
{
	printf("%-86s %s\n", what.c_str(), ok ? "ok" : "WRONG");
	s_bad += !ok;
}

template<class... Args>
static std::string text(char const *format, Args... args)
{
	char line[256];
	snprintf(line, sizeof(line), format, args...);
	return line;
}

//---- the chips

struct opl2_lle
{
	fmopl2_t *c;
	int last = 0;

	opl2_lle()
	{
		c = static_cast<fmopl2_t *>(calloc(1, sizeof(fmopl2_t)));
		c->input.cs = c->input.wr = c->input.rd = 1;
		c->input.ic = 0;
		for (int i = 0; i < 72 * 40; i++)
			tick();
		// the reset does not reach the LFOs, and they run while it is held
		c->lfo_cnt[0] = c->lfo_cnt[1] = c->vib_cnt[0] = c->vib_cnt[1] = 0;
		c->input.ic = 1;
		sample();
	}
	~opl2_lle() { free(c); }
	bool tick()
	{
		bool done = false;
		for (int m = 0; m < 2; m++)
		{
			c->input.mclk = m;
			int before = c->accm_load1;
			FMOPL2_Clock(c);
			if (c->accm_load1 && !before)
			{
				int v = c->accm_value[1] & 0x3ffff;
				last = (v & 0x20000) ? v - 0x40000 : v;
				done = true;
			}
		}
		return done;
	}
	int sample() { while (!tick()) { } return last; }
	void bus(int address, int data)
	{
		c->input.address = address;
		c->input.data_i = data;
		c->input.cs = c->input.wr = 0;
		for (int i = 0; i < 12; i++)
			tick();
		c->input.cs = c->input.wr = 1;
		for (int i = 0; i < 12; i++)
			tick();
	}
	void write(int reg, int val) { bus(0, reg); bus(1, val); }
};

struct opl3_lle
{
	fmopl3_t *c;
	int last = 0;

	opl3_lle()
	{
		c = static_cast<fmopl3_t *>(calloc(1, sizeof(fmopl3_t)));
		c->input.cs = c->input.wr = c->input.rd = 1;
		c->input.ic = 0;
		for (int i = 0; i < 288 * 40; i++)
			tick();
		c->input.ic = 1;
		sample();
	}
	~opl3_lle() { free(c); }
	bool tick()
	{
		bool done = false;
		for (int m = 0; m < 2; m++)
		{
			c->input.mclk = m;
			int before = c->accm_load_ac;
			FMOPL3_Clock(c);
			if (c->accm_load_ac && !before)
			{
				int v = c->accm_a[1] & 0x7ffff;
				last = (v & 0x40000) ? v - 0x80000 : v;
				done = true;
			}
		}
		return done;
	}
	int sample() { while (!tick()) { } return last; }
	void bus(int address, int data)
	{
		c->input.address = address;
		c->input.data_i = data;
		c->input.cs = c->input.wr = 0;
		for (int i = 0; i < 40; i++)
			tick();
		c->input.cs = c->input.wr = 1;
		for (int i = 0; i < 40; i++)
			tick();
	}
	void write(int reg, int val)
	{
		// without this a key on falls between the slots of the hi-hat and the cymbal, and
		// starts the one a sample after the other
		for (int i = 0; i < 40; i++)
			tick();
		bus((reg >> 8) * 2, reg & 255);
		bus((reg >> 8) * 2 + 1, val);
	}
};

template<class Chip>
struct ymfm_side
{
	ymfm::ymfm_interface intf;
	Chip chip;

	ymfm_side() : chip(intf) { chip.reset(); }
	void write(int reg, int val)
	{
		chip.write((reg >> 8) * 2, uint8_t(reg));
		chip.write((reg >> 8) * 2 + 1, uint8_t(val));
	}
	// the sum of the channels at the scale of the LLE cores, without the DAC of the chip
	int sample()
	{
		typename decltype(chip.m_fm)::output_data o;
		chip.m_fm.clock(chip.m_fm.ALL_CHANNELS);
		chip.m_fm.output(o.clear(), 1, 32767, chip.m_fm.ALL_CHANNELS);
		return o.data[0];
	}
};

struct event { int at, reg, val; };

static void put(std::vector<event> &list, int &at, int reg, int val)
{
	list.push_back({ at, reg, val });
	at += 3;
}

template<class Chip>
static std::vector<int> play(Chip &c, std::vector<event> const &list, int total)
{
	std::vector<int> out;
	size_t next = 0;
	for (int n = 0; n < total; n++)
	{
		if (next < list.size() && list[next].at <= n)
		{
			c.write(list[next].reg, list[next].val);
			next++;
		}
		out.push_back(c.sample());
	}
	return out;
}

//---- chip

static const int FNUM = 920, KEYON = 200, SET = KEYON + 17500, CLEAR = SET + 18900, END = CLEAR + 16800;
// channel 9 is at pitch 577, its carrier at 3 times that
static const double F0 = FNUM * 16.0 / (1 << 20), F9 = 577 * 16.0 / (1 << 20);

// the song of the recordings
template<class Chip>
static std::vector<int> song(int bit, bool opl3)
{
	std::vector<event> e;
	int at = 1, both = opl3 ? 0x31 : 0x01;
	if (opl3)
		put(e, at, 0x105, 1);
	for (int c = 0; c < 9; c += 8)
	{
		int m = c ? 0x12 : 0;
		put(e, at, 0xc0 + c, both);
		put(e, at, 0x20 + m, 0x21);
		put(e, at, 0x40 + m, 0x3f);
		put(e, at, 0x60 + m, 0xf0);
		put(e, at, 0x80 + m, 0x0f);
		put(e, at, 0x23 + m, c ? 0x23 : 0xc1);
		put(e, at, 0x43 + m, c ? 0x18 : 0x10);
		put(e, at, 0x63 + m, c ? 0xf0 : 0xf3);
		put(e, at, 0x83 + m, c ? 0x0f : 0xff);
		put(e, at, 0xa0 + c, (c ? 577 : FNUM) & 255);
		put(e, at, 0xb0 + c, 4 << 2 | (c ? 577 : FNUM) >> 8);
	}
	put(e, at, 0xbd, 0xc0);
	at = KEYON;
	put(e, at, 0xb0, 0x20 | 4 << 2 | FNUM >> 8);
	at = SET;
	put(e, at, 0x01, bit);
	at = CLEAR;
	put(e, at, 0x01, 0);
	ymfm_side<Chip> c;
	return play(c, e, END);
}

// amplitude and phase of a component, in cycles per sample, with a Hann window
static void component(std::vector<int> const &x, int from, int to, double freq, double &amp, double &angle)
{
	double re = 0, im = 0, sum = 0;
	for (int n = from; n < to; n++)
	{
		double w = 0.5 - 0.5 * std::cos(2 * PI * (n - from + 0.5) / (to - from));
		re += w * x[n] * std::cos(2 * PI * freq * n);
		im -= w * x[n] * std::sin(2 * PI * freq * n);
		sum += w;
	}
	amp = 2 * std::hypot(re, im) / sum;
	angle = std::atan2(im, re);
}

// in dB, over the sine at -18 dB: 4084 is full volume
static double level(std::vector<int> const &x, int from, int to, double freq = F0)
{
	double a, p;
	component(x, from, to, freq, a, p);
	return 20 * std::log10(a / 4084 + 1e-9) + 18;
}

// pitch in cents against the note without vibrato
static double cents(std::vector<int> const &x, int from, int to)
{
	int mid = (from + to) / 2;
	double a, p, q;
	component(x, from, mid, F0, a, p);
	component(x, mid, to, F0, a, q);
	double turn = std::remainder(q - p, 2 * PI) / (2 * PI) / (mid - from);
	return 1200 * std::log2(1 + turn / F0);
}

// 13 dB/s: the decay of the recordings, taken out of the levels
static double const SLOPE = 13.0 / 49716;

template<class Chip>
static void chip_values(char const *name, bool opl3)
{
	int const HOLD = opl3 ? 0x02 : 0x80, FAST = opl3 ? 0x10 : 0x08;
	int const MID = (SET + CLEAR) / 2;
	std::vector<int> plain = song<Chip>(0, opl3);
	auto vibrato = [](std::vector<int> const &x, int from, int to) {
		double lo = 99, hi = -99;
		// wide enough to keep channel 9 out, and as long as a step of the vibrato
		for (int n = from; n + 1024 < to; n += 128)
		{
			double c = cents(x, n, n + 1024);
			lo = std::min(lo, c);
			hi = std::max(hi, c);
		}
		return hi - lo;
	};

	{
		std::vector<int> x = song<Chip>(1, opl3);
		// clear of the vibrato, which spreads the sum: the mean over many short windows
		double early = 0, late = 0;
		for (int k = 0; k < 16; k++)
		{
			early += level(x, SET + 10 + k * 512, SET + 522 + k * 512) / 16;
			late += level(x, CLEAR - 8200 + k * 512, CLEAR - 7688 + k * 512) / 16;
		}
		report(text("%s full:  %.1f dB, later %.1f dB", name, early, late), early > 22.5 && early < 24.5 && late > 22.5 && late < 24.5);
		double before = vibrato(x, SET - 9000, SET), during = vibrato(x, SET + 10, CLEAR);
		report(text("%s full:  vibrato %.1f cents before, %.1f during", name, before, during), during > 0.4 * before && during < 0.6 * before);
		double other = level(x, MID - 4000, MID + 4000, F9);
		report(text("%s full:  channel 9 at %.1f dB", name, std::max(other, -99.0)), opl3 ? std::fabs(other - 17.5) < 1 : other < -40);
		report(text("%s full:  afterwards %s", name, std::equal(x.begin() + CLEAR + 10, x.end(), plain.begin() + CLEAR + 10) ? "as without the bit" : "another output"),
			std::equal(x.begin() + CLEAR + 10, x.end(), plain.begin() + CLEAR + 10));
	}
	{
		std::vector<int> x = song<Chip>(HOLD, opl3);
		static double const want[8] = { 0, 5.4, 12.2, 4.8, 0, -4.9, -12.4, -4.4 };
		double worst = 0, moves = 0, depth = 0, base = level(x, SET + 10, SET + 1034);
		for (int n = SET + 10; n + 1024 < CLEAR; n += 1024)
			moves = std::max(moves, std::max(std::fabs(cents(x, n, n + 1024)), std::fabs(level(x, n, n + 1024) - base + SLOPE * (n - SET - 10))));
		report(text("%s hold:  AM and vibrato move by %.2f dB or cents", name, moves), moves < 0.5);
		std::string steps;
		for (int k = 0; k < 16; k++)
		{
			double c = cents(x, CLEAR + 40 + k * 1024, CLEAR + 984 + k * 1024);
			worst = std::max(worst, std::fabs(c - want[k & 7]));
			if (k < 8)
				steps += text(" %+.1f", c);
		}
		report(text("%s hold:  steps afterwards%s", name, steps.c_str()), worst < 1.5);
		int deepest = 0;
		base = level(x, CLEAR + 40, CLEAR + 984);
		for (int k = 0; k < 13; k++)
		{
			double d = level(x, CLEAR + 40 + k * 1024, CLEAR + 984 + k * 1024) - base + SLOPE * k * 1024;
			if (d < depth)
			{
				depth = d;
				deepest = k + 1;
			}
		}
		report(text("%s hold:  AM deepest in step %d, %.1f dB", name, deepest, depth), deepest == 7 && std::fabs(depth + 4.3) < 0.5);
	}
	{
		std::vector<int> x = song<Chip>(FAST, opl3);
		double a, lo, hi, p;
		component(x, SET + 10, SET + 10 + 16800, F0, a, p);
		component(x, SET + 10, SET + 10 + 16800, F0 - 1.0 / 210, lo, p);
		component(x, SET + 10, SET + 10 + 16800, F0 + 1.0 / 210, hi, p);
		double side = 20 * std::log10((lo + hi) / 2 / a);
		report(text("%s fast:  sidebands 236.7 Hz away at %.1f dB", name, side), side > -19.9 && side < -18.4);
		double early = level(x, SET + 10, SET + 4210), late = level(x, CLEAR - 4200, CLEAR), other = level(x, MID - 4000, MID + 4000, 3 * F9);
		double slope = (late - early) / ((CLEAR - SET - 4210) / 49716.0);
		report(text("%s decay: %.1f dB, %.1f dB/s", name, early, slope), opl3 ? std::fabs(early - 3.6) < 0.5 && std::fabs(slope) < 0.3 : std::fabs(slope + 13.0) < 1);
		report(text("%s decay: channel 9 at %.1f dB", name, std::max(other, -99.0)), opl3 ? std::fabs(other) < 1 : other < -40);
		if (opl3)
		{
			// one whole cycle of the AM, wherever it starts
			double then = 0, start = 0;
			for (int k = 0; k < 21; k++)
			{
				then += level(x, CLEAR + 40 + k * 640, CLEAR + 680 + k * 640) / 21;
				start += level(plain, KEYON + 40 + k * 640, KEYON + 680 + k * 640) / 21;
			}
			report(text("%s decay: afterwards %+.1f dB from the start of the note", name, then - start), std::fabs(then - start) < 0.3);
		}
	}
	std::string moved;
	for (int bit : { 0x02, 0x08, 0x10, 0x20, 0x40, 0x80 })
		if (bit != HOLD && bit != FAST && song<Chip>(bit, opl3) != plain)
			moved += text(" %02X", bit);
	report(text("%s other: %s", name, moved.empty() ? "no change" : ("change with" + moved).c_str()), moved.empty());
}

//---- lle

struct note { int ch, fnum, block, c20, c40, c60, c80, m20, m40, m60, m80, c0; };

struct tune
{
	char const *name;
	std::vector<note> notes;
	int bd;                 // rhythm mode and keys
	int keyon, keyoff;      // in 16ths of the length
	bool noise;             // compare only while a bit holds the noise
};

static const int TOTAL = 6000;

static std::vector<tune> tunes()
{
	note sine = { 0, 920, 4, 0xc1, 0x10, 0xf6, 0xf7, 0x21, 0x3f, 0xf0, 0x0f, 1 };
	note fm = { 0, 600, 4, 0xe1, 0x10, 0xf6, 0x47, 0xe2, 0x18, 0xf9, 0xff, 0 };
	note both = { 4, 400, 5, 0x21, 0x14, 0x86, 0x26, 0x01, 0x20, 0xf8, 0xf8, 1 };
	note slow = { 0, 600, 4, 0xe1, 0x08, 0x54, 0x37, 0x22, 0x20, 0x43, 0x46, 0 };
	note bass = { 6, 500, 2, 0x21, 0x08, 0xf7, 0xf7, 0x21, 0x10, 0xf7, 0xf7, 0 };
	// the modulator is the hi-hat or the tom, the carrier the snare drum or the cymbal
	note snare_hihat = { 7, 600, 3, 0x22, 0x08, 0xf6, 0xf6, 0x23, 0x08, 0xf6, 0xf6, 0 };
	note tom = { 8, 450, 3, 0x21, 0x3f, 0xf5, 0xf6, 0x22, 0x08, 0xf6, 0xf6, 0 };
	note cymbal = { 8, 450, 3, 0x21, 0x08, 0xf5, 0xf6, 0x22, 0x3f, 0x06, 0xf6, 0 };
	// without an attack, the key on only restarts the phase, which the cymbal uses too
	note silent_hihat = { 7, 600, 3, 0x22, 0x3f, 0x06, 0xf6, 0x23, 0x3f, 0x06, 0xf6, 0 };
	return {
		{ "sine", { sine }, 0xc0, 0, 12, false },
		{ "FM and additive", { fm, both }, 0xc0, 0, 12, false },
		{ "slow attack", { slow }, 0xc0, 0, 12, false },
		{ "key on while set", { slow, both }, 0xc0, 6, 12, false },
		{ "key off while set", { fm, both }, 0xc0, 0, 6, false },
		{ "bass drum", { bass }, 0xf0, 0, 12, false },
		{ "tom", { tom }, 0xe4, 0, 12, false },
		{ "cymbal", { cymbal }, 0xe2, 0, 12, false },
		{ "cymbal, both keys", { silent_hihat, cymbal }, 0xe3, 0, 12, false },
		{ "snare drum", { snare_hihat }, 0xe8, 0, 12, true },
		{ "hi-hat", { snare_hihat }, 0xe1, 0, 12, true },
	};
}

static std::vector<event> events(tune const &t, bool opl3, int bit)
{
	std::vector<event> e;
	int at = 4;
	if (opl3)
	{
		put(e, at, 0x105, 1);
		// both outputs, for the channels that play with nothing written
		for (int c = 0; c < 9; c++)
		{
			put(e, at, 0xc0 + c, 0x30);
			put(e, at, 0x1c0 + c, 0x30);
		}
	}
	put(e, at, 0xbd, t.bd & 0xe0);
	for (note const &n : t.notes)
	{
		int m = n.ch + (n.ch / 3) * 5;
		put(e, at, 0xc0 + n.ch, n.c0 | (opl3 ? 0x30 : 0));
		int const regs[4] = { 0x20, 0x40, 0x60, 0x80 };
		int const mod[4] = { n.m20, n.m40, n.m60, n.m80 }, car[4] = { n.c20, n.c40, n.c60, n.c80 };
		for (int k = 0; k < 4; k++)
		{
			put(e, at, regs[k] + m, mod[k]);
			put(e, at, regs[k] + 3 + m, car[k]);
		}
		put(e, at, 0xa0 + n.ch, n.fnum & 255);
		if (t.bd & 0x20)
			put(e, at, 0xb0 + n.ch, n.block << 2 | n.fnum >> 8);
	}
	for (int key = 1; key >= 0; key--)
	{
		at = key ? 220 + t.keyon * TOTAL / 16 : t.keyoff * TOTAL / 16;
		if (t.bd & 0x20)
			put(e, at, 0xbd, (t.bd & 0xe0) | (key ? t.bd & 0x1f : 0));
		else
			for (note const &n : t.notes)
				put(e, at, 0xb0 + n.ch, key << 5 | n.block << 2 | n.fnum >> 8);
	}
	at = TOTAL / 4;
	put(e, at, 0x01, bit);
	at = TOTAL / 2;
	put(e, at, 0x01, 0);
	std::stable_sort(e.begin(), e.end(), [](event const &a, event const &b) { return a.at < b.at; });
	return e;
}

// the output of the LLE cores comes through this much later
static const int LAG = 2;

static double difference(std::vector<int> const &ref, std::vector<int> const &y, int from, int to, int lag)
{
	double d = 0, r = 0;
	for (int n = from; n < to; n++)
	{
		d += std::pow(double(ref[n + lag] - y[n]), 2);
		r += std::pow(double(ref[n + lag]), 2);
	}
	// a section in which the core is silent has to be silent
	return r > 0 ? 100 * std::sqrt(d / r) : (d > 0 ? 999 : 0);
}

template<class Chip>
static std::vector<int> play_from(std::vector<event> const &e, int lfo, int eg, int total = TOTAL)
{
	ymfm_side<Chip> s;
	s.chip.m_fm.m_regs.m_lfo_pm_counter = uint16_t(6 * 1024 + lfo);
	s.chip.m_fm.m_regs.m_lfo_am_counter = uint16_t(lfo);
	s.chip.m_fm.m_env_counter = eg * 4;
	return play(s, e, total);
}

template<class Lle, class Chip>
static void against(char const *name, bool opl3)
{
	int const HOLD = opl3 ? 0x02 : 0x80;
	int const FAST = opl3 ? 0x10 : 0x08;
	std::vector<tune> const list = tunes();

	// the envelopes of the two do not count from the same sample; the slow note shows it,
	// as its rates repeat after 1024 samples
	int start = 0;
	{
		int const SHORT = 3000;
		std::vector<event> e = events(list[2], opl3, 0);
		Lle l;
		std::vector<int> x = play(l, e, SHORT);
		double best = 1e99;
		for (int eg = 0; eg < 1024; eg++)
		{
			double d = difference(x, play_from<Chip>(e, 0, eg, SHORT), 260, SHORT - 20, LAG);
			if (d < best)
			{
				best = d;
				start = eg;
			}
		}
	}

	for (tune const &t : list)
	{
		std::vector<int> plain;
		double without[4] = { 0, 0, 0, 0 };
		for (int bit : { 0x00, 0x01, 0x02, 0x08, 0x10, 0x20, 0x40, 0x80 })
		{
			bool drum = t.bd & 0x20;
			// neither LFO reaches a drum, unless its instrument asks for it
			bool works = bit == 0x01 || (bit == HOLD && (t.noise || !drum)) || (bit == FAST && !drum);
			if (bit != 0 && ((t.noise && bit != HOLD) || (!works && &t - &list[0] > 1)))
				continue;
			// these play every operator of the YMF262, the ones with noise too
			if (opl3 && drum && (bit == 0x01 || bit == 0x10))
				continue;
			// the hi-hat, which is noise, sounds even without an attack
			if (bit == 0x01 && drum && (t.bd & 0x01))
				continue;
			std::vector<event> e = events(t, opl3, bit);
			Lle l;
			std::vector<int> x = play(l, e, TOTAL);
			// clear of the samples around the writes to $01, and of the 23 samples the
			// core takes to fill its noise generator
			int const cut[4][2] = { { 260, TOTAL / 4 - 8 }, { TOTAL / 4 + (t.noise ? 40 : 8), TOTAL / 2 - 8 }, { TOTAL / 2 + 8, TOTAL * 3 / 4 }, { TOTAL * 3 / 4, TOTAL - 20 } };
			double best = 1e99, got[4] = { 0, 0, 0, 0 };
			for (int lfo = 0; lfo < 4; lfo++)
				for (int eg = start - 1; eg <= start + 1; eg++)
				{
					std::vector<int> y = play_from<Chip>(e, lfo, eg);
					for (int lag = LAG - drum; lag <= LAG + drum; lag++)
					{
						double sum = 0, here[4];
						for (int k = 0; k < 4; k++)
							sum += here[k] = (t.noise && k != 1) ? 0 : difference(x, y, cut[k][0], cut[k][1], lag);
						if (sum < best)
						{
							best = sum;
							std::copy(here, here + 4, got);
						}
					}
				}
			if (bit == 0)
			{
				plain = x;
				if (t.noise)
					continue;
				std::copy(got, got + 4, without);
			}
			double control = difference(x, plain, cut[1][0], TOTAL - 20, 0);
			bool ok = (control > 0.01) == works;
			for (int k = 0; k < 4; k++)
				ok = ok && got[k] < (bit == 0 ? (&t == &list[2] ? 35.0 : 8.0) : without[k] + 4);
			report(text("%s %-17s %02X: %5.1f %5.1f %5.1f %5.1f %%, the bit changes %.0f %%", name, t.name, bit, got[0], got[1], got[2], got[3], control), ok);
		}
	}
}

int main(int argc, char **argv)
{
	std::string what = argc > 1 ? argv[1] : "all";
	if (what != "chip" && what != "lle" && what != "all")
	{
		printf("usage: opl_test_cmp [chip|lle|all]\n");
		return 2;
	}
	if (what != "lle")
	{
		chip_values<ymfm::y8950>("y8950 ", false);
		chip_values<ymfm::ym3812>("ym3812", false);
		chip_values<ymfm::ymf262>("ymf262", true);
	}
	if (what != "chip")
	{
		printf("%-28s difference before, while set, after, after the key off\n", "");
		against<opl2_lle, ymfm::ym3812>("ym3812", false);
		against<opl3_lle, ymfm::ymf262>("ymf262", true);
	}
	printf("%d wrong\n", s_bad);
	return s_bad ? 1 : 0;
}
