// Nuked-OPM and Nuked-OPL2-Lite for csm_cmp, apart from Nuked-OPN2, whose header
// defines the same type names.
#include "ref_side.h"
extern "C" {
#include "opm.h"
#include "opl2.h"
}

struct nuked_opm : ref_side
{
	opm_t c;
	nuked_opm() { OPM_Reset(&c, opm_flags_none); }
	void sample() override
	{
		int32_t o[2];
		for (int i = 0; i < 32; i++)
			OPM_Clock(&c, o, nullptr, nullptr, nullptr);
	}
	void write(uint8_t a, uint8_t d) override
	{
		OPM_Write(&c, 0, a);
		sample();
		OPM_Write(&c, 1, d);
		sample();
		sample();
	}
	int level() override { return c.eg_level[0]; }
	bool released() override { return c.eg_state[0] == 3; }
};

struct nuked_opl2 : ref_side
{
	opl2_chip c;
	nuked_opl2() { OPL2_Reset(&c, 49716); }
	void sample() override
	{
		int16_t o;
		OPL2_Generate(&c, &o);
	}
	void write(uint8_t a, uint8_t d) override
	{
		sample();
		OPL2_WriteReg(&c, a, d);
		sample();
		sample();
	}
	int level() override { return c.slot[0].eg_rout * 2; }
	bool released() override { return c.slot[0].eg_gen == 3; }
};

ref_side *make_nuked_opm() { return new nuked_opm; }
ref_side *make_nuked_opl2() { return new nuked_opl2; }
