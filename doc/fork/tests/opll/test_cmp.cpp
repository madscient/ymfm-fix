// YM2413 test register ($0F) bits 0, 1 and 3, ymfm vs a real chip and Nuked-OPLL. Bit 2
// is in phase_reset_check.
//
// usage: opll_test_cmp [chip|eg|all]
//   chip: against values measured on a real YM2413 (one chip, 7 recordings; 3 for the
//        rates). The expected values are the recorded ones, not a model's:
//          full:  bit 0 gives full volume whatever the envelope, the volume and the AM,
//                 but a channel that was never keyed on stays silent
//          hold:  bit 1 stops the AM; afterwards the vibrato is at +13 cents 2.5 steps
//                 (of 1024 samples) later and at -13 cents 6.5 steps later, and the AM
//                 rises at 1.30 and falls at 1.65 cycles. The noise stays at 1: the
//                 snare drum swings to one side of the silent level only, and the
//                 hi-hat 2.1 to 3.2 times as far to that side as to the other. On the
//                 chip that is the side to which a sine starts, taking into account that
//                 the board of the recordings inverts one of the two outputs of the chip
//                 (the tom starts to the other side than the melody, in 7 of 7)
//          saw:   bit 3 turns the AM into a sawtooth of 128 samples. Written at 1.30
//                 cycles the attenuation climbed and dropped back in 31 of 35 cases and
//                 the other way round in 4; at 1.65 cycles the other way round in 14 of
//                 14. Here every one of the 64 samples of an AM step is tried
//          vib:   the pitch with vibrato, averaged over 8 samples, does not move
//          rates: the decay speed relative to rate 48 without bit 3, for the two values
//                 of bit 2 of the last byte written
//          timer: after bit 3 a slow envelope steps every 2048 samples from then on
//   eg:  decay rates 40-63 and attack rates 40-59 with bit 3 against Nuked-OPLL, in
//        samples, for the two values of bit 2 of the last byte written. Rates above 51
//        and the attack were not measured on the chip (but for one: AR 11 stops with 0
//        and runs with 1).
//
// Nuked-OPLL's AM differs from the chip with bit 3 set (a fast triangle), so the AM is
// compared with the chip only.
//
// Exit code 1 if anything differs.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

extern "C" {
#include "opll.h"
}

#define private public
#define protected public
#include "ymfm_opl.h"
#undef private
#undef protected

// index of the carrier of channel 0 in Nuked-OPLL's eg_level[]
static int s_slot = -1;

struct nuked_side
{
	opll_t c;

	nuked_side() { OPLL_Reset(&c, opll_type_ym2413); samples(64); }
	void samples(int n)
	{
		int32_t b[2];
		for (int i = 0; i < n * 18; i++)
			OPLL_Clock(&c, b);
	}
	// a register write takes effect when its slot comes round, within a sample
	void write(int reg, int val)
	{
		OPLL_Write(&c, 0, uint8_t(reg));
		samples(1);
		OPLL_Write(&c, 1, uint8_t(val));
		samples(2);
	}
	double eg_db() const { return c.eg_level[s_slot] * 0.375; }
};

struct ymfm_side
{
	ymfm::ymfm_interface intf;
	ymfm::ym2413 chip;
	int peak = 0;

	ymfm_side() : chip(intf) { chip.reset(); samples(64); }
	void samples(int n)
	{
		ymfm::ym2413::output_data o;
		for (int i = 0; i < n; i++)
		{
			chip.generate(&o, 1);
			peak = std::max(peak, std::abs(o.data[0]));
		}
	}
	// takes as long as on the other side
	void write(int reg, int val)
	{
		chip.write(0, uint8_t(reg));
		samples(1);
		chip.write(1, uint8_t(val));
		samples(2);
	}
	double eg_db() const { return chip.m_fm.debug_channel(0)->debug_operator(1)->debug_eg_attenuation() * 0.09375; }
	double am_db() { return chip.m_fm.regs().lfo_am_offset(0) * 0.09375; }
	uint32_t noise() { return chip.m_fm.regs().noise_state() & 1; }
	// how far the rhythm output goes above and below the silent level
	void drum_swing(int n, int &up, int &down)
	{
		ymfm::ym2413::output_data o;
		up = down = 0;
		for (int i = 0; i < n; i++)
		{
			chip.generate(&o, 1);
			up = std::max(up, o.data[1]);
			down = std::max(down, -o.data[1]);
		}
	}
	int peak_of(int n) { peak = 0; samples(n); return peak; }
	uint32_t moved(int n)
	{
		uint32_t before = chip.m_fm.debug_channel(0)->debug_operator(1)->m_phase;
		samples(n);
		return chip.m_fm.debug_channel(0)->debug_operator(1)->m_phase - before;
	}
};

