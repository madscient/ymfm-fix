// YM2151 timer / IRQ / busy timing, ymfm vs Nuked-OPM (upstream issue #52).
// All times are master clocks (phiM). Nuked-OPM: one OPM_Clock() = 2 phiM
// (32 OPM_Clock per sample, sample = phiM/64).
#include <cstdlib>
#include <cstdio>
#include <vector>
#include <algorithm>
#include "timer_host.h"
#include "ymfm_opm.h"
extern "C" {
#include "opm.h"
}

static const double PHIM = 3579545.0;
static double us(double clocks) { return clocks * 1e6 / PHIM; }

// ---------------------------------------------------------------- Nuked rig
struct nuked_opm
{
	opm_t *c;
	uint64_t now = 0;  // phiM
	nuked_opm() { c = new opm_t; OPM_Reset(c, 0); }
	~nuked_opm() { delete c; }
	void clk(int n = 1) { while (n-- > 0) { OPM_Clock(c, nullptr, nullptr, nullptr, nullptr); now += 2; } }
	uint8_t st() { return OPM_Read(c, 1); }
	int irq() { return OPM_ReadIRQ(c); }
	void wait_ready() { int g = 0; while ((st() & 0x80) && g++ < 1000) clk(); clk(2); }
	void write(uint8_t a, uint8_t d)
	{
		wait_ready();
		OPM_Write(c, 0, a); clk(4);
		OPM_Write(c, 1, d); clk(1);
		wait_ready();
	}
};

typedef ymfm_rig<ymfm::ym2151, 64> ymfm_opm;

static void setup_timer_a(ymfm_opm &y, int na) { y.write(0x10, na >> 2); y.write(0x11, na & 3); }
static void setup_timer_a(nuked_opm &n, int na) { n.write(0x10, na >> 2); n.write(0x11, na & 3); }

// ------------------------------------------------ E1: timer A/B period
static void e1_period()
{
	printf("== E1 timer period (status-flag rise to rise, flag cleared by writing $14 after each rise)\n");
	const int nas[] = { 0, 512, 1000, 1014, 1020 };
	for (int na : nas)
	{
		std::vector<uint64_t> ry, rn;
		{
			ymfm_opm y;
			setup_timer_a(y, na);
			y.write(0x14, 0x15);
			uint8_t prev = 0;
			for (uint64_t i = 0; i < 64ull * 1024 * 8 && ry.size() < 6; i++)
			{
				y.step();
				uint8_t s = y.chip.read(1) & 1;
				if (s && !prev) { ry.push_back(y.h.now); y.chip.write(1, 0x15); s = y.chip.read(1) & 1; }
				prev = s;
			}
		}
		{
			nuked_opm n;
			setup_timer_a(n, na);
			n.write(0x14, 0x15);
			uint8_t prev = 0;
			for (uint64_t i = 0; i < 32ull * 1024 * 8 && rn.size() < 6; i++)
			{
				n.clk();
				uint8_t s = n.st() & 1;
				if (s && !prev) { rn.push_back(n.now); OPM_Write(n.c, 1, 0x15); }
				prev = s;
			}
		}
		printf("NA=%4d expected (1024-NA)*64=%6d | ymfm intervals:", na, (1024 - na) * 64);
		for (size_t i = 1; i < ry.size(); i++) printf(" %llu", (unsigned long long)(ry[i] - ry[i - 1]));
		printf(" | nuked intervals:");
		for (size_t i = 1; i < rn.size(); i++) printf(" %llu", (unsigned long long)(rn[i] - rn[i - 1]));
		printf("\n");
	}
}

// ---------------------------------- E1b: first overflow after load, by phase
static void e1b_first(bool timer_b)
{
	const int na = 1014, nb = 0xf0;
	const int expect = timer_b ? 16 * (256 - nb) * 64 : (1024 - na) * 64;
	printf("== E1b first %s overflow after the load write ($14=%s), expected full period %d phiM\n",
		timer_b ? "timer B" : "timer A", timer_b ? "$2A" : "$15", expect);
	int ymin = 1 << 30, ymax = -1, nmin = 1 << 30, nmax = -1;
	for (int p = 0; p < (timer_b ? 1024 : 64); p++)
	{
		{
			ymfm_opm y;
			if (timer_b) y.write(0x12, nb); else setup_timer_a(y, na);
			y.step(p);
			uint64_t t0 = y.h.now;
			y.write(0x14, timer_b ? 0x2a : 0x15);
			for (int i = 0; i < expect * 2; i++) { y.step(); if (y.chip.read(1) & (timer_b ? 2 : 1)) break; }
			int d = int(y.h.now - t0);
			ymin = std::min(ymin, d); ymax = std::max(ymax, d);
		}
		{
			nuked_opm n;
			if (timer_b) n.write(0x12, nb); else setup_timer_a(n, na);
			n.clk(p);
			n.wait_ready();
			OPM_Write(n.c, 0, 0x14); n.clk(4);
			uint64_t t0 = n.now;
			OPM_Write(n.c, 1, timer_b ? 0x2a : 0x15);
			for (int i = 0; i < expect; i++) { n.clk(); if (n.st() & (timer_b ? 2 : 1)) break; }
			int d = int(n.now - t0);
			nmin = std::min(nmin, d); nmax = std::max(nmax, d);
		}
	}
	printf("ymfm  first overflow: %d..%d phiM\n", ymin, ymax);
	printf("nuked first overflow: %d..%d phiM (resolution 2 phiM)\n", nmin, nmax);
}

