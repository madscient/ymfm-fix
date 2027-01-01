// What is added to and left of the envelopes of the YM2414: the two volumes of $1C and $1E and
// the envelope generator shift, ymfm against YM2414-LLE.
//
// usage: opz_level_cmp [-v] [sum] [ramp] [mode] [tail]   (all by default)
//   sum:  32 operators with random settings (total level, decay level, envelope generator shift,
//         volume sensitivity, which volume the channel takes, key on or off) and two random
//         volumes, once all of it has settled: the attenuation that goes to the sine, in ymfm's
//         units. YM2414-LLE has 12 bits of it and ymfm 10, so they may be apart by SUM_TOLERANCE.
//         From -90 dB on, an envelope of YM2414-LLE goes to its lowest level at once, where ymfm
//         holds a decay level of 15 at -93 dB; the shift makes that heard, as 0.4 dB at most with
//         a shift of 3, and these operators are allowed the difference
//   ramp: both volumes at every sample on their way to a new target, up and down, with bit 7 of
//         the register clear and set, and with a new target halfway. The two chips may be apart
//         by a fixed number of samples, which has to be the same in every scene; and by 1 step
//         where bit 7 changes on the way (see s_scenes)
//   mode: $1C and $1E are only taken while bit 0 of $15 is set
//   tail: the peak of the output after a key off, for each operator and each shift, and of an
//         operator that was never keyed on. The expected level is the attenuation of YM2414-LLE.
//         A real YM2414 had operator 4 at -47.7, -24.0 and -12.0 dB after the key off for the
//         shifts 1 to 3, and the two volumes at a sensitivity of 3 and a value of 40h at -12.0 dB
// Exit code 1 if anything differs.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <random>
#include <string>
#include <vector>
extern "C" {
#include "opz_lle.h"
}
#define private public
#define protected public
#include "ymfm_opz.h"
#include "ymfm_fm.ipp"   // the library has the protected functions of the operators under other names on MSVC
#undef private
#undef protected

static const int SUM_TOLERANCE = 1;
static const int SAMPLE_CYCLES = 64;
static const int OPS[4] = { 0x00, 0x08, 0x10, 0x18 };
static const int VOLUME_REG[2] = { 0x1e, 0x1c };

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
	virtual void begin_write(int reg, int val) = 0;   // takes 1 sample
	void write(int reg, int val)                      // takes 5 samples
	{
		begin_write(reg, val);
		run(4);
	}
	virtual int volume(int which) = 0;            // 0: the one of $1E, 1: the one of $1C
	virtual std::vector<int> sums() = 0;          // the attenuation of each operator; takes 1 sample
};

struct lle_side : side
{
	ym2414_t *c = static_cast<ym2414_t *>(calloc(1, sizeof(ym2414_t)));
	int cycle = 0;
	std::vector<int> now = std::vector<int>(SAMPLE_CYCLES), cycle_of = std::vector<int>(32, 0);
	lle_side()
	{
		c->input.n_cs = c->input.n_wr = c->input.n_rd = 1;
		cycles(SAMPLE_CYCLES * 64);
		c->input.n_ic = 1;
		cycles(SAMPLE_CYCLES * 8);
	}
	~lle_side() override { free(c); }
	void cycles(int n)
	{
		while (n-- > 0)
		{
			OPZLLE_Clock(c, 0);
			OPZLLE_Clock(c, 1);
			now[cycle] = c->eg_sum_clip & 4095;
			cycle = (cycle + 1) % SAMPLE_CYCLES;
		}
	}
	void run(int samples) override { cycles(SAMPLE_CYCLES * samples); }
	void bus(int a0, int d)
	{
		c->input.a0 = a0;
		c->input.data = d;
		c->input.n_cs = c->input.n_wr = 0;
		cycles(8);
		c->input.n_cs = c->input.n_wr = 1;
		cycles(24);
	}
	void begin_write(int reg, int val) override
	{
		bus(0, reg);
		bus(1, val);
	}
	int volume(int which) override { return which ? c->trem_latch_b : c->trem_latch_a; }
	std::vector<int> sums() override
	{
		run(1);
		std::vector<int> v;
		for (int op = 0; op < 32; op++)
			v.push_back(now[cycle_of[op]] >> 2);
		return v;
	}
	int count() const { return c->trem_subcnt[1]; }
	void find_cycles();
};

