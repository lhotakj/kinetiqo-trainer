#include "terrain3dviewwidget.h"

#include <QFontMetrics>
#include <QMetaObject>
#include <QPainter>
#include <QPaintEvent>
#include <QResizeEvent>
#include <QSettings>
#include <QtMath>
#include <cmath>

namespace Terrain3D {

Terrain3DViewWidget::Terrain3DViewWidget(QWidget *parent)
    : QWidget(parent),
      m_worker(new TerrainRenderWorker)
{
    setMinimumSize(160, 120);
    QSettings settings;
    m_diagnosticsEnabled = settings.value(QStringLiteral("terrain3d/showDiagnostics"), false).toBool();
    m_qualityPreset = settings.value(QStringLiteral("terrain3d/qualityPreset"), QStringLiteral("balanced")).toString();
    m_lodEnabled = settings.value(QStringLiteral("terrain3d/lodEnabled"), true).toBool();
    m_options.enableAtmosphere = settings.value(QStringLiteral("terrain3d/atmosphereEnabled"), true).toBool();
    m_options.enableTextures = settings.value(QStringLiteral("terrain3d/texturesEnabled"), true).toBool();
    m_options.texturePackPath = settings.value(QStringLiteral("terrain3d/texturePackPath"), QString()).toString();
    m_worker->setTerrainLodEnabled(m_lodEnabled);
    applyQualityPresetPolicy();
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    setAttribute(Qt::WA_OpaquePaintEvent);
    m_worker->moveToThread(&m_renderThread);
    connect(&m_renderThread, &QThread::finished, m_worker, &QObject::deleteLater);
    connect(m_worker, &TerrainRenderWorker::frameReady, this,
            [this](const QImage &frame, quint64 requestId, qint64 renderTimeMs) {
        m_renderPending.store(false);
        if (requestId == m_latestRequestId && !frame.isNull()) {
            m_lastRenderMs = static_cast<double>(renderTimeMs);
            const bool qualityChanged = m_qualityController.observeFrame(renderTimeMs);
            m_frame = frame;
            update();
            emit renderPerformanceChanged(m_qualityController.averageRenderTimeMs(),
                                          m_qualityController.resolutionScale());
            if (qualityChanged) requestRender();
        } else if (requestId != m_latestRequestId) {
            requestRender();
        }
    }, Qt::QueuedConnection);
    connect(m_worker, &TerrainRenderWorker::renderFailed, this,
            [this](const QString &reason, quint64 requestId) {
        m_renderPending.store(false);
        if (requestId != m_latestRequestId) {
            requestRender();
            return;
        }
        m_frame = {};
        emit renderFailed(reason);
        update();
    }, Qt::QueuedConnection);
    connect(m_worker, &TerrainRenderWorker::chunkVisibilityReady, this,
            [this](int visible, int total, qint64 visibleTriangles,
                   qint64 totalTriangles, quint64 requestId) {
        if (requestId == m_latestRequestId) {
            m_visibleChunks = visible; m_totalChunks = total;
            m_visibleTriangles = visibleTriangles; m_totalTriangles = totalTriangles;
            emit chunkVisibilityChanged(visible, total, visibleTriangles, totalTriangles);
            update();
        }
    }, Qt::QueuedConnection);
    m_renderThread.setObjectName(QStringLiteral("Terrain3D.Render"));
    m_renderThread.start();
}

Terrain3DViewWidget::~Terrain3DViewWidget()
{
    m_renderThread.quit();
    m_renderThread.wait();
    m_worker = nullptr;
}

void Terrain3DViewWidget::setTerrainMesh(std::shared_ptr<const TerrainMesh> mesh)
{
    m_mesh = std::move(mesh);
    m_chunks.reset();
    m_qualityController.reset();
    m_frame = {};
    m_hasCameraPos = false;
    m_lastGroundChunkIdx = -1;
    requestRender();
    update();
}

void Terrain3DViewWidget::setTerrainChunks(
    std::shared_ptr<const QVector<TerrainMeshChunk>> chunks)
{
    m_chunks = std::move(chunks);
    m_mesh.reset();
    m_qualityController.reset();
    m_frame = {};
    m_hasCameraPos = false;
    m_lastGroundChunkIdx = -1;
    requestRender();
    update();
}

void Terrain3DViewWidget::setRenderOptions(const SoftwareRenderOptions &options)
{
    m_options = options;
    requestRender();
}

namespace {
bool pointInTriXY(double px, double py, const QVector3D &a, const QVector3D &b,
                  const QVector3D &c, float *zOut)
{
    const double v0x = static_cast<double>(b.x()) - a.x();
    const double v0y = static_cast<double>(b.y()) - a.y();
    const double v1x = static_cast<double>(c.x()) - a.x();
    const double v1y = static_cast<double>(c.y()) - a.y();
    const double denom = v0x * v1y - v1x * v0y;
    if (std::abs(denom) < 1e-8) return false;
    const double dx = px - a.x();
    const double dy = py - a.y();
    const double u = (dx * v1y - v1x * dy) / denom;
    const double v = (v0x * dy - dx * v0y) / denom;
    if (u < -1e-4 || v < -1e-4 || u + v > 1.0001) return false;
    const double z = (1.0 - u - v) * a.z() + u * b.z() + v * c.z();
    if (!std::isfinite(z)) return false;
    *zOut = static_cast<float>(z);
    return true;
}

bool sampleMeshSurfaceZ(const TerrainMesh &mesh, const QVector3D &origin,
                        double x, double y, float *zOut)
{
    if (!zOut) return false;
    const float lx = static_cast<float>(x - origin.x());
    const float ly = static_cast<float>(y - origin.y());
    if (lx < mesh.minimum.x() - 0.5F || lx > mesh.maximum.x() + 0.5F ||
        ly < mesh.minimum.y() - 0.5F || ly > mesh.maximum.y() + 0.5F)
        return false;
    bool found = false;
    float bestZ = -1e9F;
    const bool hasMats = !mesh.triangleMaterials.isEmpty();
    for (qsizetype t = 0; t + 2 < mesh.indices.size(); t += 3) {
        if (hasMats) {
            const auto mat = static_cast<MeshMaterial>(mesh.triangleMaterials.at(t / 3));
            if (mat != MeshMaterial::Terrain && mat != MeshMaterial::Road &&
                mat != MeshMaterial::RoadGravel && mat != MeshMaterial::RoadDirt &&
                mat != MeshMaterial::RoadShoulder)
                continue;
        }
        const QVector3D &a = mesh.vertices.at(mesh.indices.at(t));
        const QVector3D &b = mesh.vertices.at(mesh.indices.at(t + 1));
        const QVector3D &c = mesh.vertices.at(mesh.indices.at(t + 2));
        float z = 0.0F;
        if (pointInTriXY(lx, ly, a, b, c, &z)) {
            const float wz = z + origin.z();
            if (!found || wz > bestZ) {
                bestZ = wz;
                found = true;
            }
        }
    }
    if (found) *zOut = bestZ;
    return found;
}
} // namespace

bool Terrain3DViewWidget::sampleGroundOrRoadZ(double x, double y, float *zOut) const
{
    if (!zOut) return false;
    if (m_mesh) {
        float gz = 0.0F;
        const bool hasGrid = TerrainMesh::sampleTerrainSurfaceZ(m_mesh.get(), x, y, &gz);
        float mz = 0.0F;
        const bool hasMesh = sampleMeshSurfaceZ(*m_mesh, QVector3D(), x, y, &mz);
        if (hasGrid && hasMesh) {
            *zOut = qMax(gz, mz);
            return true;
        }
        if (hasGrid) { *zOut = gz; return true; }
        if (hasMesh) { *zOut = mz; return true; }
        return false;
    }
    if (m_chunks) {
        bool found = false;
        float bestZ = -1e9F;
        // Check the cached chunk from the previous frame first for O(1) locality.
        const int n = m_chunks->size();
        const int startIdx = (m_lastGroundChunkIdx >= 0 && m_lastGroundChunkIdx < n)
            ? m_lastGroundChunkIdx : 0;
        for (int step = 0; step < n; ++step) {
            const int ci = (startIdx + step) % n;
            const TerrainMeshChunk &chunk = m_chunks->at(ci);
            float cz = 0.0F;
            if (sampleMeshSurfaceZ(chunk.mesh, chunk.worldOrigin, x, y, &cz)) {
                if (!found || cz > bestZ) {
                    bestZ = cz;
                    found = true;
                    m_lastGroundChunkIdx = ci;
                }
            }
        }
        if (found) *zOut = bestZ;
        return found;
    }
    return false;
}

void Terrain3DViewWidget::setRouteOrigin(double latitude, double longitude)
{
    if (!std::isfinite(latitude) || !std::isfinite(longitude) ||
        qAbs(latitude) > 90.0 || qAbs(longitude) > 180.0) {
        m_hasRouteOrigin = false;
        return;
    }
    m_originLatitude = latitude;
    m_originLongitude = longitude;
    m_hasRouteOrigin = true;
    update();
}

bool Terrain3DViewWidget::cameraHitsBuilding(const QVector3D &camPos,
                                             const QVector3D &targetPos) const
{
    const QVector3D dir = targetPos - camPos;
    const float segLen = dir.length();
    if (segLen < 0.5F) return false;
    const QVector3D segMin(qMin(camPos.x(), targetPos.x()) - 1.5F,
                           qMin(camPos.y(), targetPos.y()) - 1.5F,
                           qMin(camPos.z(), targetPos.z()) - 1.0F);
    const QVector3D segMax(qMax(camPos.x(), targetPos.x()) + 1.5F,
                           qMax(camPos.y(), targetPos.y()) + 1.5F,
                           qMax(camPos.z(), targetPos.z()) + 1.0F);
    auto isBuildingMat = [](quint8 m) {
        return m == static_cast<quint8>(MeshMaterial::Building) ||
               m == static_cast<quint8>(MeshMaterial::BuildingCream) ||
               m == static_cast<quint8>(MeshMaterial::BuildingPeach) ||
               m == static_cast<quint8>(MeshMaterial::BuildingSage) ||
               m == static_cast<quint8>(MeshMaterial::BuildingOchre) ||
               m == static_cast<quint8>(MeshMaterial::BuildingRoof) ||
               m == static_cast<quint8>(MeshMaterial::BuildingRoofSlate);
    };
    auto checkMesh = [&](const TerrainMesh &mesh, const QVector3D &origin) -> bool {
        if (mesh.triangleMaterials.isEmpty()) return false;
        const QVector3D lo = mesh.minimum + origin;
        const QVector3D hi = mesh.maximum + origin;
        if (hi.x() < segMin.x() || lo.x() > segMax.x() ||
            hi.y() < segMin.y() || lo.y() > segMax.y() ||
            hi.z() < segMin.z() || lo.z() > segMax.z())
            return false;
        for (qsizetype t = 0; t + 2 < mesh.indices.size(); t += 3) {
            if (!isBuildingMat(mesh.triangleMaterials.at(t / 3))) continue;
            const QVector3D a = mesh.vertices.at(mesh.indices.at(t)) + origin;
            const QVector3D b = mesh.vertices.at(mesh.indices.at(t + 1)) + origin;
            const QVector3D c = mesh.vertices.at(mesh.indices.at(t + 2)) + origin;
            const float triMinZ = qMin(a.z(), qMin(b.z(), c.z()));
            const float triMaxZ = qMax(a.z(), qMax(b.z(), c.z()));
            if (triMaxZ < segMin.z() || triMinZ > segMax.z()) continue;
            // Fast 2D distance check from camera (or near ray midpoint) to triangle.
            const QVector3D e1 = b - a;
            const QVector3D e2 = c - a;
            const QVector3D h = QVector3D::crossProduct(dir, e2);
            const float det = QVector3D::dotProduct(e1, h);
            if (std::abs(det) < 1e-5F) continue;
            const float invDet = 1.0F / det;
            const QVector3D s = camPos - a;
            const float u = invDet * QVector3D::dotProduct(s, h);
            if (u < -0.05F || u > 1.05F) continue;
            const QVector3D q = QVector3D::crossProduct(s, e1);
            const float v = invDet * QVector3D::dotProduct(dir, q);
            if (v < -0.05F || u + v > 1.05F) continue;
            const float dist = invDet * QVector3D::dotProduct(e2, q);
            if (dist >= -0.02F && dist <= 0.85F) return true;
        }
        return false;
    };
    if (m_mesh) return checkMesh(*m_mesh, QVector3D());
    if (m_chunks) {
        for (const TerrainMeshChunk &chunk : *m_chunks) {
            if (checkMesh(chunk.mesh, chunk.worldOrigin)) return true;
        }
    }
    return false;
}

void Terrain3DViewWidget::setCameraPose(const TerrainCameraPose &pose)
{
    if (!pose.valid) return;
    QVector3D camPos = pose.position;
    QVector3D targetPos = pose.target;
    // Skip expensive full-chunk ground/building triangle scans on the UI thread
    // when the camera moved less than 0.25 m since the last clamp.
    const bool reuseClamp = m_hasCameraPos &&
        (pose.position - m_lastRawCameraPos).lengthSquared() < (0.25F * 0.25F) &&
        (pose.target - m_lastRawTargetPos).lengthSquared() < (0.5F * 0.5F);
    if (reuseClamp) {
        camPos = m_lastCameraPos;
        targetPos = m_lastClampedTargetPos;
    } else {
        m_lastRawCameraPos = pose.position;
        m_lastRawTargetPos = pose.target;
        // Anchor camera and target safely above the actual rendered terrain/road
        // surface so DSM-vs-GPX elevation offsets can never place the viewer
        // underneath the green terrain mesh looking at sky underneath the road.
        float camGroundZ = 0.0F;
        if (sampleGroundOrRoadZ(camPos.x(), camPos.y(), &camGroundZ)) {
            const float minCamZ = camGroundZ + 2.8F;
            if (camPos.z() < minCamZ || camPos.z() > camGroundZ + 24.0F)
                camPos.setZ(camGroundZ + 3.4F);
        }
        float targetGroundZ = 0.0F;
        if (sampleGroundOrRoadZ(targetPos.x(), targetPos.y(), &targetGroundZ)) {
            const float minTargetZ = targetGroundZ + 1.0F;
            if (targetPos.z() < minTargetZ || targetPos.z() > targetGroundZ + 20.0F)
                targetPos.setZ(targetGroundZ + 1.4F);
        }
        // Raise camera smoothly if a flanking corner building blocks the sightline,
        // keeping camera XY strictly locked to the route instead of pushing off-road.
        for (int attempt = 0; attempt < 4 && cameraHitsBuilding(camPos, targetPos); ++attempt) {
            camPos.setZ(camPos.z() + 1.5F);
        }
        m_lastClampedTargetPos = targetPos;
    }
    m_lastCameraPos = camPos;
    m_hasCameraPos = true;
    m_options.usePerspectiveCamera = true;
    m_options.cameraPosition = camPos;
    m_options.cameraTarget = targetPos;
    m_options.cameraUp = QVector3D(0.0F, 0.0F, 1.0F);
    requestRender();
}

void Terrain3DViewWidget::setDiagnosticsEnabled(bool enabled)
{
    if (m_diagnosticsEnabled == enabled) return;
    m_diagnosticsEnabled = enabled;
    QSettings settings;
    settings.setValue(QStringLiteral("terrain3d/showDiagnostics"), enabled);
    update();
}

void Terrain3DViewWidget::setQualityPreset(const QString &preset)
{
    const QString normalized = preset.trimmed().toLower();
    if (normalized != QLatin1String("low") &&
        normalized != QLatin1String("balanced") &&
        normalized != QLatin1String("high")) return;
    m_qualityPreset = normalized;
    QSettings settings;
    settings.setValue(QStringLiteral("terrain3d/qualityPreset"), m_qualityPreset);
    applyQualityPresetPolicy();
    requestRender();
    update();
}

void Terrain3DViewWidget::setLodEnabled(bool enabled)
{
    m_lodEnabled = enabled;
    QSettings settings;
    settings.setValue(QStringLiteral("terrain3d/lodEnabled"), enabled);
    if (m_worker) {
        QMetaObject::invokeMethod(m_worker, [w = m_worker, enabled] {
            w->setTerrainLodEnabled(enabled);
        }, Qt::QueuedConnection);
    }
    requestRender();
}

void Terrain3DViewWidget::setAtmosphereEnabled(bool enabled)
{
    m_options.enableAtmosphere = enabled;
    QSettings settings;
    settings.setValue(QStringLiteral("terrain3d/atmosphereEnabled"), enabled);
    requestRender();
}

void Terrain3DViewWidget::setTexturesEnabled(bool enabled)
{
    m_options.enableTextures = enabled;
    QSettings settings;
    settings.setValue(QStringLiteral("terrain3d/texturesEnabled"), enabled);
    requestRender();
}

void Terrain3DViewWidget::setTexturePackPath(const QString &path)
{
    m_options.texturePackPath = path.trimmed();
    QSettings settings;
    settings.setValue(QStringLiteral("terrain3d/texturePackPath"), m_options.texturePackPath);
    requestRender();
}

void Terrain3DViewWidget::setAttributionText(const QString &text)
{
    if (m_attributionText == text) return;
    m_attributionText = text;
    update();
}

void Terrain3DViewWidget::applyQualityPresetPolicy()
{
    TerrainLodPolicy policy;
    if (m_qualityPreset == QLatin1String("low")) {
        policy.maxLodLevel = 2;
        policy.maxPixelError = 2.2;
    } else if (m_qualityPreset == QLatin1String("high")) {
        policy.maxLodLevel = 1;
        policy.maxPixelError = 0.6;
    } else {
        policy.maxLodLevel = 2;
        policy.maxPixelError = 1.1;
    }
    if (m_worker) {
        QMetaObject::invokeMethod(m_worker, [w = m_worker, policy] {
            w->setTerrainLodPolicy(policy);
        }, Qt::QueuedConnection);
    }
}

void Terrain3DViewWidget::clearCameraPose()
{
    m_options.usePerspectiveCamera = false;
    m_hasCameraPos = false;
    m_lastGroundChunkIdx = -1;
    requestRender();
}

void Terrain3DViewWidget::requestRender()
{
    if (!m_worker || (!m_mesh && !m_chunks) || width() < 2 || height() < 2) return;
    const double qualityScale = m_qualityController.resolutionScale();
    QSize targetSize(qMax(2, qRound(width() * qualityScale)),
                     qMax(2, qRound(height() * qualityScale)));
    constexpr qint64 MaximumRenderPixels = 2LL * 1024LL * 1024LL;
    const qint64 requestedPixels = static_cast<qint64>(targetSize.width()) * targetSize.height();
    if (requestedPixels > MaximumRenderPixels) {
        const double scale = std::sqrt(static_cast<double>(MaximumRenderPixels) /
                                       static_cast<double>(requestedPixels));
        targetSize = QSize(qMax(2, qFloor(targetSize.width() * scale)),
                           qMax(2, qFloor(targetSize.height() * scale)));
    }
    const auto mesh = m_mesh;
    const auto chunks = m_chunks;
    const SoftwareRenderOptions options = m_options;
    const quint64 requestId = ++m_latestRequestId;
    if (m_renderPending.exchange(true)) return;
    TerrainRenderWorker *worker = m_worker;
    const bool queued = QMetaObject::invokeMethod(worker,
        [worker, mesh, chunks, targetSize, options, requestId] {
            if (chunks)
                worker->renderChunkFrame(chunks, targetSize, options, requestId);
            else
                worker->renderFrame(mesh, targetSize, options, requestId);
        }, Qt::QueuedConnection);
    if (!queued) m_renderPending.store(false);
}

void Terrain3DViewWidget::paintEvent(QPaintEvent *event)
{
    Q_UNUSED(event);
    QPainter painter(this);
    painter.fillRect(rect(), m_options.background);
    if (!m_frame.isNull()) {
        const QSize fitted = m_frame.size().scaled(size(), Qt::KeepAspectRatio);
        const QRect target(QPoint((width() - fitted.width()) / 2,
                                  (height() - fitted.height()) / 2), fitted);
        if (m_frame.size() != target.size())
            painter.setRenderHint(QPainter::SmoothPixmapTransform, true);
        painter.drawImage(target, m_frame);
        painter.setRenderHint(QPainter::SmoothPixmapTransform, false);
        if (m_diagnosticsEnabled) {
            const double reduction = m_totalTriangles > 0 ? 100.0 * (1.0 - static_cast<double>(m_visibleTriangles) / m_totalTriangles) : 0.0;
            const QString overlay = QStringLiteral("Frame %1 ms | Chunks %2/%3 | Triangles %4/%5 (%6% reduced) | Scale %7%")
                .arg(m_lastRenderMs, 0, 'f', 1).arg(m_visibleChunks).arg(m_totalChunks)
                .arg(m_visibleTriangles).arg(m_totalTriangles).arg(reduction, 0, 'f', 1)
                .arg(m_qualityController.resolutionScale() * 100.0, 0, 'f', 0);
            const QRect panel(8, 8, qMin(width() - 16, 620), 28);
            painter.fillRect(panel, QColor(0, 0, 0, 175)); painter.setPen(Qt::white);
            painter.drawText(panel.adjusted(8, 0, -8, 0), Qt::AlignVCenter | Qt::AlignLeft, overlay);
        }
        if (!m_attributionText.isEmpty()) {
            const QRect attrRect(8, height() - 26, qMin(width() - 16, 480), 20);
            painter.fillRect(attrRect, QColor(0, 0, 0, 140));
            painter.setPen(QColor(210, 220, 232));
            painter.drawText(attrRect.adjusted(6, 0, -6, 0),
                             Qt::AlignVCenter | Qt::AlignLeft, m_attributionText);
        }
        if (m_hasRouteOrigin && m_hasCameraPos) {
            constexpr double EarthRadiusMeters = 6371008.8;
            constexpr double RadToDeg = 57.295779513082320877;
            const double cosLat = qMax(1e-6, std::cos(qDegreesToRadians(m_originLatitude)));
            const double lat = m_originLatitude + (static_cast<double>(m_lastCameraPos.y()) / EarthRadiusMeters) * RadToDeg;
            const double lon = m_originLongitude + (static_cast<double>(m_lastCameraPos.x()) / (EarthRadiusMeters * cosLat)) * RadToDeg;
            const QString latHem = lat >= 0.0 ? QStringLiteral("N") : QStringLiteral("S");
            const QString lonHem = lon >= 0.0 ? QStringLiteral("E") : QStringLiteral("W");
            const QString gpsText = QStringLiteral("%1° %2, %3° %4 · %5 m")
                .arg(qAbs(lat), 0, 'f', 6).arg(latHem)
                .arg(qAbs(lon), 0, 'f', 6).arg(lonHem)
                .arg(qRound(m_lastCameraPos.z()));
            QFont gpsFont = painter.font();
            gpsFont.setPointSizeF(qMax(7.5, gpsFont.pointSizeF() > 0 ? gpsFont.pointSizeF() * 0.78 : 8.5));
            painter.setFont(gpsFont);
            const QFontMetrics fm(gpsFont);
            const int boxW = fm.horizontalAdvance(gpsText) + 14;
            const int boxH = fm.height() + 6;
            const QRect gpsRect(width() - boxW - 8, height() - boxH - 8, boxW, boxH);
            painter.fillRect(gpsRect, QColor(0, 0, 0, 150));
            painter.setPen(QColor(235, 245, 255));
            painter.drawText(gpsRect, Qt::AlignCenter, gpsText);
        }
        return;
    }

    painter.setPen(QColor(160, 174, 192));
    painter.drawText(rect().adjusted(16, 16, -16, -16), Qt::AlignCenter,
                     hasTerrain() ? QStringLiteral("Preparing terrain frame…")
                                  : QStringLiteral("3D terrain is not prepared"));
}

void Terrain3DViewWidget::resizeEvent(QResizeEvent *event)
{
    QWidget::resizeEvent(event);
    requestRender();
}

} // namespace Terrain3D
