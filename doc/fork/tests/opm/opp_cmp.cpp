// YM2164 (OPP) against YM2151 (OPM): ymfm's ym2164 and Nuked-OPM (YM2164 mode),
// judged by what was measured on a real YM2164 where that exists.
//
// The real chip values are in docs/CHANGELOG.md of madscient/NukedEngine (1a0ec8b).
// Timer B, and the LFO reset bit of the test register, have not been measured on a
// real chip; the first is judged by Nuked-OPM and the MSX Assembly Page
// (http://map.grauw.nl/resources/sound/yamaha_ym2164.php), the second by Nuked-OPM.
//
// usage: opp_cmp [timer|test|ramp|fill|keycode|common|all]
//   timer:   the period of timers A and B
//   test:    which of $01 and $09 is the test register (bit 1 holds the LFO)
//   ramp:    TL written with bit 7 set: the speed set by $00-$07, and where it stops
//   fill:    bit 4 of the test register fills $00-$07 and $20-$FF with FFh
//   keycode: the phase increment and the key scaling of the rates over KC, KF, DT1 and
//            DT2, without LFO. The same on both chips
//   common:  ym2164 and ym2151 of ymfm sound the same as long as nothing above is used
// Exit code 1 if a judged item differs.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <functional>
#include <string>
#include <vector>
#include "timer_host.h"
extern "C" {
#include "opm.h"
}

#include "ymfm_opm.h"

static const double CLOCK = 3579545.0;
static const double FS = CLOCK / 64;
static int s_differ = 0;

struct open_opp : ymfm::ym2164
{
	open_opp(ymfm::ymfm_interface &intf) : ymfm::ym2164(intf) { }
	fm_engine &fm() { return m_fm; }
};

static uint32_t s_rand = 1;
static uint32_t rnd(uint32_t n) { s_rand = s_rand * 1103515245 + 12345; return (s_rand >> 16) % n; }

static const char *judge(bool same)
{
	if (!same)
		s_differ++;
	return same ? "ok" : "DIFFERS";
}

// Both sides take the address, one sample, the data, two samples. sample() returns the
// left output. now() is in master clocks.
struct side
{
	std::string name;
	virtual ~side() {}
	virtual void write(uint8_t a, uint8_t d) = 0;
	virtual double sample() = 0;
	virtual uint8_t status() = 0;
	virtual void tick() = 0;                       // the smallest step the side can take
	virtual uint64_t now() = 0;
	virtual void quick_write(uint8_t d) = 0;       // data only, to the latched address
	std::vector<double> run(double ms)
	{
		std::vector<double> x(size_t(ms * FS / 1000));
		for (double &v : x)
			v = sample();
		return x;
	}
};

template<class Chip>
struct ymfm_side : side
{
	ymfm_rig<Chip, 64> r;
	ymfm_side(const char *n) { name = n; }
	double sample() override { r.step(64); return r.out[0].data[0]; }
	void write(uint8_t a, uint8_t d) override { r.chip.write(0, a); sample(); r.chip.write(1, d); sample(); sample(); }
	uint8_t status() override { return r.chip.read(1); }
	void tick() override { r.step(1); }
	uint64_t now() override { return r.h.now; }
	void quick_write(uint8_t d) override { r.chip.write(1, d); }
};

struct nuked_side : side
{
	opm_t *c = new opm_t;
	uint64_t clocks = 0;
	int32_t o[2] = { 0, 0 };
	nuked_side(bool opp) { name = opp ? "Nuked YM2164" : "Nuked YM2151"; OPM_Reset(c, opp ? opm_flags_ym2164 : opm_flags_none); }
	~nuked_side() override { delete c; }
	void tick() override { OPM_Clock(c, o, nullptr, nullptr, nullptr); clocks += 2; }
	double sample() override { for (int i = 0; i < 32; i++) tick(); return o[0]; }
	void write(uint8_t a, uint8_t d) override { OPM_Write(c, 0, a); sample(); OPM_Write(c, 1, d); sample(); sample(); }
	uint8_t status() override { return OPM_Read(c, 1); }
	uint64_t now() override { return clocks; }
	void quick_write(uint8_t d) override { OPM_Write(c, 1, d); }
};

typedef std::function<side *()> maker;
static maker const s_opp_ymfm = [] { return new ymfm_side<ymfm::ym2164>("ymfm  YM2164"); };
static maker const s_opm_ymfm = [] { return new ymfm_side<ymfm::ym2151>("ymfm  YM2151"); };
static maker const s_opp_nuked = [] { return new nuked_side(true); };
static maker const s_opm_nuked = [] { return new nuked_side(false); };

