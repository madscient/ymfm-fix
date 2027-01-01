// The two LFOs of the YM2414, its noise and bit 0 of $15: ymfm against YM2414-LLE and
// against what was read from recordings of a real YM2414.
//
// usage: opz_lfo_cmp [-v] [wave] [random] [pitch] [keycode] [gap] [select] [sync] [noise] [mode]
//   (all by default)
//   wave:   AM and PM at each of the 256 steps of a cycle, for both LFOs, the three fixed
//           waveforms and two depths, against YM2414-LLE. The AM of a square wave changes one
//           step late there, which is not counted
//   random: how AM and PM go together in the noise waveform: the noise is a position in the
//           sawtooth, so each value of AM leaves only the PM of that position. Both chips are
//           held to this rule; on a real YM2414 level and pitch correlate by -0.5, as they do
//           under it
//   pitch:  the phase increment at each step of a sawtooth, for both LFOs and every PM
//           sensitivity, against YM2414-LLE
//   keycode: 32 operators with random settings (key code, fraction, both detunes, multiple,
//           PM sensitivity and depth, LFO, waveform) at each step of a cycle, against
//           YM2414-LLE: the phase increment, and the keycode that the envelope rates are made
//           with, on key codes that have a note. A fourth of the operators has a fixed
//           frequency, where only the keycode is compared
//   gap:    the same with the key codes 3, 7, 11 and 15 of each octave, which have none. Where
//           the sum ends on such a code, YM2414-LLE has a low frequency from the fraction
//           alone; ymfm has 0. There, the increments may be apart by that much
//   select: what $38 does, judged by the real chip: bits 6-4 and 1-0 are one pair of
//           sensitivities, bit 7 picks the LFO for PM and bit 2 the one for AM, whatever was
//           written before. YM2414-LLE takes bit 2 from the channel before, so it is no judge
//   sync:   the AM of both LFOs around writes of $1B, $09 and $15 and a key on, against
//           YM2414-LLE. The real chip agrees with it on the restart at the write of $1B, on the
//           key on that does not restart, and on bit 1 of $09 for the first LFO
//   noise:  operator 4 of channel 8 with $0F = 80h to 9Fh sounds as with 00h (real chip)
//   mode:   which writes are taken while bit 0 of $15 is clear, and while it is set. Judged by
//           YM2414-LLE; the real chip agrees with it on $58, $98 and $D8 while the bit is clear
// Exit code 1 if anything differs.
//
// The LFOs are read inside both chips. YM2414-LLE has 12 bits of AM, and ymfm the upper 8 of
// them. All 32 operators get the same settings, so that the phase increment of YM2414-LLE does
// not change within a sample. A step of the LFO takes 16 samples in the sections that go through
// a cycle; YM2414-LLE is read in the middle of each, and ymfm's counter is set to the step.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <random>
#include <string>
#include <utility>
#include <vector>
extern "C" {
#include "opz_lle.h"
}
#define private public
#define protected public
#include "ymfm_opz.h"
#undef private
#undef protected

static int s_differ = 0;
static bool s_verbose = false;
static const char *judge(bool same)
{
	if (!same)
		s_differ++;
	return same ? "ok" : "DIFFERS";
}

struct side
{
	virtual ~side() {}
	virtual void run(int samples) = 0;
	virtual void write(int reg, int val) = 0;     // takes 5 samples
	virtual int am(int lfo) = 0;
	virtual uint32_t step() = 0;                  // the phase increment of every operator
};

