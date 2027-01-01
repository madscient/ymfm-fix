// One operator of one chip as eg_decay_cmp sees it.
#pragma once

struct eg_side
{
	virtual ~eg_side() {}
	virtual void write(int a, int d) = 0;   // takes a few samples
	virtual void run(int samples) = 0;
	virtual int level() = 0;                // in ymfm's units, 10 bits of 0.09375 dB
};
eg_side *make_ref_opm(bool opp);
eg_side *make_ref_opz();
eg_side *make_ref_opl2();
eg_side *make_ref_opl3();
eg_side *make_ref_opll();
