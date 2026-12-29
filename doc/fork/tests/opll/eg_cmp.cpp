// YM2413 envelope generator, ymfm vs Nuked-OPLL (upstream issue #78 items 3 and 4,
// and #68).
//
// usage: opll_eg_cmp [ksr|mod|rhythm|phase|range|attack|all]
//   ksr: KSR on the DP rate and the fixed release rates. Carrier of channel 0, user
//        instrument, AR 15. Each fixed rate is run next to a control that reaches the
//        same nominal rate through the instrument data:
//          RR 7:  control EGT 1 with RR 7 (release); fixed EGT 0 with RR 0 (release)
//          RS 5:  control EGT 1 with RR 5 (release); fixed SUS on (release)
//          DP 12: control DR 12 with SL 15 (decay); fixed key on again after a key
//                 off that held the level at 0 dB
//        with KSR 0 and 1, block 0 and 7, F-number bit 8 set (key code 2 * block + 1).
//        Prints the samples the envelope takes from 12 dB to 36 dB, starting from
//        0 dB. Where the reference applies KSR to a fixed rate, the fixed run takes
//        as long as its control; the last column compares fixed/control between the two.
//   mod: the modulator after key off. Prints its envelope at key off and the change
//        over the next 100 ms, in dB. User instrument on channel 0 (EGT 1 with RR 7,
//        EGT 0, SUS on) and channel 8 with rhythm mode off; then rhythm mode with BD,
//        HH and TOM keyed (the modulators of channels 6, 7 and 8).
//   rhythm: how fast HH and TOM (built-in data, EGT 0, RR 7 and RR 9) fall after key
//        off, with SUS off and on: the samples from 12 dB to 36 dB.
//   phase: which attack resets the phase. The two operators leave DP at different times,
//        as their levels differ at the key on. Prints the samples since the phase of
//        each operator was last reset (its phase divided by its step), 3000 samples
//        after the last key on, and the difference between the two: 0 where both were
//        reset together. User instrument on channels 0 and 7, then BD, and HH, SD, TOM
//        and CYM with one of the two operators of the channel keyed again while the
//        other stays keyed.
//   range: the envelope's step and range (upstream issue #78 items 1 and 2). Carrier of
//        channel 0, F-number 290, block 4, KSR 0:
//          step:   DR 2 from 0 dB to 30 dB; the median step in dB and in samples
//          bottom: RR 4 after key off; the last levels before the envelope ends
//          SL:     DR 4 held with SL 14 and SL 15; where the decay stops
//          attack: AR 4 and AR 3 from silence; the number of levels and the first ones
//   attack: reference only, not counted in the exit code. The attack from silence at
//        rates 44 to 59 (AR 11 to 14, KSR 0 and 1, block 0 to 7, F-number 290; rates
//        from 60 up reach 0 dB at once), compared sample by sample from the first
//        sample that leaves silence until 0 dB.
//
// The envelope is in dB: ymfm's attenuation is 10 bits of 0.09375 dB, Nuked-OPLL's
// eg_level 7 bits of 0.375 dB. The 12-36 dB window stays inside both ranges, and
// inside the DP stage of both (ymfm leaves DP at 48 dB, Nuked-OPLL at 46.5 dB).
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <type_traits>
#include <vector>

extern "C" {
#include "opll.h"
}

#define private public
#define protected public
#include "ymfm_opl.h"
#undef private
#undef protected

// 3579545 Hz / 72
static const int SAMPLES_100MS = 4972;

struct nuked_side
{
	opll_t c;
	int slot[9][2];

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
	double eg_db(int ch, int op) const { return c.eg_level[slot[ch][op]] * 0.375; }
	// the phases are kept one place later than the levels; find_slots() checks this
	uint32_t phase(int ch, int op) const { return c.pg_phase[(slot[ch][op] + 1) % 18]; }
};

struct ymfm_side
{
	ymfm::ymfm_interface intf;
	ymfm::ym2413 chip;

	ymfm_side() : chip(intf) { chip.reset(); }
	void samples(int n)
	{
		ymfm::ym2413::output_data o;
		for (int i = 0; i < n; i++)
			chip.generate(&o, 1);
	}
	void write(int reg, int val)
	{
		chip.write(0, uint8_t(reg));
		chip.write(1, uint8_t(val));
	}
	double eg_db(int ch, int op) const
	{
		return chip.m_fm.debug_channel(ch)->debug_operator(op)->debug_eg_attenuation() * 0.09375;
	}
	uint32_t phase(int ch, int op) const { return chip.m_fm.debug_channel(ch)->debug_operator(op)->m_phase; }
};

