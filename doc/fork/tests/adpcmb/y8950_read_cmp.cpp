// Y8950 ADPCM-DATA ($0F) reads against the same sequence on ymfm's YM2608 (upstream
// issue #77).
//
// Both chips use ymfm's adpcm_b_channel. Each case programs the ADPCM-B registers of
// both the same way (Y8950 $07-$12, YM2608 $100-$10B on the high port; the memory
// type bits are 0, so both use 4-byte units), reads the data register a number of
// times, and records for every read the value returned, the BRDY and EOS flags, and
// the addresses read from external memory. The case passes if the two records are
// the same. Memory holds a pattern that differs from byte to byte.
//
// usage: y8950_read_cmp [-v]     (-v prints both records of every case)
// Exit code 1 if any case differs.
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>
#include "ymfm_opl.h"
#include "ymfm_opn.h"

using namespace ymfm;

struct step
{
	uint8_t value, brdy, eos;
	std::vector<uint32_t> addresses;
	bool operator==(const step &o) const
	{
		return value == o.value && brdy == o.brdy && eos == o.eos && addresses == o.addresses;
	}
};

class memory_host : public ymfm_interface
{
public:
	memory_host()
	{
		for (uint32_t a = 0; a < sizeof(mem); a++)
			mem[a] = uint8_t(a * 37 + (a >> 8) * 11 + 5);
	}
	uint8_t ymfm_external_read(access_class type, uint32_t address) override
	{
		if (type == ACCESS_ADPCM_B)
			reads.push_back(address);
		return mem[address % sizeof(mem)];
	}
	void ymfm_external_write(access_class type, uint32_t address, uint8_t data) override {}
	uint8_t mem[0x40000];
	std::vector<uint32_t> reads;
};

// ADPCM-B register r (0-15) is $07 + r on the Y8950; the data port is $0F
struct y8950_side : memory_host
{
	y8950 chip;
	y8950_side() : chip(*this) { chip.reset(); }
	void out(int r, uint8_t v) { chip.write(0, uint8_t(0x07 + r)); chip.write(1, v); }
	// $04 masks the status flags
	void unmask() { chip.write(0, 0x04); chip.write(1, 0x00); }
	uint8_t in_data() { chip.write(0, 0x0f); return chip.read(1); }
	void flags(uint8_t &brdy, uint8_t &eos)
	{
		uint8_t s = chip.read(0);
		brdy = (s & y8950::STATUS_ADPCM_B_BRDY) != 0;
		eos = (s & y8950::STATUS_ADPCM_B_EOS) != 0;
	}
	// the Y8950 forwards $08 to ADPCM-B register 1 as (value & 0x0f) | 0x80
	uint8_t ctl2(uint8_t low) const { return low; }
};

// ADPCM-B register r is $100 + r on the YM2608, written and read through the high port
struct ym2608_side : memory_host
{
	ym2608 chip;
	ym2608_side() : chip(*this) { chip.reset(); }
	void out(int r, uint8_t v) { chip.write(2, uint8_t(r)); chip.write(3, v); }
	// $110 masks the status flags; reset leaves EOS, BRDY and ZERO masked (0x1c)
	void unmask() { chip.write(2, 0x10); chip.write(3, 0x00); }
	uint8_t in_data() { chip.write(2, 0x08); return chip.read(3); }
	// ym2608's STATUS_ADPCM_B_BRDY (0x08) and STATUS_ADPCM_B_EOS (0x04) are private
	void flags(uint8_t &brdy, uint8_t &eos)
	{
		uint8_t s = chip.read(2);
		brdy = (s & 0x08) != 0;
		eos = (s & 0x04) != 0;
	}
	// give register 1 the same value the Y8950 gives it
	uint8_t ctl2(uint8_t low) const { return uint8_t(low | 0x80); }
};

struct test_case
{
	const char *name;
	uint8_t control;        // ADPCM-B register 0 after the reset
	uint16_t start, stop;
	int cpudata;            // written to the data register before the control byte, or -1
	int reads;
};

template<class Side>
static std::vector<step> run(const test_case &t)
{
	Side s;
	s.unmask();
	s.out(0x00, 0x01);      // reset
	s.out(0x00, 0x00);
	s.out(0x01, s.ctl2(0x00));
	s.out(0x02, uint8_t(t.start)); s.out(0x03, uint8_t(t.start >> 8));
	s.out(0x04, uint8_t(t.stop)); s.out(0x05, uint8_t(t.stop >> 8));
	if (t.cpudata >= 0)
		s.out(0x08, uint8_t(t.cpudata));
	s.out(0x00, t.control);
	std::vector<step> rec;
	for (int i = 0; i < t.reads; i++)
	{
		s.reads.clear();
		step st;
		st.value = s.in_data();
		st.addresses = s.reads;
		s.flags(st.brdy, st.eos);
		rec.push_back(st);
	}
	return rec;
}

static std::string show(const std::vector<step> &rec)
{
	std::string out;
	char b[64];
	for (auto &st : rec)
	{
		snprintf(b, sizeof(b), " %02X%s%s", st.value, st.brdy ? "" : "-", st.eos ? "E" : "");
		out += b;
		if (!st.addresses.empty())
		{
			snprintf(b, sizeof(b), "@%X", st.addresses.front());
			out += b;
			if (st.addresses.size() > 1)
			{
				snprintf(b, sizeof(b), "+%zu", st.addresses.size() - 1);
				out += b;
			}
		}
	}
	return out;
}

int main(int argc, char *argv[])
{
	bool verbose = argc > 1 && strcmp(argv[1], "-v") == 0;
	static const test_case cases[] = {
		// memory data mode: the reads of the data register fetch from memory
		{ "memory, 0010-0012, 16 reads",      0x20, 0x0010, 0x0012, -1,   16 },
		{ "memory, data CC written first",    0x20, 0x0010, 0x0012, 0xcc, 8 },
		{ "memory, single unit 0100",         0x20, 0x0100, 0x0100, -1,   10 },
		{ "memory, repeat, 0010-0011",        0x30, 0x0010, 0x0011, -1,   24 },
		{ "memory, 1F00-1F03 (high address)", 0x20, 0x1f00, 0x1f03, 0x5a, 20 },
		// the data register does not read memory in these modes
		{ "CPU data (memory bit off)",        0x00, 0x0010, 0x0012, 0x77, 4 },
		{ "memory + record",                  0x60, 0x0010, 0x0012, -1,   4 },
		{ "memory + start (playing)",         0xa0, 0x0010, 0x0012, -1,   4 },
	};
	int differ = 0;
	printf("record per read: value, '-' if BRDY is clear, 'E' if EOS is set, @first address read +more\n");
	for (auto &t : cases)
	{
		auto y = run<y8950_side>(t);
		auto o = run<ym2608_side>(t);
		bool same = (y == o);
		differ += !same;
		printf("%-36s %s\n", t.name, same ? "same" : "differs");
		if (verbose || !same)
		{
			printf("   Y8950 :%s\n", show(y).c_str());
			printf("   YM2608:%s\n", show(o).c_str());
		}
	}
	printf("%d of %zu cases differ\n", differ, sizeof(cases) / sizeof(cases[0]));
	return differ ? 1 : 0;
}
