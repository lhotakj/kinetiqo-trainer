#include "terrainassetcache.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSaveFile>
#include <QSqlError>
#include <QSqlQuery>
#include <QStringList>
#include <QUuid>
#include <QVariant>
#include <QVector>
#include <algorithm>
#include <utility>

namespace Terrain3D {
namespace {

QString hashBytes(const QByteArray &bytes)
{
    return QString::fromLatin1(
        QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex());
}

bool validHash(const QString &hash)
{
    if (hash.size() != 64) return false;
    for (QChar ch : hash) {
        const ushort value = ch.toLower().unicode();
        if (!((value >= '0' && value <= '9') || (value >= 'a' && value <= 'f')))
            return false;
    }
    return true;
}

QString nowUtc()
{
    return QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs);
}

} // namespace

TerrainAssetCache::TerrainAssetCache(QString rootDirectory)
    : m_rootDirectory(QDir::cleanPath(std::move(rootDirectory))),
      m_connectionName(QStringLiteral("terrain-cache-%1")
                           .arg(QUuid::createUuid().toString(QUuid::WithoutBraces)))
{
}

TerrainAssetCache::~TerrainAssetCache()
{
    close();
}

bool TerrainAssetCache::open(QString *error)
{
    if (isOpen()) {
        if (error) error->clear();
        return true;
    }
    if (m_rootDirectory.isEmpty() || !QDir().mkpath(m_rootDirectory) ||
        !QDir().mkpath(QDir(m_rootDirectory).filePath(QStringLiteral("assets")))) {
        if (error) *error = QStringLiteral("Could not create terrain cache directory.");
        return false;
    }

    m_database = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), m_connectionName);
    m_database.setDatabaseName(QDir(m_rootDirectory).filePath(QStringLiteral("terrain-assets.sqlite")));
    if (!m_database.open()) {
        if (error) *error = m_database.lastError().text();
        close();
        return false;
    }

    QSqlQuery query(m_database);
    if (!query.exec(QStringLiteral("PRAGMA foreign_keys = ON")) ||
        !query.exec(QStringLiteral(
            "CREATE TABLE IF NOT EXISTS terrain_assets ("
            "sha256 TEXT PRIMARY KEY NOT NULL,"
            "relative_path TEXT NOT NULL UNIQUE,"
            "size_bytes INTEGER NOT NULL,"
            "provider_id TEXT NOT NULL DEFAULT '',"
            "dataset_id TEXT NOT NULL DEFAULT '',"
            "licence_url TEXT NOT NULL DEFAULT '',"
            "attribution TEXT NOT NULL DEFAULT '',"
            "created_utc TEXT NOT NULL,"
            "last_access_utc TEXT NOT NULL)")) ||
        !query.exec(QStringLiteral(
            "CREATE TABLE IF NOT EXISTS terrain_route_assets ("
            "route_id INTEGER NOT NULL,"
            "sha256 TEXT NOT NULL,"
            "PRIMARY KEY(route_id, sha256),"
            "FOREIGN KEY(sha256) REFERENCES terrain_assets(sha256) ON DELETE CASCADE)")) ||
        !query.exec(QStringLiteral(
            "CREATE INDEX IF NOT EXISTS idx_terrain_assets_lru "
            "ON terrain_assets(last_access_utc)"))) {
        if (error) *error = query.lastError().text();
        query.finish();
        close();
        return false;
    }

    query.finish();
    if (error) error->clear();
    return true;
}

void TerrainAssetCache::close()
{
    if (m_database.isValid()) {
        m_database.close();
        m_database = QSqlDatabase();
        QSqlDatabase::removeDatabase(m_connectionName);
    }
}

bool TerrainAssetCache::isOpen() const
{
    return m_database.isValid() && m_database.isOpen();
}

QString TerrainAssetCache::relativePathForHash(const QString &sha256) const
{
    if (!validHash(sha256)) return {};
    return QStringLiteral("assets/%1/%2.blob")
        .arg(sha256.left(2), sha256);
}

