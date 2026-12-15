// SPDX-License-Identifier: GPL-3.0-only
// Test the native plan at the existing QProcess boundary without creating
// QProcess, opening any JAR, contacting a service, or minting a usable token.
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>
#include <QTest>
#include "NativeGameLaunch_test.h"
#include "minecraft/LaunchProfile.h"
#include "minecraft/MojangDownloadInfo.h"
#include "minecraft/OneSixVersionFormat.h"
#include "minecraft/launch/NativeGameLaunch.h"

namespace {
AuthSession syntheticSession()
{
    AuthSession session;
    session.launchMode = LaunchMode::Normal;
    session.user_type = QStringLiteral("msa");
    session.player_name = QStringLiteral("FixtureUser");
    session.uuid = QString(32, QLatin1Char('a'));
    session.access_token = QStringLiteral("inert-fixture-not-a-bearer");
    session.session = QStringLiteral("token:") + session.access_token + QLatin1Char(':') + session.uuid;
    return session;
}

RuntimeContext windowsX64()
{
    RuntimeContext context;
    context.system = QStringLiteral("windows");
    context.javaArchitecture = QStringLiteral("64");
    context.javaRealArchitecture = QStringLiteral("amd64");
    return context;
}

void useFixtureStorage(const VersionFilePtr& file, const QDir& root)
{
    const auto path = root.absoluteFilePath(QStringLiteral("libraries"));
    for (const auto& library : file->libraries)
        library->setStoragePrefix(path);
    if (file->mainJar)
        file->mainJar->setStoragePrefix(path);
}

QString syntheticProtocol(const LaunchProfile& profile, const QDir& root)
{
    const auto session = syntheticSession();
    QMap<QString, QString> values{
        { QStringLiteral("version_name"), profile.getMinecraftVersion() },
        { QStringLiteral("version_type"), profile.getMinecraftVersionType() },
        { QStringLiteral("game_directory"), root.absoluteFilePath(QStringLiteral("Game with spaces")) },
        { QStringLiteral("assets_root"), root.absoluteFilePath(QStringLiteral("assets")) },
        { QStringLiteral("assets_index_name"), profile.getMinecraftAssets()->id },
    };
    NativeGameLaunch::addSessionTokens(values, session, QStringLiteral("{}"));

    NativeGameLaunch::Script script;
    script.add("mainClass", profile.getMainClass());
    for (const auto& arg : profile.getMinecraftArguments().split(QLatin1Char(' '), Qt::SkipEmptyParts))
        script.add("param", NativeGameLaunch::replaceTokens(arg, values));
    script.add("windowParams", QStringLiteral("1024x768"));
    script.add("launcher", QStringLiteral("standard"));
    return script.finish();
}

QByteArray readPinnedProfile(const QDir& directory, const QString& file, qsizetype size, const QByteArray& sha256)
{
    const auto path = directory.absoluteFilePath(file);
    const QFileInfo metadata(path);
#if defined(Q_OS_WIN)
    constexpr auto compare = Qt::CaseInsensitive;
#else
    constexpr auto compare = Qt::CaseSensitive;
#endif
    if (!metadata.isFile() || metadata.isSymbolicLink() || metadata.size() != size
        || metadata.canonicalFilePath().compare(path, compare) != 0)
        return {};
    QFile input(path);
    if (!input.open(QIODevice::ReadOnly))
        return {};
    const auto bytes = input.read(size + 1);
    if (bytes.size() != size || QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex() != sha256)
        return {};
    return bytes;
}
}  // namespace

void NativeGameLaunchTest::onlineHandoffRejectsIncompleteShape()
{
    const auto good = syntheticSession();
    QVERIFY(NativeGameLaunch::validSession(good));
    auto changed = good;
    changed.access_token = QStringLiteral("0");
    QVERIFY(!NativeGameLaunch::validSession(changed));
    changed = good;
    changed.session = QStringLiteral("-");
    QVERIFY(!NativeGameLaunch::validSession(changed));
    changed = good;
    changed.uuid = QString(32, QLatin1Char('0'));
    QVERIFY(!NativeGameLaunch::validSession(changed));
    changed = good;
    changed.player_name.clear();
    QVERIFY(!NativeGameLaunch::validSession(changed));
    changed = good;
    changed.user_type = QStringLiteral("offline");
    QVERIFY(!NativeGameLaunch::validSession(changed));
}

