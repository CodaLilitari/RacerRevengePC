#pragma once
#include <chrono>

namespace rr::game {
// The one host time source behind the race loop, the menus, the fades and the
// track fog. It IS the steady clock: with nothing installed, now() returns
// exactly what those readers read before.
//
// Only the agent hooks (platform/linux/native/agent_bridge50ra.h) install a
// source, once, on the main thread, before the first reader. That lets them
// hold the game still while an agent decides, or move it in exact 16 ms steps,
// with every one of these readers seeing the same continuous time.
struct HostTimeSource50RA final {
    using Clock=std::chrono::steady_clock;
    static inline Clock::time_point (*installed)() noexcept=nullptr;
    static Clock::time_point now() noexcept {return installed?installed():Clock::now();}
};
}