// a sine from C2 (slot 24) of channel 0; the other operators are silent
static void voice(side &s, uint8_t kc, uint8_t tl)
{
	s.write(0x20, 0xc7);
	s.write(0x28, kc);
	s.write(0x30, 0);
	s.write(0x38, 0);
	for (int o = 0; o < 32; o += 8)
	{
		s.write(0x40 + o, 1);
		s.write(0x60 + o, o == 24 ? tl : 0x7f);
		s.write(0x80 + o, 0x1f);
		s.write(0xa0 + o, 0);
		s.write(0xc0 + o, 0);
		s.write(0xe0 + o, 0x0f);
	}
}

static double level(std::vector<double> const &x, size_t from = 0, size_t to = ~size_t(0))
{
	double e = 0;
	to = std::min(to, x.size());
	for (size_t i = from; i < to; i++)
		e += x[i] * x[i];
	return 10 * std::log10(e / double(to - from) + 1e-9);
}

// from the first and the last rising zero crossing, interpolated
static double pitch(std::vector<double> const &x)
{
	double first = -1, last = -1;
	int n = 0;
	for (size_t i = 1; i < x.size(); i++)
		if (x[i - 1] < 0 && x[i] >= 0)
		{
			last = double(i - 1) + x[i - 1] / (x[i - 1] - x[i]);
			if (n++ == 0)
				first = last;
		}
	return n < 2 ? 0 : (n - 1) * FS / (last - first);
}

// ------------------------------------------------------------------ timer

static uint64_t timer_period(side &s, bool b)
{
	if (b)
		s.write(0x12, 0xf0);
	else
	{
		s.write(0x10, 0xfa);
		s.write(0x11, 0);
	}
	uint8_t const mode = b ? 0x2a : 0x15, flag = b ? 2 : 1;
	s.write(0x14, mode);
	uint64_t rise[3] = { 0, 0, 0 };
	int n = 0;
	for (uint64_t limit = s.now() + 400000; s.now() < limit && n < 3; )
	{
		s.tick();
		if (s.status() & flag)
		{
			rise[n++] = s.now();
			s.quick_write(mode);
			while (s.status() & flag)
				s.tick();
		}
	}
	return n == 3 ? rise[2] - rise[1] : 0;
}

static void timer()
{
	printf("== timer: master clocks per count (A: 24 counts, B: 16 counts)\n");
	struct { maker make; int a, b; } const t[] = { { s_opm_nuked, 64, 1024 }, { s_opm_ymfm, 64, 1024 }, { s_opp_nuked, 64, 2048 }, { s_opp_ymfm, 64, 2048 } };
	for (auto const &x : t)
	{
		side *a = x.make(), *b = x.make();
		double pa = double(timer_period(*a, false)) / 24, pb = double(timer_period(*b, true)) / 16;
		printf("%s  A %6.1f (expected %d) %s, B %6.1f (expected %d) %s\n", a->name.c_str(), pa, x.a, judge(pa == x.a), pb, x.b, judge(pb == x.b));
		delete a;
		delete b;
	}
}

// ------------------------------------------------------------------- test

static double lfo_swing(maker const &make, int reg)
{
	side *s = make();
	voice(*s, 0x4a, 0x10);
	s->write(0x38, 0x03);
	s->write(0xb8, 0x80);
	s->write(0x18, 0xd8);
	s->write(0x19, 0x7f);
	s->write(0x1b, 0x02);
	if (reg)
		s->write(uint8_t(reg), 0x02);
	s->write(0x08, 0x40);
	s->run(20);
	std::vector<double> x = s->run(250);
	double lo = 1e9, hi = -1e9;
	for (size_t i = 0; i + 512 <= x.size(); i += 512)
	{
		double l = level(x, i, i + 512);
		lo = std::min(lo, l);
		hi = std::max(hi, l);
	}
	delete s;
	return hi - lo;
}

static void test()
{
	printf("== test: swing (dB) of a tone under LFO AM, with 02h written to the register; a held LFO gives 0\n");
	struct { maker make; bool opp; } const t[] = { { s_opm_nuked, false }, { s_opm_ymfm, false }, { s_opp_nuked, true }, { s_opp_ymfm, true } };
	for (auto const &x : t)
	{
		side *s = x.make();
		std::string name = s->name;
		delete s;
		double none = lfo_swing(x.make, 0), r1 = lfo_swing(x.make, 0x01), r9 = lfo_swing(x.make, 0x09);
		bool same = none > 10 && (r1 < 1) == !x.opp && (r9 < 1) == x.opp;
		printf("%s  not written %5.1f, $01 %5.1f, $09 %5.1f (expected: %s holds it) %s\n", name.c_str(), none, r1, r9, x.opp ? "$09" : "$01", judge(same));
	}
}

