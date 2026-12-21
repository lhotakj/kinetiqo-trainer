#include "secretstore.h"
#include <QCryptographicHash>
#include <QMessageAuthenticationCode>
#include <QRandomGenerator>
#ifdef Q_OS_WIN
#  define NOMINMAX
#  include <windows.h>
#  include <bcrypt.h>
#else
#  include <openssl/evp.h>
#endif

namespace {
const QByteArray kKey = QByteArray::fromHex("87f2982d65f4faf5230e965fe626339f9419caaf2ffb2be75250aef6017ae327");
constexpr int kNonceSize = 12;
constexpr int kTagSize = 16;

QByteArray secureNonce()
{
    QByteArray nonce(kNonceSize, Qt::Uninitialized);
    auto *rng = QRandomGenerator::system();
    for (int i = 0; i < nonce.size(); i += 4) {
        const quint32 value = rng->generate();
        const int count = qMin(4, nonce.size() - i);
        for (int j = 0; j < count; ++j) nonce[i + j] = char((value >> (j * 8)) & 0xff);
    }
    return nonce;
}
#ifdef Q_OS_WIN
bool crypt(bool encrypt, const QByteArray &input, const QByteArray &aad, const QByteArray &keyBytes, const QByteArray &nonce,
           QByteArray *output, QByteArray *tag)
{
    if (keyBytes.size() != 32 || nonce.size() != kNonceSize || tag->size() != kTagSize) return false;
    BCRYPT_ALG_HANDLE alg = nullptr;
    BCRYPT_KEY_HANDLE key = nullptr;
    DWORD objectSize = 0, bytes = 0;
    QByteArray keyObject;
    NTSTATUS status = BCryptOpenAlgorithmProvider(&alg, BCRYPT_AES_ALGORITHM, nullptr, 0);
    if (status >= 0) status = BCryptSetProperty(alg, BCRYPT_CHAINING_MODE,
        reinterpret_cast<PUCHAR>(const_cast<wchar_t *>(BCRYPT_CHAIN_MODE_GCM)),
        sizeof(BCRYPT_CHAIN_MODE_GCM), 0);
    if (status >= 0) status = BCryptGetProperty(alg, BCRYPT_OBJECT_LENGTH,
        reinterpret_cast<PUCHAR>(&objectSize), sizeof(objectSize), &bytes, 0);
    if (status >= 0) {
        keyObject.resize(int(objectSize));
        status = BCryptGenerateSymmetricKey(alg, &key, reinterpret_cast<PUCHAR>(keyObject.data()),
            objectSize, reinterpret_cast<PUCHAR>(const_cast<char *>(keyBytes.constData())),
            DWORD(keyBytes.size()), 0);
    }
    QByteArray result(input.size() + kTagSize, Qt::Uninitialized);
    BCRYPT_AUTHENTICATED_CIPHER_MODE_INFO info;
    BCRYPT_INIT_AUTH_MODE_INFO(info);
    info.pbNonce = reinterpret_cast<PUCHAR>(const_cast<char *>(nonce.constData()));
    info.cbNonce = DWORD(nonce.size());
    info.pbAuthData = reinterpret_cast<PUCHAR>(const_cast<char *>(aad.constData()));
    info.cbAuthData = DWORD(aad.size());
    if (encrypt) {
        info.pbTag = reinterpret_cast<PUCHAR>(tag->data()); info.cbTag = DWORD(tag->size());
        status = status >= 0 ? BCryptEncrypt(key, reinterpret_cast<PUCHAR>(const_cast<char *>(input.constData())),
            DWORD(input.size()), &info, nullptr, 0, reinterpret_cast<PUCHAR>(result.data()),
            DWORD(result.size()), &bytes, 0) : status;
        result.resize(int(bytes));
    } else {
        info.pbTag = reinterpret_cast<PUCHAR>(const_cast<char *>(tag->constData())); info.cbTag = DWORD(tag->size());
        status = status >= 0 ? BCryptDecrypt(key, reinterpret_cast<PUCHAR>(const_cast<char *>(input.constData())),
            DWORD(input.size()), &info, nullptr, 0, reinterpret_cast<PUCHAR>(result.data()),
            DWORD(result.size()), &bytes, 0) : status;
        result.resize(int(bytes));
    }
    if (key) BCryptDestroyKey(key);
    if (alg) BCryptCloseAlgorithmProvider(alg, 0);
    if (status < 0) return false;
    *output = result; return true;
}
#else
bool crypt(bool encrypt, const QByteArray &input, const QByteArray &aad, const QByteArray &keyBytes,
           const QByteArray &nonce, QByteArray *output, QByteArray *tag)
{
    if (keyBytes.size() != 32 || nonce.size() != kNonceSize || tag->size() != kTagSize) return false;
    EVP_CIPHER_CTX *ctx = EVP_CIPHER_CTX_new();
    if (!ctx) return false;
    QByteArray result(input.size() + kTagSize, Qt::Uninitialized);
    int len = 0, total = 0;
    bool ok = encrypt
        ? EVP_EncryptInit_ex(ctx, EVP_aes_256_gcm(), nullptr, nullptr, nullptr) == 1
        : EVP_DecryptInit_ex(ctx, EVP_aes_256_gcm(), nullptr, nullptr, nullptr) == 1;
    ok = ok && EVP_CIPHER_CTX_ctrl(ctx, EVP_CTRL_GCM_SET_IVLEN, nonce.size(), nullptr) == 1;
    ok = ok && (encrypt ? EVP_EncryptInit_ex(ctx, nullptr, nullptr,
        reinterpret_cast<const unsigned char *>(keyBytes.constData()),
        reinterpret_cast<const unsigned char *>(nonce.constData())) == 1
        : EVP_DecryptInit_ex(ctx, nullptr, nullptr,
        reinterpret_cast<const unsigned char *>(keyBytes.constData()),
        reinterpret_cast<const unsigned char *>(nonce.constData())) == 1);
    if (ok && !aad.isEmpty()) ok = (encrypt
        ? EVP_EncryptUpdate(ctx, nullptr, &len, reinterpret_cast<const unsigned char *>(aad.constData()), aad.size())
        : EVP_DecryptUpdate(ctx, nullptr, &len, reinterpret_cast<const unsigned char *>(aad.constData()), aad.size())) == 1;
    if (ok && !input.isEmpty()) {
        ok = (encrypt ? EVP_EncryptUpdate(ctx, reinterpret_cast<unsigned char *>(result.data()), &len,
            reinterpret_cast<const unsigned char *>(input.constData()), input.size())
            : EVP_DecryptUpdate(ctx, reinterpret_cast<unsigned char *>(result.data()), &len,
            reinterpret_cast<const unsigned char *>(input.constData()), input.size())) == 1;
        total = len;
    }
    if (!encrypt && ok) ok = EVP_CIPHER_CTX_ctrl(ctx, EVP_CTRL_GCM_SET_TAG, tag->size(), tag->data()) == 1;
    if (ok) {
        ok = (encrypt ? EVP_EncryptFinal_ex(ctx, reinterpret_cast<unsigned char *>(result.data()) + total, &len)
                      : EVP_DecryptFinal_ex(ctx, reinterpret_cast<unsigned char *>(result.data()) + total, &len)) == 1;
        total += len;
    }
    if (encrypt && ok) ok = EVP_CIPHER_CTX_ctrl(ctx, EVP_CTRL_GCM_GET_TAG, tag->size(), tag->data()) == 1;
    EVP_CIPHER_CTX_free(ctx);
    if (!ok) return false;
    result.resize(total); *output = result; return true;
}
#endif
} // namespace