// Nuked-OPLL keeps eg_level[] in the order the chip visits the operators. Find the
// index of each operator by keying one channel with AR 15 on one operator and AR 0
// on the other: only that operator leaves 0x7f.
static bool find_slots(int slot[9][2])
{
	for (int ch = 0; ch < 9; ch++)
		for (int op = 0; op < 2; op++)
		{
			nuked_side n;
			n.write(0x00, 0x01);
			n.write(0x01, 0x01);
			n.write(0x04, op == 0 ? 0xf0 : 0x00);
			n.write(0x05, op == 1 ? 0xf0 : 0x00);
			n.write(0x30 + ch, 0x00);
			n.write(0x10 + ch, 0x20);
			n.write(0x20 + ch, 0x19);
			n.samples(8);
			int found = -1, moved = 0;
			for (int i = 0; i < 18; i++)
				if (n.c.eg_level[i] != 0x7f)
				{
					found = i;
					moved++;
				}
			if (moved != 1)
			{
				printf("slot search: channel %d operator %d moved %d slots\n", ch, op, moved);
				return false;
			}
			// only this channel has an F-number, and only this operator has MUL 1
			// (the other has MUL 0, half the step)
			uint32_t before[18], step = 0;
			int fastest = -1;
			n.write(0x00, op == 0 ? 0x01 : 0x00);
			n.write(0x01, op == 1 ? 0x01 : 0x00);
			n.samples(2);
			memcpy(before, n.c.pg_phase, sizeof(before));
			n.samples(1);
			for (int i = 0; i < 18; i++)
				if (n.c.pg_phase[i] - before[i] > step)
				{
					step = n.c.pg_phase[i] - before[i];
					fastest = i;
				}
			if (fastest != (found + 1) % 18)
			{
				printf("slot search: channel %d operator %d has its level in %d and its phase in %d\n", ch, op, found, fastest);
				return false;
			}
			slot[ch][op] = found;
		}
	return true;
}

// wait until the operator is below from_db (past the attack), then count the samples
// from the first one at or above from_db to the first one at or above to_db; -1 if
// not reached. Waiting for exactly 0 dB is not enough: at the fastest rates the
// envelope has already left 0 dB by the first sample that is looked at.
template<class Chip>
static int span(Chip &c, int ch, int op, double from_db, double to_db, int limit)
{
	int t = 0;
	while (c.eg_db(ch, op) >= from_db && t < limit)
	{
		c.samples(1);
		t++;
	}
	int ta = -1;
	for (; t < limit; t++)
	{
		double db = c.eg_db(ch, op);
		if (ta < 0 && db >= from_db)
			ta = t;
		if (db >= to_db)
			return ta < 0 ? -1 : t - ta;
		c.samples(1);
	}
	return -1;
}

enum ksr_run { RR7_CONTROL, RR7_FIXED, RS5_CONTROL, RS5_FIXED, DP12_CONTROL, DP12_FIXED };

template<class Chip>
static int measure_ksr(Chip &c, ksr_run k, int ksr, int block)
{
	int egt = (k == RR7_FIXED) ? 0 : 1;
	int ardr = (k == DP12_CONTROL) ? 0xfc : 0xf0;
	int slrr = (k == RR7_CONTROL) ? 0x07 : (k == RS5_CONTROL) ? 0x05 : (k == DP12_CONTROL) ? 0xf0 : 0x00;
	int sus = (k == RS5_FIXED) ? 1 : 0;
	c.write(0x00, 0x21);                          // modulator: EGT 1, MUL 1
	c.write(0x01, (egt << 5) | (ksr << 4) | 0x01);
	c.write(0x02, 0x3f);                          // modulator TL 63
	c.write(0x03, 0x00);
	c.write(0x04, 0xf0);
	c.write(0x05, ardr);
	c.write(0x06, 0x00);
	c.write(0x07, slrr);
	c.write(0x30, 0x00);                          // user instrument, volume 0
	c.write(0x10, 0x20);
	int r20 = (sus << 5) | (block << 1) | 0x01;
	c.write(0x20, r20 | 0x10);
	if (k == DP12_CONTROL)
		return span(c, 0, 1, 12.0, 36.0, 400000);
	c.samples(2000);
	c.write(0x20, r20);
	if (k == DP12_FIXED)
	{
		c.samples(2000);
		c.write(0x20, r20 | 0x10);
	}
	return span(c, 0, 1, 12.0, 36.0, 400000);
}