// ------------------------------------------------------------------- ramp

// the time (samples) at which the level, over one period of the tone, crosses db
static double cross(std::vector<double> const &x, double db, bool up)
{
	size_t const w = 16;
	for (size_t i = 0; i + w <= x.size(); i++)
	{
		double l = level(x, i, i + w);
		if (up ? l >= db : l <= db)
			return double(i);
	}
	return -1;
}

static double settled(maker const &make, int from, int value)
{
	side *s = make();
	voice(*s, 0x4a, uint8_t(from));
	s->write(0x00, 0);
	s->write(0x08, 0x40);
	s->run(20);
	s->write(0x78, uint8_t(value));
	s->run(60);
	double l = level(s->run(200));
	delete s;
	return l;
}

// Nuked-OPM looks at one slot per clock, and at clock 7 of 32 every slot has seen the same
// counts. Put the writes there, straight into its registers, and the two agree exactly;
// written through the port, a new speed reaches some slots a count later than others.
static void ramp_random()
{
	ymfm_side<open_opp> y("");
	nuked_side n(true);
	while (n.c->cycles != 7)
		n.tick();
	s_rand = 1;
	int worst = 0, moving = 0, total = 0;
	for (int i = 0; i < 4000; i++)
	{
		uint8_t a = uint8_t(rnd(4) == 0 ? rnd(8) : 0x60 + rnd(32)), d = uint8_t(rnd(256) >> (a < 8 ? rnd(8) : 0));
		y.r.chip.write(0, a);
		y.r.chip.write(1, d);
		(a < 8 ? n.c->ch_ramp_div[a] : n.c->sl_tl[a & 31]) = d;
		for (uint32_t k = rnd(200); k != 0; k--)
		{
			y.sample();
			n.sample();
			for (int s = 0; s < 32; s++)
			{
				int tl = int(y.r.chip.fm().debug_operator(s)->debug_cache().total_level);
				worst = std::max(worst, std::abs(tl - int(n.c->opp_tl[s])));
				moving += (n.c->opp_tl[s] >> 3) != (n.c->sl_tl[s] & 0x7f);
				total++;
			}
		}
	}
	printf("   4000 random writes to $00-$07 and TL: ymfm is at most %d steps from Nuked-OPM (%.0f%% of the levels on the move) %s\n",
		worst, 100.0 * moving / total, judge(worst == 0 && moving > total / 10));
}

// save while the levels of channel 0 move, and play on from the saved state in another chip
static void ramp_state()
{
	ymfm_side<ymfm::ym2164> a(""), b("");
	voice(a, 0x4a, 80);
	a.write(0x00, 0x25);
	a.write(0x08, 0x40);
	a.write(0x78, 0x80 | 16);
	a.run(20);
	std::vector<uint8_t> data;
	ymfm::ymfm_saved_state save(data, true);
	a.r.chip.save_restore(save);
	ymfm::ymfm_saved_state restore(data, false);
	b.r.chip.save_restore(restore);
	std::vector<double> x = a.run(500), y = b.run(500);
	int bad = 0;
	for (size_t i = 0; i < x.size(); i++)
		bad += x[i] != y[i];
	printf("   ymfm  YM2164  saved while the level moves: %d of %d samples differ after restoring, rises by %.1f dB %s\n",
		bad, int(x.size()), level(std::vector<double>(x.end() - 1000, x.end())) - level(std::vector<double>(x.begin(), x.begin() + 1000)), judge(bad == 0));
}

