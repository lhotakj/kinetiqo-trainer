#include "../src/fitexporter.h"
#include "../src/garminconnectauth.h"
#include "../src/garminconnectuploader.h"
#include "../src/garmincredentialstore.h"
#include "../src/garminsyncservice.h"
#include "../src/workoutrepository.h"
#include <QCoreApplication>
#include <QDateTime>
#include <QDebug>
#include <QEventLoop>
#include <QHash>
#include <QHostAddress>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTimer>
#include <QTimeZone>
#include <QUrlQuery>
#include <functional>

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

class ScriptedGarminServer final : public QObject
{
public:
    struct Response {
        int status = 200;
        QByteArray body;
        int delayMs = 0;
        bool closeWithoutResponse = false;
    };
    using Handler = std::function<Response(const QByteArray &)>;

    explicit ScriptedGarminServer(Handler handler, QObject *parent = nullptr)
        : QObject(parent), m_handler(std::move(handler))
    {
        QObject::connect(&m_server, &QTcpServer::newConnection, this, [this] {
            while (m_server.hasPendingConnections()) {
                QTcpSocket *socket = m_server.nextPendingConnection();
                QObject::connect(socket, &QTcpSocket::readyRead, this, [this, socket] {
                    readRequest(socket);
                });
                QObject::connect(socket, &QTcpSocket::disconnected, this, [this, socket] {
                    m_buffers.remove(socket);
                    socket->deleteLater();
                });
            }
        });
    }

    bool listen() { return m_server.listen(QHostAddress::LocalHost, 0); }
    QUrl baseUrl() const
    {
        return QUrl(QStringLiteral("http://127.0.0.1:%1").arg(m_server.serverPort()));
    }
    const QList<QByteArray> &requests() const { return m_requests; }

private:
    void readRequest(QTcpSocket *socket)
    {
        QByteArray &buffer = m_buffers[socket];
        buffer += socket->readAll();
        const qsizetype headerEnd = buffer.indexOf("\r\n\r\n");
        if (headerEnd < 0) return;
        static const QRegularExpression contentLengthRe(QStringLiteral("Content-Length\\s*:\\s*(\\d+)"),
                                                        QRegularExpression::CaseInsensitiveOption);
        const auto match = contentLengthRe.match(QString::fromLatin1(buffer.left(headerEnd)));
        const qsizetype expectedBody = match.hasMatch() ? match.captured(1).toLongLong() : 0;
        if (buffer.size() - headerEnd - 4 < expectedBody) return;

        const QByteArray request = buffer;
        m_buffers.remove(socket);
        m_requests.append(request);
        const Response result = m_handler ? m_handler(request) : Response{};
        QTimer::singleShot(result.delayMs, socket, [socket, result] {
            if (!socket->isOpen()) return;
            if (result.closeWithoutResponse) {
                socket->abort();
                return;
            }
            const QByteArray statusText = result.status == 200 ? "OK"
                : result.status == 401 ? "Unauthorized"
                : result.status == 403 ? "Forbidden"
                : result.status == 429 ? "Too Many Requests" : "Error";
            QByteArray response = "HTTP/1.1 " + QByteArray::number(result.status) + " "
                + statusText + "\r\nContent-Type: application/json\r\nContent-Length: "
                + QByteArray::number(result.body.size())
                + "\r\nConnection: close\r\n\r\n" + result.body;
            socket->write(response);
            socket->flush();
            socket->disconnectFromHost();
        });
    }

