#include "../src/fitexporter.h"
#include "../src/garminconnectauth.h"
#include "../src/garminconnectuploader.h"
#include "../src/garminsyncservice.h"
#include "../src/workoutrepository.h"
#include <QCoreApplication>
#include <QDateTime>
#include <QDebug>
#include <QEventLoop>
#include <QHostAddress>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTimer>
#include <QTimeZone>
#include <QUrlQuery>

#define CHECK(cond, msg)                                                                           \
    do {                                                                                           \
        if (!(cond)) {                                                                             \
            qCritical() << "FAIL:" << (msg);                                                       \
            return 1;                                                                              \
        }                                                                                          \
    } while (false)


static quint16 testFitCrc(const QByteArray &data, qsizetype length)
{
    static constexpr quint16 table[16] = {0x0000,0xCC01,0xD801,0x1400,0xF001,0x3C00,0x2800,0xE401,0xA001,0x6C00,0x7800,0xB401,0x5000,0x9C01,0x8801,0x4400};
    quint16 crc = 0;
    for (qsizetype i = 0; i < length; ++i) {
        const auto byte = static_cast<unsigned char>(data.at(i));
        quint16 tmp = table[crc & 0x0F]; crc = static_cast<quint16>((crc >> 4) & 0x0FFF); crc = static_cast<quint16>(crc ^ tmp ^ table[byte & 0x0F]);
        tmp = table[crc & 0x0F]; crc = static_cast<quint16>((crc >> 4) & 0x0FFF); crc = static_cast<quint16>(crc ^ tmp ^ table[(byte >> 4) & 0x0F]);
    }
    return crc;
}

static QByteArray toLegacy12ByteHeader(QByteArray fit)
{
    if (fit.size() < 16 || static_cast<unsigned char>(fit.at(0)) != 14) return {};
    fit.remove(12, 2);
    fit[0] = char(12);
    const quint16 crc = testFitCrc(fit, fit.size() - 2);
    fit[fit.size() - 2] = static_cast<char>(crc & 0xFF);
    fit[fit.size() - 1] = static_cast<char>((crc >> 8) & 0xFF);
    return fit;
}


class MockGarminServer final : public QObject
{
public:
    explicit MockGarminServer(QObject *parent = nullptr) : QObject(parent)
    {
        QObject::connect(&m_server, &QTcpServer::newConnection, this, [this] {
            while (m_server.hasPendingConnections()) {
                QTcpSocket *socket = m_server.nextPendingConnection();
                QObject::connect(socket, &QTcpSocket::readyRead, this, [this, socket] { readRequest(socket); });
            }
        });
    }

    bool listen() { return m_server.listen(QHostAddress::LocalHost, 0); }
    QUrl baseUrl() const
    {
        return QUrl(QStringLiteral("http://127.0.0.1:%1").arg(m_server.serverPort()));
    }
    QByteArray request() const { return m_request; }

private:
    void readRequest(QTcpSocket *socket)
    {
        m_request += socket->readAll();
        if (m_responded) return;
        const qsizetype headerEnd = m_request.indexOf("\r\n\r\n");
        if (headerEnd < 0) return;
        const QByteArray headers = m_request.left(headerEnd);
        static const QRegularExpression contentLengthRe(QStringLiteral("Content-Length\\s*:\\s*(\\d+)"),
                                                        QRegularExpression::CaseInsensitiveOption);
        const auto match = contentLengthRe.match(QString::fromLatin1(headers));
        if (match.hasMatch()) {
            const qsizetype expectedBody = match.captured(1).toLongLong();
            if (m_request.size() - headerEnd - 4 < expectedBody) return;
        }
        m_responded = true;
        const QByteArray responseBody = R"({"detailedImportResult":{"successes":[{"internalId":12345}]}})";
        QByteArray response = "HTTP/1.1 200 OK\r\nContent-Type: application/json\r\nContent-Length: ";
        response += QByteArray::number(responseBody.size());
        response += "\r\nConnection: close\r\n\r\n";
        response += responseBody;
        socket->write(response);
        socket->flush();
        socket->disconnectFromHost();
    }

