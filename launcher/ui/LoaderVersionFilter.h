// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QList>
#include <QModelIndex>
#include <optional>

#include "BaseVersionList.h"
#include "Version.h"
#include "meta/VersionList.h"

// UI candidate selection only. The Prism metadata resolver still verifies
// all actual requirements before building a runtime, and no catalog data
// is synthesized for an unavailable loader or Minecraft version.
namespace LoaderVersionFilter {

inline bool parentOptional(const QString& uid)
{
    return uid == QStringLiteral("net.fabricmc.fabric-loader") || uid == QStringLiteral("org.quiltmc.quilt-loader");
}

inline bool canList(const QString& uid, const QString& minecraft)
{
    if (minecraft.isEmpty())
        return false;
    if (parentOptional(uid))
        return Version(minecraft) >= Version(QStringLiteral("1.14"));
    return uid == QStringLiteral("net.minecraftforge") || uid == QStringLiteral("net.neoforged")
           || uid == QStringLiteral("com.mumfrey.liteloader");
}

inline bool allows(const QString& uid, const QString& minecraft, const QString& declaredParent)
{
    return canList(uid, minecraft)
           && (minecraft == declaredParent || (declaredParent.isEmpty() && parentOptional(uid)));
}

// An earlier proxy selection might disappear, or a previous loader list
// might still be visible during a reload. Validate the selected live row,
// not just its non-null version pointer or the selected radio button.
inline bool matchesRow(const QModelIndex& row, const QString& uid, const QString& minecraft, const QString& version)
{
    return row.isValid() && !version.isEmpty() && row.data(Meta::VersionList::UidRole).toString() == uid
           && row.data(BaseVersionList::VersionRole).toString() == version
           && allows(uid, minecraft, row.data(BaseVersionList::ParentVersionRole).toString());
}

enum class CreationMode { Incomplete, Vanilla, WithLoader };

inline CreationMode creationMode(bool gameSelected, bool vanillaSelected, bool compatibleLoaderSelected)
{
    if (!gameSelected)
        return CreationMode::Incomplete;
    if (vanillaSelected)
        return CreationMode::Vanilla;
    return compatibleLoaderSelected ? CreationMode::WithLoader : CreationMode::Incomplete;
}

enum class ConflictAction { Keep, Disable, Uninstall, Cancel };

// Do not give the dialog write access while collecting answers. Cancel
// discards all previously chosen operations rather than applying a prefix.
template<class Row, class Prompt>
std::optional<QList<ConflictAction>> reviewConflicts(const QList<Row>& conflicts, Prompt prompt)
{
    QList<ConflictAction> answers;
    for (const Row& row : conflicts) {
        const auto action = prompt(row);
        if (action == ConflictAction::Cancel)
            return std::nullopt;
        answers.append(action);
    }
    return answers;
}

}  // namespace LoaderVersionFilter
