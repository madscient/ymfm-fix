// The slowest envelope rates, and the sustain level as the end of a decay: ymfm against
// Nuked-OPM (YM2151, YM2164), YM2414-LLE (YM2414), Nuked-OPN2 (YM2612), Nuked-OPL2-Lite
// (YM3812), Nuked-OPL3 (YMF262) and Nuked-OPLL (YM2413).
//
// usage: eg_decay_cmp [family ...]     opm opp opz opn opl2 opl3 opll; all by default
//   decay:   how far the envelope falls in one window, at each of the lowest rates
//   attack:  how many times it moves in one window, in an attack at the same rates; the
//            12-bit envelope of YM2414-LLE moves four times for each of these, and the
//            9 bits of the OPL move once for every two of ymfm's
//   sustain: a decay stopped at a level by DR 0, the sustain level then set to 3 (9 dB),
//            and DR set back: the lowest level, of those at or past 9 dB in steps of 4,
//            from which the envelope goes on falling instead of holding
// Exit code 1 if anything differs.
//
// Levels are ymfm's attenuation units (10 bits of 0.09375 dB). The window is a whole
// number of turns of the slowest pattern, so the counts do not depend on where the
// envelope counter stands. The OPN's counter comes round after 4095 counts instead of
// 4096, which moves a count by at most one; the other families have to match exactly.
// One operator is keyed on, and the rate is put together from the register and from the
// key scaling, whose lowest setting still adds a part of the block. The YM2414 also gets
// $20 with bit 6, so that the tool runs on an ymfm that keys on with it.
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <memory>
#include <string>
#include <vector>
#include "eg_side.h"
extern "C" {
#include "ym3438.h"
}
#include "ymfm_opl.h"
#include "ymfm_opm.h"
#include "ymfm_opn.h"
#include "ymfm_opz.h"

static int s_differ = 0;
static const char *judge(bool same)
{
	if (!same)
		s_differ++;
	return same ? "ok" : "DIFFERS";
}

// channel 0, operator 4
struct ref_opn : eg_side
{
	ym3438_t c;
	ref_opn()
	{
		OPN2_Reset(&c);
		OPN2_SetChipType(ym3438_mode_ym2612);
		run(8);
	}
	void run(int n) override
	{
		Bit16s b[2];
		for (n *= 24; n > 0; n--)
			OPN2_Clock(&c, b);
	}
	void write(int a, int d) override
	{
		OPN2_Write(&c, 0, uint8_t(a));
		run(1);
		OPN2_Write(&c, 1, uint8_t(d));
		run(2);
	}
	int level() override { return c.eg_level[18]; }
};

struct host : ymfm::ymfm_interface { };

template<class Chip>
struct open_chip : Chip
{
	open_chip(ymfm::ymfm_interface &intf) : Chip(intf) { }
	auto &fm() { return this->m_fm; }
};

template<class Chip, int OP>
struct ymfm_side : eg_side
{
	host h;
	open_chip<Chip> chip;
	typename Chip::output_data o;
	ymfm_side() : chip(h) { chip.reset(); }
	void run(int n) override
	{
		while (n-- > 0)
			chip.generate(&o, 1);
	}
	void write(int a, int d) override
	{
		chip.write(0, uint8_t(a));
		chip.write(1, uint8_t(d));
		run(3);
	}
	int level() override { return chip.fm().debug_channel(0)->debug_operator(OP)->debug_eg_attenuation(); }
};

struct family
{
	const char *name, *chips;
	int first, window, slack;            // the lowest rate; samples; how far the counts may be apart
	int ar_max, per_raw;                 // the highest attack rate; 6-bit rate per step of the register
	int mul, div;                        // from the moves of the reference's attack to ymfm's
	std::function<eg_side *()> ref, ymfm;
	std::function<void(eg_side &, int)> pitch;         // what the key scaling adds to the rate; keyed off
	std::function<void(eg_side &, int, int)> rates;    // AR and DR
	std::function<void(eg_side &, int)> sustain;       // SL, with the highest RR
	std::function<void(eg_side &, int, bool)> key;     // takes the same pitch again
};

static void opm_pitch(eg_side &s, int add, bool opz)
{
	if (opz)
		s.write(0x15, 0x01);
	s.write(0x20, opz ? 0x87 : 0xc7);
	s.write(0x28, add ? 0x2e : 0x0e);
	s.write(0x30, opz ? 0x01 : 0x00);
	s.write(0x58, 0x01);
	s.write(0x78, 0x7f);
	s.write(0xd8, 0x00);
}