// ------------------- E2: IRQ / flag clear latency after writing $15 to $14
static void e2_clear_latency()
{
	printf("== E2 latency from data write $14=$15 (flag A set, IRQ asserted) to IRQ low / status bit0 low\n");
	const int na = 1014;
	// ymfm
	{
		int lmin = 1 << 30, lmax = -1, smin = 1 << 30, smax = -1;
		for (int d = 0; d < 128; d++)
		{
			ymfm_opm y;
			setup_timer_a(y, na);
			y.write(0x14, 0x15);
			int g = 0;
			while (!y.h.irq && g++ < 1000000) y.step();
			if (!y.h.irq) { printf("ymfm: IRQ never asserted\n"); return; }
			y.step(d);
			size_t mark = y.h.irqlog.size();
			uint64_t t0 = y.h.now;
			y.chip.write(1, 0x15);
			int sl = (y.chip.read(1) & 1) ? -1 : 0;
			int il = -1;
			for (size_t i = mark; i < y.h.irqlog.size(); i++) if (!y.h.irqlog[i].second) { il = int(y.h.irqlog[i].first - t0); break; }
			lmin = std::min(lmin, il); lmax = std::max(lmax, il);
			smin = std::min(smin, sl); smax = std::max(smax, sl);
		}
		printf("ymfm : IRQ low after %d..%d phiM, status bit0 low after %d..%d phiM (host: default sync, zero delay)\n", lmin, lmax, smin, smax);
	}
	// Nuked
	{
		int hist_irq[16] = { 0 }, hist_st[16] = { 0 };
		int other = 0;
		for (int d = 0; d < 64; d++)
		{
			nuked_opm n;
			setup_timer_a(n, na);
			n.write(0x14, 0x15);
			int g = 0;
			while (!n.irq() && g++ < 100000) n.clk();
			n.clk(d);
			if (!n.irq()) { other++; continue; }
			OPM_Write(n.c, 1, 0x15);  // address $14 is still latched
			int ci = -1, cs = -1;
			for (int k = 1; k <= 15; k++)
			{
				n.clk();
				if (cs < 0 && !(n.st() & 1)) cs = k;
				if (ci < 0 && !n.irq()) ci = k;
			}
			if (ci >= 0) hist_irq[ci]++;
			if (cs >= 0) hist_st[cs]++;
		}
		printf("nuked: OPM_Clock calls after the write until IRQ low:");
		for (int k = 0; k < 16; k++) if (hist_irq[k]) printf(" %d calls x%d", k, hist_irq[k]);
		printf("\nnuked: OPM_Clock calls after the write until status bit0 low:");
		for (int k = 0; k < 16; k++) if (hist_st[k]) printf(" %d calls x%d", k, hist_st[k]);
		printf("\n(write lands somewhere inside the 2 phiM before the first call, so k calls = (2k-2, 2k] phiM)\n");
		if (other) printf("nuked: %d runs skipped (IRQ already low)\n", other);
	}
}

// ---------------------------------------------- E3: busy after a data write
static void e3_busy()
{
	printf("== E3 busy flag after a data write\n");
	{
		ymfm_opm y;
		y.step(1000);
		uint64_t t0 = y.h.now;
		y.write(0x0f, 0x00);
		int first = (y.chip.read(1) & 0x80) ? 0 : -1;
		int g = 0;
		while ((y.chip.read(1) & 0x80) && g++ < 100000) y.step();
		printf("ymfm : busy visible from +%d, ends at +%llu phiM\n", first, (unsigned long long)(y.h.now - t0));
	}
	{
		nuked_opm n;
		n.clk(1000);
		OPM_Write(n.c, 0, 0x0f); n.clk(4);
		uint64_t t0 = n.now;
		OPM_Write(n.c, 1, 0x00);
		int on = -1, off = -1;
		for (int k = 1; k < 100; k++)
		{
			n.clk();
			int b = (n.st() & 0x80) != 0;
			if (on < 0 && b) on = k;
			if (on >= 0 && off < 0 && !b) { off = k; break; }
		}
		printf("nuked: busy first seen after %d calls, gone after %d calls (= %d phiM from the write, +-2)\n", on, off, off * 2);
		(void)t0;
	}
}

// ---- E4: ymfm unchanged, host defers engine_check_interrupts() by N phiM
static void e4_deferred_host()
{
	printf("== E4 ymfm with a host that runs engine_check_interrupts() N phiM after ymfm_sync_check_interrupts()\n");
	const int ns[] = { 5, 10 };
	for (int N : ns)
	{
		ymfm_opm y;
		y.h.check_delay = N;
		setup_timer_a(y, 1014);
		y.write(0x14, 0x15);
		int g = 0;
		while (!y.h.irq && g++ < 100000) y.step();
		if (!y.h.irq) { printf("N=%d: IRQ never asserted\n", N); continue; }
		y.step(7);
		size_t mark = y.h.irqlog.size();
		uint64_t t0 = y.h.now;
		y.chip.write(1, 0x15);
		int sl = (y.chip.read(1) & 1) ? -1 : 0;
		g = 0;
		while (y.h.irq && g++ < 100000) y.step();
		int il = -1;
		for (size_t i = mark; i < y.h.irqlog.size(); i++) if (!y.h.irqlog[i].second) { il = int(y.h.irqlog[i].first - t0); break; }
		printf("N=%2d: status bit0 low after %d phiM, IRQ low after %d phiM\n", N, sl, il);
	}
}

int main()
{
	printf("phiM = %.0f Hz, 1 phiM = %.4f us\n", PHIM, us(1));
	e1_period();
	e1b_first(false);
	e1b_first(true);
	e2_clear_latency();
	e3_busy();
	e4_deferred_host();
	return 0;
}
