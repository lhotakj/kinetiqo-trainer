#include "routerepository.h"

#include <QDir>
#include <QJsonDocument>
#include <QSqlError>
#include <QSqlQuery>
#include <QStandardPaths>
#include <QUuid>

RouteRepository::RouteRepository()
    : m_connectionName(QStringLiteral("kinetiqo-routes-") + QUuid::createUuid().toString(QUuid::WithoutBraces))
{
    const QString dataDirectory = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    QDir().mkpath(dataDirectory);
    m_databasePath = dataDirectory + QStringLiteral("/kinetiqo-routes.sqlite");
    m_db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), m_connectionName);
    m_db.setDatabaseName(m_databasePath);
    if (!m_db.open()) {
        m_initializationError = m_db.lastError().text();
        qCritical() << "[ROUTES-DB] Cannot open route database:" << m_initializationError;
        return;
    }
    QSqlQuery pragma(m_db);
    pragma.exec(QStringLiteral("PRAGMA foreign_keys=ON"));
    if (!initialize(&m_initializationError)) {
        qCritical() << "[ROUTES-DB] Cannot initialize route database:" << m_initializationError;
    }
}

RouteRepository::~RouteRepository()
{
    const QString connection = m_connectionName;
    m_db.close();
    m_db = QSqlDatabase();
    QSqlDatabase::removeDatabase(connection);
}

bool RouteRepository::isOpen() const { return m_db.isOpen() && m_initializationError.isEmpty(); }
QString RouteRepository::errorString() const {
    return m_initializationError.isEmpty() ? m_db.lastError().text() : m_initializationError;
}
QString RouteRepository::databasePath() const { return m_databasePath; }

bool RouteRepository::initialize(QString *error)
{
    if (!isOpen()) {
        if (error) *error = errorString();
        return false;
    }
    QSqlQuery query(m_db);
    if (!query.exec(QStringLiteral(
        "CREATE TABLE IF NOT EXISTS routes ("
        "id INTEGER PRIMARY KEY AUTOINCREMENT,"
        "name TEXT NOT NULL,"
        "description TEXT NOT NULL DEFAULT '',"
        "source_filename TEXT NOT NULL DEFAULT '',"
        "source_sha256 TEXT NOT NULL DEFAULT '',"
        "route_json TEXT NOT NULL,"
        "original_gpx BLOB,"
        "distance_meters REAL NOT NULL DEFAULT 0,"
        "ascent_meters REAL NOT NULL DEFAULT 0,"
        "descent_meters REAL NOT NULL DEFAULT 0,"
        "min_elevation_m REAL NOT NULL DEFAULT 0,"
        "max_elevation_m REAL NOT NULL DEFAULT 0,"
        "point_count INTEGER NOT NULL DEFAULT 0,"
        "climb_count INTEGER NOT NULL DEFAULT 0,"
        "elevation_quality INTEGER NOT NULL DEFAULT 0,"
        "processing_version INTEGER NOT NULL DEFAULT 1,"
        "imported_at INTEGER NOT NULL DEFAULT (CAST(strftime('%s','now') AS INTEGER)))"))) {
        if (error) *error = query.lastError().text();
        return false;
    }
    const QStringList migrations = {
        QStringLiteral("ALTER TABLE routes ADD COLUMN description TEXT NOT NULL DEFAULT ''"),
        QStringLiteral("ALTER TABLE routes ADD COLUMN min_elevation_m REAL NOT NULL DEFAULT 0"),
        QStringLiteral("ALTER TABLE routes ADD COLUMN max_elevation_m REAL NOT NULL DEFAULT 0"),
        QStringLiteral("ALTER TABLE routes ADD COLUMN processing_version INTEGER NOT NULL DEFAULT 1")
    };
    for (const QString &stmt : migrations) {
        QSqlQuery alter(m_db);
        alter.exec(stmt);
    }
    if (!query.exec(QStringLiteral("CREATE INDEX IF NOT EXISTS idx_routes_name ON routes(name COLLATE NOCASE)"))) {
        if (error) *error = query.lastError().text();
        return false;
    }
    if (!query.exec(QStringLiteral("CREATE INDEX IF NOT EXISTS idx_routes_sha256 ON routes(source_sha256)"))) {
        if (error) *error = query.lastError().text();
        return false;
    }
    return true;
}

int RouteRepository::routeCount(QString *error) const
{
    if (!isOpen()) {
        if (error) *error = errorString();
        return 0;
    }
    QSqlQuery query(m_db);
    if (!query.exec(QStringLiteral("SELECT COUNT(*) FROM routes")) || !query.next()) {
        if (error) *error = query.lastError().text();
        return 0;
    }
    return query.value(0).toInt();
}