static std::vector<family> families()
{
	auto opm_or_opp = [](eg_side &s, int add) { opm_pitch(s, add, false); };
	auto opz = [](eg_side &s, int add) { opm_pitch(s, add, true); };
	auto opm_rates = [](eg_side &s, int ar, int dr) { s.write(0x98, ar); s.write(0xb8, dr); };
	auto opm_sustain = [](eg_side &s, int sl) { s.write(0xf8, sl << 4 | 15); };
	auto opm_key = [](eg_side &s, int, bool on) { s.write(0x08, on ? 0x40 : 0x00); };
	auto opz_key = [](eg_side &s, int, bool on) { s.write(0x08, on ? 0x40 : 0x00); s.write(0xf8, 0xff); s.write(0x20, on ? 0xc7 : 0x87); };
	auto opn_pitch = [](eg_side &s, int add)
	{
		s.write(0x3c, 0x01);
		s.write(0x4c, 0x7f);
		s.write(0x7c, 0x00);
		s.write(0x9c, 0x00);
		s.write(0xa4, add ? 0x12 : 0x02);
		s.write(0xa0, 0x00);
	};
	auto opn_rates = [](eg_side &s, int ar, int dr) { s.write(0x5c, ar); s.write(0x6c, dr); };
	auto opn_sustain = [](eg_side &s, int sl) { s.write(0x8c, sl << 4 | 15); };
	auto opn_key = [](eg_side &s, int, bool on) { s.write(0x28, on ? 0x80 : 0x00); };
	auto opl_bits = [](int add) { return (add >> 1) << 2 | ((add & 1) ? 2 : 0); };
	auto opl_pitch = [=](eg_side &s, int add)
	{
		s.write(0x23, 0x31);
		s.write(0x43, 0x3f);
		s.write(0xa0, 0x00);
		s.write(0xb0, opl_bits(add));
	};
	auto opl_rates = [](eg_side &s, int ar, int dr) { s.write(0x63, ar << 4 | dr); };
	auto opl_sustain = [](eg_side &s, int sl) { s.write(0x83, sl << 4 | 15); };
	auto opl_key = [=](eg_side &s, int add, bool on) { s.write(0xb0, (on ? 0x20 : 0x00) | opl_bits(add)); };
	auto opll_pitch = [](eg_side &s, int add)
	{
		s.write(0x01, 0x31);
		s.write(0x02, 0x3f);
		s.write(0x30, 0x00);
		s.write(0x10, 0x00);
		s.write(0x20, add);
	};
	auto opll_rates = [](eg_side &s, int ar, int dr) { s.write(0x05, ar << 4 | dr); };
	auto opll_sustain = [](eg_side &s, int sl) { s.write(0x07, sl << 4 | 15); };
	auto opll_key = [](eg_side &s, int add, bool on) { s.write(0x20, (on ? 0x10 : 0x00) | add); };
	return {
		{ "opm", "YM2151, Nuked-OPM", 2, 49152, 0, 31, 2, 1, 1, [] { return make_ref_opm(false); }, [] { return new ymfm_side<ymfm::ym2151, 3>; },
			opm_or_opp, opm_rates, opm_sustain, opm_key },
		{ "opp", "YM2164, Nuked-OPM", 2, 49152, 0, 31, 2, 1, 1, [] { return make_ref_opm(true); }, [] { return new ymfm_side<ymfm::ym2164, 3>; },
			opm_or_opp, opm_rates, opm_sustain, opm_key },
		{ "opz", "YM2414, YM2414-LLE", 2, 49152, 0, 31, 2, 1, 4, [] { return make_ref_opz(); }, [] { return new ymfm_side<ymfm::ym2414, 3>; },
			opz, opm_rates, opm_sustain, opz_key },
		{ "opn", "YM2612, Nuked-OPN2", 2, 49152, 1, 31, 2, 1, 1, [] { return new ref_opn; }, [] { return new ymfm_side<ymfm::ym2612, 3>; },
			opn_pitch, opn_rates, opn_sustain, opn_key },
		{ "opl2", "YM3812, Nuked-OPL2-Lite", 4, 32768, 0, 15, 4, 2, 1, [] { return make_ref_opl2(); }, [] { return new ymfm_side<ymfm::ym3812, 1>; },
			opl_pitch, opl_rates, opl_sustain, opl_key },
		{ "opl3", "YMF262, Nuked-OPL3", 4, 32768, 0, 15, 4, 2, 1, [] { return make_ref_opl3(); }, [] { return new ymfm_side<ymfm::ymf262, 1>; },
			opl_pitch, opl_rates, opl_sustain, opl_key },
		{ "opll", "YM2413, Nuked-OPLL", 4, 32768, 0, 15, 4, 1, 1, [] { return make_ref_opll(); }, [] { return new ymfm_side<ymfm::ym2413, 1>; },
			opll_pitch, opll_rates, opll_sustain, opll_key },
	};
}

