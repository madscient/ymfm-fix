// Bit 7 of $14 on the YM2414, ymfm vs YM2414-LLE.
//
// On the YM2151 this bit makes every overflow of timer A key all operators on (CSM).
// YM2414-LLE does not read it, and a real YM2414 stays silent with it.
//
// usage: opz_csm_cmp
// Channel 0 is set up with AR 31 and RR 10, timer A overflows every 1021 samples, and
// after the write to $14 nothing is written for 5200 samples. For each value of $14:
// how many times timer A overflows, how many times the envelope attacks, and the
// lowest attenuation (ymfm's units, 1023 is silence). The period is this long because
// YM2414-LLE (8f41d04) does not take a write to $10, only the two bits of $11.
// A register key on, read in the same way, shows that an attack would be seen.
// Exit code 1 if the overflows, the attacks or the lowest attenuation differ.
//
// YM2414-LLE keys on one operator only: eg_level_l holds one slot at a time, and the
// lowest value over a sample is that operator's while the others stay at 4095. In CSM
// mode all operators would attack, which the lowest value shows just as well.
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <vector>
#include "timer_host.h"

extern "C" {
#include "opz_lle.h"
}

#define private public
#define protected public
#include "ymfm_opz.h"
#undef private
#undef protected

static const int PERIOD = 1021, SAMPLES = 5200;

struct lle_side
{
	ym2414_t *c;
	std::vector<int> levels;
	int cycle = 0, low = 4095, overflows = 0, last = 0;
	lle_side()
	{
		c = static_cast<ym2414_t *>(calloc(1, sizeof(ym2414_t)));
		c->input.n_cs = 1;
		c->input.n_wr = 1;
		c->input.n_rd = 1;
		c->input.n_ic = 0;
		cycles(4096);
		c->input.n_ic = 1;
		cycles(64 * 8);
	}
	~lle_side() { free(c); }
	void cycles(int n)
	{
		for (int i = 0; i < n; i++)
		{
			for (int clk = 0; clk < 2; clk++)
			{
				OPZLLE_Clock(c, clk);
				low = std::min(low, c->eg_level_l[0] & 4095);
				overflows += c->timer_a_of && !last;
				last = c->timer_a_of;
			}
			if (++cycle == 64)
			{
				levels.push_back(low / 4);
				cycle = 0;
				low = 4095;
			}
		}
	}
	void bus(int a0, int d)
	{
		c->input.a0 = a0;
		c->input.data = d;
		c->input.n_cs = 0;
		c->input.n_wr = 0;
		cycles(8);
		c->input.n_cs = 1;
		c->input.n_wr = 1;
		cycles(16);
	}
	void write(int r, int v)
	{
		bus(0, r);
		bus(1, v);
		cycles(256);
	}
	void key() { write(0x08, 0x08); }
	void run(size_t n) { cycles(int(n) * 64); }
	void clear()
	{
		levels.clear();
		overflows = 0;
	}
};

struct ymfm_side
{
	timer_host h;
	ymfm::ym2414 chip;
	std::vector<int> levels;
	int overflows = 0;
	ymfm_side() : chip(h) { chip.reset(); }
	void write(int r, int v)
	{
		chip.write(0, uint8_t(r));
		chip.write(1, uint8_t(v));
	}
	// an ymfm without the fix of upstream issue 20 keys on with bit 6 of $20, and
	// restores $E0-$FF from a preset memory on a $08 write
	void key()
	{
		write(0x08, 0x78);
		for (int o = 0; o < 32; o += 8)
			write(0xe0 + o, 0x0a);
		write(0x20, 0xc7);
	}
	void run(size_t n)
	{
		ymfm::ym2414::output_data o;
		while (n--)
		{
			for (int i = 0; i < 64; i++)
			{
				size_t before = h.timerlog[0].size();
				h.tick();
				overflows += h.timerlog[0].size() != before;
			}
			chip.generate(&o, 1);
			levels.push_back(chip.m_fm.debug_channel(0)->debug_operator(0)->m_env_attenuation);
		}
	}
	void clear()
	{
		levels.clear();
		overflows = 0;
	}
};

struct result { int overflows, attacks, lowest; };

template<class S> static result play(int mode)
{
	S s;
	s.write(0x15, 0x01);
	s.write(0x0a, 0x04);
	s.write(0x08, 0x00);
	s.write(0x20, 0x87);
	for (int o = 0; o < 32; o += 8)
	{
		s.write(0x40 + o, 0x01);
		s.write(0x40 + o, 0x80);
		s.write(0x60 + o, 0x7f);
		s.write(0x80 + o, 31);
		s.write(0xa0 + o, 0x00);
		s.write(0xc0 + o, 0x00);
		s.write(0xc0 + o, 0x20);
		s.write(0xe0 + o, 0x0a);
	}
	s.write(0x28, 0x4a);
	s.write(0x30, 0x01);
	s.write(0x10, (1024 - PERIOD) >> 2);
	s.write(0x11, (1024 - PERIOD) & 3);
	s.clear();
	s.run(16);
	if (mode < 0)
		s.key();
	else
		s.write(0x14, mode);
	s.run(SAMPLES);
	result r = { s.overflows, 0, 1023 };
	for (size_t i = 1; i < s.levels.size(); i++)
	{
		// an attack jumps to 0; the release only raises the attenuation
		r.attacks += s.levels[i] < s.levels[i - 1] - 8;
		r.lowest = std::min(r.lowest, s.levels[i]);
	}
	return r;
}

int main()
{
	int differ = 0;
	for (int mode : { -1, 0x00, 0x01, 0x05, 0x80, 0x81, 0x85, 0x8f, 0xf1 })
	{
		result a = play<lle_side>(mode), b = play<ymfm_side>(mode);
		bool same = a.attacks == b.attacks && a.lowest == b.lowest && std::abs(a.overflows - b.overflows) <= 1;
		differ += !same;
		if (mode < 0)
			printf("key on with $08: ");
		else
			printf("$14 = %02X:        ", mode);
		printf("overflows %2d/%2d, attacks %2d/%2d, lowest attenuation %4d/%4d (YM2414-LLE/ymfm)  %s\n",
			a.overflows, b.overflows, a.attacks, b.attacks, a.lowest, b.lowest, same ? "ok" : "DIFFERS");
	}
	printf("%d settings differ\n", differ);
	return differ ? 1 : 0;
}
