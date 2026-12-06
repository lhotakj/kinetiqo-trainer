#include "garminconnectuploader.h"
#include <QHttpMultiPart>
#include <QHttpPart>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QTimer>
#include <QUrl>
#include <QVariant>

namespace {
const QByteArray kGarminMobileUserAgent("GCM-iOS-5.7.2.1");
constexpr int kMaxImportPollAttempts = 5;
constexpr int kImportPollDelayMs = 1500;

quint16 fitCrc(const QByteArray &data, qsizetype length)
{
    static constexpr quint16 table[16] = {
        0x0000, 0xCC01, 0xD801, 0x1400, 0xF001, 0x3C00, 0x2800, 0xE401,
        0xA001, 0x6C00, 0x7800, 0xB401, 0x5000, 0x9C01, 0x8801, 0x4400
    };
    quint16 crc = 0;
    for (qsizetype i = 0; i < length; ++i) {
        const auto byte = static_cast<unsigned char>(data.at(i));
        quint16 tmp = table[crc & 0x0F];
        crc = static_cast<quint16>((crc >> 4) & 0x0FFF);
        crc = static_cast<quint16>(crc ^ tmp ^ table[byte & 0x0F]);
        tmp = table[crc & 0x0F];
        crc = static_cast<quint16>((crc >> 4) & 0x0FFF);
        crc = static_cast<quint16>(crc ^ tmp ^ table[(byte >> 4) & 0x0F]);
    }
    return crc;
}

void applyGarminApiHeaders(QNetworkRequest &request, const QString &accessToken, const QString &domain)
{
    request.setRawHeader("Authorization", QByteArrayLiteral("Bearer ") + accessToken.toUtf8());
    request.setRawHeader("NK", "NT");
    request.setRawHeader("Origin", (QStringLiteral("https://sso.") + domain).toUtf8());
    request.setRawHeader("User-Agent", kGarminMobileUserAgent);
}
} // namespace

GarminConnectUploader::GarminConnectUploader(QObject *parent)
    : QObject(parent), m_network() {}

QString GarminConnectUploader::sanitizeDomain(const QString &domain)
{
    return domain.trimmed().compare(QStringLiteral("garmin.cn"), Qt::CaseInsensitive) == 0
        ? QStringLiteral("garmin.cn")
        : QStringLiteral("garmin.com");
}

bool GarminConnectUploader::looksLikeFitFile(const QByteArray &payload)
{
    if (payload.size() < 14) return false;
    const auto headerSize = static_cast<unsigned char>(payload.at(0));
    if (headerSize != 12 && headerSize != 14) return false;
    if (payload.mid(8, 4) != QByteArrayLiteral(".FIT")) return false;
    const quint32 dataSize = static_cast<unsigned char>(payload.at(4))
        | (static_cast<quint32>(static_cast<unsigned char>(payload.at(5))) << 8)
        | (static_cast<quint32>(static_cast<unsigned char>(payload.at(6))) << 16)
        | (static_cast<quint32>(static_cast<unsigned char>(payload.at(7))) << 24);
    const quint64 expectedSize = static_cast<quint64>(headerSize) + dataSize + 2u;
    if (expectedSize != static_cast<quint64>(payload.size())) return false;
    const quint16 headerCrc = static_cast<unsigned char>(payload.at(headerSize - 2))
        | (static_cast<quint16>(static_cast<unsigned char>(payload.at(headerSize - 1))) << 8);
    const quint16 fileCrc = static_cast<unsigned char>(payload.at(payload.size() - 2))
        | (static_cast<quint16>(static_cast<unsigned char>(payload.at(payload.size() - 1))) << 8);
    return headerCrc == fitCrc(payload, headerSize - 2)
        && fileCrc == fitCrc(payload, payload.size() - 2);
}

QString GarminConnectUploader::importFailureMessage(const QByteArray &body)
{
    const QJsonDocument doc = QJsonDocument::fromJson(body);
    if (!doc.isObject()) return QString::fromUtf8(body.left(500)).trimmed();
    const QJsonObject root = doc.object();
    const QJsonObject result = root.value(QStringLiteral("detailedImportResult")).toObject();
    const QJsonArray failures = result.value(QStringLiteral("failures")).toArray();
    if (!failures.isEmpty()) {
        const QJsonArray messages = failures.first().toObject().value(QStringLiteral("messages")).toArray();
        if (!messages.isEmpty()) {
            const QString message = messages.first().toObject().value(QStringLiteral("content")).toString();
            if (!message.isEmpty()) return message;
        }
    }
    const QString message = root.value(QStringLiteral("message")).toString();
    return message.isEmpty() ? QStringLiteral("Garmin Connect rejected the activity.") : message;
}

