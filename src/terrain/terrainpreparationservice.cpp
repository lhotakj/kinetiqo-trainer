#include "terrainpreparationservice.h"

#include "../routerepository.h"
#include "terrainmeshserializer.h"
#include "terrainmeshchunker.h"
#include "terrainmeshchunkserializer.h"
#include "terraincoverageplanner.h"
#include "copernicusglo30cogadapter.h"
#include "geographicelevationmosaicbuilder.h"
#include "osmfeatureparser.h"
#include "osmscenebuilder.h"
#include "terrainscenebuilder.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QStandardPaths>
#include <QPointer>
#include <QMetaObject>
#include <QRunnable>
#include <QDebug>
#include <QDateTime>
#include <algorithm>
#include <limits>
#include <utility>

namespace Terrain3D {
namespace {
constexpr int TerrariumPreparationZoom = 12;
constexpr int MaximumCopernicusGeocellsPerRoute = 16;
constexpr double RouteCorridorHalfWidthMeters = 1000.0;
constexpr qint64 DefaultTerrainCacheLimitBytes = 2LL * 1024LL * 1024LL * 1024LL;
constexpr auto ProcessingVersion = "terrain-3d-impl-11";

void replaceAsset(TerrainPreparationManifest *manifest,
                  const TerrainAssetRecord &asset)
{
    for (TerrainAssetRecord &existing : manifest->assets) {
        if (existing.assetId == asset.assetId) {
            existing = asset;
            return;
        }
    }
    manifest->assets.append(asset);
}
}

TerrainPreparationService::TerrainPreparationService(RouteRepository *routeRepository,
                                                       QString applicationDataDirectory,
                                                       QObject *parent)
    : QObject(parent),
      m_routeRepository(routeRepository),
      m_rootDirectory(QDir(applicationDataDirectory).filePath(QStringLiteral("terrain3d"))),
      m_assetCache(m_rootDirectory),
      m_queue(QDir(m_rootDirectory).filePath(QStringLiteral("preparation-queue.json"))),
      m_terrarium(std::make_shared<TerrariumProvider>()),
      m_copernicus(std::make_shared<CopernicusGlo30Provider>())
{
    m_processingPool.setMaxThreadCount(1);
    connect(&m_downloader, &TerrainTileDownloadManager::taskCompleted,
            this, &TerrainPreparationService::onTileDownloaded);
    connect(&m_downloader, &TerrainTileDownloadManager::taskFailed,
            this, &TerrainPreparationService::onTileFailed);
    connect(&m_downloader, &TerrainTileDownloadManager::taskProgress,
            this, &TerrainPreparationService::onTileProgress);
    connect(&m_downloader, &TerrainTileDownloadManager::queueChanged,
            this, [this](int, int, bool) {
        emit queueChanged(m_queue.pendingCount(), m_queue.activeRouteId(), m_queue.isPaused());
    });
    connect(&m_osmDownloader, &OsmFeatureDownloader::completed,
            this, &TerrainPreparationService::onOsmDownloaded);
    connect(&m_osmDownloader, &OsmFeatureDownloader::failed,
            this, &TerrainPreparationService::onOsmFailed);
    connect(&m_osmDownloader, &OsmFeatureDownloader::progress,
            this, &TerrainPreparationService::onOsmProgress);
}

TerrainPreparationService::~TerrainPreparationService()
{
    // Shutdown is a checkpoint, not a user cancellation: preserve the active
    // route ID and manifest so initialization can resume it on next launch.
    ++m_processingGeneration;
    QObject::disconnect(&m_downloader, nullptr, this, nullptr);
    m_downloader.cancelAll();
    m_osmDownloader.cancel();
    m_processingPool.clear();
    m_processingPool.waitForDone();
}

bool TerrainPreparationService::initialize(QString *error)
{
    if (m_initialized) {
        if (error) error->clear();
        return true;
    }
    if (!m_routeRepository || !m_routeRepository->isOpen()) {
        if (error) *error = QStringLiteral("Route repository is not available.");
        return false;
    }
    if (!QDir().mkpath(m_rootDirectory) ||
        !QDir().mkpath(QDir(m_rootDirectory).filePath(QStringLiteral("manifests"))) ||
        !QDir().mkpath(QDir(m_rootDirectory).filePath(QStringLiteral("incoming"))) ||
        !m_assetCache.open(error) || !m_queue.load(error)) {
        return false;
    }
    m_initialized = true;
    m_paused = m_queue.isPaused();
    if (m_paused) m_downloader.pause();
    emit queueChanged(m_queue.pendingCount(), m_queue.activeRouteId(), m_paused);
    if (!m_paused) processNextRoute();
    if (error) error->clear();
    return true;
}

bool TerrainPreparationService::prepareRoute(qint64 routeId, QString *error)
{
    if (!m_initialized && !initialize(error)) return false;
    GpxRoute route;
    if (!m_routeRepository->routeById(routeId, &route, error) || !route.isValid()) {
        if (error && error->isEmpty())
            *error = QStringLiteral("Route is invalid or does not contain enough points.");
        return false;
    }
    if (isRouteReady(routeId)) {
        if (error) error->clear();
        return true;
    }
    if (m_queue.activeRouteId() == routeId ||
        m_queue.pendingRouteIds().contains(routeId)) {
        if (error) error->clear();
        return true;
    }
    if (!m_queue.enqueue(routeId, error)) return false;
    RoutePreparationStatus queued;
    queued.state = PreparationState::Queued;
    queued.progressPercent = 0;
    queued.stage = QStringLiteral("Waiting in preparation queue");
    m_statusByRoute.insert(routeId, queued);
    publishStatus(routeId, queued);
    emit queueChanged(m_queue.pendingCount(), m_queue.activeRouteId(), m_queue.isPaused());
    processNextRoute();
    if (error) error->clear();
    return true;
}

bool TerrainPreparationService::cancelRoute(qint64 routeId, QString *error)
{
    if (!m_initialized && !initialize(error)) return false;
    if (!m_queue.cancel(routeId, error)) return false;
    if (m_activeRouteId == routeId) {
        ++m_processingGeneration;
        m_processingPool.clear();
        m_buildingScene = false;
        m_downloader.cancelAll();
        m_osmDownloader.cancel();
        QDir(QDir(m_rootDirectory).filePath(QStringLiteral("incoming"))).removeRecursively();
        m_taskKeys.clear();
        m_taskReceivedBytes.clear();
        m_taskTotalBytes.clear();
        m_activeRouteId = 0;
        m_activeRoute = {};
        m_activeTiles.clear();
        m_activeElevationRaster = {};
        m_activeBaseSceneMesh = {};
        m_gpxDemMismatchCount = 0;
        m_totalTiles = 0;
        m_completedTiles = 0;
        m_processing = false;
    }
    if (!m_assetCache.removeRouteReferencesAndPrune(routeId, error)) return false;
    QFile::remove(manifestPath(routeId));
    RoutePreparationStatus cancelled;
    cancelled.state = PreparationState::NotReady;
    cancelled.stage = QStringLiteral("Preparation cancelled");
    m_statusByRoute.insert(routeId, cancelled);
    publishStatus(routeId, cancelled);
    emit queueChanged(m_queue.pendingCount(), m_queue.activeRouteId(), m_queue.isPaused());
    processNextRoute();
    if (error) error->clear();
    return true;
}

bool TerrainPreparationService::deleteRouteAssets(qint64 routeId, QString *error)
{
    if (!m_initialized && !initialize(error)) return false;
    if (m_activeRouteId == routeId ||
        m_queue.pendingRouteIds().contains(routeId)) {
        if (!cancelRoute(routeId, error)) return false;
    } else {
        if (!m_assetCache.removeRouteReferencesAndPrune(routeId, error)) return false;
        QFile::remove(manifestPath(routeId));
        m_statusByRoute.remove(routeId);
    }
    if (error) error->clear();
    return true;
}

bool TerrainPreparationService::pause(QString *error)
{
    if (!m_initialized && !initialize(error)) return false;
    if (!m_queue.setPaused(true, error)) return false;
    m_paused = true;
    m_downloader.pause();
    m_osmDownloader.pause();
    if (m_activeRouteId > 0) {
        m_activeManifest.state = PreparationState::Paused;
        m_activeManifest.currentStage = QStringLiteral("Paused");
        m_activeManifest.updatedAt = QDateTime::currentDateTimeUtc();
        m_activeManifest.saveAtomically(manifestPath(m_activeRouteId), nullptr);
        RoutePreparationStatus paused;
        paused.state = PreparationState::Paused;
        paused.progressPercent = m_activeManifest.progressPercent;
        paused.stage = QStringLiteral("Paused");
        m_statusByRoute.insert(m_activeRouteId, paused);
        publishStatus(m_activeRouteId, paused);
    }
    emit queueChanged(m_queue.pendingCount(), m_queue.activeRouteId(), true);
    return true;
}

bool TerrainPreparationService::resume(QString *error)
{
    if (!m_initialized && !initialize(error)) return false;
    if (!m_queue.setPaused(false, error)) return false;
    m_paused = false;
    m_downloader.resume();
    m_osmDownloader.resume();
    if (m_activeRouteId > 0) {
        m_activeManifest.state = PreparationState::Preparing;
        m_activeManifest.currentStage = m_osmDownloader.isActive()
            ? QStringLiteral("Downloading OpenStreetMap scenery")
            : (!m_taskKeys.isEmpty()
                ? QStringLiteral("Downloading missing elevation tiles")
                : (m_activeBaseSceneMesh.isValid()
                    ? QStringLiteral("Preparing OpenStreetMap scenery")
                    : QStringLiteral("Building terrain and road geometry")));
        m_activeManifest.updatedAt = QDateTime::currentDateTimeUtc();
        m_activeManifest.saveAtomically(manifestPath(m_activeRouteId), nullptr);
        RoutePreparationStatus preparing;
        preparing.state = PreparationState::Preparing;
        preparing.progressPercent = m_activeManifest.progressPercent;
        preparing.stage = m_activeManifest.currentStage;
        m_statusByRoute.insert(m_activeRouteId, preparing);
        publishStatus(m_activeRouteId, preparing);
        if (m_taskKeys.isEmpty() && m_completedTiles >= m_totalTiles &&
            !m_buildingScene && !m_osmDownloader.isActive()) {
            if (m_activeBaseSceneMesh.isValid()) startOsmFeaturePreparation();
            else buildActiveRoute();
        }
    }
    emit queueChanged(m_queue.pendingCount(), m_queue.activeRouteId(), false);
    processNextRoute();
    return true;
}

RoutePreparationStatus TerrainPreparationService::status(qint64 routeId) const
{
    if (m_statusByRoute.contains(routeId)) {
        RoutePreparationStatus current = m_statusByRoute.value(routeId);
        return current;
    }
    TerrainPreparationManifest manifest;
    QString error;
    if (TerrainPreparationManifest::load(manifestPath(routeId), &manifest, &error) &&
        manifest.routeRevision.size() > 0) {
        RoutePreparationStatus result;
        result.state = manifest.state == PreparationState::GeometryReady
            ? PreparationState::NotReady : manifest.state;
        result.progressPercent = manifest.progressPercent;
        result.stage = manifest.currentStage;
        if (result.state == PreparationState::Ready &&
            manifest.processingVersion != QLatin1String(ProcessingVersion)) {
            result.state = PreparationState::NotReady;
            result.progressPercent = 0;
            result.stage = QStringLiteral("3D update available; preparing updated geometry");
        }
        if (!manifest.validationErrors.isEmpty())
            result.error = manifest.validationErrors.constLast();
        return result;
    }
    return {};
}

bool TerrainPreparationService::isRouteReady(qint64 routeId) const
{
    QVector<TerrainMeshChunk> chunks;
    return const_cast<TerrainPreparationService *>(this)->loadSceneChunks(routeId, &chunks, nullptr);
}


bool TerrainPreparationService::loadSceneChunks(qint64 routeId,
                                                  QVector<TerrainMeshChunk> *chunks,
                                                  QString *error)
{
    if (!m_initialized && !initialize(error)) return false;
    if (!chunks || routeId <= 0) {
        if (error) *error = QStringLiteral("Route ID or output chunk collection is invalid.");
        return false;
    }
    TerrainPreparationManifest manifest;
    if (!TerrainPreparationManifest::load(manifestPath(routeId), &manifest, error) ||
        manifest.state != PreparationState::Ready ||
        manifest.processingVersion != QLatin1String(ProcessingVersion) ||
        !manifest.validateMandatoryAssets(m_rootDirectory, error)) {
        if (error && error->isEmpty()) *error = QStringLiteral("Route is not fully prepared for offline 3D.");
        return false;
    }
    QVector<const TerrainAssetRecord *> assets;
    for (const TerrainAssetRecord &asset : manifest.assets)
        if (asset.mandatory && asset.assetId.startsWith(QStringLiteral("terrain-scene-chunk-v1:")))
            assets.append(&asset);
    std::sort(assets.begin(), assets.end(), [](const TerrainAssetRecord *a, const TerrainAssetRecord *b) {
        return a->assetId < b->assetId;
    });
    QVector<TerrainMeshChunk> loaded;
    if (!assets.isEmpty()) {
        loaded.reserve(assets.size());
        for (const TerrainAssetRecord *asset : std::as_const(assets)) {
            QByteArray bytes;
            TerrainMeshChunk chunk;
            if (!m_assetCache.readAsset(asset->sha256, &bytes, error) ||
                !TerrainMeshChunkSerializer::deserialize(bytes, &chunk, error)) return false;
            loaded.append(std::move(chunk));
        }
    } else {
        const auto it = std::find_if(manifest.assets.cbegin(), manifest.assets.cend(),
            [](const TerrainAssetRecord &asset) { return asset.assetId == QStringLiteral("terrain-scene-v2"); });
        if (it == manifest.assets.cend()) {
            if (error) *error = QStringLiteral("Prepared route has no terrain scene asset.");
            return false;
        }
        QByteArray bytes;
        TerrainMesh mesh;
        if (!m_assetCache.readAsset(it->sha256, &bytes, error) ||
            !TerrainMeshSerializer::deserialize(bytes, &mesh, error) ||
            !TerrainMeshChunker::build(mesh, 512.0, &loaded, error)) return false;
    }
    if (loaded.isEmpty()) {
        if (error) *error = QStringLiteral("Prepared route contains no renderable terrain chunks.");
        return false;
    }
    *chunks = std::move(loaded);
    if (error) error->clear();
    return true;
}

bool TerrainPreparationService::loadSceneMesh(qint64 routeId, TerrainMesh *mesh,
                                                QString *error)
{
    if (!m_initialized && !initialize(error)) return false;
    if (!mesh || routeId <= 0) {
        if (error) *error = QStringLiteral("Route ID or output scene mesh is invalid.");
        return false;
    }
    TerrainPreparationManifest manifest;
    if (!TerrainPreparationManifest::load(manifestPath(routeId), &manifest, error) ||
        manifest.state != PreparationState::Ready ||
        manifest.processingVersion != QLatin1String(ProcessingVersion) ||
        !manifest.validateMandatoryAssets(m_rootDirectory, error)) {
        if (error && error->isEmpty())
            *error = QStringLiteral("Route does not have a fully validated offline 3D preparation.");
        return false;
    }
    const auto hasMandatoryAsset = [&manifest](const QString &assetId) {
        return std::any_of(manifest.assets.cbegin(), manifest.assets.cend(),
            [&](const TerrainAssetRecord &asset) {
                return asset.assetId == assetId && asset.mandatory;
            });
    };
    if (!hasMandatoryAsset(QStringLiteral("osm-feature-data-v1")) ||
        !hasMandatoryAsset(QStringLiteral("terrain-scene-v2"))) {
        if (error) *error = QStringLiteral(
            "Prepared route is missing mandatory OSM source data or its final scene asset.");
        return false;
    }
    // Prefer independently addressable chunk assets. Older route manifests
    // remain readable through the original monolithic scene record.
    QVector<const TerrainAssetRecord *> chunkAssets;
    for (const TerrainAssetRecord &asset : manifest.assets) {
        if (asset.mandatory &&
            asset.assetId.startsWith(QStringLiteral("terrain-scene-chunk-v1:")))
            chunkAssets.append(&asset);
    }
    if (!chunkAssets.isEmpty()) {
        std::sort(chunkAssets.begin(), chunkAssets.end(),
            [](const TerrainAssetRecord *a, const TerrainAssetRecord *b) {
                return a->assetId < b->assetId;
            });

        // Decode and validate the chunk set first, then allocate the final
        // compatibility mesh once. This avoids repeated QVector growth while
        // reconstructing large routes for legacy single-mesh consumers.
        QVector<TerrainMeshChunk> decodedChunks;
        decodedChunks.reserve(chunkAssets.size());
        qsizetype totalVertices = 0;
        qsizetype totalIndices = 0;
        qsizetype totalMaterials = 0;
        for (const TerrainAssetRecord *asset : std::as_const(chunkAssets)) {
            QByteArray bytes;
            TerrainMeshChunk chunk;
            if (!m_assetCache.readAsset(asset->sha256, &bytes, error) ||
                !TerrainMeshChunkSerializer::deserialize(bytes, &chunk, error))
                return false;
            if (chunk.mesh.vertices.size() >
                    static_cast<qsizetype>(std::numeric_limits<quint32>::max()) -
                        totalVertices ||
                chunk.mesh.indices.size() >
                    std::numeric_limits<qsizetype>::max() - totalIndices ||
                chunk.mesh.triangleMaterials.size() >
                    std::numeric_limits<qsizetype>::max() - totalMaterials) {
                if (error) *error = QStringLiteral(
                    "Prepared terrain chunks exceed the supported assembled mesh limits.");
                return false;
            }
            totalVertices += chunk.mesh.vertices.size();
            totalIndices += chunk.mesh.indices.size();
            totalMaterials += chunk.mesh.triangleMaterials.size();
            decodedChunks.append(std::move(chunk));
        }

        TerrainMesh assembled;
        assembled.vertices.reserve(totalVertices);
        assembled.indices.reserve(totalIndices);
        assembled.triangleMaterials.reserve(totalMaterials);
        bool firstVertex = true;
        for (const TerrainMeshChunk &chunk : std::as_const(decodedChunks)) {
            const quint32 vertexOffset = static_cast<quint32>(assembled.vertices.size());
            for (const QVector3D &localVertex : chunk.mesh.vertices) {
                const QVector3D worldVertex = localVertex + chunk.worldOrigin;
                assembled.vertices.append(worldVertex);
                if (firstVertex) {
                    assembled.minimum = worldVertex;
                    assembled.maximum = worldVertex;
                    firstVertex = false;
                } else {
                    assembled.minimum.setX(qMin(assembled.minimum.x(), worldVertex.x()));
                    assembled.minimum.setY(qMin(assembled.minimum.y(), worldVertex.y()));
                    assembled.minimum.setZ(qMin(assembled.minimum.z(), worldVertex.z()));
                    assembled.maximum.setX(qMax(assembled.maximum.x(), worldVertex.x()));
                    assembled.maximum.setY(qMax(assembled.maximum.y(), worldVertex.y()));
                    assembled.maximum.setZ(qMax(assembled.maximum.z(), worldVertex.z()));
                }
            }
            for (quint32 index : chunk.mesh.indices)
                assembled.indices.append(vertexOffset + index);
            if (!chunk.mesh.triangleMaterials.isEmpty())
                assembled.triangleMaterials.append(chunk.mesh.triangleMaterials);
        }
        if (!assembled.isValid()) {
            if (error) *error = QStringLiteral(
                "Prepared terrain chunks did not reconstruct a valid scene mesh.");
            return false;
        }
        *mesh = std::move(assembled);
        if (error) error->clear();
        return true;
    }

    const auto it = std::find_if(manifest.assets.cbegin(), manifest.assets.cend(),
        [](const TerrainAssetRecord &asset) {
            return asset.assetId == QStringLiteral("terrain-scene-v2");
        });
    if (it == manifest.assets.cend()) {
        if (error) *error = QStringLiteral("Prepared route manifest has no scene mesh asset.");
        return false;
    }
    QByteArray bytes;
    if (!m_assetCache.readAsset(it->sha256, &bytes, error) ||
        !TerrainMeshSerializer::deserialize(bytes, mesh, error)) return false;
    if (error) error->clear();
    return true;
}

void TerrainPreparationService::processNextRoute()
{
    if (!m_initialized || m_paused || m_processing || m_activeRouteId > 0) return;
    QString error;
    const qint64 routeId = m_queue.acquireNext(&error);
    if (routeId <= 0) {
        emit queueChanged(m_queue.pendingCount(), m_queue.activeRouteId(), m_queue.isPaused());
        return;
    }
    beginRoute(routeId);
}

void TerrainPreparationService::beginRoute(qint64 routeId)
{
    m_activeRouteId = routeId;
    m_activeTiles.clear();
    m_activeElevationRaster = {};
    m_activeBaseSceneMesh = {};
    m_gpxDemMismatchCount = 0;
    m_taskKeys.clear();
    m_taskReceivedBytes.clear();
    m_taskTotalBytes.clear();
    m_totalTiles = 0;
    m_completedTiles = 0;
    m_processing = true;

    QString error;
    if (!m_routeRepository->routeById(routeId, &m_activeRoute, &error) ||
        !m_activeRoute.isValid()) {
        failActiveRoute(error.isEmpty() ? QStringLiteral("Route is invalid.") : error);
        return;
    }

    const QString revision = routeRevision(m_activeRoute);
    const bool loadedManifest = TerrainPreparationManifest::load(
        manifestPath(routeId), &m_activeManifest, nullptr);
    const bool sameRevision = loadedManifest &&
        m_activeManifest.routeRevision == revision &&
        m_activeManifest.processingVersion == QLatin1String(ProcessingVersion);

    if (sameRevision && m_activeManifest.state == PreparationState::Ready) {
        TerrainMesh cachedScene;
        if (loadSceneMesh(routeId, &cachedScene, nullptr)) {
            m_queue.complete(routeId, nullptr);
            m_activeRouteId = 0;
            m_processing = false;
            RoutePreparationStatus ready{PreparationState::Ready, 100,
                                         QStringLiteral("3D Ready"), {}};
            m_statusByRoute.insert(routeId, ready);
            publishStatus(routeId, ready);
            emit routeReady(routeId);
            processNextRoute();
            return;
        }
    }

    if (!sameRevision) {
        m_assetCache.removeRouteReferences(routeId, nullptr);
        m_activeManifest = {};
        m_activeManifest.routeId = routeId;
        m_activeManifest.routeRevision = revision;
        m_activeManifest.processingVersion = QString::fromLatin1(ProcessingVersion);
        m_activeManifest.corridorWidthMeters = RouteCorridorHalfWidthMeters;
    } else {
        // Rebuild an invalid or interrupted scene while reusing verified tile assets.
        m_activeManifest.assets.erase(
            std::remove_if(m_activeManifest.assets.begin(), m_activeManifest.assets.end(),
                [](const TerrainAssetRecord &asset) {
                    return asset.assetId == QStringLiteral("terrain-scene-v2") ||
                           asset.assetId == QStringLiteral("osm-feature-data-v1") ||
                           asset.assetId == QStringLiteral("osm-scene-v1") ||
                           asset.assetId.startsWith(QStringLiteral("terrain-scene-chunk-v1:"));
                }), m_activeManifest.assets.end());
        m_assetCache.removeRouteReferences(routeId, nullptr);
    }

    m_activeManifest.state = PreparationState::Preparing;
    m_activeManifest.currentStage = QStringLiteral("Discovering terrain coverage");
    m_activeManifest.progressPercent = 5;
    m_activeManifest.validationErrors.clear();
    m_activeManifest.updatedAt = QDateTime::currentDateTimeUtc();
    if (!m_activeManifest.saveAtomically(manifestPath(routeId), &error)) {
        failActiveRoute(error);
        return;
    }

    TerrainCoveragePlan plan;
    // Prefer native Copernicus geocells whenever the complete padded corridor
    // can be represented by a bounded geographic mosaic. Oversized or invalid
    // plans fall back to complete Terrarium coverage.
    const bool copernicusPlanAvailable =
        TerrainCoveragePlanner::build(m_activeRoute, RouteCorridorHalfWidthMeters,
                                      0, *m_copernicus, &plan, nullptr) &&
        !plan.elevationTiles.isEmpty() &&
        plan.elevationTiles.size() <= MaximumCopernicusGeocellsPerRoute;
    if (copernicusPlanAvailable) {
        m_activeProvider = m_copernicus;
    } else {
        m_activeProvider = m_terrarium;
        if (!TerrainCoveragePlanner::build(m_activeRoute, RouteCorridorHalfWidthMeters,
                                           TerrariumPreparationZoom, *m_terrarium,
                                           &plan, &error)) {
            failActiveRoute(error);
            return;
        }
    }
    if (!startTerrainPlan(plan, &error)) failActiveRoute(error);
}


bool TerrainPreparationService::startTerrainPlan(const TerrainCoveragePlan &plan,
                                                   QString *error)
{
    if (!m_activeProvider || !plan.isValid()) {
        if (error) *error = QStringLiteral("Terrain provider or coverage plan is invalid.");
        return false;
    }
    m_activeCoverageBounds = plan.bounds;
    m_activeManifest.hasCorridorBounds = true;
    m_activeManifest.corridorWestLongitude = plan.bounds.westLongitude;
    m_activeManifest.corridorEastLongitude = plan.bounds.eastLongitude;
    m_activeManifest.corridorSouthLatitude = plan.bounds.southLatitude;
    m_activeManifest.corridorNorthLatitude = plan.bounds.northLatitude;
    m_totalTiles = plan.elevationTiles.size();
    m_completedTiles = 0;
    if (m_totalTiles <= 0 || !loadCachedTiles(plan.elevationTiles)) {
        if (error) *error = QStringLiteral("Cached terrain assets could not be decoded.");
        return false;
    }

    m_activeManifest.currentStage =
        m_activeProvider->providerId() == QLatin1String("copernicus-glo30")
            ? QStringLiteral("Downloading Copernicus GLO-30 COG geocells")
            : QStringLiteral("Downloading Terrarium fallback elevation tiles");
    m_activeManifest.progressPercent = 10 + (m_completedTiles * 60 / m_totalTiles);
    m_activeManifest.updatedAt = QDateTime::currentDateTimeUtc();
    if (!m_activeManifest.saveAtomically(manifestPath(m_activeRouteId), error))
        return false;
    RoutePreparationStatus preparing;
    preparing.state = PreparationState::Preparing;
    preparing.progressPercent = m_activeManifest.progressPercent;
    preparing.stage = m_activeManifest.currentStage;
    m_statusByRoute.insert(m_activeRouteId, preparing);
    publishStatus(m_activeRouteId, preparing);

    if (m_completedTiles == m_totalTiles) {
        buildActiveRoute();
        if (error) error->clear();
        return true;
    }

    const QString incomingDirectory =
        QDir(m_rootDirectory).filePath(QStringLiteral("incoming"));
    if (!QDir().mkpath(incomingDirectory)) {
        if (error) *error = QStringLiteral("Could not create terrain download staging directory.");
        return false;
    }
    for (const TerrainTileKey &key : plan.elevationTiles) {
        const bool loaded = std::any_of(m_activeTiles.cbegin(), m_activeTiles.cend(),
            [&](const TerrainTileData &tile) { return tile.key == key; });
        if (loaded) continue;
        const QString taskId = taskIdForTile(key);
        const QString suffix = m_activeProvider->providerId() ==
            QLatin1String("copernicus-glo30") ? QStringLiteral(".tif")
                                              : QStringLiteral(".png");
        TerrainTileDownload task;
        task.taskId = taskId;
        task.provider = m_activeProvider;
        task.tileKey = key;
        task.destinationPath = QDir(incomingDirectory).filePath(taskId + suffix);
        task.maximumRetries = 3;
        m_taskKeys.insert(taskId, key);
        if (!m_downloader.enqueue(task, error)) return false;
    }
    emit queueChanged(m_queue.pendingCount(), m_queue.activeRouteId(), m_queue.isPaused());
    if (error) error->clear();
    return true;
}

bool TerrainPreparationService::fallbackToTerrarium(const QString &reason)
{
    if (!m_activeProvider ||
        m_activeProvider->providerId() != QLatin1String("copernicus-glo30"))
        return false;

    m_downloader.cancelAll();
    m_taskKeys.clear();
    m_taskReceivedBytes.clear();
    m_taskTotalBytes.clear();
    m_activeTiles.clear();
    m_activeProvider = m_terrarium;
    TerrainCoveragePlan fallbackPlan;
    QString error;
    if (!TerrainCoveragePlanner::build(m_activeRoute, RouteCorridorHalfWidthMeters,
                                       TerrariumPreparationZoom, *m_terrarium,
                                       &fallbackPlan, &error)) {
        failActiveRoute(QStringLiteral("Copernicus GLO-30 failed (%1); Terrarium fallback planning failed (%2).")
                            .arg(reason, error));
        return true;
    }
    RoutePreparationStatus fallbackStatus;
    fallbackStatus.state = PreparationState::Preparing;
    fallbackStatus.progressPercent = 8;
    fallbackStatus.stage = QStringLiteral("Copernicus unavailable; switching to Terrarium: %1")
                               .arg(reason);
    m_statusByRoute.insert(m_activeRouteId, fallbackStatus);
    publishStatus(m_activeRouteId, fallbackStatus);
    if (!startTerrainPlan(fallbackPlan, &error))
        failActiveRoute(QStringLiteral("Copernicus GLO-30 failed (%1); Terrarium fallback failed (%2).")
                            .arg(reason, error));
    return true;
}

bool TerrainPreparationService::loadCachedTiles(
    const QVector<TerrainTileKey> &expectedKeys)
{
    m_activeTiles.clear();
    m_completedTiles = 0;
    if (!m_assetCache.removeRouteReferences(m_activeRouteId, nullptr)) return false;
    QVector<TerrainAssetRecord> retainedAssets;
    for (const TerrainTileKey &key : expectedKeys) {
        const QString expectedId = tileAssetId(key);
        const auto asset = std::find_if(m_activeManifest.assets.cbegin(),
            m_activeManifest.assets.cend(), [&](const TerrainAssetRecord &record) {
                return record.assetId == expectedId && record.mandatory;
            });
        if (asset == m_activeManifest.assets.cend()) continue;

        QByteArray bytes;
        if (!m_assetCache.readAsset(asset->sha256, &bytes, nullptr)) continue;
        ElevationRaster raster;
        if (!m_activeProvider->decodeTile(bytes, key, &raster, nullptr)) continue;
        m_activeTiles.append({key, raster});
        TerrainAssetRecord retained = *asset;
        retained.hasGeographicCoverage = true;
        retained.westLongitude = raster.westLongitude;
        retained.eastLongitude = raster.eastLongitude;
        retained.southLatitude = raster.southLatitude;
        retained.northLatitude = raster.northLatitude;
        retainedAssets.append(retained);
        if (!m_assetCache.addRouteReference(m_activeRouteId, asset->sha256, nullptr))
            return false;
        ++m_completedTiles;
    }
    m_activeManifest.assets = std::move(retainedAssets);
    return true;
}

void TerrainPreparationService::onTileDownloaded(const QString &taskId,
                                                  const QString &path,
                                                  const QString &downloadSha256,
                                                  qint64 sizeBytes)
{
    Q_UNUSED(downloadSha256);
    Q_UNUSED(sizeBytes);
    if (!m_taskKeys.contains(taskId) || m_activeRouteId <= 0) return;
    const TerrainTileKey key = m_taskKeys.take(taskId);
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        failActiveRoute(file.errorString());
        return;
    }
    const QByteArray bytes = file.readAll();
    file.close();
    QFile::remove(path);