bool TerrainAssetCache::storeAsset(const QByteArray &bytes,
                                   const TerrainAssetMetadata &metadata,
                                   QString *sha256, QString *relativePath,
                                   QString *error)
{
    if (!isOpen() || !sha256 || !relativePath) {
        if (error) *error = QStringLiteral("Terrain cache is closed or output parameters are null.");
        return false;
    }
    const QString hash = hashBytes(bytes);
    const QString relative = relativePathForHash(hash);
    const QString absolute = QDir(m_rootDirectory).filePath(relative);
    if (!QDir().mkpath(QFileInfo(absolute).absolutePath())) {
        if (error) *error = QStringLiteral("Could not create terrain asset directory.");
        return false;
    }

    bool writeFile = true;
    if (QFileInfo::exists(absolute)) {
        QFile existing(absolute);
        if (existing.open(QIODevice::ReadOnly) && hashBytes(existing.readAll()) == hash)
            writeFile = false;
    }
    if (writeFile) {
        QSaveFile file(absolute);
        if (!file.open(QIODevice::WriteOnly) || file.write(bytes) != bytes.size() ||
            !file.commit()) {
            if (error) *error = file.errorString();
            return false;
        }
    }

    QSqlQuery query(m_database);
    query.prepare(QStringLiteral(
        "INSERT INTO terrain_assets(sha256,relative_path,size_bytes,provider_id,dataset_id,"
        "licence_url,attribution,created_utc,last_access_utc) "
        "VALUES(:hash,:path,:size,:provider,:dataset,:licence,:attribution,:created,:access) "
        "ON CONFLICT(sha256) DO UPDATE SET last_access_utc=excluded.last_access_utc"));
    query.bindValue(QStringLiteral(":hash"), hash);
    query.bindValue(QStringLiteral(":path"), relative);
    query.bindValue(QStringLiteral(":size"), bytes.size());
    query.bindValue(QStringLiteral(":provider"), metadata.providerId);
    query.bindValue(QStringLiteral(":dataset"), metadata.datasetId);
    query.bindValue(QStringLiteral(":licence"), metadata.licenceUrl);
    query.bindValue(QStringLiteral(":attribution"), metadata.attribution);
    query.bindValue(QStringLiteral(":created"), nowUtc());
    query.bindValue(QStringLiteral(":access"), nowUtc());
    if (!query.exec()) {
        if (error) *error = query.lastError().text();
        return false;
    }

    *sha256 = hash;
    *relativePath = relative;
    if (error) error->clear();
    return true;
}

bool TerrainAssetCache::touchAsset(const QString &sha256)
{
    QSqlQuery query(m_database);
    query.prepare(QStringLiteral(
        "UPDATE terrain_assets SET last_access_utc=:access WHERE sha256=:hash"));
    query.bindValue(QStringLiteral(":access"), nowUtc());
    query.bindValue(QStringLiteral(":hash"), sha256);
    return query.exec() && query.numRowsAffected() == 1;
}

bool TerrainAssetCache::readAsset(const QString &sha256, QByteArray *bytes,
                                  QString *error)
{
    if (!isOpen() || !bytes || !validHash(sha256)) {
        if (error) *error = QStringLiteral("Terrain cache read parameters are invalid.");
        return false;
    }
    QSqlQuery query(m_database);
    query.prepare(QStringLiteral("SELECT relative_path FROM terrain_assets WHERE sha256=:hash"));
    query.bindValue(QStringLiteral(":hash"), sha256);
    if (!query.exec() || !query.next()) {
        if (error) *error = query.lastError().isValid()
            ? query.lastError().text() : QStringLiteral("Terrain asset is not indexed.");
        return false;
    }
    const QString relative = query.value(0).toString();
    query.finish();
    const QString absolute = QDir(m_rootDirectory).filePath(relative);
    QFile file(absolute);
    if (!file.open(QIODevice::ReadOnly)) {
        if (error) *error = file.errorString();
        return false;
    }
    const QByteArray content = file.readAll();
    if (hashBytes(content) != sha256) {
        if (error) *error = QStringLiteral("Terrain asset checksum mismatch.");
        return false;
    }
    *bytes = content;
    touchAsset(sha256);
    if (error) error->clear();
    return true;
}

