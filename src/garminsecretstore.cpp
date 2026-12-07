#include "garminsecretstore.h"
#include "secretstore.h"

namespace {
const QByteArray kGarminFormat("GCT1");
}

QByteArray GarminSecretStore::encrypt(const QByteArray &plaintext, const QByteArray &aad, QString *error)
{
    return SecretStore::encrypt(plaintext, aad, kGarminFormat, error);
}

QByteArray GarminSecretStore::decrypt(const QByteArray &envelope, const QByteArray &aad, QString *error)
{
    return SecretStore::decrypt(envelope, aad, kGarminFormat, error);
}
