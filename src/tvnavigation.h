#pragma once

class QWidget;

// Installs Tab navigation plus geometry-based D-pad navigation for every
// visible control of the root window and all of its child windows (fullscreen
// pages, dialogs, overlays). A shared cyan focus ring is drawn around the
// focused control only while the user navigates with a keyboard or remote.
//
// Optional widget properties:
//   tvPage (bool)                 fullscreen page; initial focus uses reading order
//   tvContentZone (QObject*)      zone of a tvPage that receives initial focus
//   tvInitialFocus (QObject*)     explicit initial focus for a window
//   tvFocusRadius (int)           corner radius of the focus ring
//   tvSuppressFocusStyle (bool)   widget paints its own focus indication
//   tvDirectionalControl (bool)   widget owns all arrow keys
//   tvFocusableControl (bool)     custom widget that should be focusable
void installTvNavigation(QWidget *root);

// True when running on an Android TV / Google TV device (leanback UI mode).
bool isAndroidTelevision();
