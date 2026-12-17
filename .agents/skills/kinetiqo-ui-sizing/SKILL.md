---
name: kinetiqo-ui-sizing
description: >-
  MANDATORY default UI design guideline for Kinetiqo Trainer. Always read and
  follow this skill before designing, building, or updating any screen, widget,
  dialog, typography, font, icon, button, layout, or UI behavior in
  kinetiqo-trainer.
---

# Kinetiqo Trainer — Unified UI & Design Guideline

This is the single authoritative design specification for Kinetiqo Trainer. All
screens, widgets, dialogs, fonts, icons, and interactions must conform to it.

## 1. Typography & Bundled Font

- **Primary Font:** **Inter** (bundled in `fonts/Inter-Regular.ttf`,
  `Inter-Medium.ttf`, `Inter-SemiBold.ttf`, `Inter-Bold.ttf`,
  `Inter-ExtraBold.ttf` under `:/fonts/` and loaded at startup via
  `QFontDatabase` in `src/main.cpp`). Never default to `Arial` or generic
  `Sans Serif`.
- All sizes below are expressed relative to the active screen height
  (`screenHeight` in pixels, from `QScreen::geometry().height()`):

| Element | Constant | Formula |
|---|---|---|
| Page header font size | `7%` of screen height | `qRound(screenHeight * 0.07)` px |
| Page header icon size | `7%` of screen height | `qRound(screenHeight * 0.07)` px |
| Action / navigation button icon size | `7%` of screen height | `qRound(screenHeight * 0.07)` px |
| Centered scanning / empty-state text | `7%` of screen height | `qRound(screenHeight * 0.07)` px |
| Regular text font size (cards / list titles) | `5%` of screen height | `qRound(screenHeight * 0.05)` px |

## 2. Shared Visual Language & Safe Zones

- **Window:** The application runs fullscreen; pages fill the central widget or
  use `FullscreenAmbientPage` (`Qt::Window | Qt::FramelessWindowHint`). Never
  hide fullscreen behind compact desktop modal dialogs.
- **Background:** Reuse `AmbientDialog` (`#000000` base with slow, ultra-dark,
  Bayer-dithered multi-color ambient clouds). Never replace it with a static
  gradient or competing background animation.
  Apply the shared `1.15` cloud RGB intensity multiplier on all ambient pages;
  retain the black base, drift speed and hue-cycle timing.
- **Surfaces:** `rgba(16, 16, 16, 195)` translucent cards with
  `border: 1px solid rgba(255, 255, 255, 38)` and `20%` rounded corners
  (`qRound(boxHeight * 0.20)`). Content must stay legible across every phase of
  the ambient animation.
- **Three-Zone Skeleton (`FullscreenAmbientPage`):**
  - **Top 20% safe zone:** `7%` icon + bold white title on the left; `7%`
    primary actions and `:/icons/left-arrow.png` Back button on the far right.
  - **Middle 60% centered zone:** Primary task content centered horizontally
    (`~80%` of screen width, with default left/right outer margins tightened by
    `30%` to `29px` across screens) and vertically. Lists show vertical
    scrollbars when item count reaches `10` or exceeds the middle band.
  - **Bottom 20% safe zone:** Secondary actions aligned bottom-right and concise
    contextual status on the bottom-left.

## 3. Icons & `button_*` Behavior

- **Icons:** White icon assets from `design/white/` embedded in `resources.qrc`
  under `:/icons/` (`set(CMAKE_AUTORCC ON)` in `CMakeLists.txt`). Do not
  substitute Unicode glyphs when a matching resource exists.
- **`button_*` Prefix Convention:**
  - Icons whose filename starts with `button_` (`:/icons/button_*.png`) are
    dedicated circular button icons.
  - Render `button_*` buttons with a **transparent background** (no rectangular
    or circular CSS hover backdrop) and apply a white **on-hover glow**
    (`QGraphicsDropShadowEffect`) via `ButtonGlowController`.
  - **Non-stateful `button_*` buttons** (e.g., `button_settings.png`,
    `button_question.png`, `button_user.png`, `button_quit.png`,
    `button_upload.png`, `button_reload.png`, `button_play.png`) stay white at
    rest and show **only** the white mouse-hover glow.
  - **Stateful `button_*` buttons** (e.g., `button_bluetooth.png` and
    `button_ant.png` in Device setup) display a persistent **green glow**
    (`#69ff94`) when active/connected, render white with the white on-hover
    glow when inactive/disabled, and render dimmed grey (`#5a5a5a`) without
    glow when unsupported.
