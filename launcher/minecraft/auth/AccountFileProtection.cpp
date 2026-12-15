// SPDX-License-Identifier: GPL-3.0-only
#include "AccountFileProtection.h"

#include <QtEndian>
#include <cstring>

#ifdef Q_OS_WIN
#include <QtCore/qt_windows.h>
#include <dpapi.h>
#endif

namespace AccountFileProtection {
namespace {
constexpr char kMagic[] = "DFACCT";
constexpr qsizetype kMagicBytes = sizeof(kMagic) - 1;
constexpr quint16 kVersion = 1;
static_assert(kMagicBytes + sizeof(quint16) + sizeof(quint32) == Detail::headerBytes);

bool validSize(qint64 size, qint64 upper)
{
    return size > 0 && size <= upper;
}

#ifdef Q_OS_WIN
// A fixed purpose discriminator is not a secret or additional access grant.
// It keeps unrelated DPAPI blobs from being mistaken for launcher records.
constexpr char kPurpose[] = "Deep Freeze Launcher Account Storage v1";

DATA_BLOB viewBlob(QByteArrayView data)
{
    // CryptProtectData/CryptUnprotectData take mutable pointers in their
    // signatures but treat these input buffers as read-only.
    return DATA_BLOB{ static_cast<DWORD>(data.size()), reinterpret_cast<BYTE*>(const_cast<char*>(data.data())) };
}

class NativeBuffer {
   public:
    NativeBuffer() = default;
    NativeBuffer(const NativeBuffer&) = delete;
    NativeBuffer& operator=(const NativeBuffer&) = delete;
    ~NativeBuffer()
    {
        if (value.pbData) {
            SecureZeroMemory(value.pbData, value.cbData);
            LocalFree(value.pbData);
        }
    }

    std::optional<QByteArray> copy(qint64 limit) const
    {
        if (!value.pbData || !validSize(value.cbData, limit)) {
            return {};
        }
        return QByteArray(reinterpret_cast<const char*>(value.pbData), value.cbData);
    }

    DATA_BLOB value{};
};

std::optional<QByteArray> nativeProtect(QByteArrayView plaintext)
{
    if (!validSize(plaintext.size(), maxPlaintextBytes)) {
        return {};
    }
    auto input = viewBlob(plaintext);
    auto purpose = viewBlob(QByteArrayView(kPurpose, sizeof(kPurpose) - 1));
    NativeBuffer result;
    if (!CryptProtectData(&input, L"Deep Freeze Launcher", &purpose, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &result.value)) {
        return {};
    }
    return result.copy(maxFileBytes - Detail::headerBytes);
}

std::optional<QByteArray> nativeUnprotect(QByteArrayView ciphertext)
{
    if (!validSize(ciphertext.size(), maxFileBytes - Detail::headerBytes)) {
        return {};
    }
    auto input = viewBlob(ciphertext);
    auto purpose = viewBlob(QByteArrayView(kPurpose, sizeof(kPurpose) - 1));
    NativeBuffer result;
    if (!CryptUnprotectData(&input, nullptr, &purpose, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &result.value)) {
        return {};
    }
    return result.copy(maxPlaintextBytes);
}
#endif
}  // namespace

namespace Detail {
std::optional<QByteArray> seal(QByteArrayView plaintext, const Transform& protectBytes)
{
    if (!protectBytes || !validSize(plaintext.size(), maxPlaintextBytes)) {
        return {};
    }
    const auto ciphertext = protectBytes(plaintext);
    if (!ciphertext || !validSize(ciphertext->size(), maxFileBytes - headerBytes)) {
        return {};
    }
    QByteArray output(headerBytes, Qt::Uninitialized);
    std::memcpy(output.data(), kMagic, kMagicBytes);
    qToLittleEndian<quint16>(kVersion, output.data() + kMagicBytes);
    qToLittleEndian<quint32>(static_cast<quint32>(ciphertext->size()), output.data() + kMagicBytes + sizeof(quint16));
    output.append(*ciphertext);
    return output;
}

std::optional<QByteArray> open(QByteArrayView payload, const Transform& unprotectBytes)
{
    if (!unprotectBytes || payload.size() <= headerBytes || payload.size() > maxFileBytes ||
        !payload.startsWith(QByteArrayView(kMagic, kMagicBytes))) {
        return {};
    }
    const auto version = qFromLittleEndian<quint16>(payload.data() + kMagicBytes);
    const auto bytes = qFromLittleEndian<quint32>(payload.data() + kMagicBytes + sizeof(quint16));
    if (version != kVersion || bytes != payload.size() - headerBytes) {
        return {};
    }
    auto plaintext = unprotectBytes(payload.sliced(headerBytes));
    if (!plaintext || !validSize(plaintext->size(), maxPlaintextBytes)) {
        if (plaintext) {
            plaintext->fill('\0');
        }
        return {};
    }
    return plaintext;
}
}  // namespace Detail

std::optional<QByteArray> protect(QByteArrayView plaintext)
{
#ifdef Q_OS_WIN
    return Detail::seal(plaintext, nativeProtect);
#else
    Q_UNUSED(plaintext);
    return {};
#endif
}

std::optional<QByteArray> unprotect(QByteArrayView payload)
{
#ifdef Q_OS_WIN
    return Detail::open(payload, nativeUnprotect);
#else
    Q_UNUSED(payload);
    return {};
#endif
}
}  // namespace AccountFileProtection
