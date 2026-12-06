// YM2414 envelope at key on, ymfm vs YM2414-LLE (upstream issue #80 item 3).
//
// YM2414-LLE puts the envelope at 2560 (of 4095) on a key on unless the attack rate
// is 63 (eg_maxrate), and the attack starts from there; at rate 63 it goes to 0.
//
// usage: opz_eg_cmp [-v]
// Two scenes per setting:
//   silence: key on from silence
//   rekey:   key on with AR 31, key off with RR 4 at 200 ms, key on again with the
//            setting's AR 150 ms later (the re-key test of #80)
// reset: the settings that show the start of the attack without the attack itself.
//   AR 0 (the attack never moves): the level 16 samples after the key on
//   AR 31 at KC 4A (rate 63): the level 4 samples after the key on
//   AR 31 at KC 0E (rate 62): whether the level is still above 0 4 samples after
//                             the key on (YM2414-LLE takes about 35 samples)
//   Exit code 1 if any of these differs.
// attack: for reference, AR 8 to 30 from silence; the samples from the key on until
//   the level reaches 0, and ymfm / YM2414-LLE.
// release: for reference, RR 5 to 15 after a key off at 0 dB (AR 31, held 50 ms); the
//   samples from the key off until the level reaches 256, and ymfm / YM2414-LLE.
// -v also prints both envelopes from 2 samples before to 24 samples after the key on.
//
// Levels are ymfm's attenuation units (10 bits, 0.09375 dB). YM2414-LLE's envelope is
// 12 bits; it is divided by 4 (its sustain level compares level >> 6 with SL << 1,
// where ymfm compares attenuation >> 4).
// Channel 0 gets the same settings on all four operators. YM2414-LLE keys on one
// operator only, so that the lowest value of eg_level_l (which holds one slot at a
// time) over a sample period is that operator's: the other slots stay at 4095.
// ymfm keys on all four, and operator 0 is read. YM2414-LLE needs only the $08 write
// to key on and off. ymfm gets $08, $E0-$FF of the channel and $20 with bit 6, so the
// tool also runs on an ymfm without the fix of upstream issue #20, which keys on with
// bit 6 of $20 and restores $E0-$FF from a preset memory on a $08 write. Both chips
// get the key on at the same sample; YM2414-LLE's write takes effect about 2 samples
// later.
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <algorithm>
#include <string>
#include <vector>

extern "C" {
#include "opz_lle.h"
}

#define private public
#define protected public
#include "ymfm_opz.h"
#undef private
#undef protected

static const int OPS[4] = { 0x00, 0x08, 0x10, 0x18 };
static const int SAMPLE_CYCLES = 64;
static const double RATE = 3579545.0 / 64.0;
static const int RR_HOLD = 0x0f, RR_REKEY = 0x04;

struct reg { int r, v; };

// channel 0 with the given AR; D1R 0 and D1L 0, so it holds at 0 dB
static std::vector<reg> setup(int ar, int kc, int rr)
{
	std::vector<reg> w = { { 0x15, 0x01 }, { 0x0a, 0x04 }, { 0x08, 0x00 }, { 0x20, 0x87 } };
	for (int o : OPS)
	{
		w.push_back({ 0x40 + o, 0x01 });                  // DT1 0, MUL 1
		w.push_back({ 0x40 + o, 0x80 });                  // waveform 0, FINE 0
		w.push_back({ 0x60 + o, 0x7f });
		w.push_back({ 0x80 + o, ar });                    // KS 0
		w.push_back({ 0xa0 + o, 0x00 });
		w.push_back({ 0xc0 + o, 0x00 });
		w.push_back({ 0xc0 + o, 0x20 });                  // EG shift 0, reverb 0
		w.push_back({ 0xe0 + o, rr });                    // D1L 0
	}
	w.push_back({ 0x28, kc });
	w.push_back({ 0x30, 0x01 });
	return w;
}

