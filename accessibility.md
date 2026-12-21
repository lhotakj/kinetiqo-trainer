# TV and keyboard accessibility

Kinetiqo Trainer uses the same Qt Widgets interface on desktop, Android phones and
Android TV. A shared navigation event filter adds remote-control and keyboard
navigation without replacing the native editing and selection behavior of Qt
widgets. The mouse remains supported.

## Remote-control basics

| Remote / keyboard | Behavior |
| --- | --- |
| Up / Down / Left / Right | Move focus to the nearest visible control in that direction. Text fields, spin boxes, sliders, tab bars, lists and custom directional controls keep their in-control arrow behavior and hand off to spatial navigation at their edges (see below). |
| OK / Enter / Android Select | Activate the focused button, open a dropdown list, or show the on-screen keyboard for a text field. |
| Space | Activate buttons and toggle switches. |
| Tab / Shift+Tab | Move through the normal Qt tab order. |
| Esc / Back / Android Back | Return from the current page or dismiss the current dialog. The main library asks for exit confirmation; an active workout shows its leave-workout confirmation. |

### Focus ring and input mode

The focused control gets one rounded cyan (`#65d8ff`) ring drawn by a shared
overlay (`src/tvnavigation.cpp`), so buttons, switches, cards, dropdowns and
text fields all look the same regardless of their own stylesheet. Pages do not
add `:focus` stylesheet borders. Native square focus rectangles are
suppressed so a control never shows two competing frames.

The ring is shown only in keyboard/remote mode:

- Desktop starts in mouse mode. The first Tab / Shift+Tab or arrow key only
  reveals the ring on the current control (arrows inside a text field act
  immediately); later keys move focus.
- Android TV, and Android devices without a touchscreen, start in keyboard
  mode, so the ring is visible from the first screen.
- A mouse click or touch hides the ring until the next navigation key.

Focus is not the same as selection: a table can keep a selected row while
focus moves to an action button.

### Initial focus

Every page and dialog receives a focused control when it is shown:

- Full-screen pages start on the first control of their content area in
  reading order (top-left first), not on the shared Back button. A page with
  no content controls starts on its bottom action bar, then on Back.
- A page can name its start control explicitly; Device setup starts on the
  Heart rate card.
- Dialogs start on a safe dismissal action (see below).

### Arrow keys inside controls

- **Text fields:** Left / Right move the cursor; at the start or end of the text
  (without a selection) they move focus to the neighbouring control.
  Up / Down always leave a single-line field. Multi-line editors move focus
  when the cursor is already on the first / last line. Moving onto a text field
  with the remote does not open the Android keyboard; press OK / Select to type.
- **Dropdowns (closed):** all arrows move focus; they never change the value by
  accident. Press OK to open the list, choose with Up / Down and confirm with
  OK.
- **Spin boxes:** Left / Right decrease / increase the value; Up / Down move
  focus.
- **Sliders:** arrows along the control change it; arrows across it move focus.
- **Tab bars:** focus and the ring sit on the selected tab. Left / Right select
  the neighbouring tab and leave the bar at either end; Down enters the
  selected page and Up from the top of a page returns to the tabs.
- **Scroll containers** (for example the Integrations columns) are never a
  focus stop when they contain controls: focus goes directly to the buttons,
  switches and fields inside and the container scrolls to keep them visible.
  A container with only text is focusable and scrolls with Up / Down until its
  edge.

## Pages and dialogs

- Full-screen pages share a Back button in the upper-right corner. It can be
  reached with the directional keys and is also activated by Esc.
- Dialogs initially focus a safe dismissal action when one is available:
  Cancel, Back or No. This prevents a destructive Yes/Confirm action from being
  the default selection. Other dialogs start at the upper-left interactive
  control.
- Confirmation overlays use the Cancel/No icon as their initial focus. Move to
  the green confirmation icon to proceed.
- In-window overlays are modal for navigation: while a confirmation overlay
  (delete workout/activity, quit application, leave workout), the workout
  countdown/FINISH banner or the debug console is visible, arrows, Tab and
  Shift+Tab move only between that overlay's controls (Tab wraps around), and
  keys pressed while focus is behind it pull focus back into it. When the
  overlay closes, focus returns to the control that opened it when that
  control still exists. Pages implement this by setting the widget property
  `tvModal=true` on the overlay. Separate dialog windows (messages, legal
  terms, fullscreen pages) are already confined by window.
- Esc dismisses a modal editor or follows the page's Back action. In the main
  library it opens the exit confirmation, and in an active workout it opens
  the workout leave confirmation.
