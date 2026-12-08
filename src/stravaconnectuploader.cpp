#include "stravaconnectuploader.h"
#include "garminconnectuploader.h"
#include "stravaconnectauth.h"
#include <QDebug>
#include <QDateTime>
#include <QHttpMultiPart>
#include <QHttpPart>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QTimer>
#include <QUrl>

namespace {
// Strava uploads are asynchronous. Poll gently for up to one minute and
// preserve the upload ID in the timeout message so the user can check it later.
constexpr qint64 kUploadPollDeadlineMs = 60000;
constexpr int kUploadPollDelayMs = 1500;
const QUrl kDefaultApiBaseUrl(QStringLiteral("https://www.strava.com/api/v3"));

void reportRateLimit(StravaConnectUploader *uploader, QNetworkReply *reply)
{
    if (!uploader || !reply) return;
    const QString warning = StravaConnectAuth::checkRateLimitWarning(
        QString::fromLatin1(reply->rawHeader("X-RateLimit-Limit")),
        QString::fromLatin1(reply->rawHeader("X-RateLimit-Usage")),
        QString::fromLatin1(reply->rawHeader("X-ReadRateLimit-Limit")),
        QString::fromLatin1(reply->rawHeader("X-ReadRateLimit-Usage")));
    if (!warning.isEmpty()) emit uploader->rateLimitWarning(warning);
}
} // namespace

StravaConnectUploader::StravaConnectUploader(QObject *parent)
    : StravaConnectUploader(kDefaultApiBaseUrl, parent)
{
}

StravaConnectUploader::StravaConnectUploader(const QUrl &apiBaseUrl, QObject *parent)
    : QObject(parent), m_network(this), m_apiBaseUrl(apiBaseUrl)
{
    if (!m_apiBaseUrl.isValid() || m_apiBaseUrl.isEmpty()) m_apiBaseUrl = kDefaultApiBaseUrl;
    while (m_apiBaseUrl.path().endsWith(QLatin1Char('/'))) {
        QString path = m_apiBaseUrl.path();
        path.chop(1);
        m_apiBaseUrl.setPath(path);
    }
}

void StravaConnectUploader::cancelAll()
{
    ++m_generation;
    const auto replies = m_network.findChildren<QNetworkReply *>();
    for (QNetworkReply *reply : replies) {
        if (reply && reply->isRunning()) reply->abort();
    }
}

bool StravaConnectUploader::parseUploadResponse(const QByteArray &jsonBody, QString *outUploadId,
                                                QString *outActivityId, QString *outError, QString *outStatus)
{
    const QJsonDocument doc = QJsonDocument::fromJson(jsonBody);
    if (!doc.isObject()) return false;
    const QJsonObject obj = doc.object();
    if (outUploadId) {
        QString idStr = obj.value(QStringLiteral("id_str")).toString().trimmed();
        if (idStr.isEmpty()) {
            const qint64 idNum = obj.value(QStringLiteral("id")).toVariant().toLongLong();
            if (idNum > 0) idStr = QString::number(idNum);
        }
        *outUploadId = idStr;
    }
    if (outActivityId) {
        const qint64 actId = obj.value(QStringLiteral("activity_id")).toVariant().toLongLong();
        *outActivityId = actId > 0 ? QString::number(actId) : QString();
    }
    if (outError) {
        *outError = obj.value(QStringLiteral("error")).toString().trimmed();
    }
    if (outStatus) {
        *outStatus = obj.value(QStringLiteral("status")).toString().trimmed();
    }
    return true;
}

bool StravaConnectUploader::isDuplicateError(const QString &errorText)
{
    return errorText.contains(QStringLiteral("duplicate"), Qt::CaseInsensitive);
}

