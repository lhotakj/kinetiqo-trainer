#pragma once

#include "terrainprovider.h"

#include <QHash>
#include <QStringList>
#include <QVector>

namespace Terrain3D {

enum class OsmFeatureType {
    Building,
    Water,
    Vegetation,
    Landmark,
    RoadMetadata,
    BridgeOrTunnel
};

struct OsmCoordinate {
    double latitude = 0.0;
    double longitude = 0.0;
};

struct OsmFeature {
    qint64 osmId = 0;
    OsmFeatureType type = OsmFeatureType::Building;
    QVector<OsmCoordinate> points;
    // Optional closed hole rings for OSM multipolygon relations (inner role).
    QVector<QVector<OsmCoordinate>> innerRings;
    QHash<QString, QString> tags;
    bool closed = false;
    bool estimatedHeight = false;
    double heightMeters = 0.0;
};

struct OsmFeatureSet {
    QVector<OsmFeature> features;
    int skippedIncompleteWays = 0;
    int ignoredRelations = 0;
    int assembledMultipolygons = 0;
    bool parsedSuccessfully = false;

    bool isValid() const { return parsedSuccessfully; }
};

class OsmFeatureParser final {
public:
    static bool parse(const QByteArray &json, OsmFeatureSet *features,
                      QString *error = nullptr);
    static QStringList queriesForBounds(const GeographicBounds &bounds);
};

} // namespace Terrain3D
