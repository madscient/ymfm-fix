// YM2414 envelope interrupt, ymfm vs YM2414-LLE (upstream issues #20 and #54).
//
// YM2414-LLE: bit 6 of $20-$27 enables an interrupt for the channel; when the
// envelope of a watched operator of an enabled channel reaches 2560 (of 4095),
// status bit 5 is set and the IRQ pin goes active; a write to $14 with bit 6
// set clears it, and it comes back while the level and the enable stay.
//
// The status also has a channel field in bits 6 and 4-2. YM2414-LLE never
// assigns the latch (st_ch_irq_l[1]) that the field is loaded from, so its
// field stays 0 and cannot be compared. The tool checks ymfm's field against
// the layout ymfm uses instead: bits 4-2 = channel, bit 6 = operator 2.
//
// usage: opz_irq_cmp [-v]
// For each channel, each operator (bits 4-3 of its address) and $15 bits 1-0 = 0 and 3:
// key on all four operators of the channel with AR 31, D1R 0, RR 15, enable the
// interrupt, key off the one operator and wait 10 ms. Then clear with $14 while
// still enabled (it should come back), disable and clear again (it should
// stay cleared). Compares, between the chips, whether the interrupt fired
// before the key off (E), after it, came back, and stayed cleared; checks
// ymfm's status bits 6-2 after firing and after the clear. Bits 4 and 5 of $08 key
// operators 2 and 1 in YM2414-LLE and operators 1 and 2 on a real YM2414B
// (doc/fork/plan.md 1.2, E8), so each side keys the operator off with its own bit;
// an ymfm that has the bits as in YM2414-LLE differs. Exit code 1 if any
// line differs or ymfm's status breaks the layout.
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>

extern "C" {
#include "opz_lle.h"
}

#include "ymfm_opz.h"

static const int OPS[4] = { 0x00, 0x08, 0x10, 0x18 };

struct result
{
	bool early = false;  // fired before the key off (should not)
	bool fired = false, back = false, cleared = false;
	int status = 0;      // bits 6-2 after firing
	int after = 0;       // bits 6-2 after the clear
};

struct lle_side
{
	static constexpr int KEY_BIT[4] = { 0x08, 0x20, 0x10, 0x40 };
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
	void write(int r, int v)
	{
		bus(0, r);
		bus(1, v);
		cycles(256);
	}
	void run_ms(double ms) { cycles(int(ms * 3579545.0 / 1000.0)); }
	bool irq() const { return c->o_irq_pull != 0; }
	int status() const { return c->st_latch & 0x7c; }
};

struct intf_irq : ymfm::ymfm_interface
{
	bool irq = false;
	virtual void ymfm_update_irq(bool asserted) override { irq = asserted; }
};

struct ymfm_side
{
	static constexpr int KEY_BIT[4] = { 0x08, 0x10, 0x20, 0x40 };
	intf_irq intf;
	ymfm::ym2414 chip;
	ymfm_side() : chip(intf) { chip.reset(); }
	void write(int r, int v)
	{
		chip.write(0, uint8_t(r));
		chip.write(1, uint8_t(v));
	}
	void run_ms(double ms)
	{
		ymfm::ym2414::output_data o;
		int n = int(ms * 3579545.0 / 64.0 / 1000.0);
		for (int i = 0; i < n; i++)
			chip.generate(&o, 1);
	}
	bool irq() const { return intf.irq; }
	int status() { return chip.read_status() & 0x7c; }
};

template<class Chip>
static result scene(Chip &c, int ch, int op, int special)
{
	result r;
	c.write(0x15, special);
	for (int o : OPS)
	{
		c.write(0x40 + ch + o, 0x01);
		c.write(0x60 + ch + o, 0x7f);
		c.write(0x80 + ch + o, 0x1f);
		c.write(0xa0 + ch + o, 0x00);
		c.write(0xc0 + ch + o, 0x00);
		c.write(0xe0 + ch + o, 0x0f);
	}
	c.write(0x28 + ch, 0x4a);
	c.write(0x20 + ch, 0x07);                               // ALG 7, interrupt disabled
	c.write(0x08, 0x78 | ch);                               // key on all four operators
	c.run_ms(5);
	// a released envelope is past the level, so enable only once the attack is
	// done, and clear what the other channels raised
	c.write(0x14, 0x40);
	c.write(0x20 + ch, 0x47);                               // interrupt enabled
	c.run_ms(1);
	r.early = c.irq();
	c.write(0x08, (0x78 & ~Chip::KEY_BIT[op]) | ch);        // key off the one operator
	c.run_ms(10);
	r.fired = c.irq();
	r.status = c.status();
	c.write(0x14, 0x40);                                    // clear while still enabled
	c.run_ms(1);
	r.back = c.irq();
	c.write(0x20 + ch, 0x07);                               // disable, then clear
	c.write(0x14, 0x40);
	c.run_ms(1);
	r.cleared = !c.irq();
	r.after = c.status();
	c.write(0x08, ch);                                      // key off the rest
	c.run_ms(20);
	c.write(0x14, 0x40);
	c.run_ms(1);
	return r;
}

int main(int argc, char *argv[])
{
	bool verbose = argc > 1 && strcmp(argv[1], "-v") == 0;
	int bad = 0, lle_fired = 0, ymfm_fired = 0;
	printf("ch op $15   LLE: fired back cleared   ymfm: fired back cleared status after\n");
	for (int special : { 0, 3 })
		for (int ch = 0; ch < 8; ch++)
			for (int op = 0; op < 4; op++)
			{
				lle_side l;
				ymfm_side y;
				result a = scene(l, ch, op, special), b = scene(y, ch, op, special);
				bool ok = a.early == b.early && a.fired == b.fired && (!a.fired || (a.back == b.back && a.cleared == b.cleared));
				if (b.fired)
				{
					int field = (ch << 2) | ((op == 2) ? 0x40 : 0);
					ok = ok && b.status == (0x20 | field) && b.after == field;
				}
				bad += ok ? 0 : 1;
				lle_fired += a.fired;
				ymfm_fired += b.fired;
				if (verbose || !ok || a.fired || b.fired)
					printf(" %d  %d  %d      %s %d     %d     %d           %s %d     %d     %d     %02X     %02X  %s\n", ch, op, special,
						a.early ? "E" : " ", a.fired, a.back, a.cleared, b.early ? "E" : " ", b.fired, b.back, b.cleared, b.status, b.after,
						ok ? "" : "DIFFER");
			}
	printf("scenes: 64, fired in LLE %d, in ymfm %d, differing %d\n", lle_fired, ymfm_fired, bad);
	return bad ? 1 : 0;
}
