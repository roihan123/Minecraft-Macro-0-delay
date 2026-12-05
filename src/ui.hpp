#pragma once

#include <windows.h>
#include <windowsx.h>
#include <shellapi.h>

#include <algorithm>
#include <cstdio>
#include <string>
#include <vector>

#include "config.hpp"
#include "input_engine.hpp"
#include "pixel_art.hpp"

namespace mc {

constexpr wchar_t kSwitcherWindowClass[] = L"MinecraftMacroSwitcherWnd_v2";

struct HitRect {
    RECT rc{};
    enum class Kind {
        None,
        HeaderDrag,
        BtnMinimize,
        BtnClose,
        BtnOff,
        MacroCard,
        TickMinus,
        TickReset,
        TickPlus,
        ToggleMcOnly,
        BtnEditJson,
        BtnReload
    } kind = Kind::None;
    int index = -1;
    bool focusable = false;
};

class SwitcherWindow {
public:
    SwitcherWindow(MacroEngine& engine,
                   AppConfig& config,
                   std::wstring configPath,
                   std::wstring posPath,
                   std::wstring initialError = L"")
        : engine_(engine),
          config_(config),
          configPath_(std::move(configPath)),
          posPath_(std::move(posPath)),
          configError_(std::move(initialError)) {}

    ~SwitcherWindow() {
        DestroyFonts();
    }

    bool Create(HINSTANCE hInst, bool showWindow = true) {
        hInst_ = hInst;

        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.style = CS_HREDRAW | CS_VREDRAW;
        wc.lpfnWndProc = &SwitcherWindow::WndProc;
        wc.hInstance = hInst_;
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.lpszClassName = kSwitcherWindowClass;
        RegisterClassExW(&wc);

        POINT startPos = ChooseInitialPosition();
        dpi_ = GetDpiForPoint(startPos);
        RecreateFonts();

        SIZE sz = ComputeWindowSize();

        DWORD exStyle = WS_EX_NOACTIVATE | WS_EX_APPWINDOW;
        if (config_.settings.alwaysOnTop) exStyle |= WS_EX_TOPMOST;

        hwnd_ = CreateWindowExW(
            exStyle,
            kSwitcherWindowClass,
            L"Minecraft Macro Switcher",
            WS_POPUP | WS_CLIPCHILDREN,
            startPos.x, startPos.y, sz.cx, sz.cy,
            nullptr, nullptr, hInst_, this
        );

        if (!hwnd_) return false;

        RebuildLayout();

        if (!configError_.empty()) {
            SetStatus(L"Fix macros.json and click Reload.", true);
        } else if (config_.macros.empty()) {
            SetStatus(L"No macros configured. Click Edit JSON.", false);
        } else {
            SetStatus(L"Ready: " + std::to_wstring(config_.macros.size()) + L" macros loaded.", false);
        }

        if (showWindow) {
            ShowWindow(hwnd_, SW_SHOWNOACTIVATE);
            UpdateWindow(hwnd_);
            SetTimer(hwnd_, kTimerFocusPoll, 250, nullptr);
        }
        return true;
    }

    HWND Handle() const { return hwnd_; }

    // Renders the live double-buffered UI surface directly to a lossless 24-bit BMP.
    bool CaptureToBmp(const std::wstring& bmpPath, bool fakeMcLive = false) {
        if (!hwnd_) return false;
        const bool prevLive = mcFocused_;
        mcFocused_ = fakeMcLive;

        RECT cr{};
        GetClientRect(hwnd_, &cr);
        const int w = cr.right - cr.left;
        const int h = cr.bottom - cr.top;
        if (w <= 0 || h <= 0) {
            mcFocused_ = prevLive;
            return false;
        }

        HDC screenDc = GetDC(hwnd_);
        HDC memDc = CreateCompatibleDC(screenDc);

        BITMAPINFO bmi{};
        bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        bmi.bmiHeader.biWidth = w;
        bmi.bmiHeader.biHeight = h; // bottom-up DIB
        bmi.bmiHeader.biPlanes = 1;
        bmi.bmiHeader.biBitCount = 24;
        bmi.bmiHeader.biCompression = BI_RGB;

        void* bits = nullptr;
        HBITMAP dib = CreateDIBSection(screenDc, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0);
        if (!dib || !bits) {
            if (dib) DeleteObject(dib);
            DeleteDC(memDc);
            ReleaseDC(hwnd_, screenDc);
            mcFocused_ = prevLive;
            return false;
        }

        HGDIOBJ oldBmp = SelectObject(memDc, dib);
        PaintToDC(memDc, w, h);
        GdiFlush();

        const DWORD stride = ((static_cast<DWORD>(w) * 3 + 3) & ~3u);
        const DWORD imgSize = stride * static_cast<DWORD>(h);

        BITMAPFILEHEADER bfh{};
        bfh.bfType = 0x4D42; // "BM"
        bfh.bfOffBits = sizeof(BITMAPFILEHEADER) + sizeof(BITMAPINFOHEADER);
        bfh.bfSize = bfh.bfOffBits + imgSize;

        FILE* f = _wfopen(bmpPath.c_str(), L"wb");
        bool ok = false;
        if (f) {
            ok = fwrite(&bfh, sizeof(bfh), 1, f) == 1 &&
                 fwrite(&bmi.bmiHeader, sizeof(BITMAPINFOHEADER), 1, f) == 1 &&
                 fwrite(bits, 1, imgSize, f) == imgSize;
            fclose(f);
        }

        SelectObject(memDc, oldBmp);
        DeleteObject(dib);
        DeleteDC(memDc);
        ReleaseDC(hwnd_, screenDc);
        mcFocused_ = prevLive;
        return ok;
    }

    // Invokes a hit target by kind/index for automated UI click-through tests.
    bool TriggerControlForTest(HitRect::Kind kind, int index = -1) {
        for (const auto& hr : hits_) {
            if (hr.kind == kind && (index < 0 || hr.index == index)) {
                HandleClick(hr);
                return true;
            }
        }
        return false;
    }

    std::wstring StatusText() const { return statusText_; }
    size_t FocusableCount() const {
        size_t n = 0;
        for (const auto& hr : hits_) if (hr.focusable) ++n;
        return n;
    }

private:
    static constexpr UINT_PTR kTimerFocusPoll = 1;
    static constexpr UINT_PTR kTimerFlashClear = 2;