template<class Chip>
static int run_ksr(ksr_run k, int ksr, int block, int slot[9][2])
{
	Chip c;
	if constexpr (std::is_same<Chip, nuked_side>::value)
		memcpy(c.slot, slot, sizeof(c.slot));
	return measure_ksr(c, k, ksr, block);
}

static int report_ksr(int slot[9][2])
{
	static const struct { const char *name; ksr_run control, fixed; } rates[] = {
		{ "RR 7 ", RR7_CONTROL, RR7_FIXED },
		{ "RS 5 ", RS5_CONTROL, RS5_FIXED },
		{ "DP 12", DP12_CONTROL, DP12_FIXED },
	};
	printf("== ksr: samples from 12 dB to 36 dB, carrier of channel 0\n");
	printf("   rate   KSR blk | Nuked control  fixed | ymfm control  fixed | fixed/control Nuked  ymfm\n");
	int differ = 0, rows = 0;
	for (auto &r : rates)
		for (int ksr = 0; ksr < 2; ksr++)
			for (int block : { 0, 7 })
			{
				int nc = run_ksr<nuked_side>(r.control, ksr, block, slot);
				int nf = run_ksr<nuked_side>(r.fixed, ksr, block, slot);
				int yc = run_ksr<ymfm_side>(r.control, ksr, block, slot);
				int yf = run_ksr<ymfm_side>(r.fixed, ksr, block, slot);
				double nr = double(nf) / nc, yr = double(yf) / yc;
				// the EG counters of the two models start at different points, so a
				// span can be off by one counter period; 5 % is far below the factor
				// of 2 that one step of the rate's upper bits gives
				bool bad = nc <= 0 || nf <= 0 || yc <= 0 || yf <= 0 || std::fabs(yr / nr - 1) > 0.05;
				differ += bad;
				rows++;
				printf("   %s   %d   %d  | %13d %6d | %12d %6d | %19.3f %5.3f%s\n", r.name, ksr, block, nc, nf, yc, yf, nr, yr,
					bad ? "  differs" : "");
			}
	printf("   %d of %d rows differ\n", differ, rows);
	return differ;
}

enum mod_run { MOD_EGT1, MOD_EGT0, MOD_SUS };

template<class Chip>
static void measure_mod(Chip &c, int ch, mod_run k, double &at_off, double &change)
{
	int egt = (k == MOD_EGT0) ? 0 : 1;
	int rr = (k == MOD_EGT1) ? 0x07 : 0x00;
	int sus = (k == MOD_SUS) ? 1 : 0;
	c.write(0x00, (egt << 5) | 0x01);             // modulator: EGT, KSR 0, MUL 1
	c.write(0x01, 0x21);
	c.write(0x02, 0x00);
	c.write(0x03, 0x00);
	c.write(0x04, 0xf0);
	c.write(0x05, 0xf0);
	c.write(0x06, rr);                            // modulator SL 0, RR
	c.write(0x07, 0x07);
	c.write(0x30 + ch, 0x00);
	c.write(0x10 + ch, 0x20);
	int r20 = (sus << 5) | (4 << 1) | 0x01;
	c.write(0x20 + ch, r20 | 0x10);
	c.samples(2000);
	c.write(0x20 + ch, r20);
	c.samples(4);
	at_off = c.eg_db(ch, 0);
	c.samples(SAMPLES_100MS);
	change = c.eg_db(ch, 0) - at_off;
}

// BD, HH and TOM keyed through $0E, then all keyed off. The BD modulator keeps
// decaying while keyed (EGT 0, RR 10 in the built-in data) and reaches the bottom of
// the 48 dB range in about 1000 samples, after which holding and releasing look the
// same; so the key off comes after 200.
template<class Chip>
static void measure_rhythm(Chip &c, double at_off[3], double change[3])
{
	for (int ch = 6; ch < 9; ch++)
	{
		c.write(0x10 + ch, 0x20);
		c.write(0x20 + ch, (4 << 1) | 0x01);
		c.write(0x30 + ch, 0x00);
	}
	c.write(0x0e, 0x20);
	c.samples(100);
	c.write(0x0e, 0x20 | 0x10 | 0x04 | 0x01);
	c.samples(200);
	c.write(0x0e, 0x20);
	c.samples(4);
	for (int i = 0; i < 3; i++)
		at_off[i] = c.eg_db(6 + i, 0);
	c.samples(SAMPLES_100MS);
	for (int i = 0; i < 3; i++)
		change[i] = c.eg_db(6 + i, 0) - at_off[i];
}

