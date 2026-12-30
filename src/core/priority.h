// Who gets the processor when there is not enough for everybody: the sound first, the visuals last.
// Linux counts it for each thread, and what a thread starts begins with its value.
#pragma once
#include <cstdlib>
#include <sys/resource.h>
#include <sys/syscall.h>
#include <unistd.h>

namespace ba
{
	enum class Rank { Sound = -15, Stream = -10, Visuals = 10 };		// everything else: 0. Below 0 needs root, as on the handheld; elsewhere nothing changes

	inline void rank(Rank r)
	{
#ifdef __linux__
		static const bool equal = getenv("LOT_RADIO_TEST_EQUAL");		// for tests: what it is like without
		if (equal) return;
		setpriority(PRIO_PROCESS, (id_t)syscall(SYS_gettid), (int)r);
#else
		(void)r;
#endif
	}
}
