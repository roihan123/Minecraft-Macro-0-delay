#pragma once

#include <windows.h>

#include <algorithm>
#include <cctype>
#include <string>
#include <vector>

#include "json.hpp"

namespace mc {

enum class StepAction {
    KeyTap,
    KeyDown,
    KeyUp,
    MouseClick,
    MouseDown,
    MouseUp,
    Wait
};

enum class MouseBtn {
    None,
    Left,
    Right,
    Middle,
    X1, // Back
    X2  // Forward
};

struct MacroStep {
    StepAction action = StepAction::Wait;
    WORD vk = 0;
    WORD scanCode = 0;
    bool extended = false;
    MouseBtn mouseBtn = MouseBtn::None;
    double holdMs = 0.0;
    double delayAfterMs = 0.0;
};

struct MacroProfile {
    std::string id;
    std::string icon;
    std::wstring name;
    std::wstring subtitle;
    std::vector<MacroStep> steps;
};

struct AppSettings {
    bool onlyInMinecraft = true;
    bool suppressTriggerInMinecraft = true;
    int debounceMs = 30;
    bool alwaysOnTop = true;
    std::vector<std::wstring> windowClasses = {L"GLFW30", L"LWJGL"};
    std::vector<std::wstring> processNames = {L"javaw.exe", L"java.exe"};
};

struct AppConfig {
    AppSettings settings;
    std::vector<MacroProfile> macros;
};

inline std::wstring Utf8ToWide(const std::string& s) {
    if (s.empty()) return L"";
    int needed = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    if (needed <= 0) return L"";
    std::wstring out(static_cast<size_t>(needed), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), out.data(), needed);
    return out;
}