static bool find_slot()
{
	nuked_side n;
	n.write(0x04, 0x00);
	n.write(0x05, 0xf0);
	n.write(0x10, 0x20);
	n.write(0x20, 0x19);
	n.samples(8);
	int moved = 0;
	for (int i = 0; i < 18; i++)
		if (n.c.eg_level[i] != 0x7f)
		{
			s_slot = i;
			moved++;
		}
	if (moved != 1)
		printf("slot search: %d slots moved\n", moved);
	return moved == 1;
}

static int s_bad = 0;

static void report(char const *what, bool ok)
{
	printf("%-70s %s\n", what, ok ? "ok" : "WRONG");
	s_bad += !ok;
}

// user instrument on channel 0, modulator silent
template<class Chip>
static void instrument(Chip &c, int r01, int ar, int dr, int slrr, int volume)
{
	c.write(0x00, 0x21);
	c.write(0x01, r01);
	c.write(0x02, 0x3f);
	c.write(0x03, 0x00);
	c.write(0x04, 0x00);
	c.write(0x05, ar << 4 | dr);
	c.write(0x07, slrr);
	c.write(0x30, volume);
}

template<class Chip>
static void key(Chip &c, int block, int fnum, bool on)
{
	c.write(0x10, fnum & 255);
	c.write(0x20, (on ? 0x10 : 0) | block << 1 | fnum >> 8);
}

//---- chip

static void chip_full()
{
	char line[128];
	ymfm_side loud, c;
	instrument(loud, 0x21, 15, 0, 0, 0);
	key(loud, 4, 290, true);
	int want = loud.peak_of(2000);

	// AM on, volume 8 (-24 dB), decaying
	instrument(c, 0x81, 15, 4, 0xf4, 8);
	int idle_before = c.peak_of(500);
	c.write(0x0f, 0x01);
	int idle = c.peak_of(500);
	c.write(0x0f, 0x00);
	key(c, 4, 290, true);
	c.samples(3000);
	int before = c.peak_of(500);
	c.write(0x0f, 0x01);
	int full = c.peak_of(20000), last = c.peak_of(500);
	c.write(0x0f, 0x00);
	int after = c.peak_of(500);
	snprintf(line, sizeof(line), "chip full:  peak %d before, %d..%d during (full volume %d), %d after", before, full, last, want, after);
	report(line, full == want && last == want && before * 8 < want && after * 8 < want && after > 0);
	snprintf(line, sizeof(line), "chip full:  a channel never keyed on, peak %d before, %d during", idle_before, idle);
	report(line, idle_before == 0 && idle == 0);
}

static void chip_drums()
{
	char line[128];
	for (int drum = 0; drum < 2; drum++)
	{
		ymfm_side c;
		c.write(0x0e, 0x20);
		c.write(0x37, 0x00);
		// the pitches of the recordings
		c.write(0x17, 0x50);
		c.write(0x27, 0x05);
		c.write(0x18, 0xc0);
		c.write(0x28, 0x01);
		c.write(0x0f, 0x02);
		c.samples(500);
		c.write(0x0e, drum ? 0x28 : 0x21);
		int up, down;
		c.drum_swing(400, up, down);
		snprintf(line, sizeof(line), "chip hold:  the %s swings %d up and %d down", drum ? "snare drum" : "hi-hat", up, down);
		report(line, up > 100 && (drum ? down * 20 < up : down * 2 < up && down * 4 > up));
	}
}

static const int AM_CYCLE = 210 * 64;

static void chip_hold()
{
	char line[128];
	ymfm_side c;
	instrument(c, 0xe1, 15, 0, 0, 0);
	key(c, 5, 460, true);
	c.samples(9000);
	c.write(0x0f, 0x02);
	c.samples(100);
	double lo = 99, hi = 0;
	uint32_t moving = 0, noise = c.noise(), centre = c.moved(1);
	for (int i = 0; i < 20000; i++)
	{
		c.samples(1);
		lo = std::min(lo, c.am_db());
		hi = std::max(hi, c.am_db());
		moving |= c.noise() ^ noise;
	}
	c.write(0x0f, 0x00);
	auto cents = [&] { return 1200 * std::log2(double(c.moved(1)) / centre); };
	c.samples(2560);
	double up = cents();
	c.samples(4096);
	double down = cents();
	c.samples(int(1.30 * AM_CYCLE) - 2560 - 4096);
	double a = c.am_db();
	c.samples(500);
	double b = c.am_db();
	c.samples(int(0.35 * AM_CYCLE) - 500);
	double d = c.am_db();
	c.samples(500);
	double e = c.am_db();
	snprintf(line, sizeof(line), "chip hold:  AM %.2f..%.2f dB and noise %s during", lo, hi, moving ? "running" : "still");
	report(line, lo == hi && !moving);
	snprintf(line, sizeof(line), "chip hold:  %+.1f and %+.1f cents after 2.5 and 6.5 steps", up, down);
	report(line, std::fabs(up - 13.0) < 0.5 && std::fabs(down + 13.0) < 0.5);
	snprintf(line, sizeof(line), "chip hold:  AM %.2f to %.2f dB at 1.30 cycles, %.2f to %.2f dB at 1.65", a, b, d, e);
	report(line, b > a && e < d);
}

