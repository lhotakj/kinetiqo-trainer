#include "../src/fitexporter.h"
#include "../src/garminconnectuploader.h"
#include "../src/secretstore.h"
#include "../src/stravaconnectauth.h"
#include "../src/stravaconnectuploader.h"
#include "../src/stravasyncservice.h"
#include "../src/workoutrepository.h"
#include <QCoreApplication>
#include <QDateTime>
#include <QDebug>
#include <QFile>
#include <QJsonObject>
#include <QStandardPaths>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QSqlError>
#include <QUrlQuery>
#include <QHostAddress>
#include <QTcpServer>
#include <QTcpSocket>
#include <QEventLoop>
#include <QTimer>
#include <functional>
#include <cstdio>
#include <utility>


namespace {
void testMessageHandler(QtMsgType, const QMessageLogContext &, const QString &message)
{
    const QByteArray line = message.toLocal8Bit();
    std::fwrite(line.constData(), 1, static_cast<size_t>(line.size()), stderr);
    std::fwrite("\n", 1, 1, stderr);
    std::fflush(stderr);
}

struct MockHttpResponse {
    int status = 200;
    QByteArray body;
    QByteArray headers;
};

class MockStravaServer final : public QObject {
public:
    explicit MockStravaServer(QList<MockHttpResponse> responses, QObject *parent = nullptr)
        : QObject(parent), m_responses(std::move(responses))
    {
        QObject::connect(&m_server, &QTcpServer::newConnection, this, [this] {
            while (QTcpSocket *socket = m_server.nextPendingConnection()) {
                QObject::connect(socket, &QTcpSocket::readyRead, this, [this, socket] {
                    if (socket->property("handled").toBool()) return;
                    QByteArray data = socket->property("request").toByteArray();
                    data += socket->readAll();
                    const qsizetype headerEnd = data.indexOf("\r\n\r\n");
                    if (headerEnd < 0) {
                        socket->setProperty("request", data);
                        return;
                    }
                    int contentLength = 0;
                    const QByteArray headers = data.left(headerEnd);
                    for (const QByteArray &line : headers.split('\n')) {
                        if (line.toLower().startsWith("content-length:")) {
                            contentLength = line.mid(line.indexOf(':') + 1).trimmed().toInt();
                        }
                    }
                    const qsizetype total = headerEnd + 4 + contentLength;
                    if (data.size() < total) {
                        socket->setProperty("request", data);
                        return;
                    }
                    socket->setProperty("handled", true);
                    const QByteArray request = data.left(total);
                    requests.append(request);
                    if (onRequest) onRequest(request);
                    if (m_responses.isEmpty()) return;
                    const MockHttpResponse response = m_responses.takeFirst();
                    const QByteArray reason = response.status >= 200 && response.status < 300
                        ? QByteArrayLiteral("OK") : QByteArrayLiteral("Error");
                    QByteArray responseHeaders = QByteArrayLiteral("HTTP/1.1 ")
                        + QByteArray::number(response.status) + QByteArrayLiteral(" ") + reason
                        + QByteArrayLiteral("\r\nContent-Type: application/json\r\nContent-Length: ")
                        + QByteArray::number(response.body.size()) + QByteArrayLiteral("\r\n");
                    responseHeaders += response.headers;
                    responseHeaders += QByteArrayLiteral("Connection: close\r\n\r\n");
                    socket->write(responseHeaders + response.body);
                    socket->flush();
                    socket->disconnectFromHost();
                });
                QObject::connect(socket, &QTcpSocket::disconnected, socket, &QTcpSocket::deleteLater);
            }
        });
    }

    bool listen() { return m_server.listen(QHostAddress::LocalHost, 0); }
    QUrl apiBaseUrl() const
    {
        return QUrl(QStringLiteral("http://127.0.0.1:%1/api/v3").arg(m_server.serverPort()));
    }