void GarminConnectUploader::uploadFit(qint64 localActivityId, const QByteArray &fitPayload,
                                      const QString &accessToken, bool makePrivate,
                                      const QString &domain)
{
    if (localActivityId <= 0) {
        emit uploadFinished(localActivityId, false, false, {}, QStringLiteral("Invalid local activity ID."));
        return;
    }
    if (accessToken.trimmed().isEmpty()) {
        emit uploadFinished(localActivityId, false, false, {}, QStringLiteral("Garmin Connect authorization is missing."));
        return;
    }
    if (!looksLikeFitFile(fitPayload)) {
        emit uploadFinished(localActivityId, false, false, {}, QStringLiteral("The generated FIT file has an invalid header or length."));
        return;
    }

    const QString resolvedDomain = sanitizeDomain(domain);
    const QUrl importUrl(QStringLiteral("https://connectapi.") + resolvedDomain + QStringLiteral("/upload-service/upload/.fit"));

    auto *multiPart = new QHttpMultiPart(QHttpMultiPart::FormDataType);
    QHttpPart filePart;
    filePart.setHeader(QNetworkRequest::ContentDispositionHeader,
        QVariant(QStringLiteral("form-data; name=\"file\"; filename=\"kinetiqo-%1.fit\"").arg(localActivityId)));
    filePart.setHeader(QNetworkRequest::ContentTypeHeader, QVariant(QStringLiteral("application/octet-stream")));
    filePart.setBody(fitPayload);
    multiPart->append(filePart);

    QNetworkRequest request(importUrl);
    applyGarminApiHeaders(request, accessToken, resolvedDomain);
    request.setTransferTimeout(60000);

    QNetworkReply *reply = m_network.post(request, multiPart);
    multiPart->setParent(reply);
    connect(reply, &QNetworkReply::finished, this,
            [this, reply, localActivityId, accessToken, makePrivate, resolvedDomain] {
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const QByteArray body = reply->readAll();
        const auto networkError = reply->error();
        const QString networkMessage = reply->errorString();
        reply->deleteLater();

        if (status == 409) {
            emit uploadFinished(localActivityId, true, true, {},
                QStringLiteral("Already exists on Garmin Connect (duplicate)."));
            return;
        }
        if (networkError != QNetworkReply::NoError || status < 200 || status >= 300) {
            QString message;
            if (status == 401 || status == 403) {
                message = QStringLiteral("Garmin authorization expired or upload access was denied.");
            } else if (status == 412) {
                message = QStringLiteral("Garmin requires upload consent for this account. Review upload consent on connect.garmin.com and retry.");
            } else if (status == 429) {
                message = QStringLiteral("Garmin rate limit reached. Please retry later.");
            } else if (status >= 500) {
                message = QStringLiteral("Garmin Connect is temporarily unavailable (HTTP %1).").arg(status);
            } else if (status > 0) {
                message = importFailureMessage(body);
            } else {
                message = QStringLiteral("Network error while contacting Garmin Connect: %1").arg(networkMessage);
            }
            emit uploadFinished(localActivityId, false, false, {}, message);
            return;
        }

        const QJsonDocument doc = QJsonDocument::fromJson(body);
        const QJsonObject importResult = doc.object().value(QStringLiteral("detailedImportResult")).toObject();
        const QJsonArray successes = importResult.value(QStringLiteral("successes")).toArray();
        const QJsonArray failures = importResult.value(QStringLiteral("failures")).toArray();

        if (!successes.isEmpty()) {
            const QString remoteId = successes.first().toObject().value(QStringLiteral("internalId")).toVariant().toString();
            if (remoteId.isEmpty()) {
                emit uploadFinished(localActivityId, false, false, {},
                    QStringLiteral("Garmin accepted the upload but returned no activity ID."));
                return;
            }
            applyPrivacyAndFinish(localActivityId, remoteId, accessToken, makePrivate, resolvedDomain);
            return;
        }

        if (!failures.isEmpty()) {
            const QString failure = importFailureMessage(body);
            if (failure.contains(QStringLiteral("duplicate"), Qt::CaseInsensitive)) {
                emit uploadFinished(localActivityId, true, true, {},
                    QStringLiteral("Already exists on Garmin Connect (duplicate)."));
            } else {
                emit uploadFinished(localActivityId, false, false, {}, failure);
            }
            return;
        }

        // Some Garmin responses return 202 with an uploadId while processing asynchronously.
        const QString uploadId = importResult.value(QStringLiteral("uploadId")).toVariant().toString();
        if (!uploadId.isEmpty() && uploadId != QStringLiteral("0")) {
            pollUploadStatus(localActivityId, uploadId, accessToken, makePrivate, resolvedDomain, 0);
            return;
        }

        emit uploadFinished(localActivityId, false, false, {},
            importFailureMessage(body));
    });
}

