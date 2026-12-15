// SPDX-License-Identifier: GPL-3.0-only
// Offscreen Qt font coverage probe: never renders to a user-facing window.
#include <QDir>
#include <QFileInfo>
#include <QFont>
#include <QFontDatabase>
#include <QFontMetrics>
#include <QGuiApplication>
#include <QImage>
#include <QPainter>
#include <QString>
#include <cstdio>

int main(int argc, char** argv)
{
    QGuiApplication app(argc, argv);
    if (argc != 1 || app.platformName() != QStringLiteral("offscreen"))
        return 2;
    const auto sample = QStringLiteral("Deep Freeze");
    const auto covers = [](const QFontMetrics& m, const auto& text) {
        for (const auto letter : text) {
            if (!m.inFont(letter)) return false;
        }
        return true;
    };
    const QString latin = QStringLiteral("Deep Freeze Launcher");
    const QString cyrillic = QString::fromUtf16(u"\u0428\u0438\u0440\u0438\u043d\u0430 \u043e\u043a\u043d\u0430");
    const auto raster = [](const QFont& font, const QString& text) {
        QImage img(180, 42, QImage::Format_ARGB32_Premultiplied);
        img.fill(Qt::black);
        QPainter painter(&img);
        painter.setFont(font);
        painter.setPen(Qt::white);
        painter.drawText(4, 30, text);
        painter.end();
        return img;
    };
    const auto distinct = [&raster](const QFont& font) {
        return raster(font, QStringLiteral("KLMNOP")) != raster(font, QStringLiteral("UVWXYZ"))
            && raster(font, QString::fromUtf16(u"\u0410\u0411\u0412\u0413\u0414\u0415"))
            != raster(font, QString::fromUtf16(u"\u042F\u0428\u0429\u042C\u042E\u0427"));
    };
    const QFontMetrics before(app.font());
    const bool beforeDraws = distinct(app.font());
    QDir root(qEnvironmentVariable("SystemRoot"));
    if (!root.isAbsolute() || root.canonicalPath().isEmpty())
        return 3;
    QString family;
    int accepted = 0;
    for (const auto& font : {"segoeui.ttf", "segoeuib.ttf"}) {
        const QFileInfo f(root.filePath(QStringLiteral("Fonts/") + QString::fromLatin1(font)));
        if (!f.isFile() || f.isSymLink() || f.isJunction() || f.size() <= 0 || f.size() > 5 * 1024 * 1024
            || f.canonicalFilePath().compare(f.absoluteFilePath(), Qt::CaseInsensitive) != 0)
            return 4;
        const int id = QFontDatabase::addApplicationFont(f.absoluteFilePath());
        auto names = QFontDatabase::applicationFontFamilies(id);
        if (id >= 0 && !names.isEmpty()) {
            ++accepted;
            if (family.isEmpty()) family = names.constFirst();
        }
    }
    const QFontMetrics after(QFont(family, 9));
    std::printf("fonts=%d before_latin=%d before_ru=%d after_latin=%d after_ru=%d width_delta=%d before_raster=%d after_raster=%d\n",
                accepted, int(covers(before, latin)), int(covers(before, cyrillic)),
                int(covers(after, latin)), int(covers(after, cyrillic)),
                after.horizontalAdvance(sample)-before.horizontalAdvance(sample),
                int(beforeDraws), int(distinct(QFont(family, 9))));
}
