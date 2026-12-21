#include "../src/antplusprotocol.h"
#include <QByteArray>
#ifdef NDEBUG
#undef NDEBUG
#endif
#include <cassert>

int main()
{
    // Frame encode/decode roundtrip with leading garbage and partial frame.
    const QByteArray payload = QByteArray::fromHex("000102");
    const QByteArray frame = AntPlus::encodeFrame(0x46, payload);
    assert(frame.size() == 7);
    QByteArray stream = QByteArray::fromHex("FF00") + frame + frame.left(3);
    const auto decoded = AntPlus::decodeFrames(stream);
    assert(decoded.size() == 1);
    assert(decoded.first().msgId == 0x46);
    assert(decoded.first().data == payload);
    assert(stream == frame.left(3));

    // Network key parsing.
    assert(AntPlus::defaultNetworkKey().size() == 8);
    assert(AntPlus::parseNetworkKey(QStringLiteral("B9:A5:21:FB:BD:72:C3:45")) == AntPlus::defaultNetworkKey());
    QString err;
    assert(AntPlus::parseNetworkKey(QStringLiteral("1234"), &err).isEmpty() && !err.isEmpty());

    // Extended device ID parsing (both 13-byte legacy and 14-byte LibConfig format).
    QByteArray legacy(13, 0);
    legacy[9] = 0x39;
    legacy[10] = 0x30; // 0x3039 = 12345
    legacy[11] = 17;   // FitnessEquipment
    legacy[12] = 5;
    const auto legacyId = AntPlus::parseExtendedDeviceId(legacy);
    assert(legacyId.deviceNumber == 12345 && legacyId.deviceType == 17 && legacyId.transmissionType == 5);

    QByteArray libcfg(14, 0);
    libcfg[9] = static_cast<char>(0x80);
    libcfg[10] = 0x2A;
    libcfg[11] = 0x00;
    libcfg[12] = 120; // HeartRate
    libcfg[13] = 1;
    const auto libcfgId = AntPlus::parseExtendedDeviceId(libcfg);
    assert(libcfgId.deviceNumber == 42 && libcfgId.deviceType == 120 && libcfgId.transmissionType == 1);

    // FE-C Page 25 (0x19) Trainer Data & Page 49 (0x31) Target Power.
    AntPlus::CrankCadenceState cad;
    AntPlus::HeartRateRrState rr;
    QByteArray fecPage25(8, 0);
    fecPage25[0] = 0x19;
    fecPage25[2] = 90;   // 90 rpm
    fecPage25[5] = 0xFA; // 250 W
    fecPage25[6] = 0x00;
    const auto fecSample = AntPlus::decodeTelemetryPayload(17, fecPage25, cad, rr, 1000);
    assert(fecSample.hasPower && fecSample.powerWatts == 250.0);
    assert(fecSample.hasCadence && fecSample.cadenceRpm == 90);

    const QByteArray fecTarget = AntPlus::encodeFecTargetPowerPayload(250);
    assert(fecTarget.size() == 8);
    assert(static_cast<uint8_t>(fecTarget[0]) == 0x31);
    const uint16_t quarterW = static_cast<uint8_t>(fecTarget[6]) | (static_cast<uint8_t>(fecTarget[7]) << 8);
    assert(quarterW == 1000);

    const QByteArray fecRes = AntPlus::encodeFecBasicResistancePayload(30);
    assert(fecRes.size() == 8);
    assert(static_cast<uint8_t>(fecRes[0]) == 0x30);
    assert(static_cast<uint8_t>(fecRes[7]) == 60);
    const QByteArray fecResMax = AntPlus::encodeFecBasicResistancePayload(150);
    assert(static_cast<uint8_t>(fecResMax[7]) == 200);

    // Heart rate + RR interval (Page 4).
    QByteArray hrPage4(8, 0);
    hrPage4[0] = 0x04;
    hrPage4[2] = 0x00;
    hrPage4[3] = 0x04; // 1024 ticks
    hrPage4[4] = 0x00;
    hrPage4[5] = 0x08; // 2048 ticks -> 1024 delta = 1000 ms
    hrPage4[6] = 1;
    hrPage4[7] = static_cast<char>(142);
    const auto hrSample = AntPlus::decodeTelemetryPayload(120, hrPage4, cad, rr, 2000);
    assert(hrSample.hasHeartRate && hrSample.heartRateBpm == 142);
    assert(hrSample.rrIntervalsMs.size() == 1 && hrSample.rrIntervalsMs.first() == 1000.0);

    return 0;
}
