#include "fitimporter.h"
#include <QByteArray>
#include <QDebug>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QtGlobal>
#include <algorithm>

namespace {

struct FitFieldDef {
    quint8 num = 0;
    quint8 size = 0;
    quint8 baseType = 0;
};

struct FitMesgDef {
    bool bigEndian = false;
    quint16 globalNum = 0;
    QList<FitFieldDef> fields;
    int totalFieldBytes = 0;
    int totalDevBytes = 0;
};

struct RawFitStep {
    int orderIndex = 0;
    int messageIndex = 0;
    bool hasMessageIndex = false;
    QString name;
    int durationType = -1;
    quint32 durationValue = 0;
    bool hasDurationValue = false;
    int targetType = -1;
    quint32 targetValue = 0;
    bool hasTargetValue = false;
    quint32 customLow = 0;
    bool hasCustomLow = false;
    quint32 customHigh = 0;
    bool hasCustomHigh = false;
    int intensity = -1;
    int secondaryTargetType = -1;
    quint32 secondaryTargetValue = 0;
    bool hasSecondaryTargetValue = false;
    quint32 secondaryCustomLow = 0;
    bool hasSecondaryCustomLow = false;
    quint32 secondaryCustomHigh = 0;
    bool hasSecondaryCustomHigh = false;
};

quint16 readU16(const QByteArray &data, qsizetype offset, bool bigEndian)
{
    const auto b0 = static_cast<quint8>(data[offset]);
    const auto b1 = static_cast<quint8>(data[offset + 1]);
    return bigEndian
        ? static_cast<quint16>((b0 << 8) | b1)
        : static_cast<quint16>(b0 | (b1 << 8));
}

quint32 readU32(const QByteArray &data, qsizetype offset, bool bigEndian)
{
    const auto b0 = static_cast<quint8>(data[offset]);
    const auto b1 = static_cast<quint8>(data[offset + 1]);
    const auto b2 = static_cast<quint8>(data[offset + 2]);
    const auto b3 = static_cast<quint8>(data[offset + 3]);
    return bigEndian
        ? ((static_cast<quint32>(b0) << 24) | (static_cast<quint32>(b1) << 16) | (static_cast<quint32>(b2) << 8) | b3)
        : (static_cast<quint32>(b0) | (static_cast<quint32>(b1) << 8) | (static_cast<quint32>(b2) << 16) | (static_cast<quint32>(b3) << 24));
}

bool readUnsignedField(const QByteArray &data, qsizetype offset, const FitFieldDef &field, bool bigEndian, quint32 *outValue)
{
    const quint8 typeNum = field.baseType & 0x1F;
    if (field.size == 1 && (typeNum == 0 || typeNum == 2 || typeNum == 10)) {
        const quint8 v = static_cast<quint8>(data[offset]);
        const quint8 invalid = (typeNum == 10) ? 0x00 : 0xFF;
        if (v == invalid) return false;
        *outValue = v;
        return true;
    }
    if (field.size == 2 && (typeNum == 4 || typeNum == 11)) {
        const quint16 v = readU16(data, offset, bigEndian);
        const quint16 invalid = (typeNum == 11) ? 0x0000 : 0xFFFF;
        if (v == invalid) return false;
        *outValue = v;
        return true;
    }
    if (field.size == 4 && (typeNum == 6 || typeNum == 12)) {
        const quint32 v = readU32(data, offset, bigEndian);
        const quint32 invalid = (typeNum == 12) ? 0x00000000u : 0xFFFFFFFFu;
        if (v == invalid) return false;
        *outValue = v;
        return true;
    }
    return false;
}

QString readStringField(const QByteArray &data, qsizetype offset, int size)
{
    QByteArray slice = data.mid(offset, size);
    const int nul = slice.indexOf('\0');
    if (nul >= 0) slice.truncate(nul);
    return QString::fromUtf8(slice).trimmed();
}

bool isPowerTargetType(int targetType)
{
    return targetType == 4 || (targetType >= 7 && targetType <= 10);
}

double decodeFitPowerValue(quint32 rawValue, int ftpWatts)
{
    if (rawValue <= 1000) {
        return static_cast<double>(rawValue) / 100.0;
    }
    return static_cast<double>(rawValue - 1000) / static_cast<double>(qMax(1, ftpWatts));
}

double extractPowerFraction(int targetType, bool hasTargetVal, quint32 targetVal,
                            bool hasLow, quint32 low, bool hasHigh, quint32 high, int ftpWatts)
{
    if (!isPowerTargetType(targetType)) return -1.0;

    if (hasLow && hasHigh) {
        return (decodeFitPowerValue(low, ftpWatts) + decodeFitPowerValue(high, ftpWatts)) * 0.5;
    }
    if (hasLow) return decodeFitPowerValue(low, ftpWatts);
    if (hasHigh) return decodeFitPowerValue(high, ftpWatts);

    static constexpr double kZoneMidpoints[7] = {0.50, 0.65, 0.83, 0.98, 1.13, 1.35, 1.60};
    if (hasTargetVal && targetVal >= 1 && targetVal <= 7) {
        return kZoneMidpoints[targetVal - 1];
    }
    return 0.0;
}

void extractCadenceRange(int targetType, bool hasTargetVal, quint32 targetVal,
                         bool hasLow, quint32 low, bool hasHigh, quint32 high,
                         int *minRpm, int *maxRpm)
{
    if (!minRpm || !maxRpm || targetType != 3) return;
    int lo = 0, hi = 0;
    if (hasLow && low > 0 && low <= 250) lo = static_cast<int>(low);
    if (hasHigh && high > 0 && high <= 250) hi = static_cast<int>(high);
    Q_UNUSED(hasTargetVal);
    Q_UNUSED(targetVal);
    // Only explicit lower+upper bounds form a range. A target-only cadence
    // uses the coaching layer's documented +/-5 RPM tolerance.
    if (!hasLow || !hasHigh) return;
    if (lo > hi && hi > 0) std::swap(lo, hi);
    if (lo > 0 && hi > 0) { *minRpm = lo; *maxRpm = hi; }
}

QString intensityLabel(int intensity, int stepIndex)
{
    switch (intensity) {
    case 0: return QStringLiteral("Active");
    case 1: return QStringLiteral("Rest");
    case 2: return QStringLiteral("Warmup");
    case 3: return QStringLiteral("Cooldown");
    case 4: return QStringLiteral("Recovery");
    case 5: return QStringLiteral("Interval");
    default: return QStringLiteral("Step %1").arg(stepIndex + 1);
    }
}

} // namespace

