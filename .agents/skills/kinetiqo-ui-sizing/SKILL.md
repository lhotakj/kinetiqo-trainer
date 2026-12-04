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
| Regular text font size (e.g. device list items) | `5%` of screen height | `qRound(screenHeight * 0.05)` px |

## Box & List Layout Rules

- **Background:** Pure black (`#000000`) for fullscreen modal setup/picker views.
- **Icons:** Use white icons from `design/white/` embedded in `resources.qrc` under `:/icons/` (remember `set(CMAKE_AUTORCC ON)` in `CMakeLists.txt`).
- **List item boxes:** Rounded rectangle with `20%` corner radius (`qRound(boxHeight * 0.20)`), sized vertically to comfortably fit `regularTextPx` (5% text) and horizontally spacious enough to avoid truncation.
- **Centered list & safe zones:**
  - Always keep **20% of screen height free at the top** and **20% of screen height free at the bottom**.
  - Center the list vertically and horizontally within the remaining **60%** middle band.
  - Display vertical scrollbars when item count reaches **10** (or when items exceed the 60% middle band height).
- **Top-right navigation:** Leave/back icon (`:/icons/left-arrow.png`) at `7%` of screen height with no extra clutter icons.
- **Bottom-right rescan:** Rescan button (`:/icons/reload.png`) at `7%` of screen height inside the bottom safe zone.
