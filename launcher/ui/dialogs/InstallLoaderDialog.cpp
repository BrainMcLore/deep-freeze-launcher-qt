// SPDX-License-Identifier: GPL-3.0-only
/*
 *  Prism Launcher - Minecraft Launcher
 *  Copyright (C) 2023 TheKodeToad <TheKodeToad@proton.me>
 *
 *  This program is free software: you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation, version 3.
 *
 *  This program is distributed in the hope that it will be useful,
 *  but WITHOUT ANY WARRANTY; without even the implied warranty of
 *  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 *  GNU General Public License for more details.
 *
 *  You should have received a copy of the GNU General Public License
 *  along with this program.  If not, see <https://www.gnu.org/licenses/>.
 */

#include "InstallLoaderDialog.h"

#include <QDialogButtonBox>
#include <QPushButton>
#include <QVBoxLayout>
#include <memory>
#include <utility>
#include "Application.h"
#include "BuildConfig.h"
#include "DesktopServices.h"
#include "meta/Index.h"
#include "minecraft/MinecraftInstance.h"
#include "minecraft/PackProfile.h"
#include "ui/LoaderVersionFilter.h"
#include "ui/dialogs/CustomMessageBox.h"
#include "ui/widgets/PageContainer.h"
#include "ui/widgets/VersionSelectWidget.h"

class InstallLoaderPage : public VersionSelectWidget, public BasePage {
    Q_OBJECT
   public:
    InstallLoaderPage(const QString& id, const QString& iconName, const QString& name, PackProfile* profile)
        : VersionSelectWidget(nullptr), uid(id), iconName(iconName), name(name),
          minecraftVersion(profile->getComponentVersionForDisplay(QStringLiteral("net.minecraft"))),
          minecraftComponent(profile->getComponent(QStringLiteral("net.minecraft"))),
          minecraftPin(minecraftComponent ? minecraftComponent->m_version : QString())
    {
        setEmptyString(tr("No versions are currently available for Minecraft %1").arg(minecraftVersion));
        setFilter(BaseVersionList::ParentVersionRole, [id, game = minecraftVersion](const QString& parent) {
            return LoaderVersionFilter::allows(id, game, parent);
        });
        if (const QString currentVersion = profile->getComponentVersionForDisplay(id); !currentVersion.isEmpty())
            setCurrentVersion(currentVersion);
    }

    BaseVersion::Ptr reviewedSelection(PackProfile* profile)
    {
        const auto actual = profile->getComponent(QStringLiteral("net.minecraft"));
        if (!actual || actual.get() != minecraftComponent.get() || !actual->isEnabled() || actual->m_version != minecraftPin
            || profile->getComponentVersionForDisplay(QStringLiteral("net.minecraft")) != minecraftVersion)
            return {};
        const auto version = selectedVersion();
        if (!version || !LoaderVersionFilter::matchesRow(view()->currentIndex(), uid, minecraftVersion, version->descriptor()))
            return {};
        return version;
    }

    QString id() const override { return uid; }
    bool hasLoadedList() const { return loaded; }
    QString displayName() const override { return name; }
    QIcon icon() const override { return QIcon::fromTheme(iconName); }

    void openedImpl() override
    {
        if (loaded)
            return;
        if (!LoaderVersionFilter::canList(uid, minecraftVersion)) {
            setEmptyMode(VersionListView::String);
            return;
        }

        const auto versions = APPLICATION->metadataIndex()->get(uid);
        if (!versions)
            return;

        initialize(versions.get());
        loaded = true;
    }

    void setParentContainer(BasePageContainer* container) override
    {
        auto dialog = dynamic_cast<QDialog*>(dynamic_cast<PageContainer*>(container)->parent());
        connect(view(), &QAbstractItemView::doubleClicked, dialog, &QDialog::accept);
    }

   private:
    const QString uid;
    const QString iconName;
    const QString name;
    const QString minecraftVersion;
    const ComponentPtr minecraftComponent;
    const QString minecraftPin;
    bool loaded = false;
};

static InstallLoaderPage* pageCast(BasePage* page)
{
    auto result = dynamic_cast<InstallLoaderPage*>(page);
    Q_ASSERT(result != nullptr);
    return result;
}

