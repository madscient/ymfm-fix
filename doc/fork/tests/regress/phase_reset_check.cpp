// The test register bit that holds every phase in reset, on each FM chip.
//
// The bit was measured on real chips (doc/fork/plan.md 1.9): while it is set the
// sound stops, when it is cleared every operator starts again from phase 0, and
// the envelopes keep running. This tool looks for the same in ymfm. One channel
// plays a steady note, the bit is set at sample 300 and cleared at sample 700:
//
//   hold:     while the bit is set, the output does not move and the phase of
//             every operator is one phase step, as the step is added after the
//             reset in the LLE cores (and both move without the bit)
//   restart:  the phases after the bit is cleared are 2, 3, 4... phase steps of
//             the operator; on the chips where a key on takes effect at once,
//             the output is also the output from the key on, sample for sample
//   envelope: with a decaying note, every envelope is the same with and without
//             the bit, at every sample
//   others:   each of the other bits of the register, set over the same samples,
//             leaves the output as it is without them
//
// The OPQ and the OPX are left out: no test register is known for them.
//
// usage: phase_reset_check
// Prints one line per chip; exit code 1 if anything is wrong.
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <memory>
#include <string>
#include <vector>
#include "ymfm_opl.h"
#include "ymfm_opm.h"
#include "ymfm_opn.h"
#include "ymfm_opz.h"

struct reg { int r, v; };
using regs = std::vector<reg>;

static const int SET = 300, CLEAR = 700, END = 1200;

// what to play and which bit to set; "decay" is the first decay rate register value
struct family
{
	regs steady;                // a note that holds its level
	regs decaying;              // written after it, makes the note decay
	regs keyon;
	int test, bit;
	int skip;                   // other bits that are expected to do something
	bool restart_output;        // a key on takes effect at once
};

// phase is without the 10 fraction bits
struct trace
{
	std::vector<int32_t> out;
	std::vector<std::vector<uint32_t>> phase;
	std::vector<std::vector<uint32_t>> env;
	std::vector<uint32_t> step;
};

// the OPN chips have different default output rates; run them at the FM rate
template<class Chip>
static auto at_fm_rate(Chip &chip, int) -> decltype(chip.set_fidelity(ymfm::OPN_FIDELITY_MIN)) { chip.set_fidelity(ymfm::OPN_FIDELITY_MIN); }
template<class Chip>
static void at_fm_rate(Chip &, long) { }

template<class Chip>
struct probe : Chip
{
	probe(ymfm::ymfm_interface &host) : Chip(host) { }
	static constexpr uint32_t OPERATORS = decltype(Chip::m_fm)::OPERATORS;
	auto *op(uint32_t i) { return this->m_fm.debug_operator(i); }
};

template<class Chip>
static void write(Chip &chip, const reg &w)
{
	chip.write(0, uint8_t(w.r));
	chip.write(1, uint8_t(w.v));
}

template<class Chip>
static trace play(const family &f, bool decaying, int mask)
{
	ymfm::ymfm_interface host;
	auto chip = std::make_unique<probe<Chip>>(host);
	at_fm_rate(static_cast<Chip &>(*chip), 0);
	chip->reset();
	for (const reg &w : f.steady)
		write(*chip, w);
	if (decaying)
		for (const reg &w : f.decaying)
			write(*chip, w);
	trace t;
	typename Chip::output_data o;
	for (int i = 0; i < 16; i++)
		chip->generate(&o, 1);
	for (const reg &w : f.keyon)
		write(*chip, w);
	for (int i = 0; i < END; i++)
	{
		if (mask != 0 && i == SET)
			write(*chip, { f.test, mask });
		if (mask != 0 && i == CLEAR)
			write(*chip, { f.test, 0 });
		chip->generate(&o, 1);
		int32_t sum = 0;
		for (uint32_t c = 0; c < Chip::OUTPUTS; c++)
			sum = sum * 3 + o.data[c];
		t.out.push_back(sum);
		std::vector<uint32_t> p, e;
		for (uint32_t n = 0; n < probe<Chip>::OPERATORS; n++)
		{
			p.push_back(chip->op(n)->phase());
			e.push_back(chip->op(n)->debug_eg_attenuation());
		}
		t.phase.push_back(p);
		t.env.push_back(e);
	}
	for (uint32_t n = 0; n < probe<Chip>::OPERATORS; n++)
		t.step.push_back(chip->op(n)->debug_cache().phase_step);
	return t;
}

// OPL4 drops FM samples to reach its output rate: 9 FM samples in every 8 or so
template<class Chip> static constexpr int EXTRA_SAMPLES = 0;
template<> constexpr int EXTRA_SAMPLES<ymfm::ymf278b> = 1;