    // Verified WCAG AA palette tokens (Deepslate stone + Redstone + Emerald + Gold focus).
    static constexpr COLORREF kObsidianEdge   = RGB(14, 16, 21);   // #0E1015
    static constexpr COLORREF kRecessedWell   = RGB(27, 30, 38);   // #1B1E26
    static constexpr COLORREF kDeepslateBg    = RGB(38, 41, 50);   // #262932
    static constexpr COLORREF kStoneRest      = RGB(52, 57, 70);   // #343946
    static constexpr COLORREF kStoneHover     = RGB(62, 69, 84);   // #3E4554
    static constexpr COLORREF kStonePressed   = RGB(35, 39, 49);   // #232731
    static constexpr COLORREF kStoneLight     = RGB(126, 136, 161);// #7E88A1 (4.10:1 on #262932)
    static constexpr COLORREF kWellLight      = RGB(116, 126, 150);// #747E96 (4.10:1 on #1B1E26)
    static constexpr COLORREF kStoneShadow    = RGB(22, 25, 32);   // #161920

    static constexpr COLORREF kArmedBg        = RGB(24, 56, 44);   // #18382C
    static constexpr COLORREF kArmedFlashBg   = RGB(32, 82, 62);   // #20523E
    static constexpr COLORREF kEmeraldAccent  = RGB(76, 224, 138); // #4CE08A (8.53:1 on #262932)
    static constexpr COLORREF kEmeraldDark    = RGB(29, 122, 76);  // #1D7A4C
    static constexpr COLORREF kArmedSubText   = RGB(183, 247, 210);// #B7F7D2 (10.51:1 on #18382C)
    static constexpr COLORREF kLivePillBg     = RGB(23, 51, 40);   // #173328
    static constexpr COLORREF kLivePillText   = RGB(138, 245, 180);// #8AF5B4 (10.26:1)
    static constexpr COLORREF kArmedTagInk    = RGB(11, 31, 22);   // #0B1F16 (10.10:1 on #4CE08A)

    static constexpr COLORREF kRedstoneBg     = RGB(74, 28, 34);   // #4A1C22
    static constexpr COLORREF kRedstoneBorder = RGB(242, 95, 92);  // #F25F5C (4.54:1 on #262932)
    static constexpr COLORREF kRedstoneDark   = RGB(122, 30, 34);  // #7A1E22
    static constexpr COLORREF kRedstoneText   = RGB(255, 224, 224);// #FFE0E0 (11.48:1 on #4A1C22)

    static constexpr COLORREF kAmberBg        = RGB(61, 43, 16);   // #3D2B10
    static constexpr COLORREF kAmberBorder    = RGB(234, 179, 8);  // #EAB308
    static constexpr COLORREF kAmberText      = RGB(253, 230, 138);// #FDE68A (10.87:1 on #3D2B10)

    static constexpr COLORREF kFocusGold      = RGB(250, 204, 21); // #FACC15 (7.54:1+ on all slots)
    static constexpr COLORREF kTextPrimary    = RGB(244, 246, 250);// #F4F6FA
    static constexpr COLORREF kTextSecondary  = RGB(203, 211, 227);// #CBD3E3 (7.67:1 on #343946)
    static constexpr COLORREF kTextMutedWell  = RGB(196, 204, 220);// #C4CCDC (10.33:1 on #1B1E26)

    MacroEngine& engine_;
    AppConfig& config_;
    std::wstring configPath_;
    std::wstring posPath_;
    std::wstring configError_;

    HINSTANCE hInst_ = nullptr;
    HWND hwnd_ = nullptr;
    UINT dpi_ = 96;

    HFONT fontBold_ = nullptr;
    HFONT fontRegular_ = nullptr;
    HFONT fontSmall_ = nullptr;
    HFONT fontMono_ = nullptr;

    std::vector<HitRect> hits_;
    int hoveredHit_ = -1;
    int pressedHit_ = -1;
    int focusedHit_ = -1;
    bool keyboardActive_ = false;

    bool dragging_ = false;
    POINT dragOffset_{};

    bool mcFocused_ = false;
    bool flashActive_ = false;
    bool isReloading_ = false;
    int lastFiredIndex_ = -1;
    std::wstring statusText_;
    bool statusIsError_ = false;

    int S(int px) const {
        return MulDiv(px, static_cast<int>(dpi_), 96);
    }

    // Strict integer scaling keeps pixel-art sprites and bevels sharp at every DPI.
    int PxScale() const {
        if (dpi_ >= 192) return 4;
        if (dpi_ >= 144) return 3;
        return 2;
    }

    void DestroyFonts() {
        if (fontBold_) { DeleteObject(fontBold_); fontBold_ = nullptr; }
        if (fontRegular_) { DeleteObject(fontRegular_); fontRegular_ = nullptr; }
        if (fontSmall_) { DeleteObject(fontSmall_); fontSmall_ = nullptr; }
        if (fontMono_) { DeleteObject(fontMono_); fontMono_ = nullptr; }
    }

    HFONT MakeFont(int pt, int weight, const wchar_t* face) const {
        return CreateFontW(
            -MulDiv(pt, static_cast<int>(dpi_), 72),
            0, 0, 0, weight, FALSE, FALSE, FALSE,
            DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
            CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, face
        );
    }

    void RecreateFonts() {
        DestroyFonts();
        fontBold_ = MakeFont(9, FW_BOLD, L"Segoe UI");
        fontRegular_ = MakeFont(9, FW_NORMAL, L"Segoe UI");
        fontSmall_ = MakeFont(8, FW_SEMIBOLD, L"Segoe UI");
        fontMono_ = MakeFont(8, FW_NORMAL, L"Consolas");
    }

    static UINT GetDpiForPoint(POINT pt) {
        HMONITOR mon = MonitorFromPoint(pt, MONITOR_DEFAULTTONEAREST);
        using GetDpiForMonitorFn = HRESULT(WINAPI*)(HMONITOR, int, UINT*, UINT*);
        HMODULE shcore = LoadLibraryW(L"shcore.dll");
        if (shcore) {
            auto fn = reinterpret_cast<GetDpiForMonitorFn>(
                reinterpret_cast<void*>(GetProcAddress(shcore, "GetDpiForMonitor")));
            UINT dx = 96, dy = 96;
            if (fn && SUCCEEDED(fn(mon, 0, &dx, &dy)) && dx > 0) {
                FreeLibrary(shcore);
                return dx;
            }
            FreeLibrary(shcore);
        }
        HDC dc = GetDC(nullptr);
        UINT dpi = static_cast<UINT>(GetDeviceCaps(dc, LOGPIXELSX));
        ReleaseDC(nullptr, dc);
        return dpi > 0 ? dpi : 96;
    }