    QTcpServer m_server;
    QByteArray m_request;
    bool m_responded = false;
};

int main(int argc, char **argv)
{
    QStandardPaths::setTestModeEnabled(true);
    QCoreApplication app(argc, argv);
    app.setOrganizationName(QStringLiteral("KinetiqoTest"));
    app.setApplicationName(QStringLiteral("GarminIntegrationTest"));

    // 1. Token input parsing variants
    {
        QJsonObject bundle;
        QString err;
        CHECK(GarminConnectAuth::parseTokenInput(
                  QStringLiteral(R"({"oauth1_token":{"oauth_token":"o1","oauth_token_secret":"s1"},"oauth2_token":{"access_token":"a2"},"domain":"garmin.cn"})"),
                  &bundle, &err),
              err);
        CHECK(bundle.value(QStringLiteral("oauth1_token")).toObject().value(QStringLiteral("oauth_token")) == QStringLiteral("o1"),
              "oauth1_token parsed");
        CHECK(bundle.value(QStringLiteral("oauth2_token")).toObject().value(QStringLiteral("access_token")) == QStringLiteral("a2"),
              "oauth2_token parsed");

        QJsonObject listBundle;
        CHECK(GarminConnectAuth::parseTokenInput(
                  QStringLiteral(R"([{"oauth_token":"lo1","oauth_token_secret":"ls1"},{"access_token":"la2"}])"),
                  &listBundle, &err),
              err);
        CHECK(listBundle.value(QStringLiteral("oauth1_token")).toObject().value(QStringLiteral("oauth_token")) == QStringLiteral("lo1"),
              "garth array oauth1 parsed");
        CHECK(listBundle.value(QStringLiteral("oauth2_token")).toObject().value(QStringLiteral("access_token")) == QStringLiteral("la2"),
              "garth array oauth2 parsed");

        QJsonObject bearerBundle;
        CHECK(GarminConnectAuth::parseTokenInput(QStringLiteral("Bearer eyJhbGciOiJIUzI1NiIsInR5cCI6IkpXVCJ9.test"), &bearerBundle, &err), err);
        CHECK(bearerBundle.value(QStringLiteral("oauth2_token")).toObject().value(QStringLiteral("access_token"))
                  == QStringLiteral("eyJhbGciOiJIUzI1NiIsInR5cCI6IkpXVCJ9.test"),
              "Bearer prefix stripped");

        QJsonObject o1Only;
        CHECK(GarminConnectAuth::parseTokenInput(QStringLiteral(R"({"oauth_token":"k1","oauth_token_secret":"sec1"})"), &o1Only, &err), err);
        CHECK(o1Only.value(QStringLiteral("oauth1_token")).toObject().value(QStringLiteral("oauth_token")) == QStringLiteral("k1"),
              "raw oauth1 object wrapped");

        QJsonObject bad;
        CHECK(!GarminConnectAuth::parseTokenInput(QStringLiteral(""), &bad, &err), "empty rejected");
        CHECK(!GarminConnectAuth::parseTokenInput(QStringLiteral("not a valid token"), &bad, &err), "whitespace rejected");
        CHECK(!GarminConnectAuth::parseTokenInput(QStringLiteral("{}"), &bad, &err), "empty JSON object rejected");
    }

    // 2. Auth state & token lifecycle
    {
        GarminConnectAuth auth;
        CHECK(!auth.isAuthenticated(), "initially unauthenticated");
        const qint64 futureExp = QDateTime::currentSecsSinceEpoch() + 3600;
        const QJsonObject saved{
            {QStringLiteral("oauth1_token"), QJsonObject{{QStringLiteral("oauth_token"), QStringLiteral("t1")}, {QStringLiteral("oauth_token_secret"), QStringLiteral("sec")}, {QStringLiteral("domain"), QStringLiteral("garmin.cn")}}},
            {QStringLiteral("oauth2_token"), QJsonObject{{QStringLiteral("access_token"), QStringLiteral("acc")}, {QStringLiteral("expires_at"), futureExp}}},
            {QStringLiteral("display_name"), QStringLiteral("Rider One")},
            {QStringLiteral("user_id"), QStringLiteral("12345")}
        };
        auth.restoreTokens(saved);
        CHECK(auth.isAuthenticated(), "restored unexpired token is authenticated");
        CHECK(auth.hasRefreshCredentials(), "has refresh credentials");
        CHECK(auth.domain() == QStringLiteral("garmin.cn"), "domain restored");
        CHECK(auth.displayName() == QStringLiteral("Rider One"), "display name restored");
        CHECK(auth.userId() == QStringLiteral("12345"), "user id restored");

        auth.clearSession();
        CHECK(!auth.isAuthenticated(), "cleared session is unauthenticated");
        CHECK(!auth.hasAnyToken(), "cleared session has no tokens");
    }

    // 3. FIT encoding + Uploader validation & failure parsing
    {
        RecordedActivity act;
        act.workoutId = 1;
        act.workoutName = QStringLiteral("Test Ride");
        act.startedAtSec = 1700000000;
        act.endedAtSec = 1700000060;
        act.durationSeconds = 60;
        act.elapsedSeconds = 60;
        act.ftpWatts = 250;
        act.avgPowerWatts = 200;
        act.maxPowerWatts = 240;
        act.normalizedPowerWatts = 205;
        act.intensityFactor = 0.82;
        act.tss = 1.1;
        act.totalWorkKj = 12.0;
        for (int i = 0; i < 60; ++i) {
            ActivitySample s;
            s.timestampSec = act.startedAtSec + i;
            s.elapsedSec = i + 1;
            s.powerWatts = 200.0;
            s.hasPower = true;
            s.heartRateBpm = 140;
            s.hasHeartRate = true;
            s.cadenceRpm = 90;
            s.hasCadence = true;
            s.speedKmh = 32.0;
            s.distanceMeters = i * 8.8;
            act.samples.append(s);
        }
        QString err;
        const QByteArray fit = FitExporter::encodeActivity(act, &err);
        CHECK(!fit.isEmpty(), err);
        CHECK(GarminConnectUploader::looksLikeFitFile(fit), "encoded FIT passes header & CRC checks");
        const QByteArray legacyFit = toLegacy12ByteHeader(fit);
        CHECK(!legacyFit.isEmpty(), "legacy FIT fixture created");
        CHECK(GarminConnectUploader::looksLikeFitFile(legacyFit), "valid 12-byte FIT header is accepted without header CRC");
        QByteArray corruptedLegacy = legacyFit;
        corruptedLegacy[corruptedLegacy.size() - 1] = char(corruptedLegacy.at(corruptedLegacy.size() - 1) ^ 0x01);
        CHECK(!GarminConnectUploader::looksLikeFitFile(corruptedLegacy), "legacy FIT with invalid file CRC is rejected");

        QByteArray corrupted = fit;
        corrupted[corrupted.size() - 5] = char(corrupted.at(corrupted.size() - 5) ^ 0xFF);
        CHECK(!GarminConnectUploader::looksLikeFitFile(corrupted), "corrupted FIT fails CRC check");

        const QByteArray garminErr = R"({"detailedImportResult":{"failures":[{"messages":[{"content":"Duplicate Activity"}]}]}})";
        CHECK(GarminConnectUploader::importFailureMessage(garminErr) == QStringLiteral("Duplicate Activity"),
              "import failure message parsed");

        const QByteArray searchJson = R"([
            {"activityId": 111111, "startTimeGMT": "2026-12-06 18:00:00"},
            {"activityId": 222222, "startTimeGMT": "2026-12-06 20:24:10"}
        ])";
        const qint64 expectedStart = QDateTime(QDate(2026, 12, 6), QTime(20, 24, 0), QTimeZone::utc()).toSecsSinceEpoch();
        CHECK(GarminConnectUploader::findMatchingActivityId(searchJson, expectedStart) == QStringLiteral("222222"),
              "findMatchingActivityId matches async uploaded activity within tolerance");
        CHECK(GarminConnectUploader::findMatchingActivityId(searchJson, expectedStart + 600).isEmpty(),
              "findMatchingActivityId rejects distant activities");

        const QByteArray ambiguousSearchJson = R"([
            {"activityId": 333333, "startTimeGMT": "2026-12-06 20:24:00"},
            {"activityId": 444444, "startTimeGMT": "2026-12-06 20:24:00"}
        ])";
        CHECK(GarminConnectUploader::findMatchingActivityId(ambiguousSearchJson, expectedStart).isEmpty(),
              "findMatchingActivityId refuses to guess between activities with the same start time");

        const QByteArray offsetSearchJson = R"([
            {"activityId": 555555, "startTimeGMT": "2026-12-06T21:24:00+01:00"}
        ])";
        CHECK(GarminConnectUploader::findMatchingActivityId(offsetSearchJson, expectedStart) == QStringLiteral("555555"),
              "findMatchingActivityId preserves explicit ISO timezone offsets");

        // Exercise the real multipart uploader against a local mock endpoint.
        MockGarminServer mockServer;
        CHECK(mockServer.listen(), "mock Garmin HTTP server starts");
        GarminConnectUploader uploader(mockServer.baseUrl());
        bool uploadFinished = false;
        bool uploadSucceeded = false;
        QString uploadedRemoteId;
        QString uploadMessage;
        QEventLoop uploadLoop;
        QObject::connect(&uploader, &GarminConnectUploader::uploadFinished, &app,
                         [&](qint64 id, bool success, bool duplicate, const QString &remoteId, const QString &message) {
            if (id != 4242) return;
            uploadFinished = true;
            uploadSucceeded = success && !duplicate;
            uploadedRemoteId = remoteId;
            uploadMessage = message;
            uploadLoop.quit();
        });
        QTimer::singleShot(5000, &uploadLoop, &QEventLoop::quit);
        uploader.uploadFit(4242, fit, QStringLiteral("mock-access-token"), false,
                           QStringLiteral("garmin.com"), act.startedAtSec);
        uploadLoop.exec();
        CHECK(uploadFinished, "mock Garmin upload completes before timeout");
        CHECK(uploadSucceeded && uploadedRemoteId == QStringLiteral("12345"), uploadMessage);
        CHECK(mockServer.request().contains("POST /upload-service/upload/.fit HTTP/1.1"),
              "uploader sends multipart POST to Garmin import endpoint");
        CHECK(mockServer.request().contains("Bearer mock-access-token"),
              "uploader sends bearer authorization header");
        CHECK(mockServer.request().contains(fit), "multipart body contains the exact FIT payload");

        const QByteArray isoSearchJson = R"([
            {"activityId": 333333, "startTimeGMT": "2026-12-06T20:24:10.000Z"}
        ])";
        CHECK(GarminConnectUploader::findMatchingActivityId(isoSearchJson, expectedStart) == QStringLiteral("333333"),
              "findMatchingActivityId accepts ISO timestamps with milliseconds");

        const QByteArray isoNoMillisSearchJson = R"([
            {"activityId": 444444, "startTimeGMT": "2026-12-06T20:24:10Z"}
        ])";
        CHECK(GarminConnectUploader::findMatchingActivityId(isoNoMillisSearchJson, expectedStart) == QStringLiteral("444444"),
              "findMatchingActivityId accepts ISO timestamps without milliseconds");
    }

    // 4. Repository preferences, encrypted secrets & upload states
    {
        QString dbPath;
        {
            WorkoutRepository repo;
            CHECK(repo.isOpen(), repo.errorString());
            dbPath = repo.databasePath();

            QString err;
            CHECK(repo.setGarminPreferences(true, false, 1700000123, &err), err);
            CHECK(repo.garminAutoUpload(), "auto upload saved");
            CHECK(!repo.garminUploadPrivate(), "private=false saved");
            CHECK(repo.garminLegalAcceptedAt() == 1700000123, "legal timestamp saved");

            const QJsonObject secrets{
                {QStringLiteral("oauth1_token"), QJsonObject{{QStringLiteral("oauth_token"), QStringLiteral("tk")}}},
                {QStringLiteral("oauth2_token"), QJsonObject{{QStringLiteral("access_token"), QStringLiteral("ac")}}}
            };
            CHECK(repo.saveGarminSecrets(secrets, &err), err);
            QJsonObject loaded;
            CHECK(repo.loadGarminSecrets(&loaded, &err), err);
            CHECK(loaded.value(QStringLiteral("oauth2_token")).toObject().value(QStringLiteral("access_token"))
                      == QStringLiteral("ac"),
                  "encrypted secrets round-trip");

            RecordedActivity act;
            act.workoutId = 0;
            act.workoutName = QStringLiteral("Repo Ride");
            act.startedAtSec = 1700001000;
            act.endedAtSec = 1700001100;
            act.durationSeconds = 100;
            act.elapsedSeconds = 100;
            qint64 actId = 0;
            CHECK(repo.addActivity(act, &actId, &err), err);
            CHECK(actId > 0, "activity inserted");

            ActivityUploadState st;
            st.status = QStringLiteral("uploaded");
            st.remoteActivityId = QStringLiteral("998877");
            st.isPrivate = true;
            st.attemptCount = 1;
            st.uploadedAt = 1700001105;
            CHECK(repo.saveGarminUploadState(actId, st, &err), err);

            const auto states = repo.garminUploadStatesByActivity(&err);
            CHECK(states.contains(actId) && states.value(actId).remoteActivityId == QStringLiteral("998877"),
                  "batch upload state query returns saved state");

            CHECK(repo.deleteActivity(actId, &err), err);
            const auto afterDel = repo.garminUploadStatesByActivity(&err);
            CHECK(!afterDel.contains(actId), "upload state removed when activity deleted");

            CHECK(repo.clearGarminSecrets(&err), err);
            QJsonObject afterClear;
            CHECK(repo.loadGarminSecrets(&afterClear, &err) && afterClear.isEmpty(), "secrets cleared");

            // 5. GarminSyncService orchestration checks (legal gate, secret load, offline upload state)
            CHECK(repo.setGarminPreferences(true, true, 0, &err), err);
            GarminSyncService sync(repo);
            CHECK(sync.authState() == GarminSyncService::AuthState::Disconnected, "sync starts disconnected");
            sync.beginLogin(QStringLiteral("rider@example.com"), QStringLiteral("secret"));
            CHECK(sync.authState() == GarminSyncService::AuthState::Disconnected && !sync.isBusy(),
                  "login blocked until legal notice accepted");
            sync.importToken(QStringLiteral("Bearer eyJhbGciOiJIUzI1NiIsInR5cCI6IkpXVCJ9.test"));
            CHECK(sync.authState() == GarminSyncService::AuthState::Disconnected && !sync.isBusy(),
                  "token import blocked until legal notice accepted");

            RecordedActivity syncAct;
            syncAct.workoutName = QStringLiteral("Sync Check");
            syncAct.startedAtSec = 1700002000;
            syncAct.endedAtSec = 1700002030;
            syncAct.durationSeconds = 30;
            syncAct.elapsedSeconds = 30;
            qint64 syncActId = 0;
            CHECK(repo.addActivity(syncAct, &syncActId, &err), err);
            ActivityUploadState interrupted;
            interrupted.status = QStringLiteral("uploading");
            CHECK(repo.saveGarminUploadState(syncActId, interrupted, &err), err);
            sync.loadFromRepository();
            ActivityUploadState recovered;
            CHECK(repo.garminUploadState(syncActId, &recovered, &err), err);
            CHECK(recovered.status == QStringLiteral("failed") && recovered.lastError.contains(QStringLiteral("interrupted"), Qt::CaseInsensitive),
                  "startup marks interrupted Garmin uploads retryable instead of leaving them stuck");
            sync.uploadActivity(syncActId);
            ActivityUploadState failState;
            CHECK(repo.garminUploadState(syncActId, &failState, &err), err);
            CHECK(failState.status == QStringLiteral("failed") && !failState.lastError.isEmpty(),
                  "disconnected upload records failed state cleanly");

            const qint64 futureExp = QDateTime::currentSecsSinceEpoch() + 3600;
            CHECK(repo.saveGarminSecrets(
                      QJsonObject{
                          {QStringLiteral("oauth1_token"), QJsonObject{{QStringLiteral("oauth_token"), QStringLiteral("t")}, {QStringLiteral("oauth_token_secret"), QStringLiteral("s")}}},
                          {QStringLiteral("oauth2_token"), QJsonObject{{QStringLiteral("access_token"), QStringLiteral("a")}, {QStringLiteral("expires_at"), futureExp}}},
                          {QStringLiteral("display_name"), QStringLiteral("Synced Rider")}
                      },
                      &err),
                  err);
            sync.loadFromRepository();
            CHECK(sync.isConnected() && sync.displayName() == QStringLiteral("Synced Rider"),
                  "sync restores connected state from encrypted secrets");
            sync.disconnectAccount();
            CHECK(!sync.isConnected() && !sync.hasCredentials(), "disconnect clears credentials and state");
        }
        if (!dbPath.isEmpty()) QFile::remove(dbPath);
    }

    // 6. Garmin SSO HTML CSRF & MFA form parsing + embed URL merging
    {
        const QByteArray reorderedCsrfHtml = R"(
            <form id="login-form" method="post">
              <input value="tok-abc-123" id="csrf" name="_csrf" type="hidden" />
            </form>
        )";
        CHECK(GarminConnectAuth::csrfFromHtml(reorderedCsrfHtml) == QStringLiteral("tok-abc-123"),
              "csrfFromHtml handles reordered attributes");

        const QByteArray mfaHtml = R"(
            <html><head><title>MFA Verification</title></head><body>
            <form action="/sso/verifyMFA/loginEnterMfaCode?id=gauth-widget&amp;embedWidget=true" method="post">
              <input type="hidden" name="embed" value="true" />
              <input type="hidden" value="emailEnterMfaCode" name="fromPage" />
              <input id="csrf" type="hidden" name="_csrf" value="mfa-csrf-999" />
              <input type="text" name="mfa-code" />
            </form>
            </body></html>
        )";
        QString actionUrl;
        QMap<QString, QString> hidden;
        QString csrf;
        CHECK(GarminConnectAuth::parseMfaChallenge(
                  QUrl(QStringLiteral("https://sso.garmin.com/sso/signin")),
                  mfaHtml, QStringLiteral("garmin.com"), &actionUrl, &hidden, &csrf),
              "parseMfaChallenge parses form");
        CHECK(csrf == QStringLiteral("mfa-csrf-999"), "parseMfaChallenge extracts MFA csrf");
        CHECK(hidden.value(QStringLiteral("fromPage")) == QStringLiteral("emailEnterMfaCode"),
              "parseMfaChallenge preserves hidden fromPage");
        CHECK(actionUrl == QStringLiteral("https://sso.garmin.com/sso/verifyMFA/loginEnterMfaCode?id=gauth-widget&embedWidget=true"),
              "parseMfaChallenge unescapes &amp; in action URL");

        const QUrl mergedUrl = GarminConnectAuth::buildSsoEmbedUrl(QUrl(actionUrl), QStringLiteral("garmin.com"));
        const QUrlQuery mergedQuery(mergedUrl);
        CHECK(mergedQuery.allQueryItemValues(QStringLiteral("id")).size() == 1,
              "buildSsoEmbedUrl does not duplicate existing id query item");
        CHECK(mergedQuery.allQueryItemValues(QStringLiteral("embedWidget")).size() == 1,
              "buildSsoEmbedUrl does not duplicate existing embedWidget query item");
        CHECK(mergedQuery.hasQueryItem(QStringLiteral("gauthHost")),
              "buildSsoEmbedUrl fills missing SSO query items");
    }

    qInfo() << "Garmin integration tests passed";
    return 0;
}
