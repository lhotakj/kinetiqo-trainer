# UI Page Design Guidelines

When creating or updating fullscreen pages using `FullscreenAmbientPage`:

1. **Consistent Corner Anchors**:
   - The top-right **Back** button (`m_topZone`) and bottom-right action/help icon buttons (`m_bottomZone`) MUST remain anchored at the standard screen-edge margins (`qMax(18, qRound(42 * 0.70))` horizontal, `24px` top/bottom) across every page.
   - `FullscreenAmbientPage::applyCompactDetailSpacing(...)` may adjust `m_middleLayout` horizontal margins and safe-zone heights, but must **never** alter `m_topZone` or `m_bottomZone` edge margins so that the Back button and bottom-right Help/action icons align identically on all pages (including `Setup`, `Integrations`, and detail views).

2. **Bottom-Right Icon Buttons**:
   - Use `makeFullscreenIconButton(iconPath, m.buttonIconSize, tooltip, page.bottomZone())` for bottom-bar icon actions so sizing, circular focus rings, and `ButtonGlowController` hover/state glows match the rest of the application.
   - Place status labels on the left with stretch `1` (`bottomBar()->addLayout(statusCol, 1)` or `bottomBar()->addStretch(1)`), followed by the right-aligned icon buttons.

3. **Green Glow & State-Tinted Icon Buttons**:
   - **"Green glow"** (as used on the active Bluetooth / ANT+ icons in Device Setup) means tinting the icon with `#69ff94` via `tintedIconPixmap(iconPath, QSize(iconSize, iconSize), QColor("#69ff94"))` and applying `ButtonGlowController::setStateGlow(QColor(105, 255, 148, 235), 28)`.
   - Similarly, error state uses `#ff647c` tint + `setStateGlow(QColor(255, 100, 124, 220), 24)`, and unconfigured/unsupported state uses `#5a5a5a` tint + `clearStateGlow()`.
   - **Important:** Keep `btn->setEnabled(true)` on state-tinted icon buttons even when non-interactive; calling `setEnabled(false)` causes Qt's `QIcon::Disabled` palette filter to wash out the `#69ff94` / `#ff647c` tint. Instead, indicate non-clickable state via `btn->setCursor(Qt::ArrowCursor)`, `glowCtrl->setHoverGlowEnabled(false)`, and ignoring clicks in the `clicked` handler.