template<class Chip>
static int check(const char *name, const family &f)
{
	std::string bad;
	trace plain = play<Chip>(f, false, 0);
	trace held = play<Chip>(f, false, 1 << f.bit);
	const size_t ops = plain.phase[0].size();

	// a few samples for the output to come through
	const int FIRST = SET + 4;
	auto moves = [&](const trace &t) {
		return *std::min_element(&t.out[FIRST], &t.out[CLEAR]) != *std::max_element(&t.out[FIRST], &t.out[CLEAR]);
	};
	bool hold = moves(plain) && !moves(held);
	// the step of an operator that never runs (channels 0 and 3 of the YM2610) is not set
	std::vector<bool> moves_op(ops);
	for (size_t op = 0; op < ops; op++)
		moves_op[op] = (plain.phase[CLEAR - 1][op] != plain.phase[FIRST][op]);
	for (int i = FIRST; i < CLEAR; i++)
		for (size_t op = 0; op < ops; op++)
			hold = hold && held.phase[i][op] == (moves_op[op] ? held.step[op] >> 10 : plain.phase[i][op]);
	int moving = int(std::count(moves_op.begin(), moves_op.end(), true));
	if (!hold || moving == 0)
		bad += " hold";

	bool restart = true;
	for (int k = 0; k < END - CLEAR; k++)
	{
		bool found = false;
		for (int n = k + 2; n <= k + 2 + EXTRA_SAMPLES<Chip> * (k / 7 + 1) && !found; n++)
		{
			found = true;
			for (size_t op = 0; op < ops; op++)
				found = found && held.phase[CLEAR + k][op] == (moves_op[op] ? (held.step[op] * n) >> 10 : plain.phase[CLEAR + k][op]);
		}
		restart = restart && found;
	}
	if (f.restart_output)
		restart = restart && std::equal(held.out.begin() + CLEAR, held.out.end(), plain.out.begin() + 1);
	if (!restart)
		bad += " restart";

	trace decay = play<Chip>(f, true, 0);
	trace decay_held = play<Chip>(f, true, 1 << f.bit);
	bool falls = false;
	for (size_t op = 0; op < ops; op++)
		falls = falls || (decay.env[CLEAR][op] > decay.env[SET][op] && decay.env[CLEAR][op] < 0x3ff);
	if (!falls || decay.env != decay_held.env)
		bad += " envelope";

	for (int b = 0; b < 8; b++)
		if (b != f.bit && ((f.skip >> b) & 1) == 0 && play<Chip>(f, false, 1 << b).out != plain.out)
			bad += " bit" + std::to_string(b);

	printf("%-8s %02Xh b%d  %d operators moving  %s%s\n", name, f.test, f.bit, moving, bad.empty() ? "ok" : "WRONG:", bad.c_str());
	return bad.empty() ? 0 : 1;
}

static family opn()
{
	// channel 1, which the YM2610 has too; four sines with different multiples
	family f = {};
	// prescaler 2 on the YM2203 and YM2608, where each output sample is one FM sample
	f.steady = { { 0x2f, 0x00 } };
	for (int o = 0; o < 4; o++)
	{
		int s = 1 + 4 * o;
		f.steady.insert(f.steady.end(), { { 0x30 + s, 1 + o }, { 0x40 + s, 0x10 }, { 0x50 + s, 0x1f },
			{ 0x60 + s, 0x00 }, { 0x70 + s, 0x00 }, { 0x80 + s, 0x0f } });
		f.decaying.insert(f.decaying.end(), { { 0x60 + s, 0x14 }, { 0x80 + s, 0xff } });
	}
	f.steady.insert(f.steady.end(), { { 0xb1, 0x07 }, { 0xb5, 0xc0 }, { 0xa5, 0x22 }, { 0xa1, 0x69 } });
	f.keyon = { { 0x28, 0xf1 } };
	f.test = 0x21;
	f.bit = 3;
	f.restart_output = true;
	return f;
}

static family opm(int test, int skip)
{
	family f = {};
	for (int o = 0; o < 4; o++)
	{
		int s = 8 * o;
		f.steady.insert(f.steady.end(), { { 0x40 + s, 1 + o }, { 0x60 + s, 0x10 }, { 0x80 + s, 0x1f },
			{ 0xa0 + s, 0x00 }, { 0xc0 + s, 0x00 }, { 0xe0 + s, 0x0f } });
		f.decaying.insert(f.decaying.end(), { { 0xa0 + s, 0x14 }, { 0xe0 + s, 0xff } });
	}
	f.steady.insert(f.steady.end(), { { 0x20, 0xc7 }, { 0x28, 0x4a }, { 0x30, 0x00 } });
	f.keyon = { { 0x08, 0x78 } };
	f.test = test;
	f.bit = 3;
	f.skip = skip;
	f.restart_output = true;
	return f;
}

