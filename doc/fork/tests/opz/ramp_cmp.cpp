// The total level ramp of the YM2414 (TL written with bit 7 set, and $00-$07), ymfm vs
// YM2414-LLE.
//
// usage: opz_ramp_cmp [speed|wrap|random|state|all]
//   speed:  one operator, up and down, with $00 = 00-FF, $15 = 0 and 1, and $00 not
//           written: samples per 1/8 step while the level moves, and where it stops
//   wrap:   $00 changed from FF to 00 after 0-240 samples: how long the level waits
//   random: all 32 operators with random speeds, levels and targets, a second target
//           while they move, and a level written with bit 7 clear; compared per sample
//   state:  ymfm only: a state saved while a level moves gives the same sound
// Exit code 1 on a difference.
//
// YM2414-LLE (8f41d04) does not stay at the target: it goes on moving between the target
// and 1/8 step below it. A real YM2414 stops at the target from both sides (measured:
// within 0.02 dB, and no sidebands at the rate of the movement). So YM2414-LLE may be one
// 1/8 step below here, and ymfm has to be at the target. With a target of 00 it even falls
// to 1023, silence, and stays there; a real YM2414 does not. The speeds and the wait of the
// wrap were measured on a real YM2414 as well, and are as in YM2414-LLE.
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <random>
#include <vector>
#include "timer_host.h"

extern "C" {
#include "opz_lle.h"
}

#define private public
#define protected public
#include "ymfm_opz.h"
#undef private
#undef protected

typedef std::vector<int> levels;            // 1/8 steps of the 32 operators in one sample

static int slot_of[32];                     // the cycle that shows each operator
static int failures;

static const char *judge(bool ok)
{
	failures += !ok;
	return ok ? "" : "  <-- differs";
}

struct lle_side
{
	ym2414_t *c;
	int cycle = 0;
	levels now = levels(64);
	std::vector<levels> log;
	lle_side()
	{
		c = static_cast<ym2414_t *>(calloc(1, sizeof(ym2414_t)));
		c->input.n_cs = c->input.n_wr = c->input.n_rd = 1;
		c->input.n_ic = 0;
		cycles(4096);
		c->input.n_ic = 1;
		cycles(64 * 8);
	}
	~lle_side() { free(c); }
	void cycles(int n)
	{
		while (n--)
		{
			OPZLLE_Clock(c, 0);
			OPZLLE_Clock(c, 1);
			now[cycle] = c->ramp_tl_out;
			if (++cycle == 64)
			{
				levels v(32);
				for (int op = 0; op < 32; op++)
					v[op] = now[slot_of[op]];
				log.push_back(v);
				cycle = 0;
			}
		}
	}
	void bus(int a0, int d)
	{
		c->input.a0 = a0;
		c->input.data = d;
		c->input.n_cs = c->input.n_wr = 0;
		cycles(8);
		c->input.n_cs = c->input.n_wr = 1;
		cycles(16);
	}
	// takes 5 samples
	void write(int r, int v)
	{
		bus(0, r);
		bus(1, v);
		cycles(64 * 5 - 48);
	}
	void run(int n) { cycles(64 * n); }
};

struct ymfm_side
{
	timer_host h;
	ymfm::ym2414 chip;
	std::vector<levels> log;
	ymfm_side() : chip(h) { chip.reset(); }
	void poke(int r, int v)
	{
		chip.write(0, uint8_t(r));
		chip.write(1, uint8_t(v));
	}
	void write(int r, int v)
	{
		poke(r, v);
		run(5);
	}
	void run(int n)
	{
		ymfm::ym2414::output_data o;
		while (n--)
		{
			chip.generate(&o, 1);
			levels v(32);
			for (int op = 0; op < 32; op++)
				v[op] = int(chip.m_fm.debug_operator(op)->debug_cache().total_level);
			log.push_back(v);
		}
	}
};

static void find_slots()
{
	lle_side l;
	for (int op = 0; op < 32; op++)
		l.write(0x60 + op, op + 1);
	l.run(2);
	for (int op = 0; op < 32; op++)
	{
		slot_of[op] = -1;
		for (int c = 0; c < 64; c++)
			if (l.now[c] == (op + 1) * 8)
				slot_of[op] = c;
		if (slot_of[op] < 0)
		{
			printf("operator %02X is not seen in YM2414-LLE\n", op);
			exit(2);
		}
	}
}

