// YM2420 (OPLL2) register layout, ymfm vs Nuked-OPLL and vs ymfm's own YM2413.
//
// usage: opll2_reg_cmp [-v]
//   decode: the block and F-number of a channel after writes of $1x and $2x, against
//        Nuked-OPLL's YM2420. Channel 0 takes all 65536 pairs in both write orders,
//        channels 1 to 8 take 4096 random writes each. Also the sustain bit.
//   pitch: two notes written as literal register values, taken by hand from the
//        published table ($1x: block in D7-D5, F-number bits 8-4; $2x: SUS D5, KEY D4,
//        F-number bits 3-0), and the frequency of the sound against
//        F-number * 2^block * (clock / 72) / 2^19.
//   stream: random writes to all registers on a ym2420, next to a ym2413 that gets the
//        same settings in its own layout; every sample has to be the same. In the
//        middle the ym2420 is saved and restored into a new one, which has to go on
//        with the same samples.
//
// Each section also runs a control that has to fail: the YM2413 given the YM2420's
// register values. Exit code 1 if a comparison fails or a control passes.
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <random>
#include <vector>

extern "C" {
#include "opll.h"
}

#include "ymfm_opl.h"

static const double RATE = 3579545.0 / 72;
static bool s_verbose = false;

struct nuked_opll2
{
	opll_t c;

	nuked_opll2() { OPLL_Reset(&c, opll_type_ym2420); samples(4); }
	void samples(int n)
	{
		int32_t b[2];
		for (int i = 0; i < n * 18; i++)
			OPLL_Clock(&c, b);
	}
	// a register write takes effect when its slot comes round, within a sample
	void write(int reg, int val)
	{
		OPLL_Write(&c, 0, uint8_t(reg));
		samples(1);
		OPLL_Write(&c, 1, uint8_t(val));
		samples(2);
	}
	uint32_t block_freq(int ch) const { return (uint32_t(c.block[ch]) << 9) | c.fnum[ch]; }
	uint32_t sustain(int ch) const { return c.son[ch]; }
};

template<class Chip>
struct ymfm_side : Chip
{
	ymfm_side(ymfm::ymfm_interface &intf) : Chip(intf) { this->reset(); }
	void set(int reg, int val)
	{
		this->write(0, uint8_t(reg));
		this->write(1, uint8_t(val));
	}
	uint32_t block_freq(int ch) { return this->m_fm.regs().ch_block_freq(ch); }
	uint32_t sustain(int ch) { return this->m_fm.regs().ch_sustain(ch); }
};

static ymfm::ymfm_interface s_intf;

template<class Chip>
static uint32_t decode_mismatches(uint32_t &checks)
{
	uint32_t bad = 0;
	checks = 0;
	nuked_opll2 n;
	ymfm_side<Chip> y(s_intf);
	auto write = [&](int reg, int val) { n.write(reg, val); y.set(reg, val); };
	auto check = [&](int ch) {
		checks++;
		if (n.block_freq(ch) != y.block_freq(ch) || n.sustain(ch) != y.sustain(ch))
		{
			if (s_verbose && bad < 8)
				printf("      ch %d: Nuked block %u F-number %03X, ymfm block %u F-number %03X\n", ch,
					n.block_freq(ch) >> 9, n.block_freq(ch) & 0x1ff, y.block_freq(ch) >> 9, y.block_freq(ch) & 0x1ff);
			bad++;
		}
	};
	for (int first = 0; first < 2; first++)
		for (int a = 0; a < 256; a++)
		{
			write(first ? 0x20 : 0x10, a);
			for (int b = 0; b < 256; b++)
			{
				write(first ? 0x10 : 0x20, b);
				check(0);
			}
		}
	std::mt19937 rng(2420);
	for (int i = 0; i < 8 * 4096; i++)
	{
		int ch = 1 + i % 8;
		write(((rng() & 1) ? 0x10 : 0x20) + ch, rng() & 0xff);
		check(ch);
	}
	return bad;
}

// the frequency of a held sine on channel 0, from its rising zero crossings over a second
template<class Chip>
static double pitch(int r10, int r20)
{
	ymfm_side<Chip> y(s_intf);
	const int patch[8] = { 0x21, 0x21, 0x3f, 0x00, 0xf0, 0xf0, 0x00, 0x0f };
	for (int i = 0; i < 8; i++)
		y.set(i, patch[i]);
	y.set(0x30, 0x00);
	y.set(0x10, r10);
	y.set(0x20, r20);
	double first = -1, last = -1;
	int count = 0, prev = 0;
	for (int t = 0; t < int(RATE); t++)
	{
		typename Chip::output_data o;
		y.generate(&o, 1);
		int v = o.data[0];
		if (t > 100 && prev < 0 && v >= 0)
		{
			last = t - double(v) / (v - prev);
			if (first < 0)
				first = last;
			else
				count++;
		}
		prev = v;
	}
	return count ? RATE * count / (last - first) : 0;
}

struct stream_result { uint64_t samples, loud, differ, restored_differ; };

