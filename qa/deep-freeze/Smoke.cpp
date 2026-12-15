// SPDX-License-Identifier: GPL-3.0-only
// Genuine Qt Widgets and real core models, synthetic descriptors, no launcher credentials.
#include "QaBootstrap.h"

#include <QAction>
#include <QApplication>
#include <QBuffer>
#include <QComboBox>
#include <QElapsedTimer>
#include <QItemSelectionModel>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include <QLineEdit>
#include <QLabel>
#include <QScrollBar>
#include <QMenu>
#include <QScreen>
#include <QStatusBar>
#include <QTest>
#include <QToolBar>
#include <QToolButton>
#include <QTreeView>
#include <algorithm>
#include <functional>
#include <stdexcept>

#include "Application.h"
#include "InstanceList.h"
#include "settings/SettingsObject.h"
#include "ui/InstanceWindow.h"
#include "ui/MainWindow.h"
#include "ui/instanceview/InstanceView.h"
#include "ui/pages/instance/ModFolderPage.h"
#ifdef DEEP_FREEZE_QA_ACCOUNTS
#include <QCloseEvent>
#include <QCommandLineParser>
#include <QDialogButtonBox>
#include <QMessageBox>
#include <QPushButton>
#include <QSignalSpy>
#include <QUuid>
#include <exception>
#include "BuildConfig.h"
#include "LaunchController.h"
#include "minecraft/auth/MinecraftAccount.h"
#include "minecraft/MinecraftInstance.h"
#include "ui/dialogs/MSALoginDialog.h"
#include "ui/pagedialog/PageDialog.h"
#include "ui/pages/global/AccountListPage.h"
#include "ui/pages/global/APIPage.h"
#include "ui/widgets/PageContainer.h"
#include "AuthPolicySmoke.h"
#include "net/ApiHeaderProxy.h"
#include "LoaderPairSmoke.h"
#include "QaCommandline.inc"
#ifdef DEEP_FREEZE_QA_PROTECTED_STORAGE
#include "QaVaultSmoke.h"
#endif
#endif
#ifdef DEEP_FREEZE_QA_EXTENDED
#include "QaFtbFixture.h"
#include "minecraft/MinecraftInstance.h"
#include "ui/dialogs/NewInstanceDialog.h"
#include "ui/pages/modplatform/import_ftb/ListModel.h"
#include "ui/themes/ITheme.h"
#include "ui/themes/ThemeManager.h"
#include "ui/widgets/PageContainer.h"
#endif

#ifdef DEEP_FREEZE_QA_PACK_SEED
#include "QaPackSeedSmoke.h"
#endif

