#include "terrainmanifest.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSaveFile>
#include <QSet>
#include <QUrl>
#include <algorithm>
#include <cmath>
#include <utility>

namespace Terrain3D {
namespace {

QString stateName(PreparationState state)
{
    switch (state) {
    case PreparationState::NotReady: return QStringLiteral("not-ready");
    case PreparationState::Queued: return QStringLiteral("queued");
    case PreparationState::Preparing: return QStringLiteral("preparing");
    case PreparationState::Paused: return QStringLiteral("paused");
    case PreparationState::Ready: return QStringLiteral("ready");
    case PreparationState::Failed: return QStringLiteral("failed");
    case PreparationState::Cancelling: return QStringLiteral("cancelling");
    case PreparationState::GeometryReady: return QStringLiteral("geometry-ready");
    }
    return QStringLiteral("not-ready");
}

bool parseState(const QString &name, PreparationState *state)
{
    if (name == QLatin1String("not-ready")) *state = PreparationState::NotReady;
    else if (name == QLatin1String("queued")) *state = PreparationState::Queued;
    else if (name == QLatin1String("preparing")) *state = PreparationState::Preparing;
    else if (name == QLatin1String("paused")) *state = PreparationState::Paused;
    else if (name == QLatin1String("ready")) *state = PreparationState::Ready;
    else if (name == QLatin1String("failed")) *state = PreparationState::Failed;
    else if (name == QLatin1String("cancelling")) *state = PreparationState::Cancelling;
    else if (name == QLatin1String("geometry-ready")) *state = PreparationState::GeometryReady;
    else return false;
    return true;
}

bool safeRelativePath(const QString &path)
{
    if (path.isEmpty() || QDir::isAbsolutePath(path) ||
        path.contains(QLatin1Char('\\')) || path.contains(QLatin1Char(':'))) return false;
    const QString clean = QDir::cleanPath(path);
    return clean != QStringLiteral(".") && clean != QStringLiteral("..") &&
           !clean.startsWith(QStringLiteral("../")) &&
           !clean.startsWith(QStringLiteral("..\\"));
}

QString sha256ForFile(const QString &path, QString *error)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        if (error) *error = file.errorString();
        return {};
    }
    QCryptographicHash hash(QCryptographicHash::Sha256);
    while (!file.atEnd()) {
        const QByteArray chunk = file.read(256 * 1024);
        if (chunk.isEmpty() && file.error() != QFileDevice::NoError) {
            if (error) *error = file.errorString();
            return {};
        }
        hash.addData(chunk);
    }
    if (error) error->clear();
    return QString::fromLatin1(hash.result().toHex());
}

} // namespace

QJsonObject TerrainAssetRecord::toJson() const
{
    return {
        {QStringLiteral("assetId"), assetId},
        {QStringLiteral("relativePath"), relativePath},
        {QStringLiteral("sha256"), sha256},
        {QStringLiteral("sizeBytes"), static_cast<double>(sizeBytes)},
        {QStringLiteral("providerId"), providerId},
        {QStringLiteral("datasetId"), datasetId},
        {QStringLiteral("licenceUrl"), licenceUrl},
        {QStringLiteral("attribution"), attribution},
        {QStringLiteral("nativeResolutionMeters"), nativeResolutionMeters},
        {QStringLiteral("mandatory"), mandatory}
    };
}

TerrainAssetRecord TerrainAssetRecord::fromJson(const QJsonObject &object)
{
    TerrainAssetRecord record;
    record.assetId = object.value(QStringLiteral("assetId")).toString();
    record.relativePath = object.value(QStringLiteral("relativePath")).toString();
    record.sha256 = object.value(QStringLiteral("sha256")).toString();
    record.sizeBytes = static_cast<qint64>(object.value(QStringLiteral("sizeBytes")).toDouble());
    record.providerId = object.value(QStringLiteral("providerId")).toString();
    record.datasetId = object.value(QStringLiteral("datasetId")).toString();
    record.licenceUrl = object.value(QStringLiteral("licenceUrl")).toString();
    record.attribution = object.value(QStringLiteral("attribution")).toString();
    record.nativeResolutionMeters = object.value(QStringLiteral("nativeResolutionMeters")).toDouble();
    record.mandatory = object.value(QStringLiteral("mandatory")).toBool(true);
    return record;
}

