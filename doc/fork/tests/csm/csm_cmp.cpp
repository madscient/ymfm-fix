// CSM key on (upstream issue #100, pull request #97): ymfm against Nuked-OPN2
// (YM2612), Nuked-OPM (YM2151) and Nuked-OPL2-Lite (YM3812). Where a real YM2151,
// YM2608 or YM3812 was measured to differ from its reference, ymfm is judged by the
// real chip.
//
// In CSM mode every overflow of timer A (timer 1 on the OPL) keys operators on for
// one sample. The registers are set up once and nothing is written after that, so
// only the timer can key the operators on and off.
//
// usage: csm_cmp [-v]
//   pulse:   the highest AR, with D1R, RR and the timer period over a grid; how many
//            times the envelope attacks, for how many samples per overflow it is out
//            of the release, and the envelope at every sample. -v prints every setting
//   slow:    the same with lower ARs. The references only change the state on the
//            sample of a key on, so a key on of one sample never moves the envelope
//            unless AR is at its highest. The real YM2608 and YM3812 stay silent as
//            well; the real YM2151 does sound, unlike Nuked-OPM
//   held:    a register key on while CSM runs: the overflows change nothing
//   period1: an overflow at every sample keeps the operators keyed on
//   start:   the level right after the write that starts the timer. The real chips key
//            on there as well as at the overflows; Nuked-OPL2-Lite does not
//   late:    the CSM bit set while the timer runs: no key on before the next overflow
//   state:   ymfm only: a state saved right after an overflow, before and after the
//            next sample, goes on like the original
// Exit code 1 if anything differs.
//
// Levels are ymfm's attenuation units (10 bits, 0.09375 dB); the 9 bits of the OPL2
// are doubled. The two sides are lined up by the lag of up to 4 samples that fits
// best. The envelope counters are not in step, so levels may differ by a few units.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <functional>
#include <memory>
#include <vector>
#include "timer_host.h"
#include "ref_side.h"
extern "C" {
#include "ym3438.h"
}
#include "ymfm_opl.h"
#include "ymfm_opm.h"
#include "ymfm_opn.h"


static int s_differ = 0;
static const char *judge(bool same)
{
	if (!same)
		s_differ++;
	return same ? "ok" : "DIFFERS";
}

struct nuked_opn2 : ref_side
{
	ym3438_t c;
	nuked_opn2()
	{
		OPN2_Reset(&c);
		OPN2_SetChipType(ym3438_mode_ym2612);
	}
	void sample() override
	{
		Bit16s b[2];
		for (int i = 0; i < 24; i++)
			OPN2_Clock(&c, b);
	}
	void write(uint8_t a, uint8_t d) override
	{
		OPN2_Write(&c, 0, a);
		sample();
		OPN2_Write(&c, 1, d);
		sample();
		sample();
	}
	int level() override { return c.eg_level[2]; }
	bool released() override { return c.eg_state[2] == 3; }
};

template<class Chip>
struct open_chip : Chip
{
	open_chip(ymfm::ymfm_interface &intf) : Chip(intf) { }
	auto &fm() { return this->m_fm; }
};

template<class Chip, int SAMPLE, int CHANNEL>
struct ymfm_side : ref_side
{
	ymfm_rig<open_chip<Chip>, SAMPLE> r;
	auto *op() { return r.chip.fm().debug_channel(CHANNEL)->debug_operator(0); }
	void sample() override { r.step(SAMPLE); }
	void write(uint8_t a, uint8_t d) override
	{
		r.chip.write(0, a);
		sample();
		r.chip.write(1, d);
		sample();
		sample();
	}
	int level() override { return op()->debug_eg_attenuation(); }
	bool released() override { return op()->debug_eg_state() >= ymfm::EG_RELEASE; }
};

struct setting { int ar, d1r, rr, period; };

struct family
{
	const char *name;
	int ar_max, unit;           // the highest attack rate; samples per timer count
	std::function<ref_side *()> ref, ymfm;
	std::function<void(ref_side &, setting const &)> voice;
	std::function<void(ref_side &)> start;       // CSM mode, timer A running
	std::function<void(ref_side &)> key;         // a register key on, CSM or not
	std::vector<int> slow_ars, d1rs, rrs, periods;
	bool slow_sounds;                            // the real chip sounds with the lower ARs
	std::function<void(ref_side &)> late;        // timer A running first, then CSM mode
};

