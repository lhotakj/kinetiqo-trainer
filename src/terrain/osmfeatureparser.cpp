#include "osmfeatureparser.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QtMath>
#include <cmath>
#include <limits>
#include <utility>

namespace Terrain3D {
namespace {

constexpr qsizetype MaximumOsmElements = 500000;
constexpr qsizetype MaximumOsmCoordinates = 2000000;

bool validCoordinate(double latitude, double longitude)
{
    return std::isfinite(latitude) && std::isfinite(longitude) &&
           latitude >= -90.0 && latitude <= 90.0 &&
           longitude >= -180.0 && longitude <= 180.0;
}

QHash<QString, QString> parseTags(const QJsonValue &value)
{
    QHash<QString, QString> tags;
    if (!value.isObject()) return tags;
    const QJsonObject object = value.toObject();
    for (auto it = object.begin(); it != object.end(); ++it) {
        if (it.value().isString()) tags.insert(it.key(), it.value().toString());
        else if (it.value().isDouble()) tags.insert(it.key(), QString::number(it.value().toDouble()));
    }
    return tags;
}

int minimumPointsFor(OsmFeatureType type, bool closed)
{
    if (type == OsmFeatureType::Building || type == OsmFeatureType::Vegetation ||
        (type == OsmFeatureType::Water && closed)) return 3;
    if (type == OsmFeatureType::Water || type == OsmFeatureType::RoadMetadata ||
        type == OsmFeatureType::BridgeOrTunnel) return 2;
    return 1;
}

bool isLandmark(const QHash<QString, QString> &tags)
{
    return tags.contains(QStringLiteral("historic")) ||
           tags.value(QStringLiteral("tourism")) == QStringLiteral("attraction") ||
           tags.value(QStringLiteral("tourism")) == QStringLiteral("viewpoint") ||
           tags.value(QStringLiteral("man_made")) == QStringLiteral("tower") ||
           tags.value(QStringLiteral("amenity")) == QStringLiteral("place_of_worship");
}

double parseHeight(const QHash<QString, QString> &tags, bool *estimated)
{
    bool ok = false;
    QString height = tags.value(QStringLiteral("height")).trimmed();
    height.remove(QStringLiteral("m"), Qt::CaseInsensitive);
    const double explicitHeight = height.toDouble(&ok);
    if (ok && std::isfinite(explicitHeight) && explicitHeight > 0.0 &&
        explicitHeight <= 500.0) {
        if (estimated) *estimated = false;
        return explicitHeight;
    }
    const double levels = tags.value(QStringLiteral("building:levels")).toDouble(&ok);
    if (ok && std::isfinite(levels) && levels > 0.0 && levels <= 100.0) {
        if (estimated) *estimated = true;
        return levels * 3.0;
    }
    if (estimated) *estimated = true;
    return 6.0;
}

void addFeature(OsmFeatureSet *set, qint64 id, OsmFeatureType type,
                const QVector<OsmCoordinate> &points,
                const QHash<QString, QString> &tags, bool closed)
{
    if (points.size() < minimumPointsFor(type, closed)) return;
    OsmFeature feature;
    feature.osmId = id;
    feature.type = type;
    feature.points = points;
    feature.tags = tags;
    feature.closed = closed;
    if (type == OsmFeatureType::Building)
        feature.heightMeters = parseHeight(tags, &feature.estimatedHeight);
    set->features.append(std::move(feature));
}

QString bbox(double south, double west, double north, double east)
{
    return QStringLiteral("%1,%2,%3,%4")
        .arg(south, 0, 'f', 6)
        .arg(west, 0, 'f', 6)
        .arg(north, 0, 'f', 6)
        .arg(east, 0, 'f', 6);
}

QString queryForBbox(const QString &box)
{
    return QStringLiteral(
        "[out:json][timeout:25];("
        "way[\"building\"](%1);"
        "way[\"natural\"=\"water\"](%1);"
        "way[\"waterway\"](%1);"
        "way[\"landuse\"~\"forest|grass|meadow|orchard|reservoir\"](%1);"
        "way[\"natural\"~\"wood|scrub|heath\"](%1);"
        "node[\"historic\"](%1);way[\"historic\"](%1);"
        "node[\"tourism\"~\"attraction|viewpoint\"](%1);"
        "way[\"tourism\"~\"attraction|viewpoint\"](%1);"
        "node[\"man_made\"=\"tower\"](%1);way[\"man_made\"=\"tower\"](%1);"
        "node[\"amenity\"=\"place_of_worship\"](%1);"
        "way[\"amenity\"=\"place_of_worship\"](%1);"
        "way[\"bridge\"](%1);way[\"tunnel\"](%1);"
        "way[\"highway\"][\"surface\"](%1);"
        ");out body;>;out skel qt;").arg(box);
}

} // namespace

bool OsmFeatureParser::parse(const QByteArray &json, OsmFeatureSet *features,
                             QString *error)
{
    if (!features || json.isEmpty() || json.size() > 64 * 1024 * 1024) {
        if (error) *error = QStringLiteral("OSM JSON input is empty, too large or has no output target.");
        return false;
    }
    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(json, &parseError);
    if (parseError.error != QJsonParseError::NoError || !document.isObject()) {
        if (error) *error = QStringLiteral("OSM JSON parse failed: %1").arg(parseError.errorString());
        return false;
    }
    const QJsonValue elementsValue = document.object().value(QStringLiteral("elements"));
    if (!elementsValue.isArray()) {
        if (error) *error = QStringLiteral("OSM response does not contain an elements array.");
        return false;
    }
    const QJsonArray elements = elementsValue.toArray();
    if (elements.size() > MaximumOsmElements) {
        if (error) *error = QStringLiteral("OSM response element count exceeds the safety limit.");
        return false;
    }

    QHash<qint64, OsmCoordinate> nodeCoordinates;
    nodeCoordinates.reserve(elements.size());
    OsmFeatureSet parsed;
    qsizetype coordinateCount = 0;

    for (const QJsonValue &elementValue : elements) {
        if (!elementValue.isObject()) continue;
        const QJsonObject element = elementValue.toObject();
        if (element.value(QStringLiteral("type")).toString() == QStringLiteral("relation")) {
            ++parsed.ignoredRelations;
            continue;
        }
        if (element.value(QStringLiteral("type")).toString() != QStringLiteral("node")) continue;
        const qint64 id = static_cast<qint64>(element.value(QStringLiteral("id")).toDouble());
        const double latitude = element.value(QStringLiteral("lat")).toDouble(
            std::numeric_limits<double>::quiet_NaN());
        const double longitude = element.value(QStringLiteral("lon")).toDouble(
            std::numeric_limits<double>::quiet_NaN());
        if (id <= 0 || !validCoordinate(latitude, longitude)) continue;
        nodeCoordinates.insert(id, {latitude, longitude});
        ++coordinateCount;
        const QHash<QString, QString> tags = parseTags(element.value(QStringLiteral("tags")));
        if (isLandmark(tags))
            addFeature(&parsed, id, OsmFeatureType::Landmark,
                       {{latitude, longitude}}, tags, false);
    }

    for (const QJsonValue &elementValue : elements) {
        if (!elementValue.isObject()) continue;
        const QJsonObject element = elementValue.toObject();
        if (element.value(QStringLiteral("type")).toString() != QStringLiteral("way")) continue;
        const qint64 id = static_cast<qint64>(element.value(QStringLiteral("id")).toDouble());
        if (id <= 0) continue;
        const QJsonArray nodeIds = element.value(QStringLiteral("nodes")).toArray();
        if (nodeIds.size() < 2) {
            ++parsed.skippedIncompleteWays;
            continue;
        }
        QVector<OsmCoordinate> points;
        points.reserve(nodeIds.size());
        bool complete = true;
        for (const QJsonValue &nodeValue : nodeIds) {
            const qint64 nodeId = static_cast<qint64>(nodeValue.toDouble());
            const auto it = nodeCoordinates.constFind(nodeId);
            if (it == nodeCoordinates.cend()) {
                complete = false;
                break;
            }
            points.append(it.value());
            if (++coordinateCount > MaximumOsmCoordinates) {
                if (error) *error = QStringLiteral("OSM response exceeds the coordinate safety limit.");
                return false;
            }
        }
        if (!complete) {
            ++parsed.skippedIncompleteWays;
            continue;
        }

        const bool closed = points.size() >= 4 &&
            qAbs(points.constFirst().latitude - points.constLast().latitude) < 1e-9 &&
            qAbs(points.constFirst().longitude - points.constLast().longitude) < 1e-9;
        if (closed) points.removeLast();
        const QHash<QString, QString> tags = parseTags(element.value(QStringLiteral("tags")));
        const QString building = tags.value(QStringLiteral("building"));
        if (!building.isEmpty() && building != QStringLiteral("no") && closed)
            addFeature(&parsed, id, OsmFeatureType::Building, points, tags, true);

        const QString natural = tags.value(QStringLiteral("natural"));
        const QString waterway = tags.value(QStringLiteral("waterway"));
        const QString landuse = tags.value(QStringLiteral("landuse"));
        if (((natural == QStringLiteral("water") || waterway == QStringLiteral("riverbank") ||
              landuse == QStringLiteral("reservoir")) && closed) ||
            waterway == QStringLiteral("river") || waterway == QStringLiteral("stream"))
            addFeature(&parsed, id, OsmFeatureType::Water, points, tags, closed);

        if (((landuse == QStringLiteral("forest") || landuse == QStringLiteral("grass") ||
              landuse == QStringLiteral("meadow") || landuse == QStringLiteral("orchard") ||
              natural == QStringLiteral("wood") || natural == QStringLiteral("scrub") ||
              natural == QStringLiteral("heath")) && closed))
            addFeature(&parsed, id, OsmFeatureType::Vegetation, points, tags, true);

        if (isLandmark(tags))
            addFeature(&parsed, id, OsmFeatureType::Landmark, points, tags, closed);
        if (tags.contains(QStringLiteral("bridge")) || tags.contains(QStringLiteral("tunnel")))
            addFeature(&parsed, id, OsmFeatureType::BridgeOrTunnel, points, tags, closed);
        if (tags.contains(QStringLiteral("highway")) && tags.contains(QStringLiteral("surface")))
            addFeature(&parsed, id, OsmFeatureType::RoadMetadata, points, tags, closed);
    }

    parsed.parsedSuccessfully = true;
    *features = std::move(parsed);
    if (error) error->clear();
    return true;
}

QStringList OsmFeatureParser::queriesForBounds(const GeographicBounds &bounds)
{
    constexpr double MaximumQuerySpanDegrees = 0.5;
    constexpr int MaximumQueriesPerRoute = 64;
    if (!bounds.isValid()) return {};

    QStringList queries;
    auto appendSegment = [&](double west, double east) {
        const double latitudeSpan = qMax(0.0, bounds.northLatitude - bounds.southLatitude);
        const double longitudeSpan = qMax(0.0, east - west);
        const int latitudeCells = qMax(1, qCeil(latitudeSpan / MaximumQuerySpanDegrees));
        const int longitudeCells = qMax(1, qCeil(longitudeSpan / MaximumQuerySpanDegrees));
        if (static_cast<qint64>(queries.size()) +
            static_cast<qint64>(latitudeCells) * longitudeCells >
                MaximumQueriesPerRoute) return false;
        for (int latitudeCell = 0; latitudeCell < latitudeCells; ++latitudeCell) {
            const double south = bounds.southLatitude +
                latitudeCell * MaximumQuerySpanDegrees;
            const double north = qMin(bounds.northLatitude,
                                      south + MaximumQuerySpanDegrees);
            for (int longitudeCell = 0; longitudeCell < longitudeCells; ++longitudeCell) {
                const double cellWest = west + longitudeCell * MaximumQuerySpanDegrees;
                const double cellEast = qMin(east, cellWest + MaximumQuerySpanDegrees);
                queries.append(queryForBbox(bbox(south, cellWest, north, cellEast)));
            }
        }
        return true;
    };

    const bool success = bounds.westLongitude <= bounds.eastLongitude
        ? appendSegment(bounds.westLongitude, bounds.eastLongitude)
        : appendSegment(bounds.westLongitude, 180.0) &&
          appendSegment(-180.0, bounds.eastLongitude);
    return success ? queries : QStringList{};
}

} // namespace Terrain3D
