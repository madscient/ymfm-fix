// Save and restore in the middle of a sound, for the Y8950 and the YM2608.
//
// Each case starts a sound, runs 3000 samples, saves the chip's state, and runs
// 4000 more samples (the reference). It then restores the saved state into the same
// chip and runs the same 4000 samples again. The case passes if the two runs give
// the same outputs. Cases: an FM note alone, and ADPCM-B playing from external
// memory (with a delta-N, so the playback position moves every sample).
//
// usage: adpcmb_save_cmp
// Exit code 1 if any case differs.
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <vector>
#include "ymfm_opl.h"
#include "ymfm_opn.h"

using namespace ymfm;

class memory_host : public ymfm_interface
{
public:
	memory_host()
	{
		uint32_t x = 12345;
		for (uint32_t a = 0; a < sizeof(mem); a++)
		{
			x = x * 1103515245u + 12345u;
			mem[a] = uint8_t(x >> 16);
		}
	}
	uint8_t ymfm_external_read(access_class type, uint32_t address) override { return mem[address % sizeof(mem)]; }
	void ymfm_external_write(access_class type, uint32_t address, uint8_t data) override {}
	uint8_t mem[0x40000];
};

// ADPCM-B register r (0-15) is $07 + r on the Y8950
struct y8950_side : memory_host
{
	y8950 chip;
	y8950_side() : chip(*this) { chip.reset(); }
	void fm(uint8_t r, uint8_t v) { chip.write(0, r); chip.write(1, v); }
	void adpcm(int r, uint8_t v) { fm(uint8_t(0x07 + r), v); }
	uint8_t ctl2() const { return 0x00; }
	void fm_note()
	{
		fm(0x20, 0x01); fm(0x23, 0x01);   // MUL 1
		fm(0x40, 0x10); fm(0x43, 0x00);   // TL
		fm(0x60, 0xf2); fm(0x63, 0xf2);   // AR 15, DR 2
		fm(0x80, 0x24); fm(0x83, 0x24);   // SL 2, RR 4
		fm(0xa0, 0x41); fm(0xb0, 0x32);   // key on, block 4
	}
};

// ADPCM-B register r is $100 + r on the YM2608, on the high port
struct ym2608_side : memory_host
{
	ym2608 chip;
	ym2608_side() : chip(*this) { chip.reset(); }
	void fm(uint8_t r, uint8_t v) { chip.write(0, r); chip.write(1, v); }
	void adpcm(int r, uint8_t v) { chip.write(2, uint8_t(r)); chip.write(3, v); }
	// left and right on, 1-bit DRAM (the same 4-byte units as the Y8950 with $08 = 0)
	uint8_t ctl2() const { return 0xc0; }
	void fm_note()
	{
		fm(0x30, 0x01); fm(0x34, 0x01);   // MUL 1
		fm(0x40, 0x10); fm(0x44, 0x00);   // TL
		fm(0x50, 0x1f); fm(0x54, 0x1f);   // AR 31
		fm(0x60, 0x04); fm(0x64, 0x04);   // D1R 4
		fm(0x80, 0x24); fm(0x84, 0x24);   // SL 2, RR 4
		fm(0xb0, 0x07); fm(0xb4, 0xc0);   // algorithm 7, both outputs
		fm(0xa4, 0x22); fm(0xa0, 0x6a);   // block 4
		fm(0x28, 0xf0);                   // key on channel 0
	}
};

template<class Side>
static void start_adpcm(Side &s)
{
	s.adpcm(0x00, 0x01);
	s.adpcm(0x00, 0x00);
	s.adpcm(0x01, s.ctl2());
	s.adpcm(0x02, 0x00); s.adpcm(0x03, 0x00);     // start 0000
	s.adpcm(0x04, 0xff); s.adpcm(0x05, 0x0f);     // stop 0FFF
	s.adpcm(0x09, 0x34); s.adpcm(0x0a, 0x12);     // delta-N
	s.adpcm(0x0b, 0xff);                          // level
	s.adpcm(0x00, 0xa0);                          // start, external memory
}

template<class Side>
static void run(Side &s, int samples, std::vector<int32_t> *out)
{
	typename decltype(s.chip)::output_data o;
	for (int i = 0; i < samples; i++)
	{
		s.chip.generate(&o, 1);
		if (out)
			for (uint32_t c = 0; c < decltype(s.chip)::OUTPUTS; c++)
				out->push_back(o.data[c]);
	}
}

template<class Side>
static bool check(const char *chip, const char *what, bool adpcm)
{
	Side s;
	if (adpcm)
		start_adpcm(s);
	else
		s.fm_note();
	run(s, 3000, nullptr);

	std::vector<uint8_t> saved;
	{
		ymfm_saved_state st(saved, true);
		s.chip.save_restore(st);
	}
	std::vector<int32_t> reference, again;
	run(s, 4000, &reference);
	{
		ymfm_saved_state st(saved, false);
		s.chip.save_restore(st);
	}
	run(s, 4000, &again);

	size_t first = reference.size(), count = 0;
	int32_t peak = 0;
	for (size_t i = 0; i < reference.size(); i++)
	{
		peak = std::max(peak, std::abs(reference[i]));
		if (reference[i] != again[i])
		{
			count++;
			if (first == reference.size())
				first = i;
		}
	}
	bool same = (count == 0);
	printf("%-7s %-8s saved %4zu bytes, reference peak %6d: %s", chip, what, saved.size(), peak, same ? "same" : "differs");
	if (!same)
		printf(" (%zu of %zu output values, first at sample %zu)", count, reference.size(),
			first / decltype(s.chip)::OUTPUTS);
	printf("\n");
	return same;
}

int main()
{
	int differ = 0;
	differ += !check<y8950_side>("y8950", "FM", false);
	differ += !check<y8950_side>("y8950", "ADPCM-B", true);
	differ += !check<ym2608_side>("ym2608", "FM", false);
	differ += !check<ym2608_side>("ym2608", "ADPCM-B", true);
	printf("%d of 4 cases differ\n", differ);
	return differ ? 1 : 0;
}
