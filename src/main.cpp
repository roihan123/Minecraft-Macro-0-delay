#include <windows.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <iomanip>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#include "config.hpp"
#include "input_engine.hpp"
#include "pixel_art.hpp"
#include "ui.hpp"

namespace {

std::wstring GetExeDirectory() {
    wchar_t buf[MAX_PATH]{};
    DWORD len = GetModuleFileNameW(nullptr, buf, MAX_PATH);
    std::wstring full(buf, len);
    size_t slash = full.find_last_of(L"\\/");
    return (slash == std::wstring::npos) ? L"." : full.substr(0, slash);
}

void EnableDpiAwareness() {
    using SetDpiCtxFn = BOOL(WINAPI*)(DPI_AWARENESS_CONTEXT);
    HMODULE u32 = GetModuleHandleW(L"user32.dll");
    if (u32) {
        auto fn = reinterpret_cast<SetDpiCtxFn>(
            reinterpret_cast<void*>(GetProcAddress(u32, "SetProcessDpiAwarenessContext")));
        if (fn) {
            fn(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
            return;
        }
    }
    SetProcessDPIAware();
}

// Measures real hook-to-worker event wakeup latency on this PC (in microseconds).
double MeasureWorkerWakeupUs(int trials, double& outMaxUs) {
    mc::HighResClock clk;
    HANDLE evStart = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    HANDLE evDone = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    std::atomic<bool> stop{false};
    std::atomic<int64_t> wokeTick{0};

    std::thread worker([&]() {
        SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_HIGHEST);
        while (true) {
            WaitForSingleObject(evStart, INFINITE);
            if (stop.load(std::memory_order_acquire)) break;
            wokeTick.store(clk.NowTicks(), std::memory_order_release);
            SetEvent(evDone);
        }
    });

    double sumUs = 0.0;
    outMaxUs = 0.0;
    for (int i = 0; i < trials; ++i) {
        int64_t t0 = clk.NowTicks();
        SetEvent(evStart);
        WaitForSingleObject(evDone, INFINITE);
        double us = static_cast<double>(wokeTick.load(std::memory_order_acquire) - t0) * clk.InvFreqMs() * 1000.0;
        sumUs += us;
        if (us > outMaxUs) outMaxUs = us;
    }

    stop.store(true, std::memory_order_release);
    SetEvent(evStart);
    worker.join();
    CloseHandle(evStart);
    CloseHandle(evDone);
    return sumUs / static_cast<double>(trials);
}

int RunSelfTest(HINSTANCE hInst, const std::wstring& configPath, const std::wstring& reportPath) {
    std::ostringstream log;
    log << std::fixed << std::setprecision(3);
    int failures = 0;

    auto check = [&](bool cond, const std::string& name) {
        if (cond) {
            log << "[PASS] " << name << "\n";
        } else {
            log << "[FAIL] " << name << "\n";
            ++failures;
        }
    };

    mc::AppConfig cfg;
    std::wstring err;
    bool loaded = mc::LoadConfig(configPath, cfg, err);
    check(loaded, "Load macros.json");
    check(cfg.macros.size() == 5, "Loaded 5 default macros");
    check(cfg.settings.onlyInMinecraft == true, "onlyInMinecraft default true");
    check(cfg.settings.debounceMs == 30, "debounceMs == 30");

    if (loaded && cfg.macros.size() >= 5) {
        check(cfg.macros[0].id == "stun_slam" && cfg.macros[0].steps.size() == 5,
              "Macro 1 (Stun Slam) has 5 steps");
        check(cfg.macros[1].id == "cart" && cfg.macros[1].steps.size() == 5,
              "Macro 2 (Cart) has 5 steps");
        check(cfg.macros[2].id == "stun" && cfg.macros[2].steps.size() == 4,
              "Macro 3 (Stun) has 4 steps");
        check(cfg.macros[3].id == "anchor" && cfg.macros[3].steps.size() == 6,
              "Macro 4 (Anchor) has 6 steps");
        check(cfg.macros[4].id == "spear_slam" && cfg.macros[4].steps.size() == 5,
              "Macro 5 (Spear Stun Slam) has 5 steps");

        bool allScanCodesOk = true;
        for (const auto& m : cfg.macros) {
            for (const auto& s : m.steps) {
                if (s.action == mc::StepAction::KeyTap && s.scanCode == 0) {
                    allScanCodesOk = false;
                }
            }
        }
        check(allScanCodesOk, "All keyboard steps resolved hardware scan codes");

        // Verify pixel sprite mapping and exact 16-char row widths
        bool spritesOk = true;
        const mc::px::SpriteId allSprites[] = {
            mc::px::SpriteId::Off, mc::px::SpriteId::Mace, mc::px::SpriteId::Minecart,
            mc::px::SpriteId::Axe, mc::px::SpriteId::Anchor, mc::px::SpriteId::Spear,
            mc::px::SpriteId::Custom
        };
        for (auto sid : allSprites) {
            const char* const* rows = mc::px::GetSpriteData(sid);
            for (int r = 0; r < 16; ++r) {
                if (std::char_traits<char>::length(rows[r]) != 16) spritesOk = false;
            }
        }
        check(spritesOk, "All seven 16x16 pixel sprites have exact 16x16 dimensions");
        check(mc::px::ResolveSpriteId(cfg.macros[0].icon, cfg.macros[0].id) == mc::px::SpriteId::Mace &&
              mc::px::ResolveSpriteId(cfg.macros[1].icon, cfg.macros[1].id) == mc::px::SpriteId::Minecart &&
              mc::px::ResolveSpriteId(cfg.macros[2].icon, cfg.macros[2].id) == mc::px::SpriteId::Axe &&
              mc::px::ResolveSpriteId(cfg.macros[3].icon, cfg.macros[3].id) == mc::px::SpriteId::Anchor &&
              mc::px::ResolveSpriteId(cfg.macros[4].icon, cfg.macros[4].id) == mc::px::SpriteId::Spear,
              "Macro icons resolve to Mace, Minecart, Axe, Anchor, Spear");
    }

    // Verify all 9 user hotbar binds (1,2,3,4,5,x,c,r,forward)
    {
        const char* kbKeys[] = {"1", "2", "3", "4", "5", "x", "c", "r"};
        bool kbOk = true;
        for (const char* k : kbKeys) {
            WORD vk = 0, sc = 0;
            bool ext = false;
            if (!mc::ResolveVirtualKey(k, vk, sc, ext) || sc == 0) kbOk = false;
        }
        check(kbOk, "Hotbar keyboard binds (1,2,3,4,5,x,c,r) resolve with scan codes");

        mc::MouseBtn mb = mc::MouseBtn::None;
        check(mc::ResolveMouseButton("forward", mb) && mb == mc::MouseBtn::X2,
              "Hotbar mouse bind 'forward' resolves to XButton2");

        std::string sampleJson = R"({
            "macros": [{
                "id": "fwd_test",
                "name": "Forward Test",
                "steps": [{ "action": "key_tap", "key": "forward", "holdMs": 6, "delayAfterMs": 0 }]
            }]
        })";
        mc::AppConfig tmpCfg;
        std::wstring tmpErr;
        bool fwdParsed = mc::LoadConfigFromString(sampleJson, tmpCfg, tmpErr);
        check(fwdParsed && tmpCfg.macros.size() == 1 &&
              tmpCfg.macros[0].steps[0].action == mc::StepAction::MouseClick &&
              tmpCfg.macros[0].steps[0].mouseBtn == mc::MouseBtn::X2,
              "JSON key_tap with 'forward' maps to XButton2 MouseClick");
    }

    // Verify run-once trigger latch
    {
        mc::TriggerLatch latch;
        auto d1 = latch.OnDown(true, true, true, false, 100.0, 30.0);
        check(d1.fire && d1.suppress, "Latch fires once on initial press");
        auto dHold = latch.OnDown(true, true, true, false, 200.0, 30.0);
        check(!dHold.fire && dHold.suppress, "Latch blocks re-trigger while held");
        check(latch.OnUp() == true, "Latch suppresses matching release and resets");
        auto dBounce = latch.OnDown(true, true, true, false, 115.0, 30.0);
        check(!dBounce.fire && dBounce.suppress, "Latch blocks switch bounce within debounceMs");
        latch.OnUp();
        auto dOverlap = latch.OnDown(true, true, true, true, 300.0, 30.0);
        check(!dOverlap.fire && dOverlap.suppress, "Latch blocks overlapping trigger while running");
        latch.OnUp();
        auto d2 = latch.OnDown(true, true, true, false, 350.0, 30.0);
        check(d2.fire && d2.suppress, "Latch fires cleanly on next distinct click");
        latch.OnUp();
        auto dOutside = latch.OnDown(true, false, true, false, 500.0, 30.0);
        check(!dOutside.fire && !dOutside.suppress, "Latch passes through outside Minecraft");
        auto dOff = latch.OnDown(false, true, true, false, 600.0, 30.0);
        check(!dOff.fire && !dOff.suppress, "Latch passes through when OFF");
    }

    // Automated UI click-through, keyboard navigation, and empty/error state checks (R-26, R-27, R-32, R-35)
    {
        mc::MacroEngine engine;
        engine.UpdateConfig(cfg);
        mc::SwitcherWindow ui(engine, cfg, configPath, L"");
        bool created = ui.Create(hInst, false);
        check(created, "UI window created cleanly");
        if (created) {
            check(ui.FocusableCount() == 14, "All 14 interactive controls are keyboard-focusable");
            check(ui.TriggerControlForTest(mc::HitRect::Kind::MacroCard, 0) && engine.SelectedMacro() == 0,
                  "UI click: Macro 1 (Stun Slam) arms index 0");
            check(ui.TriggerControlForTest(mc::HitRect::Kind::MacroCard, 3) && engine.SelectedMacro() == 3,
                  "UI click: Macro 4 (Anchor Pop) arms index 3");
            check(ui.TriggerControlForTest(mc::HitRect::Kind::BtnOff) && engine.SelectedMacro() == -1,
                  "UI click: OFF / DISARM disarms to -1");
            check(ui.TriggerControlForTest(mc::HitRect::Kind::TickPlus) && engine.TickDelayOffsetMs() == 2,
                  "UI click: +2 shifts tick offset to +2 ms");
            check(ui.TriggerControlForTest(mc::HitRect::Kind::TickMinus) && engine.TickDelayOffsetMs() == 0,
                  "UI click: -2 shifts tick offset back to 0 ms");
            check(ui.TriggerControlForTest(mc::HitRect::Kind::TickPlus) &&
                  ui.TriggerControlForTest(mc::HitRect::Kind::TickReset) && engine.TickDelayOffsetMs() == 0,
                  "UI click: 0 resets tick offset to 0 ms");
            check(ui.TriggerControlForTest(mc::HitRect::Kind::ToggleMcOnly) && !engine.OnlyInMinecraft(),
                  "UI click: MC Only toggle switches to All Apps");
            check(ui.TriggerControlForTest(mc::HitRect::Kind::ToggleMcOnly) && engine.OnlyInMinecraft(),
                  "UI click: MC Only toggle switches back to MC Only");
            check(ui.TriggerControlForTest(mc::HitRect::Kind::BtnReload) && cfg.macros.size() == 5,
                  "UI click: Reload re-reads macros.json cleanly");

            // Keyboard operation checks (Tab, Enter, number keys, Escape)
            SendMessageW(ui.Handle(), WM_SETFOCUS, 0, 0);
            SendMessageW(ui.Handle(), WM_KEYDOWN, '2', 0);
            check(engine.SelectedMacro() == 1, "UI keyboard: pressing '2' arms Macro 2");
            SendMessageW(ui.Handle(), WM_KEYDOWN, VK_ESCAPE, 0);
            check(engine.SelectedMacro() == -1, "UI keyboard: pressing Escape disarms macro");
            SendMessageW(ui.Handle(), WM_KEYDOWN, VK_TAB, 0);
            SendMessageW(ui.Handle(), WM_KEYDOWN, VK_RETURN, 0);
            check(engine.SelectedMacro() == 0, "UI keyboard: Tab + Enter activates Macro 1");

            DestroyWindow(ui.Handle());
        }

        // Empty state & error state validation
        mc::AppConfig emptyCfg;
        mc::SwitcherWindow emptyUi(engine, emptyCfg, configPath, L"");
        bool emptyCreated = emptyUi.Create(hInst, false);
        check(emptyCreated && emptyUi.StatusText().find(L"No macros") != std::wstring::npos,
              "UI empty state displays guidance when macros array is empty");
        if (emptyCreated) DestroyWindow(emptyUi.Handle());

        mc::SwitcherWindow errUi(engine, emptyCfg, configPath, L"", L"JSON error at line 3");
        bool errCreated = errUi.Create(hInst, false);
        check(errCreated && errUi.StatusText().find(L"Reload") != std::wstring::npos,
              "UI error state displays recovery guidance on invalid config");
        if (errCreated) DestroyWindow(errUi.Handle());
    }

    // Real measured benchmarks on this PC: HighResSleeper vs default Windows Sleep() + worker wakeup
    log << "\nBENCHMARKS (measured on this machine):\n";
    {
        double maxWakeUs = 0.0;
        double avgWakeUs = MeasureWorkerWakeupUs(50, maxWakeUs);
        log << "Worker wakeup (50 trials): avg=" << avgWakeUs << " us, max=" << maxWakeUs << " us\n";
        check(avgWakeUs < 1000.0, "Worker wakeup latency is under 1 ms (1000 us)");

        mc::HighResSleeper sleeper;
        const int targets[] = {6, 10, 42, 50};
        for (int target : targets) {
            double hrSum = 0.0;
            double hrMaxErr = 0.0;
            double winSum = 0.0;
            double winMaxErr = 0.0;
            const int runs = 5;

            for (int r = 0; r < runs; ++r) {
                double t0 = sleeper.NowMs();
                sleeper.SleepMs(static_cast<double>(target));
                double eHr = sleeper.NowMs() - t0;
                hrSum += eHr;
                hrMaxErr = std::max(hrMaxErr, std::fabs(eHr - target));

                double t1 = sleeper.NowMs();
                Sleep(static_cast<DWORD>(target));
                double eWin = sleeper.NowMs() - t1;
                winSum += eWin;
                winMaxErr = std::max(winMaxErr, std::fabs(eWin - target));
            }

            double hrAvg = hrSum / runs;
            double winAvg = winSum / runs;
            log << "Target " << target << " ms | HighResSleeper avg=" << hrAvg
                << " ms (max err " << hrMaxErr << " ms) | Win32 Sleep() avg="
                << winAvg << " ms (max err " << winMaxErr << " ms)\n";
            check(hrMaxErr < 2.0, "HighResSleeper(" + std::to_string(target) + "ms) error < 2.0 ms");
        }
    }

    log << "\nSUMMARY: " << (failures == 0 ? "ALL PASSED" : "FAILED (" + std::to_string(failures) + ")") << "\n";

    if (!reportPath.empty()) {
        FILE* f = _wfopen(reportPath.c_str(), L"wb");
        if (f) {
            std::string s = log.str();
            fwrite(s.data(), 1, s.size(), f);
            fclose(f);
        }
    }
    return failures == 0 ? 0 : 1;
}

