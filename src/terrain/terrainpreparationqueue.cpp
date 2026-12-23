#include "terrainpreparationqueue.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <algorithm>
#include <utility>
#include <utility>

namespace Terrain3D {
namespace {
constexpr int QueueSchemaVersion = 1;

bool parseRouteId(const QJsonValue &value, qint64 *routeId)
{
    if (!value.isString() || !routeId) return false;
    bool ok = false;
    const qint64 parsed = value.toString().toLongLong(&ok);
    if (!ok || parsed <= 0) return false;
    *routeId = parsed;
    return true;
}
}

TerrainPreparationQueue::TerrainPreparationQueue(QString persistenceFile)
    : m_persistenceFile(QDir::cleanPath(std::move(persistenceFile)))
{
}

bool TerrainPreparationQueue::contains(qint64 routeId) const
{
    return routeId == m_activeRouteId || m_pendingRouteIds.contains(routeId);
}

bool TerrainPreparationQueue::load(QString *error)
{
    if (!QFileInfo::exists(m_persistenceFile)) {
        m_pendingRouteIds.clear();
        m_activeRouteId = 0;
        m_paused = false;
        if (error) error->clear();
        return persist(error);
    }

    QFile file(m_persistenceFile);
    if (!file.open(QIODevice::ReadOnly)) {
        if (error) *error = file.errorString();
        return false;
    }
    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(file.readAll(), &parseError);
    if (parseError.error != QJsonParseError::NoError || !document.isObject()) {
        if (error) *error = QStringLiteral("Terrain preparation queue JSON is invalid: %1")
                                .arg(parseError.errorString());
        return false;
    }

    const QJsonObject object = document.object();
    if (object.value(QStringLiteral("schemaVersion")).toInt(-1) != QueueSchemaVersion) {
        if (error) *error = QStringLiteral("Unsupported terrain preparation queue schema.");
        return false;
    }
    qint64 active = 0;
    const QJsonValue activeValue = object.value(QStringLiteral("activeRouteId"));
    if (!activeValue.isNull() && !parseRouteId(activeValue, &active)) {
        if (error) *error = QStringLiteral("Terrain preparation queue active route ID is invalid.");
        return false;
    }

    QVector<qint64> pending;
    QJsonArray entries = object.value(QStringLiteral("pendingRouteIds")).toArray();
    for (const QJsonValue &entry : entries) {
        qint64 routeId = 0;
        if (!parseRouteId(entry, &routeId) || routeId == active || pending.contains(routeId)) {
            if (error) *error = QStringLiteral("Terrain preparation queue contains an invalid or duplicate route ID.");
            return false;
        }
        pending.append(routeId);
    }

    m_activeRouteId = active;
    m_pendingRouteIds = std::move(pending);
    m_paused = object.value(QStringLiteral("paused")).toBool(false);
    if (error) error->clear();
    return true;
}

bool TerrainPreparationQueue::persist(QString *error) const
{
    const QFileInfo info(m_persistenceFile);
    if (!QDir().mkpath(info.absolutePath())) {
        if (error) *error = QStringLiteral("Could not create terrain preparation queue directory.");
        return false;
    }

    QJsonArray pending;
    for (qint64 routeId : m_pendingRouteIds)
        pending.append(QString::number(routeId));
    QJsonObject object{
        {QStringLiteral("schemaVersion"), QueueSchemaVersion},
        {QStringLiteral("activeRouteId"), m_activeRouteId > 0
            ? QJsonValue(QString::number(m_activeRouteId)) : QJsonValue(QJsonValue::Null)},
        {QStringLiteral("pendingRouteIds"), pending},
        {QStringLiteral("paused"), m_paused}
    };

    QSaveFile file(m_persistenceFile);
    if (!file.open(QIODevice::WriteOnly)) {
        if (error) *error = file.errorString();
        return false;
    }
    const QByteArray json = QJsonDocument(object).toJson(QJsonDocument::Compact);
    if (file.write(json) != json.size() || !file.commit()) {
        if (error) *error = file.errorString();
        file.cancelWriting();
        return false;
    }
    if (error) error->clear();
    return true;
}

bool TerrainPreparationQueue::enqueue(qint64 routeId, QString *error)
{
    if (routeId <= 0 || contains(routeId)) {
        if (error) *error = QStringLiteral("Route ID is invalid or already queued.");
        return false;
    }
    m_pendingRouteIds.append(routeId);
    if (!persist(error)) {
        m_pendingRouteIds.removeLast();
        return false;
    }
    return true;
}

qint64 TerrainPreparationQueue::acquireNext(QString *error)
{
    if (m_paused) {
        if (error) *error = QStringLiteral("Terrain preparation queue is paused.");
        return 0;
    }
    if (m_activeRouteId > 0) {
        if (error) error->clear();
        return m_activeRouteId;
    }
    if (m_pendingRouteIds.isEmpty()) {
        if (error) error->clear();
        return 0;
    }

    const qint64 next = m_pendingRouteIds.takeFirst();
    m_activeRouteId = next;
    if (!persist(error)) {
        m_activeRouteId = 0;
        m_pendingRouteIds.prepend(next);
        return 0;
    }
    if (error) error->clear();
    return next;
}

bool TerrainPreparationQueue::complete(qint64 routeId, QString *error)
{
    if (routeId <= 0 || routeId != m_activeRouteId) {
        if (error) *error = QStringLiteral("Route is not the active preparation job.");
        return false;
    }
    m_activeRouteId = 0;
    if (!persist(error)) {
        m_activeRouteId = routeId;
        return false;
    }
    return true;
}

bool TerrainPreparationQueue::fail(qint64 routeId, QString *error)
{
    return complete(routeId, error);
}

bool TerrainPreparationQueue::cancel(qint64 routeId, QString *error)
{
    if (routeId <= 0 || !contains(routeId)) {
        if (error) *error = QStringLiteral("Route is not present in the preparation queue.");
        return false;
    }
    const qint64 previousActive = m_activeRouteId;
    const QVector<qint64> previousPending = m_pendingRouteIds;
    if (m_activeRouteId == routeId) m_activeRouteId = 0;
    else m_pendingRouteIds.removeAll(routeId);
    if (!persist(error)) {
        m_activeRouteId = previousActive;
        m_pendingRouteIds = previousPending;
        return false;
    }
    return true;
}

bool TerrainPreparationQueue::setPaused(bool paused, QString *error)
{
    if (m_paused == paused) {
        if (error) error->clear();
        return true;
    }
    const bool previous = m_paused;
    m_paused = paused;
    if (!persist(error)) {
        m_paused = previous;
        return false;
    }
    return true;
}

bool TerrainPreparationQueue::cancelAll(QString *error)
{
    const QVector<qint64> previousPending = m_pendingRouteIds;
    const qint64 previousActive = m_activeRouteId;
    const bool previousPaused = m_paused;
    m_pendingRouteIds.clear();
    m_activeRouteId = 0;
    m_paused = false;
    if (!persist(error)) {
        m_pendingRouteIds = previousPending;
        m_activeRouteId = previousActive;
        m_paused = previousPaused;
        return false;
    }
    return true;
}

} // namespace Terrain3D
