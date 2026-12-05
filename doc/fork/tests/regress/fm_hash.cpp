// Output hashes of several ymfm chips under the same pseudo-random register
// writes, to show that a change to shared code leaves the other chips unchanged.
//
// For each chip: reset, then for 200000 samples write a random register (within
// the chip's register space, on every port) every 7 samples and generate. Prints
// one FNV-1a hash of all outputs per chip. Build two versions of ymfm and compare
// the lines.
//
// usage: fm_hash
#include <cstdint>
#include <cstdio>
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

// ports: number of address/data port pairs (address at 2*p, data at 2*p+1)
template<class Chip>
static uint32_t run(const char *name, uint32_t seed, int ports)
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
			chip.write(2 * port, uint8_t(r >> 8));
			chip.write(2 * port + 1, uint8_t(r >> 16));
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

int main()
{
	run<ymfm::ym2151>("ym2151", 1, 1);
	run<ymfm::ym2203>("ym2203", 2, 1);
	run<ymfm::ym2608>("ym2608", 3, 2);
	run<ymfm::ym2610>("ym2610", 4, 2);
	run<ymfm::ym2612>("ym2612", 5, 2);
	run<ymfm::ym3526>("ym3526", 6, 1);
	run<ymfm::y8950>("y8950", 7, 1);
	run<ymfm::ym3812>("ym3812", 8, 1);
	run<ymfm::ymf262>("ymf262", 9, 2);
	run<ymfm::ymf289b>("ymf289b", 15, 2);
	run<ymfm::ym2414>("ym2414", 10, 1);
	run<ymfm::ym2413>("ym2413", 11, 1);
	run<ymfm::ym2423>("ym2423", 12, 1);
	run<ymfm::ymf281>("ymf281", 13, 1);
	run<ymfm::ds1001>("ds1001", 14, 1);
	return 0;
}