static void voice_opn(ref_side &s, setting const &v)
{
	for (int o = 0x02; o < 0x10; o += 4)
	{
		s.write(uint8_t(0x30 + o), 0x01);
		s.write(uint8_t(0x40 + o), 0x00);
		s.write(uint8_t(0x50 + o), uint8_t(v.ar));
		s.write(uint8_t(0x60 + o), uint8_t(v.d1r));
		s.write(uint8_t(0x70 + o), 0x00);
		s.write(uint8_t(0x80 + o), uint8_t(0xf0 | v.rr));
		s.write(uint8_t(0x90 + o), 0x00);
	}
	s.write(0xa6, 0x22);
	s.write(0xa2, 0x69);
	for (int o = 0; o < 3; o++)
	{
		s.write(uint8_t(0xac + o), 0x22);
		s.write(uint8_t(0xa8 + o), 0x69);
	}
	s.write(0xb2, 0x07);
	s.write(0xb6, 0xc0);
	s.write(0x24, uint8_t((1024 - v.period) >> 2));
	s.write(0x25, uint8_t((1024 - v.period) & 3));
}

static void voice_opm(ref_side &s, setting const &v)
{
	s.write(0x20, 0xc7);
	s.write(0x28, 0x4a);
	for (int o = 0; o < 0x20; o += 8)
	{
		s.write(uint8_t(0x40 + o), 0x01);
		s.write(uint8_t(0x60 + o), 0x00);
		s.write(uint8_t(0x80 + o), uint8_t(v.ar));
		s.write(uint8_t(0xa0 + o), uint8_t(v.d1r));
		s.write(uint8_t(0xc0 + o), 0x00);
		s.write(uint8_t(0xe0 + o), uint8_t(0xf0 | v.rr));
	}
	s.write(0x10, uint8_t((1024 - v.period) >> 2));
	s.write(0x11, uint8_t((1024 - v.period) & 3));
}

static void voice_opl(ref_side &s, setting const &v)
{
	for (int o = 0; o < 6; o += 3)
	{
		s.write(uint8_t(0x20 + o), 0x21);
		s.write(uint8_t(0x40 + o), 0x00);
		s.write(uint8_t(0x60 + o), uint8_t((v.ar << 4) | v.d1r));
		s.write(uint8_t(0x80 + o), uint8_t(0xf0 | v.rr));
	}
	s.write(0xa0, 0x44);
	s.write(0xb0, 0x12);
	s.write(0x02, uint8_t(256 - v.period / 4));
}

struct trace
{
	std::vector<int> level;
	int attacks = 0, keyed = 0;
};

static trace play(family const &f, bool ref, setting const &v, int samples, bool csm, bool key)
{
	std::unique_ptr<ref_side> s(ref ? f.ref() : f.ymfm());
	f.voice(*s, v);
	if (csm)
		f.start(*s);
	if (key)
		f.key(*s);
	trace t;
	bool rising = false;
	for (int i = 0; i < samples; i++)
	{
		s->sample();
		int l = s->level();
		// only an attack lowers the attenuation
		bool up = i > 0 && l < t.level.back();
		if (up && !rising)
			t.attacks++;
		rising = up;
		t.keyed += !s->released();
		t.level.push_back(l);
	}
	return t;
}

struct fit { int lag; double mean; int worst; };

static fit compare(std::vector<int> const &a, std::vector<int> const &b, int from)
{
	fit best = { 0, 1e9, 0 };
	for (int lag = -4; lag <= 4; lag++)
	{
		double sum = 0;
		int worst = 0, n = 0;
		for (int i = from; i + 4 < int(a.size()); i++, n++)
		{
			int d = std::abs(a[i] - b[i + lag]);
			sum += d;
			worst = std::max(worst, d);
		}
		if (sum / n < best.mean)
			best = { lag, sum / n, worst };
	}
	return best;
}

static double mean_level(trace const &t, int from)
{
	double sum = 0;
	for (size_t i = from; i < t.level.size(); i++)
		sum += t.level[i];
	return sum / double(t.level.size() - from) * 0.09375;
}

