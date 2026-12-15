// SPDX-License-Identifier: GPL-3.0-only
// Executed before all normal launcher startup, and only in a distinct test EXE.
#if !defined(DEEP_FREEZE_QA_STARTUP) || !defined(Q_OS_WIN)
#error This source is restricted to the Windows QA target
#endif
    // main.cpp already instantiated QApplication. The runner must set a
    // trusted Qt plugin directory and QT_QPA_PLATFORM=offscreen BEFORE launch.
    const QDir base = QDir::current();
    const QDir qaDir = QFileInfo(base.absolutePath()).dir();
    const QDir privateBuild = QFileInfo(qaDir.absolutePath()).dir();
    const auto theme = QString::fromLatin1(qgetenv("DEEP_FREEZE_QA_THEME"));
    const auto approvedName = QRegularExpression(QStringLiteral(R"(^run-[0-9a-f]{24,48}$)"));
    const auto approvedTheme = QRegularExpression(QStringLiteral(R"(^[a-zA-Z0-9_-]{1,48}$)"));
    const auto regularDirectory = [](const QDir& dir) {
        const QFileInfo f(dir.absolutePath());
        return f.exists() && f.isDir() && !f.isSymbolicLink() && !f.isJunction()
                && dir.canonicalPath().compare(dir.absolutePath(), Qt::CaseInsensitive) == 0;
    };
    // Scenario 1 never enters NewInstanceDialog, the FTB page, or any file chooser.
    // Qt resolves its Windows known-folder home independently of USERPROFILE.
    // Do not call QDir::homePath here. This private path is not a home override.
    const QDir home(qEnvironmentVariable("USERPROFILE"));
    const QDir temp(QDir::tempPath());
    const auto homePattern = QRegularExpression(QStringLiteral(R"(^env-[0-9a-f]{24,48}$)"));
    const auto emptyDirectory = [&](const QDir& dir) {
        return regularDirectory(dir)
            && dir.entryList(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System).isEmpty();
    };
    const auto samePath = [](const QString& left, const QString& right) {
        return QDir::cleanPath(QDir::fromNativeSeparators(left)).compare(
            QDir::cleanPath(QDir::fromNativeSeparators(right)), Qt::CaseInsensitive) == 0;
    };
    if (!homePattern.match(home.dirName()).hasMatch()
        || !samePath(QFileInfo(home.absolutePath()).dir().absolutePath(), qaDir.absolutePath())
        || !samePath(home.absolutePath(), qEnvironmentVariable("USERPROFILE"))
        || !samePath(home.absolutePath(), qEnvironmentVariable("HOME"))
        || !samePath(temp.absolutePath(), home.filePath(QStringLiteral("Temp")))
        || !samePath(temp.absolutePath(), qEnvironmentVariable("TEMP"))
        || !samePath(temp.absolutePath(), qEnvironmentVariable("TMP"))
        || !samePath(home.filePath(QStringLiteral("Roaming")), qEnvironmentVariable("APPDATA"))
        || !samePath(home.filePath(QStringLiteral("Local")), qEnvironmentVariable("LOCALAPPDATA"))
        || !regularDirectory(home) || !emptyDirectory(temp)
        || !emptyDirectory(QDir(home.filePath(QStringLiteral("Roaming"))))
        || !emptyDirectory(QDir(home.filePath(QStringLiteral("Local"))))
        || home.entryList(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System, QDir::Name)
                != QStringList{QStringLiteral("Local"), QStringLiteral("Roaming"), QStringLiteral("Temp")}) {
        qCritical("Refusing to run Qt QA without isolated home and temp");
        m_status = Failed;
        return;
    }
    if (argc != 1 || platformName() != QStringLiteral("offscreen")
        || !approvedName.match(base.dirName()).hasMatch() || qaDir.dirName() != QStringLiteral("qa")
        || privateBuild.dirName() != QStringLiteral("build-private")
        || !regularDirectory(base) || !regularDirectory(qaDir) || !regularDirectory(privateBuild)
        || !base.entryList(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System).isEmpty()
        || !approvedTheme.match(theme).hasMatch()) {
        qCritical("Refusing to run Qt QA outside a new private offscreen run directory");
        m_status = Failed;
        return;
    }
    m_dataPath = base.absolutePath();
    m_rootPath = m_dataPath; // No bundled updater here; never use EXE path as data.
    m_capabilities = None;
    setOrganizationName(QStringLiteral("DeepFreezeLocalQA"));
    setApplicationName(QStringLiteral("DeepFreezeLocalQA"));
    setApplicationDisplayName(BuildConfig.LAUNCHER_DISPLAYNAME);
    setQuitOnLastWindowClosed(false);
    m_settings.reset(new INISettingsObject(base.filePath(QStringLiteral("qa.ini")), this));