void NativeGameLaunchTest::childProtocolBoundariesAndJavaVersion()
{
    using namespace NativeGameLaunch;
    Script script;
    script.add("mainClass", QStringLiteral("net.minecraft.client.main.Main"));
    script.add("param", QStringLiteral("a path with spaces"));
    script.add("windowParams", QStringLiteral("1024x768"));
    script.add("launcher", QStringLiteral("standard"));
    QVERIFY(script.finish().contains(QStringLiteral("param a path with spaces\n")));
    const QDir temp = QDir::temp();
    const auto java = temp.absoluteFilePath(QStringLiteral("fake/java.exe"));
    const auto native = temp.absoluteFilePath(QStringLiteral("fake/natives"));
    const QStringList cp{ temp.absoluteFilePath(QStringLiteral("fake/NewLaunch.jar")), temp.absoluteFilePath(QStringLiteral("fake/client.jar")) };
    auto cmd = prepareCommand(java, {}, cp, native, QLatin1Char(';'), script.finish());
    QVERIFY(cmd);
    QCOMPARE(cmd->program, java);
    QCOMPARE(cmd->args, QStringList({ QStringLiteral("-Djava.library.path=") + native, QStringLiteral("-cp"),
                                      cp.join(QLatin1Char(';')), QStringLiteral("org.prismlauncher.EntryPoint") }));
    QVERIFY(!prepareCommand(java, {}, {cp.constFirst()}, native, QLatin1Char(';'), script.finish()));
    QVERIFY(!prepareCommand(java, {}, {cp.constFirst(), cp.constLast() + QStringLiteral(";ambiguous")}, native,
                            QLatin1Char(';'), script.finish()));
    script.add("windowTitle", QStringLiteral("first line\nsecond line"));
    QVERIFY(script.finish().isEmpty());
    QVERIFY(!prepareCommand(java, {}, cp, native, QLatin1Char(';'), script.finish()));
    QVERIFY(verifiedWindows26_4Java(QStringLiteral("26.4"), {25}, 25, QStringLiteral("64"), QStringLiteral("amd64")));
    QVERIFY(!verifiedWindows26_4Java(QStringLiteral("26.4"), {25}, 21, QStringLiteral("64"), QStringLiteral("amd64")));
    QVERIFY(!verifiedWindows26_4Java(QStringLiteral("26.4"), {25}, 25, QStringLiteral("64"), QStringLiteral("aarch64")));
    QVERIFY(!verifiedWindows26_4Java(QStringLiteral("26.4"), {}, 25, QStringLiteral("64"), QStringLiteral("amd64")));
    // A correct-looking saved Java version is not evidence for this launch.
    QVERIFY(!mayUseCachedJavaInspection(QStringLiteral("26.4"), true));
    QVERIFY(mayUseCachedJavaInspection(QStringLiteral("1.20.1"), true));
    QVERIFY(!mayUseCachedJavaInspection(QStringLiteral("1.20.1"), false));
    QVERIFY(!acceptsWindows26_4JavaInspection(false, 25, QStringLiteral("64"), QStringLiteral("amd64")));
    QVERIFY(!acceptsWindows26_4JavaInspection(true, 21, QStringLiteral("64"), QStringLiteral("amd64")));
    QVERIFY(!acceptsWindows26_4JavaInspection(true, 25, QStringLiteral("64"), QStringLiteral("arm64")));
    QVERIFY(acceptsWindows26_4JavaInspection(true, 25, QStringLiteral("64"), QStringLiteral("amd64")));

    // Synthetic bytes only. No QProcess, Java launcher, JAR or game files.
    QTemporaryDir fixture;
    QVERIFY(fixture.isValid());
    const QDir files(fixture.path());
    const auto checked = files.absoluteFilePath(QStringLiteral("checked.bin"));
    const auto other = files.absoluteFilePath(QStringLiteral("other.bin"));
    auto writeFixture = [](const QString& fileName, const QByteArray& content) {
        QFile file(fileName);
        return file.open(QIODevice::WriteOnly | QIODevice::Truncate) && file.write(content) == content.size();
    };
    QVERIFY(writeFixture(checked, QByteArrayLiteral("fixture-A")));
    QVERIFY(writeFixture(other, QByteArrayLiteral("fixture-A")));
    const auto proof = inspectJavaExecutable(checked);
    QVERIFY(proof);
    QVERIFY(matchesJavaExecutableProof(inspectJavaExecutable(checked), proof->canonicalPath, proof->sha256));
    QVERIFY(!matchesJavaExecutableProof(proof, QString(), QByteArray()));
    QVERIFY(!matchesJavaExecutableProof(inspectJavaExecutable(other), proof->canonicalPath, proof->sha256));
    QVERIFY(writeFixture(checked, QByteArrayLiteral("fixture-B")));
    QVERIFY(!matchesJavaExecutableProof(inspectJavaExecutable(checked), proof->canonicalPath, proof->sha256));
}