InstallLoaderDialog::InstallLoaderDialog(PackProfile* profile, const QString& uid, QWidget* parent)
    : QDialog(parent), profile(profile), container(new PageContainer(this, QString(), this)), buttons(new QDialogButtonBox(this))
{
    auto layout = new QVBoxLayout(this);
    // small margins look ugly on macOS on modal windows
    #ifndef Q_OS_MACOS
    layout->setContentsMargins(0, 0, 0, 0);
    #endif
    container->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Expanding);
    layout->addWidget(container);

    auto buttonLayout = new QHBoxLayout(this);
    // small margins look ugly on macOS on modal windows
    #ifndef Q_OS_MACOS
    buttonLayout->setContentsMargins(0, 0, 6, 6);
    #endif
    auto refreshButton = new QPushButton(tr("&Refresh"), this);
    connect(refreshButton, &QPushButton::clicked, this, [this] {
        auto* page = pageCast(container->selectedPage());
        if (page->hasLoadedList())
            page->loadList(true);
    });
    buttonLayout->addWidget(refreshButton);

    buttons->setOrientation(Qt::Horizontal);
    buttons->setStandardButtons(QDialogButtonBox::Cancel | QDialogButtonBox::Ok);
    buttons->button(QDialogButtonBox::Ok)->setText(tr("OK"));
    buttons->button(QDialogButtonBox::Cancel)->setText(tr("Cancel"));
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    buttonLayout->addWidget(buttons);

    container->addButtons(buttonLayout);

    setWindowTitle(dialogTitle());
    setWindowModality(Qt::WindowModal);
    resize(520, 347);

    for (BasePage* page : container->getPages()) {
        if (page->id() == uid)
            container->selectPage(page->id());

        connect(pageCast(page), &VersionSelectWidget::selectedVersionChanged, this, [this, page] {
            if (page->id() == container->selectedPage()->id())
                validate(container->selectedPage());
        });
    }
    connect(container, &PageContainer::selectedPageChanged, this, [this](BasePage* previous, BasePage* current) { validate(current); });
    connect(profile, &PackProfile::minecraftChanged, this, [this] { validate(container->selectedPage()); });
    pageCast(container->selectedPage())->selectSearch();
    validate(container->selectedPage());
}

QList<BasePage*> InstallLoaderDialog::getPages()
{
    return { // NeoForge
             new InstallLoaderPage("net.neoforged", "neoforged", tr("NeoForge"), profile),
             // Forge
             new InstallLoaderPage("net.minecraftforge", "forge", tr("Forge"), profile),
             // Fabric
             new InstallLoaderPage("net.fabricmc.fabric-loader", "fabricmc", tr("Fabric"), profile),
             // Quilt
             new InstallLoaderPage("org.quiltmc.quilt-loader", "quiltmc", tr("Quilt"), profile),
             // LiteLoader
             new InstallLoaderPage("com.mumfrey.liteloader", "liteloader", tr("LiteLoader"), profile)
    };
}

QString InstallLoaderDialog::dialogTitle()
{
    return tr("Install Loader");
}

void InstallLoaderDialog::validate(BasePage* page)
{
    buttons->button(QDialogButtonBox::Ok)->setEnabled(page && pageCast(page)->reviewedSelection(profile) != nullptr);
}

namespace {
struct ComponentState {
    ComponentPtr component;
    QString version;
    QString pinned;
    bool enabled = false;
    bool custom = false;
    bool canDisable = false;
    bool removable = false;

    explicit ComponentState(ComponentPtr value) : component(std::move(value))
    {
        if (component) {
            version = component->getVersion();
            pinned = component->m_version;
            enabled = component->isEnabled();
            custom = component->isCustom();
            canDisable = component->canBeDisabled();
            removable = component->isRemovable();
        }
    }

    bool same(const ComponentState& other) const
    {
        return component.get() == other.component.get() && version == other.version && pinned == other.pinned
               && enabled == other.enabled && custom == other.custom && canDisable == other.canDisable && removable == other.removable;
    }
};
}  // namespace