    QList<QByteArray> requests;
    std::function<void(const QByteArray &)> onRequest;

private:
    QTcpServer m_server;
    QList<MockHttpResponse> m_responses;
};
} // namespace

#define CHECK(cond, msg)                                                                           \
    do {                                                                                           \
        if (!(cond)) {                                                                             \
            qCritical() << "FAIL:" << (msg);                                                       \
            return 1;                                                                              \
        }                                                                                          \
    } while (false)

int main(int argc, char **argv)
{
    qInstallMessageHandler(testMessageHandler);
    QStandardPaths::setTestModeEnabled(true);
    QCoreApplication app(argc, argv);
    app.setOrganizationName(QStringLiteral("KinetiqoTest"));
    app.setApplicationName(QStringLiteral("StravaIntegrationTest"));

    // 1. SecretStore isolation & round-trip for Strava
    {
        QString err;
        const QByteArray stravaAad("kinetiqo-trainer:strava:account:primary:v1");
        const QByteArray garminAad("kinetiqo-trainer:garmin:account:primary:v1");
        const QByteArray payload(R"({"client_id":"12345","client_secret":"sec","refresh_token":"ref"})");
        const QByteArray enc = SecretStore::encrypt(payload, stravaAad, QByteArrayLiteral("STR1"), &err);
        CHECK(!enc.isEmpty(), err);
        CHECK(SecretStore::decrypt(enc, stravaAad, QByteArrayLiteral("STR1"), &err) == payload, err);
        CHECK(SecretStore::decrypt(enc, garminAad, QByteArrayLiteral("STR1"), &err).isEmpty(),
              "Strava ciphertext rejected with Garmin AAD");
        CHECK(SecretStore::decrypt(enc, stravaAad, QByteArrayLiteral("GCT1"), &err).isEmpty(),
              "Strava ciphertext rejected with Garmin format tag");
    }

    // 2. StravaConnectAuth OAuth URL, rate-limit parser, error extraction & token lifecycle
    {
        const QUrl authUrl = StravaConnectAuth::buildAuthorizeUrl(
            QStringLiteral("4242"), QStringLiteral("http://localhost:51234/callback"), QStringLiteral("st-xyz"));
        const QUrlQuery q(authUrl);
        CHECK(authUrl.host() == QStringLiteral("www.strava.com"), "authorize host");
        CHECK(q.queryItemValue(QStringLiteral("client_id")) == QStringLiteral("4242"), "authorize client_id");
        CHECK(q.queryItemValue(QStringLiteral("response_type")) == QStringLiteral("code"), "authorize response_type");
        CHECK(q.queryItemValue(QStringLiteral("approval_prompt")) == QStringLiteral("force"), "authorize approval_prompt");
        CHECK(q.queryItemValue(QStringLiteral("scope")).contains(QStringLiteral("activity:write")), "authorize scope includes activity:write");
        CHECK(q.queryItemValue(QStringLiteral("redirect_uri")) == QStringLiteral("http://localhost:51234/callback"), "authorize redirect_uri");
        CHECK(q.queryItemValue(QStringLiteral("state")) == QStringLiteral("st-xyz"), "authorize state");
        CHECK(q.queryItemValue(QStringLiteral("scope")) == QStringLiteral("read,activity:read_all,activity:write"),
              "authorize requests least-privilege upload and verification scopes");
        CHECK(StravaConnectAuth::hasUploadScope(QStringLiteral("read,activity:write,activity:read_all")),
              "activity:write scope recognized");
        CHECK(StravaConnectAuth::hasUploadScope(QStringLiteral("activity:read_all activity:write read")),
              "space-delimited activity:write scope recognized");
        CHECK(StravaConnectAuth::hasUploadScope(QStringLiteral("read+activity:write+activity:read_all")),
              "plus-delimited activity:write scope recognized");
        CHECK(!StravaConnectAuth::hasUploadScope(QStringLiteral("read,activity:read_all")),
              "missing activity:write scope rejected");
        CHECK(!StravaConnectAuth::hasUploadScope(QStringLiteral("read activity:read_all")),
              "space-delimited missing activity:write scope rejected");
        CHECK(!StravaConnectAuth::hasUploadScope(QString()),
              "unknown scope rejected safely");

        bool requestComplete = false;
        QUrl callbackUrl;
        const QByteArray callbackPrefix = QByteArrayLiteral("GET /callback?code=abc");
        CHECK(!StravaConnectAuth::parseLoopbackRequest(callbackPrefix, &callbackUrl, &requestComplete)
                  && !requestComplete,
              "fragmented OAuth callback waits for the remaining HTTP headers");
        const QByteArray completeCallback = callbackPrefix
            + QByteArrayLiteral("&scope=read%2Cactivity%3Aread_all%2Cactivity%3Awrite HTTP/1.1\r\nHost: localhost\r\n\r\n");
        CHECK(StravaConnectAuth::parseLoopbackRequest(completeCallback, &callbackUrl, &requestComplete)
                  && requestComplete && callbackUrl.path() == QStringLiteral("/callback")
                  && QUrlQuery(callbackUrl).queryItemValue(QStringLiteral("code"), QUrl::FullyDecoded) == QStringLiteral("abc")
                  && StravaConnectAuth::hasUploadScope(
                      QUrlQuery(callbackUrl).queryItemValue(QStringLiteral("scope"), QUrl::FullyDecoded)),
              "fragmented OAuth callback parses and decodes percent-encoded scopes");
        CHECK(!StravaConnectAuth::parseLoopbackRequest(
                  QByteArrayLiteral("POST /callback HTTP/1.1\r\n\r\n"), &callbackUrl, &requestComplete)
                  && requestComplete,
              "non-GET OAuth callback requests are rejected");

        QPair<int, int> rl;
        CHECK(StravaConnectAuth::parseRateLimitHeader(QStringLiteral(" 100 , 1000 "), &rl)
                  && rl.first == 100 && rl.second == 1000,
              "parseRateLimitHeader trims spaces");
        CHECK(StravaConnectAuth::checkRateLimitWarning(QStringLiteral("100,1000"), QStringLiteral("50,500")).isEmpty(),
              "no warning under 90%");
        CHECK(!StravaConnectAuth::checkRateLimitWarning(QStringLiteral("100,1000"), QStringLiteral("92,500")).isEmpty(),
              "warning emitted at >=90% 15m usage");

        const QByteArray stravaErr = R"({"message":"Authorization Error","errors":[{"resource":"Application","field":"refresh_token","code":"invalid"}]})";
        CHECK(StravaConnectAuth::extractStravaErrorMessage(stravaErr, 400, {}).contains(QStringLiteral("refresh_token: invalid")),
              "Strava error details formatted");

        StravaConnectAuth auth;
        const qint64 validExp = QDateTime::currentSecsSinceEpoch() + 3600;
        auth.restoreTokens(QJsonObject{
            {QStringLiteral("client_id"), QStringLiteral("4242")},
            {QStringLiteral("client_secret"), QStringLiteral("sec")},
            {QStringLiteral("refresh_token"), QStringLiteral("ref1")},
            {QStringLiteral("access_token"), QStringLiteral("acc1")},
            {QStringLiteral("expires_at"), validExp},
            {QStringLiteral("display_name"), QStringLiteral("Ada Lovelace")},
            {QStringLiteral("athlete_id"), QStringLiteral("999")}
        });
        CHECK(auth.isAuthenticated(), "unexpired access token authenticated");
        CHECK(auth.hasRefreshCredentials(), "has refresh credentials");
        CHECK(auth.displayName() == QStringLiteral("Ada Lovelace"), "display name restored");
        CHECK(auth.athleteId() == QStringLiteral("999"), "athlete id restored");

        // Within 120s refresh skew window => considered expired so refresh triggers proactively
        auth.restoreTokens(QJsonObject{
            {QStringLiteral("client_id"), QStringLiteral("4242")},
            {QStringLiteral("client_secret"), QStringLiteral("sec")},
            {QStringLiteral("refresh_token"), QStringLiteral("ref1")},
            {QStringLiteral("access_token"), QStringLiteral("acc1")},
            {QStringLiteral("expires_at"), QDateTime::currentSecsSinceEpoch() + 60}
        });
        CHECK(!auth.isAuthenticated(), "token within 120s skew window triggers refresh");

        auth.clearSession();
        CHECK(!auth.hasAnyToken() && !auth.hasRefreshCredentials(), "clearSession resets state");
    }

    // 3. StravaConnectUploader response parsing
    {
        QString uploadId, actId, upErr, status;
        const QByteArray processing = R"({"id":98765,"id_str":"98765","status":"Your activity is still being processed.","error":null,"activity_id":null})";
        CHECK(StravaConnectUploader::parseUploadResponse(processing, &uploadId, &actId, &upErr, &status), "processing parsed");
        CHECK(uploadId == QStringLiteral("98765") && actId.isEmpty() && upErr.isEmpty(), "processing fields");

        const QByteArray ready = R"({"id":98765,"id_str":"98765","status":"Your activity is ready.","error":null,"activity_id":555666})";
        CHECK(StravaConnectUploader::parseUploadResponse(ready, &uploadId, &actId, &upErr, &status), "ready parsed");
        CHECK(actId == QStringLiteral("555666"), "activity_id extracted");

        CHECK(StravaConnectUploader::isDuplicateError(QStringLiteral("activity.fit duplicate of activity 123")),
              "duplicate error detected");
        CHECK(!StravaConnectUploader::parseUploadResponse(QByteArrayLiteral("not-json"),
                                                            &uploadId, &actId, &upErr, &status),
              "malformed upload response rejected");
    }

    // 3b. FIT export sanity: the same canonical FIT payload is shared by
    // both providers, and Strava must never upload an empty/invalid recording.
    {
        RecordedActivity activity;
        activity.workoutName = QStringLiteral("Kinetiqo FIT regression");
        activity.startedAtSec = 1700003000;
        activity.endedAtSec = 1700003060;
        activity.durationSeconds = 60;
        activity.elapsedSeconds = 60;
        activity.avgPowerWatts = 210;
        activity.maxPowerWatts = 340;
        activity.avgHeartRate = 145;
        activity.avgCadence = 88;
        activity.distanceMeters = 520;
        for (int i = 0; i < 3; ++i) {
            ActivitySample sample;
            sample.timestampSec = activity.startedAtSec + i;
            sample.elapsedSec = i;
            sample.powerWatts = 200 + i * 10;
            sample.cadenceRpm = 88;
            sample.heartRateBpm = 145;
            sample.speedKmh = 31.2;
            sample.distanceMeters = i * 8.6;
            sample.hasPower = true;
            sample.hasCadence = true;
            sample.hasHeartRate = true;
            activity.samples.append(sample);
        }
        QString fitError;
        const QByteArray fit = FitExporter::encodeActivity(activity, &fitError);
        CHECK(!fit.isEmpty(), fitError);
        CHECK(GarminConnectUploader::looksLikeFitFile(fit),
              "Strava FIT export passes FIT header, length and CRC validation");

        RecordedActivity empty;
        CHECK(FitExporter::encodeActivity(empty, &fitError).isEmpty(),
              "empty activity is rejected before upload");
        CHECK(!fitError.isEmpty(), "empty activity returns a useful validation error");
    }

    // 3c. End-to-end Strava uploader HTTP tests against a local mock server.
    {
        const QByteArray fakeFit = [] {
            RecordedActivity activity;
            activity.workoutName = QStringLiteral("Mock upload");
            activity.startedAtSec = 1700003000;
            activity.endedAtSec = 1700003060;
            for (int i = 0; i < 3; ++i) {
                ActivitySample sample;
                sample.timestampSec = activity.startedAtSec + i;
                sample.elapsedSec = i;
                sample.powerWatts = 200;
                sample.cadenceRpm = 88;
                sample.heartRateBpm = 145;
                sample.hasPower = sample.hasCadence = sample.hasHeartRate = true;
                activity.samples.append(sample);
            }
            return FitExporter::encodeActivity(activity);
        }();
        CHECK(GarminConnectUploader::looksLikeFitFile(fakeFit), "mock upload fixture is a valid FIT file");

        // POST multipart -> asynchronous processing -> activity lookup -> privacy verification.
        {
            MockStravaServer server({
                {201, R"({"id":123,"status":"Your activity is still being processed."})", {}},
                {200, R"({"id":123,"status":"Your activity is ready.","activity_id":555})", {}},
                {200, R"({"id":555,"private":true})", {}}
            });
            CHECK(server.listen(), "mock Strava server listens");
            StravaConnectUploader uploader(server.apiBaseUrl());
            QEventLoop loop;
            bool finished = false, success = false, duplicate = false;
            QString remoteId, message;
            QObject::connect(&uploader, &StravaConnectUploader::uploadFinished, &loop,
                [&](qint64, bool ok, bool dup, const QString &remote, const QString &msg) {
                    finished = true; success = ok; duplicate = dup; remoteId = remote; message = msg; loop.quit();
                });
            QTimer::singleShot(12000, &loop, &QEventLoop::quit);
            uploader.uploadFit(77, fakeFit, QStringLiteral("mock-access-token"), true,
                               QStringLiteral("Mock Ride"), 1700003000);
            loop.exec();
            CHECK(finished && success && !duplicate, "multipart upload and processing flow succeeds");
            CHECK(remoteId == QStringLiteral("555"), "remote activity ID captured");
            CHECK(message.contains(QStringLiteral("Private")), "private visibility verified");
            CHECK(server.requests.size() == 3, "upload, poll and privacy requests sent");
            CHECK(server.requests.at(0).startsWith("POST /api/v3/uploads "), "upload endpoint and method correct");
            CHECK(server.requests.at(0).contains("name=\"data_type\""), "multipart data_type field present");
            CHECK(server.requests.at(0).contains("name=\"visibility\"") && server.requests.at(0).contains("only_me"),
                  "private visibility requested in multipart body");
            CHECK(server.requests.at(0).contains("filename=\"kinetiqo-77.fit\""), "FIT attachment filename present");
            const qsizetype multipartHeaderEnd = server.requests.at(0).indexOf("\r\n\r\n");
            CHECK(multipartHeaderEnd > 0
                      && server.requests.at(0).left(multipartHeaderEnd).toLower().contains("authorization: bearer mock-access-token"),
                  "access token is sent only in the HTTP authorization header");
            CHECK(!server.requests.at(0).mid(multipartHeaderEnd + 4).contains("mock-access-token"),
                  "access token is not leaked into the multipart body");
            CHECK(server.requests.at(1).startsWith("GET /api/v3/uploads/123 "), "processing status polled");
            CHECK(server.requests.at(2).startsWith("GET /api/v3/activities/555 "), "activity privacy verified");
        }

        // Duplicate response is treated as an idempotent success.
        {
            MockStravaServer server({{409, R"({"message":"duplicate","error":"duplicate"})", {}}});
            CHECK(server.listen(), "duplicate mock server listens");
            StravaConnectUploader uploader(server.apiBaseUrl());
            QEventLoop loop;
            bool finished = false, success = false, duplicate = false;
            QObject::connect(&uploader, &StravaConnectUploader::uploadFinished, &loop,
                [&](qint64, bool ok, bool dup, const QString &, const QString &) {
                    finished = true; success = ok; duplicate = dup; loop.quit();
                });
            QTimer::singleShot(5000, &loop, &QEventLoop::quit);
            uploader.uploadFit(78, fakeFit, QStringLiteral("token"), false);
            loop.exec();
            CHECK(finished && success && duplicate, "duplicate upload is recognized as idempotent success");
            CHECK(server.requests.size() == 1, "duplicate does not start polling");
        }

        // A processing error is terminal and surfaced to the caller.
        {
            MockStravaServer server({
                {201, R"({"id":124,"status":"processing"})", {}},
                {200, R"({"id":124,"status":"failed","error":"Invalid FIT file"})", {}}
            });
            CHECK(server.listen(), "processing-error mock server listens");
            StravaConnectUploader uploader(server.apiBaseUrl());
            QEventLoop loop;
            bool finished = false, success = true;
            QString message;
            QObject::connect(&uploader, &StravaConnectUploader::uploadFinished, &loop,
                [&](qint64, bool ok, bool, const QString &, const QString &msg) {
                    finished = true; success = ok; message = msg; loop.quit();
                });
            QTimer::singleShot(8000, &loop, &QEventLoop::quit);
            uploader.uploadFit(79, fakeFit, QStringLiteral("token"), false);
            loop.exec();
            CHECK(finished && !success && message.contains(QStringLiteral("Invalid FIT")),
                  "processing error is returned as a failure");
            CHECK(server.requests.size() == 2, "processing error stops further polling");
        }

        // 429 includes the server's Retry-After guidance.
        {
            MockStravaServer server({{429, QByteArray(), "Retry-After: 30\r\n"}});
            CHECK(server.listen(), "rate-limit mock server listens");
            StravaConnectUploader uploader(server.apiBaseUrl());
            QEventLoop loop;
            bool finished = false, success = true;
            QString message;
            QObject::connect(&uploader, &StravaConnectUploader::uploadFinished, &loop,
                [&](qint64, bool ok, bool, const QString &, const QString &msg) {
                    finished = true; success = ok; message = msg; loop.quit();
                });
            QTimer::singleShot(5000, &loop, &QEventLoop::quit);
            uploader.uploadFit(80, fakeFit, QStringLiteral("token"), false);
            loop.exec();
            CHECK(finished && !success && message.contains(QStringLiteral("30")),
                  "429 response exposes Retry-After");
        }

        // 401 is classified as refreshable expiry; 403 is a permission failure
        // and must not be mistaken for an expired access token.
        {
            MockStravaServer server({{401, QByteArray(), {}}});
            CHECK(server.listen(), "401 mock server listens");
            StravaConnectUploader uploader(server.apiBaseUrl());
            QEventLoop loop;
            bool finished = false, success = true;
            QString message;
            QObject::connect(&uploader, &StravaConnectUploader::uploadFinished, &loop,
                [&](qint64, bool ok, bool, const QString &, const QString &msg) {
                    finished = true; success = ok; message = msg; loop.quit();
                });
            QTimer::singleShot(5000, &loop, &QEventLoop::quit);
            uploader.uploadFit(82, fakeFit, QStringLiteral("token"), false);
            loop.exec();
            CHECK(finished && !success && message.contains(QStringLiteral("HTTP 401")),
                  "401 is distinguished for a single token-refresh retry");
        }
        {
            MockStravaServer server({{403, QByteArray(), {}}});
            CHECK(server.listen(), "403 mock server listens");
            StravaConnectUploader uploader(server.apiBaseUrl());
            QEventLoop loop;
            bool finished = false, success = true;
            QString message;
            QObject::connect(&uploader, &StravaConnectUploader::uploadFinished, &loop,
                [&](qint64, bool ok, bool, const QString &, const QString &msg) {
                    finished = true; success = ok; message = msg; loop.quit();
                });
            QTimer::singleShot(5000, &loop, &QEventLoop::quit);
            uploader.uploadFit(83, fakeFit, QStringLiteral("token"), false);
            loop.exec();
            CHECK(finished && !success && message.contains(QStringLiteral("HTTP 403"))
                      && message.contains(QStringLiteral("activity:write")),
                  "403 is distinguished as a scope/permission failure");
        }

        // Disconnect/cancel invalidates outstanding callbacks and pending polls.
        {
            MockStravaServer server({});
            CHECK(server.listen(), "cancellation mock server listens");
            StravaConnectUploader uploader(server.apiBaseUrl());
            QEventLoop loop;
            bool uploadFinished = false;
            QObject::connect(&uploader, &StravaConnectUploader::uploadFinished, &loop,
                [&](qint64, bool, bool, const QString &, const QString &) { uploadFinished = true; });
            server.onRequest = [&](const QByteArray &) {
                uploader.cancelAll();
                QTimer::singleShot(300, &loop, &QEventLoop::quit);
            };
            QTimer::singleShot(5000, &loop, &QEventLoop::quit);
            uploader.uploadFit(81, fakeFit, QStringLiteral("token"), false);
            loop.exec();
            CHECK(!uploadFinished, "cancelled upload does not emit a stale completion");
        }
    }

    // 4. Repository preferences, encrypted secrets, upload states & StravaSyncService orchestration
    {
        QString dbPath;
        {
            WorkoutRepository repo;
            CHECK(repo.isOpen(), repo.errorString());
            dbPath = repo.databasePath();

            QString err;
            CHECK(repo.setStravaPreferences(true, false, 1700000456, &err), err);
            CHECK(repo.stravaAutoUpload(), "strava auto upload saved");
            CHECK(!repo.stravaUploadPrivate(), "strava private=false saved");
            CHECK(repo.stravaLegalAcceptedAt() == 1700000456, "strava legal timestamp saved");

            const QJsonObject secrets{
                {QStringLiteral("client_id"), QStringLiteral("111")},
                {QStringLiteral("client_secret"), QStringLiteral("s3cr3t")},
                {QStringLiteral("refresh_token"), QStringLiteral("rtok")},
                {QStringLiteral("access_token"), QStringLiteral("atok")},
                {QStringLiteral("expires_at"), QDateTime::currentSecsSinceEpoch() + 3600},
                {QStringLiteral("display_name"), QStringLiteral("Strava Rider")},
                {QStringLiteral("athlete_id"), QStringLiteral("777")},
                {QStringLiteral("scope"), QStringLiteral("read,activity:read_all,activity:write")}
            };
            CHECK(repo.saveStravaSecrets(secrets, &err), err);
            QJsonObject loaded;
            CHECK(repo.loadStravaSecrets(&loaded, &err), err);
            CHECK(loaded.value(QStringLiteral("refresh_token")).toString() == QStringLiteral("rtok"),
                  "encrypted Strava secrets round-trip");

            // Verify that a rotated refresh token is durable and that DB write
            // failures are surfaced rather than silently treated as success.
            QJsonObject rotatedSecrets = secrets;
            rotatedSecrets.insert(QStringLiteral("refresh_token"), QStringLiteral("rtok-rotated"));
            const QString failConnection = QStringLiteral("strava-write-failure-injection");
            {
                QSqlDatabase failDb = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), failConnection);
                failDb.setDatabaseName(dbPath);
                CHECK(failDb.open(), QStringLiteral("open secondary SQLite connection for failure injection"));
                {
                    QSqlQuery query(failDb);
                    CHECK(query.exec(QStringLiteral(
                        "CREATE TRIGGER fail_strava_secret_write BEFORE INSERT ON settings "
                        "WHEN NEW.key='strava/credentials_v1' "
                        "BEGIN SELECT RAISE(FAIL, 'injected Strava secret persistence failure'); END")),
                        query.lastError().text());
                }
                failDb.close();
            }
            QSqlDatabase::removeDatabase(failConnection);
            err.clear();
            CHECK(!repo.saveStravaSecrets(rotatedSecrets, &err) && !err.isEmpty(),
                  "Strava credential persistence failure is reported");
            {
                QSqlDatabase cleanupDb = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), failConnection);
                cleanupDb.setDatabaseName(dbPath);
                CHECK(cleanupDb.open(), QStringLiteral("reopen SQLite connection to remove failure trigger"));
                {
                    QSqlQuery query(cleanupDb);
                    CHECK(query.exec(QStringLiteral("DROP TRIGGER fail_strava_secret_write")),
                          query.lastError().text());
                }
                cleanupDb.close();
            }
            QSqlDatabase::removeDatabase(failConnection);
            CHECK(repo.saveStravaSecrets(rotatedSecrets, &err), err);
            CHECK(repo.loadStravaSecrets(&loaded, &err)
                      && loaded.value(QStringLiteral("refresh_token")).toString() == QStringLiteral("rtok-rotated"),
                  "rotated Strava refresh token persists after a transient database failure");

            RecordedActivity act;
            act.workoutName = QStringLiteral("Strava Repo Ride");
            act.startedAtSec = 1700003000;
            act.endedAtSec = 1700003060;
            act.durationSeconds = 60;
            act.elapsedSeconds = 60;
            qint64 actId = 0;
            CHECK(repo.addActivity(act, &actId, &err), err);

            ActivityUploadState st;
            st.status = QStringLiteral("uploaded");
            st.remoteActivityId = QStringLiteral("445566");
            st.isPrivate = true;
            st.attemptCount = 1;
            st.uploadedAt = 1700003070;
            CHECK(repo.saveStravaUploadState(actId, st, &err), err);

            const auto states = repo.stravaUploadStatesByActivity(&err);
            CHECK(states.contains(actId) && states.value(actId).remoteActivityId == QStringLiteral("445566"),
                  "Strava upload state persisted");

            CHECK(repo.clearStravaSecrets(&err), err);
            QJsonObject cleared;
            CHECK(repo.loadStravaSecrets(&cleared, &err) && cleared.isEmpty(), "Strava secrets cleared");

            // Legal gate & disconnected upload checks
            CHECK(repo.setStravaPreferences(true, true, 0, &err), err);
            StravaSyncService sync(repo);
            CHECK(sync.authState() == StravaSyncService::AuthState::Disconnected, "sync starts disconnected");
            sync.connectWithTokens(QStringLiteral("111"), QStringLiteral("sec"), QStringLiteral("ref"));
            CHECK(sync.authState() == StravaSyncService::AuthState::Disconnected && !sync.isBusy(),
                  "connectWithTokens blocked until legal accepted");
            sync.beginBrowserOAuth(QStringLiteral("111"), QStringLiteral("sec"));
            CHECK(sync.authState() == StravaSyncService::AuthState::Disconnected && !sync.isBusy(),
                  "beginBrowserOAuth blocked until legal accepted");

            sync.uploadActivity(actId);
            ActivityUploadState failState;
            CHECK(repo.stravaUploadState(actId, &failState, &err), err);
            CHECK(failState.status == QStringLiteral("failed") && !failState.lastError.isEmpty(),
                  "disconnected Strava upload records failed state");

            CHECK(repo.saveStravaSecrets(secrets, &err), err);
            sync.loadFromRepository();
            CHECK(sync.isConnected() && sync.displayName() == QStringLiteral("Strava Rider"),
                  "StravaSyncService restores connected state from encrypted secrets");

            // Legal acceptance is checked at the upload boundary even when credentials
            // are already present and the caller bypasses the Integrations UI.
            sync.uploadActivity(actId);
            ActivityUploadState consentState;
            CHECK(repo.stravaUploadState(actId, &consentState, &err), err);
            CHECK(consentState.status == QStringLiteral("failed")
                      && consentState.lastError.contains(QStringLiteral("Accept the Strava upload")),
                  "manual upload blocked when legal acceptance has been withdrawn");

            sync.disconnectAccount();
            CHECK(!sync.isConnected() && !sync.hasCredentials(), "disconnect clears Strava credentials and state");
        }
        if (!dbPath.isEmpty()) QFile::remove(dbPath);
    }

    qInfo() << "Strava integration tests passed";
    return 0;
}