void StravaConnectUploader::uploadFit(qint64 localActivityId, const QByteArray &fitPayload,
                                      const QString &accessToken, bool makePrivate,
                                      const QString &activityName, qint64 activityStartedAtSec)
{
    if (localActivityId <= 0) {
        emit uploadFinished(localActivityId, false, false, {}, QStringLiteral("Invalid local activity ID."));
        return;
    }
    if (accessToken.trimmed().isEmpty()) {
        emit uploadFinished(localActivityId, false, false, {}, QStringLiteral("Strava authorization is missing."));
        return;
    }
    if (!GarminConnectUploader::looksLikeFitFile(fitPayload)) {
        emit uploadFinished(localActivityId, false, false, {}, QStringLiteral("The generated FIT file has an invalid header or length."));
        return;
    }

    const quint64 generation = ++m_generation;
    auto *multiPart = new QHttpMultiPart(QHttpMultiPart::FormDataType);
    auto appendTextPart = [multiPart](const QByteArray &name, const QByteArray &value) {
        QHttpPart part;
        part.setHeader(QNetworkRequest::ContentDispositionHeader,
                       QVariant(QStringLiteral("form-data; name=\"%1\"").arg(QString::fromLatin1(name))));
        part.setBody(value);
        multiPart->append(part);
    };

    appendTextPart("data_type", "fit");
    appendTextPart("trainer", "1");
    const QString resolvedName = activityName.trimmed().isEmpty()
        ? QStringLiteral("Kinetiqo Trainer Ride")
        : activityName.trimmed();
    appendTextPart("name", resolvedName.toUtf8());
    const QString externalId = QStringLiteral("kinetiqo-trainer-%1-%2")
        .arg(localActivityId)
        .arg(activityStartedAtSec > 0 ? activityStartedAtSec : localActivityId);
    appendTextPart("external_id", externalId.toUtf8());
    if (makePrivate) {
        appendTextPart("visibility", "only_me");
    }

    QHttpPart filePart;
    filePart.setHeader(QNetworkRequest::ContentDispositionHeader,
                       QVariant(QStringLiteral("form-data; name=\"file\"; filename=\"kinetiqo-%1.fit\"").arg(localActivityId)));
    filePart.setHeader(QNetworkRequest::ContentTypeHeader, QVariant(QStringLiteral("application/octet-stream")));
    filePart.setBody(fitPayload);
    multiPart->append(filePart);

    QUrl uploadsUrl = m_apiBaseUrl;
    uploadsUrl.setPath(m_apiBaseUrl.path() + QStringLiteral("/uploads"));

    qInfo() << "[StravaUpload] POST" << uploadsUrl.toString()
            << "activityId=" << localActivityId
            << "fitBytes=" << fitPayload.size()
            << "makePrivate=" << makePrivate;
    QNetworkRequest req{uploadsUrl};
    req.setRawHeader("Authorization", QByteArrayLiteral("Bearer ") + accessToken.toUtf8());
    req.setTransferTimeout(60000);

    QNetworkReply *reply = m_network.post(req, multiPart);
    multiPart->setParent(reply);
    connect(reply, &QNetworkReply::finished, this,
            [this, reply, localActivityId, accessToken, makePrivate, generation] {
        if (generation != m_generation) {
            reply->deleteLater();
            return;
        }
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const QByteArray body = reply->readAll();
        const auto netErr = reply->error();
        const QString netErrStr = reply->errorString();
        const QByteArray retryAfter = reply->rawHeader("Retry-After");
        reportRateLimit(this, reply);
        reply->deleteLater();

        qInfo() << "[StravaUpload] POST response activityId=" << localActivityId
                << "status=" << status << "netErr=" << netErr;

        // Classify HTTP failures before parsing a success payload. Error pages
        // and empty bodies are common for 401/403/429 responses; in particular,
        // never turn an expired-token response into a generic malformed-JSON error.
        if (status == 409) {
            emit uploadFinished(localActivityId, true, true, {},
                                QStringLiteral("Already exists on Strava (duplicate)."));
            return;
        }
        if (netErr != QNetworkReply::NoError || status < 200 || status >= 300) {
            QString msg;
            if (status == 401) {
                msg = QStringLiteral("Strava access token is expired or invalid (HTTP 401).");
            } else if (status == 403) {
                msg = QStringLiteral("Strava denied the upload (HTTP 403); activity:write permission may be missing.");
            } else if (status == 429) {
                msg = retryAfter.isEmpty()
                    ? QStringLiteral("Strava API rate limit reached. Please retry later.")
                    : QStringLiteral("Strava API rate limit reached. Retry after %1 seconds.").arg(QString::fromLatin1(retryAfter));
            } else {
                msg = StravaConnectAuth::extractStravaErrorMessage(body, status, netErrStr);
            }
            emit uploadFinished(localActivityId, false, false, {}, msg);
            return;
        }

        QString uploadId, remoteActId, uploadErr, uploadStatus;
        if (!parseUploadResponse(body, &uploadId, &remoteActId, &uploadErr, &uploadStatus)) {
            emit uploadFinished(localActivityId, false, false, {},
                                QStringLiteral("Strava returned an invalid upload response."));
            return;
        }
        qInfo() << "[StravaUpload] POST response IDs uploadId=" << uploadId
                << "remoteActId=" << remoteActId;
        if (isDuplicateError(uploadErr)) {
            emit uploadFinished(localActivityId, true, true, remoteActId,
                                QStringLiteral("Already exists on Strava (duplicate)."));
            return;
        }

        if (!uploadErr.isEmpty()) {
            emit uploadFinished(localActivityId, false, false, {}, uploadErr);
            return;
        }
        if (uploadStatus.contains(QStringLiteral("failed"), Qt::CaseInsensitive)
            || uploadStatus.contains(QStringLiteral("error"), Qt::CaseInsensitive)) {
            emit uploadFinished(localActivityId, false, false, {},
                                QStringLiteral("Strava upload processing failed: %1").arg(uploadStatus));
            return;
        }
        if (!remoteActId.isEmpty()) {
            verifyActivityPrivacy(localActivityId, remoteActId, accessToken, makePrivate, generation);
            return;
        }
        if (!uploadId.isEmpty()) {
            pollUploadStatus(localActivityId, uploadId, accessToken, makePrivate, 0,
                             QDateTime::currentMSecsSinceEpoch(), generation);
            return;
        }

        emit uploadFinished(localActivityId, false, false, {},
                            QStringLiteral("Strava accepted the upload but returned no upload ID."));
    });
}

