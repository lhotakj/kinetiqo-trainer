#include "gpximporter.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QFile>
#include <QFileInfo>
#include <QXmlStreamReader>
#include <cmath>

namespace {
bool parseFiniteDouble(const QString &text, double *value)
{
    bool ok = false;
    const double parsed = text.toDouble(&ok);
    if (!ok || !std::isfinite(parsed)) return false;
    if (value) *value = parsed;
    return true;
}

bool readTrackPoint(QXmlStreamReader &xml, RoutePoint *point)
{
    if (!point) return false;
    const auto attributes = xml.attributes();
    double latitude = 0.0;
    double longitude = 0.0;
    if (!parseFiniteDouble(attributes.value(QStringLiteral("lat")).toString(), &latitude) ||
        !parseFiniteDouble(attributes.value(QStringLiteral("lon")).toString(), &longitude) ||
        latitude < -90.0 || latitude > 90.0 || longitude < -180.0 || longitude > 180.0) {
        xml.skipCurrentElement();
        return false;
    }

    point->latitude = latitude;
    point->longitude = longitude;
    while (xml.readNextStartElement()) {
        const QString element = xml.name().toString();
        if (element == QLatin1String("ele")) {
            double elevation = 0.0;
            if (parseFiniteDouble(xml.readElementText(QXmlStreamReader::SkipChildElements), &elevation) &&
                elevation >= -12000.0 && elevation <= 100000.0) {
                point->elevationMeters = elevation;
                point->hasElevation = true;
            }
        } else if (element == QLatin1String("time")) {
            const QString rawTime = xml.readElementText(QXmlStreamReader::SkipChildElements);
            QDateTime time = QDateTime::fromString(rawTime, Qt::ISODateWithMs);
            if (!time.isValid()) time = QDateTime::fromString(rawTime, Qt::ISODate);
            if (time.isValid()) point->timestampSec = time.toSecsSinceEpoch();
        } else {
            xml.skipCurrentElement();
        }
    }
    return true;
}
}

bool GpxImporter::readFile(const QString &path, GpxRoute *route, QString *error)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        if (error) *error = QStringLiteral("Could not open GPX file: %1").arg(file.errorString());
        return false;
    }
    if (file.size() <= 0 || file.size() > MaximumFileBytes) {
        if (error) *error = QStringLiteral("GPX file must be between 1 byte and 50 MB.");
        return false;
    }
    const QByteArray data = file.readAll();
    if (!parseData(data, QFileInfo(path).completeBaseName(), route, error)) return false;
    route->sourceFilename = QFileInfo(path).fileName();
    route->originalGpx = data;
    route->sourceSha256 = QString::fromLatin1(QCryptographicHash::hash(data, QCryptographicHash::Sha256).toHex());
    return true;
}

bool GpxImporter::parseData(const QByteArray &data, const QString &fallbackName,
                            GpxRoute *route, QString *error)
{
    if (!route) {
        if (error) *error = QStringLiteral("No GPX route output was supplied.");
        return false;
    }
    if (data.isEmpty() || data.size() > MaximumFileBytes) {
        if (error) *error = QStringLiteral("GPX content is empty or exceeds the 50 MB import limit.");
        return false;
    }

    GpxRoute parsed;
    parsed.name = fallbackName.trimmed();
    parsed.originalGpx = data;
    parsed.sourceSha256 = QString::fromLatin1(QCryptographicHash::hash(data, QCryptographicHash::Sha256).toHex());

    QXmlStreamReader xml(data);
    QList<RoutePoint> trackPoints;
    QList<RoutePoint> routePoints;
    QString currentTrackName;
    bool inTrack = false;
    bool inRoute = false;
    bool inTrackSegment = false;
    bool nextPointStartsSegment = false;
    int segmentIndex = -1;
    int pointCount = 0;

    while (!xml.atEnd()) {
        xml.readNext();
        if (xml.tokenType() == QXmlStreamReader::DTD) {
            if (error) *error = QStringLiteral("GPX files containing a document type declaration are not accepted.");
            return false;
        }
        if (!xml.isStartElement()) continue;

        const QString element = xml.name().toString();
        if (element == QLatin1String("trk")) {
            inTrack = true;
            inRoute = false;
            currentTrackName.clear();
            nextPointStartsSegment = true;
        } else if (element == QLatin1String("rte")) {
            inTrack = false;
            inRoute = true;
            currentTrackName.clear();
            nextPointStartsSegment = true;
        } else if (element == QLatin1String("trkseg") && inTrack) {
            inTrackSegment = true;
            ++segmentIndex;
            nextPointStartsSegment = true;
        } else if (element == QLatin1String("name") && (inTrack || inRoute) && currentTrackName.isEmpty()) {
            currentTrackName = xml.readElementText(QXmlStreamReader::SkipChildElements).trimmed();
            if (!currentTrackName.isEmpty() && parsed.name == fallbackName) parsed.name = currentTrackName;
        } else if ((element == QLatin1String("trkpt") && inTrack && inTrackSegment) ||
                   (element == QLatin1String("rtept") && inRoute)) {
            RoutePoint point;
            if (readTrackPoint(xml, &point)) {
                if (++pointCount > MaximumTrackPoints) {
                    if (error) *error = QStringLiteral("GPX route exceeds the 1,000,000 point safety limit.");
                    return false;
                }
                point.trackSegment = inRoute ? 0 : qMax(0, segmentIndex);
                point.segmentBreak = nextPointStartsSegment;
                nextPointStartsSegment = false;
                (inTrack ? trackPoints : routePoints).append(point);
            }
        } else if (element == QLatin1String("trkseg") && inTrack) {
            inTrackSegment = false;
        }
    }

    if (xml.hasError()) {
        if (error) *error = QStringLiteral("Invalid GPX XML: %1").arg(xml.errorString());
        return false;
    }

    parsed.points = !trackPoints.isEmpty() ? trackPoints : routePoints;
    if (parsed.points.size() < 2) {
        if (error) *error = QStringLiteral("GPX contains fewer than two valid route points.");
        return false;
    }
    if (parsed.name.trimmed().isEmpty()) parsed.name = QStringLiteral("Imported route");
    *route = std::move(parsed);
    return true;
}