// HH (bit 0 of $0E, modulator of channel 7) or TOM (bit 2, modulator of channel 8)
// keyed alone for 200 samples, then keyed off; the span is taken after the key off
template<class Chip>
static int measure_rhythm_release(Chip &c, int ch, bool sus)
{
	c.write(0x10 + ch, 0x20);
	c.write(0x20 + ch, (sus ? 0x20 : 0x00) | (4 << 1) | 0x01);
	c.write(0x30 + ch, 0x00);
	c.write(0x0e, 0x20);
	c.samples(100);
	c.write(0x0e, 0x20 | (ch == 7 ? 0x01 : 0x04));
	c.samples(200);
	c.write(0x0e, 0x20);
	return span(c, ch, 0, 12.0, 36.0, 400000);
}

static int report_rhythm(int slot[9][2])
{
	printf("== rhythm: HH and TOM after key off, samples from 12 dB to 36 dB\n");
	printf("   case        |  Nuked   ymfm  ymfm/Nuked\n");
	static const struct { const char *name; int ch; bool sus; } cases[] = {
		{ "HH         ", 7, false },
		{ "TOM        ", 8, false },
		{ "HH  SUS on ", 7, true },
		{ "TOM SUS on ", 8, true },
	};
	int differ = 0, rows = 0;
	for (auto &r : cases)
	{
		nuked_side n;
		memcpy(n.slot, slot, sizeof(n.slot));
		ymfm_side y;
		int ns = measure_rhythm_release(n, r.ch, r.sus);
		int ys = measure_rhythm_release(y, r.ch, r.sus);
		double ratio = double(ys) / ns;
		// the same 5 % as in report_ksr
		bool bad = ns <= 0 || ys <= 0 || std::fabs(ratio - 1) > 0.05;
		differ += bad;
		rows++;
		printf("   %s | %6d %6d  %10.3f%s\n", r.name, ns, ys, ratio, bad ? "  differs" : "");
	}
	printf("   %d of %d rows differ\n", differ, rows);
	return differ;
}

struct phase_age { int mod, car; };

// samples since each operator's phase was last reset; neither model wraps the phase
// it keeps, so it can be divided by its step
template<class Chip>
static phase_age measure_age(Chip &c, int ch)
{
	uint32_t m = c.phase(ch, 0), k = c.phase(ch, 1);
	c.samples(1);
	uint32_t dm = c.phase(ch, 0) - m, dk = c.phase(ch, 1) - k;
	return phase_age{ dm != 0 ? int(m / dm) : -1, dk != 0 ? int(k / dk) : -1 };
}

// user instrument; the level each operator has at the key on
enum phase_level { AT_0DB, AT_24DB, SILENT };

template<class Chip>
static phase_age measure_phase(Chip &c, int ch, phase_level mod, phase_level car)
{
	// DR 8 and SL 8 for 24 dB; the modulator does not release, so it falls silent
	// while keyed (EGT 0, RR 15), the carrier after the key off (RR 15)
	c.write(0x00, mod == SILENT ? 0x01 : 0x21);   // KSR 0, MUL 1
	c.write(0x01, 0x22);                          // EGT 1, KSR 0, MUL 2
	c.write(0x02, 0x3f);
	c.write(0x03, 0x00);
	c.write(0x04, mod == AT_24DB ? 0xf8 : 0xf0);
	c.write(0x05, car == AT_24DB ? 0xf8 : 0xf0);
	c.write(0x06, mod == AT_24DB ? 0x80 : mod == SILENT ? 0x0f : 0x00);
	c.write(0x07, car == AT_24DB ? 0x80 : car == SILENT ? 0x0f : 0x00);
	c.write(0x30 + ch, 0x00);
	c.write(0x10 + ch, 0x22);
	c.write(0x20 + ch, 0x19);
	c.samples(5000);
	c.write(0x20 + ch, 0x09);
	c.samples(100);
	c.write(0x20 + ch, 0x19);
	c.samples(3000);
	return measure_age(c, ch);
}

// the keys in `first` for 200 samples, then those in `off` keyed off and on again
template<class Chip>
static phase_age measure_rhythm_phase(Chip &c, int ch, int first, int off)
{
	for (int i = 6; i < 9; i++)
	{
		c.write(0x10 + i, 0x20);
		c.write(0x20 + i, (4 << 1) | 0x01);
		c.write(0x30 + i, 0x00);
	}
	c.write(0x0e, 0x20);
	c.samples(100);
	c.write(0x0e, 0x20 | first);
	c.samples(200);
	c.write(0x0e, 0x20 | (first & ~off));
	c.samples(100);
	c.write(0x0e, 0x20 | first);
	c.samples(3000);
	return measure_age(c, ch);
}