// convert says whether the ym2413 gets its own layout or the raw values
static stream_result stream(uint32_t seed, bool convert)
{
	stream_result r = { 0, 0, 0, 0 };
	std::mt19937 rng(seed);
	// one interface per chip: ymfm sends $3F through it, to the chip made last
	ymfm::ymfm_interface host[3];
	ymfm_side<ymfm::ym2420> a(host[0]), c(host[1]);
	ymfm_side<ymfm::ym2413> b(host[2]);
	int hi[9] = { 0 }, lo[9] = { 0 };
	bool restored = false;
	const int WRITES = 3000;
	for (int i = 0; i < WRITES; i++)
	{
		int kind = rng() % 16, ch = rng() % 9, val = rng() & 0xff, reg;
		if (kind < 5)
			reg = 0x10 + ch;
		else if (kind < 11)
			reg = 0x20 + ch;
		else if (kind < 13)
			reg = 0x30 + ch;
		else if (kind < 15)
			reg = rng() % 8;
		else
			reg = rng() & 0x3f;
		if (reg == 0x0f)
			val = 0;
		if (reg >= 0x30 && reg <= 0x38)
			val &= 0xf3;
		a.set(reg, val);
		if (restored)
			c.set(reg, val);

		// the addresses past the 9th channel reach channels 0-6
		int area = reg & 0x30, chan = (reg & 0x0f) % 9;
		if (convert && (area == 0x10 || area == 0x20))
		{
			(area == 0x10 ? hi : lo)[chan] = val;
			int block = hi[chan] / 32;
			int fnum = (hi[chan] % 32) * 16 + lo[chan] % 16;
			int flags = lo[chan] & 0xf0;
			b.set(0x10 + chan, fnum % 256);
			b.set(0x20 + chan, flags + block * 2 + fnum / 256);
		}
		else
			b.set(reg, val);

		if (i == WRITES / 2)
		{
			std::vector<uint8_t> buffer;
			ymfm::ymfm_saved_state save(buffer, true);
			a.save_restore(save);
			ymfm::ymfm_saved_state load(buffer, false);
			c.save_restore(load);
			restored = true;
		}
		for (int n = rng() % 60; n > 0; n--)
		{
			ymfm::ym2420::output_data oa, oc;
			ymfm::ym2413::output_data ob;
			a.generate(&oa, 1);
			b.generate(&ob, 1);
			r.samples++;
			r.loud += (oa.data[0] != 0 || oa.data[1] != 0);
			r.differ += (oa.data[0] != ob.data[0] || oa.data[1] != ob.data[1]);
			if (restored)
			{
				c.generate(&oc, 1);
				r.restored_differ += (oa.data[0] != oc.data[0] || oa.data[1] != oc.data[1]);
			}
		}
	}
	return r;
}

int main(int argc, char **argv)
{
	s_verbose = (argc > 1 && strcmp(argv[1], "-v") == 0);
	bool ok = true;
	auto judge = [&](bool good) { ok &= good; return good ? "ok" : "WRONG"; };

	uint32_t checks;
	uint32_t bad = decode_mismatches<ymfm::ym2420>(checks);
	printf("decode   ym2420: %u of %u differ from Nuked-OPLL's YM2420  %s\n", bad, checks, judge(bad == 0));
	bad = decode_mismatches<ymfm::ym2413>(checks);
	printf("         control, ym2413: %u of %u differ  %s\n", bad, checks, judge(bad > checks / 2));

	static const struct { int r10, r20, block, fnum; } notes[] = {
		{ 0x92, 0x12, 4, 290 },    // 100 10010, .. 0 1 0010
		{ 0x55, 0x19, 2, 345 },    // 010 10101, .. 0 1 1001
	};
	for (auto &n : notes)
	{
		double want = n.fnum * std::pow(2.0, n.block) * RATE / 524288;
		double got = pitch<ymfm::ym2420>(n.r10, n.r20), other = pitch<ymfm::ym2413>(n.r10, n.r20);
		printf("pitch    $10=%02X $20=%02X: block %d F-number %d is %.2f Hz, ym2420 %.2f Hz  %s; control, ym2413 %.2f Hz  %s\n",
			n.r10, n.r20, n.block, n.fnum, want, got, judge(std::fabs(got / want - 1) < 0.001),
			other, judge(std::fabs(other / want - 1) > 0.05));
	}

	stream_result sum = { 0, 0, 0, 0 }, raw = { 0, 0, 0, 0 };
	for (uint32_t seed = 1; seed <= 12; seed++)
	{
		stream_result r = stream(seed, true);
		sum.samples += r.samples; sum.loud += r.loud; sum.differ += r.differ; sum.restored_differ += r.restored_differ;
		r = stream(seed, false);
		raw.samples += r.samples; raw.differ += r.differ;
	}
	printf("stream   %llu samples (%llu not silent): %llu differ from ym2413, %llu differ after save and restore  %s\n",
		(unsigned long long)sum.samples, (unsigned long long)sum.loud, (unsigned long long)sum.differ,
		(unsigned long long)sum.restored_differ, judge(sum.loud > sum.samples / 2 && sum.differ == 0 && sum.restored_differ == 0));
	printf("         control, ym2413 with the raw values: %llu of %llu differ  %s\n",
		(unsigned long long)raw.differ, (unsigned long long)raw.samples, judge(raw.differ > raw.samples / 2));
	return ok ? 0 : 1;
}
