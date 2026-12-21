#include "../src/fitimporter.h"
#include <QCoreApplication>
#include <QFile>
#include <QTemporaryFile>
#include <QDebug>

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    const QByteArray fit = QByteArray::fromHex("0e02de52340200002e4649549de54000000000040001020102840202840404860005ff0001001be67a454100000c000100010201014200001a000404010208100706028411a70702014465656b27732051756172746572730005003820c39720343030206d20617420334be28093354b206566666f72742c20323030206d206661737420666c6f617420c2b720496e73706972656420627920526f622064652043617374656c6c612e20c2b7204669742046696c6520466f72676520576f726b6f7574204c6962726172793a207777772e66697466696c65666f7267652e636f6d2f776f726b6f7574732f6c6962726172792f6465656b732d7175617274657273004300001b0008fe028400050707010201010202048603010204048608050703000065617379000200a0bb0d00020000000065617379004400001b0008fe0284000f07070102010102020486030102040486080f07040100334be28093354b206566666f7274000501409c00000200000000334be28093354b206566666f7274004500001b0008fe0284002d07070102010102020486030102040486082d07050200666c6f617420617420612073746561647920636f6e74726f6c6c656420706163652c206e6f742061206a6f67000401204e00000200000000666c6f617420617420612073746561647920636f6e74726f6c6c656420706163652c206e6f742061206a6f67004600001b0005fe0284070102010102020486040486060300010601000000080000000304006561737900030080fc0a00020000000065617379009f2a");
    QTemporaryFile file;
    if (!file.open()) qFatal("cannot create FIT fixture");
    if (file.write(fit) != fit.size()) qFatal("cannot write FIT fixture");
    file.flush();

    Workout workout;
    QString error;
    if (!FitImporter::readFile(file.fileName(), 250, &workout, &error))
        qFatal("FIT import failed: %s", qPrintable(error));
    if (workout.name != QStringLiteral("Deek's Quarters"))
        qFatal("unexpected workout name: %s", qPrintable(workout.name));
    if (workout.intervals.size() != 18)
        qFatal("expected warmup + 8 x (400m/200m) + cooldown, got %lld intervals", static_cast<qlonglong>(workout.intervals.size()));
    if (workout.intervals.first().durationMeters != 0.0 ||
        workout.intervals.at(1).durationMeters != 400.0 ||
        workout.intervals.at(2).durationMeters != 200.0 ||
        workout.intervals.at(3).durationMeters != 400.0 ||
        workout.intervals.at(16).durationMeters != 200.0 ||
        workout.intervals.last().durationMeters != 0.0)
        qFatal("distance targets or repeat expansion are incorrect");
    if (workout.intervals.first().durationSeconds != 900 ||
        workout.intervals.last().durationSeconds != 720)
        qFatal("timed warmup/cooldown were not preserved");
    const auto restored = WorkoutInterval::fromJson(workout.intervals.at(1).toJson());
    if (restored.durationMeters != 400.0)
        qFatal("distance target JSON round-trip failed");
    qInfo() << "FIT distance and repeat import tests passed";
    return 0;
}