- The workout screen retains its dedicated pause, resume and stop controls.

## Workouts and activities lists

The first column in both lists is an eye button that opens the selected
workout or activity. It is also a direct alternative to opening a row by
pressing OK.

1. Focus the list. Remote navigation selects the first row's eye action
   immediately, so OK works without an extra setup step. Use Up / Down to
   move the selected row.
2. Use Left / Right to move through that row's columns. Action cells receive
   actual button focus, with the same controls as the on-screen icons.
3. Press OK to activate the focused cell action. On a name, duration or date
   cell, OK opens the detail/result page. On an action cell it activates that
   action (for example view, start, upload, download or delete).
4. At the first or last row, Up / Down can move focus out of the list to the
   surrounding page controls. Use the opposite direction to return to the
   list.

The list uses single-row selection and a visible selected-row background.
Actions remain available through their icon buttons; the eye column is the
consistent, explicit view action.

## Device setup

The Heart rate, Cadence, Power meter and Trainer cards are focusable buttons
with the shared cyan focus ring. The Heart rate card is focused when the page
opens. Use the directional keys to choose a card and press OK to open its device list.
In a discovered-device list, each row can be focused and activated with OK;
the connect/disconnect icon at the right is also independently focusable.
Bluetooth, ANT+, adapter, help, rescan and cancel-connection controls are
keyboard/remote accessible.

A connected device shows its live measurement and status. The heart icon uses
the dedicated `design/white/heart.png` artwork and pulses in time with a
two-second rolling average of the received heart-rate samples. The HRV icon
(`design/white/hrv.png`) is static because it represents the HRV data stream,
not a heartbeat animation.

## Setup controls

- The Power, HR and HRV tabs are individual focus stops: the focus ring
  surrounds only the selected tab, Left / Right select the previous / next tab
  (and leave the tab bar at either end), Down enters the selected tab's first
  control (its Display / Show switch) and Up from the top of a tab page returns
  to the tabs. The heart icon in the Setup tab is intentionally static.
- Display switches and Audio coach use the same left/right switch component as the
  Integrations page. Focus the switch and press OK or Space to toggle it. Audio coach
  is configured here and stored in the application SQLite settings table.
- Voice coaching has its own switch, language and voice dropdowns, status,
  and Preview voice control under Audio Controls in Setup. Voice choices depend on installed
  voices; gender is shown only when supplied by the speech engine. Preview is
  disabled during a running workout.
- Dropdowns show a down-arrow and cap their visible popup list to avoid filling
  the screen on TVs with many installed voices. Focus a dropdown and press
  OK / Enter to open its choices; Up / Down highlight an item with a cyan border,
  OK / Select confirms it, and Back / Esc closes the list without leaving the page.
  Arrows on a closed dropdown move focus.
- The selected data-smoothing interval is shown in the live Activity Power card
  title (for example `Power (3s)`), not as a separate badge.
- Setup text fields and dropdowns retain rounded corners and use the cyan focus
  frame. Switch artwork is white in both positions, without a state or hover
  glow, so the cyan focus ring stays distinguishable.
- The chart color field is editable as a hexadecimal value (for example
  `#65D8FF`). The palette button on its right opens the visual picker.
- In the color picker, the saturation/brightness square accepts directional
  input: Left / Right changes saturation and Up / Down changes brightness.
  Normal steps are 5%; hold Shift for 15% steps. The hue strip accepts all
  four directions; normal steps are 2% and Shift steps are 6%. The preset
  swatches, hex field, Cancel and Confirm buttons can also be reached with
  Tab / Shift+Tab. The palette is larger to make remote navigation easier.

## Text editing on TV and Android

Text inputs keep Qt's native editor behavior. Focus a text field and press
OK / Select to request Android's on-screen keyboard, or use the connected
keyboard / remote text-entry facility where available. The navigation layer
does not consume normal text, selection, clipboard shortcuts or
editor-specific keys; arrow keys move the cursor until they reach the edge of
the text and then move to the next control, so a remote can always leave a
field.
Use Enter to commit fields that expose an Enter action; moving focus away
commits inline title edits. Esc cancels an inline title edit before leaving its
page.

The same applies to line edits, multi-line text editors, numeric spin boxes and
editable combo boxes. A control that edits text should remain a real Qt editor
rather than being replaced with a custom label-only interaction.

## Guidance for future UI pages and controls

The navigation filter is installed once on the main window and observes its
child widgets, including controls created later in modal pages. To keep new
pages accessible:

1. Prefer native Qt controls: `QPushButton`, `QCheckBox`, `QComboBox`,
   `QLineEdit`, `QTextEdit`, `QPlainTextEdit`, spin boxes, sliders,
   `QTabBar` and item views. They receive directional focus automatically.
