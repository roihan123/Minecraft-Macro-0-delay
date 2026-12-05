#pragma once

#include <windows.h>

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "config.hpp"

#ifndef CREATE_WAITABLE_TIMER_HIGH_RESOLUTION
#define CREATE_WAITABLE_TIMER_HIGH_RESOLUTION 0x00000002
#endif

namespace mc {

constexpr ULONG_PTR kMacroExtraInfo = 0x4D434D4143524FULL; // "MCMACRO"
constexpr UINT WM_APP_MACRO_FIRED = WM_APP + 10;
constexpr UINT WM_APP_MACRO_DONE = WM_APP + 11;

class HighResClock {
public:
    HighResClock() {
        LARGE_INTEGER f{};
        QueryPerformanceFrequency(&f);
        freq_ = static_cast<double>(f.QuadPart);
        invFreqMs_ = (freq_ > 0.0) ? (1000.0 / freq_) : 0.0;
    }

    int64_t NowTicks() const {
        LARGE_INTEGER now{};
        QueryPerformanceCounter(&now);
        return now.QuadPart;
    }

    double NowMs() const {
        return static_cast<double>(NowTicks()) * invFreqMs_;
    }

    double Freq() const { return freq_; }
    double InvFreqMs() const { return invFreqMs_; }

private:
    double freq_ = 1.0;
    double invFreqMs_ = 0.0;
};

class HighResSleeper {
public:
    HighResSleeper() {
        timer_ = CreateWaitableTimerExW(nullptr, nullptr,
                                        CREATE_WAITABLE_TIMER_HIGH_RESOLUTION,
                                        TIMER_ALL_ACCESS);
        if (!timer_) {
            timer_ = CreateWaitableTimerW(nullptr, FALSE, nullptr);
        }
    }

    ~HighResSleeper() {
        if (timer_) {
            CloseHandle(timer_);
            timer_ = nullptr;
        }
    }

    HighResSleeper(const HighResSleeper&) = delete;
    HighResSleeper& operator=(const HighResSleeper&) = delete;

    // Hybrid wait: waitable timer handles coarse delay, QPC spin covers the last 1 ms.
    void SleepMs(double ms) const {
        if (ms <= 0.0) return;

        const int64_t start = clock_.NowTicks();
        const int64_t target = start + static_cast<int64_t>((ms / 1000.0) * clock_.Freq());

        if (timer_ && ms > 1.5) {
            const double coarseMs = ms - 1.0;
            LARGE_INTEGER due{};
            due.QuadPart = -static_cast<LONGLONG>(coarseMs * 10000.0); // 100ns units, relative
            if (SetWaitableTimer(timer_, &due, 0, nullptr, nullptr, FALSE)) {
                WaitForSingleObject(timer_, INFINITE);
            }
        }

        while (clock_.NowTicks() < target) {
            YieldProcessor();
        }
    }

    double NowMs() const { return clock_.NowMs(); }

private:
    HighResClock clock_;
    HANDLE timer_ = nullptr;
};

struct TriggerDecision {
    bool fire = false;
    bool suppress = false;
};

// Edge-triggered latch so holding Mouse Back fires once and never loops.
class TriggerLatch {
public:
    TriggerDecision OnDown(bool armed,
                           bool targetActive,
                           bool suppressInTarget,
                           bool isRunning,
                           double nowMs,
                           double debounceMs) {
        if (!armed || !targetActive) {
            return {false, false};
        }

        if (held_) {
            return {false, suppressedDown_};
        }

        held_ = true;
        suppressedDown_ = suppressInTarget;

        bool canFire = !isRunning && ((nowMs - lastFireMs_) >= debounceMs);
        if (canFire) {
            lastFireMs_ = nowMs;
        }
        return {canFire, suppressedDown_};
    }

    bool OnUp() {
        held_ = false;
        bool suppress = suppressedDown_;
        suppressedDown_ = false;
        return suppress;
    }

    void Reset() {
        held_ = false;
        suppressedDown_ = false;
    }