    QTcpServer m_server;
    Handler m_handler;
    QHash<QTcpSocket *, QByteArray> m_buffers;
    QList<QByteArray> m_requests;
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
        GarminConnectAuth mockAuth;
        mockAuth.restoreTokens(QJsonObject{
            {QStringLiteral("oauth2_token"),
             QJsonObject{{QStringLiteral("access_token"), QStringLiteral("mock-access-token")},
                         {QStringLiteral("expires_at"), QDateTime::currentSecsSinceEpoch() + 3600}}}
        });
        GarminConnectClient mockClient(mockAuth);
        GarminConnectUploader uploader(mockClient, mockServer.baseUrl());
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
        uploader.uploadFit(4242, fit, false,
                           QStringLiteral("garmin.com"), act.startedAtSec);
        uploadLoop.exec();
        CHECK(uploadFinished, "mock Garmin upload completes before timeout");
        CHECK(uploadSucceeded && uploadedRemoteId == QStringLiteral("12345"), uploadMessage);
        CHECK(mockServer.request().contains("POST /upload-service/upload/.fit HTTP/1.1"),
              "uploader sends multipart POST to Garmin import endpoint");
        CHECK(mockServer.request().contains("Bearer mock-access-token"),
              "uploader sends bearer authorization header");
        CHECK(mockServer.request().contains(fit), "multipart body contains the exact FIT payload");

        // Concurrent 401 responses share one OAuth1-based refresh and retry with
        // the refreshed token without blocking the caller's event loop.
        {
            int consumerRequests = 0;
            int exchangeRequests = 0;
            int protectedRequests = 0;
            ScriptedGarminServer server([&](const QByteArray &request) {
                if (request.startsWith("GET /consumer ")) {
                    ++consumerRequests;
                    return ScriptedGarminServer::Response{
                        200, R"({"consumer_key":"consumer-test","consumer_secret":"secret-test"})", 10};
                }
                if (request.startsWith("POST /oauth-service/oauth/exchange/user/2.0 ")) {
                    ++exchangeRequests;
                    return ScriptedGarminServer::Response{
                        200, R"({"access_token":"new-access-token","expires_in":3600})", 100};
                }
                if (request.startsWith("GET /protected ")) {
                    ++protectedRequests;
                    const bool oldToken = request.contains("Authorization: Bearer old-access-token");
                    return ScriptedGarminServer::Response{
                        oldToken ? 401 : 200, oldToken ? QByteArray() : QByteArrayLiteral(R"({"ok":true})"), 30};
                }
                return ScriptedGarminServer::Response{404, QByteArray(), 0};
            });
            CHECK(server.listen(), "scripted Garmin auth server starts");
            GarminConnectAuth::Endpoints endpoints{
                server.baseUrl().resolved(QUrl(QStringLiteral("/consumer"))), server.baseUrl()};
            GarminConnectAuth auth(endpoints);
            auth.restoreTokens(QJsonObject{
                {QStringLiteral("oauth1_token"),
                 QJsonObject{{QStringLiteral("oauth_token"), QStringLiteral("oauth1-test")},
                             {QStringLiteral("oauth_token_secret"), QStringLiteral("oauth1-secret")}}},
                {QStringLiteral("oauth2_token"),
                 QJsonObject{{QStringLiteral("access_token"), QStringLiteral("old-access-token")},
                             {QStringLiteral("expires_at"), QDateTime::currentSecsSinceEpoch() + 3600}}}
            });
            int persistedRefreshes = 0;
            auth.setCredentialPersister([&](const QJsonObject &, QString *) {
                ++persistedRefreshes;
                return true;
            });
            GarminConnectClient client(auth);
            QNetworkRequest request(server.baseUrl().resolved(QUrl(QStringLiteral("/protected"))));
            QEventLoop loop;
            int completed = 0;
            bool allSucceeded = true;
            for (int i = 0; i < 3; ++i) {
                client.send(request, "GET", {}, [&](const GarminConnectClient::Response &response) {
                    allSucceeded = allSucceeded && response.status == 200
                        && response.networkError == QNetworkReply::NoError;
                    if (++completed == 3) loop.quit();
                });
            }
            QTimer::singleShot(5000, &loop, &QEventLoop::quit);
            loop.exec();
            CHECK(completed == 3 && allSucceeded, "all requests resume successfully after 401 refresh");
            CHECK(consumerRequests == 1 && exchangeRequests == 1,
                  "concurrent 401 requests perform exactly one OAuth2 refresh");
            CHECK(protectedRequests == 6, "each concurrent GET is retried once with the new token");
            CHECK(persistedRefreshes == 1 && auth.accessToken() == QStringLiteral("new-access-token"),
                  "refreshed credentials persist before requests resume");
        }