    ElevationRaster raster;
    QString error;
    if (!m_activeProvider || !m_activeProvider->decodeTile(bytes, key, &raster, &error)) {
        if (fallbackToTerrarium(error)) return;
        failActiveRoute(error);
        return;
    }
    TerrainAssetMetadata metadata;
    metadata.providerId = m_activeProvider->providerId();
    metadata.datasetId = m_activeProvider->datasetId();
    metadata.licenceUrl = m_activeProvider->licenceUrl();
    metadata.attribution = m_activeProvider->attribution();
    QString sha256;
    QString relativePath;
    if (!m_assetCache.storeAsset(bytes, metadata, &sha256, &relativePath, &error) ||
        !m_assetCache.addRouteReference(m_activeRouteId, sha256, &error)) {
        failActiveRoute(error);
        return;
    }
    TerrainAssetRecord asset;
    asset.assetId = tileAssetId(key);
    asset.relativePath = relativePath;
    asset.sha256 = sha256;
    asset.sizeBytes = bytes.size();
    asset.providerId = metadata.providerId;
    asset.datasetId = metadata.datasetId;
    asset.licenceUrl = metadata.licenceUrl;
    asset.attribution = metadata.attribution;
    asset.nativeResolutionMeters = raster.nativeResolutionMeters;
    asset.hasGeographicCoverage = true;
    asset.westLongitude = raster.westLongitude;
    asset.eastLongitude = raster.eastLongitude;
    asset.southLatitude = raster.southLatitude;
    asset.northLatitude = raster.northLatitude;
    replaceAsset(&m_activeManifest, asset);
    m_activeTiles.append({key, raster});
    ++m_completedTiles;

