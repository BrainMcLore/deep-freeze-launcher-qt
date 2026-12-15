// SPDX-License-Identifier: GPL-3.0-only
// Constructor fragment only for the separate synthetic target. No HTTP, real
// UserData, environment path supplied by a caller, or automatic RU selection.
#ifndef DEEP_FREEZE_QA_STARTUP
#error This fixture belongs only in the instrumented QA executable
#endif
    const char* localePhase = "isolated roots";
    const auto verifyLocalLanguage = [&]() -> bool {
        auto* deny = static_cast<deep_freeze_qa::DenyNetwork*>(m_network.get());
        const auto language = QStringLiteral("Language");
        const auto ru = QStringLiteral("ru");
        const auto localFolder = base.filePath(QStringLiteral("translations"));
        const QDir catalog(privateBuild.filePath(QStringLiteral("ru-local")));
        const QDir program(QCoreApplication::applicationDirPath());
        const auto qtTranslationPath = QLibraryInfo::path(QLibraryInfo::TranslationsPath);
        if (!BuildConfig.TRANSLATION_FILES_URL.isEmpty() || deny->attempts != 0
            || !regularDirectory(catalog) || !regularDirectory(program)
            || !samePath(program.absolutePath() + "/translations", qtTranslationPath)
            || QFileInfo::exists(qtTranslationPath)
            || !m_settings->get(language).toString().isEmpty()
            || !base.mkdir(QStringLiteral("translations")) || !emptyDirectory(QDir(localFolder))) {
            return false;
        }
        localePhase = "empty folder";
        // An empty folder must not start a download or change the preference.
        m_translations = std::make_unique<TranslationsModel>(localFolder);
        m_translations->downloadIndex();
        QCoreApplication::processEvents();
        if (deny->attempts != 0 || m_translations->rowCount() != 1
            || !m_translations->selectedLanguage().isEmpty()
            || !m_settings->get(language).toString().isEmpty()) {
            return false;
        }
        m_translations.reset();

        localePhase = "pinned files";
        const auto copyCatalogFile = [&](const QString& name, const QByteArray& sha256) {
            const QFileInfo source(catalog.filePath(name));
            if (source.isSymbolicLink() || source.isJunction() || !source.isFile()
                || !samePath(source.canonicalFilePath(), source.absoluteFilePath())
                || source.size() <= 0 || source.size() > 2 * 1024 * 1024)
                return false;
            QFile input(source.absoluteFilePath());
            if (!input.open(QIODevice::ReadOnly))
                return false;
            const auto payload = input.read(2 * 1024 * 1024 + 1);
            if (payload.size() != source.size() || !input.atEnd()
                || QCryptographicHash::hash(payload, QCryptographicHash::Sha256).toHex() != sha256)
                return false;
            QFile output(QDir(localFolder).filePath(name));
            return output.open(QIODevice::NewOnly | QIODevice::WriteOnly)
                   && output.write(payload) == payload.size() && output.flush();
        };
        if (!copyCatalogFile(QStringLiteral("index_v2.json"), QByteArrayLiteral("8cc83b6917e6f156bb18408087e7dddef69a7f5c9728d2719633467665dc3a8d"))
            || !copyCatalogFile(QStringLiteral("mmc_ru.qm"), QByteArrayLiteral("c04a22abcb677c17167c9e57ad8e4e76796b8f293693a6d055d437da8512c252"))) {
            return false;
        }

        localePhase = "two available languages";
        // Real LanguageWizardPage selection, through its own model and slot.
        m_translations = std::make_unique<TranslationsModel>(localFolder);
        m_translations->downloadIndex();
        if (m_translations->rowCount() != 2 || !m_translations->selectedLanguage().isEmpty()
            || !m_settings->get(language).toString().isEmpty() || deny->attempts != 0)
            return false;
        const auto translated = [] {
            return QCoreApplication::translate("LanguageWizardPage", "Language");
        };
        const auto english = QStringLiteral("Language");
        {
            localePhase = "wizard";
            LanguageWizardPage wizard;
            auto* view = wizard.findChild<QTreeView*>(QStringLiteral("languageView"));
            if (!view || view->model() != m_translations.get() || translated() != english)
                return false;
            for (int i = 0; i < m_translations->rowCount(); ++i) {
                const auto row = m_translations->index(i, 0);
                if (row.data(Qt::UserRole).toString() == ru)
                    view->setCurrentIndex(row);
            }
            if (m_translations->selectedLanguage() != ru || !wizard.validatePage()
                || m_settings->get(language).toString() != ru || deny->attempts != 0)
                return false;
        }
        localePhase = "translated label";
        const auto russian = translated();
        if (russian != QStringLiteral("Язык"))
            return false;
        m_translations.reset();
        localePhase = "translator removal";
        if (translated() != english)
            return false;

        // A second initialization must use the persisted, explicit choice,
        // not an in-memory selection, system language or live index callback.
        localePhase = "restore";
        auto initial = std::move(m_settings);
        m_settings = std::make_unique<INISettingsObject>(base.filePath(QStringLiteral("qa.ini")), this);
        m_settings->registerSetting("Language", QString());
        m_settings->registerSetting("UseSystemLocale", false);
        const bool persisted = m_settings->get(language).toString() == ru;
        m_translations = std::make_unique<TranslationsModel>(localFolder);
        m_translations->downloadIndex();
        m_settings = std::move(initial);
        QCoreApplication::processEvents();
        if (!persisted || m_translations->selectedLanguage() != ru || translated() != russian || deny->attempts != 0)
            return false;
        localePhase = "evidence";
        QFile result(base.filePath(QStringLiteral("language.ok")));
        const auto evidence = QByteArrayLiteral("empty; no-autoselect; wizard-ru; second-local-start; zero-requests\n");
        return result.open(QIODevice::NewOnly | QIODevice::WriteOnly)
               && result.write(evidence) == evidence.size() && result.flush();
    };
    if (!verifyLocalLanguage()) {
        qCritical("Qt QA failed: language %s", localePhase);
        m_status = Failed;
        return;
    }