        // A token within the safety window is refreshed before it is sent.
        {
            int oldTokenRequests = 0;
            int protectedRequests = 0;
            ScriptedGarminServer server([&](const QByteArray &request) {
                if (request.startsWith("GET /consumer ")) {
                    return ScriptedGarminServer::Response{
                        200, R"({"consumer_key":"consumer-test","consumer_secret":"secret-test"})", 0};
                }
                if (request.startsWith("POST /oauth-service/oauth/exchange/user/2.0 ")) {
                    return ScriptedGarminServer::Response{
                        200, R"({"access_token":"proactive-token","expires_in":3600})", 0};
                }
                if (request.startsWith("GET /protected ")) {
                    ++protectedRequests;
                    if (request.contains("Authorization: Bearer old-access-token")) ++oldTokenRequests;
                    return ScriptedGarminServer::Response{200, R"({"ok":true})", 0};
                }
                return ScriptedGarminServer::Response{404, QByteArray(), 0};
            });
            CHECK(server.listen(), "proactive-refresh mock server starts");
            GarminConnectAuth auth({server.baseUrl().resolved(QUrl(QStringLiteral("/consumer"))),
                                    server.baseUrl()});
            auth.restoreTokens(QJsonObject{
                {QStringLiteral("oauth1_token"),
                 QJsonObject{{QStringLiteral("oauth_token"), QStringLiteral("oauth1-test")},
                             {QStringLiteral("oauth_token_secret"), QStringLiteral("oauth1-secret")}}},
                {QStringLiteral("oauth2_token"),
                 QJsonObject{{QStringLiteral("access_token"), QStringLiteral("old-access-token")},
                             {QStringLiteral("expires_at"), QDateTime::currentSecsSinceEpoch() + 30}}}
            });
            GarminConnectClient client(auth);
            QEventLoop loop;
            bool succeeded = false;
            client.send(QNetworkRequest(server.baseUrl().resolved(QUrl(QStringLiteral("/protected")))),
                        "GET", {}, [&](const GarminConnectClient::Response &response) {
                succeeded = response.status == 200;
                loop.quit();
            });
            QTimer::singleShot(5000, &loop, &QEventLoop::quit);
            loop.exec();
            CHECK(succeeded && protectedRequests == 1 && oldTokenRequests == 0,
                  "near-expiry access token is renewed before the protected request");
        }

        // Invalid refresh responses do not replace the previously usable token.
        {
            ScriptedGarminServer server([](const QByteArray &request) {
                if (request.startsWith("GET /consumer ")) {
                    return ScriptedGarminServer::Response{
                        200, R"({"consumer_key":"consumer-test","consumer_secret":"secret-test"})", 0};
                }
                if (request.startsWith("POST /oauth-service/oauth/exchange/user/2.0 ")) {
                    return ScriptedGarminServer::Response{200, R"({"access_token":"incomplete"})", 0};
                }
                return ScriptedGarminServer::Response{404, QByteArray(), 0};
            });
            CHECK(server.listen(), "invalid-refresh mock server starts");
            GarminConnectAuth auth({server.baseUrl().resolved(QUrl(QStringLiteral("/consumer"))),
                                    server.baseUrl()});
            auth.restoreTokens(QJsonObject{
                {QStringLiteral("oauth1_token"),
                 QJsonObject{{QStringLiteral("oauth_token"), QStringLiteral("oauth1-test")},
                             {QStringLiteral("oauth_token_secret"), QStringLiteral("oauth1-secret")}}},
                {QStringLiteral("oauth2_token"),
                 QJsonObject{{QStringLiteral("access_token"), QStringLiteral("preserved-token")},
                             {QStringLiteral("expires_at"), QDateTime::currentSecsSinceEpoch() + 3600}}}
            });
            bool completed = false;
            bool succeeded = true;
            GarminConnectAuth::RefreshFailure failure = GarminConnectAuth::RefreshFailure::None;
            QObject::connect(&auth, &GarminConnectAuth::refreshCompleted, &app,
                             [&](bool ok, GarminConnectAuth::RefreshFailure reason, const QString &) {
                completed = true;
                succeeded = ok;
                failure = reason;
            });
            auth.refresh();
            QEventLoop loop;
            QObject::connect(&auth, &GarminConnectAuth::refreshCompleted, &loop,
                             [&loop] { loop.quit(); });
            QTimer::singleShot(5000, &loop, &QEventLoop::quit);
            loop.exec();
            CHECK(completed && !succeeded
                      && failure == GarminConnectAuth::RefreshFailure::InvalidResponse,
                  "missing token expiration is classified as an invalid response");
            CHECK(auth.accessToken() == QStringLiteral("preserved-token"),
                  "invalid refresh response preserves the previous access token");
        }

