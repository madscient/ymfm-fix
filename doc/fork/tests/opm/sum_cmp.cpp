// The sum of the 32 operators of the YM2151, YM2164 and YM2414 when it is too big for the DAC.
//
// usage: opm_sum_cmp [-v]
// 1 to 31 operators play the same sine in phase, at two total levels. The expected output is made
// from the output of one operator, by the rule that Nuked-OPM has: the sum has 18 bits and goes
// around, and what is left is clamped to 16 bits before it goes to the DAC. Then:
//   nuked: YM2151 and YM2164, every sample of the right output against Nuked-OPM. Operator 4 of
//          channel 8 stays silent, as the right output takes its sum just before that one. A
//          clamped sum is 32704 in Nuked-OPM, the highest value of the DAC, and 32767 in ymfm;
//          the two count as equal
//   rule:  all three, every sample against the rule, with all 32 operators as well. Recordings of a
//          real YM2151, YM2164 and YM2414 with 32 operators have the harmonics of this rule;
//          YM2414-LLE does not clamp, so it is no judge
// Exit code 1 if anything differs.
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <utility>
#include <vector>
extern "C" {
#include "opm.h"
}
#define protected public
#include "ymfm_opm.h"
#include "ymfm_opz.h"
#undef protected

static const int SAMPLES = 600;
static int s_differ = 0;
static bool s_verbose = false;
static const char *judge(bool same)
{
	if (!same)
		s_differ++;
	return same ? "ok" : "DIFFERS";
}

typedef std::vector<std::pair<int, int>> writes;

// the phases are held by the test bit until every key is on
static writes patch(bool opz, int test, int count, int tl, writes &start)
{
	writes w;
	if (opz)
		w.insert(w.end(), { { 0x15, 0x01 }, { 0x0a, 0x04 } });
	w.push_back({ test, 0x08 });
	for (int ch = 0; ch < 8; ch++)
		w.insert(w.end(), { { 0x20 + ch, opz ? 0x87 : 0xc7 }, { 0x28 + ch, 0x4a }, { 0x30 + ch, opz ? 1 : 0 }, { 0x38 + ch, 0 } });
	for (int op = 0; op < 32; op++)
		w.insert(w.end(), { { 0x40 + op, 0x01 }, { 0x60 + op, op < count ? tl : 0x7f }, { 0x80 + op, 0x1f }, { 0xa0 + op, 0 }, { 0xc0 + op, 0 }, { 0xe0 + op, 0x0f } });
	for (int ch = 0; ch < 8; ch++)
	{
		w.push_back({ 0x08, 0x78 | ch });
		// a ymfm without the fix of upstream issue 20 needs bit 6 of $20 to key the YM2414 on, and
		// brings older values of $E0-$FF back on a write of $08
		if (opz)
			w.insert(w.end(), { { 0xe0 + ch, 0x0f }, { 0xe8 + ch, 0x0f }, { 0xf0 + ch, 0x0f }, { 0xf8 + ch, 0x0f }, { 0x20 + ch, 0xc7 } });
	}
	start = { { test, 0x00 } };
	return w;
}

// sums: the sum before the DAC, instead of the output
template<class Chip> static std::vector<int> play_ymfm(bool opz, int test, int count, int tl, bool sums = false)
{
	ymfm::ymfm_interface intf;
	Chip chip(intf);
	chip.reset();
	typename Chip::output_data o;
	writes start;
	for (auto const &w : patch(opz, test, count, tl, start))
	{
		chip.write(0, uint8_t(w.first));
		chip.write(1, uint8_t(w.second));
		chip.generate(&o, 1);
	}
	for (int i = 0; i < 400; i++)
		chip.generate(&o, 1);
	chip.write(0, uint8_t(start[0].first));
	chip.write(1, uint8_t(start[0].second));
	std::vector<int> v;
	for (int i = 0; i < SAMPLES; i++)
	{
		chip.generate(&o, 1);
		if (sums)
			chip.m_fm.output(o.clear(), 0, 32767, 0xff);
		v.push_back(o.data[1]);
	}
	return v;
}