QJsonObject TerrainPreparationManifest::toJson() const
{
    QJsonArray assetArray;
    for (const TerrainAssetRecord &asset : assets) assetArray.append(asset.toJson());
    QJsonArray errors;
    for (const QString &entry : validationErrors) errors.append(entry);
    return {
        {QStringLiteral("schemaVersion"), schemaVersion},
        {QStringLiteral("routeId"), static_cast<double>(routeId)},
        {QStringLiteral("routeRevision"), routeRevision},
        {QStringLiteral("processingVersion"), processingVersion},
        {QStringLiteral("corridorWidthMeters"), corridorWidthMeters},
        {QStringLiteral("state"), stateName(state)},
        {QStringLiteral("currentStage"), currentStage},
        {QStringLiteral("progressPercent"), progressPercent},
        {QStringLiteral("updatedAt"), updatedAt.toUTC().toString(Qt::ISODateWithMs)},
        {QStringLiteral("assets"), assetArray},
        {QStringLiteral("validationErrors"), errors}
    };
}

bool TerrainPreparationManifest::fromJson(const QJsonObject &object,
                                          TerrainPreparationManifest *manifest,
                                          QString *error)
{
    if (!manifest) {
        if (error) *error = QStringLiteral("Output preparation manifest is null.");
        return false;
    }
    const int version = object.value(QStringLiteral("schemaVersion")).toInt(-1);
    if (version != CurrentSchemaVersion) {
        if (error) *error = QStringLiteral("Unsupported terrain manifest schema version.");
        return false;
    }

    TerrainPreparationManifest parsed;
    parsed.schemaVersion = version;
    parsed.routeId = static_cast<qint64>(object.value(QStringLiteral("routeId")).toDouble());
    parsed.routeRevision = object.value(QStringLiteral("routeRevision")).toString();
    parsed.processingVersion = object.value(QStringLiteral("processingVersion")).toString();
    parsed.corridorWidthMeters = object.value(QStringLiteral("corridorWidthMeters")).toDouble(1000.0);
    if (!parseState(object.value(QStringLiteral("state")).toString(), &parsed.state)) {
        if (error) *error = QStringLiteral("Terrain manifest contains an unknown preparation state.");
        return false;
    }
    parsed.currentStage = object.value(QStringLiteral("currentStage")).toString();
    parsed.progressPercent = qBound(0, object.value(QStringLiteral("progressPercent")).toInt(), 100);
    parsed.updatedAt = QDateTime::fromString(
        object.value(QStringLiteral("updatedAt")).toString(), Qt::ISODateWithMs).toUTC();

    const QJsonArray assetArray = object.value(QStringLiteral("assets")).toArray();
    parsed.assets.reserve(assetArray.size());
    for (const QJsonValue &value : assetArray) {
        if (!value.isObject()) {
            if (error) *error = QStringLiteral("Terrain manifest asset entry is not an object.");
            return false;
        }
        parsed.assets.append(TerrainAssetRecord::fromJson(value.toObject()));
    }
    const QJsonArray errors = object.value(QStringLiteral("validationErrors")).toArray();
    for (const QJsonValue &value : errors) {
        if (value.isString()) parsed.validationErrors.append(value.toString());
    }

    if (parsed.routeId <= 0 || parsed.routeRevision.isEmpty() ||
        !std::isfinite(parsed.corridorWidthMeters) || parsed.corridorWidthMeters <= 0.0) {
        if (error) *error = QStringLiteral("Terrain manifest route identity or corridor metadata is invalid.");
        return false;
    }
    *manifest = std::move(parsed);
    if (error) error->clear();
    return true;
}

bool TerrainPreparationManifest::saveAtomically(const QString &filePath, QString *error) const
{
    if (routeId <= 0 || routeRevision.isEmpty() ||
        !std::isfinite(corridorWidthMeters) || corridorWidthMeters <= 0.0) {
        if (error) *error = QStringLiteral("Cannot save a manifest with invalid route identity or corridor.");
        return false;
    }
    QSaveFile file(filePath);
    if (!file.open(QIODevice::WriteOnly)) {
        if (error) *error = file.errorString();
        return false;
    }
    const QByteArray json = QJsonDocument(toJson()).toJson(QJsonDocument::Compact);
    if (file.write(json) != json.size()) {
        if (error) *error = file.errorString();
        file.cancelWriting();
        return false;
    }
    if (!file.commit()) {
        if (error) *error = file.errorString();
        return false;
    }
    if (error) error->clear();
    return true;
}