struct lle_side : side
{
	ym2414_t *c = static_cast<ym2414_t *>(calloc(1, sizeof(ym2414_t)));
	uint64_t count = 0;
	lle_side()
	{
		c->input.n_cs = c->input.n_wr = c->input.n_rd = 1;
		cycles(64 * 64);
		c->input.n_ic = 1;
		cycles(64 * 8);
	}
	~lle_side() override { free(c); }
	void cycles(int n)
	{
		while (n-- > 0)
		{
			OPZLLE_Clock(c, 0);
			OPZLLE_Clock(c, 1);
			count++;
		}
	}
	void run(int samples) override { cycles(64 * samples); }
	void bus(int a0, int d)
	{
		c->input.a0 = a0;
		c->input.data = d;
		c->input.n_cs = c->input.n_wr = 0;
		cycles(8);
		c->input.n_cs = c->input.n_wr = 1;
		cycles(24);
	}
	void write(int reg, int val) override
	{
		bus(0, reg);
		bus(1, val);
		cycles(256);
	}
	int raw_am(int lfo) { return lfo ? c->lfo2.am : c->lfo1.am; }
	int am(int lfo) override { return raw_am(lfo) >> 4; }
	// a sign and a magnitude; a negative value is the one's complement of the magnitude
	int pm(int lfo)
	{
		int const v = lfo ? c->lfo2.pm_out : c->lfo1.pm_out;
		return (v & 128) ? ~(v & 127) : v;
	}
	// pg_add and eg_rateks on each of the 64 cycles of a sample
	void sample(uint32_t *step, int *rate)
	{
		for (int i = 0; i < 64; i++)
		{
			cycles(1);
			step[count % 64] = uint32_t(c->pg_add[0]) & 0xfffff;
			rate[count % 64] = c->eg_rateks;
		}
	}
	uint32_t step() override
	{
		uint32_t v = 0;
		for (int i = 0; i < 64; i++)
		{
			cycles(1);
			v = std::max(v, uint32_t(c->pg_add[0]) & 0xfffff);
		}
		return v;
	}
};

// versions with current_lfo_pm() return the PM as above, and the ones before it as a plain number
template<class R> static auto complements(R &r, int) -> decltype(r.current_lfo_pm(), true) { return true; }
template<class R> static bool complements(R &, long) { return false; }

struct ymfm_side : side
{
	ymfm::ymfm_interface intf;
	ymfm::ym2414 chip;
	ymfm::ym2414::output_data o;
	ymfm_side() : chip(intf) { chip.reset(); }
	void run(int samples) override
	{
		while (samples-- > 0)
			chip.generate(&o, 1);
	}
	void write(int reg, int val) override
	{
		chip.write(0, uint8_t(reg));
		chip.write(1, uint8_t(val));
		run(5);
	}
	auto &regs() { return chip.m_fm.m_regs; }
	int am(int lfo) override { return regs().m_lfo_am[lfo]; }
	// this clocks the LFOs, and leaves the AM of the same moment in am()
	int pm(int lfo)
	{
		int const v = int8_t(regs().clock_noise_and_lfo() >> (8 * lfo));
		return (v < 0 && !complements(regs(), 0)) ? v - 1 : v;
	}
	uint32_t step() override
	{
		auto *op = chip.m_fm.debug_channel(0)->debug_operator(0);
		uint32_t const p = op->m_phase;
		run(1);
		return uint32_t(op->m_phase - p);
	}
	// the rate has to be 0, which leaves the LFO on a step for 262144 samples
	void place(int lfo, int k) { regs().m_lfo_counter[lfo] = uint32_t(k) << 22; }
};

static void fill(side &s, int base, int count, int val)
{
	for (int i = 0; i < count; i++)
		s.write(base + i, val);
}

static void plain(side &s, int kc)
{
	s.write(0x15, 0x01);
	fill(s, 0x28, 8, kc);
	fill(s, 0x30, 8, 0x00);
	fill(s, 0x38, 8, 0x00);
	fill(s, 0x40, 32, 0x01);
	fill(s, 0x80, 32, 0x1f);
	fill(s, 0xc0, 32, 0x00);
}

// the registers of one LFO: its rate, its depths and the place of its waveform in $1B
static int rate_reg(int lfo) { return lfo ? 0x16 : 0x18; }
static int depth_reg(int lfo) { return lfo ? 0x17 : 0x19; }
static int form_bits(int lfo, int form) { return lfo ? form << 2 : form; }

static void set_lfo(side &s, int lfo, int form, int amd, int pmd, int rate)
{
	s.write(depth_reg(lfo), amd);
	s.write(depth_reg(lfo), 0x80 | pmd);
	s.write(0x1b, form_bits(lfo, form));
	s.write(rate_reg(lfo), rate);
}