- Keep non-prefixed icons (`settings.png`, `bluetooth.png`, `ant.png`, `heart.png`,
  `power.png`, `cadence.png`, `speed.png`, `trainer.png`, `time.png`,
  `activity.png`, etc.) for headers, metric cards, list rows, and status
  indicators.
- Every icon-only action must have a descriptive tooltip and a large hit target.
- Clicking any enabled button, clickable icon action, or interactive row plays
  the embedded click sound (`:/sounds/click.wav`, converted from
  `sounds/click.m4a`).

## 4. Screen Specifications

### 4.1 Home / Libraries
- **Header left:** Kinetiqo logo, application title, and the live
  connected-device status strip: pulsing colored heart + live `bpm`, glowing
  power + live `W`, glowing cadence + live `rpm`, and glowing trainer icon when
  connected (each icon appears grayed out when disconnected).
- **Header right (right to left):** Quit (`:/icons/button_quit.png`, also
  triggered by `Esc` on the home screen — opens the blurred semi-transparent
  confirmation overlay `"Are you sure to exit the application?"` with
  `:/icons/ok.png` and `:/icons/cancel.png`), Setup
  (`:/icons/button_settings.png`), Device setup
  (`:/icons/button_device_setup.png`), Integrations
  (`:/icons/button_integration.png`), and User profile (`:/icons/button_user.png`).
  Do not render Workouts / Activities header navigation buttons.
- **Home content:** Two centered, side-by-side rounded translucent cards using
  `design/kinetiqo-trainer-workout-icon.png` and
  `design/kinetiqo-trainer-results-icon.png` as aspect-preserving, clipped,
  semi-transparent background artwork. Titles **Workouts** / **Activities** sit
  top-right at the regular `5%` size; local library counts sit bottom-right at
  `13%` of screen height, like connected sensor values. Scale down to fit compact
  cards. Keep the text side darkened for contrast. Focus starts on Workouts;
  both cards are single StrongFocus buttons with the shared rounded cyan ring.
- **Library navigation:** Each card opens its respective existing library.
  Retain the shared header, hide Quit (Home only), and add
  `:/icons/left-arrow.png` at the far right.
  Back / Esc / Android Back returns Home and restores the originating card's
  focus. Home Esc / Back opens exit confirmation. Counts refresh with existing
  import, deletion and recording refreshes, including empty libraries.
- **Workout library content:** Pure transparent, borderless, headerless workout list
  directly over the ambient background with comfortable padding around the table
  and vertical spacing between rows (no outer box, no section title, no sensor
  hint, no persistent selected-row highlight, and zero borders/lines between
  cells). Hovering a row highlights the entire row without changing font size.
  Each row includes workout name, duration, interval count, an optional
  `:/icons/activity.png` result button when a recorded activity exists (opens
  the recorded summary + `.fit` export), a `:/icons/button_play.png` button
  (opens Activity ready/idle), and a trailing `:/icons/delete.png` button (opens
  blurred confirmation `"Are you sure to delete this workout plan?"` with
  `:/icons/ok.png` / `:/icons/cancel.png`). Clicking a row (or pressing Enter)
  opens **Workout detail**. Vertical scrolling activates automatically when
  needed.
- **Footer right:** `:/icons/button_upload.png` (upload `.fit` or `.zwo`
  training plans, Workouts only) and `:/icons/button_question.png` (Help & FIT
  guide, Home and both libraries). Counts belong on Home cards, not the library
  footer. No bottom window status bar.

### 4.2 Workout Detail
- **Layout sizing:** Expanded horizontally (`30%` tighter left/right margins and
  gaps) with `20%` reduced top/bottom safe-zone and card padding so the intervals
  and workout profile chart use maximum screen area.
- **Top bar:** `:/icons/trainer.png` + `"Workout"` on the left;
  `:/icons/left-arrow.png` (Back) only on the top-right.
- **Two-column middle layout:**
  - **Left (~30%):** Translucent card with `"Intervals"` title and scrollable
    zone-colored interval pills (label/watts + duration).
  - **Right (~70%):** Translucent card with click-to-edit workout title (switches
    to a bordered editable textbox; `Enter` or focus-out saves immediately, `Esc`
    restores the original title without closing the screen), computed **IF**
    (Intensity Factor), **TSS** (Training Stress Score), and **Duration**
    (`:/icons/time.png`), full zone-colored `WorkoutProfileWidget` (bars +
    sloped ramps + dashed FTP line), optional description (no `"Designed by"`
    line, no heart/copy/Schedule controls), and an `FTP` `-` / `+` control.