static void pulse(family const &f, bool slow, bool verbose)
{
	int n = 0, attacks = 0, keyed = 0, level = 0, silent = 0;
	double largest = 0;
	setting at = { 0, 0, 0, 0 };
	for (int ar : slow ? f.slow_ars : std::vector<int>{ f.ar_max })
		for (int d1r : f.d1rs)
			for (int rr : f.rrs)
				for (int period : f.periods)
				{
					setting v = { ar, d1r, rr, period };
					// two periods to settle, then at least eight, or 1200 samples
					int from = 2 * period + 8, total = from + std::max(8 * period, 1200) + 8;
					trace a = play(f, true, v, total, true, false), b = play(f, false, v, total, true, false);
					fit x = compare(a.level, b.level, from);
					double da = mean_level(a, from), db = mean_level(b, from);
					// the first attack may be the one of the timer start; a release this
					// slow does not always move between two overflows
					bool same_attacks = std::abs(a.attacks - b.attacks) <= 1 || (rr < 8 && da < 0.5 && db < 0.5);
					bool same_keyed = std::abs(a.keyed - b.keyed) <= 1 + total / period / 50;
					// one sample of the fastest release of the OPL is up to 8 units
					bool same_level = x.mean < 8 && std::abs(da - db) < 1;
					n++;
					attacks += !same_attacks;
					keyed += !same_keyed;
					level += !same_level;
					silent += a.attacks == 0 && b.attacks != 0;
					if (std::abs(da - db) > std::abs(largest))
					{
						largest = db - da;
						at = v;
					}
					if (verbose)
						printf("   AR %2d D1R %2d RR %2d period %4d: attacks %3d/%3d, samples out of the release %5d/%5d, mean level -%5.1f/-%5.1f dB, "
							"at each sample %.2f units apart (worst %d, lag %d) %s\n", ar, d1r, rr, period, a.attacks, b.attacks, a.keyed, b.keyed,
							da, db, x.mean, x.worst, x.lag, same_attacks && same_keyed && same_level ? "" : "*");
				}
	if (slow)
		printf("%s slow: of %d settings, %d never sound on the reference but do on ymfm, the real chip %s; samples out of the release differ in %d %s\n",
			f.name, n, silent, f.slow_sounds ? "sounds" : "is silent", keyed, judge((silent != 0) == f.slow_sounds && !keyed));
	else
		printf("%s pulse: of %d settings, attacks differ in %d, samples out of the release in %d, level in %d %s\n", f.name, n, attacks, keyed, level,
			judge(!attacks && !keyed && !level));
	printf("       largest difference of the mean level %+.2f dB (AR %d D1R %d RR %d period %d)\n", largest, at.ar, at.d1r, at.rr, at.period);
}

static void held(family const &f)
{
	setting v = { f.ar_max, 0, f.rrs[1], f.periods[1] };
	int const total = 10 * v.period;
	trace with = play(f, false, v, total, true, true), ref = play(f, true, v, total, true, true);
	// the key on itself, and up to one overflow while the key on is being written
	printf("%s held: attacks after the key on, reference %d, ymfm %d; samples in the release, reference %d, ymfm %d %s\n", f.name, ref.attacks,
		with.attacks, total - ref.keyed, total - with.keyed, judge(with.attacks == ref.attacks && with.keyed == ref.keyed));
}

static void period1(family const &f)
{
	if (f.unit != 1)
		return;
	setting v = { f.ar_max, 0, f.rrs[1], 1 };
	trace a = play(f, true, v, 1000, true, false), b = play(f, false, v, 1000, true, false);
	printf("%s period1: samples out of the release, reference %d, ymfm %d of 1000; level at the end %d, %d %s\n", f.name, a.keyed, b.keyed,
		a.level.back(), b.level.back(), judge(std::abs(a.keyed - b.keyed) <= 2 && a.level.back() == b.level.back()));
}

static void start(family const &f)
{
	setting v = { f.ar_max, 0, f.rrs[0], f.periods[2] };
	trace a = play(f, true, v, 2 * v.period, true, false), b = play(f, false, v, 2 * v.period, true, false);
	printf("%s start: period %d; the level right after the timer starts, reference %d, ymfm %d; at half the period %d, %d %s\n", f.name, v.period,
		a.level[0], b.level[0], a.level[v.period / 2], b.level[v.period / 2], judge(b.level[0] == 0));
}