2. Do not set interactive controls to `Qt::NoFocus` unless there is a strong
   reason. The shared filter promotes buttons and item views to
   `Qt::StrongFocus`, but explicit focus policy is clearer for new controls.
3. Give icon-only buttons a useful `toolTip`. Dialogs use button text and
   tooltips to identify safe Cancel / Back / No actions and to make controls
   understandable without a mouse.
4. Keep text entry native. Do not intercept arrow keys, Enter, Escape or
   platform input-method events in a way that prevents text editing.
5. Item views and tables retain their own arrow-key behavior. For a table,
   make rows selectable and keep each row action in a real focusable
   button/cell widget. Do not add `:focus` borders in stylesheets; the shared
   ring is the only focus indicator.
6. For a custom control that must consume arrow keys internally (such as the
   color field), set `tvDirectionalControl=true`, use
   `Qt::StrongFocus`, and implement `keyPressEvent()` for all four arrows.
   The navigation filter will leave those arrows to the control. Set
   `tvSuppressFocusStyle=true` if the control draws its own focus state.
7. For a custom row or composite control that should receive focus but should
   use spatial navigation to move onward, set `tvFocusableControl=true` and
   `Qt::StrongFocus`. Handle OK / Enter explicitly (for example with a
   widget-scoped `QShortcut`).
8. Full-screen pages set `tvPage`, `tvContentZone` and `tvBottomZone`
   (handled by `FullscreenAmbientPage`). Use the window property
   `tvInitialFocus` to choose a specific start control, and `tvFocusRadius`
   when the ring radius should differ from the control's stylesheet radius.
9. Make controls large enough for a TV viewing distance, provide clear
   selected/focused states, and keep the tab order logical. Test both a mouse
   and a real TV remote; geometry-based navigation depends on the final layout.
   `tests/test_tvnavigation.cpp` covers initial focus, leaving text fields,
   card grids, scroll containers and ring visibility offscreen.

The navigation layer is shared across Windows, Linux and Android. Platform
specific input-method and Bluetooth behavior still needs validation on real
Android TV hardware.


## Consistent accessibility requirements for every page

The repository skill at .agents/skills/kinetiqo-ui-sizing/SKILL.md is the
mandatory implementation standard for all pages and new controls. In short:

- All interactive controls are reachable through Tab / Shift+Tab and have a
  visible focus ring in keyboard/remote mode.
- Arrow keys move focus spatially or perform the control's in-control action,
  and always leave text fields at their edges. Combo boxes keep their visible
  down-arrow; OK opens the list and arrows on a closed combo move focus.
- Space toggles switches and checkboxes. Select/OK and Enter activate buttons.
- Every secondary page has a focusable Back action; important actions are
  available in the bottom bar.
- Text fields, dropdowns and related buttons share consistent dimensions.
- Icon-only actions expose descriptive accessible names and tooltips.
- Scrollable lists follow focus; connect/disconnect and refresh actions are
  independently reachable.
- Single-action Terms and Help dialogs focus their default OK / Check action.
- Shared Qt changes are reviewed for Windows, Linux x64, Linux ARM64 and
  Android; Android-only input-method behavior stays platform-guarded.


## Library tables and shared focus appearance

- Workouts and Activities use a row-level cyan highlight rather than a focus
  border around the entire table.
- Tab / Shift+Tab traverses the actual action buttons in each row. Empty and
  disabled actions are skipped; Activity provider upload buttons are included.
- Arrow keys move through row cells and focus the real action button when an
  action cell is entered.
- Device list rows are visual containers only. The connect/disconnect button
  is the row's single Tab stop, avoiding an extra invisible-looking focus stop.
- The shared focus ring is cyan (`#65d8ff`) for buttons, cards, switches,
  dropdowns and text fields. Icon assets are normalized for consistent visible size in rounded
  buttons.
- On the Activity page, focus initially lands on Start; Space / Enter activates
  it. Play / Pause / Stop remain grouped at the bottom-right.
- Speed, Cadence, Power and Heart rate cards show current, AVG and raw MAX
  readings. The HRV card appears when RR data arrives, uses `hrv.png` and shows
  current RMSSD, AVG and MAX in ms. The HRV chart trace uses RMSSD when enabled
  in Setup and RR data is available.
- The active interval displays its average power beside the target, and its
  countdown blinks for the final five seconds of timed intervals.
- Integration Test Connection and Disconnect actions are focusable by
  Tab / Shift+Tab on the connected account page.
