#pragma once
#include <QByteArray>
#include <QString>

// Application-level at-rest protection for local Garmin credentials.
// The embedded key is intentionally a deterrent against casual SQLite inspection,
// not protection against an attacker who can extract the application binary.
class GarminSecretStore final {
public:
    static QByteArray encrypt(const QByteArray &plaintext, const QByteArray &associatedData,
                              QString *error = nullptr);
    static QByteArray decrypt(const QByteArray &envelope, const QByteArray &associatedData,
                              QString *error = nullptr);
};