static int report_phase(int slot[9][2])
{
	printf("== phase: samples since the phase was last reset, 3000 samples after the last key on\n");
	printf("   case                           | Nuked  mod   car  diff | ymfm  mod   car  diff\n");
	int differ = 0, rows = 0;
	auto row = [&](const char *name, phase_age n, phase_age y) {
		int nd = n.mod - n.car, yd = y.mod - y.car;
		// reset together or not; where not, the two models' EG counters start at
		// different points, and at the DP rates the steps repeat every 8 samples
		bool bad = n.mod < 0 || n.car < 0 || y.mod < 0 || y.car < 0 || (std::abs(nd) <= 1) != (std::abs(yd) <= 1) || std::abs(nd - yd) > 16;
		differ += bad;
		rows++;
		printf("   %-30s | %10d %5d %5d | %9d %5d %5d%s\n", name, n.mod, n.car, nd, y.mod, y.car, yd, bad ? "  differs" : "");
	};
	static const struct { const char *name; int ch; phase_level mod, car; } cases[] = {
		{ "ch 0, mod leaves DP first", 0, AT_24DB, AT_0DB },
		{ "ch 0, car leaves DP first", 0, AT_0DB, AT_24DB },
		{ "ch 0, mod silent at key on", 0, SILENT, AT_0DB },
		{ "ch 0, car silent at key on", 0, AT_0DB, SILENT },
		{ "ch 7, mod leaves DP first", 7, AT_24DB, AT_0DB },
	};
	for (auto &r : cases)
	{
		nuked_side n;
		memcpy(n.slot, slot, sizeof(n.slot));
		ymfm_side y;
		phase_age na = measure_phase(n, r.ch, r.mod, r.car);
		row(r.name, na, measure_phase(y, r.ch, r.mod, r.car));
	}
	static const struct { const char *name; int ch, first, off; } drums[] = {
		{ "rhythm BD", 6, 0x10, 0x10 },
		{ "rhythm HH again, SD keyed", 7, 0x09, 0x01 },
		{ "rhythm SD again, HH keyed", 7, 0x09, 0x08 },
		{ "rhythm TOM again, CYM keyed", 8, 0x06, 0x04 },
		{ "rhythm CYM again, TOM keyed", 8, 0x06, 0x02 },
	};
	for (auto &r : drums)
	{
		nuked_side n;
		memcpy(n.slot, slot, sizeof(n.slot));
		ymfm_side y;
		phase_age na = measure_rhythm_phase(n, r.ch, r.first, r.off);
		row(r.name, na, measure_rhythm_phase(y, r.ch, r.first, r.off));
	}
	printf("   %d of %d rows differ\n", differ, rows);
	return differ;
}

// carrier of channel 0 alone (modulator AR 0, TL 63), F-number 290, block 4, KSR 0
template<class Chip>
static void program_carrier(Chip &c, int ar, int dr, int sl, int rr)
{
	c.write(0x00, 0x21);
	c.write(0x01, 0x21);                          // carrier EGT 1, KSR 0, MUL 1
	c.write(0x02, 0x3f);
	c.write(0x03, 0x00);
	c.write(0x04, 0x00);                          // modulator AR 0
	c.write(0x05, (ar << 4) | dr);
	c.write(0x06, 0x00);
	c.write(0x07, (sl << 4) | rr);
	c.write(0x30, 0x00);
	c.write(0x10, 0x22);                          // F-number 290
}

// the levels the envelope passes through, consecutive repeats removed, with the sample
// at which each one starts; stops after `samples` or once stop(level) is true
template<class Chip, class Stop>
static void trace(Chip &c, int samples, std::vector<double> &levels, std::vector<int> &at, Stop stop)
{
	for (int t = 0; t < samples; t++)
	{
		double db = c.eg_db(0, 1);
		if (levels.empty() || db != levels.back())
		{
			levels.push_back(db);
			at.push_back(t);
		}
		if (stop(db))
			break;
		c.samples(1);
	}
}

struct range_result
{
	double step_db = 0;          // median step from 0 dB to 30 dB
	int step_samples = 0;        // median samples between steps
	double speed = 0;            // dB per 1000 samples over the same span
	std::vector<double> bottom;  // the last levels of the release
	double sl14 = 0, sl15 = 0;   // where the decay stops
	std::vector<double> attack4, attack3;
	int attack4_samples = 0, attack3_samples = 0;   // from key on to 0 dB
	// levels of the attack held for 100 samples or more: what shows as flat
	// steps in the output (the chip climbs in bursts of a few levels)
	int attack4_held = 0, attack3_held = 0;
};

