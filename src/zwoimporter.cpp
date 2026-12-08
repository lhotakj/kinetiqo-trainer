#include "zwoimporter.h"
#include <QDebug>
#include <QFile>
#include <QFileInfo>
#include <QXmlStreamReader>
namespace {
void applyCadenceAttributes(const QXmlStreamAttributes &attributes, WorkoutInterval *interval)
{
    if (!interval) return;
    bool targetOk = false, lowOk = false, highOk = false;
    const int target = attributes.value("Cadence").toInt(&targetOk);
    const int low = attributes.value("CadenceLow").toInt(&lowOk);
    const int high = attributes.value("CadenceHigh").toInt(&highOk);
    const int safeTarget = targetOk && target >= 1 && target <= 250 ? target : 0;
    const int safeLow = lowOk && low >= 1 && low <= 250 ? low : 0;
    const int safeHigh = highOk && high >= 1 && high <= 250 ? high : 0;
    interval->cadenceTargetRpm = safeTarget;
    interval->cadenceMinRpm = safeLow > 0 && safeHigh > 0 ? safeLow : 0;
    interval->cadenceMaxRpm = safeLow > 0 && safeHigh > 0 ? safeHigh : 0;
    if (interval->cadenceMinRpm > 0 && interval->cadenceMaxRpm > 0 &&
        interval->cadenceMinRpm > interval->cadenceMaxRpm) {
        qSwap(interval->cadenceMinRpm, interval->cadenceMaxRpm);
    }
    if (interval->cadenceTargetRpm == 0 && interval->cadenceMinRpm > 0 && interval->cadenceMaxRpm > 0)
        interval->cadenceTargetRpm = qRound((interval->cadenceMinRpm + interval->cadenceMaxRpm) / 2.0);
}
}

bool ZwoImporter::readFile(const QString &path, Workout *workout, QString *error)
{
    if (!workout) { if(error)*error="No workout output was provided."; return false; }
    qDebug() << "[ZWO-IMPORT] Reading ZWO workout file:" << path;
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly|QIODevice::Text)) {
        const QString err = file.errorString();
        qWarning() << "[ZWO-IMPORT] Cannot open" << path << ":" << err;
        if(error)*error=err;
        return false;
    }
    QXmlStreamReader xml(&file);
    Workout parsed;
    parsed.sourcePath=QFileInfo(path).absoluteFilePath();
    while(!xml.atEnd()) {
        xml.readNext();
        if(!xml.isStartElement()) continue;
        const auto a=xml.attributes();
        const auto tag=xml.name();
        if(tag==u"name" && parsed.name.isEmpty()) parsed.name=xml.readElementText().trimmed();
        else if(tag==u"description") parsed.description=xml.readElementText().trimmed();
        else if(tag==u"SteadyState" || tag==u"Warmup" || tag==u"Cooldown" || tag==u"Ramp") {
            bool dOk=false,pOk=false,eOk=false;
            const int duration=a.value("Duration").toInt(&dOk);
            const double start=a.value(tag==u"Warmup"?"PowerLow":"Power").toDouble(&pOk);
            const double end=a.value(tag==u"Warmup"?"PowerHigh":tag==u"Cooldown"?"PowerLow":"Power").toDouble(&eOk);
            if(dOk&&duration>0) {
                const double s=pOk?start:(tag==u"Cooldown"?0.5:0.0);
                WorkoutInterval interval{tag.toString(), duration, s, eOk ? end : s, 0};
                applyCadenceAttributes(a, &interval);
                parsed.intervals.append(interval);
            }
        } else if(tag==u"IntervalsT") {
            bool rOk=false,onOk=false,offOk=false;
            const int repeats=a.value("Repeat").toInt(&rOk);
            const int on=a.value("OnDuration").toInt(&onOk);
            const int off=a.value("OffDuration").toInt(&offOk);
            const double onPower=a.value("OnPower").toDouble();
            const double offPower=a.value("OffPower").toDouble();
            if(rOk&&onOk&&offOk&&repeats>0&&on>0&&off>0&&repeats<100)
                for(int i=0;i<repeats;++i) {
                    {
                        WorkoutInterval work{"Interval "+QString::number(i+1),on,onPower,onPower,0};
                        WorkoutInterval recovery{"Recovery",off,offPower,offPower,0};
                        applyCadenceAttributes(a, &work);
                        applyCadenceAttributes(a, &recovery);
                        parsed.intervals.append(work);
                        parsed.intervals.append(recovery);
                    }
                }
        }
    }
    if(xml.hasError()) {
        qWarning() << "[ZWO-IMPORT] Invalid XML in" << path << ":" << xml.errorString();
        if(error)*error="Invalid ZWO XML: "+xml.errorString();
        return false;
    }
    if(parsed.name.isEmpty()) parsed.name=QFileInfo(path).completeBaseName();
    for(const auto &interval:parsed.intervals) parsed.durationSeconds+=interval.durationSeconds;
    if(parsed.durationSeconds<=0) {
        qWarning() << "[ZWO-IMPORT] No supported workout intervals in" << path;
        if(error)*error="No supported workout intervals were found in this ZWO file.";
        return false;
    }
    qInfo() << "[ZWO-IMPORT] Imported workout" << parsed.name
            << "intervals=" << parsed.intervals.size()
            << "durationSec=" << parsed.durationSeconds;
    *workout=parsed; return true;
}