        // A confirmed OAuth1 rejection releases every queued request and asks
        // for interactive authentication without discarding the old bundle.
        {
            int exchangeRequests = 0;
            int protectedRequests = 0;
            ScriptedGarminServer server([&](const QByteArray &request) {
                if (request.startsWith("GET /consumer ")) {
                    return ScriptedGarminServer::Response{
                        200, R"({"consumer_key":"consumer-test","consumer_secret":"secret-test"})", 0};
                }
                if (request.startsWith("POST /oauth-service/oauth/exchange/user/2.0 ")) {
                    ++exchangeRequests;
                    return ScriptedGarminServer::Response{401, QByteArray(), 50};
                }
                if (request.startsWith("GET /protected ")) {
                    ++protectedRequests;
                    return ScriptedGarminServer::Response{401, QByteArray(), 0};
                }
                return ScriptedGarminServer::Response{404, QByteArray(), 0};
            });
            CHECK(server.listen(), "rejected-credentials mock server starts");
            GarminConnectAuth auth({server.baseUrl().resolved(QUrl(QStringLiteral("/consumer"))),
                                    server.baseUrl()});
            auth.restoreTokens(QJsonObject{
                {QStringLiteral("oauth1_token"),
                 QJsonObject{{QStringLiteral("oauth_token"), QStringLiteral("rejected-oauth1")},
                             {QStringLiteral("oauth_token_secret"), QStringLiteral("rejected-secret")}}},
                {QStringLiteral("oauth2_token"),
                 QJsonObject{{QStringLiteral("access_token"), QStringLiteral("preserved-access")},
                             {QStringLiteral("expires_at"), QDateTime::currentSecsSinceEpoch() + 3600}}}
            });
            GarminConnectClient client(auth);
            int authenticationRequiredCount = 0;
            QObject::connect(&client, &GarminConnectClient::authenticationRequired, &app,
                             [&] { ++authenticationRequiredCount; });
            int completed = 0;
            bool allFailedAsUnauthorized = true;
            QEventLoop loop;
            const QNetworkRequest request(server.baseUrl().resolved(QUrl(QStringLiteral("/protected"))));
            for (int i = 0; i < 2; ++i) {
                client.send(request, "GET", {}, [&](const GarminConnectClient::Response &response) {
                    allFailedAsUnauthorized = allFailedAsUnauthorized
                        && response.networkError == QNetworkReply::AuthenticationRequiredError;
                    if (++completed == 2) loop.quit();
                });
            }
            QTimer::singleShot(5000, &loop, &QEventLoop::quit);
            loop.exec();
            CHECK(completed == 2 && allFailedAsUnauthorized,
                  "all waiting requests receive the same rejected-credentials result");
            CHECK(exchangeRequests == 1 && protectedRequests == 2,
                  "rejected OAuth1 credentials do not trigger duplicate refresh or request retries");
            CHECK(authenticationRequiredCount == 1
                      && auth.accessToken() == QStringLiteral("preserved-access"),
                  "only confirmed OAuth1 rejection requires reauthentication and preserves old credentials");
        }