// skew: the clock within the sample at which the phases are let go. Nuked-OPM goes through the
// operators one by one, so at the wrong clock some of them start a sample late
static std::vector<int> play_nuked(bool opp, int test, int count, int tl, int skew)
{
	static opm_t c;
	OPM_Reset(&c, opp ? opm_flags_ym2164 : opm_flags_none);
	int32_t o[2];
	auto run = [&](int samples)
	{
		for (samples *= 32; samples > 0; samples--)
			OPM_Clock(&c, o, nullptr, nullptr, nullptr);
	};
	auto write = [&](int a, int d)
	{
		OPM_Write(&c, 0, uint8_t(a));
		run(1);
		OPM_Write(&c, 1, uint8_t(d));
		run(3);
	};
	writes start;
	for (auto const &w : patch(false, test, count, tl, start))
		write(w.first, w.second);
	run(400);
	OPM_Write(&c, 0, uint8_t(start[0].first));
	run(1);
	for (int i = 0; i < skew; i++)
		OPM_Clock(&c, o, nullptr, nullptr, nullptr);
	OPM_Write(&c, 1, uint8_t(start[0].second));
	for (int i = skew; i < 32; i++)
		OPM_Clock(&c, o, nullptr, nullptr, nullptr);
	std::vector<int> v;
	for (int i = 0; i < SAMPLES; i++)
	{
		run(1);
		v.push_back(o[1] == 32704 ? 32767 : o[1]);
	}
	return v;
}

static int rule(int one, int count)
{
	int const sum = one * count;
	int const wrapped = ((sum + 0x20000) & 0x3ffff) - 0x20000;
	return ymfm::roundtrip_fp(wrapped);
}

// the chips may start some samples apart; the sine repeats, so the place with the fewest
// differences is as good as any
static int differences(std::vector<int> const &a, std::vector<int> b, int *worst)
{
	// 32704 is also what ymfm makes of a sum from 32704 to 32767
	std::replace(b.begin(), b.end(), 32704, 32767);
	int best = SAMPLES;
	for (int lag = -12; lag <= 12; lag++)
	{
		int n = 0, far = 0;
		for (int i = 20; i < SAMPLES - 20; i++)
			if (a[i] != b[i + lag])
			{
				n++;
				far = std::max(far, std::abs(a[i] - b[i + lag]));
			}
		if (n < best)
		{
			best = n;
			*worst = far;
		}
	}
	return best;
}

template<class Chip> static void chip(const char *name, bool opz, bool opp, int test)
{
	// a level at which 31 operators still fit into the DAC tells the clock to let the phases go at
	int skew = 0, off = opz ? 0 : 1, worst = 0;
	for (; off && skew < 32; skew++)
		off = differences(play_nuked(opp, test, 31, 0x28, skew), play_ymfm<Chip>(opz, test, 31, 0x28), &worst);
	if (off)
	{
		printf("  %s: 31 quiet operators differ from Nuked-OPM at every clock  %s\n", name, judge(false));
		return;
	}
	skew = std::max(0, skew - 1);
	for (int tl : { 0x00, 0x04 })
	{
		std::vector<int> const one = play_ymfm<Chip>(opz, test, 1, tl, true);
		int const peak = *std::max_element(one.begin(), one.end());
		if (peak < 4000)
			printf("  %s TL %02X: one operator reaches %d only  %s\n", name, tl, peak, judge(false));
		int nuked_off = 0, rule_off = 0, nuked_worst = 0, rule_worst = 0;
		for (int count = 1; count <= 32; count++)
		{
			std::vector<int> const y = play_ymfm<Chip>(opz, test, count, tl);
			int n = 0;
			for (int i = 0; i < SAMPLES; i++)
			{
				int const want = rule(one[i], count);
				if (y[i] != want)
				{
					n++;
					rule_worst = std::max(rule_worst, std::abs(y[i] - want));
				}
			}
			rule_off += n != 0;
			int m = 0;
			worst = 0;
			if (!opz && count < 32)
				m = differences(play_nuked(opp, test, count, tl, skew), y, &worst);
			nuked_off += m != 0;
			nuked_worst = std::max(nuked_worst, worst);
			if (s_verbose && (n || m))
				printf("    %s TL %02X, %2d operators: %3d of %d samples off the rule, %3d off Nuked-OPM\n", name, tl, count, n, SAMPLES, m);
		}
		printf("  %s TL %02X: rule  differs for %2d of 32 numbers of operators (by %5d at most)  %s\n", name, tl, rule_off, rule_worst, judge(rule_off == 0));
		if (!opz)
			printf("  %s TL %02X: nuked differs for %2d of 31 numbers of operators (by %5d at most)  %s\n", name, tl, nuked_off, nuked_worst, judge(nuked_off == 0));
	}
}

int main(int argc, char **argv)
{
	for (int i = 1; i < argc; i++)
		if (std::string(argv[i]) == "-v")
			s_verbose = true;
		else
		{
			printf("usage: opm_sum_cmp [-v]\n");
			return 2;
		}
	chip<ymfm::ym2151>("YM2151", false, false, 0x01);
	chip<ymfm::ym2164>("YM2164", false, true, 0x09);
	chip<ymfm::ym2414>("YM2414", true, false, 0x09);
	printf("%d differ\n", s_differ);
	return s_differ ? 1 : 0;
}