// start a cycle of YM2414-LLE and call f(k) in the middle of each of its steps; f returns
// how many samples it took. The AM depth has to be high enough to change the 12 bits of the
// AM at every step
static void cycle(lle_side &l, int lfo, bool square, std::function<int(int)> f)
{
	l.write(0x09, 0x02);
	l.run(40);
	int const a = l.raw_am(lfo);
	l.write(0x09, 0x00);
	// the prescaler goes on while the LFO is held, so the first step may be short
	int n = 0;
	if (!square)
		while (l.raw_am(lfo) == a && n++ < 64)
			l.run(1);
	else
		l.run(8);
	l.run(8);
	for (int k = 1; k < 256; k++)
		l.run(16 - f(k));
}

static void wave()
{
	lle_side l;
	l.write(0x15, 1);
	for (int lfo = 0; lfo < 2; lfo++)
		for (int depth : { 127, 50 })
			for (int form = 0; form < 3; form++)
			{
				ymfm_side y;
				y.write(0x15, 1);
				set_lfo(y, lfo, form, depth, depth, 0x00);
				set_lfo(l, lfo, form, depth, depth, 0xe0);
				int am_off = 0, pm_off = 0;
				cycle(l, lfo, form == 1, [&](int k)
				{
					y.place(lfo, k);
					int const pm = y.pm(lfo), am = y.am(lfo);
					// a magnitude of 0 has lost its sign in the versions without current_lfo_pm()
					bool const zero = l.pm(lfo) == -1 && pm == 0 && !complements(y.regs(), 0);
					bool const edge = form == 1 && k == 128;
					am_off += (am != l.am(lfo) && !edge);
					pm_off += (pm != l.pm(lfo) && !zero);
					if (s_verbose && (am != l.am(lfo) || pm != l.pm(lfo)))
						printf("    step %3d: AM %3d %3d, PM %4d %4d\n", k, l.am(lfo), am, l.pm(lfo), pm);
					return 0;
				});
				printf("  LFO %d, waveform %d, depth %3d: AM differs at %3d of 255 steps, PM at %3d  %s\n", lfo + 1, form, depth, am_off, pm_off, judge(am_off + pm_off == 0));
			}
}

static void pitch()
{
	lle_side l;
	plain(l, 0x4a);
	for (int lfo = 0; lfo < 2; lfo++)
		for (int pms = 1; pms < 8; pms++)
		{
			ymfm_side y;
			plain(y, 0x4a);
			set_lfo(y, lfo, 0, 127, 127, 0x00);
			set_lfo(l, lfo, 0, 127, 127, 0xe0);
			for (side *s : { static_cast<side *>(&l), static_cast<side *>(&y) })
				fill(*s, 0x38, 8, lfo << 7 | pms << 4);
			int off = 0, worst = 0;
			cycle(l, lfo, false, [&](int k)
			{
				y.place(lfo, k);
				y.run(1);
				int const d = int(y.step()) - int(l.step());
				off += (d != 0);
				if (abs(d) > abs(worst))
					worst = d;
				if (s_verbose && d != 0)
					printf("    step %3d: off by %d\n", k, d);
				return 1;
			});
			printf("  LFO %d, PM sensitivity %d: the increment differs at %3d of 255 steps, by up to %d  %s\n", lfo + 1, pms, off, worst, judge(off == 0));
		}
}

// the number of pairs of AM and PM that no position of the sawtooth gives, at depth 127, and how
// the level and the pitch correlate
struct tie { int off = 0; double corr = 0; };
static tie judge_pairs(std::vector<std::pair<int, int>> const &v)
{
	tie t;
	double sa = 0, sp = 0, saa = 0, spp = 0, sap = 0;
	for (auto const &x : v)
	{
		bool fits = false;
		for (int n = 0; n < 256; n++)
			fits |= (x.first == ((n ^ 255) * 127) >> 7 && x.second == ((n < 128) ? (n * 127) >> 7 : ~(((255 - n) * 127) >> 7)));
		t.off += !fits;
		double const a = -x.first, p = (x.second < 0) ? -(~x.second) : x.second;
		sa += a, sp += p, saa += a * a, spp += p * p, sap += a * p;
	}
	double const n = double(v.size());
	t.corr = (sap / n - sa / n * sp / n) / std::sqrt((saa / n - sa / n * sa / n) * (spp / n - sp / n * sp / n));
	return t;
}

