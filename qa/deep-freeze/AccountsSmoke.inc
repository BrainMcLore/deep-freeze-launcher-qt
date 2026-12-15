// SPDX-License-Identifier: GPL-3.0-only
// Only included by the explicitly instrumented account-facing Windows QA target.
template<typename Dialog, typename Observe>
void observeModal(QWidget& parent, const std::function<void()>& open, Observe&& observe)
{
    std::exception_ptr failure;
    bool seen = false;
    QTimer poll;
    poll.setInterval(12);
    QElapsedTimer clock;
    clock.start();
    QObject::connect(&poll, &QTimer::timeout, &parent, [&] {
        auto* modal = qobject_cast<Dialog*>(QApplication::activeModalWidget());
        if (!modal) {
            if (clock.elapsed() > 3500) poll.stop();
            return;
        }
        seen = true;
        poll.stop();
        try {
            observe(*modal);
        } catch (...) {
            failure = std::current_exception();
            modal->reject();
        }
    });
    poll.start();
    open();
    poll.stop();
    if (failure) std::rethrow_exception(failure);
    expect(seen, "expected real account modal was not shown");
}

void chooseMessage(QWidget& parent, const std::function<void()>& open,
                   const QString& title, QMessageBox::StandardButton button)
{
    observeModal<QMessageBox>(parent, open, [&](QMessageBox& visible) {
        expect(visible.windowTitle() == title, "unexpected account or permission prompt");
        auto* choice = visible.button(button);
        expect(choice && choice->isEnabled(), "account prompt has no expected safe response");
        choice->click();
    });
}

// Test only the actual entry, not a device-code or OAuth exchange. The
// production dialog enqueues its own start before exec(). Consume precisely
// that dialog's queued calls at Show and close it before they can execute.
class DeviceOnlyDialogProbe final : public QObject
{
public:
    explicit DeviceOnlyDialogProbe(QWidget& parent) : m_owner(parent)
    {
        qApp->installEventFilter(this);
    }
    ~DeviceOnlyDialogProbe() override { qApp->removeEventFilter(this); }
    int shown = 0;
    bool genuineDeviceDialog = false;
    bool cancelAvailable = false;

protected:
    bool eventFilter(QObject* object, QEvent* event) override
    {
        auto* dialog = event->type() == QEvent::Show ? qobject_cast<QDialog*>(object) : nullptr;
        if (!dialog || dialog->parentWidget() != &m_owner)
            return false;
        ++shown;
        genuineDeviceDialog = qobject_cast<MSALoginDialog*>(dialog)
            && dialog->objectName() == QStringLiteral("MSALoginDialog");
        if (const auto* buttons = dialog->findChild<QDialogButtonBox*>(QStringLiteral("buttonBox"))) {
            const auto* cancel = buttons->button(QDialogButtonBox::Cancel);
            cancelAvailable = cancel && cancel->isEnabled();
        }
        QCoreApplication::removePostedEvents(dialog, QEvent::MetaCall);
        QCoreApplication::postEvent(dialog, new QCloseEvent(), Qt::HighEventPriority);
        return false;
    }

private:
    QWidget& m_owner;
};

void checkCliAccountEntry()
{
    const QString app = QStringLiteral("deep-freeze-qt-qa");
    const auto parse = [&](const QStringList& suffix) {
        return parseQaLaunchShape(QStringList{app} + suffix);
    };
    expect(!parse({"--launch"}), "--launch missing value did not fail");
    expect(!parse({"--profile"}), "--profile missing value did not fail");
    expect(!parse({"--profile", "qa-placeholder"}), "profile without launch did not fail");
    expect(!parse({"--launch", "", "--profile", "qa-placeholder"}), "profile with empty launch did not fail");
    expect(!parse({"--server", "localhost.invalid"}), "server without launch did not fail");
    // Pure syntax only: no parsing reaches selecting an actual instance,
    // resolving a host, choosing a profile, or dispatching a launch.
    expect(parse({"--launch", "qa-alpha", "--profile", "qa-placeholder"}), "ordinary CLI grammar drifted");
    const auto local = LocalAccountReference::create(); // generated syntax only, never looked up
    expect(parse({"--launch", "qa-alpha", "--local-account-id", local}), "valid local selector syntax was rejected");
    expect(!parse({"--local-account-id", local}), "local selector without --launch was accepted");
    expect(!parse({"--launch", "qa-alpha", "--local-account-id", "qa-not-a-reference"}), "malformed local selector was accepted");
    expect(!parse({"--launch", "qa-alpha", "--local-account-id="}), "explicit empty local selector was accepted");
    expect(!parse({"--launch", "qa-alpha", "--local-account-id", local, "--profile", "qa-placeholder"}),
           "mixed legacy and local account selectors were accepted");
}

