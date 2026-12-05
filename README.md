# Minecraft Macro (0 Delay)

Native C++20 Win32 macro switcher for Minecraft Java Edition (tested against Prism Launcher / 1.21.11). Built for a second monitor with a non-activating Minecraft pixel-art UI, edge-triggered Mouse Back execution, and sub-millisecond waitable-timer scheduling.

<img src="assets/preview.png" alt="Minecraft Macro Switcher window showing 16x16 pixel-art item icons with Stun Slam armed" width="340" height="566">

> Note: Most public multiplayer PvP servers ban combat macros in their rules. Use this only in singleplayer, private worlds with friends, or servers that explicitly allow macros.

## Fact Check: Is This Really "0 Delay"?

Short answer: **trigger overhead is near 0 ms (0.019 ms average wakeup), and timer error is 0.000 ms, but no reliable Minecraft Java combo runs in 0 ms wall-clock time.**

Minecraft Java processes input on a 20 TPS client tick loop (1 game tick = 50 ms). Inside `Minecraft#handleKeybinds()`, hotbar slot keys execute before attack and use clicks on the same tick. Sending an Axe hit and a Mace slot switch 0 ms apart collapses both into the same tick, so Minecraft switches to the Mace before firing the first click and drops the Axe hit.

What PvP players call a "0-tick" or "1-tick" stun slam means **zero extra wasted ticks between actions**:

1. Axe slot (`4`) + Left Click land together on Tick `N` (`6 ms` hold + `2 ms` gap).
2. A `52 ms` spacing (`10 ms` click hold + `42 ms` delay) crosses exactly one tick boundary.
3. Mace slot (`2`) + Left Click execute on Tick `N+1`.
4. After Tick `N+1` finishes, the macro switches to Wind Charge (`x`) without clicking.

Where the delay actually drops to near zero is on the Windows side: eliminating interpreter startup, garbage-collection pauses, and the default 15.6 ms Windows `Sleep()` clock rounding.

## Measured Timing Comparison

All measurements below come directly from `MinecraftMacro.exe --self-test` on Windows (x64, `QueryPerformanceCounter`, 5 runs per timer target, 50 runs for worker wakeup).

### HighResSleeper vs Default Win32 `Sleep()`

| Target Delay | This Tool (`CreateWaitableTimerExW` + QPC spin) | Standard Win32 `Sleep()` | Why It Matters in Minecraft |
| :---: | :---: | :---: | :--- |
| `6 ms` | `6.000 ms` avg (max err `0.000 ms`) | `9.429 ms` avg (max err `+4.315 ms`) | Keeps slot + click paired in the same tick |
| `10 ms` | `10.000 ms` avg (max err `0.000 ms`) | `20.873 ms` avg (max err `+11.531 ms`) | Prevents click holds from stretching across ticks |
| `42 ms` | `42.000 ms` avg (max err `0.000 ms`) | `51.084 ms` avg (max err `+13.418 ms`) | Keeps 1-tick gap tight instead of drifting to 70+ ms |
| `50 ms` | `50.000 ms` avg (max err `0.000 ms`) | `59.067 ms` avg (max err `+11.263 ms`) | Matches 1 exact Minecraft game tick |

- **Hook-to-worker wakeup latency (50 trials):** `0.019 ms` average (`18.7 us`), `0.561 ms` max (`560.6 us`).

### Architecture Comparison Across Macro Tools

| Approach | Input API | Timer Behavior | Runtime Overhead | 2nd-Monitor Switcher UI |
| :--- | :--- | :--- | :--- | :--- |
| **This app (C++20 Win32)** | `SendInput` (hardware scan codes) | High-res waitable timer + QPC spin (`0.000 ms` measured error) | Compiled native binary, no GC, dedicated worker thread | Built-in `WS_EX_NOACTIVATE` pixel-art panel |
| **AutoHotkey v2** | `SendInput` | Default `Sleep` rounds to ~15.6 ms unless wrapped with `DllCall` waitable timers | Script interpreter overhead | Native GUI possible via script |
| **Python (`pynput` / `ctypes`)** | `SendInput` | `time.sleep` subject to OS tick granularity and GIL/GC jitter | Interpreter + GC pauses | Requires Tkinter/Qt bundle |

*(AutoHotkey v2 and Python columns describe architectural behavior, not local benchmarks, because only the C++ Win32 binary and native `Sleep()` were benchmarked on this machine.)*

## Features