static void late(family const &f)
{
	setting v = { f.ar_max, 0, f.rrs[0], f.periods[2] };
	int first[2];
	for (int ref = 0; ref < 2; ref++)
	{
		std::unique_ptr<ref_side> s(ref ? f.ref() : f.ymfm());
		f.voice(*s, v);
		f.late(*s);
		// the writes take a few samples of the first period
		for (first[ref] = 0; first[ref] < 2 * v.period && s->level() > 1000; first[ref]++)
			s->sample();
	}
	printf("%s late: period %d; samples from the CSM bit to the first key on, reference %d, ymfm %d %s\n", f.name, v.period, first[1], first[0],
		judge(std::abs(first[1] - first[0]) <= 4 && first[0] > v.period / 2));
}

template<class Side>
static void state(family const &f)
{
	setting v = { f.ar_max, 0, f.rrs[1], f.periods[1] };
	int differ = 0, scenes = 0;
	for (int when = 0; when < 4; when++)          // samples from the overflow to the save
	{
		Side a;
		f.voice(a, v);
		f.start(a);
		// stop on the clock of an overflow, before the sample is generated
		size_t seen = a.r.h.timerlog[0].size();
		while (a.r.h.timerlog[0].size() < seen + 2)
			a.r.h.tick();
		std::vector<uint8_t> buffer;
		for (int i = 0; i < when; i++)
			a.r.chip.generate(a.r.out, 1);
		{
			ymfm::ymfm_saved_state st(buffer, true);
			a.r.chip.save_restore(st);
		}
		Side b;
		{
			ymfm::ymfm_saved_state st(buffer, false);
			b.r.chip.save_restore(st);
		}
		// no more overflows on either side: only the pending key off is of interest
		scenes++;
		for (int i = 0; i < 200; i++)
		{
			a.r.chip.generate(a.r.out, 1);
			b.r.chip.generate(b.r.out, 1);
			if (a.level() != b.level() || a.released() != b.released() || (i >= 2 && !b.released()))
			{
				differ++;
				break;
			}
		}
	}
	printf("%s state: %d of %d restored states do not go on like the original, or stay keyed on %s\n", f.name, differ, scenes, judge(!differ));
}

typedef ymfm_side<ymfm::ym2612, 144, 2> y_opn;
typedef ymfm_side<ymfm::ym2151, 64, 0> y_opm;
typedef ymfm_side<ymfm::ym3812, 72, 0> y_opl;

int main(int argc, char **argv)
{
	bool const verbose = argc > 1 && !strcmp(argv[1], "-v");
	family const f[] =
	{
		{ "YM2612", 31, 1, [] { return new nuked_opn2; }, [] { return new y_opn; }, voice_opn,
			[](ref_side &s) { s.write(0x27, 0x81); }, [](ref_side &s) { s.write(0x28, 0xf2); },
			{ 24, 12 }, { 0, 14 }, { 3, 7, 10, 15 }, { 40, 150, 600 }, false,
			[](ref_side &s) { s.write(0x27, 0x01); s.write(0x27, 0x81); } },
		{ "YM2151", 31, 1, make_nuked_opm, [] { return new y_opm; }, voice_opm,
			[](ref_side &s) { s.write(0x14, 0x81); }, [](ref_side &s) { s.write(0x08, 0x78); },
			{ 24, 12 }, { 0, 14 }, { 3, 7, 10, 15 }, { 40, 150, 600 }, true,
			[](ref_side &s) { s.write(0x14, 0x01); s.write(0x14, 0x81); } },
		{ "YM3812", 15, 4, make_nuked_opl2, [] { return new y_opl; }, voice_opl,
			[](ref_side &s) { s.write(0x08, 0x80); s.write(0x04, 0x01); }, [](ref_side &s) { s.write(0xb0, 0x32); },
			{ 11, 6 }, { 0, 7 }, { 3, 7, 10, 15 }, { 40, 152, 600 }, false,
			[](ref_side &s) { s.write(0x04, 0x01); s.write(0x08, 0x80); } },
	};
	for (family const &x : f)
	{
		pulse(x, false, verbose);
		pulse(x, true, verbose);
		held(x);
		period1(x);
		start(x);
		late(x);
	}
	state<y_opn>(f[0]);
	state<y_opm>(f[1]);
	state<y_opl>(f[2]);
	printf("%d judged items differ\n", s_differ);
	return s_differ ? 1 : 0;
}
