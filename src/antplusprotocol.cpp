#include "antplusprotocol.h"

#include <QJsonArray>
#include <QtMath>
#include <algorithm>

namespace AntPlus {

namespace {

uint16_t readU16Le(const uint8_t *p)
{
    return static_cast<uint16_t>(p[0]) | (static_cast<uint16_t>(p[1]) << 8);
}

} // namespace

QString DeviceId::key() const
{
    return QStringLiteral("%1:%2:%3").arg(deviceNumber).arg(deviceType).arg(transmissionType);
}

QJsonObject DeviceId::toJson() const
{
    return QJsonObject{
        {QStringLiteral("deviceNumber"), static_cast<int>(deviceNumber)},
        {QStringLiteral("deviceType"), static_cast<int>(deviceType)},
        {QStringLiteral("transmissionType"), static_cast<int>(transmissionType)},
    };
}

QJsonObject TelemetrySample::toJson() const
{
    QJsonObject obj;
    obj.insert(QStringLiteral("power"), hasPower ? QJsonValue(powerWatts) : QJsonValue(QJsonValue::Null));
    obj.insert(QStringLiteral("cadence"), hasCadence ? QJsonValue(cadenceRpm) : QJsonValue(QJsonValue::Null));
    obj.insert(QStringLiteral("heartRate"), hasHeartRate ? QJsonValue(heartRateBpm) : QJsonValue(QJsonValue::Null));
    if (!rrIntervalsMs.isEmpty()) {
        QJsonArray arr;
        for (double rr : rrIntervalsMs)
            arr.append(rr);
        obj.insert(QStringLiteral("rrIntervalsMs"), arr);
    }
    return obj;
}

QByteArray encodeFrame(uint8_t msgId, const QByteArray &data)
{
    const uint8_t len = static_cast<uint8_t>(std::min<qsizetype>(data.size(), 255));
    QByteArray out;
    out.reserve(len + 4);
    out.append(static_cast<char>(kAntSyncByte));
    out.append(static_cast<char>(len));
    out.append(static_cast<char>(msgId));
    out.append(data.constData(), len);

    uint8_t checksum = 0;
    for (char c : out)
        checksum ^= static_cast<uint8_t>(c);
    out.append(static_cast<char>(checksum));
    return out;
}

QList<Frame> decodeFrames(QByteArray &buffer)
{
    QList<Frame> frames;
    while (buffer.size() >= 4) {
        const qsizetype syncPos = buffer.indexOf(static_cast<char>(kAntSyncByte));
        if (syncPos < 0) {
            buffer.clear();
            break;
        }
        if (syncPos > 0)
            buffer.remove(0, syncPos);
        if (buffer.size() < 4)
            break;

        const uint8_t len = static_cast<uint8_t>(buffer.at(1));
        const qsizetype totalLen = static_cast<qsizetype>(len) + 4;
        if (buffer.size() < totalLen)
            break;

        uint8_t checksum = 0;
        for (qsizetype i = 0; i < totalLen - 1; ++i)
            checksum ^= static_cast<uint8_t>(buffer.at(i));

        if (checksum == static_cast<uint8_t>(buffer.at(totalLen - 1))) {
            Frame f;
            f.msgId = static_cast<uint8_t>(buffer.at(2));
            f.data = buffer.mid(3, len);
            frames.append(std::move(f));
            buffer.remove(0, totalLen);
        } else {
            // Desynced; drop this sync byte and rescan.
            buffer.remove(0, 1);
        }
    }
    return frames;
}

QByteArray defaultNetworkKey()
{
    static constexpr uint8_t kKey[8] = {0xB9, 0xA5, 0x21, 0xFB, 0xBD, 0x72, 0xC3, 0x45};
    return QByteArray(reinterpret_cast<const char *>(kKey), 8);
}

QByteArray parseNetworkKey(const QString &text, QString *error)
{
    QString compact;
    compact.reserve(text.size());
    for (const QChar c : text) {
        if (!c.isSpace() && c != QLatin1Char(':') && c != QLatin1Char('-'))
            compact.append(c);
    }
    if (compact.size() != 16) {
        if (error) *error = QStringLiteral("ANT+ network key must contain exactly 16 hexadecimal characters");
        return {};
    }
    QByteArray out(8, 0);
    for (int i = 0; i < 8; ++i) {
        bool ok = false;
        const int byte = compact.mid(i * 2, 2).toInt(&ok, 16);
        if (!ok) {
            if (error) *error = QStringLiteral("ANT+ network key contains a non-hexadecimal character");
            return {};
        }
        out[i] = static_cast<char>(byte);
    }
    return out;
}

uint16_t channelPeriodForType(uint8_t deviceType)
{
    switch (deviceType) {
    case static_cast<uint8_t>(DeviceType::HeartRate): return 8070;
    case static_cast<uint8_t>(DeviceType::BikePower): return 8182;
    case static_cast<uint8_t>(DeviceType::FitnessEquipment): return 8192;
    case static_cast<uint8_t>(DeviceType::BikeSpeedCadence): return 8086;
    case static_cast<uint8_t>(DeviceType::BikeCadence): return 8102;
    default: return 8192;
    }
}

QString profileNameForType(uint8_t deviceType)
{
    switch (deviceType) {
    case static_cast<uint8_t>(DeviceType::HeartRate): return QStringLiteral("Heart Rate");
    case static_cast<uint8_t>(DeviceType::BikePower): return QStringLiteral("Bike Power");
    case static_cast<uint8_t>(DeviceType::FitnessEquipment): return QStringLiteral("Fitness Equipment");
    case static_cast<uint8_t>(DeviceType::BikeSpeedCadence): return QStringLiteral("Speed & Cadence");
    case static_cast<uint8_t>(DeviceType::BikeCadence): return QStringLiteral("Cadence");
    default: return QStringLiteral("ANT+ Device");
    }
}

DeviceId parseExtendedDeviceId(const QByteArray &frameData)
{
    if (frameData.size() < 13)
        return {};
    const auto *d = reinterpret_cast<const uint8_t *>(frameData.constData());
    const uint8_t byte9 = d[9];
    DeviceId id;
    if (frameData.size() >= 14 && (byte9 & 0x80) != 0 && (byte9 & 0x1F) == 0) {
        id.deviceNumber = readU16Le(d + 10);
        id.deviceType = d[12];
        id.transmissionType = d[13];
    } else {
        id.deviceNumber = readU16Le(d + 9);
        id.deviceType = d[11];
        id.transmissionType = d[12];
    }
    if (!id.isValid())
        return {};
    return id;
}

static void updateCrankCadence(uint16_t eventTime, uint16_t revolutions,
                               CrankCadenceState &state, qint64 nowMs,
                               TelemetrySample &sample)
{
    if (!state.hasSample) {
        state.hasSample = true;
        state.lastEventTime = eventTime;
        state.lastRevolutions = revolutions;
        state.lastChangeMs = nowMs;
        return;
    }
    if (revolutions != state.lastRevolutions) {
        const uint16_t dRev = static_cast<uint16_t>(revolutions - state.lastRevolutions);
        const uint16_t dTicks = static_cast<uint16_t>(eventTime - state.lastEventTime);
        state.lastEventTime = eventTime;
        state.lastRevolutions = revolutions;
        state.lastChangeMs = nowMs;
        if (dTicks > 0 && dRev < 32) {
            const int rpm = qRound((static_cast<double>(dRev) * 60.0 * 1024.0) / static_cast<double>(dTicks));
            if (rpm >= 0 && rpm <= 250) {
                state.lastRpm = rpm;
                sample.hasCadence = true;
                sample.cadenceRpm = rpm;
            }
        }
        return;
    }
    if (nowMs - state.lastChangeMs >= 3000 && state.lastRpm != 0) {
        state.lastRpm = 0;
        sample.hasCadence = true;
        sample.cadenceRpm = 0;
    }
}

TelemetrySample decodeTelemetryPayload(uint8_t deviceType, const QByteArray &payload,
                                       CrankCadenceState &cadenceState,
                                       HeartRateRrState &rrState,
                                       qint64 nowMs)
{
    TelemetrySample sample;
    if (payload.size() < 8)
        return sample;
    const auto *p = reinterpret_cast<const uint8_t *>(payload.constData());

    if (deviceType == static_cast<uint8_t>(DeviceType::HeartRate)) {
        const uint8_t hr = p[7];
        if (hr > 0) {
            sample.hasHeartRate = true;
            sample.heartRateBpm = hr;
        }
        const uint8_t page = p[0] & 0x7F;
        if (page == 4) {
            const uint16_t previous = readU16Le(p + 2);
            const uint16_t current = readU16Le(p + 4);
            const uint8_t beatCount = p[6];
            const uint16_t deltaTicks = static_cast<uint16_t>(current - previous);
            const bool consecutive = !rrState.hasLastBeat ||
                static_cast<uint8_t>(beatCount - rrState.lastBeatCount) == 1;
            if (consecutive && deltaTicks > 0) {
                const double rrMs = static_cast<double>(deltaTicks) * 1000.0 / 1024.0;
                if (rrMs >= 250.0 && rrMs <= 2500.0)
                    sample.rrIntervalsMs.append(rrMs);
            }
            rrState.hasLastBeat = true;
            rrState.lastBeatCount = beatCount;
            rrState.lastBeatTime = current;
        } else if (page == 0) {
            const uint16_t current = readU16Le(p + 4);
            const uint8_t beatCount = p[6];
            if (rrState.hasLastBeat &&
                static_cast<uint8_t>(beatCount - rrState.lastBeatCount) == 1) {
                const uint16_t deltaTicks = static_cast<uint16_t>(current - rrState.lastBeatTime);
                const double rrMs = static_cast<double>(deltaTicks) * 1000.0 / 1024.0;
                if (deltaTicks > 0 && rrMs >= 250.0 && rrMs <= 2500.0)
                    sample.rrIntervalsMs.append(rrMs);
            }
            rrState.hasLastBeat = true;
            rrState.lastBeatCount = beatCount;
            rrState.lastBeatTime = current;
        }
    } else if (deviceType == static_cast<uint8_t>(DeviceType::BikePower)) {
        const uint8_t page = p[0];
        if (page == 0x10) {
            const uint16_t power = readU16Le(p + 6);
            if (power != 0xFFFF) {
                sample.hasPower = true;
                sample.powerWatts = static_cast<double>(power);
            }
            if (p[3] != 0xFF) {
                sample.hasCadence = true;
                sample.cadenceRpm = p[3];
            }
        }
    } else if (deviceType == static_cast<uint8_t>(DeviceType::FitnessEquipment)) {
        const uint8_t page = p[0];
        if (page == 0x10) {
            if (p[6] != 0xFF && p[6] > 0) {
                sample.hasHeartRate = true;
                sample.heartRateBpm = p[6];
            }
        } else if (page == 0x19) {
            if (p[2] != 0xFF) {
                sample.hasCadence = true;
                sample.cadenceRpm = p[2];
            }
            const uint16_t rawPower = static_cast<uint16_t>(p[5]) | (static_cast<uint16_t>(p[6] & 0x0F) << 8);
            if (rawPower != 0x0FFF) {
                sample.hasPower = true;
                sample.powerWatts = static_cast<double>(rawPower);
            }
        }
    } else if (deviceType == static_cast<uint8_t>(DeviceType::BikeSpeedCadence)) {
        updateCrankCadence(readU16Le(p + 0), readU16Le(p + 2), cadenceState, nowMs, sample);
    } else if (deviceType == static_cast<uint8_t>(DeviceType::BikeCadence)) {
        updateCrankCadence(readU16Le(p + 4), readU16Le(p + 6), cadenceState, nowMs, sample);
    }

    return sample;
}

QByteArray encodeFecTargetPowerPayload(int watts)
{
    const int clamped = qBound(0, watts, 4000);
    const uint16_t quarterWatts = static_cast<uint16_t>(clamped * 4);
    QByteArray out(8, static_cast<char>(0xFF));
    out[0] = static_cast<char>(0x31);
    out[6] = static_cast<char>(quarterWatts & 0xFF);
    out[7] = static_cast<char>((quarterWatts >> 8) & 0xFF);
    return out;
}

QByteArray encodeFecBasicResistancePayload(int resistancePercent)
{
    const int clamped = qBound(0, resistancePercent, 100);
    QByteArray out(8, static_cast<char>(0xFF));
    out[0] = static_cast<char>(0x30);
    out[7] = static_cast<char>(clamped * 2);
    return out;
}

} // namespace AntPlus