void NativeGameLaunchTest::normalizedProfileLayers_data()
{
    QTest::addColumn<bool>("fabric");
    QTest::newRow("vanilla") << false;
    QTest::newRow("fabric") << true;
}

void NativeGameLaunchTest::normalizedProfileLayers()
{
    QFETCH(bool, fabric);
    auto base = OneSixVersionFormat::versionFileFromJson(QJsonDocument::fromJson(R"({
        "formatVersion":1,"order":-2,"uid":"net.minecraft","version":"26.4","name":"Synthetic Minecraft","type":"release",
        "compatibleJavaMajors":[25],"compatibleJavaName":"java-runtime-epsilon","mainClass":"net.minecraft.client.main.Main",
        "assetIndex":{"id":"36","sha1":"aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa","size":12,"totalSize":12,"url":"https://unused.invalid/index.json"},
        "minecraftArguments":"--username ${auth_player_name} --uuid ${auth_uuid} --accessToken ${auth_access_token} --gameDir ${game_directory} --assetIndex ${assets_index_name}",
        "mainJar":{"name":"com.mojang:minecraft:26.4:client"},
        "libraries":[{"name":"qa.fixture:windows-only:1","rules":[{"action":"allow","os":{"name":"windows"}}]},
                     {"name":"qa.fixture:other-platform:1","rules":[{"action":"allow","os":{"name":"osx"}}]}]
    })"), QStringLiteral("fixture-vanilla.json"), true);
    QVERIFY(base);
    auto layer = OneSixVersionFormat::versionFileFromJson(QJsonDocument::fromJson(R"({
        "formatVersion":1,"order":10,"uid":"net.fabricmc.fabric-loader","version":"0.20.1","name":"Synthetic Fabric",
        "mainClass":"net.fabricmc.loader.impl.launch.knot.KnotClient","requires":[{"uid":"net.fabricmc.intermediary"}],
        "libraries":[{"name":"net.fabricmc:fabric-loader:0.20.1"}]
    })"), QStringLiteral("fixture-fabric.json"), true);
    QVERIFY(layer);
    auto intermediary = OneSixVersionFormat::versionFileFromJson(QJsonDocument::fromJson(R"({
        "formatVersion":1,"order":11,"uid":"net.fabricmc.intermediary","version":"26.4","name":"Synthetic intermediary",
        "requires":[{"uid":"net.minecraft","equals":"26.4"}],"libraries":[{"name":"net.fabricmc:intermediary:26.4"}]
    })"), QStringLiteral("fixture-intermediary.json"), true);
    QVERIFY(intermediary);
    QTemporaryDir ownedDir;
    QVERIFY(ownedDir.isValid());
    const QDir root(ownedDir.path());
    LaunchProfile profile;
    const auto context = windowsX64();
    useFixtureStorage(*base, root);
    (*base)->applyTo(&profile, context);
    if (fabric) {
        useFixtureStorage(*intermediary, root);
        useFixtureStorage(*layer, root);
        (*intermediary)->applyTo(&profile, context);
        (*layer)->applyTo(&profile, context);
    }

    QCOMPARE(profile.getMinecraftVersion(), QStringLiteral("26.4"));
    QCOMPARE(profile.getCompatibleJavaMajors(), QList<int>{ 25 });
    QVERIFY(profile.getMinecraftAssets());
    QCOMPARE(profile.getMinecraftAssets()->id, QStringLiteral("36"));
    QCOMPARE(profile.getMainClass(), fabric ? QStringLiteral("net.fabricmc.loader.impl.launch.knot.KnotClient")
                                             : QStringLiteral("net.minecraft.client.main.Main"));
    QStringList cp, native;
    profile.getLibraryFiles(context, cp, native, root.absolutePath(), root.absolutePath());
    QCOMPARE(cp.size(), fabric ? 4 : 2);
    QVERIFY(cp.constLast().endsWith(QStringLiteral("minecraft-26.4-client.jar")));
    QCOMPARE(cp.join(QLatin1Char(';')).contains(QStringLiteral("fabric-loader-0.20.1.jar")), fabric);
    QCOMPARE(cp.join(QLatin1Char(';')).contains(QStringLiteral("intermediary-26.4.jar")), fabric);
    QVERIFY(!cp.join(QLatin1Char(';')).contains(QStringLiteral("other-platform")));
    const auto script = syntheticProtocol(profile, root);
    QVERIFY(script.startsWith(QStringLiteral("mainClass ") + profile.getMainClass() + QLatin1Char('\n')));
    QVERIFY(script.contains(QStringLiteral("param ") + syntheticSession().access_token + QLatin1Char('\n')));
    QVERIFY(script.contains(QStringLiteral("param ") + root.absoluteFilePath(QStringLiteral("Game with spaces")) + QLatin1Char('\n')));
    cp.prepend(root.absoluteFilePath(QStringLiteral("NewLaunch.jar")));
    const auto plan = NativeGameLaunch::prepareCommand(root.absoluteFilePath(QStringLiteral("jdk-25/bin/java.exe")),
        {QStringLiteral("-Xmx2048m")}, cp, root.absoluteFilePath(QStringLiteral("natives")), QLatin1Char(';'), script);
    QVERIFY(plan);
    QCOMPARE(plan->args.constLast(), QStringLiteral("org.prismlauncher.EntryPoint"));
    QVERIFY(!plan->args.join(QLatin1Char(' ')).contains(syntheticSession().access_token));
    // No files at the Java/helper/game paths were opened, created or launched.
    QVERIFY(!QFileInfo::exists(plan->program));
}