static double median(std::vector<double> v)
{
	if (v.empty())
		return 0;
	std::sort(v.begin(), v.end());
	return v[v.size() / 2];
}

template<class Chip>
static range_result measure_range(int slot[9][2])
{
	range_result r;
	auto make = [&](Chip &c) {
		if constexpr (std::is_same<Chip, nuked_side>::value)
			memcpy(c.slot, slot, sizeof(c.slot));
	};
	{
		Chip c;
		make(c);
		program_carrier(c, 15, 2, 15, 0);
		c.write(0x20, 0x19);                      // key on, block 4
		// ymfm takes the write at once and has not attacked yet; start from 0 dB
		for (int t = 0; t < 10000 && c.eg_db(0, 1) != 0; t++)
			c.samples(1);
		std::vector<double> lv;
		std::vector<int> at;
		trace(c, 2000000, lv, at, [](double db) { return db >= 30.0; });
		std::vector<double> steps, gaps;
		for (size_t i = 2; i < lv.size(); i++)     // from the second step on: the first one starts at the key on
		{
			steps.push_back(lv[i] - lv[i - 1]);
			gaps.push_back(at[i] - at[i - 1]);
		}
		r.step_db = median(steps);
		r.step_samples = int(median(gaps));
		if (lv.size() > 2)
			r.speed = (lv.back() - lv[1]) / (at.back() - at[1]) * 1000;
	}
	{
		Chip c;
		make(c);
		program_carrier(c, 15, 0, 0, 4);
		c.write(0x20, 0x19);
		c.samples(2000);
		c.write(0x20, 0x09);                      // key off
		std::vector<double> lv;
		std::vector<int> at;
		double last = -1;
		int same = 0;
		// ends when the level has not changed for 100000 samples
		trace(c, 2000000, lv, at, [&](double db) { same = (db == last) ? same + 1 : 0; last = db; return same > 100000; });
		size_t n = std::min<size_t>(lv.size(), 4);
		r.bottom.assign(lv.end() - n, lv.end());
	}
	for (int sl : { 14, 15 })
	{
		Chip c;
		make(c);
		program_carrier(c, 15, 4, sl, 0);
		c.write(0x20, 0x19);
		c.samples(600000);
		(sl == 14 ? r.sl14 : r.sl15) = c.eg_db(0, 1);
	}
	for (int ar : { 4, 3 })
	{
		Chip c;
		make(c);
		program_carrier(c, ar, 0, 0, 0);
		c.write(0x20, 0x19);
		std::vector<double> lv;
		std::vector<int> at;
		trace(c, 2000000, lv, at, [](double db) { return db == 0; });
		(ar == 4 ? r.attack4 : r.attack3) = lv;
		(ar == 4 ? r.attack4_samples : r.attack3_samples) = at.back();
		int held = 0;
		for (size_t i = 0; i + 1 < at.size(); i++)
			held += (at[i + 1] - at[i]) >= 100;
		(ar == 4 ? r.attack4_held : r.attack3_held) = held;
	}
	return r;
}

static std::string list_db(const std::vector<double> &v, size_t max)
{
	std::string s;
	char b[32];
	for (size_t i = 0; i < v.size() && i < max; i++)
	{
		snprintf(b, sizeof(b), " %.2f", v[i]);
		s += b;
	}
	if (v.size() > max)
		s += " ...";
	return s;
}

