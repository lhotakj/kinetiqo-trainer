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
#include <QUrlQuery>

#define CHECK(cond, msg)                                                                           \
    do {                                                                                           \
        if (!(cond)) {                                                                             \
            qCritical() << "FAIL:" << (msg);                                                       \
            return 1;                                                                              \
        }                                                                                          \
    } while (false)

int main(int argc, char **argv)
{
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
        CHECK(!StravaConnectAuth::hasUploadScope(QStringLiteral("read,activity:read_all")),
              "missing activity:write scope rejected");
        CHECK(!StravaConnectAuth::hasUploadScope(QString()),
              "unknown scope rejected safely");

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
                {QStringLiteral("athlete_id"), QStringLiteral("777")}
            };
            CHECK(repo.saveStravaSecrets(secrets, &err), err);
            QJsonObject loaded;
            CHECK(repo.loadStravaSecrets(&loaded, &err), err);
            CHECK(loaded.value(QStringLiteral("refresh_token")).toString() == QStringLiteral("rtok"),
                  "encrypted Strava secrets round-trip");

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
