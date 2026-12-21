// Envelope, vibrato and LFO reset of the wavetable part of ymf278b
// (plan.md §1.7).
//
// usage: awm_probe [damp|reverb|decay|vibrato|lfo|all]
// The envelope is read from the output of a constant waveform, the pitch from
// the addresses the chip fetches, so nothing here depends on ymfm's internals.
// All but decay are judged against values read from recordings of a real
// YMF278B; exits 1 if any of them differs.
//
// damp     DAMP written in each state of the envelope: time from -1 to -11 dB
//          and from -14 to -36 dB. In the attack the level has to stay where
//          it is. The totals to -12 and -48 dB from the decay phase are also
//          compared with the YMF278B manual (256 and 352 samples)
// reverb   speed of the pseudo-reverb, with the rate correction off and on
// decay    for information: speed of D2R, samples of the attack and release
// vibrato  offset added to the F-number in each step of the LFO, by depth and
//          F-number, and the swing of depth 7 by octave
// lfo      bit 5 of 68h: no vibrato and no tremolo while it is set, a cycle
//          from the start once it is cleared, and an LFO that runs on through
//          a key off when it is not touched. Also that a bit set and cleared
//          within one sample restarts the LFO, which was not measured on the chip
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>

#include "ymfm_opl.h"

static constexpr uint32_t BASE = 0x10000, LENGTH = 0x8000;
static constexpr double RATE = 44100.0;

struct measured
{
	int depth, fnum;
	int offset[16];
};

struct whole_cycle
{
	int depth;
	int offset[64];
};

#include "awm_measured.inc"

struct host : ymfm::ymfm_interface
{
	std::vector<uint8_t> mem = std::vector<uint8_t>(0x400000, 0);
	uint32_t last = 0;
	uint8_t ymfm_external_read(ymfm::access_class type, uint32_t address) override
	{
		if (type != ymfm::ACCESS_PCM)
			return 0;
		last = address;
		return mem[address & 0x3fffff];
	}
};

struct voice
{
	int octave = 1, fnum = 0, ar = 15, d1r = 0, dl = 0, d2r = 0, rr = 0, lfo = 0, vib = 0, am = 0, reverb = 0, rc = 15;
};

struct player
{
	host mem;
	ymfm::ymf278b chip{mem};
	ymfm::ymf278b::output_data out;

	explicit player(voice const &v)
	{
		// wave 0: a 16-bit constant, looped as a whole
		uint8_t const head[7] = { uint8_t(0x80 | (BASE >> 16)), uint8_t(BASE >> 8), uint8_t(BASE & 0xff),
			0, 0, uint8_t((0x10000 - LENGTH) >> 8), uint8_t((0x10000 - LENGTH) & 0xff) };
		std::copy(head, head + 7, mem.mem.begin());
		for (uint32_t i = 0; i < LENGTH; i++)
		{
			mem.mem[BASE + 2 * i] = 0x7f;
			mem.mem[BASE + 2 * i + 1] = 0xff;
		}
		chip.reset();
		chip.write_address_hi(0x05);
		chip.write_data(0x03);
		pcm(0x02, 0x00);
		pcm(0xf9, 0x00);
		pcm(0x20, uint8_t((v.fnum & 0x7f) << 1));
		pcm(0x08, 0);
		run(400);
		pcm(0x38, uint8_t(((v.octave & 15) << 4) | (v.reverb << 3) | (v.fnum >> 7)));
		pcm(0x50, 0x01);
		pcm(0x80, uint8_t((v.lfo << 3) | v.vib));
		pcm(0x98, uint8_t((v.ar << 4) | v.d1r));
		pcm(0xb0, uint8_t((v.dl << 4) | v.d2r));
		pcm(0xc8, uint8_t((v.rc << 4) | v.rr));
		pcm(0xe0, uint8_t(v.am));
	}
	void pcm(uint8_t reg, uint8_t data)
	{
		chip.write_address_pcm(reg);
		chip.write_data_pcm(data);
	}
	int sample()
	{
		chip.generate(&out);
		return out.data[4];
	}
	void run(int n)
	{
		while (n--)
			sample();
	}
	// key on with the LFO at the start of its cycle. The bit is held through
	// the key on and then cleared, so this also works on a ymfm that only
	// looks at it at the key on
	void start()
	{
		pcm(0x68, 0xa0);
		run(1);
		pcm(0x68, 0x80);
	}
	// samples until the output is db below full, or -1
	int fall(double full, double db)
	{
		double const level = full * std::pow(10.0, -db / 20.0);
		for (int n = 1; n <= 4000000; n++)
			if (sample() <= level)
				return n;
		return -1;
	}
	// positions the chip advances in n samples
	double advance(int n)
	{
		uint32_t prev = (mem.last - BASE) / 2;
		uint64_t total = 0;
		while (n--)
		{
			sample();
			uint32_t const pos = (mem.last - BASE) / 2;
			total += (pos + LENGTH - prev) % LENGTH;
			prev = pos;
		}
		return double(total);
	}
};