static int report_range(int slot[9][2])
{
	range_result n = measure_range<nuked_side>(slot);
	range_result y = measure_range<ymfm_side>(slot);
	int differ = 0, rows = 0;
	auto row = [&](const char *name, bool bad, const std::string &ns, const std::string &ys) {
		differ += bad;
		rows++;
		printf("   %-8s Nuked %s\n   %-8s ymfm  %s%s\n", name, ns.c_str(), "", ys.c_str(), bad ? "  differs" : "");
	};
	char nb[256], yb[256];
	printf("== range: envelope step and range, carrier of channel 0, F-number 290, block 4, KSR 0\n");
	// the speed is compared with the same 5 % as in report_ksr; the median spacing
	// is shown only, since the spacing alternates for rates whose low bits are not 0
	snprintf(nb, sizeof(nb), "%.4f dB, median every %d samples, %.4f dB per 1000 samples", n.step_db, n.step_samples, n.speed);
	snprintf(yb, sizeof(yb), "%.4f dB, median every %d samples, %.4f dB per 1000 samples", y.step_db, y.step_samples, y.speed);
	row("step", std::fabs(n.step_db - y.step_db) > 0.001 || n.speed <= 0 || std::fabs(y.speed / n.speed - 1) > 0.05, nb, yb);
	// the envelope's last levels: the same values, to a tenth of a step of 0.375 dB
	bool bottom_bad = n.bottom.size() != y.bottom.size();
	for (size_t i = 0; !bottom_bad && i < n.bottom.size(); i++)
		bottom_bad = std::fabs(n.bottom[i] - y.bottom[i]) > 0.04;
	row("bottom", bottom_bad, "last levels" + list_db(n.bottom, 8), "last levels" + list_db(y.bottom, 8));
	snprintf(nb, sizeof(nb), "SL 14 stops at %.2f dB, SL 15 at %.2f dB", n.sl14, n.sl15);
	snprintf(yb, sizeof(yb), "SL 14 stops at %.2f dB, SL 15 at %.2f dB", y.sl14, y.sl15);
	row("SL", std::fabs(n.sl14 - y.sl14) > 0.04 || std::fabs(n.sl15 - y.sl15) > 0.04, nb, yb);
	for (int ar : { 4, 3 })
	{
		auto &na = ar == 4 ? n.attack4 : n.attack3;
		auto &ya = ar == 4 ? y.attack4 : y.attack3;
		int ns = ar == 4 ? n.attack4_samples : n.attack3_samples;
		int ys = ar == 4 ? y.attack4_samples : y.attack3_samples;
		int nh = ar == 4 ? n.attack4_held : n.attack3_held;
		int yh = ar == 4 ? y.attack4_held : y.attack3_held;
		// the held count may differ by one where a burst straddles the start
		bool bad = na.size() != ya.size() || ns <= 0 || std::fabs(double(ys) / ns - 1) > 0.05 || std::abs(nh - yh) > 1;
		for (size_t i = 0; !bad && i < na.size(); i++)
			bad = std::fabs(na[i] - ya[i]) > 0.04;
		snprintf(nb, sizeof(nb), "%d samples to 0 dB, %d held, %zu levels:", ns, nh, na.size());
		snprintf(yb, sizeof(yb), "%d samples to 0 dB, %d held, %zu levels:", ys, yh, ya.size());
		row(ar == 4 ? "AR 4" : "AR 3", bad, nb + list_db(na, 14), yb + list_db(ya, 14));
	}
	printf("   %d of %d rows differ\n", differ, rows);
	return differ;
}

// attack sample by sample: levels from the first sample that leaves silence until 0 dB
template<class Chip>
static std::vector<double> attack_trace(Chip &c)
{
	std::vector<double> lv;
	double silent = c.eg_db(0, 1);
	int t = 0;
	for (; t < 200000 && c.eg_db(0, 1) == silent; t++)
		c.samples(1);
	for (; t < 200000; t++)
	{
		double db = c.eg_db(0, 1);
		lv.push_back(db);
		if (db == 0)
			break;
		c.samples(1);
	}
	return lv;
}

// carrier of channel 0 alone (modulator AR 0, TL 63), AR `ar`, DR 0, F-number 290
template<class Chip>
static void program_attack(Chip &c, int ar, int ksr)
{
	c.write(0x00, 0x21);
	c.write(0x01, 0x21 | (ksr << 4));             // carrier EGT 1, MUL 1
	c.write(0x02, 0x3f);
	c.write(0x03, 0x00);
	c.write(0x04, 0x00);
	c.write(0x05, ar << 4);
	c.write(0x06, 0x00);
	c.write(0x07, 0x00);
	c.write(0x30, 0x00);
	c.write(0x10, 0x22);
}

static int count_mismatch(const std::vector<double> &a, const std::vector<double> &b)
{
	int bad = 0;
	for (size_t i = 0; i < std::max(a.size(), b.size()); i++)
		bad += (i < a.size() ? a[i] : 0) != (i < b.size() ? b[i] : 0);
	return bad;
}

