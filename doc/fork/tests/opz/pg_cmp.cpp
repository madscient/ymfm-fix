// YM2414 phase increment per operator, ymfm vs YM2414-LLE (upstream issue #81).
//
// All 8 channels and all 32 operators get the same settings, so every slot of
// YM2414-LLE computes the same phase increment; its pg_add (20 bits, added to
// the phase once per sample) is read directly, and the run checks that it is
// the same on every cycle. ymfm's increment is the average advance of channel 0
// operator 0's phase over a number of samples (fixed frequency mode keeps a
// fractional sub step, so its increment is not constant from sample to sample).
// ymfm's increment is taken modulo 2^20 before the comparison.
//
// usage: opz_pg_cmp [ratio|fixed|kc|dt|all] [worst-N]
//   ratio: KC 0x0E 0x4A 0x7E, KF 0 and 32, MUL 0-15, FINE 0-15, DT1 = DT2 = 0
//   fixed: FXR 0-7, FXF 0-15, FINE 0-15
//   kc:    every KC, bits 1-0 of $30 0-3, $0A 00h and 04h; MUL 1, FINE 0 (#80 item 2)
//   dt:    every KC (the unused note codes too), KF 0 and 63, DT1 0-7, DT2 0-3;
//          MUL 1, FINE 0. Also compares the release rate with key scaling
//          (eg_rateks) at KS 3 and RR 1, which is 6 + keycode, and does the same
//          for fixed frequency mode (FXR 0-7, FXF 3). The 32 operators each get
//          one of the 32 pairs of DT1 (FXR) and DT2; which cycle of the sample
//          belongs to which operator is measured first, by changing one operator
//          at a time. Prints the settings that differ per DT2; exit code 1 if
//          there are any.
// For each of the other modes prints how many settings give equal increments, how many are
// within 0.1 %, the largest relative difference, the settings with MUL = 0 or
// FXF = 0 and FINE >= 8 counted on their own (the case of #81), how many of the
// unequal ones differ by a multiple of 2^16, and the worst-N settings (default 12).
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <algorithm>
#include <string>
#include <vector>

extern "C" {
#include "opz_lle.h"
}

#define private public
#define protected public
#include "ymfm_opz.h"
#undef private
#undef protected

static const double CLOCK = 3579545.0;

struct lle_side
{
	ym2414_t *c;
	uint32_t count = 0;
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
			OPZLLE_Clock(c, 0);
			OPZLLE_Clock(c, 1);
			count++;
		}
	}
	// one bus access: /CS and /WR low for 8 master cycles, then 16 cycles high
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
	// the chip takes a register write when the slot it belongs to comes round,
	// so leave a full slot cycle before the next one
	void write(int reg, int val)
	{
		bus(0, reg);
		bus(1, val);
		cycles(256);
	}
	// pg_add over two sample periods; returns false if it was not constant
	bool pg_add(uint32_t &value)
	{
		uint32_t mn = 0xffffffff, mx = 0;
		for (int i = 0; i < 128; i++)
		{
			OPZLLE_Clock(c, 0);
			OPZLLE_Clock(c, 1);
			uint32_t v = uint32_t(c->pg_add[0]) & 0xfffff;
			mn = std::min(mn, v);
			mx = std::max(mx, v);
		}
		value = mx;
		return mn == mx;
	}
	// pg_add and eg_rateks on each of the 64 cycles of a sample
	void sample(uint32_t *step, int *rate)
	{
		for (int i = 0; i < 64; i++)
		{
			cycles(1);
			step[count % 64] = uint32_t(c->pg_add[0]) & 0xfffff;
			rate[count % 64] = c->eg_rateks;
		}
	}
};