static void ramp()
{
	printf("== ramp: samples per 1/8 step of TL, TL written with bit 7 set (real chip: $00 + 1)\n");
	int const hi = 80, lo = 16;
	double const eighth = 20 * std::log10(2.0) / 64;
	for (int n : { 0x03, 0x10, 0x40 })
		for (int dir = 0; dir < 2; dir++)
			for (maker const &make : { s_opp_nuked, s_opp_ymfm })
			{
				side *s = make();
				int from = dir ? lo : hi, to = dir ? hi : lo;
				voice(*s, 0x7a, lo);
				s->write(0x08, 0x40);
				s->run(20);
				double top = level(s->run(20));
				s->write(0x78, uint8_t(from));
				s->write(0x00, uint8_t(n));
				s->run(10);
				s->write(0x78, uint8_t(0x80 | to));
				std::vector<double> x = s->run((n + 1) * 512 * 1.2 * 1000 / FS);
				double t1 = cross(x, top - (dir ? 10 : 40), !dir), t2 = cross(x, top - (dir ? 40 : 10), !dir);
				double per = (t2 - t1) / (30 / eighth);
				printf("%s  $00 = %02Xh, %d to %d: %6.2f %s\n", s->name.c_str(), n, from, to, per, judge(std::fabs(per / (n + 1) - 1) < 0.02));
				delete s;
			}
	printf("   where it stops, from the level of TL = 16 written directly (dB)\n");
	for (maker const &make : { s_opp_nuked, s_opp_ymfm })
	{
		side *s = make();
		double ref = settled(make, 16, 16), down = settled(make, 80, 0x80 | 16) - ref, up = settled(make, 10, 0x80 | 16) - ref;
		printf("%s  80 to 16: %+.3f (real chip -0.664) %s, 10 to 16: %+.3f (real chip -0.002) %s\n", s->name.c_str(),
			down, judge(std::fabs(down + 0.664) < 0.03), up, judge(std::fabs(up + 0.002) < 0.03));
		delete s;
	}
	ramp_random();
	ramp_state();
}

// ------------------------------------------------------------------- fill

// program the voice, fill, program again except for one group, and return the pitch
static double filled(maker const &make, int keep, int ch, bool during)
{
	side *s = make();
	auto program = [&](bool skip) {
		for (int g : { 0x20, 0x28, 0x30, 0x38 })
			if (!skip || g != keep)
				s->write(uint8_t(g + ch), g == 0x20 ? 0xc7 : g == 0x28 ? 0x3a : 0);
		for (int o = 0; o < 32; o += 8)
			for (int g = 0x40; g < 0x100; g += 0x20)
				if (!skip || g != keep)
					s->write(uint8_t(g + o + ch), g == 0x40 ? 1 : g == 0x60 ? (o == 24 ? 0x10 : 0x7f) : g == 0x80 ? 0x1f : g == 0xe0 ? 0x0f : 0);
	};
	program(false);
	s->write(0x09, 0x10);
	s->run(1);
	if (during)
		s->write(uint8_t(0x58 + ch), 0x04);
	s->write(0x09, 0x00);
	program(true);
	s->write(0x08, uint8_t(0x40 | ch));
	s->run(5);
	double hz = pitch(s->run(150));
	delete s;
	return hz;
}

static void fill()
{
	printf("== fill: $09 = 10h, then 00h; the pitch (Hz) when one group is not written again\n");
	printf("   (Nuked-OPM f209e6e fills with 00h, which the real chip does not; its rows are not judged)\n");
	struct { const char *what; int keep, ch; bool during; double real; } const t[] = {
		{ "$28 (KC) of channel 0", 0x28, 0, false, 4425.9 }, { "$2F (KC) of channel 7", 0x28, 7, false, 4425.9 },
		{ "$58 (DT1, MUL)", 0x40, 0, false, 3294.8 }, { "$30 (KF)", 0x30, 0, false, 232.7 },
		{ "$58, written 04h while bit 4 is set", 0x40, 0, true, 3294.8 } };
	for (auto const &x : t)
	{
		double y = filled(s_opp_ymfm, x.keep, x.ch, x.during), n = filled(s_opp_nuked, x.keep, x.ch, x.during);
		double real = x.real;
		printf("%-38s real chip %7.1f, ymfm %7.1f %s, Nuked-OPM %7.1f\n", x.what, real, y, judge(std::fabs(y / real - 1) < 0.001), n);
	}
}

// ---------------------------------------------------------------- keycode