- **Bottom bar:** Status hint on the left; `:/icons/button_reload.png`
  (recalculate plan for current FTP, save, and refresh) and
  `:/icons/button_play.png` (Start workout — placed **only on the bottom**) on
  the bottom-right.

### 4.3 Start Activity / Workout Execution
- **Top bar:** `:/icons/trainer.png` + bold workout title and elapsed/total
  duration on the left; `:/icons/button_settings.png` (Device setup) and
  `:/icons/left-arrow.png` (Back) on the top-right. Never show a `READY`
  lozenge. Sensors must stay connected across all screen transitions and when
  opening Device setup.
- **Live telemetry row:** Six always-visible borderless translucent cards
  (`Speed`, `Cadence`, `Power`, `Heart rate`, `Energy`, `Distance`) plus a
  seventh `HRV` card that appears only after valid RR-interval data arrives.
  Use the matching icons (`speed.png`, `cadence.png`, `power.png`, pulsing
  `heart.png`, `flame.png`, `distance.png`, and `hrv.png`). The first four
  cards show current, `AVG`, and `MAX` values; MAX is the highest raw recorded
  sample, not a smoothed value. If data smoothing is enabled, name the power
  card `Power (Ns)` (for example `Power (3s)`); do not show a separate
  smoothing badge. Energy (`kcal`) and Distance (`km`) show totals only. The
  HRV card uses a light-red accent and displays current RMSSD in ms plus
  `AVG` and `MAX` when valid RR intervals are received. Cards are slightly
  taller to accommodate the additional rows.
- **Two-column body:**
  - **Left (~30%):** Scrollable structured interval list — completed segments
    marked with green checkmarks (`:/icons/ok.png`), ongoing segment with a
    glowing border and live countdown, and upcoming segments with durations.
  - **Right (~70%):** Large expected target intensity (`TARGET W` + `% FTP` /
    cadence cue), live `Interval AVG xxxx W` for the active interval, and a
    second-by-second shortening progress bar. The countdown visibly blinks
    during the final five seconds of timed intervals. The full-workout
    `ActivityChartWidget` shows planned zone bars, time-based moving gray
    vertical playhead, thick white live power trace, red dotted HR trace, and
    the HRV RMSSD trace when HRV is enabled in Setup and RR data is available.
- **Initial focus and first-start countdown:** Entering Activity opens
  ready/idle (never auto-starts) with keyboard/remote focus on the Start button.
  Space or Enter activates it. Clicking/activating Start the first time triggers
  the `30%` semi-transparent dark backdrop over a `30%` blurred HUD with large
  shadowless centered `3`, `2`, `1` numbers at `40%` of screen height and
  `10%` transparency (`90%` opacity), synchronized with embedded audio tones
  (`:/sounds/countdown_3.wav`, `countdown_2.wav`, `countdown_1.wav`, and
  `countdown_go.wav`) before starting the timer.
- **Keyboard & exit confirmation:** `Esc` on any secondary or activity screen
  behaves identically to its Back button. Clicking Back (or pressing `Esc`) on
  an active workout automatically pauses it and opens the blurred confirmation
  overlay asking `"Are you sure to exit current workout?"` with
  `:/icons/ok.png` (exit to home) and `:/icons/cancel.png` (dismiss overlay and
  resume). `Space` toggles Pause/Resume while in an active or paused ride.
- **Bottom bar:** `:/icons/button_play.png` (glows green while active),
  `:/icons/button_pause.png` (glows amber while paused), and
  `:/icons/button_stop.png` aligned bottom-right with normalized uniform circle
  sizes and no distance/kJ footer text. Stopping finishes and saves the 1 Hz
  activity record into SQLite (`activities` table) per Garmin FIT fields and
  returns to the main screen. When the plan ends naturally, the activity is
  saved, the centered `FINISH` banner shows for 3 seconds (Esc / Back skips
  it), then the engine stops and the Activity result page opens.

### 4.4 Device Setup, Sensor Picker, Adapters, User Profile & Help
- **Training Help:** Show the application version as small, muted Inter `v…`
  text immediately left of the bottom-right OK action. Match the splash's
  `1.26%` screen-height size (minimum `10px`) and `rgba(210,218,230,150)` color.