bool TerrainAssetCache::assetExists(const QString &sha256) const
{
    if (!isOpen() || !validHash(sha256)) return false;
    QSqlQuery query(m_database);
    query.prepare(QStringLiteral("SELECT relative_path FROM terrain_assets WHERE sha256=:hash"));
    query.bindValue(QStringLiteral(":hash"), sha256);
    if (!query.exec() || !query.next()) return false;
    const QString relative = query.value(0).toString();
    query.finish();
    return QFileInfo(QDir(m_rootDirectory).filePath(relative)).isFile();
}

bool TerrainAssetCache::addRouteReference(qint64 routeId, const QString &sha256,
                                          QString *error)
{
    if (!isOpen() || routeId <= 0 || !validHash(sha256)) {
        if (error) *error = QStringLiteral("Terrain asset reference parameters are invalid.");
        return false;
    }
    if (!assetExists(sha256)) {
        if (error) *error = QStringLiteral("Cannot reference an asset that is not indexed and present.");
        return false;
    }
    QSqlQuery query(m_database);
    query.prepare(QStringLiteral(
        "INSERT OR IGNORE INTO terrain_route_assets(route_id,sha256) VALUES(:route,:hash)"));
    query.bindValue(QStringLiteral(":route"), routeId);
    query.bindValue(QStringLiteral(":hash"), sha256);
    if (!query.exec()) {
        if (error) *error = query.lastError().text();
        return false;
    }
    query.finish();
    if (error) error->clear();
    return true;
}

bool TerrainAssetCache::removeRouteReferences(qint64 routeId, QString *error)
{
    if (!isOpen() || routeId <= 0) {
        if (error) *error = QStringLiteral("Route reference ID is invalid.");
        return false;
    }
    QSqlQuery query(m_database);
    query.prepare(QStringLiteral("DELETE FROM terrain_route_assets WHERE route_id=:route"));
    query.bindValue(QStringLiteral(":route"), routeId);
    if (!query.exec()) {
        if (error) *error = query.lastError().text();
        return false;
    }
    query.finish();
    if (error) error->clear();
    return true;
}

