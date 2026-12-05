#pragma once

#include <windows.h>

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <string>

namespace mc::px {

// Shared hue-shifted master palette (shadows shift cool, highlights shift warm).
inline bool LookupPaletteColor(char token, COLORREF& outColor) {
    switch (token) {
        case '.': return false;
        case 'k': outColor = RGB(20, 18, 29); break;    // Obsidian outline shadow
        case 'd': outColor = RGB(45, 49, 66); break;    // Dark steel / heavy core shadow
        case 's': outColor = RGB(90, 100, 123); break;  // Mid iron / stone steel
        case 'l': outColor = RGB(151, 164, 190); break; // Lit iron edge
        case 'w': outColor = RGB(238, 243, 250); break; // Specular glint / white band
        case 'b': outColor = RGB(74, 43, 29); break;    // Wood shadow
        case 'o': outColor = RGB(138, 86, 49); break;   // Oak midtone
        case 'p': outColor = RGB(201, 148, 91); break;  // Oak top-left highlight
        case 'c': outColor = RGB(30, 92, 107); break;   // Diamond / Breeze dark
        case 't': outColor = RGB(56, 182, 200); break;  // Diamond / Breeze mid
        case 'a': outColor = RGB(154, 240, 245); break; // Diamond / Breeze highlight
        case 'r': outColor = RGB(122, 25, 34); break;   // Redstone / TNT shadow
        case 'e': outColor = RGB(217, 56, 58); break;   // Redstone / TNT mid
        case 'f': outColor = RGB(255, 133, 102); break; // Redstone / TNT warm highlight
        case 'v': outColor = RGB(38, 24, 61); break;    // Crying obsidian shadow
        case 'u': outColor = RGB(93, 53, 150); break;   // Crying obsidian mid
        case 'm': outColor = RGB(182, 120, 255); break; // Crying obsidian glow
        case 'g': outColor = RGB(143, 90, 18); break;   // Glowstone / Gold shadow
        case 'y': outColor = RGB(234, 179, 8); break;   // Glowstone / Gold mid
        case 'h': outColor = RGB(255, 240, 153); break; // Glowstone / Gold highlight
        case 'n': outColor = RGB(30, 107, 71); break;   // Emerald shadow
        case 'j': outColor = RGB(56, 201, 122); break;  // Emerald mid
        case 'z': outColor = RGB(168, 247, 199); break; // Emerald highlight
        default: return false;
    }
    return true;
}

enum class SpriteId {
    Off,
    Mace,
    Minecart,
    Axe,
    Anchor,
    Spear,
    Custom
};

using Sprite16 = const char* const[16];

// Heavy Core Mace: chunky steel head (top-left lit) on diagonal Breeze Rod shaft.
inline constexpr const char* kSpriteMace[16] = {
    "........klllllk.",
    ".......klwwwssdk",
    ".......klwkklsdk",
    ".......klwkklsdk",
    ".......klsllssdk",
    ".......kdssdddk.",
    "........kktaak..",
    ".......kcatck...",
    "......kcatck....",
    ".....kcatck.....",
    "....kcatck......",
    "...kcatck.......",
    "..kcatck........",
    ".kcatck.........",
    ".kcckk..........",
    "..kk............"
};

// TNT Minecart: TNT block seated in an iron minecart tub with twin wheels.
inline constexpr const char* kSpriteMinecart[16] = {
    "................",
    "....kffffffk....",
    "...kfefefefrk...",
    "...kfeeeeerrk...",
    "...kwwwwllllk...",
    "...kwkwkwkwlk...",
    ".klkeeeeeerrklk.",
    ".kllssssssssldk.",
    ".klsddddddddsdk.",
    ".klsddddddddsdk.",
    "..klsddddddsdk..",
    "..kkddddddddkk..",
    "...kkkkkkkkkk...",
    "...kdk....kdk...",
    "...kkk....kkk...",
    "................"
};

// Diamond / Cyan-Steel Axe: broad hooked blade with warm oak handle.
inline constexpr const char* kSpriteAxe[16] = {
    "................",
    ".......kaaaak...",
    "......kaatttck..",
    ".....kaatttttck.",
    "....kaatttppkck.",
    "....kattckpobck.",
    ".....kcckkpobk..",
    "......kk.kpobk..",
    "........kpobk...",
    ".......kpobk....",
    "......kpobk.....",
    ".....kpobk......",
    "....kpobk.......",
    "...kpobk........",
    "...kbbk.........",
    "....kk.........."
};

// Respawn Anchor: crying obsidian block with charged glowstone center well.
inline constexpr const char* kSpriteAnchor[16] = {
    "................",
    "..kmmmmuuuuuuk..",
    ".kmvuuuuuuuuvvk.",
    ".kmughhhhhygvvk.",
    ".kmughyyygygvvk.",
    ".kmugyggggygvvk.",
    ".kmuvvvvvvvvvvk.",
    ".kmumvuuuuuvvvk.",
    ".kmuuvvvvvvvvvk.",
    ".kvuuuvumuvvvvk.",
    ".kvvvuvvvuvvvvk.",
    ".kvvvvvvvvvvvvk.",
    ".kvuuvvvvvvvvvk.",
    "..kkkkkkkkkkkk..",
    "................",
    "................"
};

// Spear: sharp steel-cyan spearhead with iron collar on diagonal oak pole.
inline constexpr const char* kSpriteSpear[16] = {
    "................",
    "............kwk.",
    "..........kkwak.",
    ".........kwaatk.",
    "........kwattck.",
    "........kllcck..",
    ".......klsddk...",
    "......kpobkk....",
    ".....kpobk......",
    "....kpobk.......",
    "...kpobk........",
    "..kpobk.........",
    ".kpobk..........",
    ".kbbk...........",
    "..kk............",
    "................"
};

// Redstone Off Cross: bold barrier-style diagonal cross.
inline constexpr const char* kSpriteOff[16] = {
    "................",
    "................",
    "..kffk....kffk..",
    ".kfeefk..kfeefk.",
    ".kfeeefkkfeeerk.",
    "..kfeeeeeeeerk..",
    "...kfeeeeeerk...",
    "....kfeeeerk....",
    "....kfeeeerk....",
    "...kfeeeeeerk...",
    "..kfeeerkeeerk..",
    ".kfeerk..kfeerk.",
    ".kferk....kferk.",
    "..kkk......kkk..",
    "................",
    "................"
};

// Custom Macro: steel-framed emerald circuit block.
inline constexpr const char* kSpriteCustom[16] = {
    "................",
    "..kllllllllllk..",
    ".klssssssssssdk.",
    ".klsddddddddsdk.",
    ".klsdknzznkdsdk.",
    ".klsdnzjjzndsdk.",
    ".klsdnjzzjndsdk.",
    ".klsdnjjjjndsdk.",
    ".klsdnnjjnndsdk.",
    ".klsdknnnnkdsdk.",
    ".klsddddddddsdk.",
    ".klddddddddddkk.",
    "..kkkkkkkkkkkk..",
    "................",
    "................",
    "................"
};

inline const char* const* GetSpriteData(SpriteId id) {
    switch (id) {
        case SpriteId::Off:      return kSpriteOff;
        case SpriteId::Mace:     return kSpriteMace;
        case SpriteId::Minecart: return kSpriteMinecart;
        case SpriteId::Axe:      return kSpriteAxe;
        case SpriteId::Anchor:   return kSpriteAnchor;
        case SpriteId::Spear:    return kSpriteSpear;
        case SpriteId::Custom:   return kSpriteCustom;
    }
    return kSpriteCustom;
}

inline SpriteId ResolveSpriteId(const std::string& iconName, const std::string& macroId) {
    auto lower = [](std::string s) {
        for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        return s;
    };
    std::string key = lower(!iconName.empty() ? iconName : macroId);
    if (key.find("off") != std::string::npos) return SpriteId::Off;
    if (key.find("spear") != std::string::npos) return SpriteId::Spear;
    if (key.find("mace") != std::string::npos || key.find("slam") != std::string::npos) return SpriteId::Mace;
    if (key.find("cart") != std::string::npos || key.find("tnt") != std::string::npos) return SpriteId::Minecart;
    if (key.find("anchor") != std::string::npos) return SpriteId::Anchor;
    if (key.find("axe") != std::string::npos || key.find("stun") != std::string::npos) return SpriteId::Axe;
    return SpriteId::Custom;
}

// Renders a 16x16 sprite at an exact integer pixel scale with zero anti-aliasing.
inline void DrawSprite16(HDC hdc, SpriteId id, int x, int y, int pixelScale) {
    const int scale = std::max(1, pixelScale);
    const char* const* rows = GetSpriteData(id);

    for (int r = 0; r < 16; ++r) {
        const char* row = rows[r];
        for (int c = 0; c < 16; ++c) {
            COLORREF col = 0;
            if (!LookupPaletteColor(row[c], col)) continue;
            RECT px{x + c * scale, y + r * scale, x + (c + 1) * scale, y + (r + 1) * scale};
            HBRUSH br = CreateSolidBrush(col);
            FillRect(hdc, &px, br);
            DeleteObject(br);
        }
    }
}

// Draws a crisp Minecraft-style 3D pixel-beveled rectangle (top-left lit, bottom-right shaded).
inline void DrawPixelBevel(HDC hdc,
                           const RECT& r,
                           int bevelPx,
                           COLORREF fill,
                           COLORREF topLeft,
                           COLORREF bottomRight,
                           COLORREF outerOutline) {
    const int b = std::max(1, bevelPx);

    // Outer obsidian outline
    HBRUSH outBr = CreateSolidBrush(outerOutline);
    FillRect(hdc, &r, outBr);
    DeleteObject(outBr);

    RECT inner{r.left + 1, r.top + 1, r.right - 1, r.bottom - 1};
    if (inner.right <= inner.left || inner.bottom <= inner.top) return;

    HBRUSH fillBr = CreateSolidBrush(fill);
    FillRect(hdc, &inner, fillBr);
    DeleteObject(fillBr);

    // Top and left highlight bevel
    HBRUSH hiBr = CreateSolidBrush(topLeft);
    RECT topStrip{inner.left, inner.top, inner.right, std::min(inner.bottom, inner.top + b)};
    RECT leftStrip{inner.left, inner.top, std::min(inner.right, inner.left + b), inner.bottom};
    FillRect(hdc, &topStrip, hiBr);
    FillRect(hdc, &leftStrip, hiBr);
    DeleteObject(hiBr);

    // Bottom and right shadow bevel (overlaps corners cleanly for crisp 45-deg block step)
    HBRUSH shBr = CreateSolidBrush(bottomRight);
    RECT botStrip{inner.left, std::max(inner.top, inner.bottom - b), inner.right, inner.bottom};
    RECT rightStrip{std::max(inner.left, inner.right - b), inner.top + b, inner.right, inner.bottom};
    FillRect(hdc, &botStrip, shBr);
    FillRect(hdc, &rightStrip, shBr);
    DeleteObject(shBr);
}

// Draws a crisp hollow pixel rectangle (used for high-contrast keyboard focus and armed rings).
inline void DrawPixelFrame(HDC hdc, const RECT& r, int thickness, COLORREF color) {
    const int t = std::max(1, thickness);
    HBRUSH br = CreateSolidBrush(color);
    RECT top{r.left, r.top, r.right, r.top + t};
    RECT bot{r.left, r.bottom - t, r.right, r.bottom};
    RECT left{r.left, r.top, r.left + t, r.bottom};
    RECT right{r.right - t, r.top, r.right, r.bottom};
    FillRect(hdc, &top, br);
    FillRect(hdc, &bot, br);
    FillRect(hdc, &left, br);
    FillRect(hdc, &right, br);
    DeleteObject(br);
}

// 5x7 integer bitmap glyph rows (MSB = leftmost pixel) for the Minecraft header wordmark.
inline const uint8_t* LookupGlyph5x7(char ch) {
    static constexpr uint8_t kSpace[7] = {0, 0, 0, 0, 0, 0, 0};
    static constexpr uint8_t kA[7] = {0x0E, 0x11, 0x11, 0x1F, 0x11, 0x11, 0x11};
    static constexpr uint8_t kC[7] = {0x0E, 0x11, 0x10, 0x10, 0x10, 0x11, 0x0E};
    static constexpr uint8_t kM[7] = {0x11, 0x1B, 0x15, 0x15, 0x11, 0x11, 0x11};
    static constexpr uint8_t kO[7] = {0x0E, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0E};
    static constexpr uint8_t kR[7] = {0x1E, 0x11, 0x11, 0x1E, 0x14, 0x12, 0x11};
    static constexpr uint8_t k0[7] = {0x0E, 0x11, 0x13, 0x15, 0x19, 0x11, 0x0E};

    switch (std::toupper(static_cast<unsigned char>(ch))) {
        case 'A': return kA;
        case 'C': return kC;
        case 'M': return kM;
        case 'O': return kO;
        case 'R': return kR;
        case '0': return k0;
        default:  return kSpace;
    }
}

// Renders integer-scaled bitmap pixel text with a 1-unit Minecraft drop shadow.
inline void DrawPixelText(HDC hdc, const char* text, int x, int y, int pixelScale, COLORREF fg, COLORREF shadow) {
    const int scale = std::max(1, pixelScale);
    HBRUSH shBr = CreateSolidBrush(shadow);
    HBRUSH fgBr = CreateSolidBrush(fg);

    int cursorX = x;
    for (const char* p = text; *p; ++p) {
        if (*p == ' ') {
            cursorX += 4 * scale;
            continue;
        }
        const uint8_t* rows = LookupGlyph5x7(*p);
        for (int r = 0; r < 7; ++r) {
            for (int c = 0; c < 5; ++c) {
                if ((rows[r] & (1u << (4 - c))) == 0) continue;
                RECT sr{cursorX + (c + 1) * scale, y + (r + 1) * scale,
                        cursorX + (c + 2) * scale, y + (r + 2) * scale};
                FillRect(hdc, &sr, shBr);
                RECT fr{cursorX + c * scale, y + r * scale,
                        cursorX + (c + 1) * scale, y + (r + 1) * scale};
                FillRect(hdc, &fr, fgBr);
            }
        }
        cursorX += 6 * scale;
    }

    DeleteObject(shBr);
    DeleteObject(fgBr);
}

} // namespace mc::px