- **Device setup:** 2x2 role cards (`Heart rate`, `Cadence`, `Power meter`,
  `Trainer`) with live values and pulsing HR icon; bottom-right
  `button_bluetooth.png`, `button_ant.png`, `button_settings.png` (Adapters),
  and `button_question.png` (Connectivity help).
- **User profile:** Rider card (Name, narrowed `FTP`/`Height`/`Weight`/`Maximum HR`,
  default Max HR `180`) + 6-row HR Zones card (widened percentages, defaults
  `50, 60, 70, 80, 90, 100`), auto-saving edits, with `button_reload.png` in
  the bottom-right to reset HR zones to defaults.

## 5. Verification Checklist
- Bundle and verify **Inter** font across all labels, cards, charts, and tables.
- Preserve responsive sizing, tooltips, keyboard navigation, and safe zones.
- Verify Linux x64, Linux ARM64, and Windows x64 compilation cleanly.

## 6. Mandatory Accessibility & Navigation Contract

This section applies to every existing page and every new page, dialog, overlay,
card, row and control. Accessibility is a design requirement, not a later
polish task. A page is not complete until its controls work with Tab /
Shift+Tab, directional keys and the platform's Select/OK action wherever those
input methods are available.

### 6.1 Focus and tab order

- Every interactive control MUST be reachable with Tab and Shift+Tab. This
  includes icon-only buttons, buttons inside cards, text fields, combo boxes,
  spin boxes, sliders, tabs, switches, legal links, refresh/rescan controls and
  actions inside scrollable lists.
- Never leave an interactive control at NoFocus. Use StrongFocus; if a control
  is intentionally not tab-stoppable, document the reason and provide an
  equivalent accessible action.
- Set an explicit, predictable tab order for composite pages. Follow visual
  reading order: top Back / page actions, main content from top-left to
  bottom-right, then bottom actions from left to right. Avoid focus jumps to
  unrelated pages or hidden stacked-widget children.
- A focused control MUST have an unmistakable visible focus indicator. Do not
  rely on a subtle color change alone. The shared rounded cyan focus ring
  (`#65d8ff`) drawn by the `src/tvnavigation.cpp` overlay is the standard for
  buttons, cards, switches, text fields and dropdowns. Do not add `:focus`
  stylesheet borders; set `tvFocusRadius` if the ring radius must differ from
  the stylesheet radius. Native square focus rectangles are suppressed.
- The ring is shown only in keyboard/remote mode: after Tab / arrows on a
  desktop, and from startup on Android TV or Android devices without a
  touchscreen. Mouse or touch input hides it.
- Every page and dialog MUST have a default focused control when shown.
  Full-screen pages start on the first content control (not Back); use the
  window property `tvInitialFocus` for an explicit start control (for example
  the Heart rate card in Device setup).
- Scroll containers that hold controls MUST NOT be focus stops; focus goes to
  the controls inside.
- Scroll the nearest scroll area to keep the focused control fully visible.
- Provide accessible names/descriptions and tooltips for icon-only controls.
  Labels must describe the action, not only the icon.

### 6.2 Directional keys and activation

- Left / Right / Up / Down MUST either move focus spatially or perform the
  control's in-control action. Editors, sliders, tab bars, item views and
  custom directional controls keep their arrows while they can act, and hand
  off to spatial navigation at their edges so a remote can never be trapped.
- A closed combo box uses arrows only to move focus (never to change the value
  by accident); Select / OK opens the option list. The open list itself must
  be navigable and selectable with the same keys. Spin boxes use Left / Right
  to change the value and Up / Down to move focus.
- Select / OK and Enter activate focused buttons and rows. Space toggles
  switches and checkboxes and activates ordinary buttons. Do not make users
  rely on mouse clicks.
- A switch MUST be keyboard focusable, have a visible on/off state, respond to
  Space and Select / OK, and expose its state through its accessible name or
  description. Use the shared blue accent for the switch artwork. Do not add a
  state glow to an "on" switch: it would blend into the cyan focus ring.
- Tab bars are navigated per tab: the focus ring surrounds only the selected
  tab, Left / Right change the tab, Down enters the page and Up from the page
  returns to the tab bar.
