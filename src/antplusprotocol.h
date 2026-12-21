#pragma once

#include <QByteArray>
#include <QJsonObject>
#include <QList>
#include <QString>
#include <cstdint>

namespace AntPlus {

inline constexpr uint16_t kAntUsbVid = 0x0FCF;
inline constexpr uint16_t kAntUsb2Pid = 0x1008;
inline constexpr uint16_t kAntUsbmPid = 0x1009;
inline constexpr uint8_t kAntSyncByte = 0xA4;
inline constexpr uint8_t kAntRfFrequency = 57; // 2457 MHz

enum class MessageId : uint8_t {
    UnassignChannel = 0x41,
    AssignChannel = 0x42,
    SetChannelPeriod = 0x43,
    SetSearchTimeout = 0x44,
    SetChannelRfFreq = 0x45,
    SetNetworkKey = 0x46,
    ResetSystem = 0x4A,
    OpenChannel = 0x4B,
    CloseChannel = 0x4C,
    RequestMessage = 0x4D,
    BroadcastData = 0x4E,
    AcknowledgedData = 0x4F,
    ChannelResponse = 0x40,
    SetChannelId = 0x51,
    EnableExtendedMessages = 0x66,
    LibConfig = 0x6E,
    StartupMessage = 0x6F,
    SetLowPrioritySearchTimeout = 0x63,
    Capabilities = 0x54,
};

enum class DeviceType : uint8_t {
    BikePower = 11,
    FitnessEquipment = 17,
    HeartRate = 120,
    BikeSpeedCadence = 121,
    BikeCadence = 122,
};

struct DeviceId {
    uint16_t deviceNumber = 0;
    uint8_t deviceType = 0;
    uint8_t transmissionType = 0;

    bool isValid() const { return deviceNumber != 0 && deviceType != 0; }
    bool operator==(const DeviceId &other) const = default;
    QString key() const;
    QJsonObject toJson() const;
};

struct Frame {
    uint8_t msgId = 0;
    QByteArray data;
};

struct CrankCadenceState {
    bool hasSample = false;
    uint16_t lastEventTime = 0;
    uint16_t lastRevolutions = 0;
    qint64 lastChangeMs = 0;
    int lastRpm = 0;
};

struct HeartRateRrState {
    bool hasLastBeat = false;
    uint8_t lastBeatCount = 0;
    uint16_t lastBeatTime = 0;
};

struct TelemetrySample {
    bool hasPower = false;
    double powerWatts = 0.0;
    bool hasCadence = false;
    int cadenceRpm = 0;
    bool hasHeartRate = false;
    int heartRateBpm = 0;
    QList<double> rrIntervalsMs;

    bool isEmpty() const
    {
        return !hasPower && !hasCadence && !hasHeartRate && rrIntervalsMs.isEmpty();
    }
    QJsonObject toJson() const;
};

QByteArray encodeFrame(uint8_t msgId, const QByteArray &data);
QList<Frame> decodeFrames(QByteArray &buffer);

QByteArray parseNetworkKey(const QString &text, QString *error = nullptr);
QByteArray defaultNetworkKey();

uint16_t channelPeriodForType(uint8_t deviceType);
QString profileNameForType(uint8_t deviceType);

// Parses extended DeviceId from a BroadcastData/AcknowledgedData frame payload.
DeviceId parseExtendedDeviceId(const QByteArray &frameData);

// Decodes an 8-byte ANT+ channel payload for a paired sensor.
TelemetrySample decodeTelemetryPayload(uint8_t deviceType, const QByteArray &payload,
                                       CrankCadenceState &cadenceState,
                                       HeartRateRrState &rrState,
                                       qint64 nowMs);

// Encodes an 8-byte ANT+ FE-C Page 49 (Target Power) payload.
QByteArray encodeFecTargetPowerPayload(int watts);

// Encodes an 8-byte ANT+ FE-C Page 48 (Basic Resistance) payload.
QByteArray encodeFecBasicResistancePayload(int resistancePercent);

} // namespace AntPlus
