#pragma once

#include "elevationmosaicbuilder.h"
#include "terrainassetcache.h"
#include "terrainmanifest.h"
#include "terrainpreparationqueue.h"
#include "terrainrouteprocessor.h"
#include "terrainmeshchunker.h"
#include "terraincoverageplanner.h"
#include "terraintiledownloadmanager.h"
#include "terrariumprovider.h"
#include "copernicusglo30provider.h"
#include "osmfeaturedownloader.h"
#include "osmscenebuilder.h"

#include <QObject>
#include <QThreadPool>
#include <QHash>
#include <memory>

class RouteRepository;

namespace Terrain3D {

struct RoutePreparationStatus {
    PreparationState state = PreparationState::NotReady;
    int progressPercent = 0;
    QString stage;
    QString error;
};

class TerrainPreparationService final : public QObject {
    Q_OBJECT
public:
    TerrainPreparationService(RouteRepository *routeRepository,
                              QString applicationDataDirectory,
                              QObject *parent = nullptr);
    ~TerrainPreparationService() override;

    bool initialize(QString *error = nullptr);
    bool prepareRoute(qint64 routeId, QString *error = nullptr);
    bool cancelRoute(qint64 routeId, QString *error = nullptr);
    bool deleteRouteAssets(qint64 routeId, QString *error = nullptr);
    bool pause(QString *error = nullptr);
    bool resume(QString *error = nullptr);
    bool isPaused() const { return m_paused; }
    qint64 activeRouteId() const { return m_queue.activeRouteId(); }
    int pendingRouteCount() const { return m_queue.pendingCount(); }

    RoutePreparationStatus status(qint64 routeId) const;
    bool isRouteReady(qint64 routeId) const;
    bool loadSceneChunks(qint64 routeId, QVector<TerrainMeshChunk> *chunks, QString *error = nullptr);
    bool loadSceneMesh(qint64 routeId, TerrainMesh *mesh,
                       QString *error = nullptr);

signals:
    void routeStatusChanged(qint64 routeId, int state, int progressPercent,
                            const QString &stage, const QString &error);
    void routeReady(qint64 routeId);
    void routeFailed(qint64 routeId, const QString &error);
    void queueChanged(int pendingRoutes, qint64 activeRouteId, bool paused);

private:
    void processNextRoute();
    void beginRoute(qint64 routeId);
    bool startTerrainPlan(const TerrainCoveragePlan &plan, QString *error = nullptr);
    bool fallbackToTerrarium(const QString &reason);
    void onTileDownloaded(const QString &taskId, const QString &path,
                          const QString &downloadSha256, qint64 sizeBytes);
    void onTileFailed(const QString &taskId, const QString &reason);
    void onTileProgress(const QString &taskId, qint64 received, qint64 total);
    void buildActiveRoute();
    void finishActiveRouteBuild(bool success, QByteArray sceneBytes,
                                int gpxDemMismatchCount, ElevationRaster elevationRaster,
                                const QString &error);
    void startOsmFeaturePreparation();
    void onOsmDownloaded(const QByteArray &mergedJson);
    void onOsmFailed(const QString &reason);
    void onOsmProgress(int completedQueries, int totalQueries);
    void finishOsmSceneBuild(bool success, QByteArray overlayBytes,
                             QByteArray finalSceneBytes,
                             const OsmSceneBuildDiagnostics &diagnostics,
                             int featureCount, const QString &error);
    void failActiveRoute(const QString &reason);
    void publishStatus(qint64 routeId, const RoutePreparationStatus &status);
    QString manifestPath(qint64 routeId) const;
    QString routeRevision(const GpxRoute &route) const;
    QString tileAssetId(const TerrainTileKey &key) const;
    QString taskIdForTile(const TerrainTileKey &key) const;
    bool loadCachedTiles(const QVector<TerrainTileKey> &expectedKeys);

    RouteRepository *m_routeRepository = nullptr;
    QString m_rootDirectory;
    TerrainAssetCache m_assetCache;
    TerrainPreparationQueue m_queue;
    TerrainTileDownloadManager m_downloader;
    OsmFeatureDownloader m_osmDownloader;
    std::shared_ptr<TerrariumProvider> m_terrarium;
    std::shared_ptr<CopernicusGlo30Provider> m_copernicus;
    std::shared_ptr<const ITerrainProvider> m_activeProvider;
    GeographicBounds m_activeCoverageBounds;
    QHash<qint64, RoutePreparationStatus> m_statusByRoute;
    QHash<QString, TerrainTileKey> m_taskKeys;
    QHash<QString, qint64> m_taskReceivedBytes;
    QHash<QString, qint64> m_taskTotalBytes;
    GpxRoute m_activeRoute;
    TerrainPreparationManifest m_activeManifest;
    QVector<TerrainTileData> m_activeTiles;
    ElevationRaster m_activeElevationRaster;
    TerrainMesh m_activeBaseSceneMesh;
    int m_gpxDemMismatchCount = 0;
    qint64 m_activeRouteId = 0;
    int m_totalTiles = 0;
    int m_completedTiles = 0;
    bool m_initialized = false;
    QThreadPool m_processingPool;
    quint64 m_processingGeneration = 0;
    bool m_processing = false;
    bool m_buildingScene = false;
    bool m_paused = false;
};

} // namespace Terrain3D
