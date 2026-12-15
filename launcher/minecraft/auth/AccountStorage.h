// SPDX-License-Identifier: GPL-3.0-only
// Windows account storage I/O separated from its crypto implementation.
// The production call site binds the fixed Win32 DPAPI functions. Tests
// pass inert functions only to a freshly created synthetic store.
#pragma once

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSaveFile>
#include <QString>
#include <QStringView>
#include <filesystem>
#include <optional>
#include <system_error>
#include <utility>
#include "minecraft/auth/AccountFileProtection.h"

namespace AccountStorage {
using Transform = std::optional<QByteArray> (*)(QByteArrayView);

class ProtectedFile {
   public:
    enum class State { Missing, Ready, Blocked };
    struct Read {
        State state = State::Blocked;
        QByteArray contents;
    };

    ProtectedFile(QString path, Transform protect, Transform unprotect)
        : m_path(std::move(path)), m_protect(protect), m_unprotect(unprotect)
    {
    }

    ProtectedFile(const ProtectedFile&) = delete;
    ProtectedFile& operator=(const ProtectedFile&) = delete;
    ProtectedFile(ProtectedFile&&) = delete;
    ProtectedFile& operator=(ProtectedFile&&) = delete;

    Read read()
    {
        if (m_initialized || !m_protect || !m_unprotect) {
            return {};
        }
        m_initialized = true;
        const auto snapshot = readBytes();
        if (snapshot.state == State::Blocked) {
            return {};
        }
        if (snapshot.state == State::Missing) {
            m_baselineState = State::Missing;
            return { State::Missing, {} };
        }
        auto plaintext = m_unprotect(snapshot.contents);
        if (!plaintext || !validPlaintext(*plaintext)) {
            if (plaintext)
                plaintext->fill('\0');
            return {};
        }
        m_baselineHash = hash(snapshot.contents);
        m_baselineState = State::Ready;
        return { State::Ready, std::move(*plaintext) };
    }

    void block()
    {
        m_initialized = true;
        m_baselineState = State::Blocked;
        m_baselineHash.clear();
    }

    bool write(QByteArrayView plaintext)
    {
        if (m_baselineState == State::Blocked || !validPlaintext(plaintext) || !verifyRevision()) {
            return false;
        }
        const auto envelope = m_protect(plaintext);
        if (!envelope || !validEnvelope(*envelope) || !verifyRevision()) {
            return false;
        }
        QSaveFile file(m_path);
        file.setDirectWriteFallback(false);
        if (!file.open(QIODevice::WriteOnly)) {
            return false;
        }
        if (file.write(*envelope) != envelope->size() || !verifyRevision()) {
            file.cancelWriting();
            return false;
        }
        if (!file.commit()) {
            return false;
        }
        m_baselineHash = hash(*envelope);
        m_baselineState = State::Ready;
        return true;
    }

   private:
    static bool validPlaintext(QByteArrayView bytes)
    {
        return !bytes.empty() && bytes.size() <= AccountFileProtection::maxPlaintextBytes;
    }

    static bool validEnvelope(QByteArrayView bytes)
    {
        return !bytes.empty() && bytes.size() <= AccountFileProtection::maxFileBytes;
    }

    static QByteArray hash(QByteArrayView bytes)
    {
        return QCryptographicHash::hash(bytes, QCryptographicHash::Sha256);
    }

    Read readBytes() const
    {
        if (!QDir::isAbsolutePath(m_path) || QDir::cleanPath(m_path) != m_path || !m_path.endsWith(QStringLiteral(".dpapi"))) {
            return {};
        }
#ifdef Q_OS_WIN
        // Do not open UNC/device paths. The production path is computed
        // under the already selected application-owned data root.
        if (m_path.size() < 4 || m_path.at(1) != u':' || m_path.at(2) != u'/'
            || m_path.at(0).toUpper() < u'A' || m_path.at(0).toUpper() > u'Z') {
            return {};
        }
#endif
        const QFileInfo target(m_path);
        if (target.isSymLink() || target.isJunction()) {
            return {};
        }
        auto directory = target.absolutePath();
        for (;;) {
            const QFileInfo parent(directory);
            if (parent.isSymLink() || parent.isJunction() || !parent.isDir()) {
                return {};
            }
            const auto upper = parent.absolutePath();
            if (upper == directory)
                break;
            directory = upper;
        }
        if (!target.exists()) {
            return { State::Missing, {} };
        }
        if (!target.isFile() || target.size() <= 0 || target.size() > AccountFileProtection::maxFileBytes) {
            return {};
        }
        std::error_code e;
#ifdef Q_OS_WIN
        const std::filesystem::path nativePath(m_path.toStdWString());
#else
        const std::filesystem::path nativePath(QFile::encodeName(m_path).constData());
#endif
        const auto links = std::filesystem::hard_link_count(nativePath, e);
        if (e || links != 1) {
            return {};
        }
        QFile file(m_path);
        if (!file.open(QIODevice::ReadOnly)) {
            return {};
        }
        auto bytes = file.read(AccountFileProtection::maxFileBytes + 1);
        if (file.error() != QFileDevice::NoError || !file.atEnd() || !validEnvelope(bytes) || bytes.size() != target.size()) {
            return {};
        }
        return { State::Ready, std::move(bytes) };
    }

    bool verifyRevision()
    {
        const auto now = readBytes();
        if (now.state != m_baselineState || (now.state == State::Ready && hash(now.contents) != m_baselineHash)) {
            block();
            return false;
        }
        return true;
    }

    QString m_path;
    Transform m_protect = nullptr;
    Transform m_unprotect = nullptr;
    State m_baselineState = State::Blocked;
    QByteArray m_baselineHash;
    bool m_initialized = false;
};
}  // namespace AccountStorage