    bool IsHeld() const { return held_; }

private:
    bool held_ = false;
    bool suppressedDown_ = false;
    double lastFireMs_ = -1e9;
};

inline bool IsMinecraftFocused(const AppSettings& settings) {
    HWND fg = GetForegroundWindow();
    if (!fg) return false;

    if (!settings.windowClasses.empty()) {
        wchar_t cls[128]{};
        int len = GetClassNameW(fg, cls, 128);
        if (len <= 0) return false;
        std::wstring clsStr(cls, static_cast<size_t>(len));
        bool classMatch = false;
        for (const auto& allowed : settings.windowClasses) {
            if (_wcsicmp(clsStr.c_str(), allowed.c_str()) == 0) {
                classMatch = true;
                break;
            }
        }
        if (!classMatch) return false;
    }

    if (!settings.processNames.empty()) {
        DWORD pid = 0;
        GetWindowThreadProcessId(fg, &pid);
        if (pid == 0) return false;

        HANDLE hProc = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
        if (!hProc) return false;

        wchar_t pathBuf[MAX_PATH]{};
        DWORD size = MAX_PATH;
        bool procMatch = false;
        if (QueryFullProcessImageNameW(hProc, 0, pathBuf, &size) && size > 0) {
            std::wstring full(pathBuf, size);
            size_t slash = full.find_last_of(L"\\/");
            std::wstring exe = (slash == std::wstring::npos) ? full : full.substr(slash + 1);
            exe = ToLowerWide(exe);
            for (const auto& allowed : settings.processNames) {
                if (exe == allowed) {
                    procMatch = true;
                    break;
                }
            }
        }
        CloseHandle(hProc);
        if (!procMatch) return false;
    }

    return true;
}

inline void SendKeyInput(WORD vk, WORD scanCode, bool extended, bool keyUp) {
    INPUT in{};
    in.type = INPUT_KEYBOARD;
    if (scanCode != 0) {
        in.ki.wVk = 0;
        in.ki.wScan = scanCode;
        in.ki.dwFlags = KEYEVENTF_SCANCODE;
    } else {
        in.ki.wVk = vk;
        in.ki.dwFlags = 0;
    }
    if (extended) in.ki.dwFlags |= KEYEVENTF_EXTENDEDKEY;
    if (keyUp) in.ki.dwFlags |= KEYEVENTF_KEYUP;
    in.ki.dwExtraInfo = kMacroExtraInfo;
    SendInput(1, &in, sizeof(INPUT));
}

inline void SendMouseInput(MouseBtn btn, bool buttonUp) {
    INPUT in{};
    in.type = INPUT_MOUSE;
    switch (btn) {
        case MouseBtn::Left:
            in.mi.dwFlags = buttonUp ? MOUSEEVENTF_LEFTUP : MOUSEEVENTF_LEFTDOWN;
            break;
        case MouseBtn::Right:
            in.mi.dwFlags = buttonUp ? MOUSEEVENTF_RIGHTUP : MOUSEEVENTF_RIGHTDOWN;
            break;
        case MouseBtn::Middle:
            in.mi.dwFlags = buttonUp ? MOUSEEVENTF_MIDDLEUP : MOUSEEVENTF_MIDDLEDOWN;
            break;
        case MouseBtn::X1:
            in.mi.dwFlags = buttonUp ? MOUSEEVENTF_XUP : MOUSEEVENTF_XDOWN;
            in.mi.mouseData = XBUTTON1;
            break;
        case MouseBtn::X2:
            in.mi.dwFlags = buttonUp ? MOUSEEVENTF_XUP : MOUSEEVENTF_XDOWN;
            in.mi.mouseData = XBUTTON2;
            break;
        default:
            return;
    }
    in.mi.dwExtraInfo = kMacroExtraInfo;
    SendInput(1, &in, sizeof(INPUT));
}

class MacroEngine {
public:
    MacroEngine() = default;
    ~MacroEngine() { Stop(); }

    MacroEngine(const MacroEngine&) = delete;
    MacroEngine& operator=(const MacroEngine&) = delete;

    bool Start(HWND notifyHwnd, const AppConfig& cfg) {
        notifyHwnd_ = notifyHwnd;
        UpdateConfig(cfg);

        triggerEvent_ = CreateEventW(nullptr, FALSE, FALSE, nullptr);
        stopEvent_ = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        if (!triggerEvent_ || !stopEvent_) return false;

        worker_ = std::thread(&MacroEngine::WorkerLoop, this);

        instance_ = this;
        hook_ = SetWindowsHookExW(WH_MOUSE_LL, &MacroEngine::MouseHookProc,
                                  GetModuleHandleW(nullptr), 0);
        if (!hook_) {
            Stop();
            return false;
        }
        return true;
    }