struct ymfm_side
{
	ymfm::ymfm_interface intf;
	ymfm::ym2414 chip;
	ymfm_side() : chip(intf) { chip.reset(); }
	void write(int reg, int val)
	{
		chip.write(0, uint8_t(reg));
		chip.write(1, uint8_t(val));
	}
	double step(int samples)
	{
		ymfm::ym2414::output_data o;
		chip.generate(&o, 1);
		auto *op = chip.m_fm.debug_channel(0)->debug_operator(0);
		uint32_t p0 = op->m_phase;
		for (int i = 0; i < samples; i++)
			chip.generate(&o, 1);
		return double(uint32_t(op->m_phase - p0)) / samples;
	}
	// the average phase increment and the release rate of each register offset
	void all(double *step, int *rate, int samples)
	{
		ymfm::ym2414::output_data o;
		uint32_t start[32];
		chip.generate(&o, 1);
		for (auto &op : chip.m_fm.m_operator)
			start[op->opoffs()] = op->m_phase;
		for (int i = 0; i < samples; i++)
			chip.generate(&o, 1);
		for (auto &op : chip.m_fm.m_operator)
		{
			step[op->opoffs()] = double(uint32_t(op->m_phase - start[op->opoffs()])) / samples;
			rate[op->opoffs()] = op->m_cache.eg_rate[ymfm::EG_RELEASE];
		}
	}
};

struct setting
{
	bool fixed;
	int kc, kf, mul, fine;   // fixed mode: mul = FXF, kf = FXR
	int km = 0, reg0a = 0;   // bits 1-0 of $30, and $0A
	std::string name() const
	{
		char b[64];
		if (fixed)
			snprintf(b, sizeof(b), "fixed FXR=%d FXF=%2d FINE=%2d", kf, mul, fine);
		else if (km != 0 || reg0a != 0)
			snprintf(b, sizeof(b), "kc KC=%02X $30.1-0=%d $0A=%02X", kc, km, reg0a);
		else
			snprintf(b, sizeof(b), "ratio KC=%02X KF=%2d MUL=%2d FINE=%2d", kc, kf, mul, fine);
		return b;
	}
};

// write the same setting to every channel and operator of a chip
template<class Chip>
static void program(Chip &chip, const setting &s)
{
	// YM2414-LLE takes a $40-$5F write with bit 7 set as FINE/waveform only while
	// $15 bit 0 is 1 (the TX81Z sets it at power on); otherwise the write goes to
	// DT1/MUL. ymfm does not look at $15.
	chip.write(0x15, 0x01);
	chip.write(0x0a, s.reg0a);
	for (int ch = 0; ch < 8; ch++)
	{
		chip.write(0x28 + ch, s.fixed ? 0x4a : s.kc);
		// with $15 bit 0 = 1 and $0A bit 2 = 0, YM2414-LLE adds bits 1-0 to the key
		// code (upstream #80 item 2); they are 0 except in the kc mode
		chip.write(0x30 + ch, ((s.fixed ? 0 : s.kf) << 2) | s.km);
	}
	for (int op = 0; op < 32; op++)
	{
		int dt1_or_fxr = s.fixed ? s.kf : 0;
		chip.write(0x40 + op, (dt1_or_fxr << 4) | s.mul);           // bit 7 = 0: DT1/FXR and MUL/FXF
		chip.write(0x40 + op, 0x80 | s.fine);                      // bit 7 = 1: waveform 0 and FINE
		chip.write(0x80 + op, (s.fixed ? 0x20 : 0x00) | 0x1f);     // fixed mode bit, AR 31
		chip.write(0xc0 + op, 0x00);                               // DT2 0, D2R 0
	}
}

struct result
{
	setting s;
	uint32_t lle;
	double ymfm;
	double rel;
	bool steady;
};

static double hz(double inc) { return inc * (CLOCK / 64.0) / 1048576.0; }

