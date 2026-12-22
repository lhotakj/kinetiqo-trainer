#include "../src/gpximporter.h"
#include "../src/fitexporter.h"
#include "../src/routeanalyzer.h"
#include "../src/routerideengine.h"
#include "../src/routerepository.h"

#include <QCoreApplication>
#include <QDebug>
#include <QStandardPaths>
#include <cmath>

namespace {
void check(bool condition, const char *message, const QString &detail = {})
{
    if (!condition) {
        if (!detail.isEmpty()) qFatal("GPX route test failed: %s (%s)", message, qPrintable(detail));
        qFatal("GPX route test failed: %s", message);
    }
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
    QStandardPaths::setTestModeEnabled(true);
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
    for (int i = 0; i < route.points.size(); ++i)
        check(restored.points.at(i).terrainKind == route.points.at(i).terrainKind,
              "route JSON round-trip preserves terrain classification");

    RouteRepository routeRepository;
    check(routeRepository.isOpen(), "route repository database opens");
    const int routeCountBefore = routeRepository.routeCount(&error);
    check(error.isEmpty(), "route count query succeeds");
    GpxRoute storedRoute = route;
    storedRoute.name = QStringLiteral("Repository round-trip route");
    storedRoute.sourceFilename = QStringLiteral("round-trip.gpx");
    storedRoute.originalGpx = sampleGpx();
    qint64 storedRouteId = 0;
    check(routeRepository.addRoute(storedRoute, &storedRouteId, &error),
          "route repository inserts route", error);
    check(storedRouteId > 0, "route repository returns inserted ID");
    check(routeRepository.routeCount(&error) == routeCountBefore + 1,
          "route repository updates route count");
    GpxRoute loadedRoute;
    check(routeRepository.routeById(storedRouteId, &loadedRoute, &error),
          "route repository loads route");
    check(loadedRoute.name == storedRoute.name &&
          loadedRoute.points.size() == storedRoute.points.size() &&
          loadedRoute.originalGpx == storedRoute.originalGpx,
          "route repository preserves route details and original GPX");
    loadedRoute.name = QStringLiteral("Renamed repository test route");
    check(routeRepository.updateRoute(loadedRoute, &error),
          "route repository updates route");
    GpxRoute renamedRoute;
    check(routeRepository.routeById(storedRouteId, &renamedRoute, &error) &&
          renamedRoute.name == loadedRoute.name,
          "route repository persists route rename");
    check(routeRepository.deleteRoute(storedRouteId, &error),
          "route repository deletes route");

    check(qAbs(RouteRideEngine::distanceDeltaMeters(36.0, 1000) - 10.0) < 0.001,
          "route distance uses speed in m/s");
    check(RouteRideEngine::distanceDeltaMeters(-5.0, 1000) == 0.0, "negative speed is ignored");
    check(RouteRideEngine::distanceDeltaMeters(36.0, -1000) == 0.0, "negative time is ignored");

    GpxRoute invalid;
    check(!GpxImporter::parseData(QByteArray("<gpx><trk>"), QStringLiteral("broken"), &invalid, &error),
          "malformed XML is rejected");
    check(!GpxImporter::parseData(QByteArray("<!DOCTYPE gpx><gpx></gpx>"), QStringLiteral("dtd"), &invalid, &error),
          "DTD is rejected");

    // Multi-track inspection and selection
    const QByteArray multiTrack = R"GPX(<?xml version="1.0"?>
<gpx version="1.1" xmlns="http://www.topografix.com/GPX/1/1">
  <trk><name>First Loop</name><trkseg>
    <trkpt lat="50.0000" lon="14.0000"><ele>200</ele></trkpt>
    <trkpt lat="50.0010" lon="14.0000"><ele>210</ele></trkpt>
  </trkseg></trk>
  <rte><name>Second Route</name>
    <rtept lat="50.0000" lon="14.0000"><ele>300</ele></rtept>
    <rtept lat="50.0000" lon="14.0020"><ele>315</ele></rtept>
  </rte>
</gpx>)GPX";
    const QList<GpxTrackInfo> tracks = GpxImporter::inspectTracks(multiTrack, &error);
    check(tracks.size() == 2, "multi-track GPX reports both track and route");
    check(tracks.at(0).name == QStringLiteral("First Loop") && !tracks.at(0).isRoute, "first track metadata");
    check(tracks.at(1).name == QStringLiteral("Second Route") && tracks.at(1).isRoute, "second route metadata");
    GpxRoute secondOnly;
    check(GpxImporter::parseData(multiTrack, QStringLiteral("fallback"), 1, &secondOnly, &error),
          "selecting second track succeeds");
    check(secondOnly.name == QStringLiteral("Second Route") && secondOnly.points.size() == 2,
          "selected track name and points match");

    // Route reversal swaps ascent and descent while preserving distance
    const GpxRoute reversed = RouteAnalyzer::reverseRoute(route, RouteAnalysisOptions{100.0, 10.0, 20.0, 1.5, 0.5, -1.5, 30.0, 50.0, 0.0}, &error);
    check(reversed.isValid(), "reversed route is valid");
    check(qAbs(reversed.distanceMeters - route.distanceMeters) < 0.01, "reversed route preserves distance");
    check(qAbs(reversed.ascentMeters - route.descentMeters) < 1.0, "reversed route ascent matches original descent");
    check(qAbs(reversed.descentMeters - route.ascentMeters) < 1.0, "reversed route descent matches original ascent");

