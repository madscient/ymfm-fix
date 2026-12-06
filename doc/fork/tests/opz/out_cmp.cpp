// YM2414 output selection, ymfm vs YM2414-LLE (upstream issue #80 item 1).
//
// YM2414-LLE: ro = pan || mono, lo = !pan || mono, with pan = bit 7 of $20 and
// mono = bit 2 of $0A and bit 0 of $30, the latter only taken while bit 0 of $15
// is set when $30 is written.
//
// usage: opz_out_cmp
// Channel 0 plays its carrier (C2) alone. For the 16 combinations of bit 7 of $20,
// bit 2 of $0A, bit 0 of $30, and bit 0 of $15 when $30 is written, prints whether
// YM2414-LLE puts the channel on its R and L accumulators (ac_add_r, ac_add_l) and
// whether ymfm puts it on output 1 and output 0 (R is output 1, as on the YM2151).
// Exit code 1 if any combination differs.
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <algorithm>

extern "C" {
#include "opz_lle.h"
}

#define private public
#define protected public
#include "ymfm_opz.h"
#undef private
#undef protected

static const int OPS[4] = { 0x00, 0x08, 0x10, 0x18 };

struct lle_side
{
	ym2414_t *c;
	bool l = false, r = false;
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
			l = l || c->ac_add_l[0] != 0;
			r = r || c->ac_add_r[0] != 0;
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
	void write(int r_, int v)
	{
		bus(0, r_);
		bus(1, v);
		cycles(256);
	}
};

struct ymfm_side
{
	ymfm::ymfm_interface intf;
	ymfm::ym2414 chip;
	bool l = false, r = false;
	ymfm_side() : chip(intf) { chip.reset(); }
	void write(int r_, int v)
	{
		chip.write(0, uint8_t(r_));
		chip.write(1, uint8_t(v));
	}
	void run(int samples)
	{
		ymfm::ym2414::output_data o;
		for (int i = 0; i < samples; i++)
		{
			chip.generate(&o, 1);
			l = l || o.data[0] != 0;
			r = r || o.data[1] != 0;
		}
	}
};

// the same writes to both chips; the key on is $08 for YM2414-LLE and bit 6 of
// $20 for ymfm, and ymfm reloads $E0-$FF of the channel on a $08 write
template<class Chip>
static void play(Chip &c, int pan, int mono0a, int bit30, int latch15)
{
	c.write(0x15, latch15);
	c.write(0x0a, mono0a << 2);
	c.write(0x30, bit30);
	c.write(0x15, 0x01);
	for (int o : OPS)
	{
		c.write(0x40 + o, 0x01);
		c.write(0x60 + o, o == 0x18 ? 0x00 : 0x7f);
		c.write(0x80 + o, 0x1f);
		c.write(0xa0 + o, 0x00);
		c.write(0xc0 + o, 0x00);
	}
	c.write(0x28, 0x4a);
	c.write(0x08, 0x78);
	for (int o : OPS)
		c.write(0xe0 + o, 0x0f);
	c.write(0x20, (pan << 7) | 0x47);
}

int main()
{
	int bad = 0;
	printf("$20.7 $0A.2 $30.0 $15.0   LLE R L   ymfm 1 0   expected R L\n");
	for (int combo = 0; combo < 16; combo++)
	{
		int pan = combo & 1, mono0a = (combo >> 1) & 1, bit30 = (combo >> 2) & 1, latch15 = (combo >> 3) & 1;
		lle_side l;
		ymfm_side y;
		play(l, pan, mono0a, bit30, latch15);
		play(y, pan, mono0a, bit30, latch15);
		l.r = l.l = false;
		y.r = y.l = false;
		l.cycles(64 * 200);
		y.run(200);
		int mono = mono0a && bit30 && latch15;
		int er = pan || mono, el = !pan || mono;
		bool ok = l.r == y.r && l.l == y.l && l.r == bool(er) && l.l == bool(el);
		bad += ok ? 0 : 1;
		printf("  %d     %d     %d     %d        %d %d        %d %d          %d %d   %s\n", pan, mono0a, bit30, latch15,
			l.r, l.l, y.r, y.l, er, el, ok ? "" : "DIFFER");
	}
	printf("combinations that differ: %d\n", bad);
	return bad ? 1 : 0;
}
