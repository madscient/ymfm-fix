// Y8950 ADPCM-B addresses with the 64Kbit DRAM bit (bit 1 of $08), against a
// model of what a real Y8950 did (upstream issue #76 item 2; plan.md §1.3 G
// and §7 "G・H").
//
// Measured on a real Y8950 (RAM written with $08 = 00 and read back through
// $0F with $08 = 02): the start register loads RAS A5-A8 from its bits 0-3 and
// CAS A0-A8 from bits 4-12; RAS keeps counting 9 bits, but CAS steps each time
// RAS A0-A7 wraps. A 64Kbit DRAM takes RAS A0-A7 as the row and CAS A0-A7 as
// the column, so the address it sees is (column << 8 | row), one bit at a time;
// the model gives that address in bytes, 8KB per DRAM. The step from CAS A7 to
// the bank bits was not measured; the model takes it to work the same way, and
// the case that crosses it is reported apart.
//
// usage: y8950_64k_check
// Plays each start/stop pair from external memory with $08 = 02 and compares
// the bytes ymfm reads, in order, with the model's addresses from the same
// start. Exit code 1 if a measured case differs. The number of bytes read
// follows ymfm's end check, which is not part of the measurement.
#include <cstdint>
#include <cstdio>
#include <memory>
#include <string>
#include <vector>

#include "ymfm_opl.h"

using namespace ymfm;

struct host : ymfm_interface
{
	y8950 chip;
	std::vector<uint32_t> reads;
	host() : chip(*this) { chip.reset(); }
	uint8_t ymfm_external_read(access_class type, uint32_t address) override
	{
		if (type == ACCESS_ADPCM_B)
			reads.push_back(address);
		return uint8_t(address);
	}
	void ymfm_external_write(access_class, uint32_t, uint8_t) override {}
	void out(uint8_t r, uint8_t d) { chip.write(0, r); chip.write(1, d); }
};

// address seen by a 64Kbit DRAM, in bytes, for the bit at `bits` past the start
static uint32_t model(uint32_t start, uint32_t bits)
{
	uint32_t ras = (start & 0x0f) << 5;
	uint32_t cas = (start >> 4) & 0x1ff;
	uint32_t bank = start >> 13;
	for (uint32_t i = 0; i < bits; i++)
	{
		ras = (ras + 1) & 0x1ff;
		if ((ras & 0xff) == 0)
		{
			cas = (cas + 1) & 0x1ff;
			if ((cas & 0xff) == 0)
				bank++;
		}
	}
	return bank * 0x2000 + ((((cas & 0xff) << 8) | (ras & 0xff)) >> 3);
}

int main()
{
	struct scene { uint16_t start, stop; bool measured; const char *what; };
	const scene scenes[] =
	{
		{ 0x0000, 0x0013, true,  "from 0, past the first RAS A0-A7 wrap" },
		{ 0x0010, 0x0027, true,  "start with CAS A0 set (bit 4)" },
		{ 0x0007, 0x0011, true,  "start at RAS A5-A7 = 7, the wrap after 4 bytes" },
		{ 0x0ff0, 0x2002, false, "across CAS A7 into the next bank (not measured)" },
	};
	int bad = 0;
	for (const scene &s : scenes)
	{
		auto h = std::make_unique<host>();
		h->out(0x07, 0x01);
		h->out(0x07, 0x00);
		h->out(0x08, 0x02);
		h->out(0x09, s.start & 0xff); h->out(0x0a, s.start >> 8);
		h->out(0x0b, s.stop & 0xff); h->out(0x0c, s.stop >> 8);
		h->out(0x10, 0xff); h->out(0x11, 0xff);
		h->out(0x12, 0xff);
		h->out(0x07, 0xa0);
		y8950::output_data o;
		for (int n = 0; n < 400000 && !(h->chip.read(0) & 0x10); n++)
			h->chip.generate(&o, 1);
		uint32_t differ = 0, first = 0;
		for (uint32_t k = 0; k < h->reads.size(); k++)
			if (h->reads[k] != model(s.start, 8 * k))
			{
				if (differ++ == 0)
					first = k;
			}
		bool ok = !h->reads.empty() && differ == 0;
		if (s.measured && !ok)
			bad++;
		printf("start %04X stop %04X: %zu bytes read, %05X-%05X; model %05X-%05X; differ %u%s  %s%s\n",
			s.start, s.stop, h->reads.size(),
			h->reads.empty() ? 0 : h->reads.front(), h->reads.empty() ? 0 : h->reads.back(),
			model(s.start, 0), h->reads.empty() ? 0 : model(s.start, 8 * uint32_t(h->reads.size() - 1)),
			differ, differ ? (" (first at byte " + std::to_string(first) + ")").c_str() : "",
			ok ? "ok" : (s.measured ? "DIFFER" : "differs"), s.measured ? "" : "  [not measured]");
		printf("    %s\n", s.what);
	}
	return bad ? 1 : 0;
}
