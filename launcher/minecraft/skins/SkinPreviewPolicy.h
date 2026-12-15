// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QBuffer>
#include <QByteArrayView>
#include <QImage>
#include <QImageReader>
#include <QRegularExpression>
#include <QUrl>
#include <QtEndian>

#include <cstring>

namespace SkinPreviewPolicy {
enum class Kind { Skin, Cape };
inline constexpr qsizetype maxBytes = 64 * 1024;
inline constexpr int maxCapePreviews = 16;

inline bool validTextureUrl(const QUrl& url)
{
    static const QRegularExpression texturePath(QStringLiteral("\\A/texture/[a-fA-F0-9]{32,64}\\z"));
    return url.isValid() && url.scheme() == u"https" && url.host() == u"textures.minecraft.net" &&
           url.authority(QUrl::FullyEncoded) == u"textures.minecraft.net" && url.port() == -1 &&
           !url.hasQuery() && !url.hasFragment() && texturePath.match(url.path(QUrl::FullyEncoded)).hasMatch();
}

inline bool validManualUrl(const QUrl& url)
{
    if (!url.isValid() || url.scheme() != u"https" || (url.port() != -1 && url.port() != 443) ||
        !url.userInfo().isEmpty() || url.hasQuery() || url.hasFragment() ||
        url.toEncoded().size() > 2048 || url.path(QUrl::FullyEncoded).size() < 2) {
        return false;
    }
    const auto host = url.host(QUrl::FullyEncoded);
    // Accept explicit public-looking DNS names only, not URL/IP spellings,
    // loopback or localhost aliases. TLS still authenticates this exact name.
    static const QRegularExpression dns(QStringLiteral(
        "\\A(?:[a-z0-9](?:[a-z0-9-]{0,61}[a-z0-9])?\\.)+[a-z][a-z0-9-]{0,61}[a-z0-9]\\z"));
    return dns.match(host).hasMatch() && !host.endsWith(u".localhost") && !host.endsWith(u".local") &&
           !host.endsWith(u".internal") && !host.endsWith(u".lan") && !host.endsWith(u".onion") &&
           url.authority(QUrl::FullyEncoded) == (url.port() == 443 ? host + QStringLiteral(":443") : host);
}

inline bool validUsername(QStringView name)
{
    if (name.isEmpty() || name.size() > 16)
        return false;
    for (const auto c : name) {
        if (!((c >= u'A' && c <= u'Z') || (c >= u'a' && c <= u'z') ||
              (c >= u'0' && c <= u'9') || c == u'_'))
            return false;
    }
    return true;
}

inline bool validProfileId(QStringView id)
{
    static const QRegularExpression hex(QStringLiteral("\\A(?!0{32}\\z)[A-Fa-f0-9]{32}\\z"));
    return hex.matchView(id).hasMatch();
}

inline bool validDimensions(QSize size, Kind kind)
{
    return size.width() == 64 && (size.height() == 32 || (kind == Kind::Skin && size.height() == 64));
}

inline QByteArray pixelChunks(QByteArrayView bytes, Kind kind)
{
    if (bytes.size() < 45 || bytes.size() > maxBytes || !bytes.startsWith("\x89PNG\r\n\x1a\n") ||
        qFromBigEndian<quint32>(bytes.data() + 8) != 13 || bytes.sliced(12, 4) != "IHDR") {
        return {};
    }
    const auto width = qFromBigEndian<quint32>(bytes.data() + 16);
    const auto height = qFromBigEndian<quint32>(bytes.data() + 20);
    if (width > 64 || height > 64 ||
        !validDimensions(QSize(static_cast<int>(width), static_cast<int>(height)), kind)) {
        return {};
    }

    auto stripped = bytes.first(33).toByteArray();  // signature + one complete IHDR record
    bool sawData = false;
    bool dataEnded = false;
    bool sawPalette = false;
    bool sawTransparency = false;
    qsizetype at = 33;
    while (bytes.size() - at >= 12) {
        const auto length = qFromBigEndian<quint32>(bytes.data() + at);
        if (length > static_cast<quint32>(bytes.size() - at - 12))
            return {};
        const auto type = bytes.sliced(at + 4, 4);
        const auto chunk = bytes.sliced(at, static_cast<qsizetype>(length) + 12);
        at += chunk.size();
        if (type == "IEND") {
            if (!sawData || length != 0 || at != bytes.size())
                return {};
            stripped.append(chunk);
            return stripped;
        }
        if (type == "IDAT") {
            if (dataEnded)
                return {};
            stripped.append(chunk);
            sawData = true;
            continue;
        }
        dataEnded = sawData;
        if (type == "PLTE") {
            if (sawPalette || sawData || length < 3 || length > 768 || length % 3 != 0)
                return {};
            sawPalette = true;
            stripped.append(chunk);
        } else if (type == "tRNS") {
            if (sawTransparency || sawData || length < 1 || length > 256)
                return {};
            sawTransparency = true;
            stripped.append(chunk);
        } else if (type.front() < 'a' || type.front() > 'z') {
            return {};  // duplicate IHDR, unknown critical chunk, or invalid chunk name
        }
        // Strip other ancillary data before decoding: even compressed text,
        // profiles and animation chunks are never interpreted by the PNG codec.
    }
    return {};
}

inline QImage decodePng(QByteArrayView bytes, Kind kind)
{
    const auto stripped = pixelChunks(bytes, kind);
    if (stripped.isEmpty())
        return {};
    QBuffer source;
    source.setData(stripped);
    if (!source.open(QIODevice::ReadOnly))
        return {};
    QImageReader reader(&source, QByteArrayLiteral("png"));
    const auto expected = reader.size();
    if (!validDimensions(expected, kind))
        return {};
    const auto read = reader.read();
    if (read.isNull() || read.size() != expected)
        return {};
    const auto rgba = read.convertToFormat(QImage::Format_RGBA8888);
    QImage pixels(expected, QImage::Format_RGBA8888);
    if (rgba.isNull() || pixels.isNull())
        return {};
    // Copy raw pixels into a fresh image: no source PNG comments, EXIF,
    // ICC metadata, device metadata, locator or input filename survives.
    for (int row = 0; row < pixels.height(); ++row) {
        std::memcpy(pixels.scanLine(row), rgba.constScanLine(row), static_cast<size_t>(pixels.width()) * 4);
    }
    return pixels;
}

inline bool validPngLeaf(QStringView name)
{
    if (name.size() <= 4 || name.size() > 140 || !name.endsWith(u".png", Qt::CaseInsensitive) || name.startsWith(u'.'))
        return false;
    for (const auto c : name) {
        if (c.unicode() < 0x20 || c.unicode() == 0x7f || c.category() == QChar::Other_Control ||
            QStringView(u"<>:\"/\\|?*").contains(c))
            return false;
    }
    const auto stem = name.split(u'.').constFirst().trimmed();
    static const QRegularExpression reserved(QStringLiteral("\\A(?:con|prn|aux|nul|com[0-9¹²³]|lpt[0-9¹²³]|conin\\$|conout\\$)\\z"),
                                             QRegularExpression::CaseInsensitiveOption);
    return !stem.isEmpty() && !reserved.matchView(stem).hasMatch();
}
}  // namespace SkinPreviewPolicy