void checkApiPage(Application& app, PageContainer& container)
{
    const auto key = QStringLiteral("MSAClientIDOverride");
    const auto generated = QUuid::createUuid().toString(QUuid::WithoutBraces).toLower();
    const auto nil = QUuid{}.toString(QUuid::WithoutBraces);
    expect(app.getMSAClientID().isEmpty(), "unexpected built-in client ID");
    for (const auto& malformed : {QStringLiteral("qa-not-a-uuid"), nil, QStringLiteral("{") + generated + "}",
                                   QString(QChar(0x0430)) + generated.mid(1)}) {
        app.settings()->set(key, malformed);
        expect(app.getMSAClientID().isEmpty(), "invalid client ID was accepted");
    }
    app.settings()->set(key, generated);
    expect(app.getMSAClientID() == generated, "valid synthetic ID disagrees");
    app.settings()->set(key, generated.toUpper());
    expect(app.getMSAClientID() == generated, "client ID did not normalize case");
    app.settings()->set(key, QString());
    expect(app.getMSAClientID().isEmpty(), "transient ID could not be removed");

    expect(container.selectPage("apis"), "original Services settings page unavailable");
    auto* api = dynamic_cast<APIPage*>(container.getPage("apis"));
    expect(api && api->isVisible(), "Services page did not become visible");
    const auto readStatus = [](APIPage& page) {
        expect(!page.findChild<QLineEdit*>(QStringLiteral("msaClientID"))
                   && !page.findChild<QLabel*>(QStringLiteral("msaClientIDError")),
               "Services still exposes a client ID editor");
        const auto* status = named<QLabel>(page, "deepFreezeMsaServiceStatus");
        expect(status->textFormat() == Qt::PlainText && !status->text().isEmpty(),
               "Services sign-in status is missing or not plain text");
        return status->text();
    };
    const auto noId = readStatus(*api);
    const auto bad = QStringLiteral("qa-malformed-only");
    app.settings()->set(key, bad);
    {
        APIPage malformed;
        expect(readStatus(malformed) == noId && app.getMSAClientID().isEmpty()
                   && malformed.apply() && app.settings()->get(key).toString() == bad,
               "readonly Services altered or misrepresented malformed transient ID");
    }
    const auto uppercase = generated.toUpper();
    app.settings()->set(key, uppercase);
    {
        APIPage configured;
        const auto status = readStatus(configured);
        expect(status != noId && !status.contains(generated, Qt::CaseInsensitive)
                   && app.getMSAClientID() == generated && configured.apply()
                   && app.settings()->get(key).toString() == uppercase,
               "configured Services exposed or rewrote the synthetic ID");
    }
    app.settings()->set(key, QString());
    APIPage cleared;
    expect(readStatus(cleared) == noId && app.getMSAClientID().isEmpty(),
           "clearing the synthetic ID did not restore the readonly unconfigured status");
}

