// SPDX-License-Identifier: GPL-3.0-only
// In-memory fixture: use the actual Prism metadata row roles and proxy
// filtering, but never start a fetch task or construct Java/game commands.
#include "LoaderPairSmoke.h"

#include "VersionProxyModel.h"
#include "meta/Version.h"
#include "meta/VersionList.h"
#include "ui/LoaderVersionFilter.h"

namespace deep_freeze_qa {
bool verifyLoaderPairs(QString* reason)
{
    using namespace LoaderVersionFilter;
    const auto fail = [reason](const QString& message) {
        if (reason)
            *reason = message;
        return false;
    };
    const QString fabric = QStringLiteral("net.fabricmc.fabric-loader");
    const QString quilt = QStringLiteral("org.quiltmc.quilt-loader");
    const QString current = QStringLiteral("26.4");
    const QString older = QStringLiteral("1.21.1");
    const QString tooOld = QStringLiteral("1.13.2");
    const QString pinned = QStringLiteral("0.20.1");
    const auto version = [](const QString& uid, const QString& id, const QString& parent) {
        auto result = std::make_shared<Meta::Version>(uid, id);
        result->setType(QStringLiteral("release"));
        if (!parent.isEmpty())
            result->setRequires({ Meta::Require{ QStringLiteral("net.minecraft"), parent, {} } }, {});
        return result;
    };
    Meta::VersionList versions(fabric);
    versions.setVersions({ version(fabric, pinned, current),
                           version(fabric, QStringLiteral("0.16.0"), {}),
                           version(fabric, QStringLiteral("0.16.1"), older) });
    VersionProxyModel proxy;
    proxy.setSourceModel(&versions);
    proxy.setFilter(BaseVersionList::ParentVersionRole,
                    [&](const QString& parent) { return allows(fabric, current, parent); });
    const auto exact = proxy.getVersion(pinned);
    if (proxy.rowCount() != 2 || !matchesRow(exact, fabric, current, pinned)
        || proxy.getVersion(QStringLiteral("0.16.1")).isValid())
        return fail(QStringLiteral("Expected exact Fabric 26.4 and generic candidate; do not include another Minecraft pin"));
    if (matchesRow(exact, quilt, current, pinned) || matchesRow(exact, fabric, older, pinned)
        || matchesRow(exact, fabric, current, QStringLiteral("0.16.0")))
        return fail(QStringLiteral("A stale UID, Minecraft or version was accepted"));

    for (const auto& uid : { fabric, quilt }) {
        if (!allows(uid, current, {}) || !allows(uid, current, current) || allows(uid, current, older)
            || allows(uid, tooOld, {}) || allows(uid, {}, {}))
            return fail(QStringLiteral("Generic/strict parent or loader minimum did not match"));
    }
    for (const auto& uid : { QStringLiteral("net.minecraftforge"), QStringLiteral("net.neoforged"),
                             QStringLiteral("com.mumfrey.liteloader") }) {
        if (!allows(uid, older, older) || allows(uid, current, older) || allows(uid, older, {}))
            return fail(QStringLiteral("A loader with a required exact game parent was not constrained"));
    }
    if (allows(QStringLiteral("unknown.loader"), current, current))
        return fail(QStringLiteral("Unknown loader was accepted"));
    if (creationMode(true, false, false) != CreationMode::Incomplete || creationMode(true, true, false) != CreationMode::Vanilla
        || creationMode(true, false, true) != CreationMode::WithLoader || creationMode(false, true, true) != CreationMode::Incomplete)
        return fail(QStringLiteral("An explicit unavailable loader must not become Vanilla"));

    // The production wizard uses the same collector before any writes. A
    // cancellation on the second conflict must discard the first answer.
    QList<int> prompts;
    const auto cancelled = reviewConflicts(QList<int>{1, 2}, [&](int row) {
        prompts.append(row);
        return row == 1 ? ConflictAction::Disable : ConflictAction::Cancel;
    });
    const auto allAccepted = reviewConflicts(QList<int>{1, 2}, [](int row) {
        return row == 1 ? ConflictAction::Disable : ConflictAction::Uninstall;
    });
    if (cancelled || prompts != QList<int>{1, 2} || !allAccepted
        || *allAccepted != QList<ConflictAction>{ConflictAction::Disable, ConflictAction::Uninstall})
        return fail(QStringLiteral("Conflict review returned a partial or incorrect decision"));
    return true;
}
}  // namespace deep_freeze_qa
