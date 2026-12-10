#include "garminconnectuploader.h"
#include <QDateTime>
#include <QTimeZone>
#include <QDebug>
#include <QHttpMultiPart>
#include <QHttpPart>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QRegularExpression>
#include <QTimeZone>
#include <QTimer>
#include <QUrl>
#include <QUrlQuery>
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

QString extractActivityIdFromLocation(const QUrl &locationUrl)
{
    if (!locationUrl.isValid()) return {};
    static const QRegularExpression re(QStringLiteral(R"(/activity-service/activity/(\d+))"));
    const auto m = re.match(locationUrl.path());
    return m.hasMatch() ? m.captured(1) : QString();
}
} // namespace

GarminConnectUploader::GarminConnectUploader(QObject *parent)
    : GarminConnectUploader(QUrl(), parent) {}

GarminConnectUploader::GarminConnectUploader(const QUrl &apiBaseUrl, QObject *parent)
    : QObject(parent), m_network(), m_apiBaseUrlOverride(apiBaseUrl) {}

QUrl GarminConnectUploader::apiBaseUrl(const QString &domain) const
{
    if (m_apiBaseUrlOverride.isValid() && !m_apiBaseUrlOverride.isEmpty())
        return m_apiBaseUrlOverride;
    return QUrl(QStringLiteral("https://connectapi.") + sanitizeDomain(domain));
}

void GarminConnectUploader::cancelAll()
{
    ++m_generation;
    const auto replies = m_network.findChildren<QNetworkReply *>();
    for (QNetworkReply *reply : replies) {
        if (reply && reply->isRunning()) reply->abort();
    }
}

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
    const quint16 fileCrc = static_cast<unsigned char>(payload.at(payload.size() - 2))
        | (static_cast<quint16>(static_cast<unsigned char>(payload.at(payload.size() - 1))) << 8);
    if (fileCrc != fitCrc(payload, payload.size() - 2)) return false;
    if (headerSize == 14) {
        const quint16 headerCrc = static_cast<unsigned char>(payload.at(12))
            | (static_cast<quint16>(static_cast<unsigned char>(payload.at(13))) << 8);
        if (headerCrc != fitCrc(payload, 12)) return false;
    }
    return true;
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

QString GarminConnectUploader::findMatchingActivityId(const QByteArray &searchJson, qint64 expectedStartSec)
{
    if (expectedStartSec <= 0) return {};
    const QJsonDocument doc = QJsonDocument::fromJson(searchJson);
    if (!doc.isArray()) return {};

    qint64 bestDiff = 121;
    QString bestId;
    int bestMatchCount = 0;
    for (const QJsonValue &val : doc.array()) {
        const QJsonObject obj = val.toObject();
        const QString actId = obj.value(QStringLiteral("activityId")).toVariant().toString();
        if (actId.isEmpty()) continue;

        const QString startStr = obj.value(QStringLiteral("startTimeGMT")).toString().trimmed();
        if (startStr.isEmpty()) continue;

        auto parseStartTime = [&startStr](const auto &format) {
            QDateTime parsed = QDateTime::fromString(startStr, format);
            // Garmin's startTimeGMT clock strings have no offset: interpret their
            // wall-clock fields as UTC instead of converting local time to UTC.
            if (parsed.isValid() && parsed.timeSpec() == Qt::LocalTime)
                parsed = QDateTime(parsed.date(), parsed.time(), QTimeZone::UTC);
            return parsed;
        };
        QDateTime dt = parseStartTime(QStringLiteral("yyyy-MM-dd HH:mm:ss"));
        if (!dt.isValid()) dt = parseStartTime(QStringLiteral("yyyy-MM-dd HH:mm:ss.z"));
        if (!dt.isValid()) dt = parseStartTime(Qt::ISODateWithMs);
        if (!dt.isValid()) dt = parseStartTime(Qt::ISODate);
        if (!dt.isValid()) continue;

        const qint64 diff = qAbs(dt.toSecsSinceEpoch() - expectedStartSec);
        if (diff < bestDiff) {
            bestDiff = diff;
            bestId = actId;
            bestMatchCount = 1;
        } else if (diff == bestDiff && diff <= 120) {
            // Several activities can share the same start time (for example,
            // a native Garmin recording and a Kinetiqo-imported copy). Never
            // guess which remote activity belongs to this upload.
            ++bestMatchCount;
        }
    }
    return bestMatchCount == 1 ? bestId : QString();
}

