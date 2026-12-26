#pragma once

#include <QByteArray>
#include <QList>
#include <QSqlDatabase>
#include <QString>

namespace Terrain3D {

struct TerrainAssetMetadata {
    QString providerId;
    QString datasetId;
    QString licenceUrl;
    QString attribution;
};

class TerrainAssetCache final {
public:
    explicit TerrainAssetCache(QString rootDirectory);
    ~TerrainAssetCache();

    TerrainAssetCache(const TerrainAssetCache &) = delete;
    TerrainAssetCache &operator=(const TerrainAssetCache &) = delete;

    bool open(QString *error = nullptr);
    void close();
    bool isOpen() const;

    bool storeAsset(const QByteArray &bytes, const TerrainAssetMetadata &metadata,
                    QString *sha256, QString *relativePath, QString *error = nullptr);
    bool readAsset(const QString &sha256, QByteArray *bytes, QString *error = nullptr);
    bool assetExists(const QString &sha256) const;
    bool addRouteReference(qint64 routeId, const QString &sha256,
                           QString *error = nullptr);
    bool removeRouteReferences(qint64 routeId, QString *error = nullptr);
    bool removeRouteReferencesAndPrune(qint64 routeId, QString *error = nullptr);
    qint64 storageUsageBytes(QString *error = nullptr) const;

    // Evicts least-recently-used assets until under the limit. Any route
    // references to an evicted shared asset are removed and returned so the
    // caller can invalidate those routes' 3D-ready state. Protected routes
    // are never affected.
    bool evictToLimit(qint64 maximumBytes, const QList<qint64> &protectedRouteIds,
                      QList<qint64> *invalidatedRouteIds,
                      QString *error = nullptr);

private:
    QString relativePathForHash(const QString &sha256) const;
    bool touchAsset(const QString &sha256);

    QString m_rootDirectory;
    QString m_connectionName;
    QSqlDatabase m_database;
};

} // namespace Terrain3D