    void Stop() {
        if (hook_) {
            UnhookWindowsHookEx(hook_);
            hook_ = nullptr;
        }
        if (instance_ == this) {
            instance_ = nullptr;
        }
        if (stopEvent_) {
            SetEvent(stopEvent_);
        }
        if (worker_.joinable()) {
            worker_.join();
        }
        if (triggerEvent_) {
            CloseHandle(triggerEvent_);
            triggerEvent_ = nullptr;
        }
        if (stopEvent_) {
            CloseHandle(stopEvent_);
            stopEvent_ = nullptr;
        }
    }

    void UpdateConfig(const AppConfig& cfg) {
        std::lock_guard<std::mutex> lock(cfgMutex_);
        config_ = cfg;
        onlyInMinecraft_.store(cfg.settings.onlyInMinecraft, std::memory_order_relaxed);
        suppressTrigger_.store(cfg.settings.suppressTriggerInMinecraft, std::memory_order_relaxed);
        debounceMs_.store(cfg.settings.debounceMs, std::memory_order_relaxed);

        int sel = selectedIndex_.load(std::memory_order_relaxed);
        if (sel >= static_cast<int>(config_.macros.size())) {
            selectedIndex_.store(-1, std::memory_order_relaxed);
        }
        latch_.Reset();
    }

    void SelectMacro(int index) {
        selectedIndex_.store(index, std::memory_order_relaxed);
    }

    int SelectedMacro() const {
        return selectedIndex_.load(std::memory_order_relaxed);
    }

    void SetOnlyInMinecraft(bool v) {
        onlyInMinecraft_.store(v, std::memory_order_relaxed);
    }

    bool OnlyInMinecraft() const {
        return onlyInMinecraft_.load(std::memory_order_relaxed);
    }

    void SetTickDelayOffsetMs(int offsetMs) {
        tickOffsetMs_.store(std::clamp(offsetMs, -12, 30), std::memory_order_relaxed);
    }

    int TickDelayOffsetMs() const {
        return tickOffsetMs_.load(std::memory_order_relaxed);
    }

    bool IsRunning() const {
        return isRunning_.load(std::memory_order_relaxed);
    }

    bool CheckMinecraftFocused() const {
        std::lock_guard<std::mutex> lock(cfgMutex_);
        return IsMinecraftFocused(config_.settings);
    }

private:
    static inline MacroEngine* instance_ = nullptr;

    HWND notifyHwnd_ = nullptr;
    HHOOK hook_ = nullptr;
    HANDLE triggerEvent_ = nullptr;
    HANDLE stopEvent_ = nullptr;
    std::thread worker_;

    mutable std::mutex cfgMutex_;
    AppConfig config_;

    std::mutex pendingMutex_;
    std::vector<MacroStep> pendingSteps_;
    int pendingOffsetMs_ = 0;

    std::atomic<int> selectedIndex_{-1};
    std::atomic<bool> onlyInMinecraft_{true};
    std::atomic<bool> suppressTrigger_{true};
    std::atomic<int> debounceMs_{30};
    std::atomic<int> tickOffsetMs_{0};
    std::atomic<bool> isRunning_{false};

    HighResClock clock_;
    TriggerLatch latch_; // Accessed only on the hook/UI thread

    static LRESULT CALLBACK MouseHookProc(int nCode, WPARAM wParam, LPARAM lParam) {
        if (nCode == HC_ACTION && instance_) {
            if (wParam == WM_XBUTTONDOWN || wParam == WM_XBUTTONUP) {
                const auto* info = reinterpret_cast<const MSLLHOOKSTRUCT*>(lParam);
                // Ignore synthetic/injected events and non-Back buttons immediately
                if ((info->flags & LLMHF_INJECTED) == 0 &&
                    info->dwExtraInfo != kMacroExtraInfo &&
                    HIWORD(info->mouseData) == XBUTTON1) {
                    if (instance_->HandleBackButton(wParam == WM_XBUTTONDOWN)) {
                        return 1; // Suppress raw XButton1 in Minecraft
                    }
                }
            }
        }
        return CallNextHookEx(nullptr, nCode, wParam, lParam);
    }