    m_activeManifest.currentStage = QStringLiteral("Downloading missing elevation tiles");
    m_activeManifest.progressPercent = 10 + (m_completedTiles * 60 / qMax(1, m_totalTiles));
    m_activeManifest.updatedAt = QDateTime::currentDateTimeUtc();
    m_activeManifest.saveAtomically(manifestPath(m_activeRouteId), nullptr);
    RoutePreparationStatus status;
    status.state = PreparationState::Preparing;
    status.progressPercent = m_activeManifest.progressPercent;
    status.stage = m_activeManifest.currentStage;
    m_statusByRoute.insert(m_activeRouteId, status);
    publishStatus(m_activeRouteId, status);
    if (!m_paused && m_completedTiles >= m_totalTiles && m_taskKeys.isEmpty())
        buildActiveRoute();
}

void TerrainPreparationService::onTileFailed(const QString &taskId,
                                              const QString &reason)
{
    qWarning().noquote() << QStringLiteral("[TERRAIN] Elevation task failed route=%1 task=%2 provider=%3 reason=%4")
                              .arg(m_activeRouteId).arg(taskId)
                              .arg(m_activeProvider ? m_activeProvider->providerId() : QStringLiteral("unknown"),
                                   reason);
    if (!m_taskKeys.contains(taskId)) return;
    m_taskKeys.remove(taskId);
    if (fallbackToTerrarium(reason)) return;
    failActiveRoute(reason);
}

