#include "terrainoverlaywidget.h"

#include <QFontMetrics>
#include <QPainter>
#include <QPaintEvent>

namespace Terrain3D {

TerrainOverlayWidget::TerrainOverlayWidget(QWidget *parent)
    : QWidget(parent)
{
    setAttribute(Qt::WA_TransparentForMouseEvents);
    setAttribute(Qt::WA_TranslucentBackground);
    setAttribute(Qt::WA_NoSystemBackground);
    setFocusPolicy(Qt::NoFocus);
}

void TerrainOverlayWidget::setDiagnosticsEnabled(bool enabled)
{
    if (m_diagnosticsEnabled == enabled) return;
    m_diagnosticsEnabled = enabled;
    update();
}

void TerrainOverlayWidget::setDiagnostics(const TerrainRenderDiagnostics &diag)
{
    m_diag = diag;
    if (m_diagnosticsEnabled) update();
}

void TerrainOverlayWidget::setAttributionText(const QString &text)
{
    if (m_attributionText == text) return;
    m_attributionText = text;
    update();
}

void TerrainOverlayWidget::setGpsText(const QString &text)
{
    if (m_gpsText == text) return;
    m_gpsText = text;
    update();
}

void TerrainOverlayWidget::paintEvent(QPaintEvent *event)
{
    Q_UNUSED(event);
    QPainter painter(this);
    if (m_diagnosticsEnabled) {
        const double reduction = m_diag.totalTriangles > 0
            ? 100.0 * (1.0 - static_cast<double>(m_diag.visibleTriangles) / m_diag.totalTriangles)
            : 0.0;
        const double vramMb = static_cast<double>(m_diag.gpuBufferBytes + m_diag.gpuTextureBytes) /
                              (1024.0 * 1024.0);
        const QString line = m_diag.usingGpu
            ? QStringLiteral("GPU %1 | %2 ms | Chunks %3/%4 | Tris %5/%6 (%7% culled) | Draws %8 | %9 MB")
                  .arg(m_diag.backendName)
                  .arg(m_diag.frameCpuMs, 0, 'f', 1)
                  .arg(m_diag.visibleChunks).arg(m_diag.totalChunks)
                  .arg(m_diag.visibleTriangles).arg(m_diag.totalTriangles)
                  .arg(reduction, 0, 'f', 1)
                  .arg(m_diag.drawCalls)
                  .arg(vramMb, 0, 'f', 1)
            : QStringLiteral("CPU Fallback | Frame %1 ms | Chunks %2/%3 | Tris %4/%5 (%6% reduced) | Scale %7%")
                  .arg(m_diag.frameCpuMs, 0, 'f', 1)
                  .arg(m_diag.visibleChunks).arg(m_diag.totalChunks)
                  .arg(m_diag.visibleTriangles).arg(m_diag.totalTriangles)
                  .arg(reduction, 0, 'f', 1)
                  .arg(m_diag.resolutionScale * 100.0, 0, 'f', 0);
        const QRect panel(8, 8, qMin(width() - 16, 700), 26);
        painter.fillRect(panel, QColor(0, 0, 0, 175));
        painter.setPen(Qt::white);
        painter.drawText(panel.adjusted(8, 0, -8, 0), Qt::AlignVCenter | Qt::AlignLeft, line);
    }
    if (!m_attributionText.isEmpty()) {
        const QRect attrRect(8, height() - 26, qMin(width() - 16, 480), 20);
        painter.fillRect(attrRect, QColor(0, 0, 0, 140));
        painter.setPen(QColor(210, 220, 232));
        painter.drawText(attrRect.adjusted(6, 0, -6, 0),
                         Qt::AlignVCenter | Qt::AlignLeft, m_attributionText);
    }
    if (!m_gpsText.isEmpty()) {
        QFont gpsFont = painter.font();
        gpsFont.setPointSizeF(qMax(7.5, gpsFont.pointSizeF() > 0 ? gpsFont.pointSizeF() * 0.78 : 8.5));
        painter.setFont(gpsFont);
        const QFontMetrics fm(gpsFont);
        const int boxW = fm.horizontalAdvance(m_gpsText) + 14;
        const int boxH = fm.height() + 6;
        const QRect gpsRect(width() - boxW - 8, height() - boxH - 8, boxW, boxH);
        painter.fillRect(gpsRect, QColor(0, 0, 0, 150));
        painter.setPen(QColor(235, 245, 255));
        painter.drawText(gpsRect, Qt::AlignCenter, m_gpsText);
    }
}

} // namespace Terrain3D
