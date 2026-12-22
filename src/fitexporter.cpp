#include "fitexporter.h"
#include <QByteArray>
#include <QDateTime>
#include <QDebug>
#include <QFile>
#include <QtGlobal>
#include <algorithm>

namespace {

constexpr qint64 kFitEpochUnixOffset = 631065600LL; // 1989-12-31T00:00:00Z

void appendU8(QByteArray &buf, quint8 v)
{
    buf.append(static_cast<char>(v));
}

void appendU16LE(QByteArray &buf, quint16 v)
{
    buf.append(static_cast<char>(v & 0xFF));
    buf.append(static_cast<char>((v >> 8) & 0xFF));
}

void appendU32LE(QByteArray &buf, quint32 v)
{
    buf.append(static_cast<char>(v & 0xFF));
    buf.append(static_cast<char>((v >> 8) & 0xFF));
    buf.append(static_cast<char>((v >> 16) & 0xFF));
    buf.append(static_cast<char>((v >> 24) & 0xFF));
}

void appendStringFixed(QByteArray &buf, const QByteArray &utf8, quint8 fieldSize)
{
    QByteArray out(fieldSize, '\0');
    const int copyLen = qMin<int>(utf8.size(), qMax(0, static_cast<int>(fieldSize) - 1));
    if (copyLen > 0) {
        std::copy_n(utf8.constData(), copyLen, out.data());
    }
    buf.append(out);
}

quint16 computeFitCrc(const QByteArray &data)
{
    static constexpr quint16 kCrcTable[16] = {
        0x0000, 0xCC01, 0xD801, 0x1400,
        0xF001, 0x3C00, 0x2800, 0xE401,
        0xA001, 0x6C00, 0x7800, 0xB401,
        0x5000, 0x9C01, 0x8801, 0x4400
    };
    quint16 crc = 0;
    for (unsigned char byte : data) {
        quint16 tmp = kCrcTable[crc & 0x0F];
        crc = (crc >> 4) & 0x0FFF;
        crc = crc ^ tmp ^ kCrcTable[byte & 0x0F];

        tmp = kCrcTable[crc & 0x0F];
        crc = (crc >> 4) & 0x0FFF;
        crc = crc ^ tmp ^ kCrcTable[(byte >> 4) & 0x0F];
    }
    return crc;
}

quint32 toFitTimestamp(qint64 unixSec)
{
    const qint64 diff = unixSec - kFitEpochUnixOffset;
    return diff > 0 ? static_cast<quint32>(diff) : 0u;
}

struct FieldSpec {
    quint8 num;
    quint8 size;
    quint8 baseType;
};

void appendDefinition(QByteArray &buf, quint8 localType, quint16 globalMesgNum, const QList<FieldSpec> &fields)
{
    appendU8(buf, static_cast<quint8>(0x40 | (localType & 0x0F)));
    appendU8(buf, 0x00); // reserved
    appendU8(buf, 0x00); // little-endian architecture
    appendU16LE(buf, globalMesgNum);
    appendU8(buf, static_cast<quint8>(fields.size()));
    for (const auto &f : fields) {
        appendU8(buf, f.num);
        appendU8(buf, f.size);
        appendU8(buf, f.baseType);
    }
}

quint16 clampU16Speed(double speedKmh)
{
    const qint64 mms = qRound64((qMax(0.0, speedKmh) / 3.6) * 1000.0);
    return static_cast<quint16>(qBound<qint64>(qint64{0}, mms, qint64{65534}));
}

quint32 clampU32Speed(double speedKmh)
{
    const qint64 mms = qRound64((qMax(0.0, speedKmh) / 3.6) * 1000.0);
    return static_cast<quint32>(qMax<qint64>(0, mms));
}

quint32 clampDistanceCm(double meters)
{
    const qint64 cm = qRound64(qMax(0.0, meters) * 100.0);
    return static_cast<quint32>(qMax<qint64>(0, cm));
}

qint32 encodeSemicircles(double degrees, bool valid)
{
    if (!valid || !std::isfinite(degrees)) return std::numeric_limits<qint32>::max();
    constexpr double kDegToSemi = 2147483648.0 / 180.0;
    const qint64 semi = qRound64(qBound(-180.0, degrees, 180.0) * kDegToSemi);
    return static_cast<qint32>(qBound<qint64>(
        static_cast<qint64>(std::numeric_limits<qint32>::min()),
        semi,
        static_cast<qint64>(std::numeric_limits<qint32>::max() - 1)));
}

quint32 encodeEnhancedAltitude(double meters, bool valid)
{
    if (!valid || !std::isfinite(meters)) return 0xFFFFFFFFu;
    const qint64 encoded = qRound64((qBound(-500.0, meters, 800000.0) + 500.0) * 5.0);
    return static_cast<quint32>(qBound<qint64>(0, encoded, 0xFFFFFFFEu));
}

void appendS32LE(QByteArray &out, qint32 v)
{
    appendU32LE(out, static_cast<quint32>(v));
}

quint8 clampU8Metric(int val, bool valid)
{
    if (!valid || val < 0) return 0xFF;
    return static_cast<quint8>(qBound(0, val, 254));
}

quint16 clampU16Power(double watts, bool valid)
{
    if (!valid || watts < 0.0) return 0xFFFF;
    return static_cast<quint16>(qBound(0, qRound(watts), 65534));
}

} // namespace