void TerrainPreparationService::onTileProgress(const QString &taskId,
                                                qint64 received, qint64 total)
{
    if (!m_taskKeys.contains(taskId) || m_activeRouteId <= 0) return;
    m_taskReceivedBytes.insert(taskId, qMax<qint64>(0, received));
    if (total > 0) m_taskTotalBytes.insert(taskId, total);

    double partialTileCount = 0.0;
    for (auto it = m_taskKeys.cbegin(); it != m_taskKeys.cend(); ++it) {
        const qint64 expectedBytes = m_taskTotalBytes.value(it.key(), 0);
        if (expectedBytes > 0) {
            partialTileCount += qBound(0.0,
                static_cast<double>(m_taskReceivedBytes.value(it.key(), 0)) /
                    static_cast<double>(expectedBytes), 1.0);
        }
    }
    const double completedWork = static_cast<double>(m_completedTiles) + partialTileCount;
    const int progress = 10 + static_cast<int>(60.0 * completedWork /
                                                qMax(1, m_totalTiles));
    if (progress <= m_activeManifest.progressPercent) return;
    m_activeManifest.progressPercent = qMin(70, progress);
    m_activeManifest.updatedAt = QDateTime::currentDateTimeUtc();
    m_activeManifest.saveAtomically(manifestPath(m_activeRouteId), nullptr);
    RoutePreparationStatus downloading;
    downloading.state = PreparationState::Preparing;
    downloading.progressPercent = m_activeManifest.progressPercent;
    downloading.stage = QStringLiteral("Downloading missing elevation tiles");
    m_statusByRoute.insert(m_activeRouteId, downloading);
    publishStatus(m_activeRouteId, downloading);
}

