// The LFO of the YM2151 and the YM2164: ymfm against Nuked-OPM.
//
// usage: opm_lfo_cmp [-v] [wave] [noise] [pitch] [gap]     all by default
//   wave:  AM and PM at each of the 256 steps of a cycle, for the three fixed waveforms and
//          two depths
//   noise: how AM and PM go together in the noise waveform: the noise is a position in the
//          sawtooth, so each value of AM leaves only the PM of that position. Both chips are
//          held to this rule; a real YM2151 and YM2164 show the same tendency (the level and the
//          pitch correlate by -0.5)
//   pitch: the phase increment of 32 operators with random settings (key code, fraction, both
//          detunes, multiple, PM sensitivity and depth, waveform) at each step of a cycle, and
//          the keycode that their envelope rates are made with, on key codes that have a note
//   gap:   the same with the key codes 3, 7, 11 and 15 of each octave, which have none. Where
//          Nuked-OPM ends on such a code, its frequency number is 0 to 21, from the fraction
//          alone (up to 36 Hz); ymfm has 0. There, both increments are compared with what
//          their own number and the detune of ymfm give
// Exit code 1 if anything differs.
//
// The LFOs are read inside both chips, with the PM as a sign and a magnitude. A step of the LFO
// takes 16 samples in Nuked-OPM, which is read in the middle of each; ymfm's counter is set to
// the step. The keycode is read from the decay rate: D1R is 10 and KS 3, so the rate is 20 more.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <random>
#include <utility>
#include <vector>
extern "C" {
#include "opm.h"
}
#define private public
#include "ymfm_opm.h"
#undef private

static int s_differ = 0;
static bool s_verbose = false;
static const char *judge(bool same)
{
	if (!same)
		s_differ++;
	return same ? "ok" : "DIFFERS";
}

// a PM value: negative values are the one's complement of the magnitude, so that -0 is -1
static int text(int pm) { return (pm < 0) ? -(~pm) : pm; }

struct side
{
	bool opp;
	side(bool p) : opp(p) {}
	virtual ~side() {}
	virtual void run(int samples) = 0;
	virtual void write(int reg, int val) = 0;
	int test_reg() const { return opp ? 0x09 : 0x01; }
};

struct ref_side : side
{
	opm_t c;
	ref_side(bool p) : side(p) { OPM_Reset(&c, p ? opm_flags_ym2164 : opm_flags_none); }
	void run(int n) override
	{
		int32_t o[2];
		for (n *= 32; n > 0; n--)
			OPM_Clock(&c, o, nullptr, nullptr, nullptr);
	}
	void write(int a, int d) override
	{
		OPM_Write(&c, 0, uint8_t(a));
		run(1);
		OPM_Write(&c, 1, uint8_t(d));
		run(2);
	}
	int am() const { return c.lfo_am_lock; }
	int pm() const { return (c.lfo_pm_lock & 128) ? ~(c.lfo_pm_lock & 127) : (c.lfo_pm_lock & 127); }
};

// what is protected in ymfm; MSVC puts the access of a function in its name, so it cannot be
// redefined as public for the functions of ymfm_opm.cpp
template<class Chip>
struct open_chip : Chip
{
	open_chip(ymfm::ymfm_interface &intf) : Chip(intf) { }
	auto &fm() { return this->m_fm; }
};
struct open_regs : ymfm::opm_registers
{
	static uint32_t &counter(ymfm::opm_registers &r) { return r.*(&open_regs::m_lfo_counter); }
	static int am(ymfm::opm_registers &r) { return r.*(&open_regs::m_lfo_am); }
};

template<class Chip>
struct ymfm_side : side
{
	ymfm::ymfm_interface intf;
	open_chip<Chip> chip;
	typename Chip::output_data o;
	ymfm_side(bool p) : side(p), chip(intf) { chip.reset(); }
	void run(int n) override
	{
		while (n-- > 0)
			chip.generate(&o, 1);
	}
	void write(int a, int d) override
	{
		chip.write(0, uint8_t(a));
		chip.write(1, uint8_t(d));
		run(1);
	}
	auto &regs() { return chip.fm().regs(); }
	// the rate has to be 0, which leaves the LFO on a step for 262144 samples
	void place(int k) { open_regs::counter(regs()) = uint32_t(k) << 22; }
	// this clocks the LFO, and leaves the AM of the same moment in am()
	int pm() { return regs().clock_noise_and_lfo(); }
	int am() { return open_regs::am(regs()); }
	auto *op(int slot) { return chip.fm().debug_operator(slot); }
};

static void set_lfo(side &s, int form, int amd, int pmd, int rate)
{
	s.write(0x19, amd);
	s.write(0x19, 0x80 | pmd);
	s.write(0x1b, form);
	s.write(0x18, rate);
}

