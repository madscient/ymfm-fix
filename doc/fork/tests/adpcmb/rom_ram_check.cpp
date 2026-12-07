// adpcm_b_rom_ram() of ym2608 and y8950, called from inside the external
// memory callbacks (upstream issue #76 item 1; plan.md §1.3 H).
//
// usage: adpcmb_rom_ram_check
// For each chip and each memory setting (RAM, ROM, and on the Y8950 also the
// 64K bit with RAM), plays start=0010h stop=0012h from external memory and
// then writes four bytes through the CPU data register in record mode. Every
// ymfm_external_read() and ymfm_external_write() of ACCESS_ADPCM_B asks the
// chip for adpcm_b_rom_ram(); the tool prints the values seen and the address
// range, and exits 1 if a value differs from bit 0 of the setting or if no
// access happened. Needs a ymfm with adpcm_b_rom_ram().
#include <cstdint>
#include <cstdio>
#include <memory>

#include "ymfm_opl.h"
#include "ymfm_opn.h"

using namespace ymfm;

template<class Chip>
struct host : ymfm_interface
{
	Chip chip;
	uint32_t reads = 0, writes = 0, lo = 0xffffffff, hi = 0;
	uint32_t seen_read = 0, seen_write = 0;   // bit n set: adpcm_b_rom_ram() returned n
	host() : chip(*this) { chip.reset(); }
	uint8_t ymfm_external_read(access_class type, uint32_t address) override
	{
		if (type == ACCESS_ADPCM_B)
		{
			reads++;
			seen_read |= 1u << chip.adpcm_b_rom_ram();
			lo = (address < lo) ? address : lo;
			hi = (address > hi) ? address : hi;
		}
		return uint8_t(address);
	}
	void ymfm_external_write(access_class type, uint32_t address, uint8_t data) override
	{
		if (type == ACCESS_ADPCM_B)
		{
			writes++;
			seen_write |= 1u << chip.adpcm_b_rom_ram();
		}
	}
};

struct y8950_ops
{
	static const char *name() { return "y8950"; }
	static void out(y8950 &c, uint8_t r, uint8_t d) { c.write(0, r); c.write(1, d); }
	static uint8_t eos(y8950 &c) { return c.read(0) & 0x10; }
	// $07 control 1, $08 low bits, $09-$0C start/stop, $0F data, $10-$11 delta-N, $12 level
	static void setup(y8950 &c, uint8_t mode)
	{
		out(c, 0x07, 0x01);
		out(c, 0x07, 0x00);
		out(c, 0x08, mode);
		out(c, 0x09, 0x10); out(c, 0x0a, 0x00);
		out(c, 0x0b, 0x12); out(c, 0x0c, 0x00);
		out(c, 0x10, 0xff); out(c, 0x11, 0xff);
		out(c, 0x12, 0xff);
	}
	static void play(y8950 &c) { out(c, 0x07, 0xa0); }
	static void record(y8950 &c) { out(c, 0x07, 0x60); for (int i = 0; i < 4; i++) out(c, 0x0f, uint8_t(0x55 + i)); }
};

struct ym2608_ops
{
	static const char *name() { return "ym2608"; }
	static void out(ym2608 &c, uint8_t r, uint8_t d) { c.write_address_hi(r); c.write_data_hi(d); }
	static uint8_t eos(ym2608 &c) { return c.read_status_hi() & 0x04; }
	// $100 control 1, $101 control 2 (L and R on), $102-$105 start/stop,
	// $108 data, $109-$10A delta-N, $10B level, $110 flag control
	static void setup(ym2608 &c, uint8_t mode)
	{
		out(c, 0x10, 0x00); out(c, 0x10, 0x80);
		out(c, 0x00, 0x01);
		out(c, 0x00, 0x00);
		out(c, 0x01, 0xc0 | mode);
		out(c, 0x02, 0x10); out(c, 0x03, 0x00);
		out(c, 0x04, 0x12); out(c, 0x05, 0x00);
		out(c, 0x09, 0xff); out(c, 0x0a, 0xff);
		out(c, 0x0b, 0xff);
	}
	static void play(ym2608 &c) { out(c, 0x00, 0xa0); }
	static void record(ym2608 &c) { out(c, 0x00, 0x60); for (int i = 0; i < 4; i++) out(c, 0x08, uint8_t(0x55 + i)); }
};

template<class Chip, class Ops>
static bool run(uint8_t mode)
{
	auto h = std::make_unique<host<Chip>>();
	Ops::setup(h->chip, mode);
	Ops::play(h->chip);
	typename Chip::output_data o;
	int n;
	for (n = 0; n < 200000 && !Ops::eos(h->chip); n++)
		h->chip.generate(&o, 1);
	uint32_t play_reads = h->reads;
	Ops::setup(h->chip, mode);
	Ops::record(h->chip);
	uint32_t expect = 1u << (mode & 1);
	bool ok = play_reads > 0 && h->writes > 0 && h->seen_read == expect && h->seen_write == expect;
	printf("%-7s mode %02X: reads %3u (addresses %05X-%05X) rom_ram seen %u, writes %u rom_ram seen %u  %s\n",
		Ops::name(), mode, play_reads, h->lo, h->hi, h->seen_read, h->writes, h->seen_write, ok ? "ok" : "DIFFER");
	return ok;
}

int main()
{
	int bad = 0;
	printf("rom_ram seen: bit 0 = 0 was returned, bit 1 = 1 was returned\n");
	for (uint8_t mode : { 0x00, 0x01 })
		bad += run<ym2608, ym2608_ops>(mode) ? 0 : 1;
	for (uint8_t mode : { 0x00, 0x01, 0x02 })
		bad += run<y8950, y8950_ops>(mode) ? 0 : 1;
	return bad ? 1 : 0;
}