struct lle_side
{
	ym2414_t *c;
	std::vector<int> levels;   // one per sample, ymfm units
	int cycle = 0, low = 4095;
	lle_side()
	{
		c = static_cast<ym2414_t *>(calloc(1, sizeof(ym2414_t)));
		c->input.n_cs = 1;
		c->input.n_wr = 1;
		c->input.n_rd = 1;
		c->input.n_ic = 0;
		cycles(4096);
		c->input.n_ic = 1;
		cycles(64 * 8);
	}
	~lle_side() { free(c); }
	void cycles(int n)
	{
		for (int i = 0; i < n; i++)
		{
			OPZLLE_Clock(c, 0);
			low = std::min(low, c->eg_level_l[0] & 4095);
			OPZLLE_Clock(c, 1);
			low = std::min(low, c->eg_level_l[0] & 4095);
			if (++cycle == SAMPLE_CYCLES)
			{
				levels.push_back(low / 4);
				cycle = 0;
				low = 4095;
			}
		}
	}
	void bus(int a0, int d)
	{
		c->input.a0 = a0;
		c->input.data = d;
		c->input.n_cs = 0;
		c->input.n_wr = 0;
		cycles(8);
		c->input.n_cs = 1;
		c->input.n_wr = 1;
		cycles(16);
	}
	void write(int r, int v)
	{
		bus(0, r);
		bus(1, v);
		cycles(256);
	}
	void key(bool on) { write(0x08, on ? 0x08 : 0x00); }
	void run_to(size_t n) { while (levels.size() < n) cycles(1); }
};

struct ymfm_side
{
	ymfm::ymfm_interface intf;
	ymfm::ym2414 chip;
	std::vector<int> levels;
	ymfm_side() : chip(intf) { chip.reset(); }
	void write(int r, int v)
	{
		chip.write(0, uint8_t(r));
		chip.write(1, uint8_t(v));
	}
	void key(bool on, int rr)
	{
		write(0x08, on ? 0x78 : 0x00);
		for (int o : OPS)
			write(0xe0 + o, rr);
		write(0x20, on ? 0xc7 : 0x87);
	}
	void run_to(size_t n)
	{
		ymfm::ym2414::output_data o;
		auto *op = chip.m_fm.debug_channel(0)->debug_operator(0);
		while (levels.size() < n)
		{
			chip.generate(&o, 1);
			levels.push_back(op->m_env_attenuation);
		}
	}
};

struct run
{
	std::vector<int> lle, ymfm;
	size_t on;
};

// runs one scene and returns both envelopes and the sample of the key on
static run play(int ar, int kc, bool rekey, double seconds)
{
	const size_t T_FIRST = 64;
	const size_t T_OFF = T_FIRST + size_t(0.200 * RATE);
	const size_t T_ON = T_OFF + size_t(0.150 * RATE);
	lle_side l;
	ymfm_side y;
	int rr = rekey ? RR_REKEY : RR_HOLD;
	for (const reg &w : setup(rekey ? 31 : ar, kc, rr))
	{
		l.write(w.r, w.v);
		y.write(w.r, w.v);
	}
	l.levels.clear();
	l.run_to(T_FIRST);
	y.run_to(T_FIRST);
	l.key(true);
	y.key(true, rr);
	size_t on = T_FIRST;
	if (rekey)
	{
		l.run_to(T_OFF);
		y.run_to(T_OFF);
		l.key(false);
		y.key(false, rr);
		// the attack rate does not act during the release; set it now so that
		// YM2414-LLE's write time does not delay the key on
		for (int o : OPS)
		{
			l.write(0x80 + o, ar);
			y.write(0x80 + o, ar);
		}
		l.run_to(T_ON);
		y.run_to(T_ON);
		l.key(true);
		y.key(true, rr);
		on = T_ON;
	}
	size_t end = on + size_t(seconds * RATE);
	l.run_to(end);
	y.run_to(end);
	return { l.levels, y.levels, on };
}