int RunCapturePreview(HINSTANCE hInst, const std::wstring& configPath, const std::wstring& bmpPath) {
    mc::AppConfig cfg;
    std::wstring err;
    mc::LoadConfig(configPath, cfg, err);

    mc::MacroEngine engine;
    engine.UpdateConfig(cfg);
    if (!cfg.macros.empty()) {
        engine.SelectMacro(0);
    }

    mc::SwitcherWindow ui(engine, cfg, configPath, L"", err);
    if (!ui.Create(hInst, false)) return 1;

    bool ok = ui.CaptureToBmp(bmpPath, true);
    DestroyWindow(ui.Handle());
    return ok ? 0 : 1;
}

} // namespace

int WINAPI wWinMain(HINSTANCE hInst, HINSTANCE, LPWSTR lpCmdLine, int) {
    EnableDpiAwareness();

    const std::wstring exeDir = GetExeDirectory();
    const std::wstring configPath = exeDir + L"\\macros.json";
    const std::wstring posPath = exeDir + L"\\window_pos.ini";

    if (lpCmdLine && wcsstr(lpCmdLine, L"--self-test") != nullptr) {
        int argc = 0;
        LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
        std::wstring reportPath;
        for (int i = 1; i < argc; ++i) {
            if (wcscmp(argv[i], L"--self-test") == 0 && i + 1 < argc) {
                reportPath = argv[i + 1];
                break;
            }
        }
        if (argv) LocalFree(argv);
        return RunSelfTest(hInst, configPath, reportPath);
    }

    if (lpCmdLine && wcsstr(lpCmdLine, L"--capture-ui") != nullptr) {
        int argc = 0;
        LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
        std::wstring bmpPath;
        for (int i = 1; i < argc; ++i) {
            if (wcscmp(argv[i], L"--capture-ui") == 0 && i + 1 < argc) {
                bmpPath = argv[i + 1];
                break;
            }
        }
        if (argv) LocalFree(argv);
        return RunCapturePreview(hInst, configPath, bmpPath);
    }

    HANDLE hMutex = CreateMutexW(nullptr, TRUE, L"Local\\MinecraftMacroSwitcher_Singleton_v1");
    if (hMutex && GetLastError() == ERROR_ALREADY_EXISTS) {
        HWND existing = FindWindowW(mc::kSwitcherWindowClass, nullptr);
        if (existing) {
            ShowWindow(existing, SW_RESTORE);
            SetWindowPos(existing, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
        }
        CloseHandle(hMutex);
        return 0;
    }

    mc::AppConfig config;
    std::wstring configErr;
    mc::LoadConfig(configPath, config, configErr);

    mc::MacroEngine engine;
    mc::SwitcherWindow ui(engine, config, configPath, posPath, configErr);

    if (!ui.Create(hInst, true)) {
        MessageBoxW(nullptr, L"Failed to create switcher window.", L"Minecraft Macro Switcher", MB_ICONERROR | MB_OK);
        if (hMutex) CloseHandle(hMutex);
        return 1;
    }

    if (!engine.Start(ui.Handle(), config)) {
        MessageBoxW(nullptr, L"Failed to install Windows mouse hook.", L"Minecraft Macro Switcher", MB_ICONERROR | MB_OK);
        if (hMutex) CloseHandle(hMutex);
        return 1;
    }

    MSG msg{};
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    engine.Stop();
    if (hMutex) CloseHandle(hMutex);
    return static_cast<int>(msg.wParam);
}
