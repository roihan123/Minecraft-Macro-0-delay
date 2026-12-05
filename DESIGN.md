# Design Direction

## Design Read
Compact second-monitor desktop macro controller for Minecraft Java PvP players, in a deepslate-and-obsidian Minecraft inventory style with hand-crafted 16x16 pixel-art sprites.

- **Dial:** `ENERGY 2 / RHYTHM 2 / MOTION 1`
- **Focal point:** Armed macro row inside the loadout list, echoed in the top recessed status deck.
- **Identity motif:** Integer-scaled 16x16 pixel item slots with 90-degree top-left lit stone bevels and a 5x7 bitmap header wordmark.
- **Deliberate accent:** Emerald (`#4CE08A` / `#18382C`) reserved for the active armed loadout and live Minecraft focus indicator. Redstone (`#F25F5C` / `#4A1C22`) is reserved for OFF/disarmed and config errors. Gold (`#FACC15`) marks keyboard focus.

## Rationale (R-31)
- **Color:** Deepslate neutral surfaces (`#262932`, `#343946`, `#1B1E26`) keep peripheral glare low on a second monitor while emerald marks the single armed macro clearly.
- **Layout:** Four distinct zones (obsidian header, recessed armed deck with inline disarm, loadout inventory rows, recessed utility tray) separate status, selection, and tuning instead of stacking identical cards.
- **Typography:** 5x7 integer pixel bitmap for the header wordmark; `Segoe UI` for scannable preset titles; `Consolas` for tabular keybind sequences and millisecond offsets.
- **Sprites:** Seven 16x16 pixel-art icons (Mace, TNT Minecart, Axe, Respawn Anchor, Spear, Redstone Cross, Custom Circuit) share one 24-color hue-shifted palette, use selective top-left outlines without pillow shading, and render strictly at integer scale (`2x` / `3x` / `4x`) with zero anti-aliasing.
- **Motion:** Hover and pressed bevel states plus a single 160 ms trigger flash when Mouse Back fires. No idle loops or pulsing dots.

## Verified WCAG AA Contrast Pairs
Measured with `contrast-check.py` (WCAG 2.x luminance formula):

| Element | Foreground | Background | Ratio | Status |
| :--- | :---: | :---: | :---: | :---: |
| Primary text on deepslate | `#F4F6FA` | `#262932` | 13.43:1 | Pass |
| Primary text on stone slot | `#F4F6FA` | `#343946` | 10.67:1 | Pass |
| Secondary text on stone slot | `#CBD3E3` | `#343946` | 7.67:1 | Pass |
| Armed subtitle on emerald fill | `#B7F7D2` | `#18382C` | 10.51:1 | Pass |
| ARMED tag text on emerald fill | `#0B1F16` | `#4CE08A` | 10.10:1 | Pass |
| MC LIVE text on status block | `#8AF5B4` | `#173328` | 10.26:1 | Pass |
| OFF / Error text on redstone fill | `#FFE0E0` | `#4A1C22` | 11.48:1 | Pass |
| Gold focus ring on stone slot | `#FACC15` | `#343946` | 7.54:1 | Pass |
| Stone top bevel on deepslate (non-text) | `#7E88A1` | `#262932` | 4.10:1 | Pass (3:1+) |
