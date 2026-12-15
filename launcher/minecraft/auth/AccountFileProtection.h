// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QByteArray>
#include <QByteArrayView>
#include <functional>
#include <optional>

namespace AccountFileProtection {
inline constexpr qint64 maxPlaintextBytes = 8 * 1024 * 1024;
inline constexpr qint64 maxFileBytes = maxPlaintextBytes + 64 * 1024;

// No file I/O, OS credential migration, or non-Windows fallback. On Windows
// the account data is sealed to the current user's DPAPI context.
std::optional<QByteArray> protect(QByteArrayView plaintext);
std::optional<QByteArray> unprotect(QByteArrayView payload);

namespace Detail {
// Internal format/transform boundary; production always binds native DPAPI.
// Unit tests may supply an explicit in-memory synthetic operation instead.
inline constexpr qsizetype headerBytes = 12;
using Transform = std::function<std::optional<QByteArray>(QByteArrayView)>;
std::optional<QByteArray> seal(QByteArrayView plaintext, const Transform& protectBytes);
std::optional<QByteArray> open(QByteArrayView payload, const Transform& unprotectBytes);
}  // namespace Detail
}  // namespace AccountFileProtection
