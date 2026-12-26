#pragma once

#include <QFile>
#include <QNetworkAccessManager>
#include <QObject>
#include <QPointer>
#include <QUrl>

class QNetworkReply;

namespace Terrain3D {

// Resumable, identity-checked acquisition of a Copernicus Cloud-Optimized
// GeoTIFF object. It downloads bounded byte ranges into a persistent staging
// file; the TIFF decoder still validates the completed object before caching.
class CopernicusCogObjectTransfer final : public QObject {
    Q_OBJECT
public:
    explicit CopernicusCogObjectTransfer(QObject *parent = nullptr);
    ~CopernicusCogObjectTransfer() override;

    void start(const QUrl &url, const QString &destinationPath,
               qint64 maximumBytes, int maximumRetries = 3);
    void pause();
    void resume();
    void cancel();

    static bool parseContentRange(const QByteArray &header,
                                  qint64 *first, qint64 *last,
                                  qint64 *total);

signals:
    void progress(qint64 receivedBytes, qint64 totalBytes);
    void completed(const QString &path, const QString &sha256, qint64 sizeBytes);
    void failed(const QString &reason);

private:
    enum class RequestKind { None, Head, Range, Full };
    void requestHead();
    void requestRange();
    void requestFull();
    void handleFinished(QNetworkReply *reply);
    void observeReply(QNetworkReply *reply, const QString &stage);
    void handleHead(QNetworkReply *reply);
    void handleRange(QNetworkReply *reply);
    void handleFull(QNetworkReply *reply);
    void drainFullReply(QNetworkReply *reply);
    void retryCurrent(const QString &reason, bool retryable);
    bool loadResumeMetadata();
    bool saveResumeMetadata();
    void resetPartial();
    void completeTransfer();
    void fail(const QString &reason);
    void continueTransfer();

    QNetworkAccessManager m_network;
    QPointer<QNetworkReply> m_reply;
    QFile m_partialFile;
    QUrl m_url;
    QString m_destinationPath;
    QString m_partialPath;
    QString m_metadataPath;
    QString m_etag;
    QString m_lastModified;
    qint64 m_maximumBytes = 0;
    qint64 m_totalBytes = 0;
    qint64 m_nextOffset = 0;
    qint64 m_requestedRangeEnd = -1;
    int m_maximumRetries = 3;
    int m_attempts = 0;
    RequestKind m_requestKind = RequestKind::None;
    bool m_paused = false;
    bool m_cancelled = false;
    bool m_restartedForIdentity = false;
    bool m_rangeSupported = false;
};

} // namespace Terrain3D