static void report(const char *mode, std::vector<result> &rs, int worst)
{
	int equal = 0, close = 0, unsteady = 0, case81 = 0, case81_close = 0, wrap16 = 0;
	double maxrel = 0;
	for (auto &r : rs)
	{
		if (!r.steady)
			unsteady++;
		if (r.ymfm == double(r.lle))
			equal++;
		else if (std::fmod(std::fabs(r.ymfm - double(r.lle)), 65536.0) == 0)
			wrap16++;
		if (r.rel <= 0.001)
			close++;
		maxrel = std::max(maxrel, r.rel);
		if (r.s.mul == 0 && r.s.fine >= 8)
		{
			case81++;
			if (r.rel <= 0.001)
				case81_close++;
		}
	}
	printf("== %s: %zu settings, equal %d, within 0.1%% %d, largest difference %.4f%%, LLE pg_add not constant %d\n",
		mode, rs.size(), equal, close, maxrel * 100, unsteady);
	printf("   MUL/FXF = 0 and FINE >= 8: %d settings, within 0.1%% %d\n", case81, case81_close);
	// YM2414-LLE cuts FINE x frequency to 20 bits before the >> 4, so when that
	// product overflows its FINE term is short by a multiple of 2^16
	printf("   not equal, differing by a multiple of 2^16: %d; other differences: %d\n", wrap16, int(rs.size()) - equal - wrap16);
	std::sort(rs.begin(), rs.end(), [](const result &a, const result &b) { return a.rel > b.rel; });
	for (int i = 0; i < worst && i < int(rs.size()); i++)
		printf("   %-36s LLE %6u (%9.2f Hz)  ymfm %10.2f (%9.2f Hz)  %+.4f%%\n", rs[i].s.name().c_str(), rs[i].lle, hz(rs[i].lle),
			rs[i].ymfm, hz(rs[i].ymfm), (rs[i].ymfm / std::max(1.0, double(rs[i].lle)) - 1) * 100);
}

static result measure(lle_side &l, const setting &s)
{
	program(l, s);
	ymfm_side y;
	program(y, s);
	result r;
	r.s = s;
	r.steady = l.pg_add(r.lle);
	// only the low 20 bits of the phase select the waveform position; ymfm does not
	// wrap its increment, YM2414-LLE does, so compare modulo 2^20
	r.ymfm = std::fmod(y.step(s.fixed ? 4096 : 64), 1048576.0);
	r.rel = std::fabs(r.ymfm - double(r.lle)) / std::max(1.0, double(r.lle));
	return r;
}

// operator n gets DT1 (or FXR) n & 7 and DT2 n >> 3
template<class Chip>
static void program_dt(Chip &chip, bool fixed)
{
	chip.write(0x15, 0x01);
	chip.write(0x0a, 0x00);
	for (int op = 0; op < 32; op++)
	{
		chip.write(0x40 + op, ((op & 7) << 4) | (fixed ? 0x03 : 0x01));
		chip.write(0x40 + op, 0x80);
		chip.write(0x80 + op, 0xc0 | (fixed ? 0x20 : 0x00) | 0x1f);
		chip.write(0xc0 + op, 0x20);                  // bit 5 = 1: reverb rate 0
		chip.write(0xc0 + op, (op >> 3) << 6);
		// YM2414-LLE replaces RR 0 with 11 while $15 bit 0 is 1, so use RR 1
		chip.write(0xe0 + op, 0x01);
	}
}

// find the cycle of the sample where each operator's pg_add and eg_rateks show
static bool find_cycles(lle_side &l, int *step_at, int *rate_at)
{
	uint32_t step0[64], step1[64];
	int rate0[64], rate1[64];
	l.sample(step0, rate0);
	for (int op = 0; op < 32; op++)
	{
		l.write(0x40 + op, ((op & 7) << 4) | 0x0f);
		l.write(0xe0 + op, 0x0f);
		l.sample(step1, rate1);
		l.write(0x40 + op, ((op & 7) << 4) | 0x01);
		l.write(0xe0 + op, 0x01);
		int steps = 0, rates = 0;
		for (int i = 0; i < 64; i++)
		{
			if (step1[i] != step0[i])
				step_at[op] = i, steps++;
			if (rate1[i] != rate0[i])
				rate_at[op] = i, rates++;
		}
		// each operator has two cycles of the 64
		if (steps != 2 || rates != 2)
		{
			printf("== dt: operator %02X shows on %d cycles of pg_add and %d of eg_rateks, not 2\n", op, steps, rates);
			return false;
		}
	}
	return true;
}