void TerrainPreparationService::buildActiveRoute()
{
    if (m_activeRouteId <= 0 || !m_processing || m_buildingScene) return;
    m_buildingScene = true;
    m_activeManifest.currentStage = QStringLiteral("Building terrain and road geometry");
    m_activeManifest.progressPercent = 82;
    m_activeManifest.updatedAt = QDateTime::currentDateTimeUtc();
    m_activeManifest.saveAtomically(manifestPath(m_activeRouteId), nullptr);
    RoutePreparationStatus building;
    building.state = PreparationState::Preparing;
    building.progressPercent = 82;
    building.stage = m_activeManifest.currentStage;
    publishStatus(m_activeRouteId, building);

    const qint64 routeId = m_activeRouteId;
    const bool useCopernicusMosaic = m_activeProvider &&
        m_activeProvider->providerId() == QLatin1String("copernicus-glo30");
    const GeographicBounds coverageBounds = m_activeCoverageBounds;
    const quint64 generation = ++m_processingGeneration;
    GpxRoute route = m_activeRoute;
    QVector<TerrainTileData> tiles = std::move(m_activeTiles);
    m_activeTiles.clear();
    TerrainRouteBuildOptions options;
    // Choose an adaptive stride that preserves high terrain detail (~30-60 m on
    // typical routes instead of ~480 m slabs) within a bounded grid budget.
    options.terrainSampleStride = 0; // 0 = auto-select in buildFromRaster/build
    options.road.pavedWidthMeters = 4.6;
    options.road.twoWay = true;
    options.road.subdivideCurves = true;
    options.road.curveSampleSpacingMeters = 2.5;
    options.road.roadLiftMeters = 0.26;
    options.road.buildShoulders = true;
    options.road.shoulderWidthMeters = 0.55;
    options.road.buildEdgeLines = true;
    options.road.buildMarkings = true;
    options.road.buildDitches = true;
    options.road.ditchWidthMeters = 0.65;
    options.road.useSurfaceMaterials = true;
    QPointer<TerrainPreparationService> guard(this);

    m_processingPool.start(QRunnable::create(
        [guard, routeId, generation, useCopernicusMosaic, coverageBounds,
         route = std::move(route), tiles = std::move(tiles), options]() mutable {
            TerrainRouteBuildResult result;
            QString error;
            bool success = false;
            if (useCopernicusMosaic) {
                ElevationRaster geographicMosaic;
                success = GeographicElevationMosaicBuilder::build(
                    tiles, coverageBounds, &geographicMosaic, nullptr, &error) &&
                    TerrainRouteProcessor::buildFromRaster(
                        route, geographicMosaic, options, &result, &error);
            } else {
                success = TerrainRouteProcessor::build(
                    route, tiles, options, &result, &error);
            }
            QByteArray sceneBytes;
            int mismatchCount = 0;
            ElevationRaster elevationRaster;
            if (success) {
                mismatchCount = result.gpxDemMismatchCount;
                elevationRaster = result.elevationMosaic;
                success = TerrainMeshSerializer::serialize(
                    result.sceneMesh, &sceneBytes, &error);
            }
            if (!guard) return;
            QMetaObject::invokeMethod(guard.data(),
                [guard, routeId, generation, success,
                 sceneBytes = std::move(sceneBytes), mismatchCount,
                 elevationRaster = std::move(elevationRaster),
                 error = std::move(error)]() mutable {
                    if (!guard || guard->m_activeRouteId != routeId ||
                        guard->m_processingGeneration != generation) return;
                    guard->finishActiveRouteBuild(
                        success, std::move(sceneBytes), mismatchCount,
                        std::move(elevationRaster), error);
                }, Qt::QueuedConnection);
        }));
}

