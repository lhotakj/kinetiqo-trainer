#include "../src/ftmscontrol.h"
#include <QCoreApplication>
#include <QDebug>

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    auto check = [](bool ok, const char *message) {
        if (!ok) qFatal("FTMS test failed: %s", message);
    };
    check(FtmsControl::requestControlCommand() == QByteArray::fromHex("00"), "Request Control opcode");
    check(FtmsControl::setTargetPowerCommand(250) == QByteArray::fromHex("05fa00"), "250 W little-endian target");
    check(FtmsControl::setTargetPowerCommand(300) == QByteArray::fromHex("052c01"), "300 W little-endian target");
    check(FtmsControl::setTargetPowerCommand(-10) == QByteArray::fromHex("050000"), "lower power bound");
    check(FtmsControl::setTargetPowerCommand(3000) == QByteArray::fromHex("05d007"), "upper power bound");
    check(FtmsControl::setTargetResistanceLevelCommand(30) == QByteArray::fromHex("042c01"), "30% resistance level");
    check(FtmsControl::setTargetResistanceLevelCommand(-5) == QByteArray::fromHex("040000"), "lower resistance bound");
    check(FtmsControl::setTargetResistanceLevelCommand(150) == QByteArray::fromHex("04e803"), "upper resistance bound");
    check(FtmsControl::setIndoorBikeSimulationCommand(2.5) == QByteArray::fromHex("110000fa002833"), "2.5% grade simulation");
    check(FtmsControl::setIndoorBikeSimulationCommand(-5.0) == QByteArray::fromHex("1100000cfe2833"), "negative grade simulation");
    check(FtmsControl::setIndoorBikeSimulationCommand(50.0) == QByteArray::fromHex("110000a00f2833"), "simulation grade upper clamp");
    check(FtmsControl::stopCommand() == QByteArray::fromHex("0801"), "Stop command");
    check(FtmsControl::isSuccessfulResponse(QByteArray::fromHex("800001"), 0x00), "successful control grant");
    check(!FtmsControl::isSuccessfulResponse(QByteArray::fromHex("800002"), 0x00), "rejected control grant");
    check(!FtmsControl::isSuccessfulResponse(QByteArray::fromHex("800501"), 0x00), "response opcode correlation");
    qInfo() << "FTMS control command tests passed";
    return 0;
}