// samples per change, over the moving part; 0 if it does not move by single 1/8 steps
static double rate(const std::vector<levels> &v, int op, int from, int to)
{
	int first = -1, last = -1, n = 0, end = to * 8 + (to < from ? 1 : -1);
	for (size_t i = 1; i < v.size(); i++)
	{
		int d = v[i][op] - v[i - 1][op];
		if (d == 0)
			continue;
		if (abs(d) != 1)
			return 0;
		if (first < 0)
			first = int(i);
		else
			n++;
		last = int(i);
		if (v[i][op] == end)
			break;
	}
	return n ? double(last - first) / n : 0;
}

template<class Side> static std::vector<levels> glide(int m15, int speed, int from, int to, int samples)
{
	Side s;
	s.write(0x15, m15);
	if (speed >= 0)
		s.write(0x00, speed);
	s.write(0x78, from);
	s.log.clear();
	s.write(0x78, 0x80 | to);
	s.run(samples);
	return s.log;
}

static void speed()
{
	static const struct { int m15, speed, from, to; } scenes[] = {
		{ 1, -1, 0x10, 0x28 }, { 1, -1, 0x28, 0x10 }, { 1, 0x00, 0x10, 0x28 }, { 1, 0x00, 0x28, 0x10 }, { 1, 0x01, 0x10, 0x28 }, { 1, 0x01, 0x28, 0x10 },
		{ 1, 0x0f, 0x10, 0x18 }, { 1, 0x0f, 0x18, 0x10 }, { 1, 0x3f, 0x10, 0x14 }, { 1, 0x3f, 0x14, 0x10 }, { 1, 0xff, 0x10, 0x12 }, { 1, 0xff, 0x12, 0x10 },
		{ 0, 0x0f, 0x10, 0x18 }, { 0, 0x0f, 0x18, 0x10 }, { 1, 0x01, 0x00, 0x7f }, { 1, 0x01, 0x7f, 0x00 } };
	printf("== speed: TL of one operator written with bit 7 set\n");
	for (auto &q : scenes)
	{
		int per = q.speed + 1 + (q.speed < 0), samples = (abs(q.from - q.to) * 8 + 6) * per;
		std::vector<levels> l = glide<lle_side>(q.m15, q.speed, q.from, q.to, samples), y = glide<ymfm_side>(q.m15, q.speed, q.from, q.to, samples);
		double lr = rate(l, 0x18, q.from, q.to), yr = rate(y, 0x18, q.from, q.to);
		int le = l.back()[0x18], ye = y.back()[0x18], to = q.to * 8, below = (to - 1) & 1023;
		char speed[8];
		snprintf(speed, sizeof(speed), q.speed < 0 ? "--" : "%02X", q.speed);
		printf("   $15 = %d, $00 = %s, TL %02X -> %02X: samples per 1/8 step  LLE %.2f  ymfm %.2f; ends at  LLE %d  ymfm %d  (target %d)%s\n",
			q.m15, speed, q.from, q.to, lr, yr, le, ye, to, judge(lr == per && yr == per && (le == to || le == below) && ye == to));
	}
}

// samples from the write of $00 to the first change of the level
template<class Side> static int wait_for(int n)
{
	Side s;
	s.write(0x78, 0x10);
	s.write(0x00, 0xff);
	s.run(n);
	s.write(0x78, 0x80 | 0x28);
	s.log.clear();
	s.write(0x00, 0x00);
	s.run(300);
	for (size_t i = 1; i < s.log.size(); i++)
		if (s.log[i][0x18] != s.log[i - 1][0x18])
			return int(i);
	return -1;
}

static void wrap()
{
	printf("== wrap: $00 = FF -> 00 while the counter is on its way, samples until the level moves\n");
	int bad = 0, lo = 999, hi = -1;
	for (int n = 0; n <= 240; n += 16)
	{
		int l = wait_for<lle_side>(n), y = wait_for<ymfm_side>(n);
		bool ok = l >= 0 && y >= 0 && abs(l - y) <= 2;
		bad += !ok;
		lo = std::min(lo, l);
		hi = std::max(hi, l);
		printf("   after %3d samples:  LLE %3d  ymfm %3d%s\n", n, l, y, ok ? "" : "  <-- differs");
	}
	printf("   LLE waits %d-%d samples; %d of 16 differ%s\n", lo, hi, bad, judge(bad == 0 && hi - lo > 200));
}