void TerrainPreparationService::finishActiveRouteBuild(
    bool success, QByteArray sceneBytes, int gpxDemMismatchCount,
    ElevationRaster elevationRaster, const QString &buildError)
{
    m_buildingScene = false;
    if (m_activeRouteId <= 0) return;
    if (!success) {
        if (fallbackToTerrarium(buildError)) return;
        failActiveRoute(buildError);
        return;
    }

    QString error;
    if (!elevationRaster.isValid() ||
        !TerrainMeshSerializer::deserialize(sceneBytes, &m_activeBaseSceneMesh, &error)) {
        failActiveRoute(error.isEmpty()
            ? QStringLiteral("Terrain build did not return a valid elevation raster.")
            : error);
        return;
    }
    m_activeElevationRaster = std::move(elevationRaster);
    m_gpxDemMismatchCount = gpxDemMismatchCount;
    m_activeManifest.state = PreparationState::GeometryReady;
    m_activeManifest.currentStage = QStringLiteral(
        "Terrain and GPX road geometry ready; acquiring OpenStreetMap scenery");
    m_activeManifest.progressPercent = 84;
    m_activeManifest.updatedAt = QDateTime::currentDateTimeUtc();
    if (!m_activeManifest.saveAtomically(manifestPath(m_activeRouteId), &error)) {
        failActiveRoute(error);
        return;
    }
    startOsmFeaturePreparation();
}

void TerrainPreparationService::startOsmFeaturePreparation()
{
    if (m_activeRouteId <= 0 || !m_activeElevationRaster.isValid() ||
        !m_activeBaseSceneMesh.isValid() || m_osmDownloader.isActive()) return;
    const QStringList queries = OsmFeatureParser::queriesForBounds(m_activeCoverageBounds);
    if (queries.isEmpty()) {
        failActiveRoute(QStringLiteral(
            "OpenStreetMap corridor could not be split into a bounded set of Overpass queries."));
        return;
    }
    m_activeManifest.state = PreparationState::Preparing;
    m_activeManifest.currentStage = QStringLiteral(
        "Downloading OpenStreetMap buildings, water, vegetation and landmarks (%1 query cells)")
        .arg(queries.size());
    m_activeManifest.progressPercent = 85;
    m_activeManifest.updatedAt = QDateTime::currentDateTimeUtc();
    QString error;
    if (!m_activeManifest.saveAtomically(manifestPath(m_activeRouteId), &error)) {
        failActiveRoute(error);
        return;
    }
    RoutePreparationStatus preparing;
    preparing.state = PreparationState::Preparing;
    preparing.progressPercent = 85;
    preparing.stage = m_activeManifest.currentStage;
    m_statusByRoute.insert(m_activeRouteId, preparing);
    publishStatus(m_activeRouteId, preparing);
    m_osmDownloader.start(queries);
    if (m_paused) m_osmDownloader.pause();
}

void TerrainPreparationService::onOsmProgress(int completedQueries, int totalQueries)
{
    if (m_activeRouteId <= 0 || totalQueries <= 0) return;
    const int progress = 85 + (completedQueries * 5 / totalQueries);
    m_activeManifest.progressPercent = qBound(85, progress, 90);
    m_activeManifest.updatedAt = QDateTime::currentDateTimeUtc();
    m_activeManifest.saveAtomically(manifestPath(m_activeRouteId), nullptr);
    RoutePreparationStatus preparing;
    preparing.state = PreparationState::Preparing;
    preparing.progressPercent = m_activeManifest.progressPercent;
    preparing.stage = QStringLiteral("Downloading OpenStreetMap scenery (%1/%2 query cells)")
                          .arg(completedQueries).arg(totalQueries);
    m_statusByRoute.insert(m_activeRouteId, preparing);
    publishStatus(m_activeRouteId, preparing);
}

void TerrainPreparationService::onOsmFailed(const QString &reason)
{
    qCritical().noquote() << QStringLiteral("[TERRAIN] OpenStreetMap scenery acquisition failed route=%1 reason=%2")
                              .arg(m_activeRouteId).arg(reason);
    if (m_activeRouteId <= 0) return;
    failActiveRoute(reason);
}

void TerrainPreparationService::onOsmDownloaded(const QByteArray &mergedJson)
{
    if (m_activeRouteId <= 0 || mergedJson.isEmpty()) return;
    QString error;
    TerrainAssetMetadata osmMetadata;
    osmMetadata.providerId = QStringLiteral("openstreetmap-overpass");
    osmMetadata.datasetId = QStringLiteral("OpenStreetMap route corridor features");
    osmMetadata.licenceUrl = QStringLiteral("https://www.openstreetmap.org/copyright");
    osmMetadata.attribution = QStringLiteral("© OpenStreetMap contributors");
    QString osmHash, osmPath;
    if (!m_assetCache.storeAsset(mergedJson, osmMetadata, &osmHash, &osmPath, &error) ||
        !m_assetCache.addRouteReference(m_activeRouteId, osmHash, &error)) {
        failActiveRoute(error);
        return;
    }
    TerrainAssetRecord osmAsset;
    osmAsset.assetId = QStringLiteral("osm-feature-data-v1");
    osmAsset.relativePath = osmPath;
    osmAsset.sha256 = osmHash;
    osmAsset.sizeBytes = mergedJson.size();
    osmAsset.providerId = osmMetadata.providerId;
    osmAsset.datasetId = osmMetadata.datasetId;
    osmAsset.licenceUrl = osmMetadata.licenceUrl;
    osmAsset.attribution = osmMetadata.attribution;
    osmAsset.hasGeographicCoverage = true;
    osmAsset.westLongitude = m_activeCoverageBounds.westLongitude;
    osmAsset.eastLongitude = m_activeCoverageBounds.eastLongitude;
    osmAsset.southLatitude = m_activeCoverageBounds.southLatitude;
    osmAsset.northLatitude = m_activeCoverageBounds.northLatitude;
    osmAsset.mandatory = true;
    replaceAsset(&m_activeManifest, osmAsset);

    m_activeManifest.currentStage = QStringLiteral("Parsing OSM and building scenery geometry");
    m_activeManifest.progressPercent = 91;
    m_activeManifest.updatedAt = QDateTime::currentDateTimeUtc();
    if (!m_activeManifest.saveAtomically(manifestPath(m_activeRouteId), &error)) {
        failActiveRoute(error);
        return;
    }

    m_buildingScene = true;
    const qint64 routeId = m_activeRouteId;
    const quint64 generation = ++m_processingGeneration;
    const GpxRoute route = m_activeRoute;
    const ElevationRaster terrain = m_activeElevationRaster;
    const TerrainMesh baseScene = m_activeBaseSceneMesh;
    QPointer<TerrainPreparationService> guard(this);
    m_processingPool.start(QRunnable::create(
        [guard, routeId, generation, route, terrain, baseScene, mergedJson]() mutable {
            OsmFeatureSet features;
            OsmSceneBuildDiagnostics diagnostics;
            TerrainMesh overlay;
            TerrainMesh finalScene;
            QByteArray overlayBytes;
            QByteArray finalBytes;
            QString buildError;
            bool success = OsmFeatureParser::parse(mergedJson, &features, &buildError) &&
                OsmSceneBuilder::build(features, terrain, route, &overlay,
                                       &diagnostics, &buildError, &baseScene) &&
                TerrainSceneBuilder::append(baseScene, overlay, &finalScene, &buildError);
            if (success && !overlay.vertices.isEmpty())
                success = TerrainMeshSerializer::serialize(overlay, &overlayBytes, &buildError);
            if (success)
                success = TerrainMeshSerializer::serialize(finalScene, &finalBytes, &buildError);
            if (!guard) return;
            QMetaObject::invokeMethod(guard.data(),
                [guard, routeId, generation, success,
                 overlayBytes = std::move(overlayBytes),
                 finalBytes = std::move(finalBytes), diagnostics,
                 featureCount = features.features.size(),
                 buildError = std::move(buildError)]() mutable {
                    if (!guard || guard->m_activeRouteId != routeId ||
                        guard->m_processingGeneration != generation) return;
                    guard->finishOsmSceneBuild(
                        success, std::move(overlayBytes), std::move(finalBytes),
                        diagnostics, featureCount, buildError);
                }, Qt::QueuedConnection);
        }));
}

