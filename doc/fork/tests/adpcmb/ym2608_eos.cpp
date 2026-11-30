// Play one ADPCM-B block on ymfm's ym2608 with the same register sequence as
// opna-analyze RsOPNA.seq_play() and report, in nibble periods since key-on,
// when EOS first reads as set, when each external read happens, and how many
// nibbles the decoder actually applied.
//
// usage: ym2608_eos <start> <stop> <deltan> [fill] [end|mid]   (hex start/stop/fill, decimal deltan)
// With fill 11 every nibble is +1, so each applied nibble raises the decoder
// accumulator; counting the rises counts the applied nibbles.
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cassert>
#include <cmath>
#include <algorithm>
#include <array>
#include <memory>
#include <string>
#include <vector>

#define private public
#define protected public
#include "ymfm_opn.h"
#undef private
#undef protected

using namespace ymfm;

// The value the channel outputs: PR #40 keeps it in m_output (and resets
// m_accumulator in the same clock as the last nibble); 81aec25 outputs
// m_accumulator directly.
template<typename T> auto output_value(T &c, int) -> decltype(c.m_output) { return c.m_output; }
template<typename T> int32_t output_value(T &c, long) { return c.m_accumulator; }

class host : public ymfm_interface
{
public:
	host(uint8_t fill) : chip(*this) { chip.reset(); for (auto &b : mem) b = fill; }
	uint8_t ymfm_external_read(access_class type, uint32_t address) override
	{
		reads.push_back(sample);
		return mem[address % sizeof(mem)];
	}
	void ymfm_external_write(access_class type, uint32_t address, uint8_t data) override {}
	void out(uint8_t r, uint8_t d) { chip.write_address_hi(r); chip.write_data_hi(d); }
	ym2608 chip;
	uint8_t mem[0x40000];
	std::vector<uint64_t> reads;
	uint64_t sample = 0;
};

int main(int argc, char *argv[])
{
	uint32_t start = argc > 1 ? strtoul(argv[1], nullptr, 16) : 0;
	uint32_t stop = argc > 2 ? strtoul(argv[2], nullptr, 16) : 0;
	uint32_t deltan = argc > 3 ? strtoul(argv[3], nullptr, 10) : 512;
	uint8_t fill = argc > 4 ? uint8_t(strtoul(argv[4], nullptr, 16)) : 0x11;
	static host h(fill);
	// pattern "end": the block is 0x08 bytes (nibbles 0,8: flat) ending in 77 77
	// pattern "mid": the same flat block with a single +7 nibble (byte 10 = 0x70)
	std::string pattern = argc > 5 ? argv[5] : "";
	if (pattern == "end" || pattern == "mid")
	{
		uint32_t shift = 5;
		uint32_t first = start << shift, last = ((stop + 1) << shift) - 1;
		for (uint32_t a = first; a <= last; a++)
			h.mem[a] = 0x08;
		if (pattern == "end")
			h.mem[last - 1] = h.mem[last] = 0x77;
		else
			h.mem[first + 10] = 0x70;
	}
	h.out(0x10, 0x00); h.out(0x10, 0x80);
	h.out(0x00, 0x20); h.out(0x01, 0xc2);
	h.out(0x02, start & 0xff); h.out(0x03, start >> 8);
	h.out(0x04, stop & 0xff); h.out(0x05, stop >> 8);
	h.out(0x09, deltan & 0xff); h.out(0x0a, deltan >> 8);
	h.out(0x0b, 0xff);
	h.reads.clear();
	h.out(0x00, 0xa0);
	uint64_t reads_at_keyon = h.reads.size();
	// generate() runs at the output rate, which is a multiple of the FM/ADPCM
	// sample rate (input clock / 144 at the default prescale of 6)
	double outputs_per_fm = h.chip.sample_rate(7987200) / (7987200 / 144.0);
	double samples_per_nibble = outputs_per_fm * 65536.0 / deltan;
	int64_t eos_sample = -1;
	int rises = 0, rises_at_eos = -1;
	int32_t prev_acc = output_value(*h.chip.m_adpcm_b.m_channel, 0);
	ym2608::output_data o;
	// run until well after EOS so late decodes are counted too
	uint64_t limit = uint64_t(samples_per_nibble * 400);
	for (h.sample = 1; h.sample < limit; h.sample++)
	{
		h.chip.generate(&o, 1);
		int32_t acc = output_value(*h.chip.m_adpcm_b.m_channel, 0);
		if (acc > prev_acc)
			rises++;
		prev_acc = acc;
		if (eos_sample < 0 && (h.chip.read_status_hi() & 0x04))
		{
			eos_sample = int64_t(h.sample);
			rises_at_eos = rises;
		}
	}
	printf("start=%04X stop=%04X deltan=%u fill=%02X outputs/fm=%.3f samples/nibble=%.3f\n", start, stop, deltan, fill, outputs_per_fm, samples_per_nibble);
	printf("reads during key-on write: %llu\n", (unsigned long long)reads_at_keyon);
	printf("EOS first seen after sample %lld = %.3f nibble periods\n", (long long)eos_sample, eos_sample / samples_per_nibble);
	printf("external reads in total: %zu\n", h.reads.size());
	printf("first read times (nibble periods):");
	for (size_t i = 0; i < h.reads.size() && i < 5; i++)
		printf(" %.2f", h.reads[i] / samples_per_nibble);
	printf("\nlast read time: %.2f\n", h.reads.empty() ? -1.0 : h.reads.back() / samples_per_nibble);
	printf("nibbles applied (output rises): by EOS=%d, in total=%d; output after the end=%d\n", rises_at_eos, rises, int(output_value(*h.chip.m_adpcm_b.m_channel, 0)));
	return 0;
}
