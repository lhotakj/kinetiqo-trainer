#pragma once

#include "route.h"

#include <QSqlDatabase>
#include <QString>

class RouteRepository {
public:
    RouteRepository();
    ~RouteRepository();

    bool isOpen() const;
    QString errorString() const;
    QString databasePath() const;
    int routeCount(QString *error = nullptr) const;
    QList<GpxRouteSummary> routes(QString *error = nullptr) const;
    bool routeById(qint64 routeId, GpxRoute *route, QString *error = nullptr) const;
    bool routeByHash(const QString &sourceSha256, GpxRouteSummary *summary, QString *error = nullptr) const;
    bool addRoute(const GpxRoute &route, qint64 *insertedId = nullptr, QString *error = nullptr);
    bool updateRoute(const GpxRoute &route, QString *error = nullptr);
    bool duplicateRoute(qint64 routeId, qint64 *insertedId = nullptr, QString *error = nullptr);
    bool deleteRoute(qint64 routeId, QString *error = nullptr);

private:
    bool initialize(QString *error);
    QString m_initializationError;
    QSqlDatabase m_db;
    QString m_connectionName;
    QString m_databasePath;
};