- Text inputs retain normal editing behavior. Select / OK requests the
  Android soft keyboard; moving onto a field with the remote must not open it.
  Arrows move the cursor and leave the field at the text edges.
- List rows and device rows must support directional movement between items.
  Connect/disconnect actions must be separately focusable and clearly labelled.
  Refresh/rescan must be reachable by Tab as well as by mouse.
- For tables, keep a consistent row/column navigation model and focus actual
  action buttons in action cells.

### 6.3 Page and dialog structure

- Every secondary page MUST have a top Back button, reachable by Tab and
  directional navigation, and Esc / Android Back must invoke the same action.
- Important page actions belong in the bottom action bar and must be reachable
  by Tab. Do not hide essential actions behind hover-only behavior.
- Result/summary pages must expose their upload, export, retry and close/back
  actions through keyboard focus.
- Dialogs with one acknowledgement action (for example Terms or Help) must
  make that action focusable and default. Set initial focus to it after the
  dialog is shown.
- Confirmation dialogs must initially focus the safe dismissal action (Cancel,
  Back or No), never the destructive confirmation.
- In-window overlays (confirmation prompts, banners, consoles) MUST set the
  widget property `tvModal=true` so arrow/Tab navigation stays inside them
  while they are visible and focus returns to the opener afterwards.
- Do not let hidden pages, hidden tabs or off-screen stacked-widget children
  enter the tab sequence.

### 6.4 Form consistency and affordances

- Related text fields, combo boxes and buttons in the same form row should use
  a shared height constant and consistent vertical alignment.
- Every combo box must visibly look like a dropdown: retain a real down-arrow
  indicator. Do not hide its arrow or use an empty pseudo-element.
- Palette, browse, refresh, rescan, upload and other icon actions must have
  visible affordances, accessible labels and the same focus treatment as text
  buttons.
- A focused primary action (especially Start / Play) needs adequate spacing and
  a large enough hit target so the focus ring and action are easy to identify
  from TV viewing distance.
- Do not place a status badge or telemetry-only indicator on a configuration
  page if it describes live activity state. Put it on the active workout card
  instead.

### 6.5 Shared-page review checklist

Before marking any UI change complete, review all affected pages and check:

1. Tab / Shift+Tab reaches every interactive control in a logical order.
2. All four arrows behave correctly, including when a combo popup is open.
3. Space toggles every switch; Select / OK and Enter activate buttons.
4. Focus is clearly visible and does not disappear after editing a text field.
5. Back works from the top button, Esc and Android TV Back.
6. Bottom actions and legal/help acknowledgement actions are reachable.
7. Scroll areas follow focus; list rows can connect/disconnect and refresh.
8. Controls have accessible names/tooltips and consistent sizes.
9. Windows, Linux x64, Linux ARM64 and Android builds are considered. Shared
   Qt code must remain platform-neutral; Android-specific soft-keyboard behavior
   must be guarded by the Android platform check.
10. Validate with an actual keyboard and TV remote. A successful compile alone
    does not prove navigation works.


## 7. Library tables and single-stop device rows

- A device row is a visual container, not an additional focus target. Keep the
  row container at `Qt::NoFocus`; expose only its connect/disconnect button
  as a Tab stop. This prevents a phantom intermediate stop between devices.
- Library tables must not display a focus border around the entire table.
  Highlight the active row with the shared cyan accent and focus the actual
  action button when navigating into an action cell.
- Tab / Shift+Tab inside Workouts and Activities must traverse actual action
  buttons in row order (view, available workout/result actions, provider
  upload, download, delete), skipping empty or disabled cells. Leaving the last
  action must continue to the next page control.
- Arrow navigation may move through row data cells, but entering an action cell
  must transfer focus to its button. Activity provider buttons must be
  keyboard reachable just like workout actions.
- All focused controls, including dropdowns, text fields and icon buttons,
  use the same cyan `#65d8ff` focus border. Page-specific white/yellow focus
  borders must not override it.
- Setup text fields and dropdowns keep their rounded corners while focused and
  use a cyan `#65d8ff` border. Integration action buttons such as Test
  Connection and Disconnect must remain reachable by Tab / Shift+Tab on the
  connected account page.
- Normalize transparent icon margins before scaling so the visible glyph has
  a consistent size across rounded icon buttons. Keep icon-button focus
  outlines rounded.
- On the Activity screen, keep Play / Pause / Stop grouped at the bottom-right;
  status text must not push the controls away from that edge.
