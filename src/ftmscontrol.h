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
inline QByteArray stopCommand() { return QByteArray::fromHex("0801"); }
inline bool isSuccessfulResponse(const QByteArray &data, quint8 requestOpcode)
{
    return data.size() >= 3 && static_cast<quint8>(data[0]) == 0x80 &&
           static_cast<quint8>(data[1]) == requestOpcode &&
           static_cast<quint8>(data[2]) == 0x01;
}
} // namespace FtmsControl