// versions without the volumes of $1C and $1E
template<class R> static auto volume_of(R &r, int which, int) -> decltype(int(r.m_volume[which])) { return r.m_volume[which]; }
template<class R> static int volume_of(R &, int, long) { return 0; }
template<class R> static auto set_count(R &r, int n, int) -> decltype(r.m_volume_counter, void()) { r.m_volume_counter = uint8_t(n); }
template<class R> static void set_count(R &, int, long) {}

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
	int release[32] = {}, shifts[32] = {};
	void put(int reg, int val)
	{
		chip.write(0, uint8_t(reg));
		chip.write(1, uint8_t(val));
	}
	// a ymfm without the fix of upstream issue 20 keys on with bit 6 of $20 (all channels have
	// 87h there otherwise), and brings older values of $E0-$FF and of the second $C0-$DF back on a
	// write of $08
	void begin_write(int reg, int val) override
	{
		put(reg, val);
		if (reg >= 0xe0)
			release[reg - 0xe0] = val;
		else if (reg >= 0xc0 && (val & 0x20))
			shifts[reg - 0xc0] = val;
		if (reg == 0x08)
		{
			for (int op = val & 7; op < 32; op += 8)
			{
				put(0xe0 + op, release[op]);
				put(0xc0 + op, shifts[op] | 0x20);
			}
			put(0x20 + (val & 7), (val & 0x78) ? 0xc7 : 0x87);
		}
		run(1);
	}
	int volume(int which) override { return volume_of(chip.m_fm.m_regs, which, 0); }
	std::vector<int> sums() override
	{
		run(1);
		std::vector<int> v;
		for (int op = 0; op < 32; op++)
			v.push_back(int(chip.m_fm.debug_operator(op)->envelope_attenuation(0)));
		return v;
	}
	int peak(int samples)
	{
		int p = 0;
		while (samples-- > 0)
		{
			run(1);
			p = std::max(p, std::abs(int(o.data[0])));
		}
		return p;
	}
};

// algorithm 7 with the output on both sides, attack rate 31 and release rate 15 at the top of the
// key scaling, so that the levels move as fast as they can
static void plain(side &s)
{
	s.write(0x15, 0x01);
	s.write(0x0a, 0x04);
	for (int ch = 0; ch < 8; ch++)
	{
		s.write(0x20 + ch, 0x87);
		s.write(0x28 + ch, 0x7e);
		s.write(0x30 + ch, 0x01);
		s.write(0x38 + ch, 0x00);
	}
	for (int op = 0; op < 32; op++)
	{
		s.write(0x40 + op, 0x01);
		s.write(0x60 + op, 0x7f);
		s.write(0x80 + op, 0xdf);
		s.write(0xa0 + op, 0x00);
		s.write(0xc0 + op, 0x00);
		s.write(0xc0 + op, 0x20);
		s.write(0xe0 + op, 0x0f);
	}
}

static void keys(side &s, int mask)
{
	for (int ch = 0; ch < 8; ch++)
		s.write(0x08, ((mask >> ch) & 1) ? 0x78 | ch : ch);
}

// give every operator a level of its own, and look for the cycle of the sample that shows it
void lle_side::find_cycles()
{
	plain(*this);
	keys(*this, 0xff);
	for (int op = 0; op < 32; op++)
		write(0x60 + op, 4 * op);
	run(40);
	for (int op = 0; op < 32; op++)
	{
		cycle_of[op] = int(std::find(now.begin(), now.end(), op << 7) - now.begin());
		if (cycle_of[op] == SAMPLE_CYCLES)
		{
			printf("  no cycle of YM2414-LLE shows operator %d\n", op);
			exit(2);
		}
	}
	keys(*this, 0);
	run(300);
}