static void random_writes()
{
	const int ROUNDS = 40;
	std::mt19937 rnd(1);
	long compared = 0, bad = 0;
	int worst = 0, moving = 0;
	for (int round = 0; round < ROUNDS; round++)
	{
		lle_side l;
		ymfm_side y;
		l.log.clear();
		auto put = [&](int r, int v) { l.write(r, v); y.write(r, v); };
		auto run = [&](int n) { l.run(n); y.run(n); };
		// the speeds differ in magnitude, so that some channels move at once and some hardly do
		for (int ch = 0; ch < 8; ch++)
			put(ch, rnd() & (0xff >> (rnd() % 8)));
		for (int op = 0; op < 32; op++)
			put(0x60 + op, rnd() & 0x7f);
		for (int pass = 0; pass < 2; pass++)
		{
			for (int op = 0; op < 32; op++)
				put(0x60 + op, 0x80 | (1 + rnd() % 127));
			run(rnd() % 1500);
		}
		for (int i = 0; i < 8; i++)
			put(0x60 + (rnd() & 31), rnd() & 0x7f);
		run(20);
		// a write reaches some operators of YM2414-LLE one sample later than others. Where a level
		// turns around, a step of the ramp can fall in between, and go the old way in YM2414-LLE
		// and the new way in ymfm; so can a step of its movement at the target. The two then stay
		// 2/8 step apart until the next target. (The targets are not 00, see above)
		const int STEPS_APART = 2;
		for (size_t i = 3; i + 3 < l.log.size(); i++)
			for (int op = 0; op < 32; op++)
			{
				int lo = 9999, hi = -1;
				for (size_t k = i - 3; k <= i + 3; k++)
				{
					lo = std::min(lo, y.log[k][op]);
					hi = std::max(hi, y.log[k][op]);
				}
				int off = std::max(lo - 1 - STEPS_APART - l.log[i][op], l.log[i][op] - hi - STEPS_APART);
				worst = std::max(worst, off);
				bad += off > 0;
				compared++;
				moving += l.log[i][op] != l.log[i - 1][op];
			}
	}
	printf("== random: 32 operators, %d rounds\n   %ld levels compared (%d of them moving), %ld differ, by up to %d/8 of a step more than allowed%s\n", ROUNDS, compared, moving, bad, std::max(worst, 0), judge(bad == 0 && moving > 1000));
}

static void state()
{
	ymfm_side a, b;
	auto voice = [](ymfm_side &s)
	{
		static const int w[][2] = { { 0x15, 1 }, { 0x0a, 4 }, { 0x20, 0xc7 }, { 0x28, 0x4a }, { 0x30, 1 }, { 0x58, 0x01 }, { 0x98, 0x1f }, { 0xb8, 0 }, { 0xd8, 0 }, { 0xf8, 0x0f }, { 0x78, 0x28 }, { 0x00, 0x05 }, { 0x08, 0x78 }, { 0x20, 0xc7 } };
		for (auto &q : w)
			s.poke(q[0], q[1]);
	};
	voice(a);
	a.run(500);
	a.poke(0x78, 0x80 | 0x08);
	a.run(200);
	std::vector<uint8_t> data;
	ymfm::ymfm_saved_state save(data, true);
	a.chip.save_restore(save);
	ymfm::ymfm_saved_state restore(data, false);
	b.chip.save_restore(restore);
	b.chip.invalidate_caches();
	int bad = 0, peak = 0;
	int before = a.log.back()[0x18];
	for (int i = 0; i < 3000; i++)
	{
		ymfm::ym2414::output_data p, q;
		a.chip.generate(&p, 1);
		b.chip.generate(&q, 1);
		bad += p.data[0] != q.data[0] || p.data[1] != q.data[1];
		peak = std::max(peak, std::max(abs(p.data[0]), abs(p.data[1])));
	}
	a.run(1);
	int after = a.log.back()[0x18];
	printf("== state: saved while a level moves (%d, later %d)\n   %d of 3000 samples differ after restoring, peak %d, %d bytes%s\n", before, after, bad, peak, int(data.size()), judge(bad == 0 && peak > 1000 && before != after));
}

int main(int argc, char **argv)
{
	struct { const char *name; void (*run)(); } const t[] = { { "speed", speed }, { "wrap", wrap }, { "random", random_writes }, { "state", state } };
	const char *what = argc > 1 ? argv[1] : "all";
	find_slots();
	bool found = false;
	for (auto &q : t)
		if (!strcmp(what, "all") || !strcmp(what, q.name))
		{
			q.run();
			found = true;
		}
	if (!found)
	{
		fprintf(stderr, "usage: opz_ramp_cmp [speed|wrap|random|state|all]\n");
		return 2;
	}
	printf("%d checks differ\n", failures);
	return failures != 0;
}
