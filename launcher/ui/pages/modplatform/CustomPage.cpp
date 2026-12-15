// SPDX-License-Identifier: GPL-3.0-only
/*
 *  Prism Launcher - Minecraft Launcher
 *  Copyright (c) 2022 Jamie Mansfield <jmansfield@cadixdev.org>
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
 *
 * This file incorporates work covered by the following copyright and
 * permission notice:
 *
 *      Copyright 2013-2021 MultiMC Contributors
 *
 *      Licensed under the Apache License, Version 2.0 (the "License");
 *      you may not use this file except in compliance with the License.
 *      You may obtain a copy of the License at
 *
 *          http://www.apache.org/licenses/LICENSE-2.0
 *
 *      Unless required by applicable law or agreed to in writing, software
 *      distributed under the License is distributed on an "AS IS" BASIS,
 *      WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 *      See the License for the specific language governing permissions and
 *      limitations under the License.
 */

#include "CustomPage.h"
#include "ui_CustomPage.h"

#include <QItemSelectionModel>
#include <QScopedValueRollback>
#include <QTabBar>
#include <utility>

#include "Application.h"
#include "Filter.h"
#include "Version.h"
#include "meta/Index.h"
#include "meta/VersionList.h"
#include "minecraft/VanillaInstanceCreationTask.h"
#include "ui/LoaderVersionFilter.h"
#include "ui/dialogs/NewInstanceDialog.h"

CustomPage::CustomPage(NewInstanceDialog* dialog, QWidget* parent) : QWidget(parent), m_dialog(dialog), m_ui(new Ui::CustomPage)
{
    m_ui->setupUi(this);
    connect(m_ui->versionList, &VersionSelectWidget::selectedVersionChanged, this, &CustomPage::setSelectedVersion);
    filterChanged();
    connect(m_ui->alphaFilter, &QCheckBox::checkStateChanged, this, &CustomPage::filterChanged);
    connect(m_ui->betaFilter, &QCheckBox::checkStateChanged, this, &CustomPage::filterChanged);
    connect(m_ui->snapshotFilter, &QCheckBox::checkStateChanged, this, &CustomPage::filterChanged);
    connect(m_ui->releaseFilter, &QCheckBox::checkStateChanged, this, &CustomPage::filterChanged);
    connect(m_ui->experimentsFilter, &QCheckBox::checkStateChanged, this, &CustomPage::filterChanged);
    connect(m_ui->refreshBtn, &QPushButton::clicked, this, &CustomPage::refresh);

    connect(m_ui->loaderVersionList, &VersionSelectWidget::selectedVersionChanged, this, [this] { suggestCurrent(); });
    for (auto* filter : {m_ui->noneFilter, m_ui->neoForgeFilter, m_ui->forgeFilter, m_ui->fabricFilter, m_ui->quiltFilter,
                         m_ui->liteLoaderFilter}) {
        connect(filter, &QRadioButton::toggled, this, [this](bool checked) {
            if (checked)
                loaderFilterChanged();
        });
    }
    connect(m_ui->loaderRefreshBtn, &QPushButton::clicked, this, &CustomPage::loaderRefresh);
}

void CustomPage::openedImpl()
{
    if (!m_initialized) {
        // The shared dialog may still own a proposal from the previous page.
        // Never allow it to survive while the first custom catalog loads.
        m_dialog->setSuggestedPack();
        auto vlist = APPLICATION->metadataIndex()->get("net.minecraft");
        m_ui->versionList->initialize(vlist.get());
        m_initialized = true;
    } else {
        suggestCurrent();
    }
}

void CustomPage::refresh()
{
    m_ui->versionList->loadList(true);
}

void CustomPage::loaderRefresh()
{
    if (!m_selectedVersion || !LoaderVersionFilter::canList(m_selectedLoader, m_selectedVersion->descriptor()))
        return;
    m_ui->loaderVersionList->view()->selectionModel()->clear();
    suggestCurrent();
    m_ui->loaderVersionList->loadList(true);
}

void CustomPage::filterChanged()
{
    QStringList out;
    if (m_ui->alphaFilter->isChecked()) {
        out << "(alpha)";
    }
    if (m_ui->betaFilter->isChecked()) {
        out << "(beta)";
    }
    if (m_ui->snapshotFilter->isChecked()) {
        out << "(snapshot)";
    }
    if (m_ui->releaseFilter->isChecked()) {
        out << "(release)";
    }
    if (m_ui->experimentsFilter->isChecked()) {
        out << "(experiment)";
    }
    auto regexp = out.join('|');
    m_ui->versionList->setFilter(BaseVersionList::TypeRole, Filters::regexp(QRegularExpression(regexp)));
}

