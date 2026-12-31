// Which operator each bit of $08 keys on, on the YM2151, YM2164 and YM2414.
//
// The expected bits of the YM2164 and the YM2414 were measured on real chips
// (doc/fork/plan.md 1.2, E8): bits 4 and 5 are the other way round on the YM2414. Those
// of the YM2151 are the ones of Nuked-OPM and YM2151-LLE.
//
// usage: keyon_bits_check
// Algorithm 7, one operator loud and the others at TL 7F, and $08 with one of the bits,
// for every channel: the sound shows whether the bit keyed the loud operator. Prints the
// address of the operator for each bit; exit code 1 if any is not the expected one, or
// if 78 does not key an operator on.
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include "ymfm_opm.h"
#include "ymfm_opz.h"

template<class Chip>
static bool sounds(bool opz, int ch, int op, int bits)
{
	ymfm::ymfm_interface host;
	Chip chip(host);
	chip.reset();
	auto put = [&](int r, int v) { chip.write(0, uint8_t(r)); chip.write(1, uint8_t(v)); };
	if (opz)
		put(0x15, 0x01);
	put(0x20 + ch, opz ? 0x87 : 0xc7);
	put(0x28 + ch, 0x4a);
	for (int o = 0; o < 32; o += 8)
	{
		put(0x40 + ch + o, 0x01);
		put(0x60 + ch + o, o == op ? 0x10 : 0x7f);
		put(0x80 + ch + o, 0x1f);
		put(0xa0 + ch + o, 0x00);
		put(0xc0 + ch + o, 0x00);
		put(0xe0 + ch + o, 0x0f);
	}
	put(0x08, bits | ch);
	typename Chip::output_data out;
	int peak = 0;
	for (int i = 0; i < 600; i++)
	{
		chip.generate(&out);
		peak = std::max({ peak, std::abs(out.data[0]), std::abs(out.data[1]) });
	}
	return peak > 200;
}

// expected: the operator that bits 3, 4, 5 and 6 key on
template<class Chip>
static int check(const char *name, bool opz, const int (&expected)[4])
{
	int bad = 0;
	printf("%s ", name);
	for (int b = 0; b < 4; b++)
	{
		int found = 0, right = 0;
		for (int ch = 0; ch < 8; ch++)
			for (int op = 0; op < 32; op += 8)
			{
				bool const s = sounds<Chip>(opz, ch, op, 0x08 << b);
				found |= s << (op >> 3);
				right += s == (op == expected[b]);
			}
		printf("  bit %d:", b + 3);
		for (int o = 0; o < 4; o++)
			if (found >> o & 1)
				printf(" %02X", 0x60 + 8 * o);
		if (right != 32)
			printf(" (expected %02X)", 0x60 + expected[b]);
		bad += right != 32;
	}
	int all = 0;
	for (int ch = 0; ch < 8; ch++)
		for (int op = 0; op < 32; op += 8)
			all += sounds<Chip>(opz, ch, op, 0x78);
	printf("  78: %d of 32\n", all);
	return bad + (all != 32);
}

int main()
{
	static const int OPM[4] = { 0x00, 0x10, 0x08, 0x18 }, OPZ[4] = { 0x00, 0x08, 0x10, 0x18 };
	int const bad = check<ymfm::ym2151>("ym2151", false, OPM) + check<ymfm::ym2164>("ym2164", false, OPM) + check<ymfm::ym2414>("ym2414", true, OPZ);
	printf("%d wrong\n", bad);
	return bad != 0;
}