static void random_wave()
{
	for (int lfo = 0; lfo < 2; lfo++)
	{
		lle_side l;
		ymfm_side y;
		for (side *s : { static_cast<side *>(&l), static_cast<side *>(&y) })
		{
			s->write(0x15, 0x01);
			set_lfo(*s, lfo, 3, 127, 127, 0xb0);
			s->run(300);
		}
		std::vector<std::pair<int, int>> a, b;
		// AM and PM change at different times in YM2414-LLE, so read them once they have been still
		int last = -1, still = 0;
		for (int i = 0; i < 128 * 600; i++)
		{
			l.run(1);
			int const now = l.am(lfo) << 9 | (l.pm(lfo) & 511);
			still = (now == last) ? still + 1 : 0;
			last = now;
			if (still == 40)
				a.push_back({ l.am(lfo), l.pm(lfo) });
		}
		for (int i = 0; i < 1200; i++)
		{
			y.run(127);
			int const pm = y.pm(lfo);
			b.push_back({ y.am(lfo), pm });
		}
		tie const t = judge_pairs(a), u = judge_pairs(b);
		printf("  LFO %d: pairs of AM and PM off the sawtooth: YM2414-LLE %d of %d, ymfm %d of %d; level and pitch correlate by %+.2f, %+.2f  %s\n", lfo + 1, t.off, int(a.size()), u.off, int(b.size()), t.corr, u.corr,
			judge(t.off == 0 && u.off == 0 && a.size() > 500 && std::fabs(u.corr + .5) < .1));
	}
}

// the cycle of the sample where each operator shows in pg_add and in eg_rateks
static bool find_cycles(int *step_at, int *rate_at)
{
	lle_side l;
	plain(l, 0x4a);
	fill(l, 0xe0, 32, 0x01);
	uint32_t step0[64], step1[64];
	int rate0[64], rate1[64];
	l.sample(step0, rate0);
	for (int o = 0; o < 32; o++)
	{
		l.write(0x40 + o, 0x0f);
		l.write(0xe0 + o, 0x0f);
		l.sample(step1, rate1);
		l.write(0x40 + o, 0x01);
		l.write(0xe0 + o, 0x01);
		int steps = 0, rates = 0;
		for (int i = 0; i < 64; i++)
		{
			if (step1[i] != step0[i])
				step_at[o] = i, steps++;
			if (rate1[i] != rate0[i])
				rate_at[o] = i, rates++;
		}
		if (steps != 2 || rates != 2)
			return false;
	}
	return true;
}