    struct MonitorCollect {
        RECT primaryWork{};
        bool hasSecondary = false;
        RECT secondaryWork{};
    };

    static BOOL CALLBACK EnumMonProc(HMONITOR hMon, HDC, LPRECT, LPARAM lp) {
        auto* col = reinterpret_cast<MonitorCollect*>(lp);
        MONITORINFO mi{};
        mi.cbSize = sizeof(mi);
        if (GetMonitorInfoW(hMon, &mi)) {
            if (mi.dwFlags & MONITORINFOF_PRIMARY) {
                col->primaryWork = mi.rcWork;
            } else if (!col->hasSecondary) {
                col->hasSecondary = true;
                col->secondaryWork = mi.rcWork;
            }
        }
        return TRUE;
    }

    POINT ChooseInitialPosition() const {
        int sx = 0, sy = 0;
        if (LoadSavedPosition(sx, sy)) {
            POINT pt{sx + 20, sy + 20};
            if (MonitorFromPoint(pt, MONITOR_DEFAULTTONULL) != nullptr) {
                return {sx, sy};
            }
        }

        MonitorCollect col{};
        EnumDisplayMonitors(nullptr, nullptr, &SwitcherWindow::EnumMonProc, reinterpret_cast<LPARAM>(&col));
        if (col.hasSecondary) {
            return {col.secondaryWork.left + 28, col.secondaryWork.top + 28};
        }
        return {std::max(0L, col.primaryWork.right - 360), col.primaryWork.top + 28};
    }

    bool LoadSavedPosition(int& x, int& y) const {
        FILE* f = _wfopen(posPath_.c_str(), L"r");
        if (!f) return false;
        int rx = 0, ry = 0;
        bool ok = (fscanf(f, "%d %d", &rx, &ry) == 2);
        fclose(f);
        if (ok) {
            x = rx;
            y = ry;
        }
        return ok;
    }

    void SavePosition() const {
        if (!hwnd_) return;
        RECT r{};
        if (!GetWindowRect(hwnd_, &r)) return;
        FILE* f = _wfopen(posPath_.c_str(), L"w");
        if (!f) return;
        fprintf(f, "%ld %ld\n", r.left, r.top);
        fclose(f);
    }

    SIZE ComputeWindowSize() const {
        const int w = S(340);
        const int macroCount = static_cast<int>(config_.macros.size());
        const int pad = S(10);
        const int headerH = S(38);
        const int armedDeckH = S(58);
        const int errorBannerH = configError_.empty() ? 0 : S(48);
        const int sectionLabelH = S(22);
        const int cardH = S(54);
        const int cardGap = S(6);
        const int emptyStateH = S(64);
        const int trayH = S(84);
        const int footerH = S(24);

        int listH = (macroCount > 0) ? (macroCount * (cardH + cardGap)) : (emptyStateH + cardGap);
        int h = S(4) + headerH + S(8) + armedDeckH + S(8) +
                (errorBannerH > 0 ? errorBannerH + S(8) : 0) +
                sectionLabelH + listH + S(4) + trayH + S(6) + footerH + pad;
        return {w, h};
    }

    void RebuildLayout() {
        hits_.clear();
        RECT cr{};
        GetClientRect(hwnd_, &cr);
        const int w = cr.right - cr.left;
        const int pad = S(10);

        const int topY = S(3);
        const int headerH = S(38);
        const int winBtnSz = S(24);
        const int winBtnY = topY + (headerH - winBtnSz) / 2;
        RECT rcClose{w - pad - winBtnSz, winBtnY, w - pad, winBtnY + winBtnSz};
        RECT rcMin{rcClose.left - S(4) - winBtnSz, winBtnY, rcClose.left - S(4), winBtnY + winBtnSz};
        hits_.push_back({{S(3), topY, rcMin.left - S(4), topY + headerH}, HitRect::Kind::HeaderDrag, -1, false});

        int y = topY + headerH + S(8);
        const int armedDeckH = S(58);
        const int offW = S(70);
        const int offH = S(34);
        const int offY = y + (armedDeckH - offH) / 2;
        RECT rcOff{w - pad - S(8) - offW, offY, w - pad - S(8), offY + offH};
        hits_.push_back({rcOff, HitRect::Kind::BtnOff, -1, true});
        y += armedDeckH + S(8);

        if (!configError_.empty()) {
            y += S(48) + S(8);
        }

        y += S(22);
        const int cardH = S(54);
        if (!config_.macros.empty()) {
            for (int i = 0; i < static_cast<int>(config_.macros.size()); ++i) {
                hits_.push_back({{pad, y, w - pad, y + cardH}, HitRect::Kind::MacroCard, i, true});
                y += cardH + S(6);
            }
        } else {
            y += S(64) + S(6);
        }

        y += S(4);
        const int trayPad = S(8);
        const int row1Y = y + trayPad;
        const int btnH = S(30);
        const int smallW = S(34);
        RECT rcPlus{w - pad - trayPad - smallW, row1Y, w - pad - trayPad, row1Y + btnH};
        RECT rcReset{rcPlus.left - S(4) - smallW, row1Y, rcPlus.left - S(4), row1Y + btnH};
        RECT rcMinus{rcReset.left - S(4) - smallW, row1Y, rcReset.left - S(4), row1Y + btnH};
        hits_.push_back({rcMinus, HitRect::Kind::TickMinus, -1, true});
        hits_.push_back({rcReset, HitRect::Kind::TickReset, -1, true});
        hits_.push_back({rcPlus, HitRect::Kind::TickPlus, -1, true});

        const int row2Y = row1Y + btnH + S(8);
        const int gap = S(6);
        const int avail = (w - 2 * pad - 2 * trayPad) - 2 * gap;
        const int w1 = static_cast<int>(avail * 0.42);
        const int w2 = static_cast<int>(avail * 0.30);
        const int w3 = avail - w1 - w2;
        RECT rcMc{pad + trayPad, row2Y, pad + trayPad + w1, row2Y + btnH};
        RECT rcEdit{rcMc.right + gap, row2Y, rcMc.right + gap + w2, row2Y + btnH};
        RECT rcReload{rcEdit.right + gap, row2Y, rcEdit.right + gap + w3, row2Y + btnH};
        hits_.push_back({rcMc, HitRect::Kind::ToggleMcOnly, -1, true});
        hits_.push_back({rcEdit, HitRect::Kind::BtnEditJson, -1, true});
        hits_.push_back({rcReload, HitRect::Kind::BtnReload, -1, true});

        // Header window buttons last in tab order so loadouts come first
        hits_.push_back({rcMin, HitRect::Kind::BtnMinimize, -1, true});
        hits_.push_back({rcClose, HitRect::Kind::BtnClose, -1, true});

        if (focusedHit_ >= static_cast<int>(hits_.size())) {
            focusedHit_ = -1;
        }
    }