static double full_level()
{
	player p{voice()};
	p.pcm(0x68, 0x80);
	p.run(8);
	return p.sample();
}

static char const *mark(bool ok) { return ok ? "" : "   DIFFERS"; }

static int damp(double full)
{
	int bad = 0;

	// a little short of the level, as the output is rounded down
	static double const db[2] = { 11.99, 47.8 };
	static int const manual[2] = { 256, 352 };
	int at[2];
	bool ok = true;
	for (int k = 0; k < 2; k++)
	{
		voice v;
		v.dl = 15;
		player p{v};
		p.pcm(0x68, 0x80);
		p.run(8);
		p.pcm(0x68, 0xc0);
		at[k] = p.fall(full, db[k]);
		ok = ok && std::abs(at[k] - manual[k]) * 50 <= manual[k];
	}
	printf("damp: samples to -12dB and -48dB from the decay phase  %d %d   (manual: 256 352)%s\n", at[0], at[1], mark(ok));
	bad += !ok;

	// on the chip: 4.73-4.81 ms and 1.29-1.43 ms in every state below
	printf("damp: ms from -1 to -11 dB and from -14 to -36 dB   (real chip: 4.8 and 1.3-1.4)\n");
	static char const *const names[4] = { "decay phase", "D2R phase", "after key off", "with key off" };
	for (int c = 0; c < 4; c++)
	{
		voice v;
		v.dl = (c == 0) ? 15 : 0;
		player p{v};
		p.pcm(0x68, 0x80);
		p.run(4000);
		if (c == 2)
		{
			p.pcm(0x68, 0x00);
			p.run(4000);
		}
		p.pcm(0x68, (c < 2) ? 0xc0 : 0x40);
		p.fall(full, 1.0);
		double const slow = p.fall(full, 11.0) * 1000.0 / RATE;
		p.fall(full, 14.0);
		double const fast = p.fall(full, 36.0) * 1000.0 / RATE;
		ok = std::abs(slow - 4.77) < 0.24 && std::abs(fast - 1.36) < 0.14;
		printf("  %-14s %6.2f %6.2f%s\n", names[c], slow, fast, mark(ok));
		bad += !ok;
	}

	// on the chip: 0.2-0.8 ms, read with a window of 0.6 ms
	{
		voice v;
		v.d2r = 12;
		v.reverb = 1;
		player p{v};
		p.pcm(0x68, 0x80);
		p.run(int(1.2 * RATE));
		double const before = p.sample();
		p.pcm(0x68, 0xc0);
		p.fall(before, 2.0);
		double const ms = p.fall(before, 8.0) * 1000.0 / RATE;
		ok = ms < 0.8;
		printf("  pseudo-reverb: %.2f ms for 6 dB from %.1f dB   (real chip: under 0.8)%s\n", ms,
			20.0 * std::log10(before / full), mark(ok));
		bad += !ok;
	}

	// on the chip: the level stays within 1 dB for the 300 ms that were recorded
	{
		voice v;
		v.ar = 6;
		player p{v};
		p.pcm(0x68, 0x80);
		p.run(int(0.06 * RATE));
		p.pcm(0x68, 0xc0);
		p.run(4);
		double const before = p.sample();
		p.run(int(0.29 * RATE));
		double const after = p.sample();
		double const change = 20.0 * std::log10(std::max(after, 1.0) / before);
		ok = std::abs(change) < 1.0;
		printf("  attack: %.1f dB when written, %+.1f dB after 290 ms   (real chip: no change)%s\n",
			20.0 * std::log10(before / full), change, mark(ok));
		bad += !ok;
	}
	return bad;
}