namespace {
using deep_freeze_qa::writeNew;
const auto idAlpha = QStringLiteral("qa-alpha");
const auto idBeta = QStringLiteral("qa-beta");
const auto idDelta = QStringLiteral("qa-delta");
const std::pair<const char*, const char*> profiles[]{
    {"qa-alpha", "Frostwork"},
    {"qa-beta", "QA qa-beta"},
    {"qa-gamma", "Creative Workshop"},
    {"qa-delta", "Deep Freeze"},
    {"qa-epsilon", "Performance Lab"},
    {"qa-zeta", "Frozen Coast"},
    {"qa-eta", "Vanilla Workshop"},
};
const auto initialMeta = QByteArrayLiteral(R"({"formatVersion":1,"components":[{"uid":"net.minecraft","version":"1.21.1","important":true},{"uid":"net.fabricmc.fabric-loader","version":"0.16.0"}]})");

void expect(bool success, const char* message)
{
    if (!success)
        throw std::runtime_error(message);
}

template<typename T> T* named(const QObject& parent, const char* identifier)
{
    auto* value = parent.findChild<T*>(QString::fromLatin1(identifier));
    expect(value != nullptr, identifier);
    return value;
}

void waitFor(const std::function<bool()>& ready, const char* fail)
{
    QElapsedTimer elapsed;
    elapsed.start();
    while (!ready() && elapsed.elapsed() < 4000)
        QTest::qWait(15);
    expect(ready(), fail);
}

void clickItem(QAbstractItemView& view, const QModelIndex& idx)
{
    expect(idx.isValid(), "invalid synthetic selection target");
    view.scrollTo(idx);
    QTest::qWait(25);
    const auto rectangle = view.visualRect(idx).intersected(view.viewport()->rect());
    expect(rectangle.isValid() && view.indexAt(rectangle.center()) == idx, "selection target is clipped or covered");
    QTest::mouseClick(view.viewport(), Qt::LeftButton, {}, rectangle.center());
    QTest::qWait(25);
}

QModelIndex rowFor(const InstanceView& view, const QString& id)
{
    const auto* model = view.model();
    for (int row = 0; row < model->rowCount(); ++row) {
        const auto idx = model->index(row, 0);
        if (idx.data(InstanceList::InstanceIDRole).toString() == id)
            return idx;
    }
    return {};
}

void capture(QWidget& widget, const QString& path)
{
    widget.ensurePolished();
    const auto pix = widget.grab();
    expect(!pix.isNull(), "could not capture real widget");
    QByteArray png;
    QBuffer buffer(&png);
    expect(buffer.open(QIODevice::WriteOnly) && pix.save(&buffer, "PNG"), "Qt PNG failed");
    expect(writeNew(path, png), "cannot create new PNG");
}

QByteArray readSmall(const QString& path)
{
    QFile f(path);
    expect(f.open(QIODevice::ReadOnly), "missing synthetic file");
    auto data = f.read(16385);
    expect(data.size() <= 16384, "unexpected file size in synthetic fixture");
    return data;
}

InstanceWindow* editor()
{
    for (auto* widget : QApplication::topLevelWidgets()) {
        auto* instance = qobject_cast<InstanceWindow*>(widget);
        if (instance && instance->isVisible())
            return instance;
    }
    return nullptr;
}

bool windowAt(QWidget& win, const QSize& size, bool strict = true)
{
    win.show();
    win.resize(size);
    QTest::qWait(80);
    const auto minimum = win.minimumSizeHint();
    qWarning("Qt QA viewport: want=%dx%d actual=%dx%d minimum=%dx%d",
             size.width(), size.height(), win.width(), win.height(), minimum.width(), minimum.height());
    const bool fits = win.isVisible() && win.size() == size;
    expect(!strict || fits, "layout cannot fit requested viewport");
    expect(win.isVisible(), "offscreen Qt window not visible to Qt");
    return fits;
}

void checkMods(Application& app, MainWindow& window, const QDir& output)
{
    // Upstream Ctrl+I, not a synthetic QAction replacement.
    expect(named<QAction>(window, "actionEditInstance")->isEnabled(), "editor action disabled");
    window.activateWindow();
    QTest::keyClick(&window, Qt::Key_I, Qt::ControlModifier);
    waitFor([] { return editor(); }, "Ctrl+I did not open the native editor");
    auto* editing = editor();
    expect(app.instances()->getInstanceById(idAlpha) != nullptr, "missing fixture");
    expect(editing->selectPage("mods"), "original Mods page unreachable");
    windowAt(*editing, QSize(1200, 800));
    ModFolderPage* page = nullptr;
    for (auto* candidate : editing->findChildren<ModFolderPage*>()) {
        if (candidate->isVisible() && candidate->id() == QStringLiteral("mods"))
            page = candidate;
    }
    expect(page, "native ModFolderPage not visible");
    auto* table = named<QTreeView>(*page, "treeView");
    auto* filter = named<QLineEdit>(*page, "filterEdit");
    waitFor([&] { return table->model() && table->model()->rowCount() == 3; }, "synthetic mod list did not populate");
    expect(table->model()->columnCount() == 13 && !table->isColumnHidden(0) && !table->isColumnHidden(1),
           "lost mandatory active/name columns");
    filter->setFocus();
    QTest::keyClicks(filter, "Amber");
    waitFor([&] { return table->model()->rowCount() == 1; }, "mod filter is not wired");
    const auto row = table->model()->index(0, 1);
    clickItem(*table, row);
    expect(table->selectionModel()->hasSelection(), "native mod row not selected");
    auto* disable = named<QAction>(*page, "actionDisableItem");
    auto* enable = named<QAction>(*page, "actionEnableItem");
    const auto original = output.filePath("instances/qa-alpha/minecraft/mods/amber.jar");
    const auto disabled = original + QStringLiteral(".disabled");
    const auto contents = readSmall(original);
    expect(disable->isEnabled(), "disable action not available for active synthetic JAR");
    disable->trigger();
    waitFor([&] { return !QFileInfo::exists(original) && QFileInfo::exists(disabled); }, "disable did not move local JAR");
    expect(readSmall(disabled) == contents, "disable changed fixture bytes");
    waitFor([&] { return table->model()->rowCount() == 1; }, "lost filtered disabled row");
    clickItem(*table, table->model()->index(0, 1));
    expect(enable->isEnabled(), "enable action not available for disabled synthetic JAR");
    enable->trigger();
    waitFor([&] { return QFileInfo::exists(original) && !QFileInfo::exists(disabled); }, "enable did not restore local JAR");
    expect(readSmall(original) == contents, "enable changed fixture bytes");
    // Pure UI state reset, not a package or installed resource selection.
    filter->clear();
    waitFor([&] { return table->model()->rowCount() == 3; }, "failed reset of native mod filter");
    clickItem(*table, table->model()->index(0, 1));
    capture(*editing, output.filePath("mods-1200x800.png"));
    editing->close();
    QTest::qWait(40);
}
#ifdef DEEP_FREEZE_QA_EXTENDED
#include "ExtendedSmoke.inc"
#endif
#ifdef DEEP_FREEZE_QA_ACCOUNTS
#include "AccountsSmoke.inc"
#ifdef DEEP_FREEZE_QA_PROTECTED_STORAGE
#include "ProtectedVaultUi.inc"
#endif
#endif
}