// which way the AM moves over the next samples: +1 if it climbs and drops back, -1 the
// other way round, 0 if there is not exactly one jump every 128 samples
static int saw_direction(ymfm_side &c)
{
	int up = 0, down = 0, jumps_up = 0, jumps_down = 0;
	double last = c.am_db();
	for (int i = 0; i < 1280; i++)
	{
		c.samples(1);
		double d = c.am_db() - last;
		last += d;
		up += d > 0 && d < 3;
		down += d < 0 && d > -3;
		jumps_up += d >= 3;
		jumps_down += d <= -3;
	}
	if (jumps_down == 10 && jumps_up == 0 && down == 0)
		return 1;
	if (jumps_up == 10 && jumps_down == 0 && up == 0)
		return -1;
	return 0;
}

static void chip_saw()
{
	char line[128];
	for (int k = 0; k < 2; k++)
	{
		int count[3] = { 0, 0, 0 };
		for (int offset = 0; offset < 64; offset++)
		{
			ymfm_side c;
			instrument(c, 0xa1, 15, 0, 0, 0);
			key(c, 5, 460, true);
			c.write(0x0f, 0x02);
			c.write(0x0f, 0x00);
			c.samples(int((k ? 1.65 : 1.30) * AM_CYCLE) + offset);
			c.write(0x0f, 0x08);
			c.samples(200);
			count[saw_direction(c) + 1]++;
		}
		snprintf(line, sizeof(line), "chip saw:   from %s cycles, %d climb, %d fall, %d neither", k ? "1.65" : "1.30", count[2], count[0], count[1]);
		// 31 of 35 climbed (0.74 to 0.95 with 95 % confidence), and 14 of 14 fell (0.78 or more)
		report(line, count[1] == 0 && (k ? count[0] >= 50 : (count[2] >= 48 && count[2] <= 61)));
	}
}

static void chip_vib()
{
	char line[128];
	ymfm_side c;
	instrument(c, 0x61, 15, 0, 0, 0);
	key(c, 5, 460, true);
	c.write(0x0f, 0x02);
	uint32_t centre = c.moved(8);
	c.write(0x0f, 0x00);
	c.samples(2560);
	double before = 1200 * std::log2(double(c.moved(8)) / centre), most = 0;
	c.write(0x0f, 0x08);
	for (int i = 0; i < 400; i++)
		most = std::max(most, std::fabs(1200 * std::log2(double(c.moved(8)) / centre)));
	snprintf(line, sizeof(line), "chip vib:   %+.1f cents before, at most %.2f during", before, most);
	report(line, std::fabs(before - 13.0) < 0.5 && most < 0.05);
}

// samples from one level to another; -1 if the envelope does not get there
template<class Chip>
static int span(Chip &c, double from_db, double to_db)
{
	int start = -1;
	for (int t = 0; t < 6000; t++)
	{
		double db = c.eg_db();
		if (start < 0 && db >= from_db)
			start = t;
		if (start >= 0 && db >= to_db)
			return t - start;
		c.samples(1);
	}
	return -1;
}

// test: value of $0F; input: bit 2 of the last byte written. Rate = 4 * DR + block / 2
template<class Chip>
static int decay(int rate, int test, int input)
{
	Chip c;
	instrument(c, 0x21, 15, rate >> 2, 0xf0, 0);
	c.write(0x0f, test);
	key(c, (rate & 3) * 2, 100, true);
	c.write(0x08, input << 2);
	return span(c, 3.0, 24.0);
}

template<class Chip>
static int attack(int rate, int test, int input)
{
	Chip c;
	instrument(c, 0x21, rate >> 2, 0, 0, 0);
	c.write(0x0f, test);
	c.write(0x10, 100);
	c.write(0x08, input << 2);
	c.write(0x20, 0x10 | (rate & 3) << 2);
	c.write(0x08, input << 2);
	for (int t = 0; t < 3000; t++, c.samples(1))
		if (c.eg_db() <= 1.5)
			return t;
	return -1;
}