void checkSignedOut(Application& app, MainWindow& window)
{
    auto* inst = app.instances()->getInstanceById(idAlpha);
    expect(inst && !inst->isRunning() && !inst->launchController(), "launch fixture not idle");
    expect(!app.accounts()->defaultAccount() && !app.accounts()->anyAccountIsValid(), "synthetic account eligibility leaked");
    expect(app.getMSAClientID().isEmpty() && inst->canLaunch(), "signed-out fixture is not a launchable local shape without ID");
    const auto before = static_cast<deep_freeze_qa::DenyNetwork*>(app.network())->attempts;
    expect(!app.launch(inst) && !inst->isRunning() && !inst->launchController(),
           "application queued the signed-out launch before enforcing eligibility");
    LaunchController testController;
    testController.setInstance(inst);
    testController.setParentWidget(&window);
    testController.setLaunchMode(LaunchMode::Normal);
    QSignalSpy failure(&testController, &Task::failed);
    QSignalSpy success(&testController, &Task::succeeded);
    testController.start(); // the real early entry, not Application::launch scheduling.
    waitFor([&] { return failure.count() == 1; }, "no-client launch did not fail before mutating runtime");
    const auto error = failure.constFirst().constFirst().toString();
    expect(error == MSALoginDialog::configurationRequiredText(), "launch did not raise the shared missing-client reason");
    expect(success.isEmpty() && !inst->isRunning() && !inst->launchController() && !QApplication::activeModalWidget(),
           "signed-out launched a task/window or offered a demo fallback");
    expect(static_cast<deep_freeze_qa::DenyNetwork*>(app.network())->attempts == before,
           "signed-out launch contacted the network even in QA");

    // A valid-format random QA identifier is not OAuth approval. With
    // nobody signed in the existing account-required prompt can only be
    // refused here. The test never selects a login method or demo.
    auto* settings = app.settings();
    const auto key = QStringLiteral("MSAClientIDOverride");
    settings->set(key, QUuid::createUuid().toString(QUuid::WithoutBraces));
    expect(!app.getMSAClientID().isEmpty() && !app.accounts()->count(), "configured no-account fixture invalid");
    LaunchController missingAccount;
    missingAccount.setInstance(inst);
    missingAccount.setParentWidget(&window);
    missingAccount.setLaunchMode(LaunchMode::Normal);
    QSignalSpy cancelled(&missingAccount, &Task::aborted);
    QSignalSpy finished(&missingAccount, &Task::succeeded);
    chooseMessage(window, [&] { missingAccount.start(); }, LaunchController::tr("No Accounts"), QMessageBox::No);
    waitFor([&] { return cancelled.count() == 1; }, "declining sign-in did not abort instead of demo");
    settings->set(key, QString());
    expect(app.getMSAClientID().isEmpty() && finished.isEmpty() && !inst->isRunning()
               && !inst->launchController() && !QApplication::activeModalWidget()
               && static_cast<deep_freeze_qa::DenyNetwork*>(app.network())->attempts == before,
           "declining sign-in queued a runtime or network operation");
}

void checkAccountStorage(const QDir& output)
{
    // An isolated AccountList, never APPLICATION->accounts(): the launcher
    // itself has no credential filename, no autosave and no refresh queue.
    expect(output.mkdir("account-storage-cases"), "account path fixture already exists");
    const QDir sandbox(output.filePath("account-storage-cases"));
    expect(sandbox.mkdir("occupied.json"), "could not prepare directory collision fixture");
    const auto occupied = sandbox.filePath("occupied.json");
    const auto marker = QDir(occupied).filePath("sentinel.txt");
    const auto payload = QByteArrayLiteral("unrelated synthetic file must survive");
    expect(writeNew(marker, payload), "could not prepare synthetic marker");
    AccountList writer;
    writer.setListFilePath(occupied);
    expect(!writer.loadList() && !writer.saveList(), "directory unexpectedly read or replaced as accounts file");
    expect(QFileInfo(occupied).isDir() && readSmall(marker) == payload,
           "directory collision damaged unrelated test data");

    const auto path = sandbox.filePath("empty-list.json");
    writer.setListFilePath(path);
    expect(!QFileInfo::exists(path) && writer.saveList(), "new empty isolated account list could not save");
    const auto bytes = readSmall(path);
    const auto data = QJsonDocument::fromJson(bytes).object();
    const auto rows = data.value("accounts");
    expect(data.value("formatVersion").toInt() == 3 && rows.isArray() && rows.toArray().isEmpty(),
           "empty account list unexpectedly persisted identity data");
    AccountList reader;
    reader.setListFilePath(path);
    expect(reader.loadList() && reader.count() == 0 && !reader.defaultAccount() && !reader.isActive()
               && readSmall(path) == bytes && readSmall(marker) == payload,
           "local empty account-list roundtrip failed or touched another record");
}