QByteArray FitExporter::encodeActivity(const RecordedActivity &activity, QString *error)
{
    qDebug() << "[FIT-EXPORT] Exporting activity" << activity.workoutName
             << "samples=" << activity.samples.size();
    if (activity.samples.isEmpty()) {
        qWarning() << "[FIT-EXPORT] Aborted in-memory encoding: no recorded 1 Hz samples";
        if (error) *error = QStringLiteral("No recorded 1 Hz samples are available to export.");
        return {};
    }

    const qint64 startUnix = activity.startedAtSec > 0
        ? activity.startedAtSec
        : activity.samples.first().timestampSec;
    const qint64 endUnix = activity.endedAtSec >= startUnix
        ? activity.endedAtSec
        : activity.samples.last().timestampSec;
    const quint32 fitStart = toFitTimestamp(startUnix);
    const quint32 fitEnd = toFitTimestamp(endUnix);
    const int localOffsetSec = QDateTime::fromSecsSinceEpoch(endUnix).offsetFromUtc();
    const quint32 fitEndLocal = toFitTimestamp(endUnix + localOffsetSec);

    QByteArray payload;

    // 1. file_id (global 0)
    // Identify this file as produced by Kinetiqo Trainer. Do not impersonate a
    // Garmin device: manufacturer 255 is the FIT "development" manufacturer
    // namespace, and product 1 is Kinetiqo Trainer's app-local product ID.
    // The serial is an application identifier, not a physical-device serial.
    static constexpr quint16 kDevelopmentManufacturerId = 255;
    static constexpr quint16 kKinetiqoProductId = 1;
    static constexpr quint32 kKinetiqoSerialNumber = 1262838833u;
    static constexpr quint16 kSoftwareVersion = 1;
    static constexpr char kDeviceProductName[] = "Kinetiqo Trainer";
    static constexpr quint8 kProductNameFieldSize = 20;
    appendDefinition(payload, 0, 0, {
        {0, 1, 0x00},                     // type: enum (4 = activity)
        {1, 2, 0x84},                     // manufacturer: uint16 (1 = garmin)
        {2, 2, 0x84},                     // product: uint16 (3122 = edge_830)
        {3, 4, 0x8C},                     // serial_number: uint32z
        {4, 4, 0x86},                     // time_created: uint32
        {8, kProductNameFieldSize, 0x07}  // product_name: string
    });
    appendU8(payload, 0x00);
    appendU8(payload, 4); // activity
    appendU16LE(payload, kDevelopmentManufacturerId);
    appendU16LE(payload, kKinetiqoProductId);
    appendU32LE(payload, kKinetiqoSerialNumber);
    appendU32LE(payload, fitStart);
    appendStringFixed(payload, QByteArray(kDeviceProductName), kProductNameFieldSize);

    // 2. file_creator (global 49)
    appendDefinition(payload, 1, 49, {
        {0, 2, 0x84} // software_version
    });
    appendU8(payload, 0x01);
    appendU16LE(payload, kSoftwareVersion);

    // 2b. device_info (global 23) -> primary recording device
    appendDefinition(payload, 7, 23, {
        {253, 4, 0x86},                    // timestamp
        {0, 1, 0x02},                      // device_index (0 = creator)
        {2, 2, 0x84},                      // manufacturer (255 = development)
        {3, 4, 0x8C},                      // serial_number
        {4, 2, 0x84},                      // product (1 = Kinetiqo Trainer)
        {5, 2, 0x84},                      // software_version
        {25, 1, 0x00},                     // source_type (5 = local)
        {27, kProductNameFieldSize, 0x07}  // product_name
    });
    appendU8(payload, 0x07);
    appendU32LE(payload, fitStart);
    appendU8(payload, 0);
    appendU16LE(payload, kDevelopmentManufacturerId);
    appendU32LE(payload, kKinetiqoSerialNumber);
    appendU16LE(payload, kKinetiqoProductId);
    appendU16LE(payload, kSoftwareVersion);
    appendU8(payload, 5); // local
    appendStringFixed(payload, QByteArray(kDeviceProductName), kProductNameFieldSize);

    // 3. event (global 21) -> timer start
    appendDefinition(payload, 2, 21, {
        {253, 4, 0x86}, // timestamp
        {0, 1, 0x00},   // event (0 = timer)
        {1, 1, 0x00}    // event_type (0 = start, 4 = stop_all)
    });
    appendU8(payload, 0x02);
    appendU32LE(payload, fitStart);
    appendU8(payload, 0);
    appendU8(payload, 0);

    // 4. record (global 20) -> 1 Hz telemetry records
    const bool hasRouteGpsOrElevation = std::any_of(
        activity.samples.cbegin(), activity.samples.cend(),
        [](const ActivitySample &s) { return s.hasPosition || s.hasElevation; });
    QList<FieldSpec> recordFields{
        {253, 4, 0x86}, // timestamp
        {3, 1, 0x02},   // heart_rate (uint8 bpm)
        {4, 1, 0x02},   // cadence (uint8 rpm)
        {5, 4, 0x86},   // distance (cm)
        {6, 2, 0x84},   // speed (mm/s)
        {7, 2, 0x84},   // power (W)
        {73, 4, 0x86}   // enhanced_speed (mm/s)
    };
    if (hasRouteGpsOrElevation) {
        recordFields.append({0, 4, 0x85});  // position_lat (sint32 semicircles)
        recordFields.append({1, 4, 0x85});  // position_long (sint32 semicircles)
        recordFields.append({78, 4, 0x86}); // enhanced_altitude (uint32 5*(m+500))
    }
    appendDefinition(payload, 3, 20, recordFields);
    // Activity records and HRV messages are emitted together in timestamp order.
    // Garmin HRV (global message 78) is deliberately NOT timestamped: its field 0
    // is an array of RR intervals in seconds (scale 1000), synchronized by its
    // position among timestamped record/event messages in the FIT stream.
    for (const auto &s : activity.samples) {
        appendU8(payload, 0x03);
        appendU32LE(payload, toFitTimestamp(s.timestampSec));
        appendU8(payload, clampU8Metric(s.heartRateBpm, s.hasHeartRate));
        appendU8(payload, clampU8Metric(s.cadenceRpm, s.hasCadence));
        appendU32LE(payload, clampDistanceCm(s.distanceMeters));
        appendU16LE(payload, clampU16Speed(s.speedKmh));
        appendU16LE(payload, clampU16Power(s.powerWatts, s.hasPower));
        appendU32LE(payload, clampU32Speed(s.speedKmh));
        if (hasRouteGpsOrElevation) {
            appendS32LE(payload, encodeSemicircles(s.latitude, s.hasPosition));
            appendS32LE(payload, encodeSemicircles(s.longitude, s.hasPosition));
            appendU32LE(payload, encodeEnhancedAltitude(s.elevationMeters, s.hasElevation));
        }

        // Only real sensor-provided RR intervals are exported; BPM alone is not HRV.
        QList<quint16> rr;
        for (double ms : s.rrIntervalsMs) {
            if (ms >= 250.0 && ms <= 2500.0)
                rr.append(static_cast<quint16>(qBound(1, qRound(ms), 65534)));
        }
        for (qsizetype first = 0; first < rr.size(); first += 127) {
            const qsizetype count = qMin<qsizetype>(127, rr.size() - first);
            // HRV has exactly one field: time[] (uint16, seconds x 1000).
            // Do not add field 253 timestamp; FIT HRV messages are not timestamped.
            appendDefinition(payload, 8, 78, {{0, static_cast<quint8>(count * 2), 0x84}});
            appendU8(payload, 0x08);
            for (qsizetype i = 0; i < count; ++i) appendU16LE(payload, rr.at(first + i));
        }
    }

    // Respiration Rate global message 297. Values are breaths/minute, scale 100.
    for (const auto &sample : activity.samples) {
        if (!sample.hasRespirationRate || sample.respirationRateBrpm <= 0.0 || sample.respirationRateBrpm > 100.0) continue;
        appendDefinition(payload, 9, 297, {{253,4,0x86},{1,2,0x84}});
        appendU8(payload, 0x09);
        appendU32LE(payload, toFitTimestamp(sample.timestampSec));
        appendU16LE(payload, static_cast<quint16>(qBound(1, qRound(sample.respirationRateBrpm * 100.0), 10000)));
    }

    // 5. lap (global 19)
    QList<ActivityLap> laps = activity.laps;
    if (laps.isEmpty()) {
        ActivityLap fallback;
        fallback.lapIndex = 0;
        fallback.startTimeSec = startUnix;
        fallback.totalElapsedSec = qMax(1, activity.elapsedSeconds);
        fallback.totalTimerSec = qMax(1, activity.durationSeconds);
        fallback.distanceMeters = activity.distanceMeters;
        fallback.avgPowerWatts = activity.avgPowerWatts;
        fallback.maxPowerWatts = activity.maxPowerWatts;
        fallback.avgHeartRate = activity.avgHeartRate;
        fallback.maxHeartRate = activity.maxHeartRate;
        fallback.avgCadence = activity.avgCadence;
        fallback.maxCadence = activity.maxCadence;
        fallback.avgSpeedKmh = activity.avgSpeedKmh;
        fallback.maxSpeedKmh = activity.maxSpeedKmh;
        laps.append(fallback);
    }
    appendDefinition(payload, 4, 19, {
        {253, 4, 0x86}, // timestamp
        {2, 4, 0x86},   // start_time
        {7, 4, 0x86},   // total_elapsed_time (ms)
        {8, 4, 0x86},   // total_timer_time (ms)
        {9, 4, 0x86},   // total_distance (cm)
        {13, 2, 0x84},  // avg_speed (mm/s)
        {14, 2, 0x84},  // max_speed (mm/s)
        {15, 1, 0x02},  // avg_heart_rate
        {16, 1, 0x02},  // max_heart_rate
        {17, 1, 0x02},  // avg_cadence
        {18, 1, 0x02},  // max_cadence
        {19, 2, 0x84},  // avg_power
        {20, 2, 0x84},  // max_power
        {25, 1, 0x00},  // sport (2 = cycling)
        {39, 1, 0x00}   // sub_sport (6 = indoor_cycling)
    });
    for (const auto &lap : laps) {
        const qint64 lapStart = lap.startTimeSec > 0 ? lap.startTimeSec : startUnix;
        const qint64 lapEnd = lapStart + qMax(1, lap.totalElapsedSec);
        appendU8(payload, 0x04);
        appendU32LE(payload, toFitTimestamp(lapEnd));
        appendU32LE(payload, toFitTimestamp(lapStart));
        appendU32LE(payload, static_cast<quint32>(qMax(1, lap.totalElapsedSec)) * 1000u);
        appendU32LE(payload, static_cast<quint32>(qMax(1, lap.totalTimerSec)) * 1000u);
        appendU32LE(payload, clampDistanceCm(lap.distanceMeters));
        appendU16LE(payload, clampU16Speed(lap.avgSpeedKmh));
        appendU16LE(payload, clampU16Speed(lap.maxSpeedKmh));
        appendU8(payload, clampU8Metric(lap.avgHeartRate, lap.maxHeartRate > 0 || lap.avgHeartRate > 0));
        appendU8(payload, clampU8Metric(lap.maxHeartRate, lap.maxHeartRate > 0));
        appendU8(payload, clampU8Metric(lap.avgCadence, lap.maxCadence > 0 || lap.avgCadence > 0));
        appendU8(payload, clampU8Metric(lap.maxCadence, lap.maxCadence > 0));
        appendU16LE(payload, clampU16Power(lap.avgPowerWatts, lap.maxPowerWatts > 0.0 || lap.avgPowerWatts > 0.0));
        appendU16LE(payload, clampU16Power(lap.maxPowerWatts, lap.maxPowerWatts > 0.0));
        appendU8(payload, 2); // cycling
        appendU8(payload, 6); // indoor_cycling
    }

    // 6. event -> timer stop_all
    appendU8(payload, 0x02);
    appendU32LE(payload, fitEnd);
    appendU8(payload, 0);
    appendU8(payload, 4);

    // 7. session (global 18)
    appendDefinition(payload, 5, 18, {
        {253, 4, 0x86}, // timestamp
        {0, 1, 0x00},   // event (9 = session)
        {1, 1, 0x00},   // event_type (1 = stop)
        {2, 4, 0x86},   // start_time
        {5, 1, 0x00},   // sport
        {6, 1, 0x00},   // sub_sport
        {7, 4, 0x86},   // total_elapsed_time (ms)
        {8, 4, 0x86},   // total_timer_time (ms)
        {9, 4, 0x86},   // total_distance (cm)
        {11, 2, 0x84},  // estimated total_calories (kcal; 1 kJ mechanical work ~= 1 kcal)
        {14, 2, 0x84},  // avg_speed
        {15, 2, 0x84},  // max_speed
        {16, 1, 0x02},  // avg_heart_rate
        {17, 1, 0x02},  // max_heart_rate
        {18, 1, 0x02},  // avg_cadence
        {19, 1, 0x02},  // max_cadence
        {20, 2, 0x84},  // avg_power
        {21, 2, 0x84},  // max_power
        {26, 2, 0x84},  // num_laps
        {34, 2, 0x84},  // normalized_power
        {35, 2, 0x84},  // training_stress_score (0.1)
        {36, 2, 0x84},  // intensity_factor (0.001)
        {45, 2, 0x84},  // threshold_power
        {48, 4, 0x86},  // total_work (J)
        {22, 2, 0x84},  // total_ascent (m)
        {23, 2, 0x84}   // total_descent (m)
    });
    const quint32 timerMs = static_cast<quint32>(qMax(1, activity.durationSeconds)) * 1000u;
    const quint32 elapsedMs = static_cast<quint32>(qMax(qMax(1, activity.durationSeconds), activity.elapsedSeconds)) * 1000u;
    appendU8(payload, 0x05);
    appendU32LE(payload, fitEnd);
    appendU8(payload, 9); // session
    appendU8(payload, 1); // stop
    appendU32LE(payload, fitStart);
    appendU8(payload, 2); // cycling
    appendU8(payload, 6); // indoor_cycling
    appendU32LE(payload, elapsedMs);
    appendU32LE(payload, timerMs);
    appendU32LE(payload, clampDistanceCm(activity.distanceMeters));
    // Kinetiqo's current calorie estimate follows the common cycling
    // approximation of 1 kcal per kJ of accumulated mechanical work. This is
    // not Garmin's physiological calorie model; total_work is written below
    // separately in joules.
    appendU16LE(payload, static_cast<quint16>(qBound(0, qRound(activity.totalWorkKj), 65534)));
    appendU16LE(payload, clampU16Speed(activity.avgSpeedKmh));
    appendU16LE(payload, clampU16Speed(activity.maxSpeedKmh));
    appendU8(payload, clampU8Metric(activity.avgHeartRate, activity.maxHeartRate > 0 || activity.avgHeartRate > 0));
    appendU8(payload, clampU8Metric(activity.maxHeartRate, activity.maxHeartRate > 0));
    appendU8(payload, clampU8Metric(activity.avgCadence, activity.maxCadence > 0 || activity.avgCadence > 0));
    appendU8(payload, clampU8Metric(activity.maxCadence, activity.maxCadence > 0));
    appendU16LE(payload, clampU16Power(activity.avgPowerWatts, activity.maxPowerWatts > 0.0 || activity.avgPowerWatts > 0.0));
    appendU16LE(payload, clampU16Power(activity.maxPowerWatts, activity.maxPowerWatts > 0.0));
    appendU16LE(payload, static_cast<quint16>(laps.size()));
    appendU16LE(payload, clampU16Power(activity.normalizedPowerWatts, activity.normalizedPowerWatts > 0.0));
    appendU16LE(payload, static_cast<quint16>(qBound(0, qRound(activity.tss * 10.0), 65534)));
    appendU16LE(payload, static_cast<quint16>(qBound(0, qRound(activity.intensityFactor * 1000.0), 65534)));
    appendU16LE(payload, static_cast<quint16>(qBound(0, activity.ftpWatts, 65534)));
    appendU32LE(payload, static_cast<quint32>(qMax<qint64>(0, qRound64(activity.totalWorkKj * 1000.0))));
    appendU16LE(payload, activity.routeAscentMeters > 0.0
        ? static_cast<quint16>(qBound(0, qRound(activity.routeAscentMeters), 65534)) : 0xFFFFu);
    appendU16LE(payload, activity.routeDescentMeters > 0.0
        ? static_cast<quint16>(qBound(0, qRound(activity.routeDescentMeters), 65534)) : 0xFFFFu);

    // 8. activity (global 34)
    appendDefinition(payload, 6, 34, {
        {253, 4, 0x86}, // timestamp
        {0, 4, 0x86},   // total_timer_time (ms)
        {1, 2, 0x84},   // num_sessions
        {2, 1, 0x00},   // type (0 = manual)
        {3, 1, 0x00},   // event (26 = activity)
        {4, 1, 0x00},   // event_type (1 = stop)
        {5, 4, 0x86}    // local_timestamp
    });
    appendU8(payload, 0x06);
    appendU32LE(payload, fitEnd);
    appendU32LE(payload, timerMs);
    appendU16LE(payload, 1);
    appendU8(payload, 0);
    appendU8(payload, 26);
    appendU8(payload, 1);
    appendU32LE(payload, fitEndLocal);

    // 14-byte FIT header + header CRC + payload + file CRC
    QByteArray header;
    appendU8(header, 14);
    appendU8(header, 0x20); // protocol 2.0
    appendU16LE(header, 2113);
    appendU32LE(header, static_cast<quint32>(payload.size()));
    header.append(".FIT");
    appendU16LE(header, computeFitCrc(header));

    QByteArray out = header + payload;
    appendU16LE(out, computeFitCrc(out));

    return out;
}

bool FitExporter::writeFile(const RecordedActivity &activity, const QString &path, QString *error)
{
    const QByteArray out = encodeActivity(activity, error);
    if (out.isEmpty()) return false;
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly)) {
        const QString err = file.errorString();
        qCritical() << "[FIT-EXPORT] Failed to open" << path << "for writing:" << err;
        if (error) *error = err;
        return false;
    }
    if (file.write(out) != out.size()) {
        const QString err = file.errorString();
        qCritical() << "[FIT-EXPORT] Failed to write FIT payload to" << path << ":" << err;
        if (error) *error = err;
        return false;
    }
    qInfo() << "[FIT-EXPORT] Exported" << out.size() << "bytes to" << path;
    return true;
}
