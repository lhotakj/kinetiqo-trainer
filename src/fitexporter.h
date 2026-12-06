#pragma once
#include "workout.h"
#include <QString>

class FitExporter {
public:
    static bool writeFile(const RecordedActivity &activity, const QString &path, QString *error = nullptr);
};
