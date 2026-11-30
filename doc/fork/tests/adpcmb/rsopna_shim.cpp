// Stand-in for opna-analyze/basic/rsopna.bas, driving ymfm's ym2608 instead
// of a real chip. Reads the same serial commands (one per line) on stdin and
// writes the same text the BASIC program prints, each reply ending in '@'.
//
// options:
//   --ms N        emulated time per serial command (default 0)
//   --ms-loop N   emulated time per iteration of the 10/11 loops (default 0)
//   --no-reset    do not call ym2608::reset() first (the PR #40 harness does not)
//   --fill XX     initial memory byte (default 80, as in the PR #40 harness)
//
// Command 9 is extended to "9,<ms>": the poll loop is modelled as elapsed time.
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>
#include <iostream>
#ifdef _WIN32
#include <io.h>
#include <fcntl.h>
#endif

#include "ymfm_opn.h"

using namespace ymfm;

static constexpr uint32_t CLOCK = 7987200;

class shim : public ymfm_interface
{
public:
	shim(double ms, double ms_loop, bool do_reset, uint8_t fill) : m_chip(*this), m_ms(ms), m_ms_loop(ms_loop)
	{
		memset(m_memory, fill, sizeof(m_memory));
		if (do_reset)
			m_chip.reset();
		m_rate = m_chip.sample_rate(CLOCK);
	}

	void advance(double ms)
	{
		m_pending += ms * m_rate / 1000.0;
		uint32_t n = uint32_t(m_pending);
		m_pending -= n;
		ym2608::output_data out;
		for (uint32_t i = 0; i < n; i++)
			m_chip.generate(&out, 1);
	}

	void tick() { if (m_ms > 0) advance(m_ms); }
	void tick_loop() { if (m_ms_loop > 0) advance(m_ms_loop); }

	uint8_t rd_hi(uint8_t reg) { m_chip.write_address_hi(reg); return m_chip.read_data_hi(); }
	void wr_hi(uint8_t reg, uint8_t d) { m_chip.write_address_hi(reg); m_chip.write_data_hi(d); }
	uint8_t st_hi() { return m_chip.read_status_hi(); }
	uint8_t rd_lo(uint8_t reg) { m_chip.write_address(reg); return m_chip.read_data(); }
	void wr_lo(uint8_t reg, uint8_t d) { m_chip.write_address(reg); m_chip.write_data(d); }

	virtual uint8_t ymfm_external_read(access_class type, uint32_t address) override
	{
		m_reads++;
		return m_memory[address % sizeof(m_memory)];
	}

	virtual void ymfm_external_write(access_class type, uint32_t address, uint8_t data) override
	{
		m_writes++;
		m_memory[address % sizeof(m_memory)] = data;
	}

	ym2608 m_chip;
	uint8_t m_memory[0x40000];
	double m_ms;
	double m_ms_loop;
	double m_rate = 0;
	double m_pending = 0;
	uint64_t m_reads = 0, m_writes = 0;
};

static std::vector<std::string> split(const std::string &s)
{
	std::vector<std::string> r;
	size_t p = 0;
	while (true)
	{
		size_t q = s.find(',', p);
		r.push_back(s.substr(p, q == std::string::npos ? std::string::npos : q - p));
		if (q == std::string::npos)
			break;
		p = q + 1;
	}
	return r;
}

int main(int argc, char *argv[])
{
	double ms = 0;
	double ms_loop = 0;
	bool do_reset = true;
	uint8_t fill = 0x80;
	for (int i = 1; i < argc; i++)
	{
		if (!strcmp(argv[i], "--ms") && i + 1 < argc)
			ms = atof(argv[++i]);
		else if (!strcmp(argv[i], "--ms-loop") && i + 1 < argc)
			ms_loop = atof(argv[++i]);
		else if (!strcmp(argv[i], "--no-reset"))
			do_reset = false;
		else if (!strcmp(argv[i], "--fill") && i + 1 < argc)
			fill = uint8_t(strtoul(argv[++i], nullptr, 16));
	}
	// replies carry their own CR LF; text mode would turn them into CR CR LF
#ifdef _WIN32
	_setmode(_fileno(stdout), _O_BINARY);
#endif
	static shim s(ms, ms_loop, do_reset, fill);
	std::string line;
	char buf[64];
	while (std::getline(std::cin, line))
	{
		while (!line.empty() && (line.back() == '\r' || line.back() == '\n'))
			line.pop_back();
		if (line.empty())
			continue;
		auto f = split(line);
		int c = atoi(f[0].c_str());
		std::string out;
		auto hx = [](const std::string &x) { return uint8_t(strtoul(x.c_str(), nullptr, 16)); };
		if (c == 1 && f.size() >= 3)
		{
			uint8_t a = hx(f[1]), d = hx(f[2]);
			s.wr_hi(a, d);
			snprintf(buf, sizeof(buf), "O%02X:%02X ", a, d);
			out = buf;
		}
		else if (c == 2 && f.size() >= 2)
		{
			uint8_t a = hx(f[1]);
			uint8_t d = s.rd_hi(a);
			snprintf(buf, sizeof(buf), "I%02X:%02X ", a, d);
			out = buf;
		}
		else if (c == 3)
		{
			snprintf(buf, sizeof(buf), "S%02X    ", s.st_hi());
			out = buf;
		}
		else if (c == 4)
			out = "\r\n";
		else if (c == 5)
		{
			// BASIC INPUT #1,M$ stops at the first comma and drops leading blanks
			std::string m = f.size() >= 2 ? f[1] : "";
			size_t k = m.find_first_not_of(' ');
			m = (k == std::string::npos) ? "" : m.substr(k);
			out = "\r\n" + m + "\r\n";
		}
		else if (c == 6 && f.size() >= 3)
		{
			uint8_t a = hx(f[1]), d = hx(f[2]);
			s.wr_lo(a, d);
			snprintf(buf, sizeof(buf), "o%02X:%02X ", a, d);
			out = buf;
		}
		else if (c == 7 && f.size() >= 2)
		{
			uint8_t a = hx(f[1]);
			uint8_t d = s.rd_lo(a);
			snprintf(buf, sizeof(buf), "i%02X:%02X ", a, d);
			out = buf;
		}
		else if (c == 9)
		{
			double w = f.size() >= 2 ? atof(f[1].c_str()) : 0;
			s.advance(w);
		}
		else if (c == 10 && f.size() >= 3)
		{
			uint8_t d = hx(f[1]);
			int n = atoi(f[2].c_str());
			for (int i = 0; i < n; i++)
			{
				s.wr_hi(0x08, d);
				uint8_t st = s.st_hi();
				s.wr_hi(0x10, 0x80);
				s.tick_loop();
				snprintf(buf, sizeof(buf), "W%02X:%02X ", d, st);
				out += buf;
				d++;
			}
		}
		else if (c == 11 && f.size() >= 2)
		{
			int n = atoi(f[1].c_str());
			for (int i = 0; i < n; i++)
			{
				uint8_t d = s.rd_hi(0x08);
				uint8_t st = s.st_hi();
				s.wr_hi(0x10, 0x80);
				s.tick_loop();
				snprintf(buf, sizeof(buf), "R%02X:%02X ", d, st);
				out += buf;
			}
		}
		else if (c == 99)
			break;
		if (c != 9)
			s.tick();
		out += "@";
		fwrite(out.data(), 1, out.size(), stdout);
		fflush(stdout);
	}
	fprintf(stderr, "external reads=%llu writes=%llu\n", (unsigned long long)s.m_reads, (unsigned long long)s.m_writes);
	return 0;
}