void CustomPage::loaderFilterChanged()
{
    if (isOpened)
        m_dialog->setSuggestedPack();
    {
        const QScopedValueRollback<bool> rebuilding(m_refilteringLoader, true);
        auto* selector = m_ui->loaderVersionList;
        selector->view()->selectionModel()->clear();
        m_selectedLoader.clear();
        if (m_ui->neoForgeFilter->isChecked())
            m_selectedLoader = QStringLiteral("net.neoforged");
        else if (m_ui->forgeFilter->isChecked())
            m_selectedLoader = QStringLiteral("net.minecraftforge");
        else if (m_ui->fabricFilter->isChecked())
            m_selectedLoader = QStringLiteral("net.fabricmc.fabric-loader");
        else if (m_ui->quiltFilter->isChecked())
            m_selectedLoader = QStringLiteral("org.quiltmc.quilt-loader");
        else if (m_ui->liteLoaderFilter->isChecked())
            m_selectedLoader = QStringLiteral("com.mumfrey.liteloader");

        const QString minecraft = m_selectedVersion ? m_selectedVersion->descriptor() : QString();
        selector->setFilter(BaseVersionList::ParentVersionRole, [uid = m_selectedLoader, minecraft](const QString& parent) {
            return LoaderVersionFilter::allows(uid, minecraft, parent);
        });
        selector->setEmptyString(minecraft.isEmpty() ? tr("No Minecraft version is selected.")
                                : m_selectedLoader.isEmpty() ? tr("No mod loader is selected.")
                                                             : tr("No versions are currently available for Minecraft %1").arg(minecraft));
        if (LoaderVersionFilter::canList(m_selectedLoader, minecraft)) {
            const auto vlist = APPLICATION->metadataIndex()->get(m_selectedLoader);
            selector->initialize(vlist.get());
            selector->selectRecommended();
        } else {
            selector->setEmptyMode(VersionListView::String);
        }
    }
    suggestCurrent();
}

CustomPage::~CustomPage()
{
    delete m_ui;
}

bool CustomPage::shouldDisplay() const
{
    return true;
}

void CustomPage::retranslate()
{
    m_ui->retranslateUi(this);
}

BaseVersion::Ptr CustomPage::selectedVersion() const
{
    return m_selectedVersion;
}

BaseVersion::Ptr CustomPage::selectedLoaderVersion() const
{
    const auto* selector = m_ui->loaderVersionList;
    const auto selection = selector->selectedVersion();
    if (!selection || !m_selectedVersion
        || !LoaderVersionFilter::matchesRow(m_ui->loaderVersionList->view()->currentIndex(), m_selectedLoader,
                                            m_selectedVersion->descriptor(), selection->descriptor()))
        return {};
    return selection;
}

QString CustomPage::selectedLoader() const
{
    return m_selectedLoader;
}

QString CustomPage::selectedLoaderName() const
{
    if (m_ui->neoForgeFilter->isChecked()) {
        return m_ui->neoForgeFilter->text();
    }
    if (m_ui->forgeFilter->isChecked()) {
        return m_ui->forgeFilter->text();
    }
    if (m_ui->fabricFilter->isChecked()) {
        return m_ui->fabricFilter->text();
    }
    if (m_ui->quiltFilter->isChecked()) {
        return m_ui->quiltFilter->text();
    }
    if (m_ui->liteLoaderFilter->isChecked()) {
        return m_ui->liteLoaderFilter->text();
    }
    return QString();
}

void CustomPage::suggestCurrent()
{
    if (!isOpened || m_refilteringLoader)
        return;

    using LoaderVersionFilter::CreationMode;
    const auto loaderVersion = selectedLoaderVersion();
    switch (LoaderVersionFilter::creationMode(bool(m_selectedVersion), m_ui->noneFilter->isChecked(), bool(loaderVersion))) {
        case CreationMode::Vanilla:
            m_dialog->setSuggestedPack(m_selectedVersion->descriptor(), new VanillaCreationTask(m_selectedVersion));
            break;
        case CreationMode::WithLoader: {
            const QString suggestedName = QStringLiteral("%1 %2").arg(m_selectedVersion->descriptor(), selectedLoaderName());
            m_dialog->setSuggestedPack(suggestedName, new VanillaCreationTask(m_selectedVersion, m_selectedLoader, loaderVersion));
            break;
        }
        case CreationMode::Incomplete:
            // Choosing a loader is not permission to create a Vanilla instance.
            m_dialog->setSuggestedPack();
            break;
    }
    m_dialog->setSuggestedIcon("default");
}

void CustomPage::setSelectedVersion(BaseVersion::Ptr version)
{
    m_selectedVersion = std::move(version);
    loaderFilterChanged();
}