// returns the number of values that differ
static int compare_dt(int worst)
{
	int total = 0;
	int step_at[32], rate_at[32];
	for (int fixed = 0; fixed < 2; fixed++)
	{
		lle_side l;
		ymfm_side y;
		program_dt(l, fixed);
		program_dt(y, fixed);
		for (int ch = 0; ch < 8; ch++)
		{
			l.write(0x28 + ch, 0x4a);
			l.write(0x30 + ch, 0);
		}
		if (!fixed && !find_cycles(l, step_at, rate_at))
			return 1;
		int count[4] = { 0 }, step_diff[4] = { 0 }, rate_diff[4] = { 0 };
		for (int kf : { 0, 63 })
		{
			for (int ch = 0; ch < 8; ch++)
			{
				l.write(0x30 + ch, kf << 2);
				y.write(0x30 + ch, kf << 2);
			}
			for (int kc = 0; kc < 0x80; kc++)
			{
				for (int ch = 0; ch < 8; ch++)
				{
					l.write(0x28 + ch, kc);
					y.write(0x28 + ch, kc);
				}
				uint32_t lstep[64];
				double ystep[32];
				int lrate[64], yrate[32];
				l.sample(lstep, lrate);
				y.all(ystep, yrate, fixed ? 4096 : 16);
				for (int op = 0; op < 32; op++)
				{
					int dt2 = op >> 3;
					double ls = lstep[step_at[op]], ys = std::fmod(ystep[op], 1048576.0);
					int lr = lrate[rate_at[op]], yr = yrate[op];
					count[dt2]++;
					if ((ls != ys || lr != yr) && step_diff[dt2] + rate_diff[dt2] < worst)
						printf("   %s KC=%02X KF=%2d %s=%d DT2=%d  step LLE %6.0f ymfm %9.2f  rate LLE %2d ymfm %2d\n",
							fixed ? "fixed" : "ratio", kc, kf, fixed ? "FXR" : "DT1", op & 7, dt2, ls, ys, lr, yr);
					step_diff[dt2] += (ls != ys);
					rate_diff[dt2] += (lr != yr);
				}
			}
		}
		for (int dt2 = 0; dt2 < 4; dt2++)
		{
			printf("== dt %s DT2=%d: %d settings, phase increment differs %d, rate differs %d\n", fixed ? "fixed" : "ratio",
				dt2, count[dt2], step_diff[dt2], rate_diff[dt2]);
			total += step_diff[dt2] + rate_diff[dt2];
		}
	}
	return total;
}

int main(int argc, char *argv[])
{
	int differ = 0;
	std::string mode = argc > 1 ? argv[1] : "all";
	int worst = argc > 2 ? atoi(argv[2]) : 12;
	lle_side l;
	if (mode == "ratio" || mode == "all")
	{
		std::vector<result> rs;
		for (int kc : { 0x0e, 0x4a, 0x7e })
			for (int kf : { 0, 32 })
				for (int mul = 0; mul < 16; mul++)
					for (int fine = 0; fine < 16; fine++)
						rs.push_back(measure(l, { false, kc, kf, mul, fine }));
		report("ratio", rs, worst);
	}
	if (mode == "fixed" || mode == "all")
	{
		std::vector<result> rs;
		for (int fxr = 0; fxr < 8; fxr++)
			for (int fxf = 0; fxf < 16; fxf++)
				for (int fine = 0; fine < 16; fine++)
					rs.push_back(measure(l, { true, 0, fxr, fxf, fine }));
		report("fixed", rs, worst);
	}
	if (mode == "kc" || mode == "all")
	{
		// every key code (the note codes 3, 7, 11 and 15 are not used) with each
		// value of bits 1-0 of $30, with bit 2 of $0A clear and set; MUL 1, FINE 0
		std::vector<result> rs;
		for (int reg0a : { 0x00, 0x04 })
			for (int km = 0; km < 4; km++)
				for (int kc = 0; kc < 0x80; kc++)
					if ((kc & 3) != 3)
					{
						setting s = { false, kc, 0, 1, 0 };
						s.km = km;
						s.reg0a = reg0a;
						rs.push_back(measure(l, s));
					}
		report("kc", rs, worst);
	}
	if (mode == "dt" || mode == "all")
	{
		differ += compare_dt(worst);
	}
	return differ != 0;
}