void NativeGameLaunchTest::exactObservedPublicMetadataIsCompatibleWithNativeParser()
{
    QDir root(QCoreApplication::applicationDirPath());
    if (!root.cdUp() || root.dirName() != QStringLiteral("build-private")
        || !root.cd(QStringLiteral("launch-metadata-26_4-audit")))
        QSKIP("No separately approved public metadata snapshot present.");
    const auto mc = readPinnedProfile(root, QStringLiteral("net.minecraft-26.4.json"), 25102,
        QByteArrayLiteral("f3453c080a04a2df9820e5664dea864f4172154547d367b9e0ea4a01cec370ee"));
    const auto fab = readPinnedProfile(root, QStringLiteral("net.fabricmc.fabric-loader-0.20.1.json"), 1539,
        QByteArrayLiteral("9de3fb32c885dbeeacac01a81377a410d0774f615b761e48887fba23c8ff144b"));
    const auto map = readPinnedProfile(root, QStringLiteral("net.fabricmc.intermediary-26.4.json"), 494,
        QByteArrayLiteral("cc3dcd4cdb9cfcd4f445ceaf125988021afdf48a35984fb08dee9026ba88e8ed"));
    QVERIFY(!mc.isEmpty() && !fab.isEmpty() && !map.isEmpty());
    const auto source = QJsonDocument::fromJson(mc);
    const auto loader = QJsonDocument::fromJson(fab);
    const auto mapping = QJsonDocument::fromJson(map);
    QCOMPARE(source.object().value(QStringLiteral("requires")).toArray().at(0).toObject().value(QStringLiteral("suggests")).toString(),
             QStringLiteral("3.4.3-mojang"));
    QCOMPARE(loader.object().value(QStringLiteral("requires")).toArray().at(0).toObject().value(QStringLiteral("uid")).toString(),
             QStringLiteral("net.fabricmc.intermediary"));
    QCOMPARE(mapping.object().value(QStringLiteral("requires")).toArray().at(0).toObject().value(QStringLiteral("equals")).toString(),
             QStringLiteral("26.4"));
    auto base = OneSixVersionFormat::versionFileFromJson(source, QStringLiteral("reviewed-mc.json"), true);
    auto overlay = OneSixVersionFormat::versionFileFromJson(loader, QStringLiteral("reviewed-fabric.json"), true);
    auto intermediary = OneSixVersionFormat::versionFileFromJson(mapping, QStringLiteral("reviewed-intermediary.json"), true);
    QVERIFY(base && overlay && intermediary);
    QCOMPARE((*base)->libraries.size(), 52);
    QCOMPARE((*overlay)->libraries.size(), 7);
    QCOMPARE((*intermediary)->libraries.size(), 1);
    QTemporaryDir tempDir;
    QVERIFY(tempDir.isValid());
    const QDir owned(tempDir.path());
    for (const auto& file : {*base, *overlay, *intermediary})
        useFixtureStorage(file, owned);

    LaunchProfile profile;
    const auto context = windowsX64();
    (*base)->applyTo(&profile, context);
    QCOMPARE(profile.getMainClass(), QStringLiteral("net.minecraft.client.main.Main"));
    QCOMPARE(profile.getCompatibleJavaName(), QStringLiteral("java-runtime-epsilon"));
    QCOMPARE(profile.getCompatibleJavaMajors(), QList<int>{25});
    QCOMPARE(profile.getMinecraftAssets()->id, QStringLiteral("36"));
    QVERIFY(profile.hasTrait(QStringLiteral("feature:is_quick_play_multiplayer")));
    (*intermediary)->applyTo(&profile, context);
    (*overlay)->applyTo(&profile, context);
    QCOMPARE(profile.getMainClass(), QStringLiteral("net.fabricmc.loader.impl.launch.knot.KnotClient"));
    QCOMPARE(profile.getCompatibleJavaMajors(), QList<int>{25});
    QStringList cp, native;
    profile.getLibraryFiles(context, cp, native, owned.absolutePath(), owned.absolutePath());
    QVERIFY(cp.join(QLatin1Char(';')).contains(QStringLiteral("intermediary-26.4.jar")));
    QVERIFY(cp.join(QLatin1Char(';')).contains(QStringLiteral("fabric-loader-0.20.1.jar")));
    QVERIFY(cp.constLast().endsWith(QStringLiteral("minecraft-26.4-client.jar")));
    cp.prepend(owned.absoluteFilePath(QStringLiteral("NewLaunch.jar")));
    const auto script = syntheticProtocol(profile, owned);
    auto plan = NativeGameLaunch::prepareCommand(owned.absoluteFilePath(QStringLiteral("jdk-25/bin/java.exe")),
        profile.getAddnJvmArguments(), cp, owned.absoluteFilePath(QStringLiteral("natives")), QLatin1Char(';'), script);
    QVERIFY(plan);
    QVERIFY(plan->args.contains(QStringLiteral("-XX:+UnlockDiagnosticVMOptions")));
    // The separate LWJGL component and JAR content are not part of this metadata-only check.
    QVERIFY(!script.contains(QStringLiteral("--clientId")));
    QVERIFY(!script.contains(QStringLiteral("--xuid")));
}

QTEST_GUILESS_MAIN(NativeGameLaunchTest)
