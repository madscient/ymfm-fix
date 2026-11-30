// OPL timer 1 / status behaviour on the AdLib detection sequence (upstream
// issue #73), ymfm (ym3812, ymf262) vs Nuked-OPL2-Lite.
// Nuked-OPL3 has no timers or status register, so OPL2-Lite is the
// only Nuked model with an OPL timer. One OPL2_Generate() = one sample
// = 72 phiM at 3.579545 MHz. ymf262 runs at 14.31818 MHz (288 phiM/sample),
// which gives the same 49716 Hz sample rate.
#include <cstdio>
#include <cstdlib>
#include <algorithm>
#include "timer_host.h"
#include "ymfm_opl.h"
extern "C" {
#include "opl2.h"
}

typedef ymfm_rig<ymfm::ym3812, 72> ymfm_opl2;
typedef ymfm_rig<ymfm::ymf262, 288> ymfm_opl3;

struct nuked_opl2
{
	opl2_chip *c;
	uint64_t samples = 0;
	nuked_opl2() { c = new opl2_chip; OPL2_Reset(c, 49716); }
	~nuked_opl2() { delete c; }
	void gen(int n = 1) { int16_t s; while (n-- > 0) { OPL2_Generate(c, &s); samples++; } }
	void w(uint8_t r, uint8_t v) { OPL2_WriteReg(c, r, v); }
	uint8_t st() { return OPL2_ReadStatus(c); }
};

struct det { uint8_t s1; int first; int32_t dur; int irq_at; };

// Detection sequence (as in the MAME sb16_ct2720 TODO note and the Wolf3D
// PC source): $04=$60, $04=$80, read S1, $02=$FF, $04=$21, wait, read S2.
// Returns phiM from the $04=$21 write until (status & 0xE0) == 0xC0.
template<class R>
static det detect_ymfm(int phase)
{
	R r;
	r.step(1000);
	r.write(4, 0x60); r.step(300);
	r.write(4, 0x80); r.step(300);
	uint8_t s1 = r.chip.read(0);
	r.write(2, 0xff); r.step(300);
	r.step(phase);
	size_t mark = r.h.timerlog[0].size();
	size_t imark = r.h.irqlog.size();
	uint64_t t0 = r.h.now;
	r.write(4, 0x21);
	int first = -1;
	for (int i = 0; i < 400000; i++)
	{
		if ((r.chip.read(0) & 0xe0) == 0xc0) { first = int(r.h.now - t0); break; }
		r.step();
	}
	int32_t dur = (r.h.timerlog[0].size() > mark) ? r.h.timerlog[0][mark].second : -9;
	int irq_at = -1;
	for (size_t i = imark; i < r.h.irqlog.size(); i++) if (r.h.irqlog[i].second) { irq_at = int(r.h.irqlog[i].first - t0); break; }
	return { s1, first, dur, irq_at };
}

static det detect_nuked(int phase)
{
	nuked_opl2 n;
	n.gen(10);
	n.w(4, 0x60); n.gen(2);
	n.w(4, 0x80); n.gen(2);
	uint8_t s1 = n.st();
	n.w(2, 0xff); n.gen(2);
	n.gen(phase);
	uint64_t t0 = n.samples;
	n.w(4, 0x21);
	int first = -1;
	for (int i = 0; i < 100; i++)
	{
		if ((n.st() & 0xe0) == 0xc0) { first = int(n.samples - t0); break; }
		n.gen();
	}
	return { s1, first, 0, -1 };
}

static void e1_detect()
{
	printf("== E1 detection sequence, time from $04=$21 to status&0xE0==0xC0\n");
	{
		int mn = 1 << 30, mx = -1; uint8_t s1 = 0; int32_t dur = 0; int irq = 0;
		for (int p = 0; p < 4 * 72; p++)
		{
			det d = detect_ymfm<ymfm_opl2>(p);
			mn = std::min(mn, d.first); mx = std::max(mx, d.first); s1 = d.s1; dur = d.dur; irq = d.irq_at;
		}
		printf("ymfm ym3812 @3.579545MHz: S1=%02X, ymfm_set_timer(0,%d), C0 after %d..%d phiM (%.2f..%.2f us), IRQ at +%d\n",
			s1, dur, mn, mx, mn * 1e6 / 3579545.0, mx * 1e6 / 3579545.0, irq);
	}
	{
		int mn = 1 << 30, mx = -1; uint8_t s1 = 0; int32_t dur = 0; int irq = 0;
		for (int p = 0; p < 4 * 288; p++)
		{
			det d = detect_ymfm<ymfm_opl3>(p);
			mn = std::min(mn, d.first); mx = std::max(mx, d.first); s1 = d.s1; dur = d.dur; irq = d.irq_at;
		}
		printf("ymfm ymf262 @14.31818MHz: S1=%02X, ymfm_set_timer(0,%d) -> prescale %d, C0 after %d..%d phiM (%.2f..%.2f us), IRQ at +%d\n",
			s1, dur, dur / (4 * 36), mn, mx, mn * 1e6 / 14318180.0, mx * 1e6 / 14318180.0, irq);
	}
	{
		printf("nuked OPL2-Lite: ");
		for (int p = 0; p < 8; p++)
		{
			det d = detect_nuked(p);
			printf("[phase %d: S1=%02X, C0 after %d samples = %.2f us] ", p, d.s1, d.first, d.first * 72 * 1e6 / 3579545.0);
		}
		printf("\n");
	}
}

