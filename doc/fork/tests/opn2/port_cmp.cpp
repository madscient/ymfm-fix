// Feed the same port-level write stream to ymfm's ym2612 and to Nuked-OPN2,
// then compare the register state each model ends up with.
//
// usage: opn2_port_cmp <mode> <seeds> <ops>
//   mode 0: no writes (initial state only)
//   mode 1: data always written through the data port of the bank the
//           address was written to (the pairing ymfm has always accepted)
//   mode 2: data port chosen at random (cross-port pairs included)
//   mode 3: like 2, restricted to the FM operator/channel registers 30-B6
//   mode 4: like 2, restricted to the mode registers 22-2B
//
// Compares: every operator register 30-9F, channel registers A0-A6, A8-AE,
// B0-B6 in both banks, and 22, 24, 25, 26, 27 (CH3 mode bits), 28, 2A, 2B.
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cassert>
#include <cmath>
#include <algorithm>
#include <array>
#include <memory>
#include <string>
#include <vector>
#include <random>

#define private public
#define protected public
#include "ymfm_opn.h"
#undef private
#undef protected

#include "ym3438.h"

using namespace ymfm;

struct probe_intf : ymfm_interface {};

struct models
{
	probe_intf intf;
	ym2612 y;
	ym3438_t n;
	models() : y(intf)
	{
		y.reset();
		OPN2_Reset(&n);
		clock(96);
	}
	void clock(int cycles)
	{
		Bit16s buf[2];
		for (int i = 0; i < cycles; i++)
			OPN2_Clock(&n, buf);
	}
	void write(int port, uint8_t data)
	{
		y.write(port, data);
		OPN2_Write(&n, port, data);
		clock(48);
	}
	uint8_t yreg(int index) { return y.m_fm.m_regs.m_regdata[index]; }
};

static int nuked_slot(int addr)
{
	static const int op_offset[12] = { 0x000, 0x001, 0x002, 0x100, 0x101, 0x102, 0x004, 0x005, 0x006, 0x104, 0x105, 0x106 };
	for (int i = 0; i < 12; i++)
		if (op_offset[i] == (addr & 0x107))
			return i + ((addr & 0x08) ? 12 : 0);
	return -1;
}

static int nuked_channel(int addr)
{
	static const int ch_offset[6] = { 0x000, 0x001, 0x002, 0x100, 0x101, 0x102 };
	for (int i = 0; i < 6; i++)
		if (ch_offset[i] == (addr & 0x103))
			return i;
	return -1;
}

struct mismatch { int addr; int ymfm; int nuked; };

static void compare(models &m, std::vector<mismatch> &out)
{
	ym3438_t &n = m.n;
	auto cmp = [&](int addr, int yv, int nv) { if (yv != nv) out.push_back({ addr, yv, nv }); };
	for (int bank = 0; bank < 2; bank++)
	{
		for (int reg = 0x30; reg < 0xa0; reg++)
		{
			int addr = (bank << 8) | reg;
			int s = nuked_slot(addr);
			if (s < 0)
				continue;
			uint8_t v = m.yreg(addr);
			switch (reg & 0xf0)
			{
				case 0x30:
				{
					int multi = (n.multi[s] == 1) ? 0 : (n.multi[s] >> 1);
					cmp(addr, v & 0x7f, (n.dt[s] << 4) | multi);
					break;
				}
				case 0x40: cmp(addr, v & 0x7f, n.tl[s]); break;
				case 0x50: cmp(addr, v & 0xdf, (n.ks[s] << 6) | n.ar[s]); break;
				case 0x60: cmp(addr, v & 0x9f, (n.am[s] << 7) | n.dr[s]); break;
				case 0x70: cmp(addr, v & 0x1f, n.sr[s]); break;
				case 0x80: cmp(addr, v, ((n.sl[s] & 0x0f) << 4) | n.rr[s]); break;
				case 0x90: cmp(addr, v & 0x0f, n.ssg_eg[s]); break;
			}
		}
		for (int c = 0; c < 3; c++)
		{
			int base = bank << 8;
			int ch = nuked_channel(base | (0xa0 + c));
			uint8_t a0 = m.yreg(base | (0xa0 + c)), a4 = m.yreg(base | (0xa4 + c));
			cmp(base | (0xa0 + c), a0 | ((a4 & 7) << 8), n.fnum[ch]);
			cmp(base | (0xa4 + c), (a4 >> 3) & 7, n.block[ch]);
			uint8_t a8 = m.yreg(base | (0xa8 + c)), ac = m.yreg(base | (0xac + c));
			cmp(base | (0xa8 + c), a8 | ((ac & 7) << 8), n.fnum_3ch[ch]);
			cmp(base | (0xac + c), (ac >> 3) & 7, n.block_3ch[ch]);
			uint8_t b0 = m.yreg(base | (0xb0 + c)), b4 = m.yreg(base | (0xb4 + c));
			cmp(base | (0xb0 + c), b0 & 0x3f, (n.fb[ch] << 3) | n.connect[ch]);
			cmp(base | (0xb4 + c), b4 & 0xf7, (n.pan_l[ch] << 7) | (n.pan_r[ch] << 6) | (n.ams[ch] << 4) | n.pms[ch]);
		}
	}
	cmp(0x22, m.yreg(0x22) & 0x0f, ((n.lfo_en ? 1 : 0) << 3) | n.lfo_freq);
	cmp(0x24, (m.yreg(0x24) << 2) | (m.yreg(0x25) & 3), n.timer_a_reg);
	cmp(0x26, m.yreg(0x26), n.timer_b_reg);
	cmp(0x27, m.yreg(0x27) >> 6, n.mode_ch3);
	{
		uint8_t v = m.yreg(0x28);
		int ops = 0;
		for (int i = 0; i < 4; i++)
			ops |= n.mode_kon_operator[i] << i;
		int y_ch = ((v & 3) == 3) ? 0xff : ((v & 3) + ((v >> 2) & 1) * 3);
		cmp(0x28, ((v >> 4) << 8) | y_ch, (ops << 8) | n.mode_kon_channel);
	}
	cmp(0x2a, (m.y.m_dac_data >> 1) & 0xff, (uint16_t(n.dacdata) >> 1) & 0xff);
	cmp(0x2b, m.y.m_dac_enable, n.dacen);
}

