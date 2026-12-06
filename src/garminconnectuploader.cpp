#include "garminconnectuploader.h"
#include <QHttpMultiPart>
#include <QHttpPart>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QUrl>
#include <QVariant>
namespace {
// Match the endpoint used by Kinetiqo's working Python Garmin client.
const QUrl kImportUrl(QStringLiteral("https://connectapi.garmin.com/upload-service/upload/.fit"));
const QByteArray kGarminMobileUserAgent("GCM-iOS-5.7.2.1");
}
GarminConnectUploader::GarminConnectUploader(QObject *parent)
    : QObject(parent), m_network() {}
static quint16 fitCrc(const QByteArray &data, qsizetype length) {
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
bool GarminConnectUploader::looksLikeFitFile(const QByteArray &payload) {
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

QString GarminConnectUploader::importFailureMessage(const QByteArray &body) {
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
                                      const QString &accessToken, bool makePrivate) {
    if (localActivityId <= 0) {
        emit uploadFinished(localActivityId, false, {}, QStringLiteral("Invalid local activity ID."));
        return;
    }
    if (accessToken.trimmed().isEmpty()) {
        emit uploadFinished(localActivityId, false, {}, QStringLiteral("Garmin Connect authorization is missing."));
        return;
    }
    if (!looksLikeFitFile(fitPayload)) {
        emit uploadFinished(localActivityId, false, {}, QStringLiteral("The generated FIT file has an invalid header or length."));
        return;
    }
    auto *multiPart = new QHttpMultiPart(QHttpMultiPart::FormDataType);
    QHttpPart filePart;
    filePart.setHeader(QNetworkRequest::ContentDispositionHeader,
        QVariant(QStringLiteral("form-data; name=\"file\"; filename=\"kinetiqo-%1.fit\"").arg(localActivityId)));
    filePart.setHeader(QNetworkRequest::ContentTypeHeader, QVariant(QStringLiteral("application/octet-stream")));
    filePart.setBody(fitPayload);
    multiPart->append(filePart);
    QNetworkRequest request(kImportUrl);
    request.setRawHeader("Authorization", QByteArrayLiteral("Bearer ") + accessToken.toUtf8());
    request.setRawHeader("NK", "NT");
    request.setRawHeader("Origin", "https://sso.garmin.com");
    request.setRawHeader("User-Agent", kGarminMobileUserAgent);
    request.setTransferTimeout(60000);
    QNetworkReply *reply = m_network.post(request, multiPart);
    multiPart->setParent(reply);
    connect(reply, &QNetworkReply::finished, this, [this, reply, localActivityId, accessToken, makePrivate] {
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const QByteArray body = reply->readAll();
        const auto networkError = reply->error();
        const QString networkMessage = reply->errorString();
        reply->deleteLater();
        if (status == 409) {
            emit uploadFinished(localActivityId, false, {},
                QStringLiteral("Duplicate activity: Garmin Connect already contains this activity."));
            return;
        }
        if (networkError != QNetworkReply::NoError || status < 200 || status >= 300) {
            QString message;
            if (status == 401 || status == 403)
                message = QStringLiteral("Garmin authorization expired or upload access was denied.");
            else if (status == 412)
                message = QStringLiteral("Garmin requires upload consent for this account. Review the upload consent in Garmin Connect and retry.");
            else if (status == 429)
                message = QStringLiteral("Garmin rate limit reached. Please retry later.");
            else if (status >= 500)
                message = QStringLiteral("Garmin Connect is temporarily unavailable (HTTP %1).").arg(status);
            else if (status > 0)
                message = importFailureMessage(body);
            else
                message = QStringLiteral("Network error while contacting Garmin Connect: %1").arg(networkMessage);
            emit uploadFinished(localActivityId, false, {}, message);
            return;
        }
        const QJsonDocument doc = QJsonDocument::fromJson(body);
        const QJsonObject importResult = doc.object().value(QStringLiteral("detailedImportResult")).toObject();
        const QJsonArray successes = importResult.value(QStringLiteral("successes")).toArray();
        if (successes.isEmpty()) {
            const QString failure = importFailureMessage(body);
            emit uploadFinished(localActivityId, false, {},
                failure.contains(QStringLiteral("duplicate"), Qt::CaseInsensitive)
                    ? QStringLiteral("Duplicate activity: Garmin Connect already contains this activity.") : failure);
            return;
        }
        const QString remoteId = successes.first().toObject().value(QStringLiteral("internalId")).toVariant().toString();
        if (remoteId.isEmpty()) {
            emit uploadFinished(localActivityId, false, {},
                QStringLiteral("Garmin accepted the upload but returned no activity ID."));
            return;
        }
        if (!makePrivate) {
            emit uploadFinished(localActivityId, true, remoteId,
                                QStringLiteral("Imported to Garmin Connect."));
            return;
        }

        // Garmin's import endpoint does not expose a documented visibility
        // parameter. Apply privacy through the same activity metadata update
        // used by Garmin Connect clients after the import has been processed.
        QNetworkRequest privacyRequest(QUrl(QStringLiteral("https://connectapi.garmin.com/activity-service/activity/%1").arg(remoteId)));
        privacyRequest.setRawHeader("Authorization", QByteArrayLiteral("Bearer ") + accessToken.toUtf8());
        privacyRequest.setRawHeader("NK", "NT");
        privacyRequest.setRawHeader("Origin", "https://sso.garmin.com");
        privacyRequest.setRawHeader("User-Agent", kGarminMobileUserAgent);
        privacyRequest.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/json; charset=UTF-8"));
        QJsonObject privacyBody;
        privacyBody.insert(QStringLiteral("activityId"), remoteId.toLongLong());
        privacyBody.insert(QStringLiteral("accessControlRuleDTO"),
                           QJsonObject{{QStringLiteral("typeKey"), QStringLiteral("private")}});
        QNetworkReply *privacyReply = m_network.put(privacyRequest,
            QJsonDocument(privacyBody).toJson(QJsonDocument::Compact));
        connect(privacyReply, &QNetworkReply::finished, this,
                [this, privacyReply, localActivityId, remoteId] {
            const int privacyStatus = privacyReply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
            const auto privacyError = privacyReply->error();
            const QString privacyErrorText = privacyReply->errorString();
            privacyReply->deleteLater();
            if (privacyError == QNetworkReply::NoError && privacyStatus >= 200 && privacyStatus < 300) {
                emit uploadFinished(localActivityId, true, remoteId,
                                    QStringLiteral("Imported to Garmin Connect and marked Private."));
            } else {
                emit uploadFinished(localActivityId, true, remoteId,
                    QStringLiteral("Uploaded to Garmin Connect, but Private visibility could not be confirmed (HTTP %1: %2). Please verify visibility in Garmin Connect.")
                        .arg(privacyStatus).arg(privacyErrorText));
            }
        });
    });
}