bool deep_freeze_qa::createFixtures(const QString& root)
{
    QDir dir(root);
    for (const auto& [leaf, title] : profiles) {
        const auto prefix = QStringLiteral("instances/") + QString::fromLatin1(leaf);
        if (!dir.mkpath(prefix + QStringLiteral("/minecraft/mods"))
            || !writeNew(dir.filePath(prefix + QStringLiteral("/instance.cfg")),
                         QByteArrayLiteral("InstanceType=OneSix\niconKey=default\nname=") + title + '\n')
            || !writeNew(dir.filePath(prefix + QStringLiteral("/mmc-pack.json")), initialMeta))
            return false;
    }
    // Generated ZIP records containing only inert Fabric JSON descriptors.
    // No class files, executable content, private identifiers or assets.
    const auto mods = dir.filePath(QStringLiteral("instances/qa-alpha/minecraft/mods/"));
    const std::pair<const char*, const char*> zips[] = {
        {"amber.jar", "UEsDBBQAAAAAAAAAIQB3GAXYoQAAAKEAAAAPAAAAZmFicmljLm1vZC5qc29ueyJzY2hlbWFWZXJzaW9uIjogMSwgImlkIjogInFhX2FtYmVyIiwgInZlcnNpb24iOiAiMS4wLjAiLCAibmFtZSI6ICJRQSBBbWJlciIsICJkZXNjcmlwdGlvbiI6ICJTeW50aGV0aWMgdGVzdCBtZXRhZGF0YSIsICJhdXRob3JzIjogWyJRQSJdLCAibGljZW5zZSI6ICJDQzAtMS4wIn1QSwECFAAUAAAAAAAAACEAdxgF2KEAAAChAAAADwAAAAAAAAAAAAAAgAEAAAAAZmFicmljLm1vZC5qc29uUEsFBgAAAAABAAEAPQAAAM4AAAAAAA=="},
        {"fir.jar", "UEsDBBQAAAAAAAAAIQBTvhMinQAAAJ0AAAAPAAAAZmFicmljLm1vZC5qc29ueyJzY2hlbWFWZXJzaW9uIjogMSwgImlkIjogInFhX2ZpciIsICJ2ZXJzaW9uIjogIjEuMC4wIiwgIm5hbWUiOiAiUUEgRmlyIiwgImRlc2NyaXB0aW9uIjogIlN5bnRoZXRpYyB0ZXN0IG1ldGFkYXRhIiwgImF1dGhvcnMiOiBbIlFBIl0sICJsaWNlbnNlIjogIkNDMC0xLjAifVBLAQIUABQAAAAAAAAAIQBTvhMinQAAAJ0AAAAPAAAAAAAAAAAAAACAAQAAAABmYWJyaWMubW9kLmpzb25QSwUGAAAAAAEAAQA9AAAAygAAAAAA"},
        {"snow.jar.disabled", "UEsDBBQAAAAAAAAAIQC8rFnXnwAAAJ8AAAAPAAAAZmFicmljLm1vZC5qc29ueyJzY2hlbWFWZXJzaW9uIjogMSwgImlkIjogInFhX3Nub3ciLCAidmVyc2lvbiI6ICIxLjAuMCIsICJuYW1lIjogIlFBIFNub3ciLCAiZGVzY3JpcHRpb24iOiAiU3ludGhldGljIHRlc3QgbWV0YWRhdGEiLCAiYXV0aG9ycyI6IFsiUUEiXSwgImxpY2Vuc2UiOiAiQ0MwLTEuMCJ9UEsBAhQAFAAAAAAAAAAhALysWdefAAAAnwAAAA8AAAAAAAAAAAAAAIABAAAAAGZhYnJpYy5tb2QuanNvblBLBQYAAAAAAQABAD0AAADMAAAAAAA="},
    };
    return std::ranges::all_of(zips, [&mods](const auto& fixture) {
        return writeNew(mods + QString::fromLatin1(fixture.first), QByteArray::fromBase64(fixture.second));
    });
}