#include "QaSettings.inc"
    m_settings->set("ModMetadataDisabled", true);
    m_settings->set("ModDependenciesDisabled", true);
    m_settings->set("EditInstanceOnDoubleClick", true);
    m_settings->set("ApplicationTheme", theme);
    m_settings->set("IconTheme", QStringLiteral("flat_white"));
    m_settings->set("SelectedInstance", QStringLiteral("qa-alpha"));
    m_network.reset(new deep_freeze_qa::DenyNetwork());
    m_network->setProxy(QNetworkProxy::NoProxy);
    m_accounts.reset(new AccountList(this)); // Never assign/read a credential filename or start refresh.
#ifdef DEEP_FREEZE_QA_ACCOUNTS
    // Exercise the real global-dialog pathway without constructing generic
    // platform/system/provider pages unrelated to account management.
    m_globalSettingsProvider = std::make_unique<GenericPageProvider>(tr("Settings"));
    m_globalSettingsProvider->addPage<AccountListPage>();
    m_globalSettingsProvider->addPage<APIPage>();
#endif
    PixmapCache::setInstance(new PixmapCache(this));
    m_metacache.reset(new HttpMetaCache(base.filePath(QStringLiteral("metacache.json"))));
    // NewsChecker still constructs an ordinary cache entry. Metadata plans
    // use only these synthetic roots and the deny-all request manager.
    m_metacache->addBase("feed", base.filePath(QStringLiteral("cache/feed")));
    m_metacache->addBase("meta", base.filePath(QStringLiteral("meta")));
    m_metacache->addBase("libraries", base.filePath(QStringLiteral("libraries")));
    // Avoid default Qt theme discovery paths before constructing *any*
    // widget, including the separately isolated language test.
    QIcon::setThemeSearchPaths({ QStringLiteral(":/icons"), base.filePath(QStringLiteral("iconthemes")) });
    QIcon::setFallbackSearchPaths({ QStringLiteral(":/icons") });
#ifdef DEEP_FREEZE_QA_EXTENDED
#include "PrepLanguage.inc"
#endif
    // Wait until the original main initialized its compiled Qt resources.
    m_status = Initialized;
    QTimer::singleShot(0, this, [this, base, theme] {
        if (!deep_freeze_qa::setupFonts()) {
            qCritical("Qt QA system font raster failed");
            exit(1);
            return;
        }

        QStringList iconResources{":/icons/multimc/32x32/instances/", ":/icons/multimc/50x50/instances/",
                                  ":/icons/multimc/128x128/instances/", ":/icons/multimc/scalable/instances/"};
        m_icons.reset(new IconList(iconResources, base.filePath(QStringLiteral("icons"))));
        m_themeManager = std::make_unique<ThemeManager>();
        if (!m_themeManager->isValidApplicationTheme(theme)
            || !deep_freeze_qa::createFixtures(m_dataPath)) {
            qCritical("Invalid QA theme or synthetic fixture root");
            exit(1);
            return;
        }
        m_themeManager->applyCurrentlySelectedTheme(true);
        m_instances.reset(new InstanceList(m_settings.get(), {base.filePath(QStringLiteral("instances"))}, this));
        m_instances->loadList();
        // The QA main window is held on the smoke's stack; closing one
        // editor must not tell Application there are no remaining windows.
        m_openWindows = 1;
        const int result = runDeepFreezeSmoke(*this, m_dataPath);
        m_openWindows = 0;
        exit(result);
    });
