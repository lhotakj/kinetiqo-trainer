---
name: kinetiqo-ui-sizing
description: >-
  Screen-height-relative UI sizing and layout constants for Kinetiqo Trainer
  fullscreen Qt views. Use whenever designing, building, or updating fullscreen
  screens, headers, icon buttons, regular list text, or device lists in
  kinetiqo-trainer.
---

# Kinetiqo Trainer UI Sizing & Layout Constants

All sizes below are expressed relative to the active screen height
(`screenHeight` in pixels, from `QScreen::geometry().height()`).

## Typography & Icon Constants

| Element | Constant | Formula |
|---|---|---|
| Page header font size | `7%` of screen height | `qRound(screenHeight * 0.07)` px |
| Page header icon size | `7%` of screen height | `qRound(screenHeight * 0.07)` px |
| Action / navigation button icon size | `7%` of screen height | `qRound(screenHeight * 0.07)` px |
| Centered scanning/empty-state text | `7%` of screen height | `qRound(screenHeight * 0.07)` px |
| Regular text font size (device names / card titles) | `5%` of screen height | `qRound(screenHeight * 0.05)` px |

## Shared Fullscreen Layout Skeleton

Use the same consistent chrome across both overview screens (`Device setup`)
and detail/picker screens (`Heart rate`, `Cadence`, `Power meter`, `Trainer`):

- **Background:** `AmbientDialog` (`#000000` base with slow, ultra-dark, Bayer-dithered multi-color ambient clouds) and `rgba(16, 16, 16, 195)` translucent boxes (`border: 1px solid rgba(255, 255, 255, 38)`).
- **Icons:** White icons from `design/white/` embedded in `resources.qrc` under `:/icons/` (`set(CMAKE_AUTORCC ON)` in `CMakeLists.txt`).
- **Top 20% safe zone:**
  - Top-left: `7%` category/cog icon + `7%` bold white page title.
  - Top-right: **only** the `7%` leave/back icon (`:/icons/left-arrow.png`). No refresh icon in the header.
- **Middle 60% centered zone:**
  - Always keep **20% top** and **20% bottom** free.
  - Center the primary content horizontally (`~72%` of screen width) and vertically within the `60%` middle band.
  - Item boxes/cards use **20% rounded corners** (`qRound(boxHeight * 0.20)`).
  - Lists show vertical scrollbars when item count reaches **10** (or exceeds the `60%` band).
- **Bottom 20% safe zone:**
  - Keep clear below the centered content; place optional secondary bottom-right `7%` icon buttons (such as `:/icons/reload.png` rescan on picker pages or `:/icons/ant.png` key config on Device setup) in the bottom-right corner.