int runDeepFreezeSmoke(Application& app, const QString& privateOutput)
{
    try {
        expect(app.platformName() == QStringLiteral("offscreen"), "no offscreen platform");
        expect(app.instances()->rowCount() == std::ssize(profiles), "unexpected non-synthetic instances");
        expect(app.accounts() && !app.updaterEnabled(), "isolated models not initialized");
        for (const auto& [leaf, title] : profiles) {
            const QString id = QString::fromLatin1(leaf);
            app.instances()->setInstanceGroup(id, id == idBeta ? QStringLiteral("QA Utility") : QStringLiteral("QA Fabric"));
        }
        app.settings()->set("SelectedInstance", idDelta);
        QDir output(privateOutput);
        MainWindow window;
        const bool compactFit = windowAt(window, QSize(800, 600), false);
        const auto compact = window.size();
        const auto compactMinimum = window.minimumSizeHint();
        capture(window, output.filePath("main-compact.png"));
        const QByteArray compactStatus = compactFit ? "yes" : "no";
        expect(writeNew(output.filePath("compact.txt"), compactStatus + " "
                        + QByteArray::number(compact.width()) + "x" + QByteArray::number(compact.height())
                        + " minimum " + QByteArray::number(compactMinimum.width()) + "x"
                        + QByteArray::number(compactMinimum.height()) + "\n"),
               "could not record compact viewport");
        if (const auto* screen = window.screen()) {
            const auto avail = screen->availableGeometry().size();
            qWarning("Qt QA availableScreen: %dx%d", avail.width(), avail.height());
        }
        for (const auto* name : {"deepFreezeHeader", "deepFreezeHeroActions", "deepFreezeControls"}) {
            if (const auto* widget = window.findChild<QWidget*>(QString::fromLatin1(name))) {
                const auto hint = widget->minimumSizeHint();
                qWarning("Qt QA hint: %s %dx%d", name, hint.width(), hint.height());
            }
        }
        auto* view = window.findChild<InstanceView*>();
        expect(view && view->model() && view->selectionMode() == QAbstractItemView::SingleSelection,
               "lost native single-selection instance view");
        const QString selectedKey("SelectedInstance");
        const auto selected = [&]() { return app.settings()->get(selectedKey).toString(); };
        // Same model->selectionChanged->native action graph as the deployed launcher.
        for (const auto& id : {idBeta, idAlpha}) {
            clickItem(*view, rowFor(*view, id));
            expect(selected() == id && view->selectionModel()->selectedIndexes().size() == 1,
                   "instance click not propagated to persistent selection");
        }
        auto* bar = named<QStatusBar>(window, "statusBar");
        auto* status = named<QAction>(window, "actionToggleStatusBar");
        const bool showing = bar->isVisible();
        status->trigger();
        expect(bar->isVisible() != showing && app.settings()->get("StatusBarVisible").toBool() != showing,
               "original toggle-status action disconnected");
        status->trigger();
        expect(bar->isVisible() == showing, "status toggle not reversible");
        auto* toolbar = named<QToolBar>(window, "mainToolBar");
        auto* lock = named<QAction>(window, "actionLockToolbars");
        const bool movable = toolbar->isMovable();
        lock->trigger();
        expect(toolbar->isMovable() != movable && app.settings()->get("ToolbarsLocked").toBool() == movable,
               "original toolbar lock disconnected");
        lock->trigger();
        expect(toolbar->isMovable() == movable, "toolbar lock not reversible");
        // The supplement delegates to the original actions/menus rather
        // than creating disconnected imitations.
        auto* menuButton = named<QToolButton>(window, "deepFreezeMore");
        auto* settingsButton = named<QToolButton>(window, "deepFreezeNavSettings");
        expect(menuButton->menu() && menuButton->menu()->actions().contains(named<QMenu>(window, "fileMenu")->menuAction()),
               "toolbar no longer exposes original File actions");
        expect(settingsButton->defaultAction() == named<QAction>(window, "actionSettings"),
               "settings navigation no longer shares the original QAction");
        auto* search = named<QLineEdit>(window, "deepFreezeSearch");
        expect(search->isVisible(), "Deep Freeze search field not visible");
        window.activateWindow();
        view->setFocus();
        QTest::keyClick(&window, Qt::Key_F, Qt::ControlModifier);
        waitFor([&] { return search->hasFocus(); }, "Ctrl+F failed to focus native library search");
        QTest::keyClicks(search, "qa-beta");
        waitFor([&] { return view->model()->rowCount() == 1 && rowFor(*view, idBeta).isValid(); },
                "library search not applied to original proxy");
        search->clear();
        waitFor([&] { return view->model()->rowCount() == std::ssize(profiles); }, "library search reset failed");
        clickItem(*view, rowFor(*view, idAlpha));
        expect(selected() == idAlpha, "filter reset did not permit selecting original profile again");
        windowAt(window, QSize(1200, 800));
        clickItem(*view, rowFor(*view, idDelta));
        expect(selected() == idDelta, "synthetic hero did not bind to chosen profile");
        view->verticalScrollBar()->setValue(0);
        capture(window, output.filePath("main-1200x800.png"));
        clickItem(*view, rowFor(*view, idAlpha));
        expect(selected() == idAlpha, "synthetic mods fixture was not selected");
#ifdef DEEP_FREEZE_QA_EXTENDED
        const auto* meta = named<QLabel>(window, "deepFreezeHeroMeta");
        expect(meta->text().contains(QStringLiteral("1.21.1")) && meta->text().contains(QStringLiteral("0.16.0")),
               "hero did not recover both explicit profile pins offline");
#endif
        checkMods(app, window, output);
#ifdef DEEP_FREEZE_QA_EXTENDED
        checkExtended(app, window, output);
        expect(writeNew(output.filePath("extended.ok"), QByteArrayLiteral("grid-list; group; mods; themes; import-page; ftb-lazy; manual-path\n")),
               "failed to record extended QA result");
#endif
#ifdef DEEP_FREEZE_QA_ACCOUNTS
        checkAccounts(app, window, output);
#ifdef DEEP_FREEZE_QA_PROTECTED_STORAGE
        checkProtectedVault(app, window, output);
#endif
#endif
#ifdef DEEP_FREEZE_QA_PACK_SEED
        QString packError;
        const auto* denyPackNetwork = dynamic_cast<const deep_freeze_qa::DenyNetwork*>(app.network());
        expect(denyPackNetwork != nullptr, "pack seed missing deny-network fixture");
        const auto priorPackAttempts = denyPackNetwork->attempts;
        if (!deep_freeze_qa::runPackSeedSmoke(app, output, packError))
            throw std::runtime_error(packError.toStdString());
        expect(priorPackAttempts == denyPackNetwork->attempts, "pack seed attempted a request");
#endif
        expect(!QFileInfo::exists(output.filePath("accounts.json")), "unexpected accounts file");
        const auto originalPack = QJsonDocument::fromJson(initialMeta);
        const auto bytes = readSmall(output.filePath("instances/qa-alpha/mmc-pack.json"));
        const auto finalPack = QJsonDocument::fromJson(bytes);
        const bool faithfulSerialization = bytes == initialMeta
            || bytes == originalPack.toJson(QJsonDocument::Indented)
            || bytes == originalPack.toJson(QJsonDocument::Compact);
        // The native serializer may pretty-print, but may not alter the
        // selected version, loader, flags, settings, or any component fields.
        expect(faithfulSerialization && originalPack.isObject() && finalPack.isObject() && finalPack == originalPack,
               "unexpected instance profile mutation");
        expect(writeNew(output.filePath("smoke.ok"), QByteArrayLiteral("main-select; status; lock; native-actions; Ctrl+F; Ctrl+I; mods-filter; disable-enable\n")),
               "failed to record QA result");
        return 0;
    } catch (const std::exception& failure) {
        qCritical("Qt QA failed: %s", failure.what());
        return 1;
    }
}