static const int RATES = 8;

static std::vector<int> slow(family const &f, bool ref, bool attack)
{
	std::unique_ptr<eg_side> s(ref ? f.ref() : f.ymfm());
	std::vector<int> v;
	for (int rate = f.first; rate < f.first + RATES; rate++)
	{
		int const raw = rate / f.per_raw, add = rate % f.per_raw;
		f.pitch(*s, add);
		f.rates(*s, attack ? raw : f.ar_max, attack ? 0 : raw);
		f.sustain(*s, 15);
		s->run(6000);
		f.key(*s, add, true);
		s->run(200);
		int const start = s->level();
		int moves = 0, last = start;
		if (attack)
			for (int i = 0; i < f.window; i++)
			{
				s->run(1);
				moves += (s->level() != last);
				last = s->level();
			}
		else
		{
			s->run(f.window);
			moves = s->level() - start;
		}
		v.push_back(attack && ref ? moves * f.mul / f.div : moves);
		f.key(*s, add, false);
	}
	return v;
}

// the lowest level from which the decay goes on past a sustain level of 3; 0 if it always holds
static int passes(family const &f, bool ref)
{
	std::unique_ptr<eg_side> s(ref ? f.ref() : f.ymfm());
	int const fast = 44 / f.per_raw, slow = 24 / f.per_raw;
	for (int want = 96; want <= 192; want += 4)
	{
		f.pitch(*s, 0);
		f.rates(*s, f.ar_max, fast);
		f.sustain(*s, 15);
		s->run(3000);
		f.key(*s, 0, true);
		for (int i = 0; i < 20000 && s->level() > 64; i++)
			s->run(1);
		for (int i = 0; i < 100000 && s->level() < want - 16; i++)
			s->run(1);
		f.rates(*s, f.ar_max, slow);
		for (int i = 0; i < 100000 && s->level() < want; i++)
			s->run(1);
		f.rates(*s, f.ar_max, 0);
		s->run(60);
		int const from = s->level();
		f.sustain(*s, 3);
		s->run(60);
		f.rates(*s, f.ar_max, fast);
		s->run(3000);
		int const to = s->level();
		f.key(*s, 0, false);
		if (from != want)
			printf("  (stopped at %d instead of %d)\n", from, want);
		if (to > from + 100)
			return from;
	}
	return 0;
}

int main(int argc, char **argv)
{
	for (family const &f : families())
	{
		bool run = (argc < 2);
		for (int i = 1; i < argc; i++)
			run |= !strcmp(argv[i], f.name);
		if (!run)
			continue;
		printf("%s (%s)\n", f.name, f.chips);
		for (int attack = 0; attack < 2; attack++)
		{
			auto a = slow(f, true, attack != 0), b = slow(f, false, attack != 0);
			bool same = true;
			for (int i = 0; i < RATES; i++)
				same &= std::abs(a[i] - b[i]) <= f.slack;
			printf("  %-9s rate     ", attack ? "attack" : "decay");
			for (int i = 0; i < RATES; i++)
				printf(" %3d", f.first + i);
			printf("\n            reference");
			for (int v : a)
				printf(" %3d", v);
			printf("\n            ymfm     ");
			for (int v : b)
				printf(" %3d", v);
			printf("  %s\n", judge(same));
		}
		int const a = passes(f, true), b = passes(f, false);
		printf("  sustain   goes on from: reference %d, ymfm %d (the level is 96)  %s\n", a, b, judge(a == b));
		fflush(stdout);
	}
	printf("%d differ\n", s_differ);
	return s_differ != 0;
}