bool TerrainAssetCache::removeRouteReferencesAndPrune(qint64 routeId,
                                                       QString *error)
{
    if (!isOpen() || routeId <= 0) {
        if (error) *error = QStringLiteral("Route reference ID is invalid.");
        return false;
    }
    if (!m_database.transaction()) {
        if (error) *error = m_database.lastError().text();
        return false;
    }

    struct StagedAsset {
        QString hash;
        QString absolutePath;
        QString tombstonePath;
        bool staged = false;
    };
    QVector<StagedAsset> stagedAssets;

    QSqlQuery candidates(m_database);
    candidates.prepare(QStringLiteral(
        "SELECT DISTINCT a.sha256,a.relative_path FROM terrain_assets a "
        "INNER JOIN terrain_route_assets r ON r.sha256=a.sha256 WHERE r.route_id=:route"));
    candidates.bindValue(QStringLiteral(":route"), routeId);
    if (!candidates.exec()) {
        m_database.rollback();
        if (error) *error = candidates.lastError().text();
        return false;
    }
    while (candidates.next()) {
        StagedAsset item;
        item.hash = candidates.value(0).toString();
        const QString relativePath = candidates.value(1).toString();
        const QString cleanRelative = QDir::cleanPath(relativePath);
        if (relativePath.isEmpty() || QDir::isAbsolutePath(relativePath) ||
            cleanRelative == QStringLiteral("..") ||
            cleanRelative.startsWith(QStringLiteral("../")) ||
            relativePath.contains(QLatin1Char('\\')) ||
            relativePath.contains(QLatin1Char(':'))) {
            candidates.finish();
            m_database.rollback();
            if (error) *error = QStringLiteral("Terrain cache contains an unsafe asset path.");
            return false;
        }
        item.absolutePath = QDir(m_rootDirectory).filePath(cleanRelative);
        item.tombstonePath = item.absolutePath + QStringLiteral(".deleting");
        stagedAssets.append(item);
    }
    candidates.finish();

    QSqlQuery removeReferences(m_database);
    removeReferences.prepare(QStringLiteral("DELETE FROM terrain_route_assets WHERE route_id=:route"));
    removeReferences.bindValue(QStringLiteral(":route"), routeId);
    if (!removeReferences.exec()) {
        m_database.rollback();
        if (error) *error = removeReferences.lastError().text();
        return false;
    }
    removeReferences.finish();

    for (StagedAsset &asset : stagedAssets) {
        QSqlQuery countReferences(m_database);
        countReferences.prepare(QStringLiteral(
            "SELECT COUNT(*) FROM terrain_route_assets WHERE sha256=:hash"));
        countReferences.bindValue(QStringLiteral(":hash"), asset.hash);
        if (!countReferences.exec() || !countReferences.next()) {
            const QString message = countReferences.lastError().text();
            countReferences.finish();
            m_database.rollback();
            for (const StagedAsset &staged : stagedAssets)
                if (staged.staged) QFile::rename(staged.tombstonePath, staged.absolutePath);
            if (error) *error = message;
            return false;
        }
        const bool stillShared = countReferences.value(0).toLongLong() > 0;
        countReferences.finish();
        if (stillShared) continue;

        if (QFileInfo::exists(asset.absolutePath)) {
            if (QFileInfo::exists(asset.tombstonePath) ||
                !QFile::rename(asset.absolutePath, asset.tombstonePath)) {
                m_database.rollback();
                for (const StagedAsset &staged : stagedAssets)
                    if (staged.staged) QFile::rename(staged.tombstonePath, staged.absolutePath);
                if (error) *error = QStringLiteral("Could not stage route-exclusive terrain asset for deletion.");
                return false;
            }
            asset.staged = true;
        }

        QSqlQuery removeAsset(m_database);
        removeAsset.prepare(QStringLiteral("DELETE FROM terrain_assets WHERE sha256=:hash"));
        removeAsset.bindValue(QStringLiteral(":hash"), asset.hash);
        if (!removeAsset.exec()) {
            const QString message = removeAsset.lastError().text();
            removeAsset.finish();
            m_database.rollback();
            for (const StagedAsset &staged : stagedAssets)
                if (staged.staged) QFile::rename(staged.tombstonePath, staged.absolutePath);
            if (error) *error = message;
            return false;
        }
        removeAsset.finish();
    }

    if (!m_database.commit()) {
        const QString message = m_database.lastError().text();
        m_database.rollback();
        for (const StagedAsset &staged : stagedAssets)
            if (staged.staged) QFile::rename(staged.tombstonePath, staged.absolutePath);
        if (error) *error = message;
        return false;
    }

    for (const StagedAsset &asset : stagedAssets) {
        if (asset.staged && !QFile::remove(asset.tombstonePath)) {
            if (error) *error = QStringLiteral("Cache metadata was removed but a staged file remains: %1")
                                    .arg(asset.tombstonePath);
            return false;
        }
    }
    if (error) error->clear();
    return true;
}

qint64 TerrainAssetCache::storageUsageBytes(QString *error) const
{
    if (!isOpen()) {
        if (error) *error = QStringLiteral("Terrain cache is closed.");
        return -1;
    }
    QSqlQuery query(m_database);
    if (!query.exec(QStringLiteral("SELECT COALESCE(SUM(size_bytes),0) FROM terrain_assets")) ||
        !query.next()) {
        if (error) *error = query.lastError().text();
        return -1;
    }
    if (error) error->clear();
    return query.value(0).toLongLong();
}

