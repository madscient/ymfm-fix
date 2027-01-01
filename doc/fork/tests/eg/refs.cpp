// Nuked-OPM, YM2414-LLE, Nuked-OPL2-Lite, Nuked-OPL3 and Nuked-OPLL for eg_decay_cmp,
// apart from Nuked-OPN2, whose header defines the same type names.
#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include "eg_side.h"
extern "C" {
#include "opm.h"
#include "opz_lle.h"
#include "opl2.h"
#include "opl3.h"
#include "opll.h"
}

// channel 0, C2
struct ref_opm : eg_side
{
	opm_t c;
	ref_opm(bool opp) { OPM_Reset(&c, opp ? opm_flags_ym2164 : opm_flags_none); }
	void run(int n) override
	{
		int32_t o[2];
		for (n *= 32; n > 0; n--)
			OPM_Clock(&c, o, nullptr, nullptr, nullptr);
	}
	void write(int a, int d) override
	{
		OPM_Write(&c, 0, uint8_t(a));
		run(1);
		OPM_Write(&c, 1, uint8_t(d));
		run(2);
	}
	int level() override { return c.eg_level[24]; }
};

// eg_level_l holds one slot at a time; the operators that are never keyed on stay at
// 4095, so the lowest value over a sample is the level of the one that is
struct ref_opz : eg_side
{
	ym2414_t *c = static_cast<ym2414_t *>(calloc(1, sizeof(ym2414_t)));
	int low = 4095;
	ref_opz()
	{
		c->input.n_cs = c->input.n_wr = c->input.n_rd = 1;
		run(64);
		c->input.n_ic = 1;
		run(8);
	}
	~ref_opz() override { free(c); }
	void clock(int n)
	{
		while (n-- > 0)
			for (int k = 0; k < 2; k++)
			{
				OPZLLE_Clock(c, k);
				low = std::min(low, c->eg_level_l[0] & 4095);
			}
	}
	void run(int n) override
	{
		clock(64 * (n - 1));
		low = 4095;
		clock(64);
	}
	void bus(int a0, int d)
	{
		c->input.a0 = a0;
		c->input.data = d;
		c->input.n_cs = c->input.n_wr = 0;
		clock(8);
		c->input.n_cs = c->input.n_wr = 1;
		clock(56);
	}
	void write(int a, int d) override
	{
		bus(0, a);
		bus(1, d);
		run(1);
	}
	int level() override { return low / 4; }
};

// channel 0, operator 2; the 9 bits of the envelope are doubled
struct ref_opl2 : eg_side
{
	opl2_chip c;
	ref_opl2() { OPL2_Reset(&c, 49716); }
	void run(int n) override
	{
		int16_t o[2];
		while (n-- > 0)
			OPL2_Generate(&c, o);
	}
	void write(int a, int d) override
	{
		OPL2_WriteReg(&c, uint8_t(a), uint8_t(d));
		run(3);
	}
	int level() override { return c.slot[3].eg_rout * 2; }
};

struct ref_opl3 : eg_side
{
	opl3_chip c;
	ref_opl3() { OPL3_Reset(&c, 49716); }
	void run(int n) override
	{
		int16_t o[4];
		while (n-- > 0)
			OPL3_Generate(&c, o);
	}
	void write(int a, int d) override
	{
		OPL3_WriteReg(&c, uint16_t(a), uint8_t(d));
		run(3);
	}
	int level() override { return c.slot[3].eg_rout * 2; }
};

// the 7 bits of the envelope are shifted up by 2, as ymfm stores them
struct ref_opll : eg_side
{
	opll_t c;
	ref_opll()
	{
		OPLL_Reset(&c, opll_type_ym2413);
		run(4);
	}
	void run(int n) override
	{
		int32_t o[2];
		for (n *= 18; n > 0; n--)
			OPLL_Clock(&c, o);
	}
	void write(int a, int d) override
	{
		OPLL_Write(&c, 0, uint8_t(a));
		run(1);
		OPLL_Write(&c, 1, uint8_t(d));
		run(2);
	}
	int level() override { return *std::min_element(c.eg_level, c.eg_level + 18) * 4; }
};

eg_side *make_ref_opm(bool opp) { return new ref_opm(opp); }
eg_side *make_ref_opz() { return new ref_opz; }
eg_side *make_ref_opl2() { return new ref_opl2; }
eg_side *make_ref_opl3() { return new ref_opl3; }
eg_side *make_ref_opll() { return new ref_opll; }
