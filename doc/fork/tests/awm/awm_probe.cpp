// Envelope speed and vibrato depth of the wavetable part of ymf278b
// (plan.md §1.7 R and S).
//
// usage: awm_probe [damp|decay|vibrato|all]
// The envelope is read from the output of a constant waveform, the pitch from
// the addresses the chip fetches, so nothing here depends on ymfm's internals.
//
// damp     samples until the level has fallen by 12 and 48 dB after DAMP is
//          set, once during the decay phase and once during the D2R phase.
//          The first is judged against the times of the YMF278B manual (256
//          and 352 samples); exits 1 if it is off by more than 2%. The second
//          is for information.
// decay    for information: speed of D2R, samples of the attack and release
// vibrato  for information: swing in cents at depth 7, by octave and F-number.
//          The swing of the real chip is not settled.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>

#include "ymfm_opl.h"

static constexpr uint32_t BASE = 0x10000, LENGTH = 0x8000;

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
	int octave = 1, fnum = 0, ar = 15, d1r = 0, dl = 0, d2r = 0, rr = 0, lfo = 0, vib = 0;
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
		pcm(0x38, uint8_t(((v.octave & 15) << 4) | (v.fnum >> 7)));
		pcm(0x50, 0x01);
		pcm(0x80, uint8_t((v.lfo << 3) | v.vib));
		pcm(0x98, uint8_t((v.ar << 4) | v.d1r));
		pcm(0xb0, uint8_t((v.dl << 4) | v.d2r));
		pcm(0xc8, uint8_t(0xf0 | v.rr));
		pcm(0xe0, 0);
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
	// samples until the output is db below full, or -1
	int fall(double full, double db)
	{
		double const level = full * std::pow(10.0, -db / 20.0);
		for (int n = 1; n <= 4000000; n++)
			if (sample() <= level)
				return n;
		return -1;
	}
};

static double full_level()
{
	player p{voice()};
	p.pcm(0x68, 0x80);
	p.run(8);
	return p.sample();
}

static int damp(double full)
{
	static int const manual[2] = { 256, 352 };
	// a little short of the level, as the output is rounded down
	static double const db[2] = { 11.99, 47.8 };
	int bad = 0;
	printf("damp: samples to -12dB and -48dB\n");
	for (int d2r_phase = 0; d2r_phase < 2; d2r_phase++)
	{
		int at[2];
		for (int k = 0; k < 2; k++)
		{
			voice v;
			v.dl = d2r_phase ? 0 : 15;
			player p{v};
			p.pcm(0x68, 0x80);
			p.run(8);
			p.pcm(0x68, 0xc0);
			at[k] = p.fall(full, db[k]);
			if (!d2r_phase && std::abs(at[k] - manual[k]) * 50 > manual[k])
				bad++;
		}
		printf("  set during %s  %4d %4d%s\n", d2r_phase ? "D2R  " : "decay", at[0], at[1],
			d2r_phase ? "" : "   (manual: 256 352)");
	}
	printf("  %s\n", bad ? "differs from the manual" : "agrees with the manual");
	return bad;
}

static void decay(double full)
{
	printf("decay: D2R, -6 to -30 dB, rate correction off\n");
	for (int rate = 3; rate <= 13; rate++)
	{
		voice v;
		v.d2r = rate;
		player p{v};
		p.pcm(0x68, 0x80);
		p.fall(full, 6.0);
		printf("  D2R %2d  %9.2f dB/s\n", rate, 24.0 * 44100.0 / p.fall(full, 30.0));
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

// positions the chip advances in n samples
static double advance(player &p, int n)
{
	uint32_t prev = (p.mem.last - BASE) / 2;
	uint64_t total = 0;
	while (n--)
	{
		p.sample();
		uint32_t const pos = (p.mem.last - BASE) / 2;
		total += (pos + LENGTH - prev) % LENGTH;
		prev = pos;
	}
	return double(total);
}

static void vibrato()
{
	printf("vibrato: depth 7, LFO speed 0, cents against no vibrato\n");
	static int const fnums[2] = { 0x000, 0x200 };
	for (int fnum : fnums)
		for (int octave = -2; octave <= 4; octave++)
		{
			voice v;
			v.octave = octave;
			v.fnum = fnum;
			player plain{v};
			v.vib = 7;
			player p{v};
			double lo = 1e9, hi = -1e9;
			plain.pcm(0x68, 0xa0);
			p.pcm(0x68, 0xa0);
			plain.run(8);
			p.run(8);
			for (int w = 0; w < 64; w++)
			{
				double const cents = 1200.0 * std::log2(advance(p, 4096) / advance(plain, 4096));
				lo = std::min(lo, cents);
				hi = std::max(hi, cents);
			}
			printf("  F-number %03X  octave %+d  %+7.1f .. %+7.1f\n", unsigned(fnum), octave, lo, hi);
		}
}

int main(int argc, char **argv)
{
	char const *what = (argc > 1) ? argv[1] : "all";
	bool const all = !strcmp(what, "all");
	double const full = full_level();
	int bad = 0;
	if (all || !strcmp(what, "damp"))
		bad = damp(full);
	if (all || !strcmp(what, "decay"))
		decay(full);
	if (all || !strcmp(what, "vibrato"))
		vibrato();
	return bad ? 1 : 0;
}