        // A second 401 after refresh is returned once and never retried again.
        {
            int exchangeRequests = 0;
            int protectedRequests = 0;
            ScriptedGarminServer server([&](const QByteArray &request) {
                if (request.startsWith("GET /consumer ")) {
                    return ScriptedGarminServer::Response{
                        200, R"({"consumer_key":"consumer-test","consumer_secret":"secret-test"})", 0};
                }
                if (request.startsWith("POST /oauth-service/oauth/exchange/user/2.0 ")) {
                    ++exchangeRequests;
                    return ScriptedGarminServer::Response{
                        200, R"({"access_token":"refreshed-once","expires_in":3600})", 0};
                }
                if (request.startsWith("GET /protected ")) {
                    ++protectedRequests;
                    return ScriptedGarminServer::Response{401, QByteArray(), 0};
                }
                return ScriptedGarminServer::Response{404, QByteArray(), 0};
            });
            CHECK(server.listen(), "retry-limit mock server starts");
            GarminConnectAuth auth({server.baseUrl().resolved(QUrl(QStringLiteral("/consumer"))),
                                    server.baseUrl()});
            auth.restoreTokens(QJsonObject{
                {QStringLiteral("oauth1_token"),
                 QJsonObject{{QStringLiteral("oauth_token"), QStringLiteral("oauth1-test")},
                             {QStringLiteral("oauth_token_secret"), QStringLiteral("oauth1-secret")}}},
                {QStringLiteral("oauth2_token"),
                 QJsonObject{{QStringLiteral("access_token"), QStringLiteral("initial-token")},
                             {QStringLiteral("expires_at"), QDateTime::currentSecsSinceEpoch() + 3600}}}
            });
            GarminConnectClient client(auth);
            bool completed = false;
            int finalStatus = 0;
            QEventLoop loop;
            client.send(QNetworkRequest(server.baseUrl().resolved(QUrl(QStringLiteral("/protected")))),
                        "GET", {}, [&](const GarminConnectClient::Response &response) {
                completed = true;
                finalStatus = response.status;
                loop.quit();
            });
            QTimer::singleShot(5000, &loop, &QEventLoop::quit);
            loop.exec();
            CHECK(completed && finalStatus == 401, "second unauthorized response reaches the caller");
            CHECK(exchangeRequests == 1 && protectedRequests == 2,
                  "unauthorized retry occurs once without a refresh loop");
        }