void checkAccounts(Application& app, MainWindow& window, const QDir& output)
{
    checkCliAccountEntry();
    checkAccountStorage(output);
    expect(runAuthPolicySmoke(), "synthetic auth policy fixtures failed");
    expect(Net::hasProviderHttpsOrigin(QUrl(QStringLiteral("https://provider.invalid/a")))
               && Net::hasProviderHttpsOrigin(QUrl(QStringLiteral("https://provider.invalid:443/a")))
               && !Net::hasProviderHttpsOrigin(QUrl(QStringLiteral("http://provider.invalid/a")))
               && !Net::hasProviderHttpsOrigin(QUrl(QStringLiteral("https://qa@provider.invalid/a")))
               && !Net::hasProviderHttpsOrigin(QUrl(QStringLiteral("https://provider.invalid:8080/a")))
               && !Net::hasProviderHttpsOrigin(QUrl(QStringLiteral("https://provider.invalid/a#qa"))),
           "provider URLs accepted a non-HTTPS, user-info, port or fragment variant");
    QString loaderFailure;
    expect(deep_freeze_qa::verifyLoaderPairs(&loaderFailure),
           qPrintable(QStringLiteral("loader pairing: ") + loaderFailure));
    expect(app.getMSAClientID().isEmpty() && app.accounts()->count() == 0 && !app.accounts()->defaultAccount()
               && !app.accounts()->anyAccountIsValid(),
           "new synthetic session does not start signed-out");
    auto* menuButton = named<QToolButton>(window, "deepFreezeAccount");
    auto* menuAnchor = named<QAction>(window, "actionAccountsButton");
    expect(menuButton->defaultAction() == menuAnchor && menuAnchor->menu(), "account affordance is not backed by Prism's menu");
    auto* entry = named<QAction>(window, "actionManageAccounts");
    expect(menuAnchor->menu()->actions().contains(entry) && entry->isVisible() && entry->isEnabled(),
           "native Manage Accounts route not available");
    auto* indicator = named<QAction>(window, "deepFreezeMsaUnavailable");
    expect(menuAnchor->menu()->actions().contains(indicator) && !indicator->isEnabled()
               && indicator->toolTip() == MSALoginDialog::configurationRequiredText(),
           "account menu is missing its noninteractive configuration explanation");

    const auto before = static_cast<deep_freeze_qa::DenyNetwork*>(app.network())->attempts;
    observeModal<PageDialog>(window, [&] { entry->trigger(); }, [&](PageDialog& opened) {
        auto* page = opened.findChild<AccountListPage*>();
        auto* container = opened.findChild<PageContainer*>();
        expect(page && page->isVisible() && container, "original accounts page not displayed by native action");
        auto* view = named<QTreeView>(*page, "listView");
        auto* add = named<QAction>(*page, "actionAddMicrosoft");
        auto* status = named<QLabel>(*page, "deepFreezeMsaStatus");
        auto* noDefault = named<QAction>(*page, "actionNoDefault");
        auto* defaultAction = named<QAction>(*page, "actionSetDefault");
        auto* remove = named<QAction>(*page, "actionRemove");
        expect(view->model() == app.accounts() && view->model()->rowCount() == 0 && !view->selectionModel()->hasSelection(),
               "signed-out model contains a phantom row");
        expect(add->isVisible() && !add->isEnabled() && status->isVisible()
                   && status->text() == MSALoginDialog::configurationRequiredText(),
               "sign-in is not visibly disabled with an explicit reason");
        expect(!defaultAction->isEnabled() && !remove->isEnabled() && noDefault->isChecked(),
               "signed-out default/remove actions unexpectedly enabled");
        add->trigger();
        page->on_actionAddMicrosoft_triggered(); // fail-closed even for a stale direct slot call
        expect(app.accounts()->count() == 0 && QApplication::activeModalWidget() == &opened,
               "unconfigured Add Microsoft opened a flow or populated accounts");
        expect(static_cast<deep_freeze_qa::DenyNetwork*>(app.network())->attempts == before,
               "unconfigured Microsoft entry reached a network request");
        chooseMessage(*page, [&] { named<QAction>(*page, "actionAddOffline")->trigger(); },
                      AccountListPage::tr("Error"), QMessageBox::Ok);
        expect(app.accounts()->count() == 0 && !app.accounts()->anyAccountIsValid(), "offline entry conferred ownership");
        capture(opened, output.filePath("accounts-no-client.png"));

        // Deliberately incomplete, memory-only MSA records. Set only display strings,
        // never entitlement, profile ID, token, active state or an account filename.
        const auto one = MinecraftAccount::createBlankMSA();
        const auto two = MinecraftAccount::createBlankMSA();
        one->accountData()->minecraftProfile.name = QStringLiteral("QA display A");
        two->accountData()->minecraftProfile.name = QStringLiteral("QA display B");
        expect(!one->hasProfile() && !two->hasProfile() && !one->ownsMinecraft() && !two->ownsMinecraft(),
               "account-list fixture must not imply a verified/licensed Minecraft profile");
        app.accounts()->addAccount(one);
        app.accounts()->addAccount(two);
        expect(view->model()->rowCount() == 2 && !app.accounts()->defaultAccount(), "list fabricated a default");
        clickItem(*view, view->model()->index(1, AccountList::ProfileNameColumn));
        expect(defaultAction->isEnabled() && remove->isEnabled(), "selected test row actions not enabled");
        defaultAction->trigger();
        expect(app.accounts()->defaultAccount() == two && !noDefault->isChecked(), "wrong default row");
        noDefault->trigger();
        expect(!app.accounts()->defaultAccount() && noDefault->isChecked(), "default clear not propagated");
        defaultAction->trigger();
        chooseMessage(*page, [&] { remove->trigger(); }, AccountListPage::tr("Remove account?"), QMessageBox::No);
        expect(app.accounts()->count() == 2 && app.accounts()->defaultAccount() == two, "cancel removed or changed default");
        chooseMessage(*page, [&] { remove->trigger(); }, AccountListPage::tr("Remove account?"), QMessageBox::Yes);
        expect(app.accounts()->count() == 1 && app.accounts()->at(0) == one && !app.accounts()->defaultAccount(),
               "removal changed the wrong row or left a default");
        clickItem(*view, view->model()->index(0, AccountList::ProfileNameColumn));
        chooseMessage(*page, [&] { remove->trigger(); }, AccountListPage::tr("Remove account?"), QMessageBox::Yes);
        expect(!app.accounts()->count() && noDefault->isChecked() && !app.accounts()->anyAccountIsValid(),
               "closing test accounts left state behind");

        // A temporary test-only UUID is validated in settings, but never passed to login
        // or a network client. Reset it before closing this restricted QA dialog.
        checkApiPage(app, *container);
        expect(container->selectPage("accounts"), "could not return to native Accounts page");
        const auto key = QStringLiteral("MSAClientIDOverride");
        app.settings()->set(key, QUuid::createUuid().toString(QUuid::WithoutBraces));
        expect(add->isEnabled() && !status->isVisible() && app.accounts()->count() == 0,
               "configured-but-signed-out device entry unavailable");
        {
            DeviceOnlyDialogProbe probe(*page);
            add->trigger();
            expect(probe.shown == 1 && probe.genuineDeviceDialog && probe.cancelAvailable,
                   "device-only entry did not open the single native dialog with Cancel");
        }
        app.settings()->set(key, QString());
        expect(!add->isEnabled() && status->isVisible() && app.accounts()->count() == 0
                   && static_cast<deep_freeze_qa::DenyNetwork*>(app.network())->attempts == before,
               "cancelled device dialog started OAuth or left a profile");
        opened.reject();
    });
    expect(static_cast<deep_freeze_qa::DenyNetwork*>(app.network())->attempts == before,
           "account dialog or Services changes initiated an unexpected request");
    checkSignedOut(app, window);
    expect(!QFileInfo::exists(output.filePath("accounts.json")), "synthetic account written to a credential file");
    expect(writeNew(output.filePath("accounts.ok"), QByteArrayLiteral("entry; no-client; no-flow; ownership-negative; auth-policy; provider-origin; loader-pairs; memory-list-default-remove; services-readonly; device-modal-cancel-before-auth; no-account-cancel; launch-preflight; CLI-shape; account-storage\n")),
           "account proof could not be recorded");
}
