// YM2413 envelope generator, ymfm vs Nuked-OPLL (upstream issue #78 items 3 and 4,
// and #68).
//
// usage: opll_eg_cmp [ksr|mod|rhythm|all]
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
//
// The envelope is in dB: ymfm's attenuation is 10 bits of 0.09375 dB, Nuked-OPLL's
// eg_level 7 bits of 0.375 dB. The 12-36 dB window stays inside both ranges, and
// inside the DP stage of both (ymfm leaves DP at 48 dB, Nuked-OPLL at 46.5 dB).
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <type_traits>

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
	return differ ? 1 : 0;
}
