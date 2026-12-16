#include "garmincredentialstore.h"

#include "secretstore.h"
#include "workoutrepository.h"
#include <QJsonDocument>
#include <QJsonValue>
#include <QRandomGenerator>

namespace {
constexpr int kEncryptionVersion = 1;
constexpr int kSaltSize = 32;
const QByteArray kFormatTag("GCR1");
const QByteArray kAssociatedData("kinetiqo-trainer:garmin:account:primary:v2");
const QByteArray kKeyDerivationContext("garmin-credentials-v2");

QByteArray randomBytes(int size)
{
    QByteArray bytes(size, Qt::Uninitialized);
    QRandomGenerator *generator = QRandomGenerator::system();
    for (int i = 0; i < bytes.size(); i += 4) {
        const quint32 value = generator->generate();
        const int count = qMin(4, bytes.size() - i);
        for (int j = 0; j < count; ++j) {
            bytes[i + j] = char((value >> (j * 8)) & 0xff);
        }
    }
    return bytes;
}
} // namespace

GarminCredentialStore::GarminCredentialStore(WorkoutRepository &repository)
    : m_repository(repository)
{
}

bool GarminCredentialStore::validate(const QJsonObject &credentials, QString *error)
{
    const QJsonObject oauth1 = credentials.value(QStringLiteral("oauth1_token")).toObject();
    const QJsonObject oauth2 = credentials.value(QStringLiteral("oauth2_token")).toObject();
    if (oauth2.value(QStringLiteral("access_token")).toString().trimmed().isEmpty()) {
        if (error) *error = QStringLiteral("Garmin credentials do not contain an OAuth2 access token.");
        return false;
    }

    const bool hasOauth1Token = !oauth1.value(QStringLiteral("oauth_token")).toString().trimmed().isEmpty();
    const bool hasOauth1Secret = !oauth1.value(QStringLiteral("oauth_token_secret")).toString().trimmed().isEmpty();
    if (hasOauth1Token != hasOauth1Secret) {
        if (error) *error = QStringLiteral("Garmin OAuth1 credentials are incomplete.");
        return false;
    }

    const QJsonValue expiresAt = oauth2.value(QStringLiteral("expires_at"));
    if (!expiresAt.isUndefined() && !expiresAt.isNull()) {
        bool valid = false;
        const qint64 timestamp = expiresAt.toVariant().toLongLong(&valid);
        if (!valid || timestamp <= 0) {
            if (error) *error = QStringLiteral("Garmin OAuth2 token expiration is invalid.");
            return false;
        }
    }
    return true;
}

bool GarminCredentialStore::save(const QJsonObject &credentials, QString *error)
{
    if (!validate(credentials, error)) return false;

    QByteArray existingCiphertext;
    QByteArray salt;
    int version = 0;
    bool found = false;
    if (!m_repository.loadGarminCredentialRecord(
            &existingCiphertext, &salt, &version, &found, error)) {
        return false;
    }
    if (found && existingCiphertext.isEmpty()) {
        if (error) *error = QStringLiteral("Stored Garmin credential record is empty.");
        return false;
    }
    if (found && version != kEncryptionVersion) {
        if (error) *error = QStringLiteral("Unsupported Garmin credential encryption version.");
        return false;
    }
    if (!found) salt = randomBytes(kSaltSize);

    const QByteArray key = SecretStore::deriveKey(salt, kKeyDerivationContext, error);
    if (key.isEmpty()) return false;
    const QByteArray serialized = QJsonDocument(credentials).toJson(QJsonDocument::Compact);
    const QByteArray encrypted = SecretStore::encryptWithKey(
        serialized, kAssociatedData, key, kFormatTag, error);
    if (encrypted.isEmpty()) return false;
    return m_repository.saveGarminCredentialRecord(encrypted, salt, kEncryptionVersion, error);
}

bool GarminCredentialStore::readCurrent(QJsonObject *credentials, bool *found, QString *error) const
{
    if (!credentials || !found) {
        if (error) *error = QStringLiteral("Invalid Garmin credential output.");
        return false;
    }
    QByteArray encrypted;
    QByteArray salt;
    int version = 0;
    if (!m_repository.loadGarminCredentialRecord(&encrypted, &salt, &version, found, error)) {
        return false;
    }
    if (!*found) {
        *credentials = {};
        return true;
    }
    if (version != kEncryptionVersion || salt.size() != kSaltSize) {
        if (error) *error = QStringLiteral("Unsupported or damaged Garmin credential record.");
        return false;
    }

    const QByteArray key = SecretStore::deriveKey(salt, kKeyDerivationContext, error);
    if (key.isEmpty()) return false;
    const QByteArray plaintext = SecretStore::decryptWithKey(
        encrypted, kAssociatedData, key, kFormatTag, error);
    if (plaintext.isEmpty()) return false;

    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(plaintext, &parseError);
    if (parseError.error != QJsonParseError::NoError || !document.isObject()) {
        if (error) *error = QStringLiteral("Stored Garmin credentials are invalid.");
        return false;
    }
    const QJsonObject result = document.object();
    if (!validate(result, error)) return false;
    *credentials = result;
    return true;
}

bool GarminCredentialStore::migrateLegacy(QString *error)
{
    QJsonObject current;
    bool currentFound = false;
    if (!readCurrent(&current, &currentFound, error)) return false;

    QJsonObject legacy;
    if (!m_repository.loadGarminSecrets(&legacy, error)) return false;
    if (legacy.isEmpty()) return true;
    if (!validate(legacy, error)) return false;
    if (currentFound) {
        return current != legacy || m_repository.clearGarminSecrets(error);
    }

    if (!save(legacy, error)) return false;
    QJsonObject verified;
    bool found = false;
    if (!readCurrent(&verified, &found, error) || !found || verified != legacy) {
        if (error && error->isEmpty()) {
            *error = QStringLiteral("Garmin credential migration verification failed.");
        }
        return false;
    }
    return m_repository.clearGarminSecrets(error);
}

bool GarminCredentialStore::load(QJsonObject *credentials, QString *error)
{
    if (!credentials) {
        if (error) *error = QStringLiteral("Invalid Garmin credential output.");
        return false;
    }
    bool found = false;
    if (!readCurrent(credentials, &found, error)) return false;
    if (!migrateLegacy(error)) return false;
    if (!found) {
        if (!readCurrent(credentials, &found, error)) return false;
    }
    return true;
}

bool GarminCredentialStore::remove(QString *error)
{
    return m_repository.clearGarminCredentialData(error);
}

bool GarminCredentialStore::exists(QString *error) const
{
    QByteArray encrypted;
    QByteArray salt;
    int version = 0;
    bool found = false;
    if (!m_repository.loadGarminCredentialRecord(&encrypted, &salt, &version, &found, error)) {
        return false;
    }
    if (found) return true;

    QJsonObject legacy;
    if (!m_repository.loadGarminSecrets(&legacy, error)) return false;
    return !legacy.isEmpty();
}
