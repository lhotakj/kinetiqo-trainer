#include "intervalsicuploader.h"

#include <QHttpMultiPart>
#include <QHttpPart>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QUrlQuery>

namespace {
const QUrl kDefaultApiBaseUrl(QStringLiteral("https://intervals.icu/api/v1"));

bool looksLikeFitFile(const QByteArray &payload)
{
    if (payload.size() < 14)
        return false;
    const auto headerSize = static_cast<unsigned char>(payload.at(0));
    if (headerSize != 12 && headerSize != 14)
        return false;
    if (payload.mid(8, 4) != QByteArrayLiteral(".FIT"))
        return false;
    const quint32 dataSize = static_cast<unsigned char>(payload.at(4))
        | (static_cast<quint32>(static_cast<unsigned char>(payload.at(5))) << 8)
        | (static_cast<quint32>(static_cast<unsigned char>(payload.at(6))) << 16)
        | (static_cast<quint32>(static_cast<unsigned char>(payload.at(7))) << 24);
    return static_cast<quint64>(headerSize) + dataSize + 2u
        == static_cast<quint64>(payload.size());
}
}

IntervalsIcuUploader::IntervalsIcuUploader(QObject *parent)
    : IntervalsIcuUploader(kDefaultApiBaseUrl, parent)
{
}

IntervalsIcuUploader::IntervalsIcuUploader(const QUrl &apiBaseUrl, QObject *parent)
    : QObject(parent), m_network(this), m_apiBaseUrl(apiBaseUrl)
{
    if (!m_apiBaseUrl.isValid() || m_apiBaseUrl.isEmpty())
        m_apiBaseUrl = kDefaultApiBaseUrl;
    while (m_apiBaseUrl.path().endsWith(QLatin1Char('/'))) {
        QString path = m_apiBaseUrl.path();
        path.chop(1);
        m_apiBaseUrl.setPath(path);
    }
}

void IntervalsIcuUploader::cancelAll()
{
    ++m_generation;
    const auto replies = m_network.findChildren<QNetworkReply *>();
    for (QNetworkReply *reply : replies) {
        if (reply && reply->isRunning())
            reply->abort();
    }
}

QByteArray IntervalsIcuUploader::buildAuthorizationHeader(const QString &credential, AuthMode authMode)
{
    const QString trimmed = credential.trimmed();
    if (authMode == AuthMode::ApiKey) {
        const QByteArray raw = QByteArrayLiteral("API_KEY:") + trimmed.toUtf8();
        return QByteArrayLiteral("Basic ") + raw.toBase64();
    }
    return QByteArrayLiteral("Bearer ") + trimmed.toUtf8();
}

QUrl IntervalsIcuUploader::buildAthleteUrl(const QUrl &apiBaseUrl, const QString &athleteId)
{
    QUrl url = apiBaseUrl;
    QString path = url.path();
    if (!path.endsWith(QLatin1Char('/')))
        path += QLatin1Char('/');
    const QString cleanId = athleteId.trimmed().isEmpty() ? QStringLiteral("0") : athleteId.trimmed();
    path += QStringLiteral("athlete/%1").arg(cleanId);
    url.setPath(path);
    return url;
}

QUrl IntervalsIcuUploader::buildUploadUrl(const QUrl &apiBaseUrl, const QString &activityName,
                                          const QString &description, const QString &externalId)
{
    QUrl url = apiBaseUrl;
    QString path = url.path();
    if (!path.endsWith(QLatin1Char('/')))
        path += QLatin1Char('/');
    path += QStringLiteral("athlete/0/activities");
    url.setPath(path);

    QUrlQuery query;
    if (!activityName.trimmed().isEmpty())
        query.addQueryItem(QStringLiteral("name"), activityName.trimmed());
    if (!description.trimmed().isEmpty())
        query.addQueryItem(QStringLiteral("description"), description.trimmed());
    if (!externalId.trimmed().isEmpty())
        query.addQueryItem(QStringLiteral("external_id"), externalId.trimmed());
    url.setQuery(query);
    return url;
}

bool IntervalsIcuUploader::parseUploadResponse(const QByteArray &body, QString *remoteActivityId,
                                                QString *errorMessage)
{
    QJsonParseError parseError;
    const QJsonDocument doc = QJsonDocument::fromJson(body, &parseError);
    if (parseError.error != QJsonParseError::NoError || !doc.isObject()) {
        if (errorMessage)
            *errorMessage = QStringLiteral("Intervals.icu returned an unreadable upload response.");
        return false;
    }

    const QJsonObject object = doc.object();
    const QString error = object.value(QStringLiteral("error")).toString().trimmed();
    if (!error.isEmpty()) {
        if (errorMessage)
            *errorMessage = error.left(300);
        return false;
    }

    QString id = object.value(QStringLiteral("id")).toVariant().toString().trimmed();
    if (id.isEmpty())
        id = object.value(QStringLiteral("activity_id")).toVariant().toString().trimmed();
    if (id.isEmpty())
        id = object.value(QStringLiteral("id_str")).toString().trimmed();

    if (remoteActivityId)
        *remoteActivityId = id;
    if (errorMessage)
        errorMessage->clear();
    // A valid success response may represent an asynchronous import and may
    // not yet include the final activity ID. The caller must not invent one.
    return true;
}

