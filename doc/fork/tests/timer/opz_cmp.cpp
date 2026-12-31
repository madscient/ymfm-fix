// YM2414 timer periods, ymfm vs YM2414-LLE.
//
// YM2414-LLE counts timer B once every 32 samples (2048 clocks), as the YM2164 does.
// The YM2151 counts it every 16 samples.
//
// usage: opz_timer_cmp
// For each value of the timer: the clocks between two overflows. Timer A only gets the
// two low bits ($11), because YM2414-LLE (8f41d04) does not take a write to $10. It
// also drops the status of timer A at once, so its overflows are read from the counter.
// Exit code 1 if a period differs.
#include <cstdint>
#include <cstdio>
#include <cstdlib>

#include "timer_host.h"
#include "ymfm_opz.h"

extern "C" {
#include "opz_lle.h"
}

struct lle_side
{
	ym2414_t *c;
	uint64_t now = 0;
	lle_side()
	{
		c = static_cast<ym2414_t *>(calloc(1, sizeof(ym2414_t)));
		c->input.n_cs = c->input.n_wr = c->input.n_rd = 1;
		cycles(4096);
		c->input.n_ic = 1;
		cycles(512);
	}
	~lle_side() { free(c); }
	void cycles(int n)
	{
		for (; n > 0; n--, now++)
			for (int clk = 0; clk < 2; clk++)
				OPZLLE_Clock(c, clk);
	}
	void write(int r, int v)
	{
		for (int a0 = 0; a0 < 2; a0++)
		{
			c->input.a0 = a0;
			c->input.data = a0 ? v : r;
			c->input.n_cs = c->input.n_wr = 0;
			cycles(8);
			c->input.n_cs = c->input.n_wr = 1;
			cycles(56);
		}
	}
	uint64_t period(int timer)
	{
		uint64_t at[2] = { 0, 0 };
		for (uint64_t &t : at)
		{
			while (overflow(timer))
				cycles(1);
			while (!overflow(timer))
				cycles(1);
			t = now;
		}
		return at[1] - at[0];
	}
	bool overflow(int timer) const { return (timer == 0 ? c->timer_a_of : c->timer_b_of) != 0; }
};

struct ymfm_side : ymfm_rig<ymfm::ym2414, 64>
{
	uint64_t period(int timer)
	{
		// the durations given to the host: the first one is shortened by the free-running divider
		size_t const n = h.timerlog[timer].size();
		while (h.timerlog[timer].size() < n + 2)
			step();
		return h.timerlog[timer][n + 1].first - h.timerlog[timer][n].first;
	}
};

int main()
{
	int bad = 0;
	printf("timer  value  ymfm    YM2414-LLE   (clocks)\n");
	auto line = [&](int timer, int value)
	{
		lle_side lle;
		ymfm_side ymfm;
		uint64_t p[2];
		auto run = [&](auto &chip)
		{
			chip.write(timer == 0 ? 0x11 : 0x12, uint8_t(value));
			chip.write(0x14, timer == 0 ? 0x05 : 0x0a);
			return chip.period(timer);
		};
		p[0] = run(ymfm);
		p[1] = run(lle);
		bad += p[0] != p[1];
		printf("  %c    %3d  %7u  %7u%s\n", 'A' + timer, value, unsigned(p[0]), unsigned(p[1]), p[0] != p[1] ? "  DIFFERS" : "");
	};
	for (int value : { 0, 1, 3 })
		line(0, value);
	for (int value : { 0, 200, 254, 255 })
		line(1, value);
	printf("%d of 7 periods differ\n", bad);
	return bad != 0;
}