QByteArray SecretStore::encrypt(const QByteArray &plaintext, const QByteArray &associatedData,
                                const QByteArray &formatTag, QString *error)
{
    if (formatTag.isEmpty()) {
        if (error) *error = QStringLiteral("Invalid secret format tag.");
        return {};
    }
    const QByteArray nonce = secureNonce();
    QByteArray ciphertext, tag(kTagSize, Qt::Uninitialized);
    if (!crypt(true, plaintext, associatedData, kKey, nonce, &ciphertext, &tag)) {
        if (error) *error = QStringLiteral("Credential encryption failed.");
        return {};
    }
    return formatTag + nonce + tag + ciphertext;
}

QByteArray SecretStore::decrypt(const QByteArray &envelope, const QByteArray &associatedData,
                                const QByteArray &expectedFormatTag, QString *error)
{
    if (expectedFormatTag.isEmpty() || !envelope.startsWith(expectedFormatTag)
        || envelope.size() < expectedFormatTag.size() + kNonceSize + kTagSize) {
        if (error) *error = QStringLiteral("Unsupported or damaged credential envelope.");
        return {};
    }
    const int offset = expectedFormatTag.size();
    const QByteArray nonce = envelope.mid(offset, kNonceSize);
    QByteArray tag = envelope.mid(offset + kNonceSize, kTagSize);
    const QByteArray ciphertext = envelope.mid(offset + kNonceSize + kTagSize);
    QByteArray plaintext;
    if (!crypt(false, ciphertext, associatedData, kKey, nonce, &plaintext, &tag)) {
        if (error) *error = QStringLiteral("Credentials could not be decrypted (data modified or key mismatch).");
        return {};
    }
    return plaintext;
}

