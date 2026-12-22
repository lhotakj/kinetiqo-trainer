#pragma once

#include "route.h"

#include <QString>

class GpxImporter {
public:
    static constexpr qint64 MaximumFileBytes = 50LL * 1024LL * 1024LL;
    static constexpr int MaximumTrackPoints = 1000000;

    static bool readFile(const QString &path, GpxRoute *route, QString *error = nullptr);
    static bool parseData(const QByteArray &data, const QString &fallbackName,
                          GpxRoute *route, QString *error = nullptr);
};
