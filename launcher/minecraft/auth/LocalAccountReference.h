// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QList>
#include <QSet>
#include <QString>
#include <QStringView>
#include <QUuid>

#include <optional>

namespace LocalAccountReference {
inline constexpr qsizetype maxAccounts = 256;
inline constexpr int maxCollisionAttempts = 16;

inline bool valid(QStringView reference)
{
    if (reference.size() != 35 || !reference.startsWith(u"df-"))
        return false;
    const auto uuid = reference.sliced(3);
    if (uuid.at(12) != u'4' || !QStringView(u"89ab").contains(uuid.at(16)))
        return false;
    for (const auto digit : uuid) {
        if (!((digit >= u'0' && digit <= u'9') || (digit >= u'a' && digit <= u'f')))
            return false;
    }
    return true;
}

inline QString create()
{
    return QStringLiteral("df-") + QUuid::createUuid().toString(QUuid::Id128);
}

// Pure planning: never writes a vault, mutates existing account objects or
// publishes values to CLI/settings. The caller adopts only after commit.
template <typename Generator>
std::optional<QList<QString>> plan(QList<QString> references, Generator generate)
{
    if (references.size() > maxAccounts)
        return {};
    QSet<QString> assigned;
    for (const auto& reference : references) {
        if (reference.isEmpty())
            continue;
        if (!valid(reference) || assigned.contains(reference))
            return {};
        assigned.insert(reference);
    }
    for (auto& reference : references) {
        if (!reference.isEmpty())
            continue;
        for (int attempt = 0; attempt < maxCollisionAttempts; ++attempt) {
            const auto candidate = generate();
            if (!valid(candidate))
                return {};
            if (!assigned.contains(candidate)) {
                reference = candidate;
                assigned.insert(candidate);
                break;
            }
        }
        if (reference.isEmpty())
            return {};
    }
    return references;
}

enum class SelectorKind { Default, LegacyName, LocalReference };
struct Selector {
    SelectorKind kind;
    QString value;
};

// Passing an explicit empty flag is not an implicit default. Keep the old
// name input for existing shortcuts and manual CLI, never as new output.
inline std::optional<Selector> select(std::optional<QStringView> local, std::optional<QStringView> legacy)
{
    if (local && legacy)
        return {};
    if (local) {
        if (!valid(*local))
            return {};
        return Selector{SelectorKind::LocalReference, local->toString()};
    }
    if (legacy) {
        if (legacy->isEmpty() || legacy->size() > 256)
            return {};
        for (const auto c : *legacy) {
            if (c.unicode() < 0x20 || c.unicode() == 0x7f)
                return {};
        }
        return Selector{SelectorKind::LegacyName, legacy->toString()};
    }
    return Selector{SelectorKind::Default, {}};
}
}  // namespace LocalAccountReference
