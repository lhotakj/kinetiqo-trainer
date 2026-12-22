#include "route.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonValue>

namespace {
QString terrainName(TerrainKind kind)
{
    switch (kind) {
    case TerrainKind::Flat: return QStringLiteral("flat");
    case TerrainKind::GentleClimb: return QStringLiteral("gentle-climb");
    case TerrainKind::Climb: return QStringLiteral("climb");
    case TerrainKind::HardClimb: return QStringLiteral("hard-climb");
    case TerrainKind::SteepClimb: return QStringLiteral("steep-climb");
    case TerrainKind::Descent: return QStringLiteral("descent");
    case TerrainKind::Unknown: return QStringLiteral("unknown");
    }
    return QStringLiteral("unknown");
}

TerrainKind terrainFromName(const QString &name)
{
    if (name == QLatin1String("gentle-climb")) return TerrainKind::GentleClimb;
    if (name == QLatin1String("climb")) return TerrainKind::Climb;
    if (name == QLatin1String("hard-climb")) return TerrainKind::HardClimb;
    if (name == QLatin1String("steep-climb")) return TerrainKind::SteepClimb;
    if (name == QLatin1String("descent")) return TerrainKind::Descent;
    if (name == QLatin1String("unknown")) return TerrainKind::Unknown;
    return TerrainKind::Flat;
}
}

QJsonObject GpxRoute::toJson() const
{
    QJsonArray pointArray;
    for (const RoutePoint &point : points) {
        pointArray.append(QJsonObject{
            {QStringLiteral("lat"), point.latitude},
            {QStringLiteral("lon"), point.longitude},
            {QStringLiteral("ele"), point.elevationMeters},
            {QStringLiteral("filteredEle"), point.filteredElevationMeters},
            {QStringLiteral("distance"), point.distanceMeters},
            {QStringLiteral("grade"), point.gradePercent},
            {QStringLiteral("time"), static_cast<double>(point.timestampSec)},
            {QStringLiteral("trackSegment"), point.trackSegment},
            {QStringLiteral("hasElevation"), point.hasElevation},
            {QStringLiteral("interpolated"), point.elevationInterpolated},
            {QStringLiteral("hasGrade"), point.hasGrade},
            {QStringLiteral("terrainKind"), terrainName(point.terrainKind)},
            {QStringLiteral("break"), point.segmentBreak}
        });
    }

    QJsonArray segmentArray;
    for (const RouteSegment &segment : segments) {
        segmentArray.append(QJsonObject{
            {QStringLiteral("index"), segment.index},
            {QStringLiteral("kind"), terrainName(segment.kind)},
            {QStringLiteral("start"), segment.startDistanceMeters},
            {QStringLiteral("end"), segment.endDistanceMeters},
            {QStringLiteral("startEle"), segment.startElevationMeters},
            {QStringLiteral("endEle"), segment.endElevationMeters},
            {QStringLiteral("ascent"), segment.ascentMeters},
            {QStringLiteral("descent"), segment.descentMeters},
            {QStringLiteral("avgGrade"), segment.averageGradePercent},
            {QStringLiteral("maxGrade"), segment.maxGradePercent},
            {QStringLiteral("minGrade"), segment.minGradePercent}
        });
    }

    return QJsonObject{
        {QStringLiteral("name"), name},
        {QStringLiteral("description"), description},
        {QStringLiteral("sourceFilename"), sourceFilename},
        {QStringLiteral("sourceSha256"), sourceSha256},
        {QStringLiteral("distance"), distanceMeters},
        {QStringLiteral("ascent"), ascentMeters},
        {QStringLiteral("descent"), descentMeters},
        {QStringLiteral("minElevation"), minElevationMeters},
        {QStringLiteral("maxElevation"), maxElevationMeters},
        {QStringLiteral("processingVersion"), processingVersion},
        {QStringLiteral("elevationQuality"), elevationQualityPercent},
        {QStringLiteral("hasElevation"), hasElevation},
        {QStringLiteral("points"), pointArray},
        {QStringLiteral("segments"), segmentArray}
    };
}

