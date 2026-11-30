// Feed the same register-write list to ymfm (ym2612) and Nuked-OPN2, and record
// each operator's envelope state once per output sample.
//
// Writes are scheduled in Nuked cycles (24 per sample).  A write is issued to
// Nuked as address-port write, one cycle, data-port write, then `gap` idle cycles
// before the next write.  ymfm receives the same write in the same 24-cycle frame
// in which Nuked receives the data byte, so both cores see every write in the same
// output sample; only the position inside the sample differs.
//
// usage: ssgeg_eg_cmp <writes.txt> <pre_cycles> <gap> <trace-out|-> [chan] [maxsamples] [wav-prefix] [ymfm-pre]
//   writes.txt: "#clock N", "#unit U" (U=44100: vgm ticks, U=0: chip samples),
//               then lines "time port addr data" (hex addr/data)

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cstdint>
#include <vector>
#include <algorithm>
#include <deque>
#include <string>
#include "ymfm_opn.h"
extern "C" {
#include "ym3438.h"
}

struct wr { uint64_t due; int port; int addr; int data; };

struct ym2612x : public ymfm::ym2612
{
	using ymfm::ym2612::ym2612;
	fm_engine &fm() { return m_fm; }
};

static const int nuked_slot_of[4] = { 0, 12, 6, 18 };   // + channel index; S1,S2,S3,S4 (key-on bit order)

static char ystate_ch(int s) { return "?ADSRV"[s < 6 ? s : 0]; }
static char nstate_ch(int s) { return "ADSR"[s & 3]; }
static int ystate_norm(int s) { return s - 1; }          // ymfm EG_ATTACK=1.. -> 0..3

