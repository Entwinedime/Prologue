#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <ctime>
#include <mutex>
#include <stdexcept>
#include <unordered_map>

#include <dlfcn.h>
#include <unistd.h>

namespace {

struct GlooSample {
    std::uint64_t post_ns = 0;
    std::uint64_t completion_begin_ns = 0;
    std::uint64_t completion_end_ns = 0;
    std::uint64_t slot = 0;
    int peer = 0;
    int completion_thread = 0;
};

struct Endpoint {
    bool receiving;
    GlooSample sample;
};

struct Posting {
    std::uint64_t ticket = 0;
    bool receiving = false;
    const void * buffer = nullptr;
};

std::atomic_bool observing = false;
std::atomic_bool failed = false;
std::mutex mutex;
std::atomic<std::uint64_t> next_ticket{ 1 };
std::unordered_map<const void *, std::uint64_t> pending;
std::unordered_map<std::uint64_t, Endpoint> endpoints;
thread_local Posting posting;

constexpr std::size_t kInitialMapCapacity = 1'024;

std::uint64_t timestamp() {
    timespec now{};
    if (clock_gettime(CLOCK_MONOTONIC_RAW, &now) != 0) {
        failed.store(true, std::memory_order_relaxed);
        return 0;
    }
    return static_cast<std::uint64_t>(now.tv_sec) * 1'000'000'000 + static_cast<std::uint64_t>(now.tv_nsec);
}

void * gloo_library() {
    // Python can load Torch locally. Resolve the definition from the loaded provider itself.
    static void * const library = dlopen("libtorch_cpu.so", RTLD_NOW | RTLD_NOLOAD);
    return library;
}

template <typename Function> Function native(const char * symbol) {
    void * const library = gloo_library();
    const auto target = library ? reinterpret_cast<Function>(dlsym(library, symbol)) : nullptr;
    if (!target) {
        std::fprintf(stderr, "Cannot resolve native Gloo symbol %s: %s\n", symbol, dlerror());
        throw std::runtime_error("missing native Gloo transport entry point");
    }
    return target;
}

void track(const void * buffer, bool receiving, int peer, std::uint64_t slot) noexcept try {
    if (!posting.ticket || !observing.load(std::memory_order_relaxed)) return;
    const auto now = timestamp();

    const std::scoped_lock lock(mutex);
    if (!observing.load(std::memory_order_relaxed)) return;
    if (posting.buffer) {
        // One Python point-to-point call may claim only one native buffer.
        if (const auto old = pending.find(posting.buffer); old != pending.end() && old->second == posting.ticket) pending.erase(old);
        endpoints.erase(posting.ticket);
        posting = {};
        return;
    }
    if (posting.receiving != receiving || !pending.emplace(buffer, posting.ticket).second) {
        posting = {};
        return;
    }

    posting.buffer = buffer;
    endpoints.emplace(posting.ticket,
                      Endpoint{
                          receiving,
                          { now, 0, 0, slot, peer, 0 }
    });
}
catch (...) {
    failed.store(true, std::memory_order_relaxed);
}

using NativePost = void (*)(void *, int, std::uint64_t, std::size_t, std::size_t);
using NativeCompletion = void (*)(void *, int);

void complete(NativeCompletion original, void * buffer, bool receiving, int peer) {
    std::uint64_t ticket = 0;
    try {
        if (observing.load(std::memory_order_relaxed)) {
            const std::scoped_lock lock(mutex);
            if (const auto match = pending.find(buffer); match != pending.end()) {
                const auto & endpoint = endpoints.at(match->second);
                if (endpoint.receiving == receiving && endpoint.sample.peer == peer) {
                    ticket = match->second;
                    pending.erase(match);
                }
            }
        }
    }
    catch (...) {
        failed.store(true, std::memory_order_relaxed);
    }

    if (!ticket) {
        original(buffer, peer);
        return;
    }

    // The real callback publishes readiness and may wake a consumer before it returns.
    const auto begin = timestamp();
    original(buffer, peer);
    const auto end = timestamp();
    const auto thread = gettid();
    try {
        const std::scoped_lock lock(mutex);
        if (const auto row = endpoints.find(ticket); row != endpoints.end()) {
            row->second.sample.completion_begin_ns = begin;
            row->second.sample.completion_end_ns = end;
            row->second.sample.completion_thread = thread;
        }
    }
    catch (...) {
        failed.store(true, std::memory_order_relaxed);
    }
}

} // namespace

