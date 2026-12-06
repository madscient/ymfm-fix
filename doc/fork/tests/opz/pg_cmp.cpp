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
// usage: opz_pg_cmp [ratio|fixed|kc|all] [worst-N]
//   ratio: KC 0x0E 0x4A 0x7E, KF 0 and 32, MUL 0-15, FINE 0-15, DT1 = DT2 = 0
//   fixed: FXR 0-7, FXF 0-15, FINE 0-15
//   kc:    every KC, bits 1-0 of $30 0-3, $0A 00h and 04h; MUL 1, FINE 0 (#80 item 2)
// For each mode prints how many settings give equal increments, how many are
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

int main(int argc, char *argv[])
{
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
	return 0;
}
