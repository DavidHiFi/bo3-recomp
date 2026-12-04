// iOS: no perf_event, no signals-based sampler. The profiler's entry points do nothing.
#include "profiler.h"
#ifdef __APPLE__
void ProfilerAttachThisThread(bool) {}
void ProfilerAttachHostThread(const char*) {}
void ProfilerStartWatch() {}
void ProfilerWatchAddress(uint32_t, double) {}
#endif