- **Strict run-once Mouse Back trigger (`XButton1`):** Holding Back fires once and never loops. Clicking again while a combo is running is ignored, and a 30 ms debounce guards against worn mouse switches.
- **Scoped to Minecraft Java:** Intercepts `XButton1` only when a `GLFW30` / `LWJGL` window owned by `javaw.exe` or `java.exe` has focus. Outside Minecraft (or when disarmed), Mouse Back works normally in browsers and other apps.
- **2nd-monitor non-activating panel:** Uses `WS_EX_NOACTIVATE | WS_EX_TOPMOST` and `MA_NOACTIVATE`, so clicking a loadout or dragging the header never steals focus from Minecraft or opens the pause screen.
- **16x16 pixel-art item icons:** Hand-crafted Mace, TNT Minecart, Axe, Respawn Anchor, Spear, Redstone Cross, and Custom Circuit sprites rendered at strict integer pixel scales (`2x` / `3x` / `4x`).
- **Live config & tick tuning:** Edit `macros.json` and click **Reload** without restarting or recompiling. Use **Tick Offset** (`-2`, `0`, `+2`) on the panel to shift inter-tick spacing in game.
- **Keyboard accessible:** Focus the window with `Alt+Tab` and use `Tab`, `Shift+Tab`, arrow keys, `Enter`/`Space`, `1` to `9` (arm preset), or `0`/`Escape` (disarm).

## Included Presets (`macros.json`)

Default hotbar layout: `1`, `2`, `3`, `4`, `5`, `x`, `c`, `r`, `forward` (`XButton2` / Mouse5).

| # | Preset | Sequence |
| :---: | :--- | :--- |
| 1 | **Stun Slam (1-Tick)** | `4` (Axe) > Left Click > `2` (Mace) > Left Click > `x` (Wind Charge, switch only) |
| 2 | **Cart (Rail + TNT)** | `r` (Rail) > Right Click > `c` (TNT Minecart) > Right Click > `1` |
| 3 | **Stun (Axe 2x)** | `4` (Axe) > Left Click > Left Click > `1` |
| 4 | **Anchor Pop** | `c` (Anchor) > Right Click > `r` (Glowstone) > Right Click > `5` (Totem) > Right Click |
| 5 | **Spear Stun Slam** | `4` (Axe) > Left Click > `c` (Spear) > Left Click > `x` (Wind Charge, switch only) |

## Quick Start

1. Download `MinecraftMacro.exe` and `macros.json` from [Releases](../../releases) (or compile locally with `build.bat`).
2. Keep `macros.json` in the same folder as `MinecraftMacro.exe`.
3. Run `MinecraftMacro.exe`. On first launch it opens on your second monitor and saves its position when dragged.
4. Click a loadout to arm it, then press **Mouse Back** in Minecraft.

## Adding or Editing Macros

Click **Edit JSON** on the panel, edit `macros.json`, save, and click **Reload**. New entries automatically appear as clickable rows.

```json
{
  "id": "custom_combo",
  "icon": "custom",
  "name": "Custom Combo",
  "subtitle": "Forward > RMB > 1",
  "steps": [
    { "action": "key_tap", "key": "forward", "holdMs": 6, "delayAfterMs": 2 },
    { "action": "mouse_click", "button": "right", "holdMs": 10, "delayAfterMs": 42 },
    { "action": "key_tap", "key": "1", "holdMs": 8, "delayAfterMs": 0 }
  ]
}
```

- **Supported `icon` values:** `mace`, `cart`, `axe`, `anchor`, `spear`, `custom`.
- **Supported actions:** `key_tap`, `key_down`, `key_up`, `mouse_click`, `mouse_down`, `mouse_up`, `wait` (`"ms"`).
- **Supported keys:** `0` to `9`, `a` to `z`, `f1` to `f24`, `space`, `shift`, `ctrl`, `alt`, `tab`, `esc`, `enter`, and mouse hotbar keys (`forward`, `back`, `left`, `right`, `middle`).

## Building from Source

Requires MinGW-W64 `g++` (C++20, tested with GCC 13.2.0 UCRT x64):

```bat
build.bat
```

Run the non-destructive self-test suite and local timer benchmark:

```bat
MinecraftMacro.exe --self-test report.txt
type report.txt
```

## Project Layout

```text
├── assets/preview.png   # Lossless capture of the Win32 pixel-art switcher
├── src/
│   ├── main.cpp         # Entrypoint, single-instance guard, self-test, preview capture
│   ├── config.hpp       # Config loader and hardware scan-code resolver
│   ├── input_engine.hpp # WH_MOUSE_LL hook, run-once latch, SendInput, HighResSleeper
│   ├── json.hpp         # Self-contained UTF-8 JSON parser (BOM safe)
│   ├── pixel_art.hpp    # 16x16 pixel-art item sprites, 5x7 bitmap font, stone bevels
│   └── ui.hpp           # Non-activating 2nd-monitor Win32 switcher window
├── macros.json          # Editable preset definitions
├── DESIGN.md            # Visual system tokens and verified WCAG AA contrast table
└── build.bat            # Static MinGW-W64 build script
```