void IntervalsIcuUploader::testConnection(const QString &credential, const QString &athleteId,
                                          AuthMode authMode)
{
    if (credential.trimmed().isEmpty()) {
        emit connectionTested(false, {}, {}, QStringLiteral("Enter an Intervals.icu API key."));
        return;
    }

    const quint64 generation = ++m_generation;
    const QUrl url = buildAthleteUrl(m_apiBaseUrl, athleteId);
    QNetworkRequest request(url);
    request.setRawHeader("Authorization", buildAuthorizationHeader(credential, authMode));
    request.setRawHeader("Accept", QByteArrayLiteral("application/json"));

    QNetworkReply *reply = m_network.get(request);
    connect(reply, &QNetworkReply::finished, this, [this, reply, generation, athleteId] {
        const QByteArray body = reply->readAll();
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const QNetworkReply::NetworkError networkError = reply->error();
        const QString networkMessage = reply->errorString();
        reply->deleteLater();
        if (generation != m_generation)
            return;

        if (networkError != QNetworkReply::NoError || status < 200 || status >= 300) {
            QString message;
            if (status == 401 || status == 403)
                message = QStringLiteral("Intervals.icu rejected the API key (HTTP %1).").arg(status);
            else if (status == 429)
                message = QStringLiteral("Intervals.icu rate limit reached. Try again later.");
            else if (status > 0)
                message = QStringLiteral("Intervals.icu returned HTTP %1: %2")
                              .arg(status).arg(QString::fromUtf8(body).left(200).simplified());
            else
                message = QStringLiteral("Could not reach Intervals.icu: %1").arg(networkMessage);
            emit connectionTested(false, {}, {}, message);
            return;
        }

        const QJsonDocument doc = QJsonDocument::fromJson(body);
        if (!doc.isObject()) {
            emit connectionTested(false, {}, {}, QStringLiteral("Intervals.icu returned an invalid profile response."));
            return;
        }
        const QJsonObject obj = doc.object();
        const QString resolvedId = obj.value(QStringLiteral("id")).toVariant().toString().trimmed();
        const QString name = obj.value(QStringLiteral("name")).toString().trimmed();
        const QString finalId = resolvedId.isEmpty() ? athleteId.trimmed() : resolvedId;
        emit connectionTested(true, finalId, name,
                              name.isEmpty()
                                  ? QStringLiteral("Connected to Intervals.icu.")
                                  : QStringLiteral("Connected to Intervals.icu as %1.").arg(name));
    });
}

void IntervalsIcuUploader::uploadFit(qint64 localActivityId, const QByteArray &fitPayload,
                                     const QString &accessToken, const QString &activityName,
                                     const QString &description, AuthMode authMode)
{
    if (localActivityId <= 0) {
        emit uploadFinished(localActivityId, false, {}, QStringLiteral("Invalid local activity ID."));
        return;
    }
    if (accessToken.trimmed().isEmpty()) {
        emit uploadFinished(localActivityId, false, {}, QStringLiteral("Intervals.icu authorization is missing."));
        return;
    }
    if (!looksLikeFitFile(fitPayload)) {
        emit uploadFinished(localActivityId, false, {},
                            QStringLiteral("The generated FIT file has an invalid header or length."));
        return;
    }

    const quint64 generation = ++m_generation;
    const QString name = activityName.trimmed().isEmpty()
        ? QStringLiteral("Kinetiqo Trainer Ride") : activityName.trimmed();
    const QString externalId = QStringLiteral("kinetiqo:%1").arg(localActivityId);
    const QUrl url = buildUploadUrl(m_apiBaseUrl, name, description, externalId);

    auto *multipart = new QHttpMultiPart(QHttpMultiPart::FormDataType);
    QHttpPart filePart;
    filePart.setHeader(QNetworkRequest::ContentDispositionHeader,
                       QVariant(QStringLiteral("form-data; name=\"file\"; filename=\"kinetiqo.fit\"")));
    filePart.setHeader(QNetworkRequest::ContentTypeHeader, QVariant(QStringLiteral("application/octet-stream")));
    filePart.setBody(fitPayload);
    multipart->append(filePart);

    QNetworkRequest request(url);
    request.setRawHeader("Authorization", buildAuthorizationHeader(accessToken, authMode));
    request.setRawHeader("Accept", QByteArrayLiteral("application/json"));

    QNetworkReply *reply = m_network.post(request, multipart);
    multipart->setParent(reply);
    connect(reply, &QNetworkReply::finished, this, [this, reply, localActivityId, generation] {
        const QByteArray body = reply->readAll();
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const QNetworkReply::NetworkError networkError = reply->error();
        const QString networkMessage = reply->errorString();
        reply->deleteLater();
        if (generation != m_generation)
            return;

        if (networkError != QNetworkReply::NoError || status < 200 || status >= 300) {
            QString message;
            if (status == 401 || status == 403)
                message = QStringLiteral("Intervals.icu authorization expired or invalid. Please reconnect the account.");
            else if (status == 429)
                message = QStringLiteral("Intervals.icu rate limit reached. Try again later.");
            else if (status > 0)
                message = QStringLiteral("Intervals.icu returned HTTP %1: %2")
                              .arg(status).arg(QString::fromUtf8(body).left(240).simplified());
            else
                message = QStringLiteral("Could not upload to Intervals.icu: %1").arg(networkMessage);
            emit uploadFinished(localActivityId, false, {}, message);
            return;
        }

        QString remoteId;
        QString parseError;
        if (!parseUploadResponse(body, &remoteId, &parseError)) {
            emit uploadFinished(localActivityId, false, {}, parseError);
            return;
        }
        emit uploadFinished(localActivityId, true, remoteId,
                             remoteId.isEmpty()
                                 ? QStringLiteral("Intervals.icu accepted the FIT upload; processing status is not confirmed.")
                                 : QStringLiteral("Activity uploaded to Intervals.icu."));
    });
}
