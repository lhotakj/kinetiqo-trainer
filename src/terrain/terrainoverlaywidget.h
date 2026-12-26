#pragma once

#include "terrainrenderbackend.h"

#include <QString>
#include <QWidget>

namespace Terrain3D {

// Transparent sibling HUD overlay painted with standard QPainter outside
// QRhiWidget::render(), avoiding unsupported QPainter-on-QRhiWidget mixing.
class TerrainOverlayWidget final : public QWidget {
    Q_OBJECT
public:
    explicit TerrainOverlayWidget(QWidget *parent = nullptr);

    void setDiagnosticsEnabled(bool enabled);
    void setDiagnostics(const TerrainRenderDiagnostics &diag);
    void setAttributionText(const QString &text);
    void setGpsText(const QString &text);

protected:
    void paintEvent(QPaintEvent *event) override;

private:
    bool m_diagnosticsEnabled = false;
    TerrainRenderDiagnostics m_diag;
    QString m_attributionText;
    QString m_gpsText;
};

} // namespace Terrain3D
