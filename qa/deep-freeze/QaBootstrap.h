// SPDX-License-Identifier: GPL-3.0-only
#pragma once

// Included by generated QA-only ApplicationQa.cpp, never by the installed application.
#include <QDir>
#include <QCryptographicHash>
#include <QFile>
#include <QFileInfo>
#include <QFont>
#include <QFontDatabase>
#include <QGuiApplication>
#include <QImage>
#include <QLibraryInfo>
#include <QPainter>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkProxy>
#include <QNetworkRequest>
#include <QRegularExpression>
#include <QTimer>
#include <QTreeView>

class Application;

namespace deep_freeze_qa {
class DeniedReply final : public QNetworkReply {
public:
    DeniedReply(QNetworkAccessManager::Operation operation, const QNetworkRequest& request, QObject* parent)
        : QNetworkReply(parent)
    {
        setRequest(request);
        setOperation(operation);
        setUrl(request.url());
        open(QIODevice::ReadOnly);
        QTimer::singleShot(0, this, [this] {
            if (isFinished())
                return;
            setError(QNetworkReply::ContentAccessDenied, QStringLiteral("QA: external requests disabled"));
            setFinished(true);
            emit errorOccurred(error());
            emit finished();
        });
    }
    void abort() override {
        if (!isFinished()) {
            setError(QNetworkReply::OperationCanceledError, QStringLiteral("QA canceled"));
            setFinished(true);
            emit finished();
        }
    }

protected:
    qint64 readData(char*, qint64) override { return -1; }
};

class DenyNetwork final : public QNetworkAccessManager {
public:
    using QNetworkAccessManager::QNetworkAccessManager;
    int attempts = 0;

protected:
    QNetworkReply* createRequest(Operation operation, const QNetworkRequest& request, QIODevice*) override
    {
        // Never consult QNAM base implementation, proxy, DNS, reads from
        // file/resource URL, cookie/session storage, or a request body.
        ++attempts;
        return new DeniedReply(operation, request, this);
    }
};

inline bool writeNew(const QString& path, const QByteArray& data)
{
    QFile file(path);
    return file.open(QIODevice::WriteOnly | QIODevice::NewOnly)
        && file.write(data) == data.size() && file.flush();
}

inline bool setupFonts()
{
    const QDir root(qEnvironmentVariable("SystemRoot"));
    if (!root.isAbsolute() || root.canonicalPath().isEmpty())
        return false;
    QString family;
    for (const auto* leaf : {"segoeui.ttf", "segoeuib.ttf"}) {
        const QFileInfo f(root.filePath(QStringLiteral("Fonts/") + QString::fromLatin1(leaf)));
        if (!f.isFile() || f.isSymLink() || f.isJunction() || f.size() <= 0 || f.size() > 5 * 1024 * 1024
            || f.canonicalFilePath().compare(f.absoluteFilePath(), Qt::CaseInsensitive) != 0)
            return false;
        const int id = QFontDatabase::addApplicationFont(f.absoluteFilePath());
        const auto names = QFontDatabase::applicationFontFamilies(id);
        if (id < 0 || names.isEmpty())
            return false;
        if (family.isEmpty())
            family = names.constFirst();
    }
    const QFont font(family, 9);
    const auto raster = [&](const QString& text) {
        QImage img(180, 42, QImage::Format_ARGB32_Premultiplied);
        img.fill(Qt::black);
        QPainter painter(&img);
        painter.setFont(font);
        painter.setPen(Qt::white);
        painter.drawText(4, 30, text);
        painter.end();
        return img;
    };
    // A missing-glyph font can report inFont=true. Distinct rasters of
    // disjoint Latin/Cyrillic text are a stronger check for the offscreen QPA.
    if (raster(QStringLiteral("KLMNOP")) == raster(QStringLiteral("UVWXYZ"))
        || raster(QString::fromUtf16(u"\u0410\u0411\u0412\u0413\u0414\u0415"))
            == raster(QString::fromUtf16(u"\u042F\u0428\u0429\u042C\u042E\u0427")))
        return false;
    QGuiApplication::setFont(font);
    return true;
}

bool createFixtures(const QString& root);
}

int runDeepFreezeSmoke(Application&, const QString& privateOutput);
