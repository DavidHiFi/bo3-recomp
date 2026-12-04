#pragma once
// call_once that also links with clang + MinGW's libstdc++ (std::call_once needs a thread-local
// symbol that clang's native TLS does not provide there).
#include <mutex>
#ifdef _WIN32
#include <atomic>
struct HostOnceFlag { std::atomic<int> done{ 0 }; std::mutex m; };
template <class F> void HostCallOnce(HostOnceFlag& f, F&& fn)
{
    if (f.done.load(std::memory_order_acquire)) return;
    std::lock_guard<std::mutex> l(f.m);
    if (!f.done.load(std::memory_order_relaxed)) { fn(); f.done.store(1, std::memory_order_release); }
}
#else
using HostOnceFlag = std::once_flag;
template <class F> void HostCallOnce(HostOnceFlag& f, F&& fn) { std::call_once(f, std::forward<F>(fn)); }
#endif
