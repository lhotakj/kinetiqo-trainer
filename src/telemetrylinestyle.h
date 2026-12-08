#pragma once

#include <QString>

// Reusable presentation preferences for an optional telemetry trace.
// The same value object can be used for HR, HRV, or other chart series.
struct TelemetryLineStyle {
    bool enabled = false;
    QString color = QStringLiteral("#f5c451");
    QString style = QStringLiteral("dotted");
    QString size = QStringLiteral("thin");
};
