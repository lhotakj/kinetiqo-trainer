#include "../src/intervalsicuploader.h"

#include <QCoreApplication>
#include <QDebug>
#include <QUrlQuery>

#define CHECK(condition, message) do { if (!(condition)) { qCritical() << "FAIL:" << message; return 1; } } while (false)

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);

    const QUrl base(QStringLiteral("https://intervals.icu/api/v1"));
    const QUrl url = IntervalsIcuUploader::buildUploadUrl(
        base, QStringLiteral("Kinetiqo — Thresholds"),
        QStringLiteral("Recorded with Kinetiqo Trainer."),
        QStringLiteral("kinetiqo:42"));
    CHECK(url.host() == QStringLiteral("intervals.icu"), "upload host");
    CHECK(url.path() == QStringLiteral("/api/v1/athlete/0/activities"), "authenticated athlete upload path");
    const QUrlQuery query(url);
    CHECK(query.queryItemValue(QStringLiteral("name")) == QStringLiteral("Kinetiqo — Thresholds"), "activity name encoded");
    CHECK(query.queryItemValue(QStringLiteral("description")) == QStringLiteral("Recorded with Kinetiqo Trainer."), "description encoded");
    CHECK(query.queryItemValue(QStringLiteral("external_id")) == QStringLiteral("kinetiqo:42"), "stable external ID");

    QString remoteId;
    QString error;
    CHECK(IntervalsIcuUploader::parseUploadResponse(
              QByteArrayLiteral("{\"id\":123456}"), &remoteId, &error),
          "valid upload response parsed");
    CHECK(remoteId == QStringLiteral("123456"), "numeric remote ID extracted");
    CHECK(error.isEmpty(), "success clears error");

    CHECK(IntervalsIcuUploader::parseUploadResponse(
              QByteArrayLiteral("{\"status\":\"queued\"}"), &remoteId, &error),
          "accepted response without final activity ID parsed");
    CHECK(remoteId.isEmpty(), "missing remote ID remains empty");

    CHECK(!IntervalsIcuUploader::parseUploadResponse(
              QByteArrayLiteral("{\"error\":\"invalid FIT\"}"), &remoteId, &error),
          "provider error rejected");
    CHECK(error == QStringLiteral("invalid FIT"), "provider error preserved");

    CHECK(!IntervalsIcuUploader::parseUploadResponse(
              QByteArrayLiteral("not-json"), &remoteId, &error),
          "malformed response rejected");

    qInfo() << "Intervals.icu uploader tests passed.";
    return 0;
}