void StravaConnectUploader::pollUploadStatus(qint64 localActivityId, const QString &uploadId,
                                             const QString &accessToken, bool makePrivate, int attempt,
                                             qint64 startedAtMs, quint64 generation)
{
    if (generation != m_generation) return;
    if (QDateTime::currentMSecsSinceEpoch() - startedAtMs >= kUploadPollDeadlineMs) {
        emit uploadFinished(localActivityId, false, false, {},
                            QStringLiteral("Strava is still processing upload %1. Check Strava or retry shortly.").arg(uploadId));
        return;
    }

    QTimer::singleShot(kUploadPollDelayMs, this,
                       [this, localActivityId, uploadId, accessToken, makePrivate, attempt, startedAtMs, generation] {
        if (generation != m_generation) return;
        QUrl statusUrl = m_apiBaseUrl;
        statusUrl.setPath(m_apiBaseUrl.path() + QStringLiteral("/uploads/%1").arg(uploadId));
        qInfo() << "[StravaUpload] Polling upload status attempt=" << (attempt + 1) << "uploadId=" << uploadId;
        QNetworkRequest req(statusUrl);
        req.setRawHeader("Authorization", QByteArrayLiteral("Bearer ") + accessToken.toUtf8());
        req.setTransferTimeout(15000);

        QNetworkReply *reply = m_network.get(req);
        connect(reply, &QNetworkReply::finished, this,
                [this, reply, localActivityId, uploadId, accessToken, makePrivate, attempt, startedAtMs, generation] {
            if (generation != m_generation) {
                reply->deleteLater();
                return;
            }
            const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
            const QByteArray body = reply->readAll();
            const auto netErr = reply->error();
            const QString netErrStr = reply->errorString();
            const QByteArray retryAfter = reply->rawHeader("Retry-After");
            reportRateLimit(this, reply);
            reply->deleteLater();

            if (status == 429) {
                bool retryOk = false;
                const int retrySeconds = retryAfter.toInt(&retryOk);
                const int retryDelayMs = qBound(1000, (retryOk ? retrySeconds : 5) * 1000, 30000);
                QTimer::singleShot(retryDelayMs, this,
                    [this, localActivityId, uploadId, accessToken, makePrivate, attempt, startedAtMs, generation] {
                        pollUploadStatus(localActivityId, uploadId, accessToken, makePrivate, attempt + 1,
                                         startedAtMs, generation);
                    });
                return;
            }
            if (netErr != QNetworkReply::NoError || status < 200 || status >= 300) {
                QString errorMessage;
                if (status == 401) {
                    errorMessage = QStringLiteral("Strava access token is expired or invalid (HTTP 401).");
                } else if (status == 403) {
                    errorMessage = QStringLiteral("Strava denied the request (HTTP 403); activity:write or activity:read_all permission may be missing.");
                } else {
                    errorMessage = StravaConnectAuth::extractStravaErrorMessage(body, status, netErrStr);
                }
                emit uploadFinished(localActivityId, false, false, {}, errorMessage);
                return;
            }

            QString parsedId, remoteActId, uploadErr, uploadStatus;
            if (!parseUploadResponse(body, &parsedId, &remoteActId, &uploadErr, &uploadStatus)) {
                emit uploadFinished(localActivityId, false, false, {},
                                    QStringLiteral("Strava returned an invalid upload status response."));
                return;
            }
            if (isDuplicateError(uploadErr)) {
                emit uploadFinished(localActivityId, true, true, remoteActId,
                                    QStringLiteral("Already exists on Strava (duplicate)."));
                return;
            }
            if (!uploadErr.isEmpty()) {
                emit uploadFinished(localActivityId, false, false, {}, uploadErr);
                return;
            }
            if (uploadStatus.contains(QStringLiteral("failed"), Qt::CaseInsensitive)
                || uploadStatus.contains(QStringLiteral("error"), Qt::CaseInsensitive)) {
                emit uploadFinished(localActivityId, false, false, {},
                                    QStringLiteral("Strava upload processing failed: %1").arg(uploadStatus));
                return;
            }
            if (!remoteActId.isEmpty()) {
                verifyActivityPrivacy(localActivityId, remoteActId, accessToken, makePrivate, generation);
                return;
            }

            pollUploadStatus(localActivityId, uploadId, accessToken, makePrivate, attempt + 1,
                             startedAtMs, generation);
        });
    });
}