static void sum()
{
	lle_side l;
	l.find_cycles();
	ymfm_side y;
	plain(y);
	std::mt19937 rng(1);
	auto pick = [&](int n) { return int(rng() % uint32_t(n)); };
	auto both = [&](int reg, int val) { l.write(reg, val); y.write(reg, val); };

	// settings that matter on their own, so that a difference has a name
	struct tally { const char *name; int count = 0, off = 0, worst = 0; };
	tally t[4] = { { "no volume and no shift" }, { "a volume" }, { "a shift" }, { "both" } };
	for (int round = 0; round < 24; round++)
	{
		for (side *s : { static_cast<side *>(&l), static_cast<side *>(&y) })
		{
			keys(*s, 0);
			s->run(200);
		}
		int shift[32], sens[32], tl[32], sl[32], select[8], volume[2];
		for (int which = 0; which < 2; which++)
			both(VOLUME_REG[which], volume[which] = pick(128));
		for (int ch = 0; ch < 8; ch++)
			both(0x38 + ch, (select[ch] = pick(2)) << 3);
		for (int op = 0; op < 32; op++)
		{
			both(0x60 + op, tl[op] = pick(pick(2) ? 128 : 32));
			both(0xa0 + op, (sens[op] = pick(4)) << 5 | 0x1f);
			both(0xc0 + op, (shift[op] = pick(4)) << 6 | 0x20);
			both(0xe0 + op, (sl[op] = pick(16)) << 4 | 0x0f);
		}
		int const on = pick(256);
		for (side *s : { static_cast<side *>(&l), static_cast<side *>(&y) })
		{
			keys(*s, on);
			s->run(1400);
		}
		std::vector<int> const a = l.sums(), b = y.sums();
		for (int op = 0; op < 32; op++)
		{
			int const ch = op & 7, v = sens[op] ? volume[select[ch]] : 0;
			tally &k = t[(v ? 1 : 0) + (shift[op] ? 2 : 0)];
			bool const on_15 = ((on >> ch) & 1) && sl[op] == 15;
			int const d = std::max(0, std::abs(a[op] - b[op]) - (on_15 ? 31 >> shift[op] : 0));
			k.count++;
			k.off += (d > SUM_TOLERANCE);
			k.worst = std::max(k.worst, d);
			if (s_verbose && d > SUM_TOLERANCE)
				printf("    round %2d op %2d: key %s, TL %3d, D1L %2d, shift %d, sensitivity %d, volume %3d: %4d %4d\n", round, op,
					((on >> ch) & 1) ? "on " : "off", tl[op], sl[op], shift[op], sens[op], v, a[op], b[op]);
		}
	}
	for (tally const &k : t)
		printf("  %-23s: %3d of %3d operators are apart by more than %d (at most %4d)  %s\n", k.name, k.off, k.count, SUM_TOLERANCE, k.worst, judge(k.off == 0));
}

// the two volumes at every sample after each write
// slack: how many steps the two chips may be apart. YM2414-LLE compares a volume with its register
// one sample before the step, but picks the pace at once; so where bit 7 changes on the way, one
// step may go the old way at the new pace
struct scene { const char *name; int first[2]; int samples; int then[2]; int more; int slack; };
static const scene s_scenes[] =
{
	{ "up by 20h, and by 7Fh",             { 0x20, 0x7f }, 1500, { -1, -1 },     0,    0 },
	{ "down to 10h, and to 0",             { 0x10, 0x00 }, 1500, { -1, -1 },     0,    0 },
	{ "up, slow and fast",                 { 0x98, 0x08 }, 3600, { -1, -1 },     0,    0 },
	{ "down, slow",                        { 0x80, 0x80 }, 900,  { -1, -1 },     0,    0 },
	{ "up, and back halfway",              { 0x60, 0xe0 }, 400,  { 0x08, 0x80 }, 1500, 0 },
	{ "the same with the registers swapped", { 0xe0, 0x60 }, 400, { 0x80, 0x08 }, 1500, 0 },
	{ "slow up to 10h, and fast halfway",  { 0x90, 0x90 }, 300,  { 0x10, 0x10 }, 300,  1 },
	{ "up, and back at another pace",      { 0x60, 0xa0 }, 400,  { 0x80, 0x00 }, 1500, 1 },
	{ "the same with the registers swapped", { 0xa0, 0x60 }, 400, { 0x00, 0x80 }, 1500, 1 },
};

static std::vector<std::vector<int>> record(side &s)
{
	std::vector<std::vector<int>> v;
	for (scene const &c : s_scenes)
	{
		std::vector<int> t;
		auto keep = [&]()
		{
			t.push_back(s.volume(0));
			t.push_back(s.volume(1));
		};
		auto watch = [&](int const (&to)[2], int n)
		{
			for (int k = 0; k < n; k++)
			{
				if (k < 2)
					s.begin_write(VOLUME_REG[k], to[k]);
				else
					s.run(1);
				keep();
			}
		};
		watch(c.first, c.samples);
		if (c.more)
			watch(c.then, c.more);
		v.push_back(t);
	}
	return v;
}

static void ramp()
{
	lle_side l;
	l.write(0x15, 1);
	int const count = l.count();
	auto const a = record(l);
	int best = -1, best_lag = 0, best_phase = 0;
	std::vector<int> off;
	std::vector<std::vector<int>> kept;
	for (int phase = -3; phase <= 3; phase++)
	{
		ymfm_side y;
		y.write(0x15, 1);
		set_count(y.chip.m_fm.m_regs, count + phase, 0);
		auto const b = record(y);
		for (int lag = -3; lag <= 3; lag++)
		{
			std::vector<int> o;
			int total = 0;
			for (size_t i = 0; i < a.size(); i++)
			{
				int n = 0;
				for (int k = 6; k < int(a[i].size()) - 6; k++)
					n += (std::abs(a[i][k] - b[i][k + 2 * lag]) > s_scenes[i].slack);
				o.push_back(n);
				total += n;
			}
			if (best < 0 || total < best)
			{
				best = total;
				best_lag = lag;
				best_phase = phase;
				off = o;
				kept = b;
			}
		}
	}
	printf("  compared with the counter of ymfm %+d and %+d samples later\n", best_phase, best_lag);
	for (size_t i = 0; i < a.size() && s_verbose; i++)
		for (int which = 0; which < 2; which++)
			for (int k = 6 + which, n = 0; k < int(a[i].size()) - 6 && n < 12; k += 2)
				if (a[i][k] != kept[i][k + 2 * best_lag] && ++n)
					printf("    %s, $%02X, sample %4d: %4d %4d\n", s_scenes[i].name, VOLUME_REG[which], k / 2, a[i][k], kept[i][k + 2 * best_lag]);
	for (size_t i = 0; i < a.size(); i++)
		printf("  %-35s: apart by more than %d at %4d of %4d  %s\n", s_scenes[i].name, s_scenes[i].slack, off[i], int(a[i].size()) - 12, judge(off[i] == 0));
}

