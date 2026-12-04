#pragma once
// Host architecture helpers (x86-64 desktop, ARM64 Android).
#include <cstdint>
#ifdef _WIN32
#include "hostos.h"
#else
#include <signal.h>
#include <ucontext.h>
#include <sys/mman.h>
#ifdef __APPLE__
#include <fcntl.h>
#include <cstdio>
#else
#include <sys/syscall.h>
#endif
#include <unistd.h>
#endif
#if defined(__x86_64__)
#include <immintrin.h>
#endif

// Spin-wait hint.
inline void CpuRelax()
{
#if defined(__x86_64__)
    _mm_pause();
#elif defined(__aarch64__)
    __asm__ __volatile__("yield");
#endif
}

// Instruction pointer of an interrupted thread (signal handler context; Windows: a CONTEXT*).
inline uint64_t& HostPc(void* uc)
{
#if defined(_WIN32)
    return ::HostPcWin(uc);
#elif defined(__APPLE__) && defined(__aarch64__)
    return reinterpret_cast<uint64_t&>(static_cast<ucontext_t*>(uc)->uc_mcontext->__ss.__pc);   // (iOS / macOS, untested)
#elif defined(__x86_64__)
    return reinterpret_cast<uint64_t&>(static_cast<ucontext_t*>(uc)->uc_mcontext.gregs[REG_RIP]);
#elif defined(__aarch64__)
    return reinterpret_cast<uint64_t&>(static_cast<ucontext_t*>(uc)->uc_mcontext.pc);
#endif
}

#ifndef _WIN32
// memfd_create (bionic only has it from API 30).
inline int HostMemfd(const char* name)
{
#ifdef __APPLE__
    // No memfd on Apple: a POSIX shared memory object, unlinked at once. iOS's sandbox may refuse
    // shm_open: then the guest memory aliases need Mach memory entries (docs/ios-port.md).
    char path[64];
    snprintf(path, sizeof(path), "/bo3-%d-%s", int(getpid()), name);
    int fd = shm_open(path, O_RDWR | O_CREAT | O_EXCL, 0600);
    if (fd >= 0) shm_unlink(path);
    return fd;
#else
    return int(syscall(__NR_memfd_create, name, 1u /* MFD_CLOEXEC */));
#endif
}
#endif