QList<GpxRouteSummary> RouteRepository::routes(QString *error) const
{
    QList<GpxRouteSummary> result;
    if (!isOpen()) {
        if (error) *error = errorString();
        return result;
    }
    QSqlQuery query(m_db);
    if (!query.exec(QStringLiteral(
        "SELECT id,name,description,source_filename,distance_meters,ascent_meters,descent_meters,"
        "min_elevation_m,max_elevation_m,point_count,climb_count,elevation_quality,imported_at "
        "FROM routes ORDER BY name COLLATE NOCASE,id"))) {
        if (error) *error = query.lastError().text();
        return result;
    }
    while (query.next()) {
        GpxRouteSummary summary;
        summary.id = query.value(0).toLongLong();
        summary.name = query.value(1).toString();
        summary.description = query.value(2).toString();
        summary.sourceFilename = query.value(3).toString();
        summary.distanceMeters = query.value(4).toDouble();
        summary.ascentMeters = query.value(5).toDouble();
        summary.descentMeters = query.value(6).toDouble();
        summary.minElevationMeters = query.value(7).toDouble();
        summary.maxElevationMeters = query.value(8).toDouble();
        summary.pointCount = query.value(9).toInt();
        summary.climbCount = query.value(10).toInt();
        summary.elevationQualityPercent = query.value(11).toInt();
        summary.importedAt = query.value(12).toLongLong();
        result.append(summary);
    }
    return result;
}

bool RouteRepository::routeById(qint64 routeId, GpxRoute *route, QString *error) const
{
    if (!route) {
        if (error) *error = QStringLiteral("No route output was supplied.");
        return false;
    }
    if (!isOpen()) {
        if (error) *error = errorString();
        return false;
    }
    QSqlQuery query(m_db);
    query.prepare(QStringLiteral("SELECT route_json,original_gpx FROM routes WHERE id=?"));
    query.addBindValue(routeId);
    if (!query.exec()) {
        if (error) *error = query.lastError().text();
        return false;
    }
    if (!query.next()) {
        if (error) *error = QStringLiteral("Route %1 was not found.").arg(routeId);
        return false;
    }
    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(query.value(0).toString().toUtf8(), &parseError);
    if (parseError.error != QJsonParseError::NoError || !document.isObject()) {
        if (error) *error = QStringLiteral("Stored route data is invalid: %1").arg(parseError.errorString());
        return false;
    }
    GpxRoute loaded = GpxRoute::fromJson(document.object());
    loaded.id = routeId;
    loaded.originalGpx = query.value(1).toByteArray();
    *route = std::move(loaded);
    return true;
}

bool RouteRepository::routeByHash(const QString &sourceSha256, GpxRouteSummary *summary, QString *error) const
{
    if (!isOpen() || sourceSha256.isEmpty()) {
        if (error && !isOpen()) *error = errorString();
        return false;
    }
    QSqlQuery query(m_db);
    query.prepare(QStringLiteral(
        "SELECT id,name,description,source_filename,distance_meters,ascent_meters,descent_meters,"
        "min_elevation_m,max_elevation_m,point_count,climb_count,elevation_quality,imported_at "
        "FROM routes WHERE source_sha256=? ORDER BY id DESC LIMIT 1"));
    query.addBindValue(sourceSha256);
    if (!query.exec()) {
        if (error) *error = query.lastError().text();
        return false;
    }
    if (!query.next()) return false;
    if (summary) {
        summary->id = query.value(0).toLongLong();
        summary->name = query.value(1).toString();
        summary->description = query.value(2).toString();
        summary->sourceFilename = query.value(3).toString();
        summary->distanceMeters = query.value(4).toDouble();
        summary->ascentMeters = query.value(5).toDouble();
        summary->descentMeters = query.value(6).toDouble();
        summary->minElevationMeters = query.value(7).toDouble();
        summary->maxElevationMeters = query.value(8).toDouble();
        summary->pointCount = query.value(9).toInt();
        summary->climbCount = query.value(10).toInt();
        summary->elevationQualityPercent = query.value(11).toInt();
        summary->importedAt = query.value(12).toLongLong();
    }
    return true;
}

