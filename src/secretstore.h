#pragma once
#include <QByteArray>
#include <QString>

// Shared AES-256-GCM at-rest encryption helper for local integration credentials.
// The embedded key deters casual SQLite inspection; it is not equivalent to OS
// keychain/DPAPI protection against an attacker who can inspect the binary.
class SecretStore final {
public:
    static QByteArray encrypt(const QByteArray &plaintext, const QByteArray &associatedData,
                              const QByteArray &formatTag = QByteArrayLiteral("KTS1"),
                              QString *error = nullptr);
    static QByteArray decrypt(const QByteArray &envelope, const QByteArray &associatedData,
                              const QByteArray &expectedFormatTag = QByteArrayLiteral("KTS1"),
                              QString *error = nullptr);
    static QByteArray deriveKey(const QByteArray &salt, const QByteArray &context,
                                QString *error = nullptr);
    static QByteArray encryptWithKey(const QByteArray &plaintext, const QByteArray &associatedData,
                                     const QByteArray &key, const QByteArray &formatTag,
                                     QString *error = nullptr);
    static QByteArray decryptWithKey(const QByteArray &envelope, const QByteArray &associatedData,
                                     const QByteArray &key, const QByteArray &expectedFormatTag,
                                     QString *error = nullptr);
};
