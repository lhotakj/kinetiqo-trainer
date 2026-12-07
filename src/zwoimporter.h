#pragma once
#include "workoutrepository.h"
#include <QString>
class ZwoImporter {
public:
    static bool readFile(const QString &path, Workout *workout, QString *error = nullptr);
};
