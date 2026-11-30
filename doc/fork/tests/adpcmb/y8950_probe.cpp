// Y8950 sequences from upstream issues #76 / #77 plus the EOS flag clearing,
// run on whichever ymfm the build points at.
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <vector>
#include "ymfm_opl.h"

using namespace ymfm;

class host : public ymfm_interface
{
public:
	host() : chip(*this)
	{
		chip.reset();
		for (uint32_t a = 0; a < sizeof(mem); a++)
			mem[a] = uint8_t(a);
	}
	uint8_t ymfm_external_read(access_class type, uint32_t address) override
	{
		nreads++;
		classes |= 1u << type;
		if (address < lo) lo = address;
		if (address > hi) hi = address;
		return mem[address % sizeof(mem)];
	}
	void ymfm_external_write(access_class type, uint32_t address, uint8_t data) override { nwrites++; }
	void out(uint8_t r, uint8_t d) { chip.write(0, r); chip.write(1, d); }
	uint8_t in(uint8_t r) { chip.write(0, r); return chip.read(1); }
	uint8_t st() { return chip.read(0); }
	void clear_counters() { nreads = nwrites = 0; lo = 0xffffffff; hi = 0; classes = 0; }
	y8950 chip;
	uint8_t mem[0x40000];
	uint32_t nreads = 0, nwrites = 0, lo = 0xffffffff, hi = 0, classes = 0;
};

static void setup_range(host &h, uint8_t ctl2)
{
	h.out(0x07, 0x01);              // ADPCM reset
	h.out(0x07, 0x00);
	h.out(0x08, ctl2);
	h.out(0x09, 0x10); h.out(0x0a, 0x00);   // start 0x0010
	h.out(0x0b, 0x12); h.out(0x0c, 0x00);   // stop  0x0012
}

int main()
{
	// issue #77: memory-data mode, six reads of a data register
	for (uint8_t reg : { 0x0f, 0x09, 0x1a })
	{
		static host *hp;
		hp = new host;
		host &h = *hp;
		setup_range(h, 0x00);
		h.out(0x07, 0x20);
		h.clear_counters();
		printf("#77 read $%02X x6:", reg);
		for (int i = 0; i < 6; i++)
			printf(" %02X", h.in(reg));
		printf("   external reads=%u\n", h.nreads);
	}

	// #77 continued: read past the end of the range (12 bytes), printing status after each read
	{
		static host *hp;
		hp = new host;
		host &h = *hp;
		setup_range(h, 0x00);
		h.out(0x07, 0x20);
		h.clear_counters();
		printf("#77 read $0F x16 (data:status):");
		for (int i = 0; i < 16; i++)
		{
			uint8_t d = h.in(0x0f);
			printf(" %02X:%02X", d, h.st());
		}
		printf("   external reads=%u\n", h.nreads);
	}

	// #77 continued: $0F written with 0xCC before memory-data mode is selected
	{
		static host *hp;
		hp = new host;
		host &h = *hp;
		setup_range(h, 0x00);
		h.out(0x0f, 0xcc);
		h.out(0x07, 0x20);
		h.clear_counters();
		printf("#77 $0F=CC first, read $0F x6:");
		for (int i = 0; i < 6; i++)
			printf(" %02X", h.in(0x0f));
		printf("   external reads=%u\n", h.nreads);
	}

	// issue #76: play start=0010 stop=0012 with $08 low bits 00 / 02 / 01
	for (uint8_t ctl2 : { 0x00, 0x02, 0x01 })
	{
		static host *hp;
		hp = new host;
		host &h = *hp;
		setup_range(h, ctl2);
		h.out(0x10, 0xff); h.out(0x11, 0xff);   // delta-N
		h.out(0x12, 0xff);
		h.clear_counters();
		h.out(0x07, 0xa0);              // start + memory
		y8950::output_data o;
		int n;
		for (n = 0; n < 200000 && !(h.st() & 0x10); n++)
			h.chip.generate(&o, 1);
		printf("#76 $08=%02X: reads=%u addresses %05X-%05X access classes mask=%X EOS after %d samples\n",
			ctl2, h.nreads, h.lo, h.hi, h.classes, n);

		// EOS clearing on the Y8950: status after IRQ RESET, after masking EOS, after unmasking
		uint8_t s0 = h.st();
		h.out(0x04, 0x80);
		uint8_t s1 = h.st();
		h.out(0x04, 0x10);
		uint8_t s2 = h.st();
		h.out(0x04, 0x00);
		uint8_t s3 = h.st();
		printf("    status: at EOS=%02X  after $04=80 (IRQ RESET)=%02X  after $04=10 (mask EOS)=%02X  after $04=00=%02X\n", s0, s1, s2, s3);
	}
	return 0;
}
