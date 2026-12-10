#pragma once

class QWidget;

// Installs native Tab navigation plus geometry-based D-pad navigation for
// visible controls. Mouse interaction and normal editor/widget key handling
// remain native Qt behavior.
void installTvNavigation(QWidget *root);
