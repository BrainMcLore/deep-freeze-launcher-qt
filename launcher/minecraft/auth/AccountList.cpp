// SPDX-License-Identifier: GPL-3.0-only
/*
 *  Prism Launcher - Minecraft Launcher
 *  Copyright (C) 2022 Sefa Eyeoglu <contact@scrumplex.net>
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

#include "AccountList.h"
#include "AccountData.h"
#include "AccountStorage.h"
#include "ProtectedAccountRecords.h"
#include "tasks/Task.h"

#include <QFile>
#include <QFileInfo>
#include <QIODevice>
#include <QIcon>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QTextStream>
#include <QTimer>
#include "Json.h"

#include <QDebug>

#include <FileSystem.h>
#include <QSaveFile>

enum AccountListVersion { MojangMSA = AccountStorage::protectedAccountVersion };

namespace {
constexpr qint64 maxAccountListBytes = 8 * 1024 * 1024;
bool unexpectedAccountPath(const QFileInfo& info)
{
    return info.isSymLink() || info.isJunction() || (info.exists() && !info.isFile());
}
}  // namespace

AccountList::AccountList(QObject* parent) : QAbstractListModel(parent)
{
    m_refreshTimer = new QTimer(this);
    m_refreshTimer->setSingleShot(true);
    connect(m_refreshTimer, &QTimer::timeout, this, &AccountList::fillQueue);
    m_nextTimer = new QTimer(this);
    m_nextTimer->setSingleShot(true);
    connect(m_nextTimer, &QTimer::timeout, this, &AccountList::tryNext);
}

AccountList::~AccountList() noexcept {}

int AccountList::findAccountByProfileId(const QString& profileId) const
{
    for (int i = 0; i < count(); i++) {
        MinecraftAccountPtr account = at(i);
        if (account->profileId() == profileId) {
            return i;
        }
    }
    return -1;
}

MinecraftAccountPtr AccountList::getAccountByProfileName(const QString& profileName) const
{
    for (int i = 0; i < count(); i++) {
        MinecraftAccountPtr account = at(i);
        if (account->profileName() == profileName) {
            return account;
        }
    }
    return nullptr;
}

const MinecraftAccountPtr AccountList::at(int i) const
{
    return MinecraftAccountPtr(m_accounts.at(i));
}

void AccountList::addAccount(const MinecraftAccountPtr account)
{
    // NOTE: Do not allow adding something that's already there. We shouldn't let it continue
    // because of the signal / slot connections after this.
    if (m_accounts.contains(account)) {
        qDebug() << "Tried to add account that's already on the accounts list!";
        return;
    }

    // hook up notifications for changes in the account
    connect(account.get(), &MinecraftAccount::changed, this, &AccountList::accountChanged);
    connect(account.get(), &MinecraftAccount::activityChanged, this, &AccountList::accountActivityChanged);

    // override/replace existing account with the same profileId
    auto profileId = account->profileId();
    if (profileId.size()) {
        auto existingAccount = findAccountByProfileId(profileId);
        if (existingAccount != -1) {
            qDebug() << "Replacing old account with a new one with the same profile ID!";

            MinecraftAccountPtr existingAccountPtr = m_accounts[existingAccount];
            const auto previousReference = m_localAccountReferences.take(existingAccountPtr.get());
            // The mapping survives verified replacement of the exact
            // Microsoft profile under the same application, not a name match.
            if (m_hasLocalAccountReferences && existingAccountPtr->accountType() == AccountType::MSA &&
                account->accountType() == AccountType::MSA && account->accountState() == AccountState::Online &&
                account->profileId() == existingAccountPtr->profileId() &&
                AuthPolicy::clientGate(account->accountData()->msaClientID,
                                       existingAccountPtr->accountData()->msaClientID, true) == AuthPolicy::ClientGate::Ready) {
                if (!previousReference.isEmpty())
                    m_localAccountReferences.insert(account.get(), previousReference);
            }
            m_accounts[existingAccount] = account;
            if (m_defaultAccount == existingAccountPtr) {
                m_defaultAccount = account;
            }
            // disconnect notifications for changes in the account being replaced
            existingAccountPtr->disconnect(this);
            emit dataChanged(index(existingAccount), index(existingAccount, columnCount(QModelIndex()) - 1));
            onListChanged();
            return;
        }
    }

    // if we don't have this profileId yet, add the account to the end
    int row = m_accounts.count();
    qDebug() << "Inserting account at index" << row;

    beginInsertRows(QModelIndex(), row, row);
    m_accounts.append(account);
    endInsertRows();

    onListChanged();
}

void AccountList::removeAccount(QModelIndex index)
{
    int row = index.row();
    if (index.isValid() && row >= 0 && row < m_accounts.size()) {
        auto& account = m_accounts[row];
        if (account == m_defaultAccount) {
            m_defaultAccount = nullptr;
            onDefaultAccountChanged();
        }
        account->disconnect(this);

        beginRemoveRows(QModelIndex(), row, row);
        m_localAccountReferences.remove(account.get());
        m_accounts.removeAt(index.row());
        endRemoveRows();
        onListChanged();
    }
}

void AccountList::moveAccount(QModelIndex index, int delta)
{
    const int row = index.row();
    const int newRow = row + delta;
    if (index.isValid() && row < m_accounts.size() && newRow >= 0 && newRow < m_accounts.size()) {
        // Qt is stupid, https://doc.qt.io/qt-6/qabstractitemmodel.html#beginMoveRows
        const int modelDestinationRow = (newRow > row) ? newRow + 1 : newRow;

        if (beginMoveRows(QModelIndex(), row, row, QModelIndex(), modelDestinationRow)) {
            m_accounts.move(row, newRow);
            endMoveRows();

            onListChanged();
        } else {
            qCritical().noquote() << "AccountList: failed to move account from" << row << "to" << newRow
                                  << QString("(%1 accounts in total)").arg(this->count());
        }
    }
}

MinecraftAccountPtr AccountList::defaultAccount() const
{
    return m_defaultAccount;
}

void AccountList::setDefaultAccount(MinecraftAccountPtr newAccount)
{
    if (!newAccount && m_defaultAccount) {
        int idx = 0;
        auto previousDefaultAccount = m_defaultAccount;
        m_defaultAccount = nullptr;
        for (MinecraftAccountPtr account : m_accounts) {
            if (account == previousDefaultAccount) {
                emit dataChanged(index(idx), index(idx, columnCount(QModelIndex()) - 1));
            }
            idx++;
        }
        onDefaultAccountChanged();
    } else {
        auto currentDefaultAccount = m_defaultAccount;
        int currentDefaultAccountIdx = -1;
        auto newDefaultAccount = m_defaultAccount;
        int newDefaultAccountIdx = -1;
        int idx = 0;
        for (MinecraftAccountPtr account : m_accounts) {
            if (account == newAccount) {
                newDefaultAccount = account;
                newDefaultAccountIdx = idx;
            }
            if (currentDefaultAccount == account) {
                currentDefaultAccountIdx = idx;
            }
            idx++;
        }
        if (currentDefaultAccount != newDefaultAccount) {
            emit dataChanged(index(currentDefaultAccountIdx), index(currentDefaultAccountIdx, columnCount(QModelIndex()) - 1));
            emit dataChanged(index(newDefaultAccountIdx), index(newDefaultAccountIdx, columnCount(QModelIndex()) - 1));
            m_defaultAccount = newDefaultAccount;
            onDefaultAccountChanged();
        }
    }
}

void AccountList::accountChanged()
{
    // the list changed. there is no doubt.
    onListChanged();
}

void AccountList::accountActivityChanged(bool active)
{
    MinecraftAccount* account = qobject_cast<MinecraftAccount*>(sender());
    bool found = false;
    for (int i = 0; i < count(); i++) {
        if (at(i).get() == account) {
            emit dataChanged(index(i), index(i, columnCount(QModelIndex()) - 1));
            found = true;
            break;
        }
    }
    if (found) {
        emit listActivityChanged();
        if (active) {
            beginActivity();
        } else {
            endActivity();
        }
    }
}

void AccountList::onListChanged()
{
    if (m_autosave)
        // TODO: Alert the user if this fails.
        saveList();

    emit listChanged();
}

void AccountList::onDefaultAccountChanged()
{
    if (m_autosave)
        saveList();

    emit defaultAccountChanged();
}

int AccountList::count() const
{
    return m_accounts.count();
}

QString getAccountStatus(AccountState status)
{
    switch (status) {
        case AccountState::Unchecked:
            return QObject::tr("Unchecked", "Account status");
        case AccountState::Offline:
            return QObject::tr("Offline", "Account status");
        case AccountState::Online:
            return QObject::tr("Ready", "Account status");
        case AccountState::Working:
            return QObject::tr("Working", "Account status");
        case AccountState::Errored:
            return QObject::tr("Errored", "Account status");
        case AccountState::Expired:
            return QObject::tr("Expired", "Account status");
        case AccountState::Disabled:
            return QObject::tr("Disabled", "Account status");
        case AccountState::Gone:
            return QObject::tr("Gone", "Account status");
        default:
            return QObject::tr("Unknown", "Account status");
    }
}

QVariant AccountList::data(const QModelIndex& index, int role) const
{
    if (!index.isValid())
        return QVariant();

    if (index.row() > count())
        return QVariant();

    MinecraftAccountPtr account = at(index.row());

    switch (role) {
        case Qt::SizeHintRole:
            if (index.column() == ProfileNameColumn) {
                return QSize(0, 30);
            }

            return QVariant();
        case Qt::DecorationRole:
            if (index.column() == ProfileNameColumn) {
                auto face = account->getFace(24, 24);

                if (!face.isNull()) {
                    return face;
                } else {
                    return QIcon::fromTheme("noaccount").pixmap(24, 24);
                }
            }

            return QVariant();
        case Qt::DisplayRole:
            switch (index.column()) {
                case ProfileNameColumn:
                    return account->profileName();
                case TypeColumn: {
                    switch (account->accountType()) {
                        case AccountType::MSA: {
                            return tr("MSA", "Account type");
                        }
                        case AccountType::Offline: {
                            return tr("Offline", "Account type");
                        }
                    }
                    return tr("Unknown", "Account type");
                }
                case StatusColumn:
                    return getAccountStatus(account->accountState());
                default:
                    return QVariant();
            }

        case PointerRole:
            return QVariant::fromValue(account);

        case Qt::CheckStateRole:
            if (index.column() == ProfileNameColumn)
                return account == m_defaultAccount ? Qt::Checked : Qt::Unchecked;
            return QVariant();

        default:
            return QVariant();
    }
}

QVariant AccountList::headerData(int section, [[maybe_unused]] Qt::Orientation orientation, int role) const
{
    switch (role) {
        case Qt::DisplayRole:
            switch (section) {
                case ProfileNameColumn:
                    return tr("Username");
                case TypeColumn:
                    return tr("Type");
                case StatusColumn:
                    return tr("Status");
                default:
                    return QVariant();
            }

        case Qt::ToolTipRole:
            switch (section) {
                case ProfileNameColumn:
                    return tr("Minecraft username associated with the account.");
                case TypeColumn:
                    return tr("Type of the account (MSA or Offline)");
                case StatusColumn:
                    return tr("Current status of the account.");
                default:
                    return QVariant();
            }

        default:
            return QVariant();
    }
}

int AccountList::rowCount(const QModelIndex& parent) const
{
    // Return count
    return parent.isValid() ? 0 : count();
}

int AccountList::columnCount(const QModelIndex& parent) const
{
    return parent.isValid() ? 0 : NUM_COLUMNS;
}

Qt::ItemFlags AccountList::flags(const QModelIndex& index) const
{
    if (index.row() < 0 || index.row() >= rowCount(index.parent()) || !index.isValid()) {
        return Qt::NoItemFlags;
    }

    return Qt::ItemIsUserCheckable | Qt::ItemIsEnabled | Qt::ItemIsSelectable;
}

bool AccountList::setData(const QModelIndex& idx, const QVariant& value, int role)
{
    if (idx.row() < 0 || idx.row() >= rowCount(idx.parent()) || !idx.isValid()) {
        return false;
    }

    if (role == Qt::CheckStateRole) {
        if (value == Qt::Checked) {
            MinecraftAccountPtr account = at(idx.row());
            setDefaultAccount(account);
        } else if (m_defaultAccount == at(idx.row()))
            setDefaultAccount(nullptr);
    }

    emit dataChanged(idx, index(idx.row(), columnCount(QModelIndex()) - 1));
    return true;
}

bool AccountList::loadList()
{
    if (m_protectedFile)
        return loadProtectedList();
    if (m_listFilePath.isEmpty()) {
        qCritical() << "Can't load Mojang account list. No file path given and no default set.";
        return false;
    }

    const QFileInfo target(m_listFilePath);
    if (unexpectedAccountPath(target)) {
        qCritical() << "The account list path is not a regular file. It was not opened.";
        return false;
    }
    QFile file(m_listFilePath);

    // Try to open the file and fail if we can't.
    // TODO: We should probably report this error to the user.
    if (!file.open(QIODevice::ReadOnly)) {
        qCritical() << QString("Failed to read the account list file %1 (%2).").arg(m_listFilePath).arg(file.errorString()).toUtf8();
        return false;
    }

    // Do not read an unbounded or already oversized local account file.
    if (file.size() > maxAccountListBytes) {
        qCritical() << "The account list exceeds the supported size.";
        return false;
    }
    const auto jsonData = file.read(maxAccountListBytes + 1);
    if (file.error() != QFileDevice::NoError || jsonData.size() > maxAccountListBytes || !file.atEnd()) {
        qCritical() << "The account list could not be read safely.";
        return false;
    }
    file.close();

    auto jsonDoc = Json::requireObject(jsonData, "account list file");

    // Fail if the JSON is invalid or the root is not an object.
    if (!jsonDoc) {
        qCritical() << "Failed to parse account list file:" << jsonDoc.error();
        return false;
    }

    QJsonObject root = jsonDoc.value();

    // Make sure the format version matches.
    auto listVersion = root.value("formatVersion").toVariant().toInt();
    if (listVersion == AccountListVersion::MojangMSA) {
        return loadV3(root);
    }

    QString newName = "accounts-old.json";
    qWarning() << "Unknown format version when loading account list. Existing one will be renamed to" << newName;
    // Attempt to rename the old version.
    file.rename(newName);
    return false;
}

bool AccountList::loadV3(QJsonObject& root)
{
    beginResetModel();
    QJsonArray accounts = root.value("accounts").toArray();
    for (QJsonValue accountVal : accounts) {
        QJsonObject accountObj = accountVal.toObject();
        MinecraftAccountPtr account = MinecraftAccount::loadFromJsonV3(accountObj);
        if (account.get() != nullptr) {
            auto profileId = account->profileId();
            if (profileId.size()) {
                if (findAccountByProfileId(profileId) != -1) {
                    continue;
                }
            }
            connect(account.get(), &MinecraftAccount::changed, this, &AccountList::accountChanged);
            connect(account.get(), &MinecraftAccount::activityChanged, this, &AccountList::accountActivityChanged);
            m_accounts.append(account);
            if (accountObj.value("active").toBool(false)) {
                m_defaultAccount = account;
            }
        } else {
            qWarning() << "Failed to load an account.";
        }
    }
    endResetModel();
    return true;
}

QString AccountList::persistLocalAccountReference(const MinecraftAccountPtr& selected)
{
    if (!m_protectedFile || !protectedStorageUsable() || !selected || !m_accounts.contains(selected))
        return {};
    if (m_localAccountReferences.value(selected.get()).isEmpty() && !saveWithLocalReferences(true))
        return {};
    if (!protectedStorageUsable() || !m_accounts.contains(selected))
        return {};
    const auto reference = m_localAccountReferences.value(selected.get());
    return accountByLocalReference(reference) == selected ? reference : QString();
}

MinecraftAccountPtr AccountList::accountByLocalReference(QStringView reference) const
{
    if (!m_protectedFile || !protectedStorageUsable() || !m_hasLocalAccountReferences || !LocalAccountReference::valid(reference))
        return nullptr;
    MinecraftAccountPtr match;
    for (const auto& account : m_accounts) {
        if (m_localAccountReferences.value(account.get()) != reference)
            continue;
        if (match)
            return nullptr;
        match = account;
    }
    return match;
}

bool AccountList::saveList()
{
    return saveWithLocalReferences(false);
}

bool AccountList::saveWithLocalReferences(bool optIn)
{
    if (m_listFilePath.isEmpty() || (optIn && (!m_protectedFile || !protectedStorageUsable()))) {
        qCritical() << "Can't save Mojang account list. No file path given and no default set.";
        return false;
    }

    // An unexpected directory or link can hold unrelated data. Never
    // remove or replace it to recover a profile.
    if (!m_protectedFile && unexpectedAccountPath(QFileInfo(m_listFilePath))) {
        qCritical() << "The account list path is not a regular file. It was not changed.";
        return false;
    }

    if (!m_protectedFile && !FS::ensureFilePathExists(m_listFilePath))
        return false;

    if (!m_protectedFile)
        qDebug() << "Writing account list to" << m_listFilePath;

    qDebug() << "Building JSON data structure.";
    // Build the JSON document to write to the list file.
    QJsonObject root;

    const bool writeReferences = m_protectedFile && (optIn || m_hasLocalAccountReferences);
    root.insert("formatVersion", writeReferences ? AccountStorage::localReferenceAccountVersion : int(AccountListVersion::MojangMSA));
    QList<QString> references;
    if (writeReferences) {
        QList<QString> current;
        current.reserve(m_accounts.size());
        for (const auto& account : m_accounts)
            current.append(m_localAccountReferences.value(account.get()));
        const auto planned = LocalAccountReference::plan(std::move(current), LocalAccountReference::create);
        if (!planned) {
            setProtectedStorageProblem(true);
            qWarning() << "The protected account selector plan could not be validated.";
            return false;
        }
        references = *planned;
    }

    // Build a list of accounts.
    qDebug() << "Building account array.";
    QJsonArray accounts;
    for (MinecraftAccountPtr account : m_accounts) {
        QJsonObject accountObj = account->saveToJson();
        if (writeReferences)
            accountObj.insert(QStringLiteral("local-account-id"), references.at(accounts.size()));
        if (m_defaultAccount == account) {
            accountObj["active"] = true;
        }
        accounts.append(accountObj);
    }

    // Insert the account list into the root object.
    root.insert("accounts", accounts);

    if (m_protectedFile) {
        const auto validated = AccountStorage::validatedRecords(root);
        if (!validated) {
            setProtectedStorageProblem(true);
            qWarning() << "The protected account list did not pass validation. Existing data was not changed.";
            return false;
        }
        root.insert(QStringLiteral("accounts"), *validated);
    }

    // Create a JSON document object to convert our JSON to bytes.
    auto serialized = QJsonDocument(root).toJson();
    if (m_protectedFile) {
        const bool saved = m_protectedFile->write(serialized);
        serialized.fill(char(0));
        if (saved && writeReferences) {
            // The account list has not emitted synchronous UI signals since
            // taking the snapshot. Do not expose a generated reference first.
            m_localAccountReferences.clear();
            for (qsizetype i = 0; i < references.size(); ++i)
                m_localAccountReferences.insert(m_accounts.at(i).get(), references.at(i));
            m_hasLocalAccountReferences = true;
        }
        setProtectedStorageProblem(!saved);
        if (!saved) {
            qWarning() << "The protected account list could not be saved. No unencrypted account file was written.";
        }
        return saved;
    }
    if (serialized.size() > maxAccountListBytes || unexpectedAccountPath(QFileInfo(m_listFilePath))) {
        qCritical() << "The account list could not be saved safely.";
        return false;
    }

    // Now that we're done building the JSON object, we can write it to the file.
    qDebug() << "Writing account list to file.";
    QSaveFile file(m_listFilePath);
    file.setDirectWriteFallback(false);

    // Try to open the file and fail if we can't.
    // TODO: We should probably report this error to the user.
    if (!file.open(QIODevice::WriteOnly)) {
        qCritical() << QString("Failed to save the account list file %1 (%2).").arg(m_listFilePath).arg(file.errorString()).toUtf8();
        return false;
    }

    // Write the JSON to the file.
    if (file.write(serialized) != serialized.size()) {
        file.cancelWriting();
        qCritical() << "The account list write did not finish. Previous data was preserved.";
        return false;
    }
    file.setPermissions(QFile::ReadOwner | QFile::WriteOwner | QFile::ReadUser | QFile::WriteUser);
    if (file.commit()) {
        qDebug() << "Saved account list to" << m_listFilePath;
        return true;
    } else {
        qDebug() << "Failed to save accounts to" << m_listFilePath << "error:" << file.errorString();
        return false;
    }
}

void AccountList::setListFilePath(QString path, bool autosave)
{
    if (m_protectedFile)
        return;
    m_listFilePath = std::move(path);
    m_autosave = autosave;
}

#ifdef Q_OS_WIN
void AccountList::setProtectedListFilePath(QString path, bool autosave)
{
    if (m_protectedFile || !m_listFilePath.isEmpty())
        return;
    m_listFilePath = std::move(path);
    m_autosave = autosave;
    m_protectedFile = std::make_unique<AccountStorage::ProtectedFile>(m_listFilePath,
        &AccountFileProtection::protect, &AccountFileProtection::unprotect);
    setProtectedStorageProblem(true);
}
#endif

void AccountList::setProtectedStorageProblem(bool problem)
{
    if (m_protectedStorageProblem != problem) {
        m_protectedStorageProblem = problem;
        emit protectedStorageProblemChanged();
    }
}

bool AccountList::loadProtectedList()
{
    using State = AccountStorage::ProtectedFile::State;
    auto read = m_protectedFile->read();
    if (read.state == State::Missing) {
        m_hasLocalAccountReferences = false;
        m_localAccountReferences.clear();
        setProtectedStorageProblem(false);
        return true;
    }
    if (read.state == State::Ready) {
        auto document = QJsonDocument::fromJson(read.contents);
        read.contents.fill('\0');
        const auto validated = document.isObject() ? AccountStorage::validatedRecords(document.object()) : std::nullopt;
        if (validated) {
            QList<MinecraftAccountPtr> pending;
            QHash<const MinecraftAccount*, QString> pendingReferences;
            MinecraftAccountPtr selected;
            pending.reserve(validated->size());
            for (const auto& value : *validated) {
                const auto row = value.toObject();
                const auto account = MinecraftAccount::loadFromJsonV3(row);
                if (!account)
                    break;
                const auto reference = row.value(u"local-account-id").toString();
                if (!reference.isEmpty())
                    pendingReferences.insert(account.get(), reference);
                pending.append(account);
                if (row.value(QStringLiteral("active")).toBool())
                    selected = account;
            }
            if (pending.size() == validated->size()) {
                beginResetModel();
                for (const auto& account : m_accounts)
                    account->disconnect(this);
                m_accounts = std::move(pending);
                m_localAccountReferences = std::move(pendingReferences);
                m_hasLocalAccountReferences = document.object().value(u"formatVersion").toInt(-1) == AccountStorage::localReferenceAccountVersion;
                m_defaultAccount = std::move(selected);
                for (const auto& account : m_accounts) {
                    connect(account.get(), &MinecraftAccount::changed, this, &AccountList::accountChanged);
                    connect(account.get(), &MinecraftAccount::activityChanged, this, &AccountList::accountActivityChanged);
                }
                endResetModel();
                setProtectedStorageProblem(false);
                return true;
            }
        }
    }
    m_protectedFile->block();
    setProtectedStorageProblem(true);
    qWarning() << "The protected account list could not be opened safely. Existing data was not changed.";
    return false;
}

bool AccountList::anyAccountIsValid()
{
    for (auto account : m_accounts) {
        if (account->ownsMinecraft()) {
            return true;
        }
    }
    return false;
}

void AccountList::fillQueue()
{
    if (m_defaultAccount && m_defaultAccount->shouldRefresh()) {
        auto idToRefresh = m_defaultAccount->internalId();
        m_refreshQueue.push_back(idToRefresh);
        qDebug() << "AccountList: Queued the default account to refresh first";
    }

    for (int i = 0; i < count(); i++) {
        auto account = at(i);
        if (account == m_defaultAccount) {
            continue;
        }

        if (account->shouldRefresh()) {
            auto idToRefresh = account->internalId();
            queueRefresh(idToRefresh);
        }
    }
    tryNext();
}

void AccountList::requestRefresh(QString accountId)
{
    auto index = m_refreshQueue.indexOf(accountId);
    if (index != -1) {
        m_refreshQueue.removeAt(index);
    }
    m_refreshQueue.push_front(accountId);
    m_explicitRefreshes.insert(accountId);
    qDebug() << "AccountList: Moved the requested refresh to the front of the queue";
    if (!isActive()) {
        tryNext();
    }
}

void AccountList::queueRefresh(QString accountId)
{
    if (m_refreshQueue.indexOf(accountId) != -1) {
        return;
    }
    m_refreshQueue.push_back(accountId);
    qDebug() << "AccountList: Queued an account to refresh";
}

void AccountList::tryNext()
{
    if (!protectedStorageUsable()) {
        m_refreshQueue.clear();
        m_explicitRefreshes.clear();
        return;
    }
    while (m_refreshQueue.length()) {
        auto accountId = m_refreshQueue.front();
        m_refreshQueue.pop_front();
        bool found = false;
        for (int i = 0; i < count(); i++) {
            auto account = at(i);
            if (account->internalId() == accountId) {
                found = true;
                bool wasRequested = m_explicitRefreshes.remove(accountId);
                if (!wasRequested && !account->shouldRefresh()) {
                    // Account no longer needs refreshing, skip it.
                    qDebug() << "RefreshSchedule: Account no longer needs refresh.";
                    break;
                }
                m_currentTask = account->refresh();
                if (m_currentTask) {
                    connect(m_currentTask.get(), &Task::succeeded, this, &AccountList::authSucceeded);
                    connect(m_currentTask.get(), &Task::failed, this, &AccountList::authFailed);
                    m_currentTask->start();
                    qDebug() << "RefreshSchedule: Processing a queued account.";
                    return;
                }
                break;
            }
        }
        if (!found) {
            m_explicitRefreshes.remove(accountId);
            qDebug() << "RefreshSchedule: The queued account is no longer available.";
        }
    }
    // if we get here, no account needed refreshing. Schedule refresh in an hour.
    m_refreshTimer->start(1000 * 3600);
}

void AccountList::authSucceeded()
{
    qDebug() << "RefreshSchedule: Background account refresh succeeded";
    m_currentTask.reset();
    m_nextTimer->start(1000 * 20);
}

void AccountList::authFailed(QString)
{
    qDebug() << "RefreshSchedule: Background account refresh failed.";
    m_currentTask.reset();
    m_nextTimer->start(1000 * 20);
}

bool AccountList::isActive() const
{
    return m_activityCount != 0;
}

void AccountList::beginActivity()
{
    bool activating = m_activityCount == 0;
    m_activityCount++;
    if (activating) {
        emit activityChanged(true);
    }
}

void AccountList::endActivity()
{
    if (m_activityCount == 0) {
        qWarning() << "Activity count would become below zero";
        return;
    }
    bool deactivating = m_activityCount == 1;
    m_activityCount--;
    if (deactivating) {
        emit activityChanged(false);
    }
}
