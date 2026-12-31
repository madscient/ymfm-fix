// YM2414 envelope at key on, ymfm vs YM2414-LLE (upstream issue #80 item 3).
//
// YM2414-LLE puts the envelope at 2560 (of 4095) on a key on unless the attack rate
// is 63 (eg_maxrate), and the attack starts from there; at rate 63 it goes to 0.
//
// usage: opz_eg_cmp [-v] [reverb]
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
// reverb: what the release rate 0, $15 and the reverb rates do to all four operators,
//   after a key off or while the key is held. The levels of each operator 10, 40 and
//   110 ms after the event. The last scenes key some operators on again or rewrite a
//   register LATER_MS after the event, and read the levels after that. Exit code 1 if
//   any differs by more than REVERB_TOLERANCE, except where both are at -90 dB or lower.
//   With the argument "reverb" the tool runs only this section.
// -v also prints both envelopes from 2 samples before to 24 samples after the key on,
//   and every level of the reverb section.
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
// later. The reverb section keys on all four operators on both chips, and reads each
// operator of YM2414-LLE at the cycle of the sample where its level comes out; the
// tool finds these cycles by keying on one operator at a time.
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
	std::vector<std::vector<int>> cycle_levels;   // the same, for each cycle of the sample
	std::vector<int> current = std::vector<int>(SAMPLE_CYCLES);
	bool keep_cycles = false;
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
			current[cycle] = (c->eg_level_l[0] & 4095) / 4;
			if (++cycle == SAMPLE_CYCLES)
			{
				levels.push_back(low / 4);
				if (keep_cycles)
					cycle_levels.push_back(current);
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

static const int REVERB_TOLERANCE = 8;     // 0.75 dB
static const int LATER_MS = 30;            // RR 11 at KC 4A passes -18 dB 11 ms after the key off
static const int REVERB_SILENT = 960;      // -90 dB; ymfm stops at 992 for D1L 15, YM2414-LLE at 1023

static const int WAIT_MS = -1;

// rr, rate: M1 M2 C1 C2 (register order)
struct reverb_scene
{
	const char *what;
	int ch, mode15, ks, d1r, d2r, d1l, shift, start;
	int rr[4], rate[4];
	bool held;
	std::vector<reg> later;   // $08 here keys on exactly the operators of its bits 3-6;
	                          // WAIT_MS runs both chips for that many ms
};

static std::vector<reg> reverb_setup(const reverb_scene &s)
{
	std::vector<reg> w = { { 0x15, s.mode15 }, { 0x0a, 0x04 }, { 0x08, s.ch }, { 0x20 + s.ch, 0x87 } };
	for (int i = 0; i < 4; i++)
	{
		int o = OPS[i] + s.ch;
		w.push_back({ 0x40 + o, 0x01 });
		w.push_back({ 0x40 + o, 0x80 });
		w.push_back({ 0x60 + o, 0x7f });
		w.push_back({ 0x80 + o, s.ks << 6 | 31 });
		w.push_back({ 0xa0 + o, s.d1r });
		w.push_back({ 0xc0 + o, s.d2r });
		w.push_back({ 0xc0 + o, s.shift << 6 | 0x20 | s.start << 3 | s.rate[i] });
		w.push_back({ 0xe0 + o, s.d1l << 4 | s.rr[i] });
	}
	w.push_back({ 0x28 + s.ch, 0x4a });
	w.push_back({ 0x30 + s.ch, 0x01 });
	return w;
}

// the cycle of the sample where the level of an operator of YM2414-LLE comes out
static int find_cycle(int ch, int op)
{
	static const int KEY_BIT[4] = { 0x08, 0x20, 0x10, 0x40 };
	lle_side l;
	for (reg w : setup(31, 0x4a, RR_HOLD))
		l.write(w.r >= 0x20 ? w.r + ch : w.r, w.v);
	l.levels.clear();
	l.keep_cycles = true;
	l.write(0x08, KEY_BIT[op] | ch);
	l.run_to(100);
	int found = -1;
	for (int c = 0; c < SAMPLE_CYCLES; c++)
		if (l.cycle_levels.back()[c] < 512)
			found = c;
	return found;
}

static int reverb_cycle(int ch, int op)
{
	static int cache[8][4];
	if (cache[ch][op] == 0)
		cache[ch][op] = find_cycle(ch, op) + 1;
	return cache[ch][op] - 1;
}

static void reverb_key(ymfm_side &y, const reverb_scene &s, bool on)
{
	y.write(0x08, (on ? 0x78 : 0x00) | s.ch);
	for (int i = 0; i < 4; i++)
	{
		int o = OPS[i] + s.ch;
		y.write(0xc0 + o, s.shift << 6 | 0x20 | s.start << 3 | s.rate[i]);
		y.write(0xe0 + o, s.d1l << 4 | s.rr[i]);
	}
	y.write(0x20 + s.ch, on ? 0xc7 : 0x87);
}

// writes to both chips at the same sample. The $08 write goes to the operators of ymfm
// directly, because an ymfm without the fix of upstream issue #20 cannot key on some
// operators of a channel only, and YM2414-LLE has bits 4 and 5 the other way round
// from a real YM2414B (doc/fork/plan.md 1.2, E8); KEY_BIT is the order of YM2414-LLE
static void write_later(lle_side &l, ymfm_side &y, const reg &w)
{
	static const int KEY_BIT[4] = { 0x08, 0x20, 0x10, 0x40 };
	if (w.r == WAIT_MS)
	{
		l.run_to(l.levels.size() + size_t(w.v * RATE / 1000));
		return;
	}
	y.run_to(l.levels.size());
	l.write(w.r, w.v);
	if (w.r != 0x08)
	{
		y.write(w.r, w.v);
		return;
	}
	int chnum = w.v & 7;
	auto *ch = y.chip.m_fm.debug_channel(chnum);
	uint32_t states = 0;
	for (int k = 0; k < 4; k++)
		if (w.v & KEY_BIT[ch->debug_operator(k)->m_opoffs >> 3])
			states |= 1 << k;
	ch->keyonoff(states, ymfm::KEYON_NORMAL, chnum);
	y.chip.m_fm.m_modified_channels |= 1 << chnum;
}

// returns the number of levels that differ
static int play_reverb(const reverb_scene &s, bool verbose)
{
	static const char *const NAME[4] = { "M1", "M2", "C1", "C2" };
	static const double AT[3] = { 0.010, 0.040, 0.110 };
	lle_side l;
	ymfm_side y;
	for (const reg &w : reverb_setup(s))
	{
		l.write(w.r, w.v);
		y.write(w.r, w.v);
	}
	l.levels.clear();
	l.keep_cycles = true;
	size_t event = 64;
	l.run_to(event);
	y.run_to(event);
	l.write(0x08, 0x78 | s.ch);
	reverb_key(y, s, true);
	if (!s.held)
	{
		event += size_t(0.050 * RATE);
		l.run_to(event);
		y.run_to(event);
		l.write(0x08, s.ch);
		reverb_key(y, s, false);
	}
	if (!s.later.empty())
	{
		l.run_to(event + size_t(LATER_MS * RATE / 1000));
		for (const reg &w : s.later)
			write_later(l, y, w);
		event = l.levels.size();
	}

	int bad = 0, worst = 0;
	std::string text;
	for (double t : AT)
	{
		size_t n = event + size_t(t * RATE);
		l.run_to(n + 1);
		y.run_to(n + 1);
		for (int i = 0; i < 4; i++)
		{
			int cyc = reverb_cycle(s.ch, i);
			if (cyc < 0)
			{
				printf("  %s: no level of %s found in YM2414-LLE\n", s.what, NAME[i]);
				return 1;
			}
			int a = l.cycle_levels[n][cyc], b = -1;
			auto *ch = y.chip.m_fm.debug_channel(s.ch);
			for (int k = 0; k < 4; k++)
				if (int(ch->debug_operator(k)->m_opoffs) == OPS[i] + s.ch)
					b = ch->debug_operator(k)->m_env_attenuation;
			int d = (a >= REVERB_SILENT && b >= REVERB_SILENT) ? 0 : std::abs(a - b);
			worst = std::max(worst, d);
			bool ok = d <= REVERB_TOLERANCE;
			bad += ok ? 0 : 1;
			if (verbose || !ok)
			{
				char line[128];
				snprintf(line, sizeof(line), "    %s %3.0f ms: LLE %4d, ymfm %4d%s\n", NAME[i], t * 1000, a, b, ok ? "" : "  DIFFER");
				text += line;
			}
		}
	}
	printf("  %-66s largest difference %4d  %s\n%s", s.what, worst, bad ? "DIFFER" : "agree", text.c_str());
	fflush(stdout);
	return bad;
}

static int reverb_section(bool verbose)
{
	const reverb_scene scenes[] = {
		// what, ch, $15, KS, D1R, D2R, D1L, EG shift, start, RR, reverb rate, held
		// not channels 6 and 7 with $15 = 3: YM2414-LLE splits them into two halves with
		// their own KC, which ymfm does not have
		{ "RR 0, $15 = 0", 0, 0, 0, 0, 0, 0, 0, 0, { 0, 0, 0, 0 }, { 0, 0, 0, 0 }, false },
		{ "RR 0, $15 = 1", 0, 1, 0, 0, 0, 0, 0, 0, { 0, 0, 0, 0 }, { 0, 0, 0, 0 }, false },
		{ "RR 0, $15 = 2", 0, 2, 0, 0, 0, 0, 0, 0, { 0, 0, 0, 0 }, { 0, 0, 0, 0 }, false },
		{ "RR 0, reverb 3, $15 = 1", 0, 1, 0, 0, 0, 0, 0, 0, { 0, 0, 0, 0 }, { 3, 3, 3, 3 }, false },
		{ "RR 11, reverb 3, $15 = 0", 0, 0, 0, 0, 0, 0, 0, 0, { 11, 11, 11, 11 }, { 3, 3, 3, 3 }, false },
		{ "RR 11, reverb 3, $15 = 1", 0, 1, 0, 0, 0, 0, 0, 0, { 11, 11, 11, 11 }, { 3, 3, 3, 3 }, false },
		{ "RR 11, reverb 3, $15 = 1, from -18 dB", 0, 1, 0, 0, 0, 0, 0, 1, { 11, 11, 11, 11 }, { 3, 3, 3, 3 }, false },
		{ "RR 11, reverb 3, $15 = 1, EG shift 1", 0, 1, 0, 0, 0, 0, 1, 0, { 11, 11, 11, 11 }, { 3, 3, 3, 3 }, false },
		{ "RR 11, reverb 3, $15 = 1, EG shift 1, from -18 dB", 0, 1, 0, 0, 0, 0, 1, 1, { 11, 11, 11, 11 }, { 3, 3, 3, 3 }, false },
		{ "RR 11, reverb 3, $15 = 1, KS 3", 0, 1, 3, 0, 0, 0, 0, 0, { 11, 11, 11, 11 }, { 3, 3, 3, 3 }, false },
		{ "RR 11, reverb 1, $15 = 1", 0, 1, 0, 0, 0, 0, 0, 0, { 11, 11, 11, 11 }, { 1, 1, 1, 1 }, false },
		{ "RR 7, reverb 7, $15 = 1", 0, 1, 0, 0, 0, 0, 0, 0, { 7, 7, 7, 7 }, { 7, 7, 7, 7 }, false },
		{ "C2 RR 15, the others RR 5 and reverb 7, $15 = 1", 0, 1, 0, 0, 0, 0, 0, 0, { 5, 5, 5, 15 }, { 7, 7, 7, 0 }, false },
		{ "C2 RR 1, the others RR 11 and reverb 3, $15 = 1", 0, 1, 0, 0, 0, 0, 0, 0, { 11, 11, 11, 1 }, { 3, 3, 3, 3 }, false },
		{ "C1 RR 1, the others RR 11 and reverb 3, $15 = 1", 0, 1, 0, 0, 0, 0, 0, 0, { 11, 11, 1, 11 }, { 3, 3, 3, 3 }, false },
		{ "channel 0, C2 RR 1, the others RR 11 and reverb 3, $15 = 3", 0, 3, 0, 0, 0, 0, 0, 0, { 11, 11, 11, 1 }, { 3, 3, 3, 3 }, false },
		{ "channel 5, C2 RR 1, the others RR 11 and reverb 3, $15 = 3", 5, 3, 0, 0, 0, 0, 0, 0, { 11, 11, 11, 1 }, { 3, 3, 3, 3 }, false },
		{ "channel 7, C1 RR 1, the others RR 11 and reverb 3, $15 = 1", 7, 1, 0, 0, 0, 0, 0, 0, { 11, 11, 1, 11 }, { 3, 3, 3, 3 }, false },
		{ "held, D1R 23, D1L 15, reverb 0, $15 = 1", 0, 1, 0, 23, 0, 15, 0, 0, { 15, 15, 15, 15 }, { 0, 0, 0, 0 }, true },
		{ "held, D1R 23, D1L 15, reverb 3, $15 = 1", 0, 1, 0, 23, 0, 15, 0, 0, { 15, 15, 15, 15 }, { 3, 3, 3, 3 }, true },
		{ "held, D1R 23, D1L 15, reverb 3, $15 = 0", 0, 0, 0, 23, 0, 15, 0, 0, { 15, 15, 15, 15 }, { 3, 3, 3, 3 }, true },
		{ "held, D1R 23, D1L 15, reverb 3, RR 0, $15 = 1", 0, 1, 0, 23, 0, 15, 0, 0, { 0, 0, 0, 0 }, { 3, 3, 3, 3 }, true },
		{ "held, D2R 23, D1L 0, reverb 3, $15 = 1", 0, 1, 0, 0, 23, 0, 0, 0, { 15, 15, 15, 15 }, { 3, 3, 3, 3 }, true },
		{ "held, D2R 0, D1R 23, D1L 5, reverb 3, $15 = 1", 0, 1, 0, 23, 0, 5, 0, 0, { 15, 15, 15, 15 }, { 3, 3, 3, 3 }, true },
		{ "later: C2 keyed on again", 0, 1, 0, 0, 0, 0, 0, 0, { 11, 11, 11, 11 }, { 3, 3, 3, 3 }, false, { { 0x08, 0x40 } } },
		{ "later: M1 keyed on again", 0, 1, 0, 0, 0, 0, 0, 0, { 11, 11, 11, 11 }, { 3, 3, 3, 3 }, false, { { 0x08, 0x08 } } },
		{ "later: C1 keyed on again", 0, 1, 0, 0, 0, 0, 0, 0, { 11, 11, 11, 11 }, { 3, 3, 3, 3 }, false, { { 0x08, 0x10 } } },
		{ "later: M2 keyed on again", 0, 1, 0, 0, 0, 0, 0, 0, { 11, 11, 11, 11 }, { 3, 3, 3, 3 }, false, { { 0x08, 0x20 } } },
		{ "later: M2 and C2 keyed on again", 0, 1, 0, 0, 0, 0, 0, 0, { 11, 11, 11, 11 }, { 3, 3, 3, 3 }, false, { { 0x08, 0x60 } } },
		{ "later: M1 and C1 keyed on again", 0, 1, 0, 0, 0, 0, 0, 0, { 11, 11, 11, 11 }, { 3, 3, 3, 3 }, false, { { 0x08, 0x18 } } },
		{ "later: M2, C1 and C2 keyed on again", 0, 1, 0, 0, 0, 0, 0, 0, { 11, 11, 11, 11 }, { 3, 3, 3, 3 }, false, { { 0x08, 0x70 } } },
		{ "later: all four keyed on again", 0, 1, 0, 0, 0, 0, 0, 0, { 11, 11, 11, 11 }, { 3, 3, 3, 3 }, false, { { 0x08, 0x78 } } },
		{ "later: EG shift 0 to 1", 0, 1, 0, 0, 0, 0, 0, 0, { 11, 11, 11, 11 }, { 3, 3, 3, 3 }, false, { { 0xc0, 0x63 }, { 0xc8, 0x63 }, { 0xd0, 0x63 }, { 0xd8, 0x63 } } },
		{ "later: EG shift 0 to 3", 0, 1, 0, 0, 0, 0, 0, 0, { 11, 11, 11, 11 }, { 3, 3, 3, 3 }, false, { { 0xc0, 0xe3 }, { 0xc8, 0xe3 }, { 0xd0, 0xe3 }, { 0xd8, 0xe3 } } },
		{ "later: EG shift 1 to 0", 0, 1, 0, 0, 0, 0, 1, 0, { 11, 11, 11, 11 }, { 3, 3, 3, 3 }, false, { { 0xc0, 0x23 }, { 0xc8, 0x23 }, { 0xd0, 0x23 }, { 0xd8, 0x23 } } },
		{ "later: start -12 dB to -18 dB", 0, 1, 0, 0, 0, 0, 0, 0, { 11, 11, 11, 11 }, { 3, 3, 3, 3 }, false, { { 0xc0, 0x2b }, { 0xc8, 0x2b }, { 0xd0, 0x2b }, { 0xd8, 0x2b } } },
		// while bit 0 of $15 is clear, YM2414-LLE takes a $C0 write with bit 5 set as D2R and
		// DT2, so the reverb rates have to be written before
		{ "later: $15 = 0, RR 11, C2 keyed on again, $15 = 1", 0, 1, 0, 0, 0, 0, 0, 0, { 4, 4, 4, 4 }, { 3, 3, 3, 3 }, false, { { 0x15, 0x00 }, { 0xe0, 0x0b }, { 0xe8, 0x0b }, { 0xf0, 0x0b }, { 0xf8, 0x0b }, { WAIT_MS, 30 }, { 0x08, 0x40 }, { 0x15, 0x01 } } },
		{ "later: C2 keyed on again before it is down, RR 5", 0, 1, 0, 0, 0, 0, 0, 0, { 11, 11, 11, 5 }, { 3, 3, 3, 3 }, false, { { 0x08, 0x40 } } },
		{ "later: key off after the reverb of a held note, EG shift 0 to 3", 0, 1, 0, 23, 0, 15, 0, 0, { 11, 11, 11, 11 }, { 3, 3, 3, 3 }, true, { { 0x08, 0x00 }, { 0xc0, 0xe3 }, { 0xc8, 0xe3 }, { 0xd0, 0xe3 }, { 0xd8, 0xe3 } } },
	};
	printf("== reverb (all four operators, KC 4A; levels in ymfm units)\n");
	int bad = 0, n = 0;
	for (const reverb_scene &s : scenes)
	{
		bad += play_reverb(s, verbose) ? 1 : 0;
		n++;
	}
	printf("reverb scenes that differ: %d of %d\n", bad, n);
	return bad;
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
	bool verbose = false, reverb_only = false;
	for (int i = 1; i < argc; i++)
	{
		if (strcmp(argv[i], "-v") == 0)
			verbose = true;
		else if (strcmp(argv[i], "reverb") == 0)
			reverb_only = true;
		else
		{
			fprintf(stderr, "usage: opz_eg_cmp [-v] [reverb]\n");
			return 2;
		}
	}
	if (reverb_only)
		return reverb_section(verbose) ? 1 : 0;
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

	bad += reverb_section(verbose);
	return bad ? 1 : 0;
}
