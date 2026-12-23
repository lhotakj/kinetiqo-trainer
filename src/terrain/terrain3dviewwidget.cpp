#include "terrain3dviewwidget.h"

#include <QMetaObject>
#include <QPainter>
#include <QPaintEvent>
#include <QResizeEvent>
#include <QtMath>
#include <cmath>

namespace Terrain3D {

Terrain3DViewWidget::Terrain3DViewWidget(QWidget *parent)
    : QWidget(parent),
      m_worker(new TerrainRenderWorker)
{
    setMinimumSize(160, 120);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    setAttribute(Qt::WA_OpaquePaintEvent);
    m_worker->moveToThread(&m_renderThread);
    connect(&m_renderThread, &QThread::finished, m_worker, &QObject::deleteLater);
    connect(m_worker, &TerrainRenderWorker::frameReady, this,
            [this](const QImage &frame, quint64 requestId, qint64 renderTimeMs) {
        m_renderPending.store(false);
        if (requestId == m_latestRequestId && !frame.isNull()) {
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
        if (requestId == m_latestRequestId)
            emit chunkVisibilityChanged(visible, total, visibleTriangles, totalTriangles);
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
    requestRender();
    update();
}

void Terrain3DViewWidget::setRenderOptions(const SoftwareRenderOptions &options)
{
    m_options = options;
    requestRender();
}

void Terrain3DViewWidget::setCameraPose(const TerrainCameraPose &pose)
{
    if (!pose.valid) return;
    m_options.usePerspectiveCamera = true;
    m_options.cameraPosition = pose.position;
    m_options.cameraTarget = pose.target;
    m_options.cameraUp = QVector3D(0.0F, 0.0F, 1.0F);
    requestRender();
}

void Terrain3DViewWidget::clearCameraPose()
{
    m_options.usePerspectiveCamera = false;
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
        painter.drawImage(target, m_frame);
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