    void SetStatus(const std::wstring& msg, bool isErr) {
        statusText_ = msg;
        statusIsError_ = isErr;
        if (hwnd_) InvalidateRect(hwnd_, nullptr, FALSE);
    }

    void ResizeToFit() {
        SIZE sz = ComputeWindowSize();
        SetWindowPos(hwnd_, nullptr, 0, 0, sz.cx, sz.cy,
                     SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
        RebuildLayout();
        InvalidateRect(hwnd_, nullptr, FALSE);
    }

    void DoReloadConfig() {
        isReloading_ = true;
        SetStatus(L"Reloading macros.json...", false);
        UpdateWindow(hwnd_);

        AppConfig newCfg;
        std::wstring err;
        bool ok = LoadConfig(configPath_, newCfg, err);
        isReloading_ = false;

        if (!ok) {
            configError_ = err;
            ResizeToFit();
            SetStatus(L"Reload failed. Fix macros.json and click Reload.", true);
            return;
        }

        configError_.clear();
        config_ = std::move(newCfg);
        engine_.UpdateConfig(config_);
        SetWindowPos(hwnd_,
                     config_.settings.alwaysOnTop ? HWND_TOPMOST : HWND_NOTOPMOST,
                     0, 0, 0, 0,
                     SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
        ResizeToFit();
        if (config_.macros.empty()) {
            SetStatus(L"Loaded 0 macros. Click Edit JSON to add one.", false);
        } else {
            SetStatus(L"Reloaded " + std::to_wstring(config_.macros.size()) + L" macros.", false);
        }
    }

    int HitTest(POINT pt) const {
        for (int i = 0; i < static_cast<int>(hits_.size()); ++i) {
            if (PtInRect(&hits_[static_cast<size_t>(i)].rc, pt)) {
                return i;
            }
        }
        return -1;
    }

    void MoveFocus(int delta) {
        if (hits_.empty()) return;
        const int count = static_cast<int>(hits_.size());
        int idx = focusedHit_;
        for (int step = 0; step < count; ++step) {
            if (idx < 0) {
                idx = (delta >= 0) ? 0 : (count - 1);
            } else {
                idx = (idx + delta + count) % count;
            }
            if (hits_[static_cast<size_t>(idx)].focusable) {
                focusedHit_ = idx;
                keyboardActive_ = true;
                InvalidateRect(hwnd_, nullptr, FALSE);
                return;
            }
        }
    }

    void HandleClick(const HitRect& hr) {
        switch (hr.kind) {
            case HitRect::Kind::BtnClose:
                SavePosition();
                DestroyWindow(hwnd_);
                break;
            case HitRect::Kind::BtnMinimize:
                ShowWindow(hwnd_, SW_MINIMIZE);
                break;
            case HitRect::Kind::BtnOff:
                engine_.SelectMacro(-1);
                SetStatus(L"Disarmed: Mouse Back passes through.", false);
                InvalidateRect(hwnd_, nullptr, FALSE);
                break;
            case HitRect::Kind::MacroCard:
                engine_.SelectMacro(hr.index);
                if (hr.index >= 0 && hr.index < static_cast<int>(config_.macros.size())) {
                    SetStatus(L"Armed: " + config_.macros[static_cast<size_t>(hr.index)].name, false);
                }
                InvalidateRect(hwnd_, nullptr, FALSE);
                break;
            case HitRect::Kind::TickMinus:
                engine_.SetTickDelayOffsetMs(engine_.TickDelayOffsetMs() - 2);
                SetStatus(L"Tick offset: " + FormatSignedMs(engine_.TickDelayOffsetMs()), false);
                InvalidateRect(hwnd_, nullptr, FALSE);
                break;
            case HitRect::Kind::TickReset:
                engine_.SetTickDelayOffsetMs(0);
                SetStatus(L"Tick offset reset to 0 ms.", false);
                InvalidateRect(hwnd_, nullptr, FALSE);
                break;
            case HitRect::Kind::TickPlus:
                engine_.SetTickDelayOffsetMs(engine_.TickDelayOffsetMs() + 2);
                SetStatus(L"Tick offset: " + FormatSignedMs(engine_.TickDelayOffsetMs()), false);
                InvalidateRect(hwnd_, nullptr, FALSE);
                break;
            case HitRect::Kind::ToggleMcOnly: {
                bool next = !engine_.OnlyInMinecraft();
                engine_.SetOnlyInMinecraft(next);
                SetStatus(next ? L"Scope: Minecraft Java only." : L"Scope: All apps (test mode).", !next);
                InvalidateRect(hwnd_, nullptr, FALSE);
                break;
            }
            case HitRect::Kind::BtnEditJson:
                ShellExecuteW(nullptr, L"open", L"notepad.exe", configPath_.c_str(), nullptr, SW_SHOWNORMAL);
                SetStatus(L"Opened macros.json. Click Reload after saving.", false);
                break;
            case HitRect::Kind::BtnReload:
                DoReloadConfig();
                break;
            default:
                break;
        }
    }

    static std::wstring FormatSignedMs(int v) {
        if (v > 0) return L"+" + std::to_wstring(v) + L" ms";
        return std::to_wstring(v) + L" ms";
    }

    void DrawStoneButton(HDC hdc,
                         const RECT& rc,
                         bool hovered,
                         bool pressed,
                         bool focused,
                         COLORREF fill,
                         COLORREF topBevel,
                         COLORREF botBevel) const {
        COLORREF f = pressed ? kStonePressed : fill;
        COLORREF tl = pressed ? botBevel : topBevel;
        COLORREF br = pressed ? topBevel : botBevel;
        px::DrawPixelBevel(hdc, rc, std::max(2, PxScale()), f, tl, br, kObsidianEdge);
        if (hovered && !pressed) {
            RECT inset{rc.left + 1, rc.top + 1, rc.right - 1, rc.bottom - 1};
            px::DrawPixelFrame(hdc, inset, 1, kStoneLight);
        }
        if (focused && keyboardActive_) {
            px::DrawPixelFrame(hdc, rc, 2, kFocusGold);
        }
    }

    void DrawItemSlotCavity(HDC hdc, int x, int y, int slotSize, px::SpriteId sprite, bool armedRim) const {
        RECT r{x, y, x + slotSize, y + slotSize};
        if (armedRim) {
            px::DrawPixelBevel(hdc, r, 2, kRecessedWell, kEmeraldAccent, kEmeraldDark, kObsidianEdge);
        } else {
            // Classic Minecraft recessed item slot: dark top-left shadow, light bottom-right edge
            px::DrawPixelBevel(hdc, r, 2, kRecessedWell, kObsidianEdge, kWellLight, kObsidianEdge);
        }

        const int scale = PxScale();
        const int spritePx = 16 * scale;
        const int sx = x + (slotSize - spritePx) / 2;
        const int sy = y + (slotSize - spritePx) / 2;
        px::DrawSprite16(hdc, sprite, sx, sy, scale);
    }

    void PaintToDC(HDC hdc, int w, int h) const {
        SetBkMode(hdc, TRANSPARENT);
        const int pad = S(10);
        const int bevel = std::max(2, PxScale());

        RECT full{0, 0, w, h};
        px::DrawPixelBevel(hdc, full, bevel, kDeepslateBg, kStoneLight, kStoneShadow, kObsidianEdge);

        const int topY = S(3);
        const int headerH = S(38);
        RECT rcHeader{S(3), topY, w - S(3), topY + headerH};
        HBRUSH hdrBr = CreateSolidBrush(kRecessedWell);
        FillRect(hdc, &rcHeader, hdrBr);
        DeleteObject(hdrBr);

        RECT rcHdrDiv{S(3), topY + headerH - 2, w - S(3), topY + headerH};
        HBRUSH divBr = CreateSolidBrush(kObsidianEdge);
        FillRect(hdc, &rcHdrDiv, divBr);
        DeleteObject(divBr);

        const int titleScale = PxScale();
        const int titleH = 7 * titleScale;
        const int titleY = topY + (headerH - titleH) / 2;
        px::DrawPixelText(hdc, "MC MACRO", pad + S(2), titleY, titleScale, kTextPrimary, kObsidianEdge);

        // Foreground focus status block (solid pixel bevel, no idle pulse)
        RECT rcLive{w - pad - S(136), topY + S(8), w - pad - S(58), topY + headerH - S(8)};
        if (mcFocused_) {
            px::DrawPixelBevel(hdc, rcLive, 1, kLivePillBg, kEmeraldAccent, kEmeraldDark, kObsidianEdge);
            SelectObject(hdc, fontSmall_);
            SetTextColor(hdc, kLivePillText);
            DrawTextW(hdc, L"MC LIVE", -1, &rcLive, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        } else {
            px::DrawPixelBevel(hdc, rcLive, 1, kStoneRest, kWellLight, kStoneShadow, kObsidianEdge);
            SelectObject(hdc, fontSmall_);
            SetTextColor(hdc, kTextSecondary);
            DrawTextW(hdc, L"STANDBY", -1, &rcLive, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        }

        // Recessed armed status deck keeps emerald focused on the active loadout row.
        int y = topY + headerH + S(8);
        const int armedDeckH = S(58);
        RECT rcDeck{pad, y, w - pad, y + armedDeckH};
        const int selected = engine_.SelectedMacro();
        const bool isArmed = (selected >= 0 && selected < static_cast<int>(config_.macros.size()));
        const COLORREF deckFill = flashActive_ ? kArmedFlashBg : kRecessedWell;
        const COLORREF deckTop = flashActive_ ? kEmeraldAccent : kObsidianEdge;
        const COLORREF deckBot = flashActive_ ? kEmeraldDark : kWellLight;
        px::DrawPixelBevel(hdc, rcDeck, 2, deckFill, deckTop, deckBot, kObsidianEdge);

        const int slotSz = std::max(S(40), 16 * PxScale() + 8);
        const int deckSlotY = rcDeck.top + (armedDeckH - slotSz) / 2;
        px::SpriteId deckSprite = px::SpriteId::Off;
        std::wstring deckTitle = L"Macro Disarmed";
        if (isArmed) {
            const auto& activeProf = config_.macros[static_cast<size_t>(selected)];
            deckSprite = px::ResolveSpriteId(activeProf.icon, activeProf.id);
            deckTitle = activeProf.name;
        }
        DrawItemSlotCavity(hdc, rcDeck.left + S(8), deckSlotY, slotSz, deckSprite, isArmed);

        const int deckTextX = rcDeck.left + S(14) + slotSz;
        const int deckTextRight = rcDeck.right - S(86);
        SelectObject(hdc, fontBold_);
        SetTextColor(hdc, kTextPrimary);
        RECT rDeckTitle{deckTextX, rcDeck.top + S(10), deckTextRight, rcDeck.top + S(30)};
        DrawTextW(hdc, deckTitle.c_str(), -1, &rDeckTitle, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);

        SelectObject(hdc, fontMono_);
        SetTextColor(hdc, flashActive_ ? kEmeraldAccent : (isArmed ? kArmedSubText : kTextMutedWell));
        RECT rDeckSub{deckTextX, rcDeck.top + S(30), deckTextRight, rcDeck.bottom - S(8)};
        const wchar_t* triggerHint = flashActive_ ? L"FIRED (1x)" : L"Back Button: Run Once";
        DrawTextW(hdc, triggerHint, -1, &rDeckSub, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);

        y += armedDeckH + S(8);

        if (!configError_.empty()) {
            RECT rcErr{pad, y, w - pad, y + S(48)};
            px::DrawPixelBevel(hdc, rcErr, 2, kRedstoneBg, kRedstoneBorder, kRedstoneDark, kObsidianEdge);
            SelectObject(hdc, fontSmall_);
            SetTextColor(hdc, kRedstoneText);
            RECT rErrTxt{rcErr.left + S(8), rcErr.top + S(4), rcErr.right - S(8), rcErr.bottom - S(4)};
            std::wstring errLine = L"Config Error: " + configError_;
            DrawTextW(hdc, errLine.c_str(), -1, &rErrTxt, DT_LEFT | DT_VCENTER | DT_WORDBREAK | DT_END_ELLIPSIS);
            y += S(48) + S(8);
        }

        RECT rcSecLbl{pad + S(2), y, w - pad, y + S(20)};
        SelectObject(hdc, fontSmall_);
        SetTextColor(hdc, kTextSecondary);
        DrawTextW(hdc, isReloading_ ? L"Reloading macros.json..." : L"Loadouts (1-Click Switch)", -1,
                  &rcSecLbl, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
        y += S(22);

        if (config_.macros.empty()) {
            RECT rcEmpty{pad, y, w - pad, y + S(64)};
            px::DrawPixelBevel(hdc, rcEmpty, 2, kRecessedWell, kObsidianEdge, kWellLight, kObsidianEdge);
            SelectObject(hdc, fontRegular_);
            SetTextColor(hdc, kTextMutedWell);
            RECT rEmptyTxt{rcEmpty.left + S(10), rcEmpty.top + S(8), rcEmpty.right - S(10), rcEmpty.bottom - S(8)};
            DrawTextW(hdc, L"No macros in macros.json. Click Edit JSON to add a preset, then click Reload.",
                      -1, &rEmptyTxt, DT_LEFT | DT_VCENTER | DT_WORDBREAK);
            y += S(64) + S(6);
        } else {
            y += static_cast<int>(config_.macros.size()) * (S(54) + S(6));
        }

        y += S(4);
        RECT rcTray{pad, y, w - pad, y + S(84)};
        px::DrawPixelBevel(hdc, rcTray, 2, kRecessedWell, kObsidianEdge, kWellLight, kObsidianEdge);

        for (int i = 0; i < static_cast<int>(hits_.size()); ++i) {
            const HitRect& hr = hits_[static_cast<size_t>(i)];
            const bool hovered = (i == hoveredHit_);
            const bool pressed = (i == pressedHit_);
            const bool focused = (i == focusedHit_);

            switch (hr.kind) {
                case HitRect::Kind::BtnMinimize:
                case HitRect::Kind::BtnClose: {
                    COLORREF bg = hovered
                        ? (hr.kind == HitRect::Kind::BtnClose ? kRedstoneBg : kStoneHover)
                        : kStoneRest;
                    COLORREF tb = (hovered && hr.kind == HitRect::Kind::BtnClose) ? kRedstoneBorder : kStoneLight;
                    DrawStoneButton(hdc, hr.rc, hovered, pressed, focused, bg, tb, kStoneShadow);
                    const COLORREF ink = (hovered && hr.kind == HitRect::Kind::BtnClose) ? kRedstoneText : kTextPrimary;
                    const int cx = (hr.rc.left + hr.rc.right) / 2;
                    const int cy = (hr.rc.top + hr.rc.bottom) / 2;
                    const int p = std::max(2, PxScale());
                    HBRUSH inkBr = CreateSolidBrush(ink);
                    if (hr.kind == HitRect::Kind::BtnMinimize) {
                        RECT bar{cx - 2 * p, cy + p / 2, cx + 2 * p + (p > 2 ? 1 : 0), cy + p / 2 + p};
                        FillRect(hdc, &bar, inkBr);
                    } else {
                        // Crisp 5x5 pixel X centered inside the close button
                        for (int k = -2; k <= 2; ++k) {
                            RECT p1{cx + k * p - p / 2, cy + k * p - p / 2,
                                    cx + k * p - p / 2 + p, cy + k * p - p / 2 + p};
                            RECT p2{cx + k * p - p / 2, cy - k * p - p / 2,
                                    cx + k * p - p / 2 + p, cy - k * p - p / 2 + p};
                            FillRect(hdc, &p1, inkBr);
                            FillRect(hdc, &p2, inkBr);
                        }
                    }
                    DeleteObject(inkBr);
                    break;
                }
                case HitRect::Kind::BtnOff: {
                    const bool isOff = !isArmed;
                    COLORREF bg = isOff ? kRedstoneBg : (hovered ? kStoneHover : kStoneRest);
                    COLORREF tb = isOff ? kRedstoneBorder : kStoneLight;
                    COLORREF bb = isOff ? kRedstoneDark : kStoneShadow;
                    DrawStoneButton(hdc, hr.rc, hovered, pressed, focused, bg, tb, bb);
                    SelectObject(hdc, fontBold_);
                    SetTextColor(hdc, isOff ? kRedstoneText : kTextPrimary);
                    RECT tr = hr.rc;
                    DrawTextW(hdc, isOff ? L"OFF" : L"DISARM", -1, &tr, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
                    break;
                }
                case HitRect::Kind::MacroCard: {
                    if (hr.index < 0 || hr.index >= static_cast<int>(config_.macros.size())) break;
                    const auto& prof = config_.macros[static_cast<size_t>(hr.index)];
                    const bool active = (selected == hr.index);
                    const bool flashing = (flashActive_ && lastFiredIndex_ == hr.index);
                    COLORREF bg = flashing ? kArmedFlashBg
                                : (active ? kArmedBg : (hovered ? kStoneHover : kStoneRest));
                    COLORREF tb = active ? kEmeraldAccent : kStoneLight;
                    COLORREF bb = active ? kEmeraldDark : kStoneShadow;
                    DrawStoneButton(hdc, hr.rc, hovered, pressed, focused, bg, tb, bb);

                    // Left recessed 16x16 pixel item slot
                    const int cardSlotY = hr.rc.top + ((hr.rc.bottom - hr.rc.top) - slotSz) / 2;
                    px::SpriteId sprite = px::ResolveSpriteId(prof.icon, prof.id);
                    DrawItemSlotCavity(hdc, hr.rc.left + S(7), cardSlotY, slotSz, sprite, active);

                    const int textX = hr.rc.left + S(13) + slotSz;
                    const int tagW = active ? S(54) : 0;
                    const int textRight = hr.rc.right - S(8) - tagW;

                    SelectObject(hdc, fontBold_);
                    SetTextColor(hdc, kTextPrimary);
                    std::wstring label = std::to_wstring(hr.index + 1) + L". " + prof.name;
                    RECT rName{textX, hr.rc.top + S(7), textRight, hr.rc.top + S(27)};
                    DrawTextW(hdc, label.c_str(), -1, &rName, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);

                    SelectObject(hdc, fontMono_);
                    SetTextColor(hdc, active ? kArmedSubText : kTextSecondary);
                    RECT rSub{textX, hr.rc.top + S(27), hr.rc.right - S(8), hr.rc.bottom - S(6)};
                    DrawTextW(hdc, prof.subtitle.c_str(), -1, &rSub, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);

                    // Explicit non-color state tag so active row is unmistakable
                    if (active) {
                        RECT rTag{hr.rc.right - S(58), hr.rc.top + S(8), hr.rc.right - S(8), hr.rc.top + S(25)};
                        HBRUSH tagBr = CreateSolidBrush(kEmeraldAccent);
                        FillRect(hdc, &rTag, tagBr);
                        DeleteObject(tagBr);
                        SelectObject(hdc, fontSmall_);
                        SetTextColor(hdc, kArmedTagInk);
                        DrawTextW(hdc, L"ARMED", -1, &rTag, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
                    }
                    break;
                }
                case HitRect::Kind::TickMinus:
                case HitRect::Kind::TickReset:
                case HitRect::Kind::TickPlus: {
                    COLORREF bg = hovered ? kStoneHover : kStoneRest;
                    DrawStoneButton(hdc, hr.rc, hovered, pressed, focused, bg, kStoneLight, kStoneShadow);
                    SelectObject(hdc, fontMono_);
                    SetTextColor(hdc, kTextPrimary);
                    RECT tr = hr.rc;
                    const wchar_t* txt = (hr.kind == HitRect::Kind::TickMinus) ? L"-2"
                                       : (hr.kind == HitRect::Kind::TickPlus) ? L"+2" : L"0";
                    DrawTextW(hdc, txt, -1, &tr, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
                    break;
                }
                case HitRect::Kind::ToggleMcOnly: {
                    const bool mcOnly = engine_.OnlyInMinecraft();
                    COLORREF bg = mcOnly ? (hovered ? kStoneHover : kStoneRest) : kAmberBg;
                    COLORREF tb = mcOnly ? kStoneLight : kAmberBorder;
                    COLORREF bb = kStoneShadow;
                    DrawStoneButton(hdc, hr.rc, hovered, pressed, focused, bg, tb, bb);
                    SelectObject(hdc, fontSmall_);
                    SetTextColor(hdc, mcOnly ? kTextPrimary : kAmberText);
                    RECT tr = hr.rc;
                    DrawTextW(hdc, mcOnly ? L"MC Only: ON" : L"Scope: All Apps", -1,
                              &tr, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
                    break;
                }
                case HitRect::Kind::BtnEditJson:
                case HitRect::Kind::BtnReload: {
                    COLORREF bg = hovered ? kStoneHover : kStoneRest;
                    DrawStoneButton(hdc, hr.rc, hovered, pressed, focused, bg, kStoneLight, kStoneShadow);
                    SelectObject(hdc, fontSmall_);
                    SetTextColor(hdc, kTextPrimary);
                    RECT tr = hr.rc;
                    DrawTextW(hdc, hr.kind == HitRect::Kind::BtnEditJson ? L"Edit JSON" : L"Reload", -1,
                              &tr, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
                    break;
                }
                default:
                    break;
            }
        }

        // Tick offset label aligned to the left of the tick buttons
        for (const auto& hr : hits_) {
            if (hr.kind == HitRect::Kind::TickMinus) {
                RECT rLbl{pad + S(10), hr.rc.top, hr.rc.left - S(6), hr.rc.bottom};
                SelectObject(hdc, fontMono_);
                SetTextColor(hdc, kTextMutedWell);
                std::wstring lbl = L"Tick Offset: " + FormatSignedMs(engine_.TickDelayOffsetMs());
                DrawTextW(hdc, lbl.c_str(), -1, &rLbl, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
                break;
            }
        }

        // Status footer bar
        RECT rFootBg{pad, h - S(28), w - pad, h - S(6)};
        HBRUSH fBr = CreateSolidBrush(statusIsError_ ? kRedstoneBg : kRecessedWell);
        FillRect(hdc, &rFootBg, fBr);
        DeleteObject(fBr);
        px::DrawPixelFrame(hdc, rFootBg, 1, statusIsError_ ? kRedstoneBorder : kObsidianEdge);

        RECT rFootTxt{rFootBg.left + S(8), rFootBg.top, rFootBg.right - S(8), rFootBg.bottom};
        SelectObject(hdc, fontSmall_);
        SetTextColor(hdc, statusIsError_ ? kRedstoneText : kTextMutedWell);
        DrawTextW(hdc, statusText_.c_str(), -1, &rFootTxt, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
    }

    void Paint(HDC screenDc) const {
        RECT cr{};
        GetClientRect(hwnd_, &cr);
        const int w = cr.right - cr.left;
        const int h = cr.bottom - cr.top;
        if (w <= 0 || h <= 0) return;

        HDC memDc = CreateCompatibleDC(screenDc);
        HBITMAP bmp = CreateCompatibleBitmap(screenDc, w, h);
        HGDIOBJ oldBmp = SelectObject(memDc, bmp);

        PaintToDC(memDc, w, h);
        BitBlt(screenDc, 0, 0, w, h, memDc, 0, 0, SRCCOPY);

        SelectObject(memDc, oldBmp);
        DeleteObject(bmp);
        DeleteDC(memDc);
    }

    LRESULT HandleMessage(UINT msg, WPARAM wParam, LPARAM lParam) {
        switch (msg) {
            case WM_MOUSEACTIVATE:
                // Prevent 2nd-monitor clicks from pulling focus out of Minecraft.
                return MA_NOACTIVATE;

            case WM_ERASEBKGND:
                return 1;

            case WM_SETCURSOR:
                if (LOWORD(lParam) == HTCLIENT) {
                    POINT pt{};
                    GetCursorPos(&pt);
                    ScreenToClient(hwnd_, &pt);
                    int idx = HitTest(pt);
                    if (idx >= 0) {
                        const auto kind = hits_[static_cast<size_t>(idx)].kind;
                        if (kind == HitRect::Kind::HeaderDrag) {
                            SetCursor(LoadCursorW(nullptr, IDC_SIZEALL));
                            return TRUE;
                        }
                        if (kind != HitRect::Kind::None) {
                            SetCursor(LoadCursorW(nullptr, IDC_HAND));
                            return TRUE;
                        }
                    }
                    SetCursor(LoadCursorW(nullptr, IDC_ARROW));
                    return TRUE;
                }
                break;

            case WM_PAINT: {
                PAINTSTRUCT ps{};
                HDC hdc = BeginPaint(hwnd_, &ps);
                Paint(hdc);
                EndPaint(hwnd_, &ps);
                return 0;
            }

            case WM_SETFOCUS:
                keyboardActive_ = true;
                if (focusedHit_ < 0) MoveFocus(1);
                InvalidateRect(hwnd_, nullptr, FALSE);
                return 0;

            case WM_KILLFOCUS:
                keyboardActive_ = false;
                InvalidateRect(hwnd_, nullptr, FALSE);
                return 0;

            case WM_KEYDOWN: {
                switch (wParam) {
                    case VK_TAB:
                        MoveFocus((GetKeyState(VK_SHIFT) & 0x8000) ? -1 : 1);
                        return 0;
                    case VK_DOWN:
                    case VK_RIGHT:
                        MoveFocus(1);
                        return 0;
                    case VK_UP:
                    case VK_LEFT:
                        MoveFocus(-1);
                        return 0;
                    case VK_RETURN:
                    case VK_SPACE:
                        if (focusedHit_ >= 0 && focusedHit_ < static_cast<int>(hits_.size())) {
                            HandleClick(hits_[static_cast<size_t>(focusedHit_)]);
                        }
                        return 0;
                    case VK_ESCAPE:
                    case '0':
                        engine_.SelectMacro(-1);
                        SetStatus(L"Disarmed via keyboard.", false);
                        InvalidateRect(hwnd_, nullptr, FALSE);
                        return 0;
                    default:
                        if (wParam >= '1' && wParam <= '9') {
                            int idx = static_cast<int>(wParam - '1');
                            if (idx < static_cast<int>(config_.macros.size())) {
                                engine_.SelectMacro(idx);
                                SetStatus(L"Armed: " + config_.macros[static_cast<size_t>(idx)].name, false);
                                InvalidateRect(hwnd_, nullptr, FALSE);
                            }
                            return 0;
                        }
                        break;
                }
                break;
            }

            case WM_MOUSEMOVE: {
                if (dragging_) {
                    POINT cur{};
                    GetCursorPos(&cur);
                    SetWindowPos(hwnd_, nullptr,
                                 cur.x - dragOffset_.x, cur.y - dragOffset_.y,
                                 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
                    return 0;
                }
                POINT pt{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
                int idx = HitTest(pt);
                if (idx != hoveredHit_) {
                    hoveredHit_ = idx;
                    TRACKMOUSEEVENT tme{sizeof(tme), TME_LEAVE, hwnd_, 0};
                    TrackMouseEvent(&tme);
                    InvalidateRect(hwnd_, nullptr, FALSE);
                }
                return 0;
            }

            case WM_MOUSELEAVE:
                if (hoveredHit_ != -1) {
                    hoveredHit_ = -1;
                    InvalidateRect(hwnd_, nullptr, FALSE);
                }
                return 0;

            case WM_LBUTTONDOWN: {
                POINT pt{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
                int idx = HitTest(pt);
                if (idx >= 0) {
                    const HitRect& hr = hits_[static_cast<size_t>(idx)];
                    if (hr.kind == HitRect::Kind::HeaderDrag) {
                        dragging_ = true;
                        RECT wr{};
                        GetWindowRect(hwnd_, &wr);
                        POINT cur{};
                        GetCursorPos(&cur);
                        dragOffset_ = {cur.x - wr.left, cur.y - wr.top};
                        SetCapture(hwnd_);
                    } else {
                        pressedHit_ = idx;
                        SetCapture(hwnd_);
                        InvalidateRect(hwnd_, nullptr, FALSE);
                    }
                }
                return 0;
            }

            case WM_LBUTTONUP: {
                if (dragging_) {
                    dragging_ = false;
                    ReleaseCapture();
                    SavePosition();
                    return 0;
                }
                if (pressedHit_ >= 0) {
                    int target = pressedHit_;
                    pressedHit_ = -1;
                    ReleaseCapture();
                    POINT pt{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
                    if (HitTest(pt) == target && target < static_cast<int>(hits_.size())) {
                        HandleClick(hits_[static_cast<size_t>(target)]);
                    }
                    InvalidateRect(hwnd_, nullptr, FALSE);
                }
                return 0;
            }

            case WM_TIMER:
                if (wParam == kTimerFocusPoll) {
                    bool focused = engine_.CheckMinecraftFocused();
                    if (focused != mcFocused_) {
                        mcFocused_ = focused;
                        InvalidateRect(hwnd_, nullptr, FALSE);
                    }
                } else if (wParam == kTimerFlashClear) {
                    KillTimer(hwnd_, kTimerFlashClear);
                    flashActive_ = false;
                    InvalidateRect(hwnd_, nullptr, FALSE);
                }
                return 0;

            case WM_APP_MACRO_FIRED:
                flashActive_ = true;
                lastFiredIndex_ = static_cast<int>(wParam);
                SetTimer(hwnd_, kTimerFlashClear, 160, nullptr);
                InvalidateRect(hwnd_, nullptr, FALSE);
                return 0;

            case WM_APP_MACRO_DONE:
                return 0;

            case WM_DPICHANGED:
                dpi_ = HIWORD(wParam);
                RecreateFonts();
                ResizeToFit();
                return 0;

            case WM_CLOSE:
                SavePosition();
                DestroyWindow(hwnd_);
                return 0;

            case WM_DESTROY:
                KillTimer(hwnd_, kTimerFocusPoll);
                KillTimer(hwnd_, kTimerFlashClear);
                PostQuitMessage(0);
                return 0;
        }
        return DefWindowProcW(hwnd_, msg, wParam, lParam);
    }

    static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
        SwitcherWindow* self = nullptr;
        if (msg == WM_NCCREATE) {
            auto* cs = reinterpret_cast<CREATESTRUCTW*>(lParam);
            self = static_cast<SwitcherWindow*>(cs->lpCreateParams);
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
            self->hwnd_ = hwnd;
        } else {
            self = reinterpret_cast<SwitcherWindow*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
        }
        if (self) return self->HandleMessage(msg, wParam, lParam);
        return DefWindowProcW(hwnd, msg, wParam, lParam);
    }
};

} // namespace mc