bool InstallLoaderDialog::installReviewed(InstallLoaderPage* page)
{
    using LoaderVersionFilter::ConflictAction;
    const auto selected = page->reviewedSelection(profile);
    if (!selected)
        return false;

    const QString targetUid = page->id();
    const QString reviewedVersion = selected->descriptor();
    const ComponentState original(profile->getComponent(targetUid));
    const auto activeConflicts = [this, &targetUid] {
        QList<ComponentState> result;
        const auto knownLoader = Component::KNOWN_MODLOADERS.find(targetUid);
        if (knownLoader != Component::KNOWN_MODLOADERS.cend()) {
            for (const QString& id : knownLoader->knownConflictingComponents) {
                ComponentState state(profile->getComponent(id));
                if (state.enabled && !state.custom)
                    result.append(std::move(state));
            }
        }
        return result;
    };
    const auto conflicts = activeConflicts();
    const QString target = QStringLiteral("%1 %2").arg(page->displayName(), reviewedVersion);
    const auto choices = LoaderVersionFilter::reviewConflicts(conflicts, [this, &target](const ComponentState& conflict) {
        const QString label = QStringLiteral("%1 %2").arg(conflict.component->getName(),
                                                           conflict.version.isEmpty() ? conflict.pinned : conflict.version);
        std::unique_ptr<QMessageBox> box(CustomMessageBox::selectable(
            this, tr("Installing a second loader"),
            tr("%1 is known to conflict with %2, which is enabled on this instance. Having both enabled at the same time will "
               "likely break the instance.\n\nWhat would you like to do with %2?").arg(target, label),
            QMessageBox::Warning, QMessageBox::Cancel));
        box->setTextFormat(Qt::PlainText);
        auto* keep = box->addButton(tr("Keep it"), QMessageBox::AcceptRole);
        auto* disable = conflict.canDisable ? box->addButton(tr("Disable it"), QMessageBox::ActionRole) : nullptr;
        auto* remove = conflict.removable ? box->addButton(tr("Uninstall it"), QMessageBox::DestructiveRole) : nullptr;
        box->exec();
        const auto* clicked = box->clickedButton();
        if (keep == clicked)
            return ConflictAction::Keep;
        if (disable && disable == clicked)
            return ConflictAction::Disable;
        if (remove && remove == clicked)
            return ConflictAction::Uninstall;
        return ConflictAction::Cancel;
    });
    if (!choices)
        return false;

    // Dialogs run nested event loops. Reread the active conflicts and exact
    // loader+Minecraft row before any change, including enabling a loader.
    const auto latest = page->reviewedSelection(profile);
    const auto currentConflicts = activeConflicts();
    if (container->selectedPage() != page || !latest || latest != selected || latest->descriptor() != reviewedVersion
        || !original.same(ComponentState(profile->getComponent(targetUid))) || currentConflicts.size() != conflicts.size())
        return false;
    for (qsizetype i = 0; i < conflicts.size(); ++i) {
        if (!conflicts[i].same(currentConflicts[i]))
            return false;
    }

    if (!profile->setComponentVersion(targetUid, reviewedVersion))
        return false;
    if (auto component = profile->getComponent(targetUid); component && !component->isEnabled())
        component->setEnabled(true);

    // All choices are now final. This uses Prism's ordinary edit API;
    // individual filesystem failures are not a transactional rollback.
    for (qsizetype i = 0; i < conflicts.size(); ++i) {
        const auto& component = conflicts[i].component;
        switch (choices->at(i)) {
            case ConflictAction::Disable:
                if (!component->setEnabled(false))
                    return false;
                break;
            case ConflictAction::Uninstall:
                if (!profile->remove(component->getID()))
                    return false;
                break;
            case ConflictAction::Keep:
                break;
            case ConflictAction::Cancel:
                Q_UNREACHABLE();
        }
    }
    profile->resolve(Net::Mode::Online);
    return true;
}

void InstallLoaderDialog::done(int result)
{
    if (result == Accepted && !installReviewed(pageCast(container->selectedPage()))) {
        validate(container->selectedPage());
        return;
    }
    QDialog::done(result);
}
#include "InstallLoaderDialog.moc"