int main(int argc, char **argv)
{
	if (argc < 5) { fprintf(stderr, "usage\n"); return 2; }
	const char *inpath = argv[1];
	uint64_t pre = strtoull(argv[2], nullptr, 0);
	int gap = atoi(argv[3]);
	const char *tracepath = argv[4];
	int chan = argc > 5 ? atoi(argv[5]) : 2;
	uint64_t maxsamples = argc > 6 ? strtoull(argv[6], nullptr, 0) : 0;
	const char *wavprefix = (argc > 7 && argv[7][0]) ? argv[7] : nullptr;

	FILE *f = fopen(inpath, "r");
	if (!f) { fprintf(stderr, "cannot open %s\n", inpath); return 2; }
	double clock = 7670454, unit = 44100;
	std::deque<wr> q;
	char line[256];
	while (fgets(line, sizeof(line), f))
	{
		if (line[0] == '#')
		{
			if (!strncmp(line, "#clock", 6)) clock = atof(line + 6);
			if (!strncmp(line, "#unit", 5)) unit = atof(line + 5);
			continue;
		}
		unsigned long long t; int port, addr, data;
		if (sscanf(line, "%llu %d %x %x", &t, &port, &addr, &data) != 4) continue;
		uint64_t due;
		if (unit == 0) due = t * 24;
		else due = (uint64_t)((double)t * clock / (6.0 * unit));   // 6 master clocks per Nuked cycle
		q.push_back({ pre + due, port, addr, data });
	}
	fclose(f);
	uint64_t lastdue = q.empty() ? 0 : q.back().due;
	uint64_t nsamples = lastdue / 24 + 2000;
	if (maxsamples && nsamples > maxsamples) nsamples = maxsamples;

	ymfm::ymfm_interface intf;
	ym2612x y(intf);
	y.reset();
	// argv[8]: extra ymfm-only samples before the common timeline; shifts ymfm's EG
	// counter against Nuked's without moving any write
	int ypre = argc > 8 ? atoi(argv[8]) : 0;
	for (int i = 0; i < ypre; i++)
	{
		ymfm::ym2612::output_data tmp;
		y.generate(&tmp, 1);
	}
	static ym3438_t n;
	OPN2_Reset(&n);
	OPN2_SetChipType(ym3438_mode_ym2612);

	std::vector<uint16_t> yeff[4], neff[4];
	std::vector<uint8_t> yst[4], nst[4];
	FILE *tr = strcmp(tracepath, "-") ? fopen(tracepath, "w") : nullptr;

	uint64_t now = 0, wait_until = 0;
	int phase = 0;
	uint64_t issued = 0;
	Bit16s buf[2];
	ymfm::ym2612::output_data out;
	std::string prevline;
	std::vector<int16_t> ywav, nwav;
	for (uint64_t s = 0; s < nsamples; s++)
	{
		int32_t nsum = 0;
		for (int c = 0; c < 24; c++, now++)
		{
			if (!q.empty() && q.front().due <= now && now >= wait_until)
			{
				wr &w = q.front();
				if (phase == 0)
				{
					OPN2_Write(&n, w.port * 2, (Bit8u)w.addr);
					phase = 1;
					wait_until = now + 1;
				}
				else
				{
					OPN2_Write(&n, w.port * 2 + 1, (Bit8u)w.data);
					y.write(w.port * 2, (uint8_t)w.addr);
					y.write(w.port * 2 + 1, (uint8_t)w.data);
					q.pop_front();
					phase = 0;
					wait_until = now + gap;
					issued++;
				}
			}
			OPN2_Clock(&n, buf);
			nsum += buf[0];
		}
		y.generate(&out, 1);
		if (wavprefix)
		{
			int32_t yv = out.data[0];
			ywav.push_back((int16_t)std::max(-32768, std::min(32767, yv)));
			nwav.push_back((int16_t)std::max(-32768, std::min(32767, nsum * 8)));
		}

		char tl[512]; int len = 0;
		for (int k = 0; k < 4; k++)
		{
			auto *op = y.fm().debug_channel(chan)->debug_operator(k);
			uint32_t ya = op->debug_eg_attenuation();
			uint32_t yi = op->debug_ssg_inverted();
			uint32_t ye = yi ? ((0x200 - ya) & 0x3ff) : ya;
			int ys = op->debug_eg_state();
			int slot = nuked_slot_of[k] + chan % 3 + (chan / 3) * 3;
			uint32_t na = n.eg_level[slot];
			uint32_t ni = n.eg_ssg_inv[slot];
			uint32_t ne = ni ? ((512 - na) & 0x3ff) : na;
			int ns = n.eg_state[slot];
			yeff[k].push_back((uint16_t)ye); yst[k].push_back((uint8_t)ystate_norm(ys));
			neff[k].push_back((uint16_t)ne); nst[k].push_back((uint8_t)ns);
			len += snprintf(tl + len, sizeof(tl) - len, " | Y %c%03x%c%03x N %c%03x%c%03x",
				ystate_ch(ys), ya, yi ? '~' : ' ', ye, nstate_ch(ns), na, ni ? '~' : ' ', ne);
		}
		if (tr && prevline != tl)
		{
			fprintf(tr, "%8llu%s\n", (unsigned long long)s, tl);
			prevline = tl;
		}
	}
	if (tr) fclose(tr);
	if (wavprefix)
	{
		uint32_t rate = (uint32_t)(clock / 144.0 + 0.5);
		for (int e = 0; e < 2; e++)
		{
			std::vector<int16_t> &v = e ? nwav : ywav;
			std::string p = std::string(wavprefix) + (e ? "_nuked.wav" : "_ymfm.wav");
			FILE *w = fopen(p.c_str(), "wb");
			if (!w) { fprintf(stderr, "cannot write %s\n", p.c_str()); return 2; }
			uint32_t dsz = (uint32_t)(v.size() * 2), u32; uint16_t u16;
			fwrite("RIFF", 1, 4, w); u32 = 36 + dsz; fwrite(&u32, 4, 1, w); fwrite("WAVEfmt ", 1, 8, w);
			u32 = 16; fwrite(&u32, 4, 1, w); u16 = 1; fwrite(&u16, 2, 1, w); u16 = 1; fwrite(&u16, 2, 1, w);
			fwrite(&rate, 4, 1, w); u32 = rate * 2; fwrite(&u32, 4, 1, w); u16 = 2; fwrite(&u16, 2, 1, w); u16 = 16; fwrite(&u16, 2, 1, w);
			fwrite("data", 1, 4, w); fwrite(&dsz, 4, 1, w); fwrite(v.data(), 2, v.size(), w);
			fclose(w);
		}
	}

	printf("pre=%llu gap=%d samples=%llu writes=%llu left=%zu\n", (unsigned long long)pre, gap,
		(unsigned long long)nsamples, (unsigned long long)issued, q.size());
	// best lag per operator: N[s] compared with Y[s+lag]
	for (int k = 0; k < 4; k++)
	{
		int bestlag = 0; uint64_t best = ~0ull;
		for (int lag = -6; lag <= 6; lag++)
		{
			uint64_t mism = 0;
			for (uint64_t s = 6; s + 6 < nsamples; s++)
				if (neff[k][s] != yeff[k][s + lag]) mism++;
			if (mism < best) { best = mism; bestlag = lag; }
		}
		uint64_t big = 0;
		for (uint64_t s = 6; s + 6 < nsamples; s++)
		{
			int d = (int)neff[k][s] - (int)yeff[k][s + bestlag];
			if (d > 64 || d < -64) big++;
		}
		printf("op S%d: best lag %+d mismatched samples %llu (|diff|>64: %llu) of %llu\n", k + 1, bestlag,
			(unsigned long long)best, (unsigned long long)big, (unsigned long long)(nsamples - 12));
	}
	return 0;
}