        // An upload whose connection closes without a response is reconciled
        // against recent Garmin activities and is never automatically repeated.
        {
            const qint64 startedAt = QDateTime::currentSecsSinceEpoch() - 10;
            const QString garminTimestamp = QDateTime::fromSecsSinceEpoch(startedAt, QTimeZone::utc())
                                                .toString(QStringLiteral("yyyy-MM-dd hh:mm:ss"));
            ScriptedGarminServer server([&](const QByteArray &request) {
                if (request.startsWith("POST /upload-service/upload/.fit ")) {
                    return ScriptedGarminServer::Response{0, QByteArray(), 0, true};
                }
                if (request.startsWith("GET /activitylist-service/activities/search/activities?")) {
                    return ScriptedGarminServer::Response{
                        200,
                        QByteArrayLiteral("[{\"activityId\":98765,\"startTimeGMT\":\"")
                            + garminTimestamp.toUtf8() + QByteArrayLiteral("\"}]"),
                        0};
                }
                return ScriptedGarminServer::Response{404, QByteArray(), 0};
            });
            CHECK(server.listen(), "ambiguous-upload mock server starts");
            GarminConnectAuth auth;
            auth.restoreTokens(QJsonObject{
                {QStringLiteral("oauth2_token"),
                 QJsonObject{{QStringLiteral("access_token"), QStringLiteral("upload-token")},
                             {QStringLiteral("expires_at"), QDateTime::currentSecsSinceEpoch() + 3600}}}
            });
            GarminConnectClient client(auth);
            GarminConnectUploader uploader(client, server.baseUrl());
            bool completed = false;
            bool succeeded = false;
            QString remoteId;
            QEventLoop loop;
            QObject::connect(&uploader, &GarminConnectUploader::uploadFinished, &loop,
                             [&](qint64, bool success, bool, const QString &id, const QString &) {
                completed = true;
                succeeded = success;
                remoteId = id;
                loop.quit();
            });
            QTimer::singleShot(8000, &loop, &QEventLoop::quit);
            uploader.uploadFit(4243, fit, false, QStringLiteral("garmin.com"), startedAt);
            loop.exec();
            CHECK(completed && succeeded && remoteId == QStringLiteral("98765"),
                  "ambiguous upload is reconciled from Garmin recent activities");
            int uploadPosts = 0;
            for (const QByteArray &request : server.requests()) {
                if (request.startsWith("POST /upload-service/upload/.fit ")) ++uploadPosts;
            }
            CHECK(uploadPosts == 1, "ambiguous upload is never automatically duplicated");
        }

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
        QString credentialDbPath;
        const QJsonObject credentialBundle{
            {QStringLiteral("oauth1_token"), QJsonObject{
                 {QStringLiteral("oauth_token"), QStringLiteral("oauth1-token-test")},
                 {QStringLiteral("oauth_token_secret"), QStringLiteral("oauth1-secret-test")}}},
            {QStringLiteral("oauth2_token"), QJsonObject{
                 {QStringLiteral("access_token"), QStringLiteral("oauth2-access-test")},
                 {QStringLiteral("expires_at"), QDateTime::currentSecsSinceEpoch() + 3600}}},
            {QStringLiteral("domain"), QStringLiteral("garmin.com")}
        };
        {
            WorkoutRepository repo;
            CHECK(repo.isOpen(), repo.errorString());
            credentialDbPath = repo.databasePath();
            GarminCredentialStore store(repo);
            QString err;
            CHECK(store.save(credentialBundle, &err), err);
            QJsonObject loaded;
            CHECK(store.load(&loaded, &err), err);
            CHECK(loaded == credentialBundle, "AES-GCM credential record round-trips");

            QByteArray encryptedBefore;
            QByteArray salt;
            int encryptionVersion = 0;
            bool found = false;
            CHECK(repo.loadGarminCredentialRecord(
                      &encryptedBefore, &salt, &encryptionVersion, &found, &err),
                  err);
            CHECK(found && salt.size() == 32 && encryptionVersion == 1, "credential record stores KDF salt and version");
            CHECK(!encryptedBefore.contains("oauth2-access-test"), "SQLite credential payload contains ciphertext only");
            CHECK(!store.save(QJsonObject{
                                 {QStringLiteral("oauth2_token"), QJsonObject{}}}, &err),
                  "invalid replacement credentials rejected");
            CHECK(store.load(&loaded, &err) && loaded == credentialBundle,
                  "invalid replacement preserves previous credentials");

            CHECK(store.remove(&err), err);
            CHECK(repo.saveGarminSecrets(credentialBundle, &err), err);
            CHECK(store.load(&loaded, &err) && loaded == credentialBundle, "legacy encrypted credentials migrate");
            QJsonObject legacy;
            CHECK(repo.loadGarminSecrets(&legacy, &err) && legacy.isEmpty(),
                  "legacy credential row removed only after verified migration");

            const QString inspectionConnection = QStringLiteral("garmin-credential-inspection");
            QSqlDatabase inspection = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), inspectionConnection);
            inspection.setDatabaseName(credentialDbPath);
            CHECK(inspection.open(), "credential database can be inspected");
            {
                QSqlQuery query(inspection);
                CHECK(query.exec(QStringLiteral("SELECT encrypted_data FROM garmin_credentials WHERE id=1"))
                          && query.next(),
                      "encrypted credential row exists in SQLite");
                const QByteArray stored = query.value(0).toByteArray();
                CHECK(!stored.contains("oauth1-token-test") && !stored.contains("oauth2-access-test"),
                      "neither OAuth token appears in stored credential bytes");
            }
            inspection.close();
            inspection = QSqlDatabase();
            QSqlDatabase::removeDatabase(inspectionConnection);

            CHECK(store.remove(&err), err);
            CHECK(!store.exists(&err), err);
        }
        {
            WorkoutRepository repo;
            GarminCredentialStore store(repo);
            QString err;
            CHECK(store.save(credentialBundle, &err), err);
        }
        {
            WorkoutRepository repo;
            GarminCredentialStore store(repo);
            QString err;
            QJsonObject loaded;
            CHECK(store.load(&loaded, &err) && loaded == credentialBundle,
                  "credentials recover after repository reopen");
            CHECK(store.remove(&err), err);
        }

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
