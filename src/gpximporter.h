#pragma once

#include "route.h"

#include <QList>
#include <QString>

struct GpxTrackInfo {
    int index = 0;
    QString name;
    bool isRoute = false;
    int pointCount = 0;
};

class GpxImporter {
public:
    static constexpr qint64 MaximumFileBytes = 50LL * 1024LL * 1024LL;
    static constexpr int MaximumTrackPoints = 1000000;

    static QList<GpxTrackInfo> inspectTracks(const QByteArray &data, QString *error = nullptr);
    static bool readFile(const QString &path, GpxRoute *route, QString *error = nullptr);
    static bool parseData(const QByteArray &data, const QString &fallbackName,
                          GpxRoute *route, QString *error = nullptr);
    static bool parseData(const QByteArray &data, const QString &fallbackName,
                          int selectedTrackIndex, GpxRoute *route, QString *error = nullptr);
};
