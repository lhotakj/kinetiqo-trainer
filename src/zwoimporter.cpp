#include "zwoimporter.h"
#include <QFile>
#include <QFileInfo>
#include <QXmlStreamReader>
bool ZwoImporter::readFile(const QString &path, Workout *workout, QString *error)
{
    if (!workout) {
        if (error) *error = "No workout output was provided.";
        return false;
    }
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
        if (error) *error = file.errorString();
        return false;
    }
    QXmlStreamReader xml(&file);
    Workout parsed;
    parsed.sourcePath = QFileInfo(path).absoluteFilePath();
    int totalSeconds = 0;
    while (!xml.atEnd()) {
        xml.readNext();
        if (!xml.isStartElement()) continue;
        const auto attributes = xml.attributes();
        if (xml.name() == u"name" && parsed.name.isEmpty())
            parsed.name = xml.readElementText().trimmed();
        else if (xml.name() == u"description")
            parsed.description = xml.readElementText().trimmed();
        else if (xml.name() == u"SteadyState" || xml.name() == u"Warmup" ||
                 xml.name() == u"Cooldown" || xml.name() == u"Ramp" ||
                 xml.name() == u"IntervalsT") {
            bool ok = false;
            const int duration = attributes.value("Duration").toInt(&ok);
            if (ok && duration > 0) totalSeconds += duration;
        }
    }
    if (xml.hasError()) {
        if (error) *error = QString("Invalid ZWO XML: %1").arg(xml.errorString());
        return false;
    }
    if (parsed.name.isEmpty()) parsed.name = QFileInfo(path).completeBaseName();
    if (totalSeconds <= 0) {
        if (error) *error = "The ZWO file contains no supported workout duration.";
        return false;
    }
    parsed.durationSeconds = totalSeconds;
    *workout = parsed;
    return true;
}
