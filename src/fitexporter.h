#pragma once
#include "workout.h"
#include <QByteArray>
#include <QString>

class FitExporter {
public:
    static QByteArray encodeActivity(const RecordedActivity &activity, QString *error = nullptr);
    static bool writeFile(const RecordedActivity &activity, const QString &path, QString *error = nullptr);
};