bool RouteRepository::addRoute(const GpxRoute &route, qint64 *insertedId, QString *error)
{
    if (!isOpen()) {
        if (error) *error = errorString();
        return false;
    }
    if (!route.isValid()) {
        if (error) *error = QStringLiteral("Cannot save an invalid route.");
        return false;
    }
    if (!m_db.transaction()) {
        if (error) *error = m_db.lastError().text();
        return false;
    }
    QSqlQuery query(m_db);
    query.prepare(QStringLiteral(
        "INSERT INTO routes(name,description,source_filename,source_sha256,route_json,original_gpx,"
        "distance_meters,ascent_meters,descent_meters,min_elevation_m,max_elevation_m,"
        "point_count,climb_count,elevation_quality,processing_version) "
        "VALUES(?,?,?,?,?,?,?,?,?,?,?,?,?,?,?)"));
    query.addBindValue(route.name.isNull() ? QStringLiteral("") : route.name);
    query.addBindValue(route.description.isNull() ? QStringLiteral("") : route.description);
    query.addBindValue(route.sourceFilename.isNull() ? QStringLiteral("") : route.sourceFilename);
    query.addBindValue(route.sourceSha256.isNull() ? QStringLiteral("") : route.sourceSha256);
    query.addBindValue(QString::fromUtf8(QJsonDocument(route.toJson()).toJson(QJsonDocument::Compact)));
    query.addBindValue(route.originalGpx);
    query.addBindValue(route.distanceMeters);
    query.addBindValue(route.ascentMeters);
    query.addBindValue(route.descentMeters);
    query.addBindValue(route.minElevationMeters);
    query.addBindValue(route.maxElevationMeters);
    query.addBindValue(route.points.size());
    int climbs = 0;
    for (const RouteSegment &segment : route.segments)
        if (segment.kind == TerrainKind::GentleClimb || segment.kind == TerrainKind::Climb ||
            segment.kind == TerrainKind::HardClimb || segment.kind == TerrainKind::SteepClimb) ++climbs;
    query.addBindValue(climbs);
    query.addBindValue(route.elevationQualityPercent);
    query.addBindValue(route.processingVersion);
    if (!query.exec()) {
        if (error) *error = query.lastError().text();
        m_db.rollback();
        return false;
    }
    const qint64 id = query.lastInsertId().toLongLong();
    if (!m_db.commit()) {
        if (error) *error = m_db.lastError().text();
        m_db.rollback();
        return false;
    }
    if (insertedId) *insertedId = id;
    return true;
}

bool RouteRepository::updateRoute(const GpxRoute &route, QString *error)
{
    if (!isOpen() || route.id <= 0 || !route.isValid()) {
        if (error) *error = isOpen()
            ? QStringLiteral("Route cannot be updated because it is invalid.")
            : errorString();
        return false;
    }
    QSqlQuery query(m_db);
    query.prepare(QStringLiteral(
        "UPDATE routes SET name=?,description=?,source_filename=?,source_sha256=?,route_json=?,original_gpx=?,"
        "distance_meters=?,ascent_meters=?,descent_meters=?,min_elevation_m=?,max_elevation_m=?,"
        "point_count=?,climb_count=?,elevation_quality=?,processing_version=? WHERE id=?"));
    query.addBindValue(route.name.isNull() ? QStringLiteral("") : route.name);
    query.addBindValue(route.description.isNull() ? QStringLiteral("") : route.description);
    query.addBindValue(route.sourceFilename.isNull() ? QStringLiteral("") : route.sourceFilename);
    query.addBindValue(route.sourceSha256.isNull() ? QStringLiteral("") : route.sourceSha256);
    query.addBindValue(QString::fromUtf8(QJsonDocument(route.toJson()).toJson(QJsonDocument::Compact)));
    query.addBindValue(route.originalGpx);
    query.addBindValue(route.distanceMeters);
    query.addBindValue(route.ascentMeters);
    query.addBindValue(route.descentMeters);
    query.addBindValue(route.minElevationMeters);
    query.addBindValue(route.maxElevationMeters);
    query.addBindValue(route.points.size());
    int climbs = 0;
    for (const RouteSegment &segment : route.segments)
        if (segment.kind == TerrainKind::GentleClimb || segment.kind == TerrainKind::Climb ||
            segment.kind == TerrainKind::HardClimb || segment.kind == TerrainKind::SteepClimb) ++climbs;
    query.addBindValue(climbs);
    query.addBindValue(route.elevationQualityPercent);
    query.addBindValue(route.processingVersion);
    query.addBindValue(route.id);
    if (!query.exec()) {
        if (error) *error = query.lastError().text();
        return false;
    }
    if (query.numRowsAffected() == 0) {
        if (error) *error = QStringLiteral("Route %1 does not exist.").arg(route.id);
        return false;
    }
    return true;
}

bool RouteRepository::duplicateRoute(qint64 routeId, qint64 *insertedId, QString *error)
{
    GpxRoute source;
    if (!routeById(routeId, &source, error)) return false;
    source.id = 0;
    source.name = source.name + QStringLiteral(" (Copy)");
    return addRoute(source, insertedId, error);
}

bool RouteRepository::deleteRoute(qint64 routeId, QString *error)
{
    if (!isOpen()) {
        if (error) *error = errorString();
        return false;
    }
    QSqlQuery query(m_db);
    query.prepare(QStringLiteral("DELETE FROM routes WHERE id=?"));
    query.addBindValue(routeId);
    if (!query.exec()) {
        if (error) *error = query.lastError().text();
        return false;
    }
    return query.numRowsAffected() > 0;
}