// Pass/fail for a status read D microseconds after the $04=$21 write.
static void e2_threshold()
{
	printf("== E2 detection result when S2 is read D us after $04=$21 (pass = 0xC0)\n");
	printf("   D[us] | ymfm ym3812 | ymfm ymf262 | nuked OPL2-Lite (passing phases / 4)\n");
	det y2 = detect_ymfm<ymfm_opl2>(0), y3 = detect_ymfm<ymfm_opl3>(0);
	det nk[4];
	for (int p = 0; p < 4; p++) nk[p] = detect_nuked(p);
	for (int D = 10; D <= 100; D += 10)
	{
		bool p2 = y2.first * 1e6 / 3579545.0 <= D;
		bool p3 = y3.first * 1e6 / 14318180.0 <= D;
		int pn = 0;
		for (int p = 0; p < 4; p++) if (nk[p].first * 72 * 1e6 / 3579545.0 <= D) pn++;
		printf("   %5d | %-11s | %-11s | %d/4\n", D, p2 ? "pass" : "FAIL", p3 ? "pass" : "FAIL", pn);
	}
}

// Does anything in the sequence change the OPL3 prescale?
static void e3_prescale()
{
	printf("== E3 ymf262 prescale (from sample_rate(14318180) and from the timer duration)\n");
	ymfm_opl3 r;
	auto ps = [&]() { return 14318180.0 / (r.chip.sample_rate(14318180) * 36.0); };
	printf("after construct+reset: sample_rate=%u (prescale %.3f)\n", r.chip.sample_rate(14318180), ps());
	r.write(4, 0x60); r.write(4, 0x80);
	printf("after $04=$60,$04=$80: sample_rate=%u (prescale %.3f)\n", r.chip.sample_rate(14318180), ps());
	r.chip.write(2, 0x05); r.chip.write(3, 0x01);  // NEW=1
	printf("after NEW=1: sample_rate=%u (prescale %.3f)\n", r.chip.sample_rate(14318180), ps());
	r.chip.reset();
	printf("after chip.reset(): sample_rate=%u (prescale %.3f)\n", r.chip.sample_rate(14318180), ps());
	r.write(2, 0xff); r.write(4, 0x21);
	printf("timer A with $02=$FF: ymfm_set_timer(0,%d) = 4*36*%d\n", r.h.timerlog[0].back().second, r.h.timerlog[0].back().second / 144);
}

// Side check: overflow while masked, then unmask.
static void e4_mask()
{
	printf("== E4 (side) T1 overflows while masked ($04=$41), then $04=$01 (unmask, keep running)\n");
	{
		ymfm_opl2 r;
		r.step(1000);
		r.write(4, 0x80); r.write(2, 0xff); r.write(4, 0x41);
		r.step(72 * 20);
		uint8_t a = r.chip.read(0);
		r.write(4, 0x01);
		uint8_t b = r.chip.read(0);
		printf("ymfm ym3812: masked status=%02X, right after unmask=%02X, irq=%d\n", a, b, int(r.h.irq));
	}
	{
		nuked_opl2 n;
		n.gen(10);
		n.w(4, 0x80); n.w(2, 0xff); n.w(4, 0x41);
		n.gen(20);
		uint8_t a = n.st();
		n.w(4, 0x01);
		uint8_t b = n.st();
		printf("nuked OPL2-Lite: masked status=%02X, right after unmask=%02X\n", a, b);
	}
}

int main()
{
	e1_detect();
	e2_threshold();
	e3_prescale();
	e4_mask();
	return 0;
}
