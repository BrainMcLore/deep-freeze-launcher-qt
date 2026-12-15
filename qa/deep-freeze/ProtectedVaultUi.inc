// SPDX-License-Identifier: GPL-3.0-only
// Exercise the real UI's blocked-storage state using an unsupported blank
// path that fails before file I/O or native DPAPI, never the current user store.
void checkProtectedVault(Application& app, MainWindow& window, const QDir& output)
{
    QString failure;
    const bool vaultPassed = deep_freeze_qa::runVaultSmoke(output, failure);
    expect(vaultPassed, qPrintable(QStringLiteral("protected file: ") + failure));
    expect(app.accounts()->protectedStorageUsable() && !app.accounts()->count()
               && app.getMSAClientID().isEmpty(), "vault UI fixture must begin signed-out with no client or stored rows");
    auto* entry = named<QAction>(window, "actionManageAccounts");
    auto* mainMenu = named<QMenu>(window, "accountsMenu");
    auto* menuAction = named<QAction>(window, "actionAccountsButton");
    auto* launchAction = named<QAction>(window, "actionLaunchInstance");
    auto* configStatus = named<QAction>(window, "deepFreezeMsaUnavailable");
    auto* blockedStatus = named<QAction>(window, "deepFreezeAccountStorageUnavailable");
    const auto key = QStringLiteral("MSAClientIDOverride");
    const auto requests = static_cast<deep_freeze_qa::DenyNetwork*>(app.network())->attempts;
    const auto storageDetail = MSALoginDialog::protectedStorageRequiredText();
    const auto synthetic = QUuid::createUuid().toString(QUuid::WithoutBraces);
    app.settings()->set(key, synthetic);
    expect(menuAction->menu() && !blockedStatus->isVisible() && !configStatus->isVisible()
               && !mainMenu->actions().contains(blockedStatus)
               && !menuAction->menu()->actions().contains(blockedStatus)
               && launchAction->toolTip() != storageDetail,
           "a healthy signed-out vault was mislabeled unavailable");
    app.settings()->set(key, QString());
    app.accounts()->setProtectedListFilePath(QString(), false);
    expect(!app.accounts()->loadList() && !app.accounts()->protectedStorageUsable(),
           "blank vault path did not block before opening any system store");
    const auto mainWindowBlocked = [&]() {
        return menuAction->menu()
            && mainMenu->actions().contains(blockedStatus) && menuAction->menu()->actions().contains(blockedStatus)
            && blockedStatus->isVisible() && !blockedStatus->isEnabled() && blockedStatus->toolTip() == storageDetail
            && menuAction->toolTip() == storageDetail && menuAction->statusTip() == storageDetail
            && launchAction->toolTip() == storageDetail && launchAction->statusTip() == storageDetail
            && entry->isVisible() && entry->isEnabled();
    };
    expect(mainWindowBlocked() && configStatus->isVisible() && !configStatus->isEnabled()
               && configStatus->toolTip() == MSALoginDialog::configurationRequiredText()
               && mainMenu->actions().indexOf(blockedStatus) < mainMenu->actions().indexOf(configStatus),
           "storage-first main window keeps distinct client warning and Accounts action");
    observeModal<PageDialog>(window, [&] { entry->trigger(); }, [&](PageDialog& opened) {
        auto* page = opened.findChild<AccountListPage*>();
        expect(page && page->isVisible(), "blocked storage did not open genuine Accounts page");
        auto* noClient = named<QLabel>(*page, "deepFreezeMsaStatus");
        auto* unavailable = named<QLabel>(*page, "deepFreezeAccountStorageStatus");
        auto* add = named<QAction>(*page, "actionAddMicrosoft");
        auto* offline = named<QAction>(*page, "actionAddOffline");
        expect(noClient->isVisible() && unavailable->isVisible()
                   && noClient->text() == MSALoginDialog::configurationRequiredText()
                   && unavailable->text() == MSALoginDialog::protectedStorageRequiredText(),
               "separate client and storage explanations were not both visible");
        app.settings()->set(key, synthetic);
        page->updateButtonStates();
        expect(!app.getMSAClientID().isEmpty() && !noClient->isVisible() && unavailable->isVisible()
                   && add->isVisible() && !add->isEnabled() && !offline->isEnabled()
                   && mainWindowBlocked() && !configStatus->isVisible(),
               "a syntactically valid client bypassed blocked storage or mimicked no-client");
        add->trigger();
        page->on_actionAddMicrosoft_triggered();
        expect(!app.accounts()->count() && QApplication::activeModalWidget() == &opened
                   && static_cast<deep_freeze_qa::DenyNetwork*>(app.network())->attempts == requests,
               "blocked storage opened a sign-in or queued a network operation");
        capture(opened, output.filePath("accounts-storage-blocked.png"));
        opened.reject();
    });
    auto* inst = app.instances()->getInstanceById(idAlpha);
    expect(inst && !app.getMSAClientID().isEmpty() && !app.launch(inst)
               && !inst->isRunning() && !inst->launchController(),
           "blocked storage did not gate Application::launch before a native task");
    LaunchController testController;
    testController.setInstance(inst);
    testController.setParentWidget(&window);
    testController.setLaunchMode(LaunchMode::Normal);
    QSignalSpy failureCount(&testController, &Task::failed);
    testController.start();
    waitFor([&] { return failureCount.count() == 1; }, "controller did not reject protected-storage failure");
    const auto reason = failureCount.constFirst().constFirst().toString();
    app.settings()->set(key, QString());
    expect(reason == MSALoginDialog::protectedStorageRequiredText()
               && static_cast<deep_freeze_qa::DenyNetwork*>(app.network())->attempts == requests
               && !app.accounts()->count() && !QFileInfo::exists(output.filePath("accounts.dpapi"))
               && !QFileInfo::exists(output.filePath("accounts.json")),
           "blocked storage did not fail before native account and game side effects");
    expect(writeNew(output.filePath("protected-ui.ok"), QByteArrayLiteral("blank-namespace-rejected; independent-client-and-storage-status; no-sign-in; no-launch; no-native-DPAPI\n")),
           "blocked UI proof could not be saved");
}
