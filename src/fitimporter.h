#pragma once
#include "workout.h"
#include <QString>

class FitImporter {
public:
    static bool readFile(const QString &path, int ftpWatts, Workout *workout, QString *error = nullptr);
};
