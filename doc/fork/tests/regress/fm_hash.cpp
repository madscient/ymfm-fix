// Output hashes of several ymfm chips under the same pseudo-random register
// writes, to show that a change to shared code leaves the other chips unchanged.
//
// For each chip: reset, then for 200000 samples write a random register (within
// the chip's register space, on every port) every 7 samples and generate. Prints
// one FNV-1a hash of all outputs per chip. Build two versions of ymfm and compare
// the lines.
//
// usage: fm_hash [nohold]
//   nohold: never set the test register bit that holds the phases in reset, to
//   compare versions with and without it
#include <cstdint>
#include <cstdio>
#include <cstring>
#include "ymfm_misc.h"
#include "ymfm_opl.h"
#include "ymfm_opm.h"
#include "ymfm_opn.h"
#include "ymfm_opz.h"

class quiet_host : public ymfm::ymfm_interface
{
public:
	uint8_t ymfm_external_read(ymfm::access_class type, uint32_t address) override { return uint8_t(address * 13 + 7); }
};

static uint32_t rng_state;
static uint32_t rng()
{
	rng_state = rng_state * 1664525u + 1013904223u;
	return rng_state >> 8;
}

static bool nohold;

// ports: number of address/data port pairs (address at 2*p, data at 2*p+1)
// test, hold: the test register and its bit that holds the phases; masked on both ports,
// as the second one reaches the same register in the compatibility mode of the OPL3
template<class Chip>
static uint32_t run(const char *name, uint32_t seed, int ports, uint8_t test, uint8_t hold)
{
	quiet_host host;
	Chip chip(host);
	chip.reset();
	rng_state = seed;
	typename Chip::output_data out;
	uint32_t hash = 2166136261u;
	for (int i = 0; i < 200000; i++)
	{
		if (i % 7 == 0)
		{
			uint32_t r = rng();
			int port = int(r % ports);
			uint8_t address = uint8_t(r >> 8), data = uint8_t(r >> 16);
			if (nohold && address == test)
				data &= ~hold;
			chip.write(2 * port, address);
			chip.write(2 * port + 1, data);
		}
		chip.generate(&out, 1);
		for (uint32_t o = 0; o < Chip::OUTPUTS; o++)
		{
			uint32_t v = uint32_t(out.data[o]);
			for (int b = 0; b < 4; b++)
			{
				hash ^= (v >> (8 * b)) & 0xff;
				hash *= 16777619u;
			}
		}
	}
	printf("%-8s %08X\n", name, hash);
	return hash;
}

int main(int argc, char *argv[])
{
	nohold = argc > 1 && strcmp(argv[1], "nohold") == 0;
	run<ymfm::ym2151>("ym2151", 1, 1, 0x01, 0x08);
	run<ymfm::ym2203>("ym2203", 2, 1, 0x21, 0x08);
	run<ymfm::ym2608>("ym2608", 3, 2, 0x21, 0x08);
	run<ymfm::ym2610>("ym2610", 4, 2, 0x21, 0x08);
	run<ymfm::ym2612>("ym2612", 5, 2, 0x21, 0x08);
	run<ymfm::ym3526>("ym3526", 6, 1, 0x01, 0x04);
	run<ymfm::y8950>("y8950", 7, 1, 0x01, 0x04);
	run<ymfm::ym3812>("ym3812", 8, 1, 0x01, 0x04);
	run<ymfm::ymf262>("ymf262", 9, 2, 0x01, 0x04);
	run<ymfm::ymf289b>("ymf289b", 15, 2, 0x01, 0x04);
	run<ymfm::ym2414>("ym2414", 10, 1, 0x09, 0x08);
	run<ymfm::ym2413>("ym2413", 11, 1, 0x0f, 0x04);
	run<ymfm::ym2423>("ym2423", 12, 1, 0x0f, 0x04);
	run<ymfm::ymf281>("ymf281", 13, 1, 0x0f, 0x04);
	run<ymfm::ds1001>("ds1001", 14, 1, 0x0f, 0x04);
	return 0;
}