// key on with AR 31, key off after 50 ms with the given RR; returns both envelopes
// and the sample of the key off
static run play_release(int rr, int kc, double seconds)
{
	const size_t T_FIRST = 64;
	const size_t T_OFF = T_FIRST + size_t(0.050 * RATE);
	lle_side l;
	ymfm_side y;
	for (const reg &w : setup(31, kc, rr))
	{
		l.write(w.r, w.v);
		y.write(w.r, w.v);
	}
	l.levels.clear();
	l.run_to(T_FIRST);
	y.run_to(T_FIRST);
	l.key(true);
	y.key(true, rr);
	l.run_to(T_OFF);
	y.run_to(T_OFF);
	l.key(false);
	y.key(false, rr);
	size_t end = T_OFF + size_t(seconds * RATE);
	l.run_to(end);
	y.run_to(end);
	return { l.levels, y.levels, T_OFF };
}

static void dump(const run &r)
{
	printf("      from 2 samples before the key on, LLE/ymfm:");
	for (size_t i = r.on - 2; i < r.on + 24; i++)
		printf(" %d/%d", r.lle[i], r.ymfm[i]);
	printf("\n");
}

static int first_zero(const std::vector<int> &lv, size_t on)
{
	for (size_t i = on; i < lv.size(); i++)
		if (lv[i] == 0)
			return int(i - on);
	return -1;
}

int main(int argc, char *argv[])
{
	bool verbose = argc > 1 && strcmp(argv[1], "-v") == 0;
	int bad = 0;

	printf("== reset (levels in ymfm units; LLE's 2560 is 640)\n");
	struct check { const char *what; int ar, kc; };
	const check checks[] = {
		{ "AR 0, level 16 samples after the key on", 0, 0x4a },
		{ "AR 31 KC 4A (rate 63), level 4 samples after the key on", 31, 0x4a },
		{ "AR 31 KC 0E (rate 62), above 0 4 samples after the key on", 31, 0x0e },
	};
	for (int k = 0; k < 3; k++)
	{
		const check &c = checks[k];
		printf("%s\n", c.what);
		for (int sc = 0; sc < 2; sc++)
		{
			bool rekey = sc == 1;
			run r = play(c.ar, c.kc, rekey, 0.05);
			size_t at = r.on + (k == 0 ? 16 : 4);
			int a = r.lle[at], b = r.ymfm[at];
			bool ok = (k == 2) ? ((a > 0) == (b > 0)) : (a == b);
			bad += ok ? 0 : 1;
			printf("  %-7s before %4d/%4d  after LLE %4d, ymfm %4d  %s\n", rekey ? "rekey" : "silence",
				r.lle[r.on - 1], r.ymfm[r.on - 1], a, b, ok ? "agree" : "DIFFER");
			if (verbose)
				dump(r);
		}
	}
	printf("reset checks that differ: %d\n", bad);

	printf("== attack from silence, for reference: samples from the key on to level 0\n");
	for (int ar : { 8, 12, 16, 20, 24, 28, 30 })
	{
		run r = play(ar, 0x4a, false, ar <= 8 ? 1.0 : 0.3);
		int a = first_zero(r.lle, r.on), b = first_zero(r.ymfm, r.on);
		printf("  AR %2d KC 4A: LLE %6d  ymfm %6d  ymfm/LLE %.3f\n", ar, a, b, a > 0 ? double(b) / a : 0.0);
		if (verbose)
			dump(r);
	}

	printf("== release from 0 dB, for reference: samples from the key off to level 256\n");
	for (int rr : { 5, 7, 9, 11, 13, 15 })
	{
		run r = play_release(rr, 0x4a, rr == 5 ? 6.0 : rr == 7 ? 3.0 : 1.0);
		auto reach = [&](const std::vector<int> &lv) {
			for (size_t i = r.on; i < lv.size(); i++)
				if (lv[i] >= 256)
					return int(i - r.on);
			return -1;
		};
		int a = reach(r.lle), b = reach(r.ymfm);
		printf("  RR %2d KC 4A: LLE %6d  ymfm %6d  ymfm/LLE %.3f\n", rr, a, b, a > 0 ? double(b) / a : 0.0);
	}
	return bad ? 1 : 0;
}
