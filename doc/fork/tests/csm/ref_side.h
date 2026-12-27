// One chip as csm_cmp sees it: writes, samples, and the envelope of one operator.
#pragma once
#include <cstdint>

struct ref_side
{
	virtual ~ref_side() {}
	virtual void write(uint8_t a, uint8_t d) = 0;
	virtual void sample() = 0;
	virtual int level() = 0;
	virtual bool released() = 0;
};
ref_side *make_nuked_opm();
ref_side *make_nuked_opl2();
