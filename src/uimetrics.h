#pragma once

#include <QtGlobal>

// Match the library navigation and footer actions on every fullscreen page.
inline int fullscreenActionIconSize(int screenHeight)
{
    return qMax(24, qRound(qMax(480, screenHeight) * 0.07));
}