void GarminConnectUploader::pollUploadStatus(qint64 localActivityId, const QString &uploadId,
                                             const QString &accessToken, bool makePrivate,
                                             const QString &domain, int attempt)
{
    if (attempt >= kMaxImportPollAttempts) {
        emit uploadFinished(localActivityId, false, false, {},
            QStringLiteral("Garmin accepted the file (upload %1) but did not confirm import completion yet. Check Garmin Connect or retry.").arg(uploadId));
        return;
    }

    QTimer::singleShot(kImportPollDelayMs, this,
                       [this, localActivityId, uploadId, accessToken, makePrivate, domain, attempt] {
        const QUrl statusUrl(QStringLiteral("https://connectapi.%1/upload-service/upload/status/%2")
                                 .arg(domain, uploadId));
        QNetworkRequest req(statusUrl);
        applyGarminApiHeaders(req, accessToken, domain);
        req.setTransferTimeout(15000);

        QNetworkReply *reply = m_network.get(req);
        connect(reply, &QNetworkReply::finished, this,
                [this, reply, localActivityId, uploadId, accessToken, makePrivate, domain, attempt] {
            const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
            const QByteArray body = reply->readAll();
            const auto netErr = reply->error();
            const QString netMsg = reply->errorString();
            reply->deleteLater();

            if (netErr != QNetworkReply::NoError || status < 200 || status >= 300) {
                if (status == 404 && attempt + 1 < kMaxImportPollAttempts) {
                    pollUploadStatus(localActivityId, uploadId, accessToken, makePrivate, domain, attempt + 1);
                    return;
                }
                const QString msg = status > 0
                    ? QStringLiteral("Garmin import status check failed (HTTP %1).").arg(status)
                    : QStringLiteral("Network error checking Garmin import status: %1").arg(netMsg);
                emit uploadFinished(localActivityId, false, false, {}, msg);
                return;
            }

            const QJsonDocument doc = QJsonDocument::fromJson(body);
            const QJsonObject root = doc.object();
            const QJsonObject result = root.contains(QStringLiteral("detailedImportResult"))
                ? root.value(QStringLiteral("detailedImportResult")).toObject()
                : root;
            const QJsonArray successes = result.value(QStringLiteral("successes")).toArray();
            const QJsonArray failures = result.value(QStringLiteral("failures")).toArray();
            if (!successes.isEmpty()) {
                const QString remoteId = successes.first().toObject().value(QStringLiteral("internalId")).toVariant().toString();
                if (!remoteId.isEmpty()) {
                    applyPrivacyAndFinish(localActivityId, remoteId, accessToken, makePrivate, domain);
                    return;
                }
            }
            if (!failures.isEmpty()) {
                const QString failure = importFailureMessage(body);
                if (failure.contains(QStringLiteral("duplicate"), Qt::CaseInsensitive)) {
                    emit uploadFinished(localActivityId, true, true, {},
                        QStringLiteral("Already exists on Garmin Connect (duplicate)."));
                } else {
                    emit uploadFinished(localActivityId, false, false, {}, failure);
                }
                return;
            }
            pollUploadStatus(localActivityId, uploadId, accessToken, makePrivate, domain, attempt + 1);
        });
    });
}

void GarminConnectUploader::applyPrivacyAndFinish(qint64 localActivityId, const QString &remoteId,
                                                  const QString &accessToken, bool makePrivate,
                                                  const QString &domain)
{
    if (!makePrivate) {
        emit uploadFinished(localActivityId, true, false, remoteId,
                            QStringLiteral("Imported to Garmin Connect."));
        return;
    }

    // Garmin's import endpoint does not expose a documented visibility
    // parameter. Apply privacy through the same activity metadata update
    // used by Garmin Connect clients after the import has been processed.
    QNetworkRequest privacyRequest(QUrl(QStringLiteral("https://connectapi.%1/activity-service/activity/%2")
                                            .arg(domain, remoteId)));
    applyGarminApiHeaders(privacyRequest, accessToken, domain);
    privacyRequest.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/json; charset=UTF-8"));
    privacyRequest.setTransferTimeout(15000);

    QJsonObject privacyBody;
    privacyBody.insert(QStringLiteral("activityId"), remoteId.toLongLong());
    privacyBody.insert(QStringLiteral("accessControlRuleDTO"),
                       QJsonObject{{QStringLiteral("typeKey"), QStringLiteral("private")}});

    QNetworkReply *privacyReply = m_network.put(
        privacyRequest, QJsonDocument(privacyBody).toJson(QJsonDocument::Compact));
    connect(privacyReply, &QNetworkReply::finished, this,
            [this, privacyReply, localActivityId, remoteId] {
        const int privacyStatus = privacyReply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const auto privacyError = privacyReply->error();
        const QString privacyErrorText = privacyReply->errorString();
        privacyReply->deleteLater();
        if (privacyError == QNetworkReply::NoError && privacyStatus >= 200 && privacyStatus < 300) {
            emit uploadFinished(localActivityId, true, false, remoteId,
                                QStringLiteral("Imported to Garmin Connect and marked Private."));
        } else {
            emit uploadFinished(localActivityId, true, false, remoteId,
                QStringLiteral("Uploaded to Garmin Connect, but Private visibility could not be confirmed (HTTP %1: %2). Please verify visibility in Garmin Connect.")
                    .arg(privacyStatus).arg(privacyErrorText));
        }
    });
}
