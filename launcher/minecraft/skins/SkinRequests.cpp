// SPDX-License-Identifier: GPL-3.0-only
/*
 *  Prism Launcher - Minecraft Launcher
 *  Copyright (c) 2026 Trial97 <alexandru.tripon97@gmail.com>
 *
 *  This program is free software: you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation, version 3.
 *
 *  This program is distributed in the hope that it will be useful,
 *  but WITHOUT ANY WARRANTY; without even the implied warranty of
 *  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 *  GNU General Public License for more details.
 *
 *  You should have received a copy of the GNU General Public License
 *  along with this program.  If not, see <https://www.gnu.org/licenses/>.
 */

#include <QFile>
#include <QHttpMultiPart>
#include <QHttpPart>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkRequest>
#include <QUrl>
#include <memory>

#include "SkinRequests.h"
#include "net/DummySink.h"
#include "net/Logging.h"
#include "net/RawHeaderProxy.h"

Net::Request::Ptr makeSkinDeleteRequest(const QString& token)
{
    auto req = Net::Request::makeCustomRequest({
        .method = Net::HttpMethod::Delete,
        .url = QUrl("https://api.minecraftservices.com/minecraft/profile/skins/active"),
        .options = Net::Request::Option::Sensitive,
    });
    req->setLogCat(taskMCSkinsLogC);
    req->setSink(std::make_unique<Net::DummySink>());
    req->addHeaderProxy(std::make_unique<Net::RawHeaderProxy>(QList<Net::HeaderPair>{
        { .headerName = "Authorization", .headerValue = QString("Bearer %1").arg(token).toLocal8Bit() },
    }));
    return req;
}

Net::Request::Ptr makeSkinUploadRequest(const QString& token, const QString& path, const QString& variant)
{
    auto getPayload = [path, variant] -> std::expected<QHttpMultiPart*, QString> {
        auto* file = new QFile(path);
        if (!file->open(QFile::ReadOnly)) {
            file->deleteLater();
            return std::unexpected(QObject::tr("Could not read the selected skin file."));
        }

        QHttpPart skin;
        skin.setHeader(QNetworkRequest::ContentTypeHeader, QVariant("image/png"));
        skin.setHeader(QNetworkRequest::ContentDispositionHeader, QVariant(R"(form-data; name="file"; filename="skin.png")"));
        skin.setBodyDevice(file);

        QHttpPart model;
        model.setHeader(QNetworkRequest::ContentDispositionHeader, QVariant("form-data; name=\"variant\""));
        model.setBody(variant.toUtf8());

        auto* multiPart = new QHttpMultiPart(QHttpMultiPart::FormDataType);
        file->setParent(multiPart);
        multiPart->append(skin);
        multiPart->append(model);
        return multiPart;
    };
    auto req = Net::Request::makeCustomRequest({
        .method = Net::HttpMethod::Post,
        .url = QUrl("https://api.minecraftservices.com/minecraft/profile/skins"),
        .data = getPayload,
        .options = Net::Request::Option::Sensitive,
    });
    req->setLogCat(taskMCSkinsLogC);
    req->setSink(std::make_unique<Net::DummySink>());
    req->addHeaderProxy(std::make_unique<Net::RawHeaderProxy>(QList<Net::HeaderPair>{
        { .headerName = "Authorization", .headerValue = QString("Bearer %1").arg(token).toLocal8Bit() },
    }));
    return req;
}
Net::Request::Ptr makeCapeChangeRequest(const QString& token, const QString& capeId)
{
    const bool clear = capeId.isEmpty();
    const auto body = clear ? Net::Request::PostData{} :
        Net::Request::PostData{ QJsonDocument(QJsonObject{ { QStringLiteral("capeId"), capeId } }).toJson(QJsonDocument::Compact) };
    auto req = Net::Request::makeCustomRequest({
        .method = clear ? Net::HttpMethod::Delete : Net::HttpMethod::Put,
        .url = QUrl("https://api.minecraftservices.com/minecraft/profile/capes/active"),
        .data = body,
        .options = Net::Request::Option::Sensitive,
    });
    req->setLogCat(taskMCSkinsLogC);
    req->setSink(std::make_unique<Net::DummySink>());
    auto headers = std::make_unique<Net::RawHeaderProxy>();
    headers->addHeader("Authorization", QString("Bearer %1").arg(token).toLocal8Bit());
    if (!clear) {
        headers->addHeader("Content-Type", "application/json");
    }
    req->addHeaderProxy(std::move(headers));
    return req;
}
