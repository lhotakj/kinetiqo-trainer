#pragma once

#include <QDateTime>
#include <QJsonObject>
#include <QString>
#include <QStringList>
#include <QVector>

namespace Terrain3D {

enum class PreparationState {
    NotReady,
    Queued,
    Preparing,
    Paused,
    Ready,
    Failed,
    Cancelling,
    GeometryReady
};

struct TerrainAssetRecord {
    QString assetId;
    QString relativePath;
    QString sha256;
    qint64 sizeBytes = 0;
    QString providerId;
    QString datasetId;
    QString licenceUrl;
    QString attribution;
    double nativeResolutionMeters = 0.0;
    bool mandatory = true;
    bool hasGeographicCoverage = false;
    double westLongitude = 0.0;
    double eastLongitude = 0.0;
    double southLatitude = 0.0;
    double northLatitude = 0.0;

    QJsonObject toJson() const;
    static TerrainAssetRecord fromJson(const QJsonObject &object);
};

struct TerrainPreparationManifest {
    static constexpr int CurrentSchemaVersion = 2;

    int schemaVersion = CurrentSchemaVersion;
    qint64 routeId = 0;
    QString routeRevision;
    QString processingVersion;
    double corridorWidthMeters = 1000.0;
    bool hasCorridorBounds = false;
    double corridorWestLongitude = 0.0;
    double corridorEastLongitude = 0.0;
    double corridorSouthLatitude = 0.0;
    double corridorNorthLatitude = 0.0;
    PreparationState state = PreparationState::NotReady;
    QString currentStage;
    int progressPercent = 0;
    QDateTime updatedAt;
    QVector<TerrainAssetRecord> assets;
    QStringList validationErrors;

    QJsonObject toJson() const;
    static bool fromJson(const QJsonObject &object,
                         TerrainPreparationManifest *manifest,
                         QString *error = nullptr);
    bool saveAtomically(const QString &filePath, QString *error = nullptr) const;
    static bool load(const QString &filePath, TerrainPreparationManifest *manifest,
                     QString *error = nullptr);
    bool validateMandatoryAssets(const QString &assetRoot,
                                 QString *error = nullptr) const;
};

} // namespace Terrain3D
