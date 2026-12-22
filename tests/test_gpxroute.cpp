#include "../src/gpximporter.h"
#include "../src/routeanalyzer.h"
#include "../src/routerideengine.h"

#include <QCoreApplication>
#include <QDebug>
#include <cmath>

namespace {
void check(bool condition, const char *message)
{
    if (!condition) qFatal("GPX route test failed: %s", message);
}

QByteArray sampleGpx()
{
    return R"GPX(<?xml version="1.0"?>
<gpx version="1.1" creator="Kinetiqo test" xmlns="http://www.topografix.com/GPX/1/1">
  <trk><name>Test Alpine Route</name><trkseg>
    <trkpt lat="50.0000" lon="14.0000"><ele>200</ele></trkpt>
    <trkpt lat="50.0000" lon="14.0005"><ele>202</ele></trkpt>
    <trkpt lat="50.0000" lon="14.0010"><ele>205</ele></trkpt>
    <trkpt lat="50.0000" lon="14.0015"><ele>210</ele></trkpt>
    <trkpt lat="50.0000" lon="14.0020"><ele>216</ele></trkpt>
    <trkpt lat="50.0000" lon="14.0025"><ele>225</ele></trkpt>
    <trkpt lat="50.0000" lon="14.0030"><ele>226</ele></trkpt>
    <trkpt lat="50.0000" lon="14.0035"><ele>220</ele></trkpt>
  </trkseg></trk>
</gpx>)GPX";
}
}

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    GpxRoute route;
    QString error;
    check(GpxImporter::parseData(sampleGpx(), QStringLiteral("fallback"), &route, &error), "valid GPX parses");
    check(route.name == QStringLiteral("Test Alpine Route"), "track name is retained");
    check(route.points.size() == 8, "all route points parsed");
    check(RouteAnalyzer::analyze(&route, RouteAnalysisOptions{100.0, 10.0, 20.0, 1.5, 0.5, -1.5, 30.0, 50.0, 0.0}, &error),
          "route analysis succeeds");
    check(route.distanceMeters > 200.0 && route.distanceMeters < 400.0, "geodesic route distance is calculated");
    check(route.ascentMeters > 10.0, "ascent is accumulated");
    check(route.descentMeters > 0.0, "descent is accumulated");
    check(route.hasElevation, "elevation profile is available");
    check(RouteAnalyzer::terrainForGrade(0.0) == TerrainKind::Flat, "flat gradient classification");
    check(RouteAnalyzer::terrainForGrade(2.0) == TerrainKind::GentleClimb, "gentle gradient classification");
    check(RouteAnalyzer::terrainForGrade(4.0) == TerrainKind::Climb, "moderate gradient classification");
    check(RouteAnalyzer::terrainForGrade(7.0) == TerrainKind::HardClimb, "hard gradient classification");
    check(RouteAnalyzer::terrainForGrade(10.0) == TerrainKind::SteepClimb, "steep gradient classification");
    check(RouteAnalyzer::terrainForGrade(-4.0) == TerrainKind::Descent, "descent gradient classification");

    const RoutePosition position = RouteAnalyzer::positionAtDistance(route, route.distanceMeters / 2.0);
    check(position.hasElevation, "distance interpolation returns elevation");

    const GpxRoute restored = GpxRoute::fromJson(route.toJson());
    check(restored.points.size() == route.points.size(), "route JSON round-trip preserves points");
    check(qAbs(restored.distanceMeters - route.distanceMeters) < 0.01, "route JSON round-trip preserves distance");

    check(qAbs(RouteRideEngine::distanceDeltaMeters(36.0, 1000) - 10.0) < 0.001,
          "route distance uses speed in m/s");
    check(RouteRideEngine::distanceDeltaMeters(-5.0, 1000) == 0.0, "negative speed is ignored");
    check(RouteRideEngine::distanceDeltaMeters(36.0, -1000) == 0.0, "negative time is ignored");

    GpxRoute invalid;
    check(!GpxImporter::parseData(QByteArray("<gpx><trk>"), QStringLiteral("broken"), &invalid, &error),
          "malformed XML is rejected");
    return 0;
}