void TerrainPreparationService::finishOsmSceneBuild(
    bool success, QByteArray overlayBytes, QByteArray finalSceneBytes,
    const OsmSceneBuildDiagnostics &diagnostics, int featureCount,
    const QString &buildError)
{
    m_buildingScene = false;
    if (m_activeRouteId <= 0) return;
    if (!success) {
        failActiveRoute(buildError);
        return;
    }

    QString error;
    if (!overlayBytes.isEmpty()) {
        TerrainAssetMetadata overlayMetadata;
        overlayMetadata.providerId = QStringLiteral("openstreetmap-overpass");
        overlayMetadata.datasetId = QStringLiteral("osm-scene-v1");
        overlayMetadata.licenceUrl = QStringLiteral("https://www.openstreetmap.org/copyright");
        overlayMetadata.attribution = QStringLiteral("© OpenStreetMap contributors");
        QString overlayHash, overlayPath;
        if (!m_assetCache.storeAsset(overlayBytes, overlayMetadata,
                                     &overlayHash, &overlayPath, &error) ||
            !m_assetCache.addRouteReference(m_activeRouteId, overlayHash, &error)) {
            failActiveRoute(error);
            return;
        }
        TerrainAssetRecord overlayAsset;
        overlayAsset.assetId = QStringLiteral("osm-scene-v1");
        overlayAsset.relativePath = overlayPath;
        overlayAsset.sha256 = overlayHash;
        overlayAsset.sizeBytes = overlayBytes.size();
        overlayAsset.providerId = overlayMetadata.providerId;
        overlayAsset.datasetId = overlayMetadata.datasetId;
        overlayAsset.licenceUrl = overlayMetadata.licenceUrl;
        overlayAsset.attribution = overlayMetadata.attribution;
        overlayAsset.hasGeographicCoverage = true;
        overlayAsset.westLongitude = m_activeCoverageBounds.westLongitude;
        overlayAsset.eastLongitude = m_activeCoverageBounds.eastLongitude;
        overlayAsset.southLatitude = m_activeCoverageBounds.southLatitude;
        overlayAsset.northLatitude = m_activeCoverageBounds.northLatitude;
        overlayAsset.mandatory = true;
        replaceAsset(&m_activeManifest, overlayAsset);
    }

    TerrainAssetMetadata sceneMetadata;
    sceneMetadata.providerId = QStringLiteral("kinetiqo");
    sceneMetadata.datasetId = QStringLiteral("terrain-scene-v2");
    sceneMetadata.licenceUrl = QStringLiteral("https://kinetiqo.org");
    sceneMetadata.attribution = QStringLiteral(
        "Derived terrain and GPX road geometry with © OpenStreetMap contributors scenery.");
    QString sceneHash, scenePath;
    if (!m_assetCache.storeAsset(finalSceneBytes, sceneMetadata, &sceneHash, &scenePath, &error) ||
        !m_assetCache.addRouteReference(m_activeRouteId, sceneHash, &error)) {
        failActiveRoute(error);
        return;
    }
    TerrainAssetRecord sceneAsset;
    sceneAsset.assetId = QStringLiteral("terrain-scene-v2");
    sceneAsset.relativePath = scenePath;
    sceneAsset.sha256 = sceneHash;
    sceneAsset.sizeBytes = finalSceneBytes.size();
    sceneAsset.providerId = sceneMetadata.providerId;
    sceneAsset.datasetId = sceneMetadata.datasetId;
    sceneAsset.licenceUrl = sceneMetadata.licenceUrl;
    sceneAsset.attribution = sceneMetadata.attribution;
    sceneAsset.hasGeographicCoverage = true;
    sceneAsset.westLongitude = m_activeCoverageBounds.westLongitude;
    sceneAsset.eastLongitude = m_activeCoverageBounds.eastLongitude;
    sceneAsset.southLatitude = m_activeCoverageBounds.southLatitude;
    sceneAsset.northLatitude = m_activeCoverageBounds.northLatitude;
    sceneAsset.mandatory = true;
    replaceAsset(&m_activeManifest, sceneAsset);

    // Persist the completed scene as deterministic 512 m spatial chunks.
    // Keep the monolithic asset for older readers and recovery compatibility.
    TerrainMesh finalSceneMesh;
    QVector<TerrainMeshChunk> sceneChunks;
    if (!TerrainMeshSerializer::deserialize(finalSceneBytes, &finalSceneMesh, &error) ||
        !TerrainMeshChunker::build(finalSceneMesh, 512.0, &sceneChunks, &error)) {
        failActiveRoute(error.isEmpty()
            ? QStringLiteral("Could not partition the completed 3D scene into cache chunks.")
            : error);
        return;
    }
    for (const TerrainMeshChunk &chunk : std::as_const(sceneChunks)) {
        QByteArray chunkBytes;
        if (!TerrainMeshChunkSerializer::serialize(chunk, &chunkBytes, &error)) {
            failActiveRoute(error);
            return;
        }
        TerrainAssetMetadata chunkMetadata;
        chunkMetadata.providerId = QStringLiteral("kinetiqo");
        chunkMetadata.datasetId = QStringLiteral("terrain-scene-chunk-v1");
        chunkMetadata.licenceUrl = QStringLiteral("https://kinetiqo.org");
        chunkMetadata.attribution = sceneMetadata.attribution;
        QString chunkHash, chunkPath;
        if (!m_assetCache.storeAsset(chunkBytes, chunkMetadata, &chunkHash, &chunkPath, &error) ||
            !m_assetCache.addRouteReference(m_activeRouteId, chunkHash, &error)) {
            failActiveRoute(error);
            return;
        }
        TerrainAssetRecord chunkAsset;
        chunkAsset.assetId = QStringLiteral("terrain-scene-chunk-v1:%1:%2")
            .arg(chunk.column).arg(chunk.row);
        chunkAsset.relativePath = chunkPath;
        chunkAsset.sha256 = chunkHash;
        chunkAsset.sizeBytes = chunkBytes.size();
        chunkAsset.providerId = chunkMetadata.providerId;
        chunkAsset.datasetId = chunkMetadata.datasetId;
        chunkAsset.licenceUrl = chunkMetadata.licenceUrl;
        chunkAsset.attribution = chunkMetadata.attribution;
        chunkAsset.mandatory = true;
        replaceAsset(&m_activeManifest, chunkAsset);
    }
    qInfo() << "[TERRAIN] Persisted route scene as" << sceneChunks.size()
            << "content-addressed 512 m chunks for route" << m_activeRouteId;

    const auto hasMandatoryAsset = [this](const QString &assetId) {
        return std::any_of(m_activeManifest.assets.cbegin(), m_activeManifest.assets.cend(),
            [&](const TerrainAssetRecord &asset) {
                return asset.assetId == assetId && asset.mandatory;
            });
    };
    if (!hasMandatoryAsset(QStringLiteral("osm-feature-data-v1")) ||
        !hasMandatoryAsset(QStringLiteral("terrain-scene-v2")) ||
        (!overlayBytes.isEmpty() && !hasMandatoryAsset(QStringLiteral("osm-scene-v1")))) {
        failActiveRoute(QStringLiteral(
            "A mandatory OSM source, scenery overlay or final scene asset is missing."));
        return;
    }
    m_activeManifest.currentStage = QStringLiteral("Validating mandatory offline terrain and OSM assets");
    m_activeManifest.progressPercent = 96;
    m_activeManifest.updatedAt = QDateTime::currentDateTimeUtc();
    m_activeManifest.state = PreparationState::Ready;
    TerrainMesh verifiedFinalScene;
    if (!TerrainMeshSerializer::deserialize(finalSceneBytes, &verifiedFinalScene, &error) ||
        !m_activeManifest.validateMandatoryAssets(m_rootDirectory, &error)) {
        failActiveRoute(error);
        return;
    }
    m_activeManifest.currentStage = QStringLiteral("3D Ready");
    m_activeManifest.progressPercent = 100;
    m_activeManifest.updatedAt = QDateTime::currentDateTimeUtc();
    if (!m_activeManifest.saveAtomically(manifestPath(m_activeRouteId), &error)) {
        failActiveRoute(error);
        return;
    }

    QList<qint64> invalidatedRoutes;
    if (!m_assetCache.evictToLimit(DefaultTerrainCacheLimitBytes,
                                   {m_activeRouteId}, &invalidatedRoutes, &error)) {
        qWarning() << "[TERRAIN] Cache eviction warning:" << error;
    }
    for (qint64 invalidatedRouteId : invalidatedRoutes) {
        QFile::remove(manifestPath(invalidatedRouteId));
        RoutePreparationStatus invalidated;
        invalidated.state = PreparationState::NotReady;
        invalidated.stage = QStringLiteral("Cached terrain was evicted");
        m_statusByRoute.insert(invalidatedRouteId, invalidated);
        publishStatus(invalidatedRouteId, invalidated);
    }

    const qint64 finishedRouteId = m_activeRouteId;
    const int mismatchCount = m_gpxDemMismatchCount;
    m_queue.complete(finishedRouteId, nullptr);
    m_activeRouteId = 0;
    m_activeRoute = {};
    m_activeTiles.clear();
    m_activeElevationRaster = {};
    m_activeBaseSceneMesh = {};
    m_gpxDemMismatchCount = 0;
    m_taskKeys.clear();
    m_taskReceivedBytes.clear();
    m_taskTotalBytes.clear();
    m_totalTiles = 0;
    m_completedTiles = 0;
    m_processing = false;

    RoutePreparationStatus ready;
    ready.state = PreparationState::Ready;
    ready.progressPercent = 100;
    ready.stage = QStringLiteral("3D Ready");
    if (mismatchCount > 0) {
        ready.error = QStringLiteral("%1 GPX/DEM elevation mismatches require review.")
                          .arg(mismatchCount);
    }
    ready.stage += QStringLiteral(" — %1 OSM features (%2 buildings, %3 water, %4 vegetation, %5 landmarks)")
                       .arg(featureCount).arg(diagnostics.buildings)
                       .arg(diagnostics.waterFeatures).arg(diagnostics.vegetationAreas)
                       .arg(diagnostics.landmarks);
    m_statusByRoute.insert(finishedRouteId, ready);
    publishStatus(finishedRouteId, ready);
    emit routeReady(finishedRouteId);
    emit queueChanged(m_queue.pendingCount(), m_queue.activeRouteId(), m_queue.isPaused());
    processNextRoute();
}