bool TerrainPreparationManifest::load(const QString &filePath,
                                      TerrainPreparationManifest *manifest,
                                      QString *error)
{
    QFile file(filePath);
    if (!file.open(QIODevice::ReadOnly)) {
        if (error) *error = file.errorString();
        return false;
    }
    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(file.readAll(), &parseError);
    if (parseError.error != QJsonParseError::NoError || !document.isObject()) {
        if (error) *error = QStringLiteral("Terrain manifest JSON is invalid: %1").arg(parseError.errorString());
        return false;
    }
    return fromJson(document.object(), manifest, error);
}

bool TerrainPreparationManifest::validateMandatoryAssets(const QString &assetRoot,
                                                          QString *error) const
{
    if (routeId <= 0 || routeRevision.isEmpty()) {
        if (error) *error = QStringLiteral("Manifest route identity is invalid.");
        return false;
    }
    const QString root = QFileInfo(assetRoot).canonicalFilePath();
    if (root.isEmpty()) {
        if (error) *error = QStringLiteral("Terrain asset root does not exist.");
        return false;
    }

    QSet<QString> mandatoryAssetIds;
    for (const TerrainAssetRecord &asset : assets) {
        if (!asset.mandatory) continue;
        const QByteArray hash = asset.sha256.toLatin1();
        const bool validHash = hash.size() == 64 &&
            std::all_of(hash.cbegin(), hash.cend(), [](char value) {
                return (value >= '0' && value <= '9') ||
                       (value >= 'a' && value <= 'f') ||
                       (value >= 'A' && value <= 'F');
            });
        const QUrl licenceUrl(asset.licenceUrl);
        if (!safeRelativePath(asset.relativePath) || !validHash ||
            asset.sizeBytes <= 0 || asset.assetId.trimmed().isEmpty() ||
            mandatoryAssetIds.contains(asset.assetId) ||
            asset.providerId.trimmed().isEmpty() ||
            asset.datasetId.trimmed().isEmpty() ||
            asset.attribution.trimmed().isEmpty() ||
            !licenceUrl.isValid() ||
            licenceUrl.scheme().compare(QLatin1String("https"), Qt::CaseInsensitive) != 0 ||
            licenceUrl.host().isEmpty()) {
            if (error) *error = QStringLiteral(
                "Mandatory terrain asset metadata is incomplete or invalid: %1").arg(asset.assetId);
            return false;
        }
        mandatoryAssetIds.insert(asset.assetId);
        const QString path = QDir(root).filePath(asset.relativePath);
        const QFileInfo info(path);
        const QString canonical = info.canonicalFilePath();
        if (!info.isFile() || canonical.isEmpty()) {
            if (error) *error = QStringLiteral("Mandatory terrain asset is missing: %1").arg(asset.relativePath);
            return false;
        }
        const QString relativeCanonical = QDir(root).relativeFilePath(canonical);
        if (!safeRelativePath(relativeCanonical)) {
            if (error) *error = QStringLiteral("Terrain asset resolves outside the cache root: %1").arg(asset.relativePath);
            return false;
        }
        if (asset.sizeBytes != info.size()) {
            if (error) *error = QStringLiteral("Terrain asset size mismatch: %1").arg(asset.relativePath);
            return false;
        }
        QString hashError;
        const QString actualHash = sha256ForFile(canonical, &hashError);
        if (actualHash.isEmpty() || actualHash.compare(asset.sha256, Qt::CaseInsensitive) != 0) {
            if (error) *error = hashError.isEmpty()
                ? QStringLiteral("Terrain asset checksum mismatch: %1").arg(asset.relativePath)
                : QStringLiteral("Could not hash terrain asset %1: %2").arg(asset.relativePath, hashError);
            return false;
        }
    }
    if (error) error->clear();
    return true;
}

} // namespace Terrain3D