inline std::string ToLowerAscii(std::string s) {
    for (char& c : s) {
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    return s;
}

inline std::wstring ToLowerWide(std::wstring s) {
    for (wchar_t& c : s) {
        if (c >= L'A' && c <= L'Z') c = static_cast<wchar_t>(c - L'A' + L'a');
    }
    return s;
}

inline bool ResolveMouseButton(const std::string& raw, MouseBtn& outBtn) {
    std::string k = ToLowerAscii(raw);
    if (k == "left" || k == "lmb" || k == "mouse1") { outBtn = MouseBtn::Left; return true; }
    if (k == "right" || k == "rmb" || k == "mouse2") { outBtn = MouseBtn::Right; return true; }
    if (k == "middle" || k == "mmb" || k == "mouse3") { outBtn = MouseBtn::Middle; return true; }
    if (k == "back" || k == "xbutton1" || k == "mouse4" || k == "mb4") { outBtn = MouseBtn::X1; return true; }
    if (k == "forward" || k == "xbutton2" || k == "mouse5" || k == "mb5") { outBtn = MouseBtn::X2; return true; }
    return false;
}

inline bool ResolveVirtualKey(const std::string& raw, WORD& outVk, WORD& outScan, bool& outExtended) {
    std::string k = ToLowerAscii(raw);
    outVk = 0;
    outScan = 0;
    outExtended = false;

    if (k.size() == 1) {
        char c = k[0];
        if (c >= '0' && c <= '9') {
            outVk = static_cast<WORD>(c);
        } else if (c >= 'a' && c <= 'z') {
            outVk = static_cast<WORD>('A' + (c - 'a'));
        } else {
            switch (c) {
                case '-': outVk = VK_OEM_MINUS; break;
                case '=': outVk = VK_OEM_PLUS; break;
                case '[': outVk = VK_OEM_4; break;
                case ']': outVk = VK_OEM_6; break;
                case ';': outVk = VK_OEM_1; break;
                case '\'': outVk = VK_OEM_7; break;
                case ',': outVk = VK_OEM_COMMA; break;
                case '.': outVk = VK_OEM_PERIOD; break;
                case '/': outVk = VK_OEM_2; break;
                case '\\': outVk = VK_OEM_5; break;
                case '`': outVk = VK_OEM_3; break;
                default: return false;
            }
        }
    } else if (k == "space") { outVk = VK_SPACE; }
    else if (k == "shift" || k == "lshift") { outVk = VK_LSHIFT; }
    else if (k == "rshift") { outVk = VK_RSHIFT; }
    else if (k == "ctrl" || k == "lctrl" || k == "control") { outVk = VK_LCONTROL; }
    else if (k == "rctrl") { outVk = VK_RCONTROL; outExtended = true; }
    else if (k == "alt" || k == "lalt") { outVk = VK_LMENU; }
    else if (k == "ralt") { outVk = VK_RMENU; outExtended = true; }
    else if (k == "tab") { outVk = VK_TAB; }
    else if (k == "esc" || k == "escape") { outVk = VK_ESCAPE; }
    else if (k == "enter" || k == "return") { outVk = VK_RETURN; }
    else if (k == "backspace") { outVk = VK_BACK; }
    else if (k == "capslock" || k == "caps") { outVk = VK_CAPITAL; }
    else if (k == "up") { outVk = VK_UP; outExtended = true; }
    else if (k == "down") { outVk = VK_DOWN; outExtended = true; }
    else if (k == "left_arrow") { outVk = VK_LEFT; outExtended = true; }
    else if (k == "right_arrow") { outVk = VK_RIGHT; outExtended = true; }
    else if (k.size() >= 2 && k[0] == 'f') {
        int fn = std::atoi(k.c_str() + 1);
        if (fn >= 1 && fn <= 24) {
            outVk = static_cast<WORD>(VK_F1 + (fn - 1));
        } else {
            return false;
        }
    } else {
        return false;
    }

    UINT mapped = MapVirtualKeyW(outVk, MAPVK_VK_TO_VSC_EX);
    if ((mapped & 0xFF00) == 0xE000 || (mapped & 0xFF00) == 0xE100) {
        outExtended = true;
    }
    outScan = static_cast<WORD>(mapped & 0xFF);
    return outVk != 0;
}

inline bool ReadFileBytes(const std::wstring& path, std::string& outBytes, std::wstring& outErr) {
    HANDLE hFile = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
                               nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (hFile == INVALID_HANDLE_VALUE) {
        outErr = L"Could not open config file: " + path;
        return false;
    }
    LARGE_INTEGER size{};
    if (!GetFileSizeEx(hFile, &size) || size.QuadPart < 0 || size.QuadPart > 10 * 1024 * 1024) {
        CloseHandle(hFile);
        outErr = L"Config file is unreadable or too large.";
        return false;
    }
    outBytes.resize(static_cast<size_t>(size.QuadPart));
    DWORD read = 0;
    BOOL ok = TRUE;
    if (!outBytes.empty()) {
        ok = ReadFile(hFile, outBytes.data(), static_cast<DWORD>(outBytes.size()), &read, nullptr);
    }
    CloseHandle(hFile);
    if (!ok || read != outBytes.size()) {
        outErr = L"Failed to read config file completely.";
        return false;
    }
    return true;
}

inline bool LoadConfigFromString(const std::string& content, AppConfig& outCfg, std::wstring& outErr) {
    try {
        json::Value root = json::Parse(content);
        if (!root.IsObject()) {
            outErr = L"Root JSON value must be an object.";
            return false;
        }

        AppConfig cfg;

        if (const json::Value* s = root.Get("settings")) {
            if (s->IsObject()) {
                cfg.settings.onlyInMinecraft = s->GetBool("onlyInMinecraft", true);
                cfg.settings.suppressTriggerInMinecraft = s->GetBool("suppressTriggerInMinecraft", true);
                cfg.settings.debounceMs = std::clamp(s->GetInt("debounceMs", 30), 0, 500);
                cfg.settings.alwaysOnTop = s->GetBool("alwaysOnTop", true);

                if (const json::Value* wc = s->Get("windowClasses"); wc && wc->IsArray() && !wc->arrVal.empty()) {
                    cfg.settings.windowClasses.clear();
                    for (const auto& item : wc->arrVal) {
                        if (item.IsString() && !item.strVal.empty()) {
                            cfg.settings.windowClasses.push_back(Utf8ToWide(item.strVal));
                        }
                    }
                }
                if (const json::Value* pn = s->Get("processNames"); pn && pn->IsArray() && !pn->arrVal.empty()) {
                    cfg.settings.processNames.clear();
                    for (const auto& item : pn->arrVal) {
                        if (item.IsString() && !item.strVal.empty()) {
                            cfg.settings.processNames.push_back(ToLowerWide(Utf8ToWide(item.strVal)));
                        }
                    }
                }
            }
        }

        const json::Value* macrosVal = root.Get("macros");
        if (!macrosVal || !macrosVal->IsArray()) {
            outErr = L"Config must contain a \"macros\" array.";
            return false;
        }

        for (size_t i = 0; i < macrosVal->arrVal.size(); ++i) {
            const json::Value& m = macrosVal->arrVal[i];
            if (!m.IsObject()) {
                outErr = L"Macro entry #" + std::to_wstring(i + 1) + L" must be an object.";
                return false;
            }
            MacroProfile prof;
            prof.id = m.GetString("id", "macro_" + std::to_string(i + 1));
            prof.icon = m.GetString("icon", "");
            std::string nameUtf8 = m.GetString("name", prof.id);
            std::string subUtf8 = m.GetString("subtitle", "");
            prof.name = Utf8ToWide(nameUtf8);
            prof.subtitle = Utf8ToWide(subUtf8);

            const json::Value* stepsVal = m.Get("steps");
            if (!stepsVal || !stepsVal->IsArray()) {
                outErr = L"Macro \"" + prof.name + L"\" is missing a \"steps\" array.";
                return false;
            }

            for (size_t j = 0; j < stepsVal->arrVal.size(); ++j) {
                const json::Value& st = stepsVal->arrVal[j];
                if (!st.IsObject()) {
                    outErr = L"Step #" + std::to_wstring(j + 1) + L" in \"" + prof.name + L"\" must be an object.";
                    return false;
                }
                std::string act = ToLowerAscii(st.GetString("action", ""));
                MacroStep step;
                step.holdMs = std::max(0.0, st.GetDouble("holdMs", 10.0));
                step.delayAfterMs = std::max(0.0, st.GetDouble("delayAfterMs", 0.0));

                if (act == "wait" || act == "sleep") {
                    step.action = StepAction::Wait;
                    step.delayAfterMs = std::max(0.0, st.GetDouble("ms", step.delayAfterMs));
                } else if (act == "key_tap" || act == "key_down" || act == "key_up") {
                    std::string keyName = st.GetString("key", "");
                    MouseBtn asMouse = MouseBtn::None;
                    if (ResolveMouseButton(keyName, asMouse)) {
                        // Allow mouse hotbar binds like "forward" (XButton2) inside key_tap/key_down/key_up
                        step.mouseBtn = asMouse;
                        if (act == "key_tap") step.action = StepAction::MouseClick;
                        else if (act == "key_down") step.action = StepAction::MouseDown;
                        else step.action = StepAction::MouseUp;
                    } else if (ResolveVirtualKey(keyName, step.vk, step.scanCode, step.extended)) {
                        if (act == "key_tap") step.action = StepAction::KeyTap;
                        else if (act == "key_down") step.action = StepAction::KeyDown;
                        else step.action = StepAction::KeyUp;
                    } else {
                        outErr = L"Unknown key \"" + Utf8ToWide(keyName) + L"\" in macro \"" + prof.name + L"\".";
                        return false;
                    }
                } else if (act == "mouse_click" || act == "mouse_down" || act == "mouse_up") {
                    std::string btnName = st.GetString("button", st.GetString("key", ""));
                    if (!ResolveMouseButton(btnName, step.mouseBtn)) {
                        outErr = L"Unknown mouse button \"" + Utf8ToWide(btnName) + L"\" in macro \"" + prof.name + L"\".";
                        return false;
                    }
                    if (act == "mouse_click") step.action = StepAction::MouseClick;
                    else if (act == "mouse_down") step.action = StepAction::MouseDown;
                    else step.action = StepAction::MouseUp;
                } else {
                    outErr = L"Unknown action \"" + Utf8ToWide(act) + L"\" in macro \"" + prof.name + L"\".";
                    return false;
                }

                prof.steps.push_back(step);
            }

            cfg.macros.push_back(std::move(prof));
        }

        outCfg = std::move(cfg);
        return true;
    } catch (const std::exception& ex) {
        outErr = Utf8ToWide(ex.what());
        return false;
    }
}

inline bool LoadConfig(const std::wstring& path, AppConfig& outCfg, std::wstring& outErr) {
    std::string bytes;
    if (!ReadFileBytes(path, bytes, outErr)) return false;
    return LoadConfigFromString(bytes, outCfg, outErr);
}

} // namespace mc
