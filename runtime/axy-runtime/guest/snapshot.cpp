#include "guest/snapshot.h"
#include <atomic>
#include <chrono>
#include <cstring>
#include <mutex>
#include <thread>
#include <ucontext.h>
#include <vector>
#include "core/log.h"
#include "guest/immortal.h"
#include "guest/internal.h"

namespace axy::guest {
struct Range { addr start; uint32_t size; size_t offset; };
struct Snapshot {
    std::vector<Range> ranges;
    std::vector<uint8_t> bytes, stack;
    char* stack_low = nullptr;
    ucontext_t context{};
    Thread thread;
    AllocatorState allocator;
    std::vector<std::any> host;
    std::atomic<int> resumes{0};
};
namespace {
struct Participant { std::function<std::any()> save; std::function<void(const std::any&)> restore; };
std::vector<Participant>& participants() { static Immortal<std::vector<Participant>> p; return p.value; }

std::atomic<bool> g_hold{false};
std::atomic<int> g_parked{0};
struct Hold { // every other guest thread waits in snapshot_checkpoint() while this exists
    bool ok = false;
    Hold() {
        g_hold = true;
        const int others = live_threads() - 1;
        const auto until = std::chrono::steady_clock::now() + std::chrono::milliseconds(500);
        while (!(ok = g_parked.load() >= others) && std::chrono::steady_clock::now() < until) std::this_thread::sleep_for(std::chrono::microseconds(200));
    }
    static void release() { g_hold = false; g_hold.notify_all(); }
};
void copy_out(Snapshot& s) {
    s.allocator = save_allocator();
    std::vector<std::pair<addr, uint32_t>> all = used_ranges(s.allocator);
    for (const Module* m : modules()) if (m->base < kArenaBase) all.emplace_back(m->base, m->size); // fixed-base images lie outside the arena
    const auto skipped = other_thread_ranges();
    size_t total = 0;
    for (auto [start, size] : all) {
        // Cut out the stacks and TEBs of the paused threads: they go on with their own.
        std::vector<std::pair<addr, uint32_t>> parts{{start, size}};
        for (auto [a, n] : skipped) {
            std::vector<std::pair<addr, uint32_t>> next;
            for (auto [p, len] : parts) {
                const addr lo = std::max(p, a), hi = std::min(p + len, a + n);
                if (lo >= hi) { next.emplace_back(p, len); continue; }
                if (lo > p) next.emplace_back(p, lo - p);
                if (hi < p + len) next.emplace_back(hi, p + len - hi);
            }
            parts = std::move(next);
        }
        for (auto [p, len] : parts) { s.ranges.push_back({p, len, total}); total += len; }
    }
    s.bytes.resize(total);
    for (const Range& r : s.ranges) std::memcpy(s.bytes.data() + r.offset, ptr(r.start), r.size);
}

// Runs on its own stack, because it overwrites the thread's.
Snapshot* g_restoring = nullptr;
alignas(64) char g_restore_stack[64 * 1024];
__attribute__((no_sanitize("address"), no_stack_protector)) void rewrite_stack() {
    Snapshot* s = g_restoring;
    const char* from = reinterpret_cast<const char*>(s->stack.data());
    for (size_t i = 0, n = s->stack.size(); i < n; ++i) const_cast<volatile char*>(s->stack_low)[i] = from[i];
    setcontext(&s->context);
}
} // namespace

void add_snapshot_state(std::function<std::any()> save, std::function<void(const std::any&)> restore) { participants().push_back({std::move(save), std::move(restore)}); }
size_t snapshot_bytes(const Snapshot& s) { return s.bytes.size() + s.stack.size(); }

void snapshot_checkpoint() {
    if (!g_hold.load(std::memory_order_acquire)) return;
    ++g_parked;
    g_hold.wait(true);
    --g_parked;
}

__attribute__((noinline)) std::shared_ptr<Snapshot> take_snapshot(bool& resumed, std::string& error) {
    resumed = false;
    Thread* t = current();
    if (!t || !t->is_main) { error = "not on the game's main thread"; return nullptr; }
    // The raw pointer lives on the copied stack; ownership does not, so that a resume cannot release it twice.
    static Immortal<std::shared_ptr<Snapshot>> owner_storage;
    auto& owner = owner_storage.value;
    owner = std::make_shared<Snapshot>();
    Snapshot* volatile s = owner.get();
    if (Hold h; !h.ok) { Hold::release(); owner.reset(); error = "the sound thread did not pause"; return nullptr; }
    copy_out(*s);
    for (const auto& p : participants()) s->host.push_back(p.save());
    s->thread = *t;
    const int before = s->resumes;
    getcontext(&s->context);                                    // a resume comes back here
    if (s->resumes.load() != before) { Hold::release(); resumed = true; return nullptr; }
    s->stack_low = reinterpret_cast<char*>(s->context.uc_mcontext.gregs[REG_RSP]) - 256;
    s->stack.assign(s->stack_low, t->host_stack_top);
    Hold::release();
    return std::move(owner);
}

bool restore_snapshot(const std::shared_ptr<Snapshot>& keep, std::string& error) {
    Thread* t = current();
    if (!t || !t->is_main || !keep) { error = "nothing to restore"; return false; }
    if (Hold h; !h.ok) { Hold::release(); error = "the sound thread did not pause"; return false; }
    Snapshot* s = keep.get();                                   // the caller's owner lives elsewhere and survives
    restore_allocator(s->allocator);
    for (const Range& r : s->ranges) std::memcpy(ptr(r.start), s->bytes.data() + r.offset, r.size);
    for (size_t i = 0; i < participants().size() && i < s->host.size(); ++i) participants()[i].restore(s->host[i]);
    *t = s->thread;
    ++s->resumes;
    g_restoring = s;
    static ucontext_t trampoline;
    getcontext(&trampoline);
    trampoline.uc_stack.ss_sp = g_restore_stack;
    trampoline.uc_stack.ss_size = sizeof g_restore_stack;
    trampoline.uc_link = nullptr;
    makecontext(&trampoline, rewrite_stack, 0);
    setcontext(&trampoline);
    std::abort();
}
} // namespace axy::guest