// start a cycle of Nuked-OPM, and return after how many samples it takes its first step; the AM
// of a sawtooth at the full depth shows it
static int first_step(bool opp)
{
	ref_side r(opp);
	set_lfo(r, 0, 127, 127, 0xe0);
	r.write(r.test_reg(), 0x02);
	r.run(40);
	int const a = r.am();
	r.write(r.test_reg(), 0x00);
	int n = 0;
	while (r.am() == a && n < 64)
		r.run(1), n++;
	return n;
}

// the same with the settings that r has, which has to have got as many writes; f(k) is called in
// the middle of each step
static void cycle(ref_side &r, int first, std::function<void(int)> f)
{
	r.write(r.test_reg(), 0x02);
	r.run(40);
	r.write(r.test_reg(), 0x00);
	r.run(first + 8);
	for (int k = 1; k < 256; k++)
	{
		f(k);
		r.run(16);
	}
}

template<class Chip> static void wave(const char *name, bool opp)
{
	int const first = first_step(opp);
	for (int depth : { 127, 50 })
		for (int form = 0; form < 3; form++)
		{
			ref_side r(opp);
			ymfm_side<Chip> y(opp);
			set_lfo(r, form, depth, depth, 0xe0);
			set_lfo(y, form, depth, depth, 0x00);
			int am_off = 0, pm_off = 0;
			cycle(r, first, [&](int k)
			{
				y.place(k);
				int const pm = y.pm(), am = y.am();
				// the AM of a square wave changes one step late
				if (!(form == 1 && k == 128))
					am_off += (am != r.am());
				pm_off += (pm != r.pm());
				if (s_verbose && (am != r.am() || pm != r.pm()))
					printf("    step %3d: AM %3d %3d, PM %4d %4d\n", k, r.am(), am, text(r.pm()), text(pm));
			});
			printf("  %s, waveform %d, depth %3d: AM differs at %3d of 255 steps, PM at %3d  %s\n", name, form, depth, am_off, pm_off, judge(am_off + pm_off == 0));
		}
}

// the number of pairs of AM and PM that no position of the sawtooth gives, at depth 127
struct tie { int pairs = 0, off = 0; double corr = 0; };
static tie judge_pairs(std::vector<std::pair<int, int>> const &v)
{
	tie t;
	double sa = 0, sp = 0, saa = 0, spp = 0, sap = 0;
	for (auto const &x : v)
	{
		bool fits = false;
		for (int n = 0; n < 256; n++)
		{
			int const am = ((n ^ 255) * 127) >> 7, pm = (n < 128) ? (n * 127) >> 7 : ~(((255 - n) * 127) >> 7);
			fits |= (am == x.first && pm == x.second);
		}
		t.pairs++;
		t.off += !fits;
		double const a = -x.first, p = text(x.second);
		sa += a, sp += p, saa += a * a, spp += p * p, sap += a * p;
	}
	double const n = double(v.size());
	t.corr = (sap / n - sa / n * sp / n) / std::sqrt((saa / n - sa / n * sa / n) * (spp / n - sp / n * sp / n));
	return t;
}

template<class Chip> static void noise(const char *name, bool opp)
{
	ref_side r(opp);
	ymfm_side<Chip> y(opp);
	std::vector<std::pair<int, int>> a, b;
	for (side *s : { static_cast<side *>(&r), static_cast<side *>(&y) })
	{
		set_lfo(*s, 3, 127, 127, 0xa0);
		s->run(500);
	}
	// AM and PM change at different times in Nuked-OPM, so read them once they have been still
	int last = -1, still = 0;
	for (int i = 0; i < 256 * 1200; i++)
	{
		r.run(1);
		int const now = r.am() << 9 | (r.pm() & 511);
		still = (now == last) ? still + 1 : 0;
		last = now;
		if (still == 60)
			a.push_back({ r.am(), r.pm() });
	}
	for (int i = 0; i < 1200; i++)
	{
		y.run(255);
		int const pm = y.pm();
		b.push_back({ y.am(), pm });
	}
	tie const t = judge_pairs(a), u = judge_pairs(b);
	printf("  %s: pairs off the sawtooth: Nuked-OPM %d of %d, ymfm %d of %d; level and pitch correlate by %+.2f, %+.2f  %s\n", name, t.off, t.pairs, u.off, u.pairs, t.corr, u.corr,
		judge(t.off == 0 && u.off == 0 && t.pairs > 800 && std::fabs(u.corr + .5) < .1));
}

