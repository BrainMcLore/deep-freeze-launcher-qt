// SPDX-License-Identifier: GPL-3.0-only
// Included only for the explicitly instrumented extended QA target.
void checkExtended(Application& app, MainWindow& window, const QDir& output)
{
    auto* view = window.findChild<InstanceView*>();
    auto* list = named<QToolButton>(window, "deepFreezeList");
    auto* grid = named<QToolButton>(window, "deepFreezeGrid");
    auto* group = named<QComboBox>(window, "deepFreezeGroup");
    expect(list->isVisible() && grid->isVisible(), "compact library controls not reachable");
    QTest::mouseClick(list, Qt::LeftButton);
    expect(list->isChecked() && app.settings()->get("DeepFreezeCompactLibrary").toBool(),
           "list control did not change persisted mode");
    QTest::mouseClick(grid, Qt::LeftButton);
    expect(grid->isChecked() && !app.settings()->get("DeepFreezeCompactLibrary").toBool(),
           "grid control did not restore persisted mode");
    const int filtered = group->findData(QStringLiteral("QA Utility"));
    expect(filtered > 0, "missing second synthetic group");
    group->setCurrentIndex(filtered);
    waitFor([&] { return view->model()->rowCount() == 1 && rowFor(*view, idBeta).isValid(); },
            "group button did not filter the source proxy");
    clickItem(*view, rowFor(*view, idBeta));
    expect(app.settings()->get("SelectedInstance").toString() == idBeta, "invalid selected group ID");
    group->setCurrentIndex(0);
    waitFor([&] { return view->model()->rowCount() == std::ssize(profiles); }, "group clear did not restore model");

    clickItem(*view, rowFor(*view, idAlpha));
    auto* mods = named<QToolButton>(window, "deepFreezeMods");
    expect(mods->isVisible() && mods->isEnabled(), "selected instance Mods button not available");
    QTest::mouseClick(mods, Qt::LeftButton);
    waitFor([] { return editor(); }, "Mods button did not open a native editor");
    expect(app.instances()->getInstanceById(idAlpha)->window() == editor(), "Mods button opened wrong instance");
    const auto pages = editor()->findChildren<ModFolderPage*>();
    expect(std::ranges::any_of(pages, [](auto* pg) { return pg->isVisible() && pg->id() == QStringLiteral("mods"); }),
           "Mods button did not activate original native page");
    editor()->close();
    QTest::qWait(35);

    const auto theme = QStringLiteral("deep-freeze");
    auto* original = named<QAction>(window, "actionChangeTheme");
    expect(original->menu(), "original theme menu detached");
    auto toggle = [&](const QString& id) {
        ITheme* style = nullptr;
        for (auto* candidate : app.themeManager()->getValidApplicationThemes()) {
            if (candidate->id() == id) style = candidate;
        }
        expect(style, "known built-in theme missing");
        QAction* choice = nullptr;
        for (auto* item : original->menu()->actions()) {
            if (item->text() == style->name()) choice = item;
        }
        expect(choice && choice->isEnabled(), "built-in theme action not available");
        choice->trigger();
        QTest::qWait(25);
        expect(app.settings()->get("ApplicationTheme").toString() == id, "native theme action did not persist selection");
    };
    toggle(QStringLiteral("dark"));
    toggle(theme);

    // In this distinct target only, the original FTB parser gets a
    // QA-controlled home via its one-expression shadow substitution.
    expect(app.settings()->get("FTBAppInstancesPath").toString().isEmpty(), "nonempty FTB override");
    expect(qaPrepareFtb(output.absolutePath(), "A"), "could not prepare first synthetic FTBA location");
    expect(qaFtbRejectsEscape(), "FTBA confinement did not reject synthetic outside path");
    NewInstanceDialog* dlg = nullptr;
    QString verdict;
    QTimer poll;
    poll.setInterval(15);
    QElapsedTimer elapsed;
    elapsed.start();
    QObject::connect(&poll, &QTimer::timeout, &window, [&] {
        dlg = qobject_cast<NewInstanceDialog*>(QApplication::activeModalWidget());
        if (!dlg) {
            for (auto* top : QApplication::topLevelWidgets()) {
                auto* match = qobject_cast<NewInstanceDialog*>(top);
                if (match && match->isVisible()) { dlg = match; break; }
            }
        }
        if (!dlg) {
            // The outer runner deadline protects the case of a foreign modal;
            // this timer never inspects or confirms any other dialog.
            if (elapsed.elapsed() > 3500) poll.stop();
            return;
        }
        poll.stop();
        auto* pages = dlg->findChild<PageContainer*>();
        auto* model = dlg->findChild<FTBImportAPP::ListModel*>();
        if (!model || !model->getUserPath().isEmpty()) verdict = "FTB eager discovery or no native list";
        else if (!pages || !pages->selectPage("import") || !pages->getPage("import") || !dynamic_cast<QWidget*>(pages->getPage("import")) || !dynamic_cast<QWidget*>(pages->getPage("import"))->isVisible())
            verdict = "native import page unavailable";
        else if (!qaPrepareFtb(output.absolutePath(), "B")) verdict = "could not prepare second synthetic FTBA location";
        else if (!pages->selectPage("import_ftb") || model->getUserPath() != qaFtbPath("B"))
            verdict = "explicit FTBA page failed to discover second synthetic location";
        else {
            const auto manual = qaMakeManualFtbPath();
            if (manual.isEmpty()) verdict = "manual FTBA scratch location unavailable";
            else {
                model->setPath(manual); // no native chooser or outside paths.
                if (model->getUserPath() != manual)
                    verdict = "manual FTBA path was not honored";
                else verdict = "pass";
            }
        }
        dlg->reject();
    });
    poll.start();
    auto* create = named<QToolButton>(window, "deepFreezeCreate");
    expect(create->isVisible() && create->isEnabled()
        && create->defaultAction() == named<QAction>(window, "actionAddInstance"),
        "original Create action not reachable");
    QTest::mouseClick(create, Qt::LeftButton);
    poll.stop();
    expect(verdict == QStringLiteral("pass"), qPrintable(verdict.isEmpty() ? QStringLiteral("add instance never opened") : verdict));
    expect(app.instances()->rowCount() == std::ssize(profiles), "unexpected creation or import side effect");
}