void TerrainPreparationService::failActiveRoute(const QString &reason)
{
    if (m_activeRouteId <= 0) return;
    qCritical().noquote() << QStringLiteral("[TERRAIN] Route preparation failed route=%1 stage=%2 progress=%3 reason=%4")
                              .arg(m_activeRouteId).arg(m_activeManifest.currentStage)
                              .arg(m_activeManifest.progressPercent).arg(reason);
    const qint64 failedRouteId = m_activeRouteId;
    ++m_processingGeneration;
    m_processingPool.clear();
    m_buildingScene = false;
    m_activeManifest.state = PreparationState::Failed;
    m_activeManifest.currentStage = QStringLiteral("Preparation failed");
    m_activeManifest.validationErrors.append(reason);
    m_activeManifest.updatedAt = QDateTime::currentDateTimeUtc();
    m_activeManifest.saveAtomically(manifestPath(failedRouteId), nullptr);
    m_queue.fail(failedRouteId, nullptr);
    m_downloader.cancelAll();
    m_osmDownloader.cancel();
    QDir(QDir(m_rootDirectory).filePath(QStringLiteral("incoming"))).removeRecursively();
    m_activeRouteId = 0;
    m_activeRoute = {};
    m_activeTiles.clear();
    m_activeElevationRaster = {};
    m_activeBaseSceneMesh = {};
    m_gpxDemMismatchCount = 0;
    m_taskKeys.clear();
    m_taskReceivedBytes.clear();
    m_taskTotalBytes.clear();
    m_totalTiles = 0;
    m_completedTiles = 0;
    m_processing = false;

    RoutePreparationStatus failed;
    failed.state = PreparationState::Failed;
    failed.stage = QStringLiteral("Preparation failed");
    failed.error = reason;
    m_statusByRoute.insert(failedRouteId, failed);
    publishStatus(failedRouteId, failed);
    emit routeFailed(failedRouteId, reason);
    emit queueChanged(m_queue.pendingCount(), m_queue.activeRouteId(), m_queue.isPaused());
    processNextRoute();
}

void TerrainPreparationService::publishStatus(qint64 routeId, const RoutePreparationStatus &status)
{
    emit routeStatusChanged(routeId, static_cast<int>(status.state),
                            status.progressPercent, status.stage, status.error);
}

QString TerrainPreparationService::manifestPath(qint64 routeId) const
{
    return QDir(m_rootDirectory).filePath(
        QStringLiteral("manifests/route-%1.json").arg(routeId));
}

QString TerrainPreparationService::routeRevision(const GpxRoute &route) const
{
    if (!route.sourceSha256.isEmpty()) return route.sourceSha256;
    const QByteArray json = QJsonDocument(route.toJson()).toJson(QJsonDocument::Compact);
    return QString::fromLatin1(
        QCryptographicHash::hash(json, QCryptographicHash::Sha256).toHex());
}

QString TerrainPreparationService::tileAssetId(const TerrainTileKey &key) const
{
    const QString provider = m_activeProvider ? m_activeProvider->providerId()
                                               : QStringLiteral("terrarium");
    return QStringLiteral("%1-z%2-x%3-y%4")
        .arg(provider).arg(key.zoom).arg(key.x).arg(key.y);
}

QString TerrainPreparationService::taskIdForTile(const TerrainTileKey &key) const
{
    const QString provider = m_activeProvider ? m_activeProvider->providerId()
                                               : QStringLiteral("terrarium");
    return QStringLiteral("route%1-%2-z%3-x%4-y%5")
        .arg(m_activeRouteId).arg(provider).arg(key.zoom).arg(key.x).arg(key.y);
}

} // namespace Terrain3D
