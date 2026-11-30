// ymfm host for timing comparisons.
// Time is counted in master clocks (phiM). ymfm_set_timer() records an
// absolute deadline; the rig calls engine_timer_expired() exactly on the
// master clock where the deadline is reached. Busy is now < busy_end.
// Mode writes and interrupt checks use the ymfm defaults, i.e. they take
// effect inside the write() call with zero delay. That choice is what the
// IRQ-latency results for ymfm measure, so it is kept explicit here.
#pragma once
#include <cstdint>
#include <cstdio>
#include <vector>
#include <utility>
#include "ymfm.h"

struct timer_host : ymfm::ymfm_interface
{
	uint64_t now = 0;
	int64_t deadline[2] = { -1, -1 };
	uint64_t busy_end = 0;
	bool irq = false;
	std::vector<std::pair<uint64_t, bool>> irqlog;
	std::vector<std::pair<uint64_t, int32_t>> timerlog[2];
	int bad_tnum = 0;
	// < 0: ymfm default (check interrupts inside the call).
	// >= 0: run engine_check_interrupts() that many master clocks later.
	int check_delay = -1;
	int64_t check_due = -1;

	void ymfm_sync_check_interrupts() override
	{
		if (check_delay < 0)
			m_engine->engine_check_interrupts();
		else if (check_due < 0)
			check_due = int64_t(now) + check_delay;
	}

	void ymfm_set_timer(uint32_t tnum, int32_t dur) override
	{
		if (tnum > 1) { bad_tnum++; return; }
		timerlog[tnum].push_back({ now, dur });
		deadline[tnum] = (dur < 0) ? -1 : int64_t(now) + dur;
	}
	void ymfm_set_busy_end(uint32_t clocks) override { busy_end = now + clocks; }
	bool ymfm_is_busy() override { return now < busy_end; }
	void ymfm_update_irq(bool a) override { irq = a; irqlog.push_back({ now, a }); }

	// advance one master clock, firing any timer whose deadline is now
	void tick()
	{
		now++;
		for (uint32_t t = 0; t < 2; t++)
			if (deadline[t] >= 0 && uint64_t(deadline[t]) == now)
			{
				deadline[t] = -1;
				m_engine->engine_timer_expired(t);
			}
		if (check_due >= 0 && uint64_t(check_due) <= now)
		{
			check_due = -1;
			m_engine->engine_check_interrupts();
		}
	}
};

// Chip: ymfm chip class. SAMPLE: master clocks per generate() sample.
template<class Chip, int SAMPLE>
struct ymfm_rig
{
	timer_host h;
	Chip chip;
	typename Chip::output_data out[1];
	ymfm_rig() : chip(h) { chip.reset(); }
	void step(uint64_t n = 1)
	{
		while (n--)
		{
			h.tick();
			if (h.now % SAMPLE == 0)
				chip.generate(out, 1);
		}
	}
	void write(uint8_t a, uint8_t d) { chip.write(0, a); chip.write(1, d); }
};
