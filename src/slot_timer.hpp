#pragma once
#include <windows.h>
#include <chrono>
#include <thread>

namespace lens {

class SlotTimer {
    HANDLE timer=nullptr;
public:
    using Clock=std::chrono::steady_clock;
    SlotTimer()=default;
    SlotTimer(const SlotTimer&)=delete;
    ~SlotTimer() { if (timer) CloseHandle(timer); }
    void waitUntil(Clock::time_point deadline) {
        if (!timer) timer=CreateWaitableTimerExW(nullptr,nullptr,CREATE_WAITABLE_TIMER_HIGH_RESOLUTION,
                                                TIMER_MODIFY_STATE | SYNCHRONIZE);
        const auto ticks=std::chrono::duration_cast<std::chrono::nanoseconds>(deadline-Clock::now()).count()/100;
        if (ticks<=0) return;
        LARGE_INTEGER due{};
        due.QuadPart=-ticks;
        if (timer && SetWaitableTimer(timer,&due,0,nullptr,nullptr,FALSE))
            WaitForSingleObject(timer,55);
        else std::this_thread::sleep_until(deadline);
    }
};
}