extern "C" int prologue_gloo_begin_window() noexcept {
    try {
        const std::scoped_lock lock(mutex);
        pending.clear();
        endpoints.clear();
        pending.reserve(kInitialMapCapacity);
        endpoints.reserve(kInitialMapCapacity);
        failed.store(false, std::memory_order_relaxed);
        observing.store(true, std::memory_order_release);
        return 0;
    }
    catch (...) {
        return -1;
    }
}

extern "C" std::uint64_t prologue_gloo_begin_post(int receiving) noexcept {
    if (!observing.load(std::memory_order_acquire)) {
        posting = {};
        return 0;
    }
    const auto ticket = next_ticket.fetch_add(1, std::memory_order_relaxed);
    posting = Posting{ ticket, receiving != 0, nullptr };
    return ticket;
}

extern "C" void prologue_gloo_end_post() noexcept { posting = {}; }

extern "C" int prologue_gloo_capture(const std::uint64_t * tickets, std::size_t count, GlooSample * output) noexcept {
    try {
        const std::scoped_lock lock(mutex);
        observing.store(false, std::memory_order_relaxed);
        const bool valid = count == 0 || (tickets && output);
        if (valid) {
            for (std::size_t index = 0; index < count; ++index) {
                const auto found = endpoints.find(tickets[index]);
                output[index] = found == endpoints.end() ? GlooSample{} : found->second.sample;
            }
        }
        pending.clear();
        endpoints.clear();
        return valid && !failed.load(std::memory_order_relaxed) ? 0 : -1;
    }
    catch (...) {
        return -1;
    }
}

// Interpose the pinned TCP transport ABI without importing Torch types into the adapter.
extern "C" void gloo_send(void *, int, std::uint64_t, std::size_t, std::size_t) asm("_ZN4gloo9transport3tcp13UnboundBuffer4sendEimmm");
extern "C" void gloo_receive(void *, int, std::uint64_t, std::size_t, std::size_t) asm("_ZN4gloo9transport3tcp13UnboundBuffer4recvEimmm");
extern "C" void gloo_send_ready(void *, int) asm("_ZN4gloo9transport3tcp13UnboundBuffer20handleSendCompletionEi");
extern "C" void gloo_receive_ready(void *, int) asm("_ZN4gloo9transport3tcp13UnboundBuffer20handleRecvCompletionEi");

void gloo_send(void * buffer, int peer, std::uint64_t slot, std::size_t offset, std::size_t bytes) {
    static const auto original = native<NativePost>("_ZN4gloo9transport3tcp13UnboundBuffer4sendEimmm");
    track(buffer, false, peer, slot);
    original(buffer, peer, slot, offset, bytes);
}

void gloo_receive(void * buffer, int peer, std::uint64_t slot, std::size_t offset, std::size_t bytes) {
    static const auto original = native<NativePost>("_ZN4gloo9transport3tcp13UnboundBuffer4recvEimmm");
    track(buffer, true, peer, slot);
    original(buffer, peer, slot, offset, bytes);
}

void gloo_send_ready(void * buffer, int peer) {
    static const auto original = native<NativeCompletion>("_ZN4gloo9transport3tcp13UnboundBuffer20handleSendCompletionEi");
    complete(original, buffer, false, peer);
}

void gloo_receive_ready(void * buffer, int peer) {
    static const auto original = native<NativeCompletion>("_ZN4gloo9transport3tcp13UnboundBuffer20handleRecvCompletionEi");
    complete(original, buffer, true, peer);
}
