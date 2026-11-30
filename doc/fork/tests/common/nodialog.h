// Force-included into every C++ translation unit by build.py.
// ymfm uses assert(), and the Windows CRT reports a failed assert, an abort()
// or a crash with a modal dialog. A dialog stops an unattended run and takes
// the focus away from whoever is working on that desktop, so all three are
// sent to stderr instead. build.py also defines NDEBUG.
#pragma once
#ifdef _WIN32
#include <cstdlib>

extern "C" __declspec(dllimport) unsigned int __stdcall SetErrorMode(unsigned int);

namespace ymfm_fork_tests
{
struct no_dialog
{
	no_dialog()
	{
		// SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX | SEM_NOOPENFILEERRORBOX
		SetErrorMode(0x0001 | 0x0002 | 0x8000);
		_set_abort_behavior(0, _WRITE_ABORT_MSG | _CALL_REPORTFAULT);
		_set_error_mode(_OUT_TO_STDERR);
	}
};

// internal linkage, one per translation unit: an unreferenced inline variable
// could be discarded by the linker, which would silently skip the setup
static no_dialog s_no_dialog;
}
#endif