static void chip_rates()
{
	// dB/ms on the chip, mean of 3 recordings
	static struct { int rate, test, input; double speed; } const rows[] =
	{
		{ 44, 0, 0, 2.40 }, { 45, 0, 0, 3.01 }, { 46, 0, 0, 3.60 }, { 47, 0, 0, 4.23 },
		{ 48, 0, 0, 4.85 }, { 49, 0, 0, 6.07 }, { 50, 0, 0, 7.29 }, { 51, 0, 0, 8.50 },
		{ 44, 8, 0, 0.00 }, { 45, 8, 0, 0.00 }, { 46, 8, 0, 0.00 }, { 47, 8, 0, 0.00 },
		{ 48, 8, 0, 4.83 }, { 49, 8, 0, 9.78 }, { 50, 8, 0, 9.72 }, { 51, 8, 0, 9.84 },
		{ 40, 8, 1, 0.00 }, { 43, 8, 1, 0.00 }, { 44, 8, 1, 4.83 }, { 45, 8, 1, 4.82 },
		{ 46, 8, 1, 4.84 }, { 47, 8, 1, 4.82 }, { 48, 8, 1, 4.82 }, { 49, 8, 1, 4.83 },
		{ 50, 8, 1, 4.81 }, { 51, 8, 1, 4.84 },
	};
	char line[128];
	double base = decay<ymfm_side>(48, 0, 0);
	int wrong = 0;
	for (auto const &r : rows)
	{
		int n = decay<ymfm_side>(r.rate, r.test, r.input);
		double got = n < 0 ? 0 : base / n, want = r.speed / 4.85;
		if (std::fabs(got - want) > 0.05)
		{
			printf("   rate %d, $0F = %02X, last bit 2 = %d: %.2f times rate 48, on the chip %.2f\n", r.rate, r.test, r.input, got, want);
			wrong++;
		}
	}
	snprintf(line, sizeof(line), "chip rates: %d of %d speeds differ", wrong, int(sizeof(rows) / sizeof(rows[0])));
	report(line, wrong == 0);
}

static void chip_timer()
{
	char line[128];
	int wrong = 0, step[3] = { 0, 0, 0 };
	for (int wait = 3000; wait < 7000; wait += 501)
	{
		ymfm_side c;
		// rate 10, as on the chip: a step at 1, 2 and 3 times 2048 samples, none at 4 times
		instrument(c, 0x01, 15, 2, 0xf0, 0);
		key(c, 5, 460, true);
		c.samples(wait);
		c.write(0x0f, 0x08);
		double held = c.eg_db();
		c.samples(wait);
		wrong += c.eg_db() != held;
		c.write(0x0f, 0x00);
		int found = 0;
		double last = c.eg_db();
		for (int t = 0; t < 9000 && found < 3; t++)
		{
			c.samples(1);
			if (c.eg_db() != last)
				step[found++] = t;
			last = c.eg_db();
		}
		wrong += found < 3;
		for (int i = 0; i < found; i++)
			wrong += std::abs(step[i] - 2048 * (i + 1)) > 16;
	}
	snprintf(line, sizeof(line), "chip timer: last steps %d, %d and %d samples after bit 3; %d wrong", step[0], step[1], step[2], wrong);
	report(line, wrong == 0);
}

//---- eg

static void eg()
{
	char line[128];
	for (int k = 0; k < 2; k++)
	{
		int wrong = 0, rows = 0, stopped = 0;
		for (int input = 0; input < 2; input++)
			for (int rate = 40; rate < (k ? 60 : 64); rate++)
			{
				int n = k ? attack<nuked_side>(rate, 8, input) : decay<nuked_side>(rate, 8, input);
				int y = k ? attack<ymfm_side>(rate, 8, input) : decay<ymfm_side>(rate, 8, input);
				rows++;
				stopped += n < 0;
				if ((n < 0) != (y < 0) || std::abs(n - y) > 4)
				{
					printf("   %s rate %d, last bit 2 = %d: %d samples, Nuked-OPLL %d\n", k ? "attack" : "decay", rate, input, y, n);
					wrong++;
				}
			}
		snprintf(line, sizeof(line), "eg:         %d of %d %s times differ from Nuked-OPLL (%d stopped)", wrong, rows, k ? "attack" : "decay", stopped);
		report(line, wrong == 0 && stopped > 0 && stopped < rows);
	}
}

int main(int argc, char *argv[])
{
	std::string mode = argc > 1 ? argv[1] : "all";
	if (!find_slot())
		return 2;
	if (mode == "chip" || mode == "all")
	{
		chip_full();
		chip_hold();
		chip_drums();
		chip_saw();
		chip_vib();
		chip_rates();
		chip_timer();
	}
	if (mode == "eg" || mode == "all")
		eg();
	return s_bad != 0;
}
