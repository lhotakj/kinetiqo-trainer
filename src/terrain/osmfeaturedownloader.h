#pragma once

#include <QJsonArray>
#include <QNetworkAccessManager>
#include <QObject>
#include <QPointer>
#include <QSet>
#include <QStringList>

class QNetworkReply;

namespace Terrain3D {

class OsmFeatureDownloader final : public QObject {
    Q_OBJECT
public:
    explicit OsmFeatureDownloader(QObject *parent = nullptr);
    ~OsmFeatureDownloader() override;

    void start(const QStringList &queries, const QStringList &endpoints = {});
    void pause();
    void resume();
    void cancel();
    bool isActive() const { return m_active; }

signals:
    void progress(int completedQueries, int totalQueries);
    void completed(const QByteArray &mergedJson);
    void failed(const QString &reason);

private:
    void requestCurrentQuery();
    void handleFinished(QNetworkReply *reply);
    void drainReply(QNetworkReply *reply);
    void retryCurrent(const QString &reason);
    void finish();
    void fail(const QString &reason);

    QNetworkAccessManager m_network;
    QPointer<QNetworkReply> m_reply;
    QStringList m_queries;
    QStringList m_endpoints;
    QJsonArray m_elements;
    QSet<QString> m_seenElements;
    QByteArray m_currentBody;
    int m_queryIndex = 0;
    int m_endpointIndex = 0;
    int m_attempts = 0;
    qint64 m_totalResponseBytes = 0;
    bool m_active = false;
    bool m_paused = false;
    bool m_cancelled = false;
};

} // namespace Terrain3D