static family opz()
{
	family f = opm(0x09, 0);
	// ymfm without the fix of upstream issue #20 keys on with bit 6 of $20 and
	// restores $E0-$FF on a $08 write; write both, so that either one works
	regs release;
	for (int o = 0; o < 4; o++)
		release.push_back({ 0xe0 + 8 * o, 0x0f });
	f.steady.insert(f.steady.end(), { { 0x15, 0x01 }, { 0x20, 0x87 } });
	f.keyon.insert(f.keyon.end(), release.begin(), release.end());
	f.keyon.push_back({ 0x20, 0xc7 });
	// for the same reason, the decaying note keeps D1L 0 in $E0 and uses D2R
	f.decaying.clear();
	for (int o = 0; o < 4; o++)
		f.decaying.push_back({ 0xc0 + 8 * o, 0x14 });
	return f;
}

static family opl(int skip)
{
	family f = {};
	f.steady = { { 0x20, 0x21 }, { 0x23, 0x22 }, { 0x40, 0x10 }, { 0x43, 0x10 }, { 0x60, 0xf0 }, { 0x63, 0xf0 },
		{ 0x80, 0x0f }, { 0x83, 0x0f }, { 0xa0, 0x41 }, { 0xc0, 0x31 } };
	f.decaying = { { 0x60, 0xf6 }, { 0x63, 0xf6 }, { 0x80, 0xff }, { 0x83, 0xff } };
	f.keyon = { { 0xb0, 0x32 } };
	f.test = 0x01;
	f.bit = 2;
	f.skip = skip;
	f.restart_output = true;
	return f;
}

static family opll()
{
	// the user instrument; a key on goes through the DP stage first
	family f = {};
	f.steady = { { 0x00, 0x21 }, { 0x01, 0x22 }, { 0x02, 0x10 }, { 0x03, 0x00 }, { 0x04, 0xf0 }, { 0x05, 0xf0 },
		{ 0x06, 0x0f }, { 0x07, 0x0f }, { 0x30, 0x00 }, { 0x10, 0x41 } };
	f.decaying = { { 0x04, 0xf6 }, { 0x05, 0xf6 }, { 0x06, 0xff }, { 0x07, 0xff } };
	f.keyon = { { 0x20, 0x19 } };
	f.test = 0x0f;
	f.bit = 2;
	f.skip = 0x01;              // full volume
	return f;
}

int main()
{
	int wrong = 0;
	wrong += check<ymfm::ym2151>("ym2151", opm(0x01, 0));
	// bit 4 fills the registers of the YM2164
	wrong += check<ymfm::ym2164>("ym2164", opm(0x09, 0x10));
	wrong += check<ymfm::ym2414>("ym2414", opz());
	wrong += check<ymfm::ym2203>("ym2203", opn());
	wrong += check<ymfm::ym2608>("ym2608", opn());
	wrong += check<ymfm::ymf288>("ymf288", opn());
	wrong += check<ymfm::ym2610>("ym2610", opn());
	wrong += check<ymfm::ym2610b>("ym2610b", opn());
	wrong += check<ymfm::ym2612>("ym2612", opn());
	wrong += check<ymfm::ym3438>("ym3438", opn());
	wrong += check<ymfm::ymf276>("ymf276", opn());
	// bit 0 gives full volume, and so does bit 4 from the YMF262 on; the bits for the
	// LFOs do not reach this note. opl_test_cmp looks at all of them
	wrong += check<ymfm::ym3526>("ym3526", opl(0x01));
	wrong += check<ymfm::y8950>("y8950", opl(0x01));
	wrong += check<ymfm::ym3812>("ym3812", opl(0x01));
	wrong += check<ymfm::ymf262>("ymf262", opl(0x11));
	wrong += check<ymfm::ymf289b>("ymf289b", opl(0x11));
	// the YMF278B has no output from the first sample of a key on to compare with,
	// as the FM samples it drops are not the same ones
	family opl4 = opl(0x11);
	opl4.restart_output = false;
	wrong += check<ymfm::ymf278b>("ymf278b", opl4);
	wrong += check<ymfm::ym2413>("ym2413", opll());
	wrong += check<ymfm::ym2423>("ym2423", opll());
	wrong += check<ymfm::ymf281>("ymf281", opll());
	wrong += check<ymfm::ds1001>("ds1001", opll());
	printf("%d of 21 chips are wrong\n", wrong);
	return wrong ? 1 : 0;
}
