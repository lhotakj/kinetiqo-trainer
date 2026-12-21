#include "../src/garminsecretstore.h"
#include "../src/secretstore.h"
#include <QCoreApplication>
#include <QDebug>

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    const QByteArray aad("kinetiqo-trainer:garmin:account:primary:v1");
    const QByteArray plaintext(R"({"oauth1_token":{"oauth_token":"test-secret"},"oauth2_token":{"access_token":"bearer-secret"}})");
    QString error;
    const QByteArray first = GarminSecretStore::encrypt(plaintext, aad, &error);
    if (first.isEmpty()) { qCritical() << error; return 1; }
    const QByteArray second = GarminSecretStore::encrypt(plaintext, aad, &error);
    if (second.isEmpty() || first == second) { qCritical() << "Nonce reuse or encryption failure"; return 2; }
    if (GarminSecretStore::decrypt(first, aad, &error) != plaintext) { qCritical() << error; return 3; }
    QByteArray tampered = first; tampered[tampered.size() - 1] ^= 0x01;
    if (!GarminSecretStore::decrypt(tampered, aad, &error).isEmpty()) return 4;
    if (!GarminSecretStore::decrypt(first, QByteArray("different-account"), &error).isEmpty()) return 5;
    if (!GarminSecretStore::decrypt(QByteArray("broken"), aad, &error).isEmpty()) return 6;

    const QByteArray salt(32, 's');
    const QByteArray key = SecretStore::deriveKey(salt, QByteArrayLiteral("garmin-test"), &error);
    if (key.size() != 32) { qCritical() << error; return 7; }
    const QByteArray v2 = SecretStore::encryptWithKey(plaintext, aad, key, QByteArrayLiteral("GCR1"), &error);
    if (v2.size() != 4 + 12 + plaintext.size() + 16 || v2.left(4) != QByteArrayLiteral("GCR1")) {
        qCritical() << error;
        return 8;
    }
    const QByteArray v2Again = SecretStore::encryptWithKey(plaintext, aad, key, QByteArrayLiteral("GCR1"), &error);
    if (v2Again.isEmpty() || v2Again == v2) return 14;
    if (SecretStore::decryptWithKey(v2, aad, key, QByteArrayLiteral("GCR1"), &error) != plaintext) {
        qCritical() << error;
        return 9;
    }
    QByteArray v2Tampered = v2;
    v2Tampered[v2Tampered.size() - 1] ^= 0x01;
    if (!SecretStore::decryptWithKey(v2Tampered, aad, key, QByteArrayLiteral("GCR1"), &error).isEmpty()) return 10;
    if (!SecretStore::decryptWithKey(v2, aad, QByteArray(32, 'w'), QByteArrayLiteral("GCR1"), &error).isEmpty()) return 11;
    if (!SecretStore::decryptWithKey(v2.left(v2.size() - 1), aad, key, QByteArrayLiteral("GCR1"), &error).isEmpty()) return 12;
    if (!SecretStore::deriveKey(QByteArrayLiteral("short"), QByteArrayLiteral("garmin-test"), &error).isEmpty()) return 13;

    qInfo() << "Garmin secret-store tests passed";
    return 0;
}