GpxRoute GpxRoute::fromJson(const QJsonObject &object)
{
    GpxRoute route;
    route.name = object.value(QStringLiteral("name")).toString();
    route.description = object.value(QStringLiteral("description")).toString();
    route.sourceFilename = object.value(QStringLiteral("sourceFilename")).toString();
    route.sourceSha256 = object.value(QStringLiteral("sourceSha256")).toString();
    route.distanceMeters = object.value(QStringLiteral("distance")).toDouble();
    route.ascentMeters = object.value(QStringLiteral("ascent")).toDouble();
    route.descentMeters = object.value(QStringLiteral("descent")).toDouble();
    route.minElevationMeters = object.value(QStringLiteral("minElevation")).toDouble();
    route.maxElevationMeters = object.value(QStringLiteral("maxElevation")).toDouble();
    route.processingVersion = object.value(QStringLiteral("processingVersion")).toInt(1);
    route.elevationQualityPercent = object.value(QStringLiteral("elevationQuality")).toInt();
    route.hasElevation = object.value(QStringLiteral("hasElevation")).toBool();

    for (const QJsonValue &value : object.value(QStringLiteral("points")).toArray()) {
        if (!value.isObject()) continue;
        const QJsonObject pointObject = value.toObject();
        RoutePoint point;
        point.latitude = pointObject.value(QStringLiteral("lat")).toDouble();
        point.longitude = pointObject.value(QStringLiteral("lon")).toDouble();
        point.elevationMeters = pointObject.value(QStringLiteral("ele")).toDouble();
        point.filteredElevationMeters = pointObject.value(QStringLiteral("filteredEle")).toDouble(point.elevationMeters);
        point.distanceMeters = pointObject.value(QStringLiteral("distance")).toDouble();
        point.gradePercent = pointObject.value(QStringLiteral("grade")).toDouble();
        point.timestampSec = static_cast<qint64>(pointObject.value(QStringLiteral("time")).toDouble());
        point.trackSegment = pointObject.value(QStringLiteral("trackSegment")).toInt();
        point.hasElevation = pointObject.value(QStringLiteral("hasElevation")).toBool();
        point.elevationInterpolated = pointObject.value(QStringLiteral("interpolated")).toBool();
        point.hasGrade = pointObject.value(QStringLiteral("hasGrade")).toBool();
        point.terrainKind = terrainFromName(pointObject.value(QStringLiteral("terrainKind")).toString());
        point.segmentBreak = pointObject.value(QStringLiteral("break")).toBool();
        route.points.append(point);
    }

    for (const QJsonValue &value : object.value(QStringLiteral("segments")).toArray()) {
        if (!value.isObject()) continue;
        const QJsonObject segmentObject = value.toObject();
        RouteSegment segment;
        segment.index = segmentObject.value(QStringLiteral("index")).toInt();
        segment.kind = terrainFromName(segmentObject.value(QStringLiteral("kind")).toString());
        segment.startDistanceMeters = segmentObject.value(QStringLiteral("start")).toDouble();
        segment.endDistanceMeters = segmentObject.value(QStringLiteral("end")).toDouble();
        segment.startElevationMeters = segmentObject.value(QStringLiteral("startEle")).toDouble();
        segment.endElevationMeters = segmentObject.value(QStringLiteral("endEle")).toDouble();
        segment.ascentMeters = segmentObject.value(QStringLiteral("ascent")).toDouble();
        segment.descentMeters = segmentObject.value(QStringLiteral("descent")).toDouble();
        segment.averageGradePercent = segmentObject.value(QStringLiteral("avgGrade")).toDouble();
        segment.maxGradePercent = segmentObject.value(QStringLiteral("maxGrade")).toDouble();
        segment.minGradePercent = segmentObject.value(QStringLiteral("minGrade")).toDouble();
        route.segments.append(segment);
    }
    return route;
}