QByteArray SecretStore::deriveKey(const QByteArray &salt, const QByteArray &context, QString *error)
{
    if (salt.size() < 16 || context.isEmpty()) {
        if (error) *error = QStringLiteral("Invalid credential key derivation parameters.");
        return {};
    }

    const QByteArray pseudorandomKey = QMessageAuthenticationCode::hash(
        kKey, salt, QCryptographicHash::Sha256);
    const QByteArray info = QByteArrayLiteral("kinetiqo-trainer:") + context + '\x01';
    const QByteArray derived = QMessageAuthenticationCode::hash(
        info, pseudorandomKey, QCryptographicHash::Sha256);
    if (derived.size() != 32) {
        if (error) *error = QStringLiteral("Credential key derivation failed.");
        return {};
    }
    return derived;
}

QByteArray SecretStore::encryptWithKey(const QByteArray &plaintext, const QByteArray &associatedData,
                                       const QByteArray &key, const QByteArray &formatTag, QString *error)
{
    if (formatTag.isEmpty() || key.size() != 32) {
        if (error) *error = QStringLiteral("Invalid credential encryption parameters.");
        return {};
    }
    const QByteArray nonce = secureNonce();
    QByteArray ciphertext, tag(kTagSize, Qt::Uninitialized);
    if (!crypt(true, plaintext, associatedData, key, nonce, &ciphertext, &tag)) {
        if (error) *error = QStringLiteral("Credential encryption failed.");
        return {};
    }
    return formatTag + nonce + ciphertext + tag;
}

QByteArray SecretStore::decryptWithKey(const QByteArray &envelope, const QByteArray &associatedData,
                                       const QByteArray &key, const QByteArray &expectedFormatTag,
                                       QString *error)
{
    if (expectedFormatTag.isEmpty() || key.size() != 32 || !envelope.startsWith(expectedFormatTag)
        || envelope.size() < expectedFormatTag.size() + kNonceSize + kTagSize) {
        if (error) *error = QStringLiteral("Unsupported or damaged credential envelope.");
        return {};
    }
    const int offset = expectedFormatTag.size();
    const QByteArray nonce = envelope.mid(offset, kNonceSize);
    const QByteArray ciphertext = envelope.mid(offset + kNonceSize,
                                                envelope.size() - offset - kNonceSize - kTagSize);
    QByteArray tag = envelope.right(kTagSize);
    QByteArray plaintext;
    if (!crypt(false, ciphertext, associatedData, key, nonce, &plaintext, &tag)) {
        if (error) *error = QStringLiteral("Credentials could not be decrypted (data modified or key mismatch).");
        return {};
    }
    return plaintext;
}