static int reverb(double full)
{
	int bad = 0;
	printf("reverb: dB/s from -22 to -34 dB   (real chip: 16.0-16.2, with and without rate correction)\n");
	for (int rc : { 15, 5 })
	{
		voice v;
		v.octave = 3;
		v.d2r = 12;
		v.reverb = 1;
		v.rc = rc;
		player p{v};
		p.pcm(0x68, 0x80);
		p.fall(full, 22.0);
		double const speed = 12.0 * RATE / p.fall(full, 34.0);
		bool const ok = std::abs(speed - 16.1) < 0.4;
		printf("  rate correction %2d  %7.2f%s\n", rc, speed, mark(ok));
		bad += !ok;
	}
	return bad;
}

static void decay(double full)
{
	printf("decay: D2R, -6 to -30 dB, rate correction off   (real chip: D2R 4 8.1, D2R 8 129.3)\n");
	for (int rate = 3; rate <= 13; rate++)
	{
		voice v;
		v.d2r = rate;
		player p{v};
		p.pcm(0x68, 0x80);
		p.fall(full, 6.0);
		printf("  D2R %2d  %9.2f dB/s\n", rate, 24.0 * RATE / p.fall(full, 30.0));
	}
	printf("attack: samples from key on to 0.2 dB below full; release: samples from -6 to -30 dB\n");
	for (int rate = 6; rate <= 13; rate++)
	{
		voice a;
		a.ar = rate;
		player p{a};
		p.pcm(0x68, 0x80);
		int n = 0;
		while (p.sample() < full * std::pow(10.0, -0.2 / 20.0) && n < 4000000)
			n++;
		voice r;
		r.rr = rate;
		player q{r};
		q.pcm(0x68, 0x80);
		q.run(8);
		q.pcm(0x68, 0x00);
		q.fall(full, 6.0);
		printf("  rate %2d  attack %6d  release %6d\n", rate, n, q.fall(full, 30.0));
	}
}

// offsets, in units of the F-number, in the first steps of the LFO at speed 0,
// from the ratio to the same note without vibrato, as on the recordings. The
// chip advances at least 2048 * 2^octave positions in a step, which are counted
// whole, so the reading is good to 0.5 / 2^octave units
static std::vector<double> offsets(int depth, int fnum, int octave, int steps)
{
	voice v;
	v.octave = octave;
	v.fnum = fnum;
	player plain{v};
	v.vib = depth;
	player p{v};
	plain.start();
	p.start();
	std::vector<double> r;
	for (int i = 0; i < steps; i++)
	{
		double const d = p.advance(4096);
		r.push_back((1024 + fnum) * (d / plain.advance(4096) - 1.0));
	}
	return r;
}

static int compare(char const *what, int const *want, std::vector<double> const &got, double tol)
{
	int n = 0;
	double worst = 0;
	for (size_t i = 0; i < got.size(); i++)
	{
		n += std::abs(got[i] - want[i]) > tol;
		worst = std::max(worst, std::abs(got[i] - want[i]));
	}
	printf("  %s  steps that differ %2d of %2d, worst %6.2f, first steps", what, n, int(got.size()), worst);
	for (size_t i = 0; i < 16; i += 3)
		printf(" %6.2f", got[i]);
	printf("%s\n", mark(n == 0));
	return n != 0;
}

static int vibrato()
{
	int bad = 0;
	char what[64];
	printf("vibrato: offset to the F-number in steps 0-15, octave +3, against the real chip\n");
	for (measured const &m : s_first_steps)
	{
		snprintf(what, sizeof(what), "depth %d F-number %03X", unsigned(m.depth), unsigned(m.fnum));
		bad += compare(what, m.offset, offsets(m.depth, m.fnum, 3, 16), 0.15);
	}
	printf("vibrato: the whole cycle, F-number 3FF, octave +3\n");
	for (whole_cycle const &m : s_cycles)
	{
		snprintf(what, sizeof(what), "depth %d", m.depth);
		bad += compare(what, m.offset, offsets(m.depth, 0x3ff, 3, 64), 0.15);
	}
	printf("vibrato: depth 7 by octave   (real chip at +3, +1 and -1: 60 at F-number 000, 88 at 200)\n");
	for (int fnum : { 0x000, 0x200 })
		for (int octave = -2; octave <= 4; octave++)
		{
			std::vector<double> const r = offsets(7, fnum, octave, 64);
			double const lo = *std::min_element(r.begin(), r.end()), hi = *std::max_element(r.begin(), r.end());
			double const want = fnum ? 88 : 60, tol = 0.2 + 0.5 / std::pow(2.0, octave);
			bool const ok = std::abs(hi - want) < tol && std::abs(lo + want) < tol;
			printf("  F-number %03X  octave %+d  %+7.2f .. %+7.2f%s\n", unsigned(fnum), octave, lo, hi, mark(ok));
			bad += !ok;
		}
	return bad;
}