    // Duplicate hash lookup and route duplication
    qint64 dupBaseId = 0;
    check(routeRepository.addRoute(storedRoute, &dupBaseId, &error), "insert route for hash/dup test");
    GpxRouteSummary byHash;
    check(routeRepository.routeByHash(storedRoute.sourceSha256, &byHash, &error) && byHash.id == dupBaseId,
          "routeByHash finds existing route");
    qint64 dupId = 0;
    check(routeRepository.duplicateRoute(dupBaseId, &dupId, &error) && dupId > 0 && dupId != dupBaseId,
          "duplicateRoute creates new route record");
    GpxRoute dupLoaded;
    check(routeRepository.routeById(dupId, &dupLoaded, &error) &&
          dupLoaded.name.endsWith(QStringLiteral("(Copy)")),
          "duplicated route has Copy suffix");
    check(routeRepository.deleteRoute(dupId, &error) && routeRepository.deleteRoute(dupBaseId, &error),
          "cleanup duplicated test routes");

    // Virtual speed estimation from power and grade
    const double flatSpeed = RouteRideEngine::estimateSpeedKmh(220.0, 75.0, 0.0);
    const double climbSpeed = RouteRideEngine::estimateSpeedKmh(220.0, 75.0, 8.0);
    const double descentSpeed = RouteRideEngine::estimateSpeedKmh(220.0, 75.0, -5.0);
    check(flatSpeed > 25.0 && flatSpeed < 45.0, "flat virtual speed is realistic");
    check(climbSpeed > 5.0 && climbSpeed < flatSpeed, "uphill virtual speed is slower than flat");
    check(descentSpeed > flatSpeed && descentSpeed <= 100.0, "downhill virtual speed is faster than flat");
    check(RouteRideEngine::estimateSpeedKmh(0.0, 75.0, 0.0) == 0.0, "zero power yields zero virtual speed");

    // A route with elevation must absorb short grade-unknown gaps into adjacent flat segments
    const QByteArray gpxWithShortSeg = R"GPX(<?xml version="1.0"?>
<gpx version="1.1" xmlns="http://www.topografix.com/GPX/1/1">
  <trk><name>Segmented Flat</name>
    <trkseg>
      <trkpt lat="50.0000" lon="14.0000"><ele>200</ele></trkpt>
      <trkpt lat="50.0000" lon="14.0020"><ele>200</ele></trkpt>
    </trkseg>
    <trkseg>
      <trkpt lat="50.0000" lon="14.0021"><ele>200</ele></trkpt>
      <trkpt lat="50.0000" lon="14.0022"><ele>200</ele></trkpt>
    </trkseg>
    <trkseg>
      <trkpt lat="50.0000" lon="14.0023"><ele>200</ele></trkpt>
      <trkpt lat="50.0000" lon="14.0043"><ele>200</ele></trkpt>
    </trkseg>
  </trk>
</gpx>)GPX";
    GpxRoute segmentedFlat;
    check(GpxImporter::parseData(gpxWithShortSeg, QStringLiteral("seg"), &segmentedFlat, &error),
          "segmented flat GPX parses");
    check(RouteAnalyzer::analyze(&segmentedFlat, RouteAnalysisOptions{}, &error),
          "segmented flat GPX analyzes");
    for (const RouteSegment &seg : segmentedFlat.segments) {
        check(seg.kind != TerrainKind::Unknown,
              "routes with elevation absorb Unknown segments into neighboring terrain",
              QString::number(static_cast<int>(seg.kind)));
    }

    // Route repeat duplicates distance, ascent, descent and segments
    const GpxRoute repeated = RouteAnalyzer::repeatRoute(route, 3);
    check(qAbs(repeated.distanceMeters - route.distanceMeters * 3.0) < 0.01, "repeatRoute triples distance");
    check(qAbs(repeated.ascentMeters - route.ascentMeters * 3.0) < 0.01, "repeatRoute triples ascent");
    check(repeated.segments.size() == route.segments.size() * 3, "repeatRoute triples segment count");
    check(repeated.points.size() == route.points.size() * 3, "repeatRoute triples point count");

    // GPS position & elevation interpolation + FIT export
    check(position.hasPosition && position.latitude > 49.9 && position.longitude > 14.0,
          "distance interpolation returns GPS coordinates");
    RecordedActivity gpsAct;
    gpsAct.workoutName = QStringLiteral("Klinovec");
    gpsAct.startedAtSec = 1700000000;
    gpsAct.endedAtSec = 1700000010;
    gpsAct.durationSeconds = 10;
    gpsAct.elapsedSeconds = 10;
    gpsAct.distanceMeters = 100.0;
    gpsAct.routeAscentMeters = 25.0;
    gpsAct.routeDescentMeters = 5.0;
    ActivitySample s;
    s.timestampSec = 1700000001;
    s.elapsedSec = 1;
    s.distanceMeters = 50.0;
    s.speedKmh = 30.0;
    s.powerWatts = 250.0;
    s.hasPower = true;
    s.latitude = position.latitude;
    s.longitude = position.longitude;
    s.elevationMeters = position.elevationMeters;
    s.hasPosition = position.hasPosition;
    s.hasElevation = position.hasElevation;
    gpsAct.samples.append(s);
    const QByteArray fitBytes = FitExporter::encodeActivity(gpsAct, &error);
    check(!fitBytes.isEmpty() && fitBytes.size() > 100, "FIT export with GPS & elevation succeeds", error);

    return 0;
}