bool TerrainAssetCache::evictToLimit(qint64 maximumBytes,
                                     const QList<qint64> &protectedRouteIds,
                                     QList<qint64> *invalidatedRouteIds,
                                     QString *error)
{
    if (!isOpen() || maximumBytes < 0 || !invalidatedRouteIds) {
        if (error) *error = QStringLiteral("Terrain cache eviction parameters are invalid.");
        return false;
    }
    invalidatedRouteIds->clear();
    QList<qint64> protectedIds = protectedRouteIds;
    protectedIds.erase(std::remove_if(protectedIds.begin(), protectedIds.end(),
        [](qint64 id) { return id <= 0; }), protectedIds.end());
    std::sort(protectedIds.begin(), protectedIds.end());
    protectedIds.erase(std::unique(protectedIds.begin(), protectedIds.end()), protectedIds.end());

    qint64 usage = storageUsageBytes(error);
    if (usage < 0) return false;
    while (usage > maximumBytes) {
        QString candidateHash;
        QString candidatePath;
        qint64 candidateSize = 0;
        QSqlQuery candidate(m_database);
        QString sql = QStringLiteral(
            "SELECT a.sha256,a.relative_path,a.size_bytes FROM terrain_assets a");
        if (!protectedIds.isEmpty()) {
            QStringList placeholders;
            for (int i = 0; i < protectedIds.size(); ++i)
                placeholders.append(QStringLiteral(":route%1").arg(i));
            sql += QStringLiteral(
                " WHERE NOT EXISTS (SELECT 1 FROM terrain_route_assets r "
                "WHERE r.sha256=a.sha256 AND r.route_id IN (%1))")
                .arg(placeholders.join(QLatin1Char(',')));
        }
        sql += QStringLiteral(" ORDER BY a.last_access_utc ASC LIMIT 1");
        candidate.prepare(sql);
        for (int i = 0; i < protectedIds.size(); ++i)
            candidate.bindValue(QStringLiteral(":route%1").arg(i), protectedIds.at(i));
        if (!candidate.exec()) {
            if (error) *error = candidate.lastError().text();
            return false;
        }
        if (!candidate.next()) break;
        candidateHash = candidate.value(0).toString();
        candidatePath = candidate.value(1).toString();
        candidateSize = candidate.value(2).toLongLong();

        QSqlQuery references(m_database);
        references.prepare(QStringLiteral(
            "SELECT DISTINCT route_id FROM terrain_route_assets WHERE sha256=:hash"));
        references.bindValue(QStringLiteral(":hash"), candidateHash);
        if (!references.exec()) {
            if (error) *error = references.lastError().text();
            return false;
        }
        while (references.next()) {
            const qint64 routeId = references.value(0).toLongLong();
            if (!invalidatedRouteIds->contains(routeId)) invalidatedRouteIds->append(routeId);
        }

            candidate.finish();
        references.finish();
        const QString absolute = QDir(m_rootDirectory).filePath(candidatePath);
        const QString tombstone = absolute + QStringLiteral(".evicting");
        bool movedFileToTombstone = false;
        if (QFileInfo::exists(absolute)) {
            if (QFileInfo::exists(tombstone) || !QFile::rename(absolute, tombstone)) {
                if (error) *error = QStringLiteral("Could not stage terrain asset for eviction: %1").arg(candidatePath);
                return false;
            }
            movedFileToTombstone = true;
        }
        if (!m_database.transaction()) {
            if (movedFileToTombstone) QFile::rename(tombstone, absolute);
            if (error) *error = m_database.lastError().text();
            return false;
        }
        QSqlQuery deleteReferences(m_database);
        deleteReferences.prepare(QStringLiteral("DELETE FROM terrain_route_assets WHERE sha256=:hash"));
        deleteReferences.bindValue(QStringLiteral(":hash"), candidateHash);
        QSqlQuery deleteAsset(m_database);
        deleteAsset.prepare(QStringLiteral("DELETE FROM terrain_assets WHERE sha256=:hash"));
        deleteAsset.bindValue(QStringLiteral(":hash"), candidateHash);
        const bool referencesDeleted = deleteReferences.exec();
        const bool assetDeleted = referencesDeleted && deleteAsset.exec();
        deleteReferences.finish();
        deleteAsset.finish();
        const bool committed = assetDeleted && m_database.commit();
        if (!committed) {
            const QString message = deleteAsset.lastError().isValid()
                ? deleteAsset.lastError().text() : m_database.lastError().text();
            m_database.rollback();
            if (movedFileToTombstone && !QFile::rename(tombstone, absolute)) {
                if (error) *error = QStringLiteral("%1 Asset rollback also failed; staged file remains at %2")
                                        .arg(message, tombstone);
            } else if (error) {
                *error = message;
            }
            return false;
        }
        if (movedFileToTombstone && !QFile::remove(tombstone)) {
            if (error) *error = QStringLiteral("Asset metadata was evicted, but its staged file could not be removed: %1")
                                    .arg(tombstone);
            return false;
        }
        usage -= candidateSize;
    }
    if (error) error->clear();
    return true;
}

} // namespace Terrain3D