void GarminConnectUploader::uploadFit(qint64 localActivityId, const QByteArray &fitPayload,
                                      const QString &accessToken, bool makePrivate,
                                      const QString &domain, qint64 activityStartedAtSec)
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

    const quint64 generation = m_generation;
    const QString resolvedDomain = sanitizeDomain(domain);
    QUrl importUrl = apiBaseUrl(resolvedDomain);
    importUrl.setPath(QStringLiteral("/upload-service/upload/.fit"));
    qInfo() << "[GarminUpload] POST" << importUrl.toString()
            << "activityId=" << localActivityId
            << "fitBytes=" << fitPayload.size()
            << "makePrivate=" << makePrivate;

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
            [this, reply, localActivityId, accessToken, makePrivate, resolvedDomain, importUrl, activityStartedAtSec, generation] {
        if (generation != m_generation) { reply->deleteLater(); return; }
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const QByteArray body = reply->readAll();
        const QByteArray rawLocation = reply->rawHeader("Location");
        const QUrl headerLocation = reply->header(QNetworkRequest::LocationHeader).toUrl();
        const auto networkError = reply->error();
        const QString networkMessage = reply->errorString();
        reply->deleteLater();

        QUrl locationUrl = headerLocation.isValid()
            ? headerLocation
            : (!rawLocation.isEmpty() ? QUrl(QString::fromUtf8(rawLocation)) : QUrl());
        if (locationUrl.isValid() && locationUrl.isRelative()) {
            locationUrl = importUrl.resolved(locationUrl);
        }

        const QJsonDocument doc = QJsonDocument::fromJson(body);
        const QJsonObject importResult = doc.object().value(QStringLiteral("detailedImportResult")).toObject();
        const QJsonArray successes = importResult.value(QStringLiteral("successes")).toArray();
        const QJsonArray failures = importResult.value(QStringLiteral("failures")).toArray();
        const QString uploadId = importResult.value(QStringLiteral("uploadId")).toVariant().toString();
        const QString creationDate = importResult.value(QStringLiteral("creationDate")).toString();

        qInfo() << "[GarminUpload] POST response activityId=" << localActivityId
                << "status=" << status << "netErr=" << networkError
                << "location=" << locationUrl.toString()
                << "uploadId=" << uploadId << "creationDate=" << creationDate
                << "successes=" << successes.size() << "failures=" << failures.size()
                << "bytes=" << body.size();
        if (status < 200 || status >= 300 || !failures.isEmpty()) {
            qWarning() << "[GarminUpload] Response detail:" << QString::fromUtf8(body.left(500)).simplified();
        }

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

        const QString locationActivityId = extractActivityIdFromLocation(locationUrl);
        if (!locationActivityId.isEmpty()) {
            applyPrivacyAndFinish(localActivityId, locationActivityId, accessToken, makePrivate, resolvedDomain);
            return;
        }

        if (locationUrl.isValid()) {
            pollUploadStatus(localActivityId, locationUrl, uploadId, accessToken, makePrivate,
                             resolvedDomain, activityStartedAtSec, 0);
            return;
        }

        if (!uploadId.isEmpty() && uploadId != QStringLiteral("0")) {
            lookupUploadedActivity(localActivityId, uploadId, accessToken, makePrivate,
                                   resolvedDomain, activityStartedAtSec, 0);
            return;
        }

        emit uploadFinished(localActivityId, false, false, {},
            importFailureMessage(body));
    });
}