static void mode()
{
	struct step { const char *name; int regs[4]; };
	static const step steps[] =
	{
		{ "$15 = 0, $1E = 40h, $1C = 20h", { 0x15, 0x00, 0x40, 0x20 } },
		{ "$15 = 1, $1E = 40h, $1C = 20h", { 0x15, 0x01, 0x40, 0x20 } },
		{ "$15 = 2, $1E = 00h, $1C = 00h", { 0x15, 0x02, 0x00, 0x00 } },
		{ "$15 = 3, $1E = 08h, $1C = 10h", { 0x15, 0x03, 0x08, 0x10 } },
	};
	lle_side l;
	ymfm_side y;
	for (step const &t : steps)
	{
		for (side *s : { static_cast<side *>(&l), static_cast<side *>(&y) })
		{
			s->write(t.regs[0], t.regs[1]);
			s->write(0x1e, t.regs[2]);
			s->write(0x1c, t.regs[3]);
			s->run(800);
		}
		bool const same = l.volume(0) == y.volume(0) && l.volume(1) == y.volume(1);
		printf("  %s: YM2414-LLE %3d %3d, ymfm %3d %3d  %s\n", t.name, l.volume(0), l.volume(1), y.volume(0), y.volume(1), judge(same));
	}
}

// -999 is silence
static double db(double v) { return v > 0 ? 20 * std::log10(v) : -999; }

static void tail()
{
	lle_side first;
	first.find_cycles();
	for (int keyed = 1; keyed >= 0; keyed--)
		for (int op : OPS)
			for (int shift = 0; shift < 4; shift += keyed ? 1 : 3)
			{
				ymfm_side y;
				lle_side fresh;
				fresh.cycle_of = first.cycle_of;
				lle_side &l = keyed ? first : fresh;
				double full = 8188;
				for (side *s : { static_cast<side *>(&l), static_cast<side *>(&y) })
				{
					plain(*s);
					s->write(0x28, 0x4a);
					s->write(0x60 + op, 0x00);
					if (keyed)
					{
						keys(*s, 1);
						s->run(200);
						if (s == &y)
							full = y.peak(300);
						keys(*s, 0);
					}
					s->write(0xc0 + op, shift << 6 | 0x20);
				}
				l.run(400);
				y.run(4400);
				int const att = l.sums()[op];
				double const want = att >= 1023 ? 0 : full * std::pow(10, -att * 96.0 / 1024 / 20);
				double const got = y.peak(300);
				bool const same = (want == 0 || got == 0) ? want == got : std::fabs(want - got) <= 1 + want / 50;
				printf("  operator %d, shift %d, %s: YM2414-LLE %6.1f dB, ymfm %6.1f dB  %s\n", op / 8 + 1, shift, keyed ? "after a key off" : "never keyed on ",
					db(want / full), db(got / full), judge(same));
			}
}

int main(int argc, char **argv)
{
	struct section { const char *name; void (*run)(); };
	static const section sections[] = { { "sum", sum }, { "ramp", ramp }, { "mode", mode }, { "tail", tail } };
	std::vector<std::string> want;
	for (int i = 1; i < argc; i++)
		if (std::string(argv[i]) == "-v")
			s_verbose = true;
		else
			want.push_back(argv[i]);
	for (std::string const &w : want)
		if (std::none_of(std::begin(sections), std::end(sections), [&](section const &s) { return w == s.name; }))
		{
			printf("unknown section %s\n", w.c_str());
			return 2;
		}
	for (section const &s : sections)
		if (want.empty() || std::find(want.begin(), want.end(), s.name) != want.end())
		{
			printf("%s\n", s.name);
			s.run();
			fflush(stdout);
		}
	printf("%d differ\n", s_differ);
	return s_differ ? 1 : 0;
}
