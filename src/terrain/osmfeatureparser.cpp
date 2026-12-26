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
    if (type == OsmFeatureType::Building ||
        (type == OsmFeatureType::Vegetation && closed) ||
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
                const QHash<QString, QString> &tags, bool closed,
                const QVector<QVector<OsmCoordinate>> &innerRings = {})
{
    if (points.size() < minimumPointsFor(type, closed)) return;
    OsmFeature feature;
    feature.osmId = id;
    feature.type = type;
    feature.points = points;
    feature.innerRings = innerRings;
    feature.tags = tags;
    feature.closed = closed;
    if (type == OsmFeatureType::Building)
        feature.heightMeters = parseHeight(tags, &feature.estimatedHeight);
    set->features.append(std::move(feature));
}

QVector<QVector<OsmCoordinate>> assembleClosedRings(
    const QVector<QVector<qint64>> &segments,
    const QHash<qint64, OsmCoordinate> &nodeCoordinates)
{
    constexpr qsizetype MaximumRingNodes = 2048;
    QVector<QVector<OsmCoordinate>> rings;
    QVector<bool> used(segments.size(), false);
    for (int startIdx = 0; startIdx < segments.size(); ++startIdx) {
        if (used.at(startIdx) || segments.at(startIdx).size() < 2) continue;
        used[startIdx] = true;
        QVector<qint64> chain = segments.at(startIdx);
        bool progressed = true;
        while (chain.constFirst() != chain.constLast() && progressed &&
               chain.size() <= MaximumRingNodes) {
            progressed = false;
            const qint64 tail = chain.constLast();
            for (int candidate = 0; candidate < segments.size(); ++candidate) {
                if (used.at(candidate) || segments.at(candidate).size() < 2) continue;
                const auto &seg = segments.at(candidate);
                if (seg.constFirst() == tail) {
                    for (int k = 1; k < seg.size(); ++k) chain.append(seg.at(k));
                    used[candidate] = true;
                    progressed = true;
                    break;
                }
                if (seg.constLast() == tail) {
                    for (int k = seg.size() - 2; k >= 0; --k) chain.append(seg.at(k));
                    used[candidate] = true;
                    progressed = true;
                    break;
                }
            }
        }
        if (chain.size() < 4 || chain.size() > MaximumRingNodes ||
            chain.constFirst() != chain.constLast()) continue;
        chain.removeLast();
        QVector<OsmCoordinate> coords;
        coords.reserve(chain.size());
        bool complete = true;
        for (qint64 nodeId : std::as_const(chain)) {
            const auto it = nodeCoordinates.constFind(nodeId);
            if (it == nodeCoordinates.cend()) { complete = false; break; }
            coords.append(it.value());
        }
        if (complete && coords.size() >= 3) rings.append(std::move(coords));
    }
    return rings;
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
        "[out:json][timeout:60];("
        "way[\"building\"](%1);"
        "relation[\"type\"=\"multipolygon\"][\"building\"](%1);"
        "way[\"natural\"=\"water\"](%1);"
        "relation[\"type\"=\"multipolygon\"][\"natural\"=\"water\"](%1);"
        "way[\"waterway\"](%1);"
        "way[\"landuse\"~\"forest|grass|meadow|orchard|reservoir|farmland|farm|vineyard|cropland|recreation_ground|village_green|allotments\"](%1);"
        "relation[\"type\"=\"multipolygon\"][\"landuse\"~\"forest|grass|meadow|orchard|reservoir|farmland|farm|vineyard|cropland|recreation_ground|village_green|allotments\"](%1);"
        "way[\"natural\"~\"wood|scrub|heath|grassland|tree_row\"](%1);"
        "relation[\"type\"=\"multipolygon\"][\"natural\"~\"wood|scrub|heath|grassland\"](%1);"
        "way[\"leisure\"~\"park|garden\"](%1);"
        "relation[\"type\"=\"multipolygon\"][\"leisure\"~\"park|garden\"](%1);"
        "node[\"natural\"=\"tree\"](%1);"
        "node[\"historic\"](%1);way[\"historic\"](%1);"
        "node[\"tourism\"~\"attraction|viewpoint\"](%1);"
        "way[\"tourism\"~\"attraction|viewpoint\"](%1);"
        "node[\"man_made\"=\"tower\"](%1);way[\"man_made\"=\"tower\"](%1);"
        "node[\"amenity\"=\"place_of_worship\"](%1);"
        "way[\"amenity\"=\"place_of_worship\"](%1);"
        "way[\"bridge\"](%1);way[\"tunnel\"](%1);"
        "way[\"highway\"~\"motorway|trunk|primary|secondary|tertiary|unclassified|residential|service|living_street|track|cycleway\"](%1);"
        "way[\"junction\"=\"roundabout\"](%1);"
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
    QHash<qint64, QVector<qint64>> wayNodeIds;
    QVector<QJsonObject> relationElements;
    OsmFeatureSet parsed;
    qsizetype coordinateCount = 0;

    for (const QJsonValue &elementValue : elements) {
        if (!elementValue.isObject()) continue;
        const QJsonObject element = elementValue.toObject();
        if (element.value(QStringLiteral("type")).toString() == QStringLiteral("relation")) {
            relationElements.append(element);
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
        else if (tags.value(QStringLiteral("natural")) == QLatin1String("tree"))
            addFeature(&parsed, id, OsmFeatureType::Vegetation,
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
        QVector<qint64> resolvedNodeIds;
        points.reserve(nodeIds.size());
        resolvedNodeIds.reserve(nodeIds.size());
        bool complete = true;
        for (const QJsonValue &nodeValue : nodeIds) {
            const qint64 nodeId = static_cast<qint64>(nodeValue.toDouble());
            const auto it = nodeCoordinates.constFind(nodeId);
            if (it == nodeCoordinates.cend()) {
                complete = false;
                break;
            }
            resolvedNodeIds.append(nodeId);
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
        wayNodeIds.insert(id, std::move(resolvedNodeIds));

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

        const QString leisure = tags.value(QStringLiteral("leisure"));
        if (((landuse == QStringLiteral("forest") || landuse == QStringLiteral("grass") ||
              landuse == QStringLiteral("meadow") || landuse == QStringLiteral("orchard") ||
              landuse == QStringLiteral("farmland") || landuse == QStringLiteral("farm") ||
              landuse == QStringLiteral("vineyard") || landuse == QStringLiteral("cropland") ||
              landuse == QStringLiteral("recreation_ground") ||
              landuse == QStringLiteral("village_green") ||
              landuse == QStringLiteral("allotments") ||
              natural == QStringLiteral("wood") || natural == QStringLiteral("scrub") ||
              natural == QStringLiteral("heath") || natural == QStringLiteral("grassland") ||
              leisure == QStringLiteral("park") || leisure == QStringLiteral("garden")) && closed) ||
            (natural == QStringLiteral("tree_row") && points.size() >= 2))
            addFeature(&parsed, id, OsmFeatureType::Vegetation, points, tags, closed);

        if (isLandmark(tags))
            addFeature(&parsed, id, OsmFeatureType::Landmark, points, tags, closed);
        if (tags.contains(QStringLiteral("bridge")) || tags.contains(QStringLiteral("tunnel")))
            addFeature(&parsed, id, OsmFeatureType::BridgeOrTunnel, points, tags, closed);
        const QString highway = tags.value(QStringLiteral("highway"));
        if ((!highway.isEmpty() && highway != QLatin1String("footway") &&
             highway != QLatin1String("steps") && highway != QLatin1String("path")) ||
            tags.value(QStringLiteral("junction")) == QLatin1String("roundabout") ||
            (tags.contains(QStringLiteral("highway")) && tags.contains(QStringLiteral("surface"))))
            addFeature(&parsed, id, OsmFeatureType::RoadMetadata, points, tags, closed);
    }

    // Assemble supported multipolygon relations (outer + optional inner hole rings).
    for (const QJsonObject &relation : std::as_const(relationElements)) {
        const qint64 id = static_cast<qint64>(relation.value(QStringLiteral("id")).toDouble());
        const QHash<QString, QString> tags = parseTags(relation.value(QStringLiteral("tags")));
        if (id <= 0 || tags.value(QStringLiteral("type")) != QLatin1String("multipolygon")) {
            ++parsed.ignoredRelations;
            continue;
        }
        QVector<QVector<qint64>> outerSegments;
        QVector<QVector<qint64>> innerSegments;
        const QJsonArray members = relation.value(QStringLiteral("members")).toArray();
        for (const QJsonValue &memberValue : members) {
            if (!memberValue.isObject()) continue;
            const QJsonObject member = memberValue.toObject();
            if (member.value(QStringLiteral("type")).toString() != QLatin1String("way")) continue;
            const qint64 refId = static_cast<qint64>(member.value(QStringLiteral("ref")).toDouble());
            const auto wayIt = wayNodeIds.constFind(refId);
            if (wayIt == wayNodeIds.cend()) continue;
            const QString role = member.value(QStringLiteral("role")).toString();
            if (role == QLatin1String("inner")) innerSegments.append(wayIt.value());
            else if (role.isEmpty() || role == QLatin1String("outer")) outerSegments.append(wayIt.value());
        }
        const QVector<QVector<OsmCoordinate>> outerRings =
            assembleClosedRings(outerSegments, nodeCoordinates);
        if (outerRings.isEmpty()) {
            ++parsed.ignoredRelations;
            continue;
        }
        const QVector<QVector<OsmCoordinate>> innerRings =
            assembleClosedRings(innerSegments, nodeCoordinates);
        const QString building = tags.value(QStringLiteral("building"));
        const QString natural = tags.value(QStringLiteral("natural"));
        const QString waterway = tags.value(QStringLiteral("waterway"));
        const QString landuse = tags.value(QStringLiteral("landuse"));
        const bool isBuilding = !building.isEmpty() && building != QLatin1String("no");
        const bool isWater = natural == QLatin1String("water") ||
            waterway == QLatin1String("riverbank") || landuse == QLatin1String("reservoir");
        const QString leisure = tags.value(QStringLiteral("leisure"));
        const bool isVegetation = landuse == QLatin1String("forest") ||
            landuse == QLatin1String("grass") || landuse == QLatin1String("meadow") ||
            landuse == QLatin1String("orchard") || landuse == QLatin1String("farmland") ||
            landuse == QLatin1String("farm") || landuse == QLatin1String("vineyard") ||
            landuse == QLatin1String("cropland") ||
            landuse == QLatin1String("recreation_ground") ||
            landuse == QLatin1String("village_green") ||
            landuse == QLatin1String("allotments") ||
            natural == QLatin1String("wood") || natural == QLatin1String("scrub") ||
            natural == QLatin1String("heath") || natural == QLatin1String("grassland") ||
            leisure == QLatin1String("park") || leisure == QLatin1String("garden");
        const bool landmark = isLandmark(tags);
        if (!isBuilding && !isWater && !isVegetation && !landmark) {
            ++parsed.ignoredRelations;
            continue;
        }
        const bool attachInner = outerRings.size() == 1;
        for (const QVector<OsmCoordinate> &ring : outerRings) {
            const auto &holes = attachInner ? innerRings : QVector<QVector<OsmCoordinate>>{};
            if (isBuilding) addFeature(&parsed, id, OsmFeatureType::Building, ring, tags, true, holes);
            if (isWater) addFeature(&parsed, id, OsmFeatureType::Water, ring, tags, true, holes);
            if (isVegetation) addFeature(&parsed, id, OsmFeatureType::Vegetation, ring, tags, true, holes);
            if (landmark) addFeature(&parsed, id, OsmFeatureType::Landmark, ring, tags, true, holes);
        }
        ++parsed.assembledMultipolygons;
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
