# Kinetiqo Trainer — immersive desktop layout standard

## Purpose

This document defines the shared visual language for the Kinetiqo Trainer
fullscreen desktop experience. The Device setup screen is the reference
implementation for the ambient background, screen-height-relative sizing,
large iconography and safe-zone composition. The workout library uses the
same treatment as the application landing page.

## Shared visual foundation

- Use the existing `AmbientDialog` renderer for the slowly morphing,
  ultra-dark ambient colour background. Do not add a separate background
  animation or replace it with a static gradient.
- Place content on translucent dark surfaces:
  `rgba(16, 16, 16, 195)`, a subtle white border
  (`rgba(255, 255, 255, 38)`) and generous rounded corners.
- Use the existing white icon assets embedded under `:/icons/`.
- Use high-contrast white primary text and subdued cool-grey supporting text.
- Keep the interface calm and glanceable; avoid dense controls and small
  desktop-default typography.

## Screen composition

Use three horizontal zones, based on the active screen height:

| Zone | Approx. height | Intended content |
|---|---:|---|
| Header | 20% | Brand/page title and primary navigation |
| Main content | 60% | Primary task, list, cards or live information |
| Footer | 20% | Secondary actions and contextual status |

The zones are safe areas, not rigid clipping boundaries. Content may use more
space when necessary, but must remain visually balanced and must not collide
with the header or footer controls.

### Home / workout library

- **Header left:** Kinetiqo logo, large application title and short subtitle.
- **Header right:** profile and Device setup icon buttons. The quit action is
  intentionally not placed beside routine navigation actions.
- **Live metrics:** HR, power and cadence remain visible on the home screen.
  HR colour follows the configured heart-rate zones.
- **Main content:** a large, readable workout list with clear workout name,
  duration and interval count. Double-clicking a row continues to open it.
- **Footer left:** concise library status (empty state or workout count).
- **Footer right:** icon-first Refresh, Import ZWO and Open selected workout
  actions. Each action has a tooltip and a large hit target.

The home page is a child page in the main stacked widget. It reuses
`AmbientDialog` as a widget surface; it must not become a separate modal or
top-level window.

### Exit confirmation

- Use a fullscreen ambient surface, not a compact desktop modal.
- Center a translucent panel with a concise question and supporting message.
- Provide two large, explicit actions: **Quit** and **Keep training**.
- Keep training and Escape dismiss the confirmation. Only the explicit Quit
  action terminates the application.

### Other screens

Device setup, profile and device pickers should continue to use the established
`FullscreenAmbientPage` structure and the sizing constants in
`.agents/skills/kinetiqo-ui-sizing/SKILL.md`. Workout execution may retain its
task-specific telemetry layout, but navigation, icon treatment, typography and
surface styling should remain consistent with this document.

## Responsive sizing and interaction

- Derive major typography and icon dimensions from the active screen height,
  following the UI sizing skill.
- Maintain large click/touch targets; icon-only actions must have tooltips.
- Keep primary task content centered and readable at typical fullscreen
  resolutions. Avoid fixed widths that cause clipping on smaller displays.
- Preserve keyboard and existing mouse interactions, including workout
  double-click, selection and the explicit open action.
- Do not remove live sensor readouts, refresh/import behavior, profile access,
  Device setup access or existing workout-library status messages.

## Implementation checklist for future changes

1. Reuse the ambient background and existing icon resources.
2. Respect header, content and footer safe zones.
3. Use translucent surfaces with adequate text contrast.
4. Keep primary content glanceable and typography screen-appropriate.
5. Give every icon action a tooltip and a meaningful hit target.
6. Preserve existing functionality and keyboard dismissal behavior.
7. Verify fullscreen startup and test the relevant workflows on Windows and
   Linux before merging.

The CI workflow must pass its Linux x64, Linux ARM64 and Windows x64 compile/startup checks for changes to this standard or its implementation.
