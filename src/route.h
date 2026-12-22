#pragma once

#include <QByteArray>
#include <QDateTime>
#include <QJsonObject>
#include <QList>
#include <QString>
#include <QtGlobal>

enum class TerrainKind {
    Flat,
    GentleClimb,
    Climb,
    HardClimb,
    SteepClimb,
    Descent,
    Unknown
};

struct RoutePoint {
    double latitude = 0.0;
    double longitude = 0.0;
    double elevationMeters = 0.0;
    double filteredElevationMeters = 0.0;
    double distanceMeters = 0.0;
    double gradePercent = 0.0;
    qint64 timestampSec = 0;
    int trackSegment = 0;
    bool hasElevation = false;
    bool elevationInterpolated = false;
    bool hasGrade = false;
    TerrainKind terrainKind = TerrainKind::Unknown;
    bool segmentBreak = false;
};

struct RouteSegment {
    int index = 0;
    TerrainKind kind = TerrainKind::Flat;
    double startDistanceMeters = 0.0;
    double endDistanceMeters = 0.0;
    double startElevationMeters = 0.0;
    double endElevationMeters = 0.0;
    double ascentMeters = 0.0;
    double descentMeters = 0.0;
    double averageGradePercent = 0.0;
    double maxGradePercent = 0.0;
    double minGradePercent = 0.0;

    double lengthMeters() const { return qMax(0.0, endDistanceMeters - startDistanceMeters); }
};

struct GpxRoute {
    qint64 id = 0;
    QString name;
    QString description;
    QString sourceFilename;
    QString sourceSha256;
    QByteArray originalGpx;
    QList<RoutePoint> points;
    QList<RouteSegment> segments;
    double distanceMeters = 0.0;
    double ascentMeters = 0.0;
    double descentMeters = 0.0;
    double minElevationMeters = 0.0;
    double maxElevationMeters = 0.0;
    int processingVersion = 1;
    int elevationQualityPercent = 0;
    bool hasElevation = false;

    bool isValid() const { return points.size() >= 2 && distanceMeters > 0.0; }
    QJsonObject toJson() const;
    static GpxRoute fromJson(const QJsonObject &object);
};

struct GpxRouteSummary {
    qint64 id = 0;
    QString name;
    QString description;
    QString sourceFilename;
    double distanceMeters = 0.0;
    double ascentMeters = 0.0;
    double descentMeters = 0.0;
    double minElevationMeters = 0.0;
    double maxElevationMeters = 0.0;
    int pointCount = 0;
    int climbCount = 0;
    int elevationQualityPercent = 0;
    qint64 importedAt = 0;
};

struct RoutePosition {
    double distanceMeters = 0.0;
    double latitude = 0.0;
    double longitude = 0.0;
    double elevationMeters = 0.0;
    double gradePercent = 0.0;
    int pointIndex = -1;
    int segmentIndex = -1;
    bool hasPosition = false;
    bool hasElevation = false;
    bool hasGrade = false;
    TerrainKind terrainKind = TerrainKind::Unknown;
};