static void random_settings(bool gap)
{
	int step_at[32], rate_at[32];
	if (!find_cycles(step_at, rate_at))
	{
		printf("  the cycles of the operators were not found  %s\n", judge(false));
		return;
	}
	std::mt19937 rng(gap ? 2 : 1);
	auto pick = [&](int n) { return int(rng() % uint32_t(n)); };
	long cases = 0, step_off = 0, rate_off = 0, in_gap = 0;
	int worst = 0;
	for (int round = 0; round < 18; round++)
	{
		lle_side l;
		ymfm_side y;
		int const form = (round / 2) % 3, pmd = (round % 4 == 3) ? 20 + pick(108) : 127, lfo = round & 1;
		side *const both[2] = { &l, &y };
		auto put = [&](int a, int d) { for (side *s : both) s->write(a, d); };
		put(0x15, 0x01);
		for (int c = 0; c < 8; c++)
		{
			put(0x28 + c, pick(8) << 4 | pick(4) << 2 | (gap ? 3 : pick(3)));
			// bits 1 and 0 of $30 would move the key code
			put(0x30 + c, pick(64) << 2);
			put(0x38 + c, lfo << 7 | (1 + (c + round) % 7) << 4);
		}
		for (int o = 0; o < 32; o++)
		{
			put(0x40 + o, pick(8) << 4 | pick(16));
			put(0x80 + o, pick(4) ? 0xdf : 0xff);
			put(0xc0 + o, pick(4) << 6);
			put(0xe0 + o, 0x01);
		}
		set_lfo(l, lfo, form, 127, pmd, 0xe0);
		set_lfo(y, lfo, form, 127, pmd, 0x00);
		// a square wave has no first step to wait for; its two halves are long enough
		cycle(l, lfo, form == 1, [&](int k)
		{
			if (form == 1 && (k < 3 || (k > 125 && k < 131) || k > 252))
				return 0;
			y.place(lfo, k);
			y.run(2);
			uint32_t phase[32], ls[64];
			int lr[64];
			for (int o = 0; o < 32; o++)
				phase[o] = y.chip.m_fm.debug_operator(o)->m_phase;
			y.run(1);
			l.sample(ls, lr);
			for (int o = 0; o < 32; o++)
			{
				auto *op = y.chip.m_fm.debug_operator(o);
				uint32_t const a = ls[step_at[o]], b = (op->m_phase - phase[o]) & 0xfffff;
				int const kl = lr[rate_at[o]] - 6, ky = op->m_cache.eg_rate[ymfm::EG_RELEASE] - 6;
				int d = int(b - a) & 0xfffff;
				if (d >= 0x80000)
					d -= 0x100000;
				bool const fixed = y.regs().op_fix_mode(o) != 0;
				int const mul = y.regs().op_multiple(o);
				// in a gap ymfm has the detune alone
				uint32_t const alone = uint32_t(op->m_cache.detune) & 0x1ffff;
				bool const lost = gap && !fixed && b == ((mul ? alone * mul : alone >> 1) & 0xfffff);
				in_gap += lost;
				cases++;
				auto from = [&](int fnum)
				{
					uint32_t const f = uint32_t(((fnum << (kl >> 2)) >> 2) + op->m_cache.detune) & 0x1ffff;
					return (mul ? f * mul : f >> 1) & 0xfffff;
				};
				bool bad = !fixed && d != 0;
				for (int n = 0; lost && n < 22; n++)
					bad &= (a != from(n));
				step_off += bad;
				rate_off += (kl != ky);
				if (bad && abs(d) > abs(worst))
					worst = d;
				if (s_verbose && (bad || kl != ky))
					printf("    round %d step %3d op %02X KC and KF %04X PMS %d DT2 %d DT1 %d MUL %d fixed %d: increment %u, %u; keycode %d, %d\n", round, k, o, op->m_cache.block_freq,
						y.regs().ch_lfo_pm_sens(o & 7), y.regs().op_detune2(o), y.regs().op_detune(o), mul, fixed, a, b, kl, ky);
			}
			return 1;
		});
	}
	printf("  %ld cases (%ld end without a note), the increment differs in %ld, by up to %d, the keycode in %ld  %s\n", cases, in_gap, step_off, worst, rate_off, judge(step_off + rate_off == 0 && (in_gap != 0) == gap));
}

static void select()
{
	// square waves at their start: LFO 1 has the depths 20 and LFO 2 the depths 60
	static const struct { const char *name; int first, then, am, pm; } CASES[] =
	{
		{ "00h", 0x00, 0x00, 0, 0 },
		{ "01h", 0x00, 0x01, 1, 0 },
		{ "05h after 01h", 0x01, 0x05, 2, 0 },
		{ "01h after 05h", 0x05, 0x01, 1, 0 },
		{ "04h after 01h", 0x01, 0x04, 0, 0 },
		{ "50h after 80h", 0x80, 0x50, 0, 1 },
		{ "D0h after 50h", 0x50, 0xd0, 0, 2 },
		{ "50h after D0h", 0xd0, 0x50, 0, 1 },
		{ "80h after 50h", 0x50, 0x80, 0, 0 },
		{ "D1h after 55h", 0x55, 0xd1, 1, 2 },
	};
	static const int AM[3] = { 0, (255 * 20) >> 7, (255 * 60) >> 7 };
	static const int DELTA[3] = { 0, ((127 * 20) >> 7) >> 1, ((127 * 60) >> 7) >> 1 };   // 1/64 semitones
	for (auto const &c : CASES)
	{
		ymfm_side y;
		plain(y, 0x4a);
		for (int lfo = 0; lfo < 2; lfo++)
		{
			y.write(depth_reg(lfo), lfo ? 60 : 20);
			y.write(depth_reg(lfo), 0x80 | (lfo ? 60 : 20));
		}
		y.write(0x1b, 0x05);
		y.write(0x38, c.first);
		y.write(0x38, c.then);
		int const am = int(y.regs().lfo_am_offset(0));
		uint32_t const step = y.step();
		// the pitch that the key fraction gives for the same number of 1/64 semitones
		ymfm_side z;
		plain(z, 0x4a);
		z.write(0x30, DELTA[c.pm] << 2);
		uint32_t const want = z.step();
		printf("  $38 = %-14s: AM %3d, expected %3d; increment %5u, expected %5u  %s\n", c.name, am, AM[c.am], step, want, judge(am == AM[c.am] && step == want));
	}
}