static void keycode()
{
	printf("== keycode: ymfm against Nuked-OPM, the 128 values of KC, KF 0 8 .. 56, DT1, DT2, MUL 1, KS 0-3\n");
	ymfm::ymfm_interface intf;
	open_opp y(intf);
	y.reset();
	auto put = [&](int a, int d) { y.write(0, uint8_t(a)); y.write(1, uint8_t(d)); };
	nuked_side n(true);
	ymfm::ym2164::output_data out;
	int total[4] = { 0 }, inc_bad[4] = { 0 }, rate_bad[4] = { 0 }, inc_dt1_0[4] = { 0 };
	double worst = 0;
	for (int kc = 0; kc < 128; kc++)
	{
		for (int dt1 = 0; dt1 < 8; dt1++)
			for (int ks = 0; ks < 4; ks++)
			{
				// one KF per channel, one DT2 per operator
				for (int ch = 0; ch < 8; ch++)
				{
					put(0x28 + ch, kc);
					put(0x30 + ch, ch * 8 << 2);
					n.c->ch_kc[ch] = uint8_t(kc);
					n.c->ch_kf[ch] = uint8_t(ch * 8);
				}
				for (int s = 0; s < 32; s++)
				{
					put(0x40 + s, dt1 << 4 | 1);
					put(0x80 + s, ks << 6 | 0x1f);
					put(0xc0 + s, (s >> 3) << 6 | 10);
					n.c->sl_dt1[s] = uint8_t(dt1);
					n.c->sl_mul[s] = 1;
					n.c->sl_dt2[s] = uint8_t(s >> 3);
				}
				y.generate(&out, 1);
				for (int i = 0; i < 96; i++)
					n.tick();
				for (int s = 0; s < 32; s++)
				{
					auto &cache = y.fm().debug_operator(s)->debug_cache();
					int dt2 = s >> 3;
					uint32_t yi = cache.phase_step & 0xfffff, ni = n.c->pg_inc[s];
					// D2R = 10, scaled by the key code Nuked-OPM has latched for the slot
					uint32_t nr = 20 + (n.c->pg_kcode[s] >> (ks ^ 3));
					total[dt2]++;
					if (yi != ni)
					{
						inc_bad[dt2]++;
						if (dt1 == 0 || dt1 == 4)
							inc_dt1_0[dt2]++;
						worst = std::max(worst, std::fabs(1200 * std::log2(double(yi) / ni)));
					}
					if (cache.eg_rate[ymfm::EG_SUSTAIN] != nr)
						rate_bad[dt2]++;
				}
			}
	}
	for (int d = 0; d < 4; d++)
		printf("DT2 = %d  of %d settings: phase increment differs in %d (%d of them with no DT1), rate differs in %d %s\n",
			d, total[d], inc_bad[d], inc_dt1_0[d], rate_bad[d], judge(inc_bad[d] == 0 && rate_bad[d] == 0));
	printf("largest difference of the pitch: %.2f cents\n", worst);

	// D2R = 10, KS = 0, KC = 3Ah: 14 becomes 16 when DT2 = 1 is added
	printf("   level at 595 ms (dB), KC = 3Ah, D2R = 10, KS = 0, DT2 = 1\n");
	for (maker const &make : { s_opp_nuked, s_opp_ymfm })
	{
		side *s = make();
		voice(*s, 0x3a, 0x10);
		s->write(0xd8, 0x4a);
		s->write(0x08, 0x40);
		s->run(3);
		double a = level(s->run(6));
		s->run(595 - 9 - 5);
		double l = level(s->run(10)) - a;
		printf("%s  %+.1f (real chip -12) %s\n", s->name.c_str(), l, judge(std::fabs(l + 12) < 0.75));
		delete s;
	}
}

// ----------------------------------------------------------------- common

static void common()
{
	printf("== common: ym2164 and ym2151 of ymfm, random writes outside $00-$07, $09, $12-$14 and bit 7 of TL\n");
	ymfm_side<ymfm::ym2164> p("");
	ymfm_side<ymfm::ym2151> m("");
	s_rand = 1;
	int const count = 60000;
	int bad = 0, loud = 0;
	for (int i = 0; i < count; i++)
	{
		if (rnd(8) == 0)
		{
			static uint8_t const fixed[] = { 0x08, 0x08, 0x08, 0x0f, 0x18, 0x19, 0x1b };
			uint8_t a = rnd(6) == 0 ? fixed[rnd(7)] : uint8_t(0x20 + rnd(0xe0)), d = uint8_t(rnd(256));
			if (a >= 0x60 && a < 0x80)
				d &= 0x3f;
			p.r.chip.write(0, a); p.r.chip.write(1, d);
			m.r.chip.write(0, a); m.r.chip.write(1, d);
		}
		double a = p.sample(), b = m.sample();
		bad += a != b;
		loud += a != 0;
	}
	printf("%d samples (%d not zero), %d differ %s\n", count, loud, bad, judge(bad == 0 && loud > count / 2));
}

int main(int argc, char **argv)
{
	std::string what = argc > 1 ? argv[1] : "all";
	struct { const char *name; void (*run)(); } const t[] = { { "timer", timer }, { "test", test }, { "ramp", ramp }, { "fill", fill }, { "keycode", keycode }, { "common", common } };
	bool any = false;
	for (auto const &x : t)
		if (what == "all" || what == x.name)
		{
			x.run();
			any = true;
		}
	if (!any)
	{
		fprintf(stderr, "usage: opp_cmp [timer|test|ramp|fill|keycode|common|all]\n");
		return 2;
	}
	printf("%d judged items differ\n", s_differ);
	return s_differ ? 1 : 0;
}