void GarminConnectUploader::pollUploadStatus(qint64 localActivityId, const QUrl &statusUrl,
                                             const QString &uploadId, const QString &accessToken,
                                             bool makePrivate, const QString &domain,
                                             qint64 activityStartedAtSec, int attempt)
{
    const quint64 generation = m_generation;
    if (attempt >= kMaxImportPollAttempts) {
        lookupUploadedActivity(localActivityId, uploadId, accessToken, makePrivate,
                               domain, activityStartedAtSec, 0);
        return;
    }

    QTimer::singleShot(kImportPollDelayMs, this,
                       [this, localActivityId, statusUrl, uploadId, accessToken, makePrivate, domain, activityStartedAtSec, attempt, generation] {
        if (generation != m_generation) return;
        qInfo() << "[GarminUpload] Polling Location status attempt=" << (attempt + 1)
                << "url=" << statusUrl.toString();
        QNetworkRequest req(statusUrl);
        applyGarminApiHeaders(req, accessToken, domain);
        req.setTransferTimeout(15000);

        QNetworkReply *reply = m_network.get(req);
        connect(reply, &QNetworkReply::finished, this,
                [this, reply, localActivityId, statusUrl, uploadId, accessToken, makePrivate, domain, activityStartedAtSec, attempt, generation] {
            if (generation != m_generation) { reply->deleteLater(); return; }
            const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
            const QByteArray body = reply->readAll();
            const QUrl finalUrl = reply->url();
            const QByteArray rawLocation = reply->rawHeader("Location");
            const QUrl headerLocation = reply->header(QNetworkRequest::LocationHeader).toUrl();
            const auto netErr = reply->error();
            const QString netMsg = reply->errorString();
            reply->deleteLater();

            qInfo() << "[GarminUpload] Poll response attempt=" << (attempt + 1)
                    << "status=" << status << "netErr=" << netErr
                    << "finalUrl=" << finalUrl.toString() << "bytes=" << body.size();

            if (netErr != QNetworkReply::NoError || status < 200 || status >= 300) {
                qWarning() << "[GarminUpload] Poll error body:" << QString::fromUtf8(body.left(400)).simplified();
                if (status == 404) {
                    lookupUploadedActivity(localActivityId, uploadId, accessToken, makePrivate,
                                           domain, activityStartedAtSec, 0);
                    return;
                }
                const QString msg = status > 0
                    ? QStringLiteral("Garmin import status check failed (HTTP %1).").arg(status)
                    : QStringLiteral("Network error checking Garmin import status: %1").arg(netMsg);
                emit uploadFinished(localActivityId, false, false, {}, msg);
                return;
            }

            const QString fromLoc = extractActivityIdFromLocation(headerLocation.isValid() ? headerLocation : QUrl(QString::fromUtf8(rawLocation)));
            if (!fromLoc.isEmpty()) {
                applyPrivacyAndFinish(localActivityId, fromLoc, accessToken, makePrivate, domain);
                return;
            }
            const QString fromFinal = extractActivityIdFromLocation(finalUrl);
            if (!fromFinal.isEmpty()) {
                applyPrivacyAndFinish(localActivityId, fromFinal, accessToken, makePrivate, domain);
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
            pollUploadStatus(localActivityId, statusUrl, uploadId, accessToken, makePrivate,
                             domain, activityStartedAtSec, attempt + 1);
        });
    });
}

void GarminConnectUploader::lookupUploadedActivity(qint64 localActivityId, const QString &uploadId,
                                                   const QString &accessToken, bool makePrivate,
                                                   const QString &domain, qint64 activityStartedAtSec, int attempt)
{
    const quint64 generation = m_generation;
    if (activityStartedAtSec <= 0) {
        emit uploadFinished(localActivityId, false, false, {},
            QStringLiteral("Garmin accepted the file (upload %1) asynchronously without a status link. Check Garmin Connect or retry.").arg(uploadId));
        return;
    }
    if (attempt >= kMaxImportPollAttempts) {
        emit uploadFinished(localActivityId, false, false, {},
            QStringLiteral("Garmin accepted the file (upload %1), but Kinetiqo could not reliably identify its activity in recent activities. It may still be processing, or multiple activities may share the same start time. Check Garmin Connect before retrying.").arg(uploadId));
        return;
    }

    QTimer::singleShot(kImportPollDelayMs, this,
                       [this, localActivityId, uploadId, accessToken, makePrivate, domain, activityStartedAtSec, attempt, generation] {
        if (generation != m_generation) return;
        QUrl searchUrl = apiBaseUrl(domain);
        searchUrl.setPath(QStringLiteral("/activitylist-service/activities/search/activities"));
        QUrlQuery query;
        query.addQueryItem(QStringLiteral("limit"), QStringLiteral("15"));
        query.addQueryItem(QStringLiteral("start"), QStringLiteral("0"));
        searchUrl.setQuery(query);

        qInfo() << "[GarminUpload] Searching recent activities attempt=" << (attempt + 1)
                << "uploadId=" << uploadId << "expectedStart=" << activityStartedAtSec;
        QNetworkRequest req(searchUrl);
        applyGarminApiHeaders(req, accessToken, domain);
        req.setTransferTimeout(15000);

        QNetworkReply *reply = m_network.get(req);
        connect(reply, &QNetworkReply::finished, this,
                [this, reply, localActivityId, uploadId, accessToken, makePrivate, domain, activityStartedAtSec, attempt, generation] {
            if (generation != m_generation) { reply->deleteLater(); return; }
            const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
            const QByteArray body = reply->readAll();
            const auto netErr = reply->error();
            reply->deleteLater();

            qInfo() << "[GarminUpload] Recent activities response attempt=" << (attempt + 1)
                    << "status=" << status << "netErr=" << netErr << "bytes=" << body.size();

            if (netErr == QNetworkReply::NoError && status >= 200 && status < 300) {
                const QString matchedId = findMatchingActivityId(body, activityStartedAtSec);
                if (!matchedId.isEmpty()) {
                    qInfo() << "[GarminUpload] Matched uploaded Garmin activityId=" << matchedId
                            << "for localActivityId=" << localActivityId;
                    applyPrivacyAndFinish(localActivityId, matchedId, accessToken, makePrivate, domain);
                    return;
                }
            } else {
                qWarning() << "[GarminUpload] Activity search failed status=" << status
                           << "body=" << QString::fromUtf8(body.left(300)).simplified();
            }

            lookupUploadedActivity(localActivityId, uploadId, accessToken, makePrivate,
                                   domain, activityStartedAtSec, attempt + 1);
        });
    });
}

void GarminConnectUploader::applyPrivacyAndFinish(qint64 localActivityId, const QString &remoteId,
                                                  const QString &accessToken, bool makePrivate,
                                                  const QString &domain)
{
    const quint64 generation = m_generation;
    if (!makePrivate) {
        emit uploadFinished(localActivityId, true, false, remoteId,
                            QStringLiteral("Imported to Garmin Connect."));
        return;
    }

    // Garmin's import endpoint does not expose a documented visibility
    // parameter. Apply privacy through the same activity metadata update
    // used by Garmin Connect clients after the import has been processed.
    QUrl privacyUrl = apiBaseUrl(domain);
    privacyUrl.setPath(QStringLiteral("/activity-service/activity/%1").arg(remoteId));
    QNetworkRequest privacyRequest(privacyUrl);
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
            [this, privacyReply, localActivityId, remoteId, generation] {
        if (generation != m_generation) { privacyReply->deleteLater(); return; }
        const int privacyStatus = privacyReply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const auto privacyError = privacyReply->error();
        const QString privacyErrorText = privacyReply->errorString();
        privacyReply->deleteLater();
        qInfo() << "[GarminUpload] Privacy PUT status=" << privacyStatus
                << "netErr=" << privacyError << "remoteId=" << remoteId;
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