template<class Chip> static void pitch(const char *name, bool opp, bool gap)
{
	std::mt19937 rng(gap ? 2 : 1);
	auto pick = [&](int n) { return int(rng() % uint32_t(n)); };
	long cases = 0, step_off = 0, rate_off = 0, in_gap = 0;
	int worst = 0;
	int const first = first_step(opp);
	for (int round = 0; round < 24; round++)
	{
		ref_side r(opp);
		ymfm_side<Chip> y(opp);
		int const form = round % 3, pmd = (round % 4 == 3) ? 1 + pick(127) : 127;
		side *const both[2] = { &r, &y };
		auto put = [&](int a, int d) { for (side *s : both) s->write(a, d); };
		for (int c = 0; c < 8; c++)
		{
			int note = pick(4) * 4 + (gap ? 3 : pick(3));
			put(0x28 + c, pick(8) << 4 | note);
			put(0x30 + c, pick(64) << 2);
			put(0x38 + c, (1 + (c + round) % 7) << 4);
		}
		for (int o = 0; o < 32; o++)
		{
			put(0x40 + o, pick(8) << 4 | pick(16));
			put(0x80 + o, 0xdf);
			put(0xa0 + o, 0x0a);
			put(0xc0 + o, pick(4) << 6);
		}
		set_lfo(r, form, 127, pmd, 0xe0);
		set_lfo(y, form, 127, pmd, 0x00);
		// the prescaler of the LFO starts at the write of the rate, so what came before does not matter
		cycle(r, first, [&](int k)
		{
			y.place(k);
			y.run(2);
			uint32_t phase[32];
			for (int o = 0; o < 32; o++)
				phase[o] = y.op(o)->m_phase;
			y.run(1);
			for (int o = 0; o < 32; o++)
			{
				int const mul = y.regs().op_multiple(o);
				uint32_t const a = r.c.pg_inc[o] & 0xfffff, b = (y.op(o)->m_phase - phase[o]) & 0xfffff;
				int const kr = r.c.pg_kcode[o], ky = y.op(o)->m_cache.eg_rate[ymfm::EG_DECAY] - 20;
				int d = int(b - a) & 0xfffff;
				if (d >= 0x80000)
					d -= 0x100000;
				bool const lost = (r.c.pg_fnum[o] < 1299);
				in_gap += lost;
				cases++;
				auto from = [&](int fnum)
				{
					uint32_t const f = uint32_t(((fnum << (kr >> 2)) >> 2) + y.op(o)->m_cache.detune) & 0x1ffff;
					return (mul ? f * mul : f >> 1) & 0xfffff;
				};
				bool const bad = lost ? (a != from(r.c.pg_fnum[o]) || b != from(0) || r.c.pg_fnum[o] > 21) : d != 0;
				step_off += bad;
				rate_off += (kr != ky);
				if (bad && abs(d) > abs(worst))
					worst = d;
				if (s_verbose && (bad || kr != ky))
					printf("    round %d step %3d op %02X KC and KF %04X PMS %d DT2 %d DT1 %d MUL %d: increment %u, %u; keycode %d, %d\n", round, k, o, y.regs().ch_block_freq(o & 7),
						y.regs().ch_lfo_pm_sens(o & 7), y.regs().op_detune2(o), y.regs().op_detune(o), mul, a, b, kr, ky);
			}
		});
	}
	printf("  %s: %ld cases (%ld end without a note), the increment differs in %ld, by up to %d, the keycode in %ld  %s\n", name, cases, in_gap, step_off, worst, rate_off, judge(step_off + rate_off == 0 && (in_gap != 0) == gap));
}

int main(int argc, char **argv)
{
	using OPM = ymfm::ym2151;
	using OPP = ymfm::ym2164;
	static const struct { const char *name; void (*run)(); } SECTIONS[] =
	{
		{ "wave", [] { wave<OPM>("YM2151", false); wave<OPP>("YM2164", true); } },
		{ "noise", [] { noise<OPM>("YM2151", false); noise<OPP>("YM2164", true); } },
		{ "pitch", [] { pitch<OPM>("YM2151", false, false); pitch<OPP>("YM2164", true, false); } },
		{ "gap", [] { pitch<OPM>("YM2151", false, true); pitch<OPP>("YM2164", true, true); } },
	};
	bool any = false;
	for (int i = 1; i < argc; i++)
		if (!strcmp(argv[i], "-v"))
			s_verbose = true;
		else
			any = true;
	for (auto const &s : SECTIONS)
	{
		bool run = !any;
		for (int i = 1; i < argc; i++)
			run |= !strcmp(argv[i], s.name);
		if (!run)
			continue;
		printf("%s:\n", s.name);
		s.run();
		fflush(stdout);
	}
	printf("%d items differ\n", s_differ);
	return s_differ != 0;
}