    bool HandleBackButton(bool isDown) {
        if (!isDown) {
            return latch_.OnUp();
        }

        const int sel = selectedIndex_.load(std::memory_order_relaxed);
        const bool armed = (sel >= 0);
        if (!armed) {
            return false;
        }

        bool targetActive = true;
        if (onlyInMinecraft_.load(std::memory_order_relaxed)) {
            std::lock_guard<std::mutex> lock(cfgMutex_);
            targetActive = IsMinecraftFocused(config_.settings);
        }

        TriggerDecision dec = latch_.OnDown(
            armed,
            targetActive,
            suppressTrigger_.load(std::memory_order_relaxed),
            isRunning_.load(std::memory_order_acquire),
            clock_.NowMs(),
            static_cast<double>(debounceMs_.load(std::memory_order_relaxed))
        );

        if (dec.fire) {
            std::vector<MacroStep> stepsCopy;
            {
                std::lock_guard<std::mutex> lock(cfgMutex_);
                if (sel >= 0 && sel < static_cast<int>(config_.macros.size())) {
                    stepsCopy = config_.macros[static_cast<size_t>(sel)].steps;
                }
            }
            if (!stepsCopy.empty()) {
                {
                    std::lock_guard<std::mutex> lock(pendingMutex_);
                    pendingSteps_ = std::move(stepsCopy);
                    pendingOffsetMs_ = tickOffsetMs_.load(std::memory_order_relaxed);
                }
                isRunning_.store(true, std::memory_order_release);
                SetEvent(triggerEvent_);
                if (notifyHwnd_) {
                    PostMessageW(notifyHwnd_, WM_APP_MACRO_FIRED, static_cast<WPARAM>(sel), 0);
                }
            }
        }

        return dec.suppress;
    }

    void WorkerLoop() {
        SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_HIGHEST);
        HighResSleeper sleeper;
        HANDLE handles[2] = {stopEvent_, triggerEvent_};

        while (true) {
            DWORD res = WaitForMultipleObjects(2, handles, FALSE, INFINITE);
            if (res == WAIT_OBJECT_0) {
                break; // stopEvent_ signaled
            }
            if (res != WAIT_OBJECT_0 + 1) {
                continue;
            }

            std::vector<MacroStep> steps;
            int offsetMs = 0;
            {
                std::lock_guard<std::mutex> lock(pendingMutex_);
                steps = std::move(pendingSteps_);
                offsetMs = pendingOffsetMs_;
            }

            ExecuteSteps(steps, offsetMs, sleeper);

            isRunning_.store(false, std::memory_order_release);
            if (notifyHwnd_) {
                PostMessageW(notifyHwnd_, WM_APP_MACRO_DONE, 0, 0);
            }
        }
    }

    static void ExecuteSteps(const std::vector<MacroStep>& steps,
                             int tickOffsetMs,
                             const HighResSleeper& sleeper) {
        for (const auto& step : steps) {
            switch (step.action) {
                case StepAction::KeyTap:
                    SendKeyInput(step.vk, step.scanCode, step.extended, false);
                    if (step.holdMs > 0.0) sleeper.SleepMs(step.holdMs);
                    SendKeyInput(step.vk, step.scanCode, step.extended, true);
                    break;
                case StepAction::KeyDown:
                    SendKeyInput(step.vk, step.scanCode, step.extended, false);
                    break;
                case StepAction::KeyUp:
                    SendKeyInput(step.vk, step.scanCode, step.extended, true);
                    break;
                case StepAction::MouseClick:
                    SendMouseInput(step.mouseBtn, false);
                    if (step.holdMs > 0.0) sleeper.SleepMs(step.holdMs);
                    SendMouseInput(step.mouseBtn, true);
                    break;
                case StepAction::MouseDown:
                    SendMouseInput(step.mouseBtn, false);
                    break;
                case StepAction::MouseUp:
                    SendMouseInput(step.mouseBtn, true);
                    break;
                case StepAction::Wait:
                    break;
            }

            double waitMs = step.delayAfterMs;
            // Apply user's live tick offset only to inter-tick waits (>= 20ms)
            if (waitMs >= 20.0 && tickOffsetMs != 0) {
                waitMs = std::max(1.0, waitMs + static_cast<double>(tickOffsetMs));
            }
            if (waitMs > 0.0) {
                sleeper.SleepMs(waitMs);
            }
        }
    }
};

} // namespace mc