int main(int argc, char *argv[])
{
	int mode = argc > 1 ? atoi(argv[1]) : 2;
	int seeds = argc > 2 ? atoi(argv[2]) : 200;
	int ops = argc > 3 ? atoi(argv[3]) : 300;

	// 21 and 2C are the test registers; leave them alone
	std::vector<int> fm_pool, mode_pool = { 0x22, 0x24, 0x25, 0x26, 0x27, 0x28, 0x2a, 0x2b };
	for (int a = 0x30; a <= 0xb6; a++)
		fm_pool.push_back(a);
	std::vector<int> all_pool = fm_pool;
	all_pool.insert(all_pool.end(), mode_pool.begin(), mode_pool.end());
	for (int a = 0x00; a < 0x20; a += 5)
		all_pool.push_back(a);
	all_pool.push_back(0x29);
	all_pool.push_back(0x2d);
	for (int a = 0xb8; a <= 0xbf; a++)
		all_pool.push_back(a);

	std::vector<int> &pool = (mode == 3) ? fm_pool : (mode == 4) ? mode_pool : all_pool;

	long total_fields = 0, bad_seeds = 0, cross_pairs = 0, data_writes = 0;
	std::vector<long> by_reg(0x200, 0);
	std::vector<mismatch> first_bad;
	for (int seed = 1; seed <= seeds; seed++)
	{
		models m;
		std::mt19937 rng(seed);
		int addr_port = 0, addr = -1;
		for (int i = 0; i < ops && mode != 0; i++)
		{
			bool do_addr = (addr < 0) || (rng() % 3 == 0);
			if (do_addr)
			{
				addr_port = (rng() & 1) ? 2 : 0;
				addr = pool[rng() % pool.size()];
				m.write(addr_port, uint8_t(addr));
			}
			else
			{
				int data_port = (mode == 1) ? (addr_port + 1) : ((rng() & 1) ? 3 : 1);
				uint8_t data = uint8_t(rng());
				// keep timers, CSM and the timer reset bits out of 27; only the CH3 mode bits vary
				if (addr == 0x27 && addr_port == 0 && data_port == 1)
					data &= 0x40;
				if (data_port != addr_port + 1)
					cross_pairs++;
				data_writes++;
				m.write(data_port, data);
			}
		}
		m.clock(240);
		std::vector<mismatch> mm;
		compare(m, mm);
		total_fields += long(mm.size());
		for (auto &x : mm)
			by_reg[x.addr]++;
		if (!mm.empty())
		{
			bad_seeds++;
			if (first_bad.empty())
			{
				first_bad = mm;
				printf("first mismatching seed %d:\n", seed);
				for (size_t k = 0; k < mm.size() && k < 12; k++)
					printf("  reg %03X ymfm=%X nuked=%X\n", mm[k].addr, mm[k].ymfm, mm[k].nuked);
			}
		}
	}
	printf("mode=%d seeds=%d ops=%d data_writes=%ld cross_pairs=%ld\n", mode, seeds, ops, data_writes, cross_pairs);
	printf("mismatching fields=%ld, seeds with any mismatch=%ld/%d\n", total_fields, bad_seeds, seeds);
	printf("mismatches by register group:");
	int groups[] = { 0x22, 0x24, 0x26, 0x27, 0x28, 0x2a, 0x2b };
	for (int g : groups)
		if (by_reg[g]) printf(" %03X:%ld", g, by_reg[g]);
	long lo = 0, hi = 0;
	for (int a = 0x30; a < 0x100; a++) { lo += by_reg[a]; hi += by_reg[0x100 | a]; }
	printf(" bank0(30-B6):%ld bank1(130-1B6):%ld\n", lo, hi);
	return 0;
}
