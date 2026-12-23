#pragma once
#include <QByteArray>
#include <QtGlobal>

namespace FtmsControl {
inline QByteArray requestControlCommand() { return QByteArray(1, char(0x00)); }
inline QByteArray setTargetPowerCommand(int watts)
{
    const qint16 target = static_cast<qint16>(qBound(0, watts, 2000));
    QByteArray command;
    command.append(char(0x05));
    command.append(static_cast<char>(target & 0xff));
    command.append(static_cast<char>((static_cast<quint16>(target) >> 8) & 0xff));
    return command;
}
inline QByteArray setTargetResistanceLevelCommand(int percent)
{
    const qint16 level = static_cast<qint16>(qBound(0, percent, 100) * 10);
    QByteArray command;
    command.append(char(0x04));
    command.append(static_cast<char>(level & 0xff));
    command.append(static_cast<char>((static_cast<quint16>(level) >> 8) & 0xff));
    return command;
}
inline QByteArray setIndoorBikeSimulationCommand(double gradePercent)
{
    const qint16 windSpeed = 0;
    const qint16 grade = static_cast<qint16>(qBound(-4000, qRound(gradePercent * 100.0), 4000));
    const quint8 crr = 40; // 0.0040 rolling resistance coefficient (0.0001 units).
    const quint8 cw = 51;  // 0.51 kg/m wind resistance coefficient (0.01 units).
    QByteArray command;
    command.append(char(0x11));
    command.append(static_cast<char>(windSpeed & 0xff));
    command.append(static_cast<char>((static_cast<quint16>(windSpeed) >> 8) & 0xff));
    command.append(static_cast<char>(grade & 0xff));
    command.append(static_cast<char>((static_cast<quint16>(grade) >> 8) & 0xff));
    command.append(static_cast<char>(crr));
    command.append(static_cast<char>(cw));
    return command;
}
inline QByteArray stopCommand() { return QByteArray::fromHex("0801"); }
inline bool isSuccessfulResponse(const QByteArray &data, quint8 requestOpcode)
{
    return data.size() >= 3 && static_cast<quint8>(data[0]) == 0x80 &&
           static_cast<quint8>(data[1]) == requestOpcode &&
           static_cast<quint8>(data[2]) == 0x01;
}
} // namespace FtmsControl
