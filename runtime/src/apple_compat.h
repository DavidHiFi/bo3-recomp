#pragma once
// iOS / macOS compatibility, force-included (-include) into every runtime file on Apple targets
// (like hostos.h on Windows). Untested on a device: the CI check (tools/ios_compile_check.sh) only
// compiles it.
#ifdef __APPLE__
#define _DARWIN_C_SOURCE 1
#define _XOPEN_SOURCE 600        // <ucontext.h> needs it; _DARWIN_C_SOURCE keeps the rest visible
#include <pthread.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <pthread/qos.h>
#include <string.h>
// Apple's pthread_setname_np names the calling thread only (every call here passes pthread_self()). The name also picks the
// thread's quality of service: the game's own threads (guest, GPU command processor, audio, decoders) run first; the shader /
// pipeline builders (MoltenVK + the Metal compiler can use every core for minutes) behind them; the network helpers last.
static inline int Bo3AppleThreadName(const char* name)
{
    qos_class_t q = QOS_CLASS_USER_INTERACTIVE;
    if (!strncmp(name, "pipeline-build", 14) || !strncmp(name, "shader-compile", 14)) q = QOS_CLASS_DEFAULT;
    else if (!strncmp(name, "vnet", 4) || !strncmp(name, "rendezvous", 10) || !strncmp(name, "dw-lobby", 8)) q = QOS_CLASS_UTILITY;
    pthread_set_qos_class_self_np(q, 0);
    return pthread_setname_np(name);
}
#define pthread_setname_np(thread, name) Bo3AppleThreadName(name)
#ifndef SOCK_CLOEXEC
#define SOCK_CLOEXEC 0           // (sockets that must not leak into children: FD_CLOEXEC after creation)
#endif
#endif
#ifdef __APPLE__
#include <TargetConditionals.h>
#if TARGET_OS_IPHONE
#define BO3_IOS 1
#endif
#endif