static int lfo(double full)
{
	// at speed 1 a step lasts 4096 / 12 samples; depth 7 at F-number 0 moves by 4 a step
	static constexpr double STEP = 4096.0 / 12.0;
	auto const want = [](double samples) {
		int const k = int(samples / STEP) & 63, n = (k & 16) ? 15 - (k & 15) : (k & 15);
		return (k & 32) ? -4 * n : 4 * n;
	};
	// worst difference, in units of the F-number, over one cycle; phase is where the LFO should be,
	// or negative for no vibrato
	auto const worst = [&](player &p, player &plain, double phase) {
		double w = 0;
		for (int i = 0; i < 109; i++)
		{
			double const d = p.advance(200), got = 1024.0 * (d / plain.advance(200) - 1.0);
			double const a = (phase < 0) ? 0 : want(phase + i * 200), b = (phase < 0) ? 0 : want(phase + i * 200 + 199);
			w = std::max(w, std::max(std::min(a, b) - got, got - std::max(a, b)));
		}
		return w;
	};
	int bad = 0;
	// 200 samples at octave +3 read an offset to about 1.3 units
	auto const report = [&](char const *what, double w) {
		bool const ok = w < 2.0;
		printf("  %-46s off by %6.2f%s\n", what, w, mark(ok));
		bad += !ok;
	};

	printf("lfo: vibrato around bit 5 of 68h, against what the real chip does\n");
	voice v;
	v.octave = 3;
	v.lfo = 1;
	player plain{v};
	v.vib = 7;
	plain.pcm(0x68, 0x80);
	plain.run(8);
	{
		player p{v};
		p.pcm(0x68, 0xa0);
		p.run(8);
		report("set from the key on: no vibrato", worst(p, plain, -1));
		p.pcm(0x68, 0x80);
		report("then cleared: from the start of the cycle", worst(p, plain, 0));
		p.run(5000);
		p.pcm(0x68, 0xa0);
		p.run(2);
		report("set while it plays: no vibrato", worst(p, plain, -1));
		p.pcm(0x68, 0x80);
		report("then cleared: from the start of the cycle", worst(p, plain, 0));
	}
	{
		player p{v};
		p.start();
		p.run(20000);
		p.pcm(0x68, 0x00);
		p.run(7000);
		p.pcm(0x68, 0x80);
		p.run(8);
		report("key off and on, bit not touched: it ran on", worst(p, plain, 27008));
	}
	{
		player p{v};
		p.start();
		p.run(20000);
		p.pcm(0x68, 0xa0);
		p.pcm(0x68, 0x80);
		report("set and cleared in a sample (not measured)", worst(p, plain, 0));
	}

	printf("lfo: tremolo at depth 7, speed 7, deepest level in one cycle\n");
	auto const deepest = [&](player &p) {
		int lo = 0x7fffffff;
		for (int i = 0; i < 6300; i++)
			lo = std::min(lo, p.sample());
		return 20.0 * std::log10(lo / full);
	};
	voice t;
	t.lfo = 7;
	t.am = 7;
	player p{t};
	p.pcm(0x68, 0xa0);
	p.run(8);
	double const held = deepest(p);
	p.pcm(0x68, 0x80);
	double const running = deepest(p);
	p.pcm(0x68, 0xa0);
	p.run(2);
	double const again = deepest(p);
	bool const ok = held > -0.2 && again > -0.2 && running < -11.0;
	printf("  set %.1f dB, cleared %.1f dB, set again %.1f dB   (real chip: 0, -11.7, 0)%s\n", held, running, again, mark(ok));
	return bad + !ok;
}

int main(int argc, char **argv)
{
	char const *what = (argc > 1) ? argv[1] : "all";
	bool const all = !strcmp(what, "all");
	double const full = full_level();
	int bad = 0;
	if (all || !strcmp(what, "damp"))
		bad += damp(full);
	if (all || !strcmp(what, "reverb"))
		bad += reverb(full);
	if (all || !strcmp(what, "decay"))
		decay(full);
	if (all || !strcmp(what, "vibrato"))
		bad += vibrato();
	if (all || !strcmp(what, "lfo"))
		bad += lfo(full);
	printf("%d item%s differ%s from the real chip\n", bad, bad == 1 ? "" : "s", bad == 1 ? "s" : "");
	return bad ? 1 : 0;
}
