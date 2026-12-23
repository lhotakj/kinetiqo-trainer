#pragma once

#include <QVector>
#include <QString>

namespace Terrain3D {

class TerrainPreparationQueue final {
public:
    explicit TerrainPreparationQueue(QString persistenceFile);

    bool load(QString *error = nullptr);
    bool enqueue(qint64 routeId, QString *error = nullptr);
    qint64 acquireNext(QString *error = nullptr);
    bool complete(qint64 routeId, QString *error = nullptr);
    bool fail(qint64 routeId, QString *error = nullptr);
    bool cancel(qint64 routeId, QString *error = nullptr);
    bool setPaused(bool paused, QString *error = nullptr);
    bool cancelAll(QString *error = nullptr);

    bool isPaused() const { return m_paused; }
    qint64 activeRouteId() const { return m_activeRouteId; }
    int pendingCount() const { return static_cast<int>(m_pendingRouteIds.size()); }
    QVector<qint64> pendingRouteIds() const { return m_pendingRouteIds; }

private:
    bool persist(QString *error = nullptr) const;
    bool contains(qint64 routeId) const;

    QString m_persistenceFile;
    QVector<qint64> m_pendingRouteIds;
    qint64 m_activeRouteId = 0;
    bool m_paused = false;
};

} // namespace Terrain3D