static void sync()
{
	// both LFOs run through a sawtooth, one in 4096 samples and the other in 8192
	struct event { int wait; std::vector<std::pair<int, int>> writes; const char *what; };
	static const event SCRIPT[] =
	{
		{ 1500, {}, "running" },
		{ 1500, { { 0x1b, 0x10 } }, "$1B = 10h" },
		{ 1500, { { 0x08, 0x78 }, { 0xe0, 0x0f }, { 0x20, 0xc7 } }, "key on with the bit still set" },
		{ 700, { { 0x1b, 0x20 } }, "$1B = 20h" },
		{ 900, { { 0x1b, 0x30 } }, "$1B = 30h" },
		{ 900, { { 0x1b, 0x00 } }, "$1B = 00h" },
		{ 600, { { 0x09, 0x02 } }, "$09 = 02h" },
		{ 800, { { 0x09, 0x00 } }, "$09 = 00h" },
		{ 800, { { 0x15, 0x00 }, { 0x1b, 0x30 } }, "$1B = 30h with $15 = 0" },
		{ 500, { { 0x15, 0x01 } }, "$15 = 1 again" },
	};
	lle_side l;
	ymfm_side y;
	for (side *s : { static_cast<side *>(&l), static_cast<side *>(&y) })
	{
		s->write(0x15, 0x01);
		s->write(0x09, 0x02);
		set_lfo(*s, 0, 0, 127, 0, 0xe0);
		set_lfo(*s, 1, 0, 127, 0, 0xd0);
		s->run(64);
		s->write(0x09, 0x00);
	}
	for (auto const &e : SCRIPT)
	{
		int v[2][2][2];     // just after the writes and after the wait; chip; LFO
		side *const both[2] = { &l, &y };
		for (int i = 0; i < 2; i++)
		{
			for (auto const &w : e.writes)
				both[i]->write(w.first, w.second);
			both[i]->run(40);
			v[0][i][0] = both[i]->am(0), v[0][i][1] = both[i]->am(1);
			both[i]->run(e.wait - 40);
			v[1][i][0] = both[i]->am(0), v[1][i][1] = both[i]->am(1);
		}
		// the prescalers are not in step, and a step is 1
		bool same = true;
		for (auto &t : v)
			for (int lfo = 0; lfo < 2; lfo++)
				same &= abs(t[0][lfo] - t[1][lfo]) <= 2;
		printf("  %-30s: AM of YM2414-LLE %3d %3d, then %3d %3d; of ymfm %3d %3d, then %3d %3d  %s\n", e.what, v[0][0][0], v[0][0][1], v[1][0][0], v[1][0][1],
			v[0][1][0], v[0][1][1], v[1][1][0], v[1][1][1], judge(same));
	}
}

static void noise()
{
	auto play = [](int r0f)
	{
		ymfm_side y;
		plain(y, 0x4a);
		fill(y, 0x60, 32, 0x7f);
		y.write(0x0f, r0f);
		y.write(0x27, 0x87);
		y.write(0x7f, 0x08);
		y.write(0x08, 0x47);
		y.write(0xff, 0x0f);
		y.write(0x27, 0xc7);
		std::vector<int32_t> v;
		for (int i = 0; i < 4000; i++)
		{
			y.run(1);
			v.push_back(y.o.data[0]);
			v.push_back(y.o.data[1]);
		}
		return v;
	};
	auto const sine = play(0x00);
	bool const sounds = std::any_of(sine.begin(), sine.end(), [](int32_t s) { return abs(s) > 1000; });
	int off = 0;
	for (int f = 0; f < 32; f++)
		off += (play(0x80 | f) != sine);
	printf("  $0F = 80h to 9Fh: %d of 32 change the sound of the sine wave%s  %s\n", off, sounds ? "" : ", WHICH IS SILENT", judge(off == 0 && sounds));
}

