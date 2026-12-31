// Saved states of the ymfm chips under pseudo-random register writes.
//
// For each chip: write a random register every 7 samples, and save the state every
// 5003 samples. Each time, a second chip is made and restored from that state. It
// gets the same writes from then on, so its output must stay equal to the output of
// the first chip. Prints a hash of the output, how many of the values of the second
// chip were apart, and the size and a hash of the saved states. The exit code is 1 if
// any value was apart.
//
// To see that a change to shared code leaves the states of the other chips alone,
// build two versions of ymfm and compare the lines.
//
// The OPM, OPP and OPZ also run a sequence of mostly total levels and ramp speeds,
// with three writes in the same sample, so that a level written without the ramp is
// often followed at once by one with the ramp.
//
// usage: state_hash
#include <cstdint>
#include <cstdio>
#include <memory>
#include <vector>
#include "ymfm_misc.h"
#include "ymfm_opl.h"
#include "ymfm_opm.h"
#include "ymfm_opn.h"
#include "ymfm_opq.h"
#include "ymfm_opz.h"

class quiet_host : public ymfm::ymfm_interface
{
public:
	uint8_t ymfm_external_read(ymfm::access_class, uint32_t address) override { return uint8_t(address * 13 + 7); }
};

static uint32_t fnv(uint32_t hash, uint32_t value)
{
	for (int b = 0; b < 4; b++)
		hash = (hash ^ ((value >> (8 * b)) & 0xff)) * 16777619u;
	return hash;
}

static uint32_t total_apart;

// ports: number of address/data port pairs (address at 2*p, data at 2*p+1); 0 for a
// chip that takes the register number as the offset
template<class Chip>
static void run(const char *name, uint32_t seed, int ports, bool levels = false)
{
	quiet_host host, host2;
	Chip chip(host);
	std::unique_ptr<Chip> twin;
	chip.reset();
	uint32_t rng_state = seed, out_hash = 2166136261u, state_hash = 2166136261u, size = 0, apart = 0, nonzero = 0;
	auto rng = [&] { rng_state = rng_state * 1664525u + 1013904223u; return rng_state >> 8; };
	auto put = [&](uint32_t port, uint32_t address, uint32_t data)
	{
		for (Chip *c : { &chip, twin.get() })
			if (c != nullptr)
			{
				if (ports != 0)
					c->write(2 * port, uint8_t(address));
				c->write(ports != 0 ? 2 * port + 1 : address & 0xff, uint8_t(data));
			}
	};
	typename Chip::output_data out, out2;
	for (int i = 0; i < 150000; i++)
	{
		if (!levels && i % 7 == 0)
		{
			uint32_t r = rng();
			put(ports != 0 ? rng() % ports : 0, r, r >> 8);
		}
		else if (levels && i % 97 == 0)
			for (int n = 0; n < 3; n++)
			{
				uint32_t r = rng(), address = r & 0xff, data = (r >> 8) & 0xff, kind = (r >> 16) & 15;
				if (kind < 9)
					address = 0x60 | (address & 0x1f);
				else if (kind < 11)
					address &= 7, data &= 0x1f;
				else if (kind < 13)
				{
					// key on: with $08, or with $20-$27 after it for versions of the
					// YM2414 that take the key on from there
					put(0, 0x08, data | 0x78);
					address = 0x20 | (data & 7);
					data |= 0xc0;
				}
				else if (kind < 14)
					address = 0x80 | (address & 0x1f), data |= 0x1f;
				put(0, address, data);
			}
		chip.generate(&out, 1);
		for (uint32_t o = 0; o < Chip::OUTPUTS; o++)
		{
			out_hash = fnv(out_hash, uint32_t(out.data[o]));
			nonzero += out.data[o] != 0;
		}
		if (twin)
		{
			twin->generate(&out2, 1);
			for (uint32_t o = 0; o < Chip::OUTPUTS; o++)
				apart += out.data[o] != out2.data[o];
		}
		if (i % 5003 == 5002)
		{
			std::vector<uint8_t> buffer;
			ymfm::ymfm_saved_state save(buffer, true);
			chip.save_restore(save);
			size = uint32_t(buffer.size());
			for (uint8_t b : buffer)
				state_hash = fnv(state_hash, b);
			twin.reset(new Chip(host2));
			twin->reset();
			ymfm::ymfm_saved_state restore(buffer, false);
			twin->save_restore(restore);
		}
	}
	total_apart += apart;
	printf("%-8s %-6s %u  output %08X (%u nonzero)  restored: %u apart  states %08X (%u bytes)\n", name, levels ? "levels" : "all", seed, out_hash, nonzero, apart, state_hash, size);
}

int main()
{
	for (uint32_t seed = 1; seed <= 2; seed++)
	{
		run<ymfm::ym2151>("ym2151", seed, 1);
		run<ymfm::ym2164>("ym2164", seed, 1);
		run<ymfm::ym2414>("ym2414", seed, 1);
		run<ymfm::ym2151>("ym2151", seed, 1, true);
		run<ymfm::ym2164>("ym2164", seed, 1, true);
		run<ymfm::ym2414>("ym2414", seed, 1, true);
		run<ymfm::ym3806>("ym3806", seed, 0);
		run<ymfm::ym3526>("ym3526", seed, 1);
		run<ymfm::y8950>("y8950", seed, 1);
		run<ymfm::ym3812>("ym3812", seed, 1);
		run<ymfm::ymf262>("ymf262", seed, 2);
		run<ymfm::ymf289b>("ymf289b", seed, 2);
		run<ymfm::ymf278b>("ymf278b", seed, 3);
		run<ymfm::ym2413>("ym2413", seed, 1);
		run<ymfm::ym2423>("ym2423", seed, 1);
		run<ymfm::ymf281>("ymf281", seed, 1);
		run<ymfm::ds1001>("ds1001", seed, 1);
		run<ymfm::ym2203>("ym2203", seed, 1);
		run<ymfm::ym2608>("ym2608", seed, 2);
		run<ymfm::ymf288>("ymf288", seed, 2);
		run<ymfm::ym2610>("ym2610", seed, 2);
		run<ymfm::ym2612>("ym2612", seed, 2);
	}
	printf("%u values apart after restoring\n", total_apart);
	return total_apart != 0;
}