void StravaConnectUploader::verifyActivityPrivacy(qint64 localActivityId, const QString &remoteActivityId,
                                                  const QString &accessToken, bool makePrivate,
                                                  quint64 generation)
{
    if (generation != m_generation) return;
    if (!makePrivate) {
        emit uploadFinished(localActivityId, true, false, remoteActivityId,
                            QStringLiteral("Imported to Strava."));
        return;
    }

    QUrl actUrl = m_apiBaseUrl;
    actUrl.setPath(m_apiBaseUrl.path() + QStringLiteral("/activities/%1").arg(remoteActivityId));
    QNetworkRequest req(actUrl);
    req.setRawHeader("Authorization", QByteArrayLiteral("Bearer ") + accessToken.toUtf8());
    req.setTransferTimeout(15000);

    QNetworkReply *reply = m_network.get(req);
    connect(reply, &QNetworkReply::finished, this, [this, reply, localActivityId, remoteActivityId, accessToken, generation] {
        if (generation != m_generation) {
            reply->deleteLater();
            return;
        }
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const QByteArray body = reply->readAll();
        const auto netErr = reply->error();
        const QString netErrStr = reply->errorString();
        reportRateLimit(this, reply);
        reply->deleteLater();

        if (status == 401) {
            emit uploadFinished(localActivityId, false, false, remoteActivityId,
                                QStringLiteral("Strava access token is expired or invalid during visibility verification (HTTP 401)."));
            return;
        }
        if (netErr == QNetworkReply::NoError && status >= 200 && status < 300) {
            const QJsonDocument doc = QJsonDocument::fromJson(body);
            const QJsonObject obj = doc.object();
            const bool isPriv = obj.value(QStringLiteral("private")).toBool(false)
                || obj.value(QStringLiteral("visibility")).toString().compare(QStringLiteral("only_me"), Qt::CaseInsensitive) == 0;
            if (isPriv) {
                emit uploadFinished(localActivityId, true, false, remoteActivityId,
                                    QStringLiteral("Imported to Strava and marked Private."));
                return;
            }
        }
        const QString detail = status > 0
            ? QStringLiteral("HTTP %1").arg(status)
            : netErrStr;
        emit uploadFinished(localActivityId, true, false, remoteActivityId,
                            QStringLiteral("Uploaded to Strava, but Private visibility could not be confirmed (%1). Please verify visibility in Strava.").arg(detail));
    });
}