static void mode()
{
	// with a pitch above: what $4A gives, and whether the write moves it
	static const struct { int reg, count, val; const char *what; } PITCH[] =
	{
		{ 0x40, 32, 0x90, "$40-$5F = 90h (waveform, or DT1 1 and MUL 0)" },
		{ 0x80, 32, 0x3f, "$80-$9F = 3Fh (fixed frequency)" },
		{ 0xc0, 32, 0x60, "$C0-$DF = 60h (envelope shift, or DT2 1)" },
		{ 0x38, 8, 0xd0, "$38-$3F = D0h (PM from LFO 2, or LFO 1)" },
		{ 0x17, 1, 0xff, "$17 = FFh (PM depth of LFO 2), with $38 = D0h" },
	};
	for (int bit = 0; bit < 2; bit++)
		for (auto const &p : PITCH)
		{
			lle_side l;
			ymfm_side y;
			uint32_t v[2], base[2];
			side *const both[2] = { &l, &y };
			for (int i = 0; i < 2; i++)
			{
				side &s = *both[i];
				plain(s, 0x4a);
				// both LFOs rest at the start of a square wave; LFO 1 has PM depth 40, LFO 2 none
				s.write(0x1b, 0x05);
				s.write(0x19, 0xa8);
				s.write(0x17, 0x80);
				if (p.reg == 0x17)
					fill(s, 0x38, 8, 0xd0);
				s.run(600);
				base[i] = s.step();
				s.write(0x15, bit);
				fill(s, p.reg, p.count, p.val);
				s.run(600);
				v[i] = s.step();
			}
			// while the bit is set, the fixed frequency itself is not compared here
			bool const same = (bit && p.reg == 0x80) ? (v[0] != base[0]) == (v[1] != base[1]) : v[0] == v[1] && base[0] == base[1];
			printf("  $15 = %d, %-46s: increment of YM2414-LLE %5u -> %5u, of ymfm %5u -> %5u  %s\n", bit, p.what, base[0], v[0], base[1], v[1], judge(same));
		}

	static const struct { int reg, val; const char *what; } LFO2[] =
	{
		{ 0x17, 0x20, "$17 = 20h (AM depth of LFO 2)" },
		{ 0x16, 0xf0, "$16 = F0h (rate of LFO 2)" },
		{ 0x1b, 0x05, "$1B = 05h after 00h (waveforms)" },
	};
	for (int bit = 0; bit < 2; bit++)
		for (auto const &p : LFO2)
		{
			lle_side l;
			ymfm_side y;
			int v[2][2];
			side *const both[2] = { &l, &y };
			for (int i = 0; i < 2; i++)
			{
				side &s = *both[i];
				s.write(0x15, 0x01);
				s.write(0x09, 0x02);
				set_lfo(s, 1, 0, 127, 0, 0xc0);
				s.write(0x19, 0x7f);
				s.write(0x18, 0xc0);
				s.run(64);
				s.write(0x09, 0x00);
				s.write(0x15, bit);
				s.write(p.reg, p.val);
				s.run(3000);
				v[i][0] = s.am(0), v[i][1] = s.am(1);
			}
			bool const same = abs(v[0][0] - v[1][0]) <= 2 && abs(v[0][1] - v[1][1]) <= 2;
			printf("  $15 = %d, %-46s: AM of YM2414-LLE %3d %3d, of ymfm %3d %3d  %s\n", bit, p.what, v[0][0], v[0][1], v[1][0], v[1][1], judge(same));
		}
}

int main(int argc, char **argv)
{
	static const struct { const char *name; void (*run)(); } SECTIONS[] =
		{ { "wave", wave }, { "random", random_wave }, { "pitch", pitch }, { "keycode", [] { random_settings(false); } }, { "gap", [] { random_settings(true); } }, { "select", select }, { "sync", sync }, { "noise", noise }, { "mode", mode } };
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