// The two count their envelope clocks from different points, so ymfm is keyed on
// 0 to 31 samples after the reset and the delay with the fewest mismatched samples
// is kept; 32 samples cover the counter bits that these rates look at. Nuked-OPLL
// is keyed on without the samples that write() adds after the data, so that a fast
// attack does not leave silence before the trace starts.
static int report_attack(int slot[9][2])
{
	printf("== attack (reference, not counted in the exit code): from silence to 0 dB sample by sample,\n");
	printf("   carrier of channel 0, F-number 290, rates 44 to 59\n");
	printf("   AR KSR blk rate | Nuked samples | ymfm samples delay | mismatched samples\n");
	int differ = 0, rows = 0;
	for (int ar = 11; ar <= 14; ar++)
		for (int ksr = 0; ksr <= 1; ksr++)
			for (int block = 0; block <= 7; block++)
			{
				int rks = ksr ? (block << 1) | 1 : block >> 1;
				int rate = ar * 4 + rks;
				if (rate >= 60)
					continue;
				int keyon = 0x10 | (block << 1) | 1;
				nuked_side n;
				memcpy(n.slot, slot, sizeof(n.slot));
				program_attack(n, ar, ksr);
				OPLL_Write(&n.c, 0, 0x20);
				n.samples(1);
				OPLL_Write(&n.c, 1, uint8_t(keyon));
				std::vector<double> nl = attack_trace(n);
				int best = -1, best_delay = 0;
				size_t best_len = 0;
				for (int delay = 0; delay < 32; delay++)
				{
					ymfm_side y;
					program_attack(y, ar, ksr);
					y.samples(delay);
					y.write(0x20, keyon);
					std::vector<double> yl = attack_trace(y);
					int bad = count_mismatch(nl, yl);
					if (best < 0 || bad < best)
					{
						best = bad;
						best_delay = delay;
						best_len = yl.size();
					}
				}
				differ += best != 0;
				rows++;
				printf("   %2d %3d %3d %4d | %13zu | %12zu %5d | %18d%s\n", ar, ksr, block, rate, nl.size() - 1, best_len - 1,
					best_delay, best, best ? "  differs" : "");
			}
	printf("   %d of %d rows differ\n", differ, rows);
	return differ;
}

static const char *verdict(double change) { return change == 0 ? "holds" : "releases"; }

static int report_mod(int slot[9][2])
{
	printf("== mod: modulator envelope at key off and its change over 100 ms, dB\n");
	printf("   case                      | Nuked at off  change          | ymfm at off  change\n");
	int differ = 0, rows = 0;
	auto row = [&](const char *name, double na, double nc, double ya, double yc) {
		bool bad = (nc == 0) != (yc == 0);
		differ += bad;
		rows++;
		printf("   %-25s | %12.3f %7.3f %-8s | %11.3f %7.3f %-8s%s\n", name, na, nc, verdict(nc), ya, yc, verdict(yc),
			bad ? "  differs" : "");
	};
	static const struct { const char *name; int ch; mod_run k; } cases[] = {
		{ "ch 0 EGT 1 RR 7", 0, MOD_EGT1 },
		{ "ch 0 EGT 0 (fixed RR 7)", 0, MOD_EGT0 },
		{ "ch 0 SUS on (RS 5)", 0, MOD_SUS },
		{ "ch 8 EGT 1 RR 7", 8, MOD_EGT1 },
	};
	for (auto &m : cases)
	{
		nuked_side n;
		memcpy(n.slot, slot, sizeof(n.slot));
		ymfm_side y;
		double na, nc, ya, yc;
		measure_mod(n, m.ch, m.k, na, nc);
		measure_mod(y, m.ch, m.k, ya, yc);
		row(m.name, na, nc, ya, yc);
	}
	{
		nuked_side n;
		memcpy(n.slot, slot, sizeof(n.slot));
		ymfm_side y;
		double na[3], nc[3], ya[3], yc[3];
		measure_rhythm(n, na, nc);
		measure_rhythm(y, ya, yc);
		static const char *names[3] = { "rhythm BD (ch 6 mod)", "rhythm HH (ch 7 mod)", "rhythm TOM (ch 8 mod)" };
		for (int i = 0; i < 3; i++)
			row(names[i], na[i], nc[i], ya[i], yc[i]);
	}
	printf("   %d of %d rows differ\n", differ, rows);
	return differ;
}

int main(int argc, char *argv[])
{
	std::string mode = argc > 1 ? argv[1] : "all";
	int slot[9][2];
	if (!find_slots(slot))
		return 2;
	int differ = 0;
	if (mode == "ksr" || mode == "all")
		differ += report_ksr(slot);
	if (mode == "mod" || mode == "all")
		differ += report_mod(slot);
	if (mode == "rhythm" || mode == "all")
		differ += report_rhythm(slot);
	if (mode == "phase" || mode == "all")
		differ += report_phase(slot);
	if (mode == "range" || mode == "all")
		differ += report_range(slot);
	if (mode == "attack" || mode == "all")
		report_attack(slot);
	return differ ? 1 : 0;
}
