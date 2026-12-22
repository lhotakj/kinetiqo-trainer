#pragma once

#include "route.h"

#include <QColor>
#include <QString>

struct RouteAnalysisOptions {
    double gradeWindowMeters = 50.0;
    double medianWindowMeters = 20.0;
    double smoothingWindowMeters = 40.0;
    double climbStartGradePercent = 1.5;
    double climbEndGradePercent = 0.5;
    double descentStartGradePercent = -1.5;
    double minimumClimbLengthMeters = 100.0;
    double mergeGapMeters = 150.0;
    double minimumSegmentLengthMeters = 40.0;
};

class RouteAnalyzer {
public:
    static bool analyze(GpxRoute *route, const RouteAnalysisOptions &options = {},
                        QString *error = nullptr);
    static GpxRoute reverseRoute(const GpxRoute &route, const RouteAnalysisOptions &options = {},
                                 QString *error = nullptr);
    static GpxRoute repeatRoute(const GpxRoute &route, int repeatCount);
    static TerrainKind terrainForGrade(double gradePercent);
    static QColor colorForTerrain(TerrainKind kind);
    static QColor colorForGrade(double gradePercent);
    static RoutePosition positionAtDistance(const GpxRoute &route, double distanceMeters);
};