bool FitImporter::readFile(const QString &path, int ftpWatts, Workout *workout, QString *error)
{
    if (!workout) {
        if (error) *error = QStringLiteral("No workout output was provided.");
        return false;
    }

    qDebug() << "[FIT-IMPORT] Reading FIT workout file:" << path << "ftp=" << ftpWatts;
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        const QString err = file.errorString();
        qWarning() << "[FIT-IMPORT] Cannot open" << path << ":" << err;
        if (error) *error = err;
        return false;
    }

    const QByteArray data = file.readAll();
    if (data.size() < 14) {
        if (error) *error = QStringLiteral("File is too small to be a valid FIT file.");
        return false;
    }

    const quint8 headerSize = static_cast<quint8>(data[0]);
    if (headerSize < 12 || headerSize > data.size() || data.mid(8, 4) != ".FIT") {
        if (error) *error = QStringLiteral("Invalid FIT file header.");
        return false;
    }

    const quint32 dataSize = readU32(data, 4, false);
    const qsizetype dataStart = headerSize;
    const qsizetype dataEnd = dataStart + static_cast<qsizetype>(dataSize);
    if (dataSize == 0 || dataEnd > data.size()) {
        if (error) *error = QStringLiteral("FIT payload size is invalid or truncated.");
        return false;
    }

    QHash<quint8, FitMesgDef> definitions;
    bool hasFileType = false;
    quint32 fileType = 0;
    QString workoutName;
    QList<RawFitStep> rawSteps;

    qsizetype pos = dataStart;
    while (pos < dataEnd) {
        const quint8 recordHeader = static_cast<quint8>(data[pos++]);
        const bool isCompressedTs = (recordHeader & 0x80) != 0;
        const bool isDefinition = !isCompressedTs && ((recordHeader & 0x40) != 0);
        const bool hasDevData = isDefinition && ((recordHeader & 0x20) != 0);
        const quint8 localType = isCompressedTs
            ? static_cast<quint8>((recordHeader >> 5) & 0x03)
            : static_cast<quint8>(recordHeader & 0x0F);

        if (isDefinition) {
            if (pos + 5 > dataEnd) {
                if (error) *error = QStringLiteral("FIT definition record is truncated.");
                return false;
            }
            FitMesgDef def;
            pos += 1; // reserved byte
            def.bigEndian = (static_cast<quint8>(data[pos++]) != 0);
            def.globalNum = readU16(data, pos, def.bigEndian);
            pos += 2;
            const quint8 numFields = static_cast<quint8>(data[pos++]);
            if (pos + static_cast<qsizetype>(numFields) * 3 > dataEnd) {
                if (error) *error = QStringLiteral("FIT field definitions are truncated.");
                return false;
            }
            def.fields.reserve(numFields);
            for (int f = 0; f < numFields; ++f) {
                FitFieldDef fd;
                fd.num = static_cast<quint8>(data[pos++]);
                fd.size = static_cast<quint8>(data[pos++]);
                fd.baseType = static_cast<quint8>(data[pos++]);
                def.totalFieldBytes += fd.size;
                def.fields.append(fd);
            }
            if (hasDevData) {
                if (pos + 1 > dataEnd) {
                    if (error) *error = QStringLiteral("FIT developer field header is truncated.");
                    return false;
                }
                const quint8 numDevFields = static_cast<quint8>(data[pos++]);
                if (pos + static_cast<qsizetype>(numDevFields) * 3 > dataEnd) {
                    if (error) *error = QStringLiteral("FIT developer field definitions are truncated.");
                    return false;
                }
                for (int df = 0; df < numDevFields; ++df) {
                    pos += 1;
                    def.totalDevBytes += static_cast<quint8>(data[pos++]);
                    pos += 1;
                }
            }
            definitions.insert(localType, def);
            continue;
        }

        if (!definitions.contains(localType)) {
            if (error) *error = QStringLiteral("FIT data record references an undefined local message.");
            return false;
        }
        const FitMesgDef &def = definitions[localType];
        if (pos + def.totalFieldBytes + def.totalDevBytes > dataEnd) {
            if (error) *error = QStringLiteral("FIT data record is truncated.");
            return false;
        }

        const qsizetype recordStart = pos;
        RawFitStep step;
        step.orderIndex = rawSteps.size();

        qsizetype fpos = recordStart;
        for (const auto &fd : def.fields) {
            quint32 uval = 0;
            if (def.globalNum == 0) { // file_id
                if (fd.num == 0 && readUnsignedField(data, fpos, fd, def.bigEndian, &uval)) {
                    hasFileType = true;
                    fileType = uval;
                }
            } else if (def.globalNum == 26) { // workout
                if (fd.num == 8 && (fd.baseType & 0x1F) == 7) {
                    const QString candidate = readStringField(data, fpos, fd.size);
                    if (!candidate.isEmpty()) workoutName = candidate;
                }
            } else if (def.globalNum == 27) { // workout_step
                if ((fd.baseType & 0x1F) == 7) {
                    if (fd.num == 0) step.name = readStringField(data, fpos, fd.size);
                } else if (readUnsignedField(data, fpos, fd, def.bigEndian, &uval)) {
                    switch (fd.num) {
                    case 254: step.messageIndex = static_cast<int>(uval); step.hasMessageIndex = true; break;
                    case 1: step.durationType = static_cast<int>(uval); break;
                    case 2: step.durationValue = uval; step.hasDurationValue = true; break;
                    case 3: step.targetType = static_cast<int>(uval); break;
                    case 4: step.targetValue = uval; step.hasTargetValue = true; break;
                    case 5: step.customLow = uval; step.hasCustomLow = true; break;
                    case 6: step.customHigh = uval; step.hasCustomHigh = true; break;
                    case 7: step.intensity = static_cast<int>(uval); break;
                    case 19: step.secondaryTargetType = static_cast<int>(uval); break;
                    case 20: step.secondaryTargetValue = uval; step.hasSecondaryTargetValue = true; break;
                    case 21: step.secondaryCustomLow = uval; step.hasSecondaryCustomLow = true; break;
                    case 22: step.secondaryCustomHigh = uval; step.hasSecondaryCustomHigh = true; break;
                    default: break;
                    }
                }
            }
            fpos += fd.size;
        }

        if (def.globalNum == 27) {
            if (!step.hasMessageIndex) step.messageIndex = step.orderIndex;
            rawSteps.append(step);
        }

        pos = recordStart + def.totalFieldBytes + def.totalDevBytes;
    }

    if (hasFileType && fileType != 5) {
        if (error) {
            *error = QStringLiteral("This FIT file is not a workout training plan (FIT file type %1).").arg(fileType);
        }
        return false;
    }

    std::stable_sort(rawSteps.begin(), rawSteps.end(), [](const RawFitStep &a, const RawFitStep &b) {
        return a.messageIndex < b.messageIndex;
    });

    Workout parsed;
    parsed.sourcePath = QFileInfo(path).absoluteFilePath();
    parsed.name = workoutName.isEmpty() ? QFileInfo(path).completeBaseName() : workoutName;
    parsed.description = QStringLiteral("");

    QHash<int, int> stepToIntervalStart;
    for (int i = 0; i < rawSteps.size(); ++i) {
        const auto &step = rawSteps.at(i);
        stepToIntervalStart.insert(step.messageIndex, parsed.intervals.size());

        // FIT repeat step (repeat_until_steps_cmplt): repeats steps [durationValue .. current-1] targetValue total times.
        if (step.durationType == 6) {
            const int startMsgIdx = static_cast<int>(step.durationValue);
            const int repeats = qBound(1, static_cast<int>(step.hasTargetValue ? step.targetValue : 1), 200);
            const int startIntervalIdx = stepToIntervalStart.value(startMsgIdx, -1);
            const int endIntervalIdx = parsed.intervals.size();
            if (startIntervalIdx >= 0 && startIntervalIdx < endIntervalIdx && repeats > 1) {
                const QList<WorkoutInterval> block = parsed.intervals.mid(startIntervalIdx, endIntervalIdx - startIntervalIdx);
                for (int r = 1; r < repeats; ++r) {
                    parsed.intervals.append(block);
                }
            }
            continue;
        }

        const bool timeBased = step.durationType == 0 || step.durationType == 28;
        const bool distanceBased = step.durationType == 1;
        if (!timeBased && !distanceBased) {
            qWarning() << "[FIT-IMPORT] Skipping unsupported FIT duration type" << step.durationType
                       << "at workout step" << step.messageIndex;
            continue;
        }
        const double durationMeters = distanceBased && step.hasDurationValue
            ? static_cast<double>(step.durationValue) / 100.0 : 0.0;
        // Estimate is used only for library totals and chart layout. The engine
        // advances distance intervals from live speed when durationMeters is set.
        const int durationSeconds = timeBased
            ? (step.hasDurationValue ? qRound(static_cast<double>(step.durationValue) / 1000.0) : 0)
            : qMax(1, qRound(durationMeters / (25.0 / 3.6)));
        if (durationSeconds <= 0 || (distanceBased && durationMeters <= 0.0)) continue;

        double powerFraction = extractPowerFraction(
            step.targetType, step.hasTargetValue, step.targetValue,
            step.hasCustomLow, step.customLow, step.hasCustomHigh, step.customHigh, ftpWatts);
        if (powerFraction < 0.0) {
            powerFraction = extractPowerFraction(
                step.secondaryTargetType, step.hasSecondaryTargetValue, step.secondaryTargetValue,
                step.hasSecondaryCustomLow, step.secondaryCustomLow, step.hasSecondaryCustomHigh, step.secondaryCustomHigh, ftpWatts);
        }
        if (powerFraction < 0.0) {
            powerFraction = (step.intensity == 3) ? 0.5 : 0.0;
        }

        int cadenceMinRpm = 0;
        int cadenceMaxRpm = 0;
        int cadenceRpm = 0;
        if (step.targetType == 3 && step.hasTargetValue && step.targetValue > 0 && step.targetValue <= 250)
            cadenceRpm = static_cast<int>(step.targetValue);
        extractCadenceRange(step.targetType, step.hasTargetValue, step.targetValue,
                            step.hasCustomLow, step.customLow, step.hasCustomHigh, step.customHigh,
                            &cadenceMinRpm, &cadenceMaxRpm);
        if (cadenceMinRpm == 0) {
            extractCadenceRange(step.secondaryTargetType, step.hasSecondaryTargetValue, step.secondaryTargetValue,
                                step.hasSecondaryCustomLow, step.secondaryCustomLow,
                                step.hasSecondaryCustomHigh, step.secondaryCustomHigh,
                                &cadenceMinRpm, &cadenceMaxRpm);
            if (cadenceRpm == 0 && step.secondaryTargetType == 3 && step.hasSecondaryTargetValue
                && step.secondaryTargetValue > 0 && step.secondaryTargetValue <= 250)
                cadenceRpm = static_cast<int>(step.secondaryTargetValue);
        }
        if (cadenceRpm == 0 && cadenceMinRpm > 0)
            cadenceRpm = qRound((cadenceMinRpm + cadenceMaxRpm) / 2.0);

        const QString stepName = step.name.isEmpty() ? intensityLabel(step.intensity, i) : step.name;
        WorkoutInterval interval{stepName, durationSeconds, powerFraction, powerFraction, cadenceRpm};
        interval.durationMeters = durationMeters;
        interval.cadenceMinRpm = cadenceMinRpm;
        interval.cadenceMaxRpm = cadenceMaxRpm;
        parsed.intervals.append(interval);
    }

    for (const auto &interval : parsed.intervals) {
        parsed.durationSeconds += interval.durationSeconds;
    }

    if (parsed.durationSeconds <= 0) {
        qWarning() << "[FIT-IMPORT] No timed workout intervals found in" << path;
        if (error) *error = QStringLiteral("No timed workout intervals were found in this FIT file.");
        return false;
    }

    qInfo() << "[FIT-IMPORT] Imported workout" << parsed.name
            << "intervals=" << parsed.intervals.size()
            << "durationSec=" << parsed.durationSeconds;
    *workout = parsed;
    return true;
}
