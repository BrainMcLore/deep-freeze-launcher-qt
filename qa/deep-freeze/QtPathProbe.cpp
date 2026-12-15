// SPDX-License-Identifier: GPL-3.0-only
// String-only diagnostic of Qt's resolved paths under the sanitized QA environment.
// No QApplication, filesystem probes, settings, network, paths printed or fancy output.
#include <QDir>
#include <QString>
#include <QtGlobal>
#include <cstdio>

int main()
{
    auto same = [](QString left, QString right) {
        return !left.isEmpty() && !right.isEmpty()
            && QDir::cleanPath(QDir::fromNativeSeparators(left)).compare(
                   QDir::cleanPath(QDir::fromNativeSeparators(right)), Qt::CaseInsensitive) == 0;
    };
    const auto home = qEnvironmentVariable("USERPROFILE");
    auto cwd = QDir::currentPath();
    std::printf("home=%d temp=%d cwd-named=%d appdata-env=%d local-env=%d\n",
                int(same(QDir::homePath(), home)),
                int(same(QDir::tempPath(), qEnvironmentVariable("TEMP"))),
                int(cwd.contains(QStringLiteral("/build-private/qa/run-"), Qt::CaseInsensitive)),
                int(same(qEnvironmentVariable("APPDATA"), home + QStringLiteral("/Roaming"))),
                int(same(qEnvironmentVariable("LOCALAPPDATA"), home + QStringLiteral("/Local"))));
}
