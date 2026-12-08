#include "../src/garminsecretstore.h"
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
    qInfo() << "Garmin secret-store tests passed";
    return 0;
}
