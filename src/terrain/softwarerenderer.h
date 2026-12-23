#pragma once

#include "terrainmesh.h"

#include <QColor>
#include <QImage>
#include <QSize>

namespace Terrain3D {

struct SoftwareRenderOptions {
    double yawDegrees = 35.0;
    double pitchDegrees = 55.0;
    double verticalScale = 1.0;
    int marginPixels = 16;
    QColor background = QColor(18, 24, 34);
    QColor lowland = QColor(73, 112, 82);
    QColor highland = QColor(151, 145, 112);
    QColor roadColor = QColor(68, 74, 82);
    bool usePerspectiveCamera = false;
    QVector3D cameraPosition;
    QVector3D cameraTarget;
    QVector3D cameraUp = QVector3D(0.0F, 0.0F, 1.0F);
    double fieldOfViewDegrees = 55.0;
    QVector3D lightDirection = QVector3D(-0.35F, -0.45F, 0.82F);
};

class SoftwareTerrainRenderer final {
public:
    // Deterministic CPU-only height-field renderer used for the initial
    // framebuffer prototype and golden-image tests.
    static QImage render(const TerrainMesh &mesh, const QSize &size,
                         const SoftwareRenderOptions &options = {});
};

} // namespace Terrain3D
