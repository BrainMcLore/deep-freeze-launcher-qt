// SPDX-License-Identifier: GPL-3.0-only
// Original procedural landscapes for Deep Freeze. Artwork is never a substitute
// for a user icon or screenshot. Only a small stable hash selects the scene.
#include "DeepFreezeArt.h"

#include <QCache>
#include <QImage>
#include <QPainter>
#include <QPolygonF>
#include <QPixmapCache>
#include <algorithm>
#include <array>
#include <cmath>

namespace {
struct Palette {
    QRgb night, horizon, glow, sun, ridge, light, snow, tree, water;
};

constexpr std::array<Palette, 6> paints{{
    { 0x091731, 0x3371a6, 0x4af5d5, 0xecffff, 0x34527e, 0x779ecc, 0xc3e7ff, 0x081b38, 0x183e69 }, // polar
    { 0x24103f, 0xa265b7, 0xe589fa, 0xffdcff, 0x523077, 0x9676bb, 0xe5cdfb, 0x1d0f36, 0x42265b }, // violet
    { 0x062534, 0x65a39d, 0x91e2d0, 0xfffed3, 0x1d5e66, 0x63a4a8, 0xc9f0e2, 0x092e39, 0x1e535b }, // fjord
    { 0x352345, 0xec845c, 0xffad6e, 0xffedb5, 0x673c5b, 0xb6656c, 0xf6c29d, 0x291937, 0x512d4e }, // ember
    { 0x071637, 0x6689c8, 0x7daaff, 0xe1f6ff, 0x274684, 0x5682cc, 0xaccbf7, 0x091d49, 0x1d3e75 }, // frost
    { 0x271531, 0xce6b86, 0xe8a588, 0xffdfa8, 0x623453, 0x9b5374, 0xfbb39c, 0x240f2c, 0x451d42 }, // rose
}};

double unit(double a) { return std::clamp(a, 0.0, 1.0); }

QRgb mix(QRgb a, QRgb b, double amount)
{
    const int weight = qRound(256 * unit(amount));
    auto blend = [weight](int x, int y) { return x + (y - x) * weight / 256; };
    return qRgb(blend(qRed(a), qRed(b)), blend(qGreen(a), qGreen(b)), blend(qBlue(a), qBlue(b)));
}

unsigned scramble(unsigned n)
{
    n ^= n >> 16;
    n *= 0x7feb352du;
    n ^= n >> 15;
    n *= 0x846ca68bu;
    return n ^ (n >> 16);
}

// Invariant under app restarts, moves and UI language changes.
unsigned sceneId(const QString& id)
{
    unsigned h = 2166136261u;
    for (QChar ch : id)
        h = (h ^ ch.unicode()) * 16777619u;
    return id.isEmpty() ? 0u : (scramble(h) % 48u);
}

struct Landscape {
    static constexpr int height = 128;
    static constexpr int shore = 98;
    int width;
    QImage frame;
    unsigned seed;
    const Palette& p;
    int moonX, moonY;
    bool sunset;

    Landscape(int w, unsigned scene)
        : width(w)
        , frame(w, height, QImage::Format_RGB32)
        , seed(1013u * (scene + 1))
        , p(paints[scene % paints.size()])
        , moonX(w * (64 + static_cast<int>(seed % 12)) / 100)
        , moonY(34 + static_cast<int>(seed % 10))
        , sunset(scene % 6 == 3 || scene % 6 == 5)
    {
        sky();
        mountains();
        water();
        trees(scene);
    }

    double random(int x, int y) const
    {
        return (scramble(static_cast<unsigned>(x) * 0x982fac6fu ^ static_cast<unsigned>(y) * 0x6a09e667u ^ seed) & 65535u) / 65535.;
    }

    double terrain(int x, int span, int channel) const
    {
        x += 4096;
        int cell = x / span;
        double t = (x % span) / double(span);
        return (1.0 - t) * random(cell, channel) + t * random(cell + 1, channel);
    }

    void plot(int x, int y, QRgb c)
    {
        if (x >= 0 && x < width && y >= 0 && y < height)
            reinterpret_cast<QRgb*>(frame.scanLine(y))[x] = c | 0xff000000u;
    }

    void sky()
    {
        for (int x = 0; x < width; ++x) {
            double phase = (x - moonX) / 52. + seed % 11;
            double wave = 33. + 13. * std::sin(phase) + 5. * std::sin(phase * 2.7 + 4)
                          + 6. * std::sin(x / 113.);
            double veil = .46 + .25 * std::sin(phase * .7) + .13 * terrain(x, 8, 80) + .16 * random(x, 19);
            for (int y = 0; y <= shore; ++y) {
                QRgb c = mix(p.night, p.horizon, std::pow(y / 75., 1.35));
                const double distance = std::hypot(x - moonX, y - moonY);
                if (!sunset) {
                    const double v = y - wave;
                    const double first = std::exp(-std::abs(v) / (v > 0 ? 3.5 : 16.));
                    const double second = std::exp(-std::abs(v - 12) / 5.) * .33;
                    c = mix(c, p.glow, veil * (first + second));
                } else {
                    const double cloud = terrain(x, 29, 8 + y / 3) + .2 * terrain(x, 8, y);
                    if (cloud > .85)
                        c = mix(c, p.glow, .15 * unit(y / 40.));
                }
                if (y < 57 && random(x, y) > .996)
                    c = mix(c, p.sun, .3 + .7 * random(x, y + 100));
                c = mix(c, sunset ? p.glow : p.sun, .66 * std::exp(-distance / 24.));
                if (distance < 9.5)
                    c = p.sun;
                plot(x, y, c);
            }
        }
    }

    void mountains()
    {
        for (int layer = 0; layer < 3; ++layer) {
            for (int x = 0; x < width; ++x) {
                int s = 29 + layer * 17;
                int ch = layer * 9 + 1;
                double valley = unit(1.0 - std::abs(x - moonX) / 110.);
                double slope = 21. * terrain(x, s, ch) + 12. * terrain(x, 13, ch + 1) + 4. * terrain(x, 4, ch + 2);
                int summit = qRound(55 + layer * 12 - slope + 22 * valley + 3. * random(x, ch));
                int floor = std::min(shore, summit + 3);
                for (int y = summit; y <= shore; ++y) {
                    const int depth = y - summit;
                    const int side = x < moonX ? -1 : 1;
                    int u = x + side * depth * 2 / 3;
                    double edge = terrain(u, 11, ch + 3) + .18 * terrain(u, 3, ch) + .08 * random(x, y);
                    QRgb color = edge > .58 ? p.light : p.ridge;
                    double caps = unit((66 - summit) / 19.);
                    if (layer < 2 && depth < caps * (3 + 10 * edge + 4 * terrain(u, 4, 13)))
                        color = edge > .51 || y < floor ? p.snow : p.light;
                    if (edge < .26)
                        color = mix(color, p.tree, .43);
                    color = mix(color, p.tree, layer * .13 + unit(depth / 39.) * .43);
                    color = mix(color, p.horizon, (2 - layer) * .17 + .14 * unit((y - 80.) / 17.));
                    plot(x, y, color);
                }
            }
        }
    }

    void water()
    {
        for (int y = shore; y < height; ++y) {
            const double depth = (y - shore) / 30.;
            int span = 2 + (y - shore) / 6;
            for (int x = 0; x < width; ++x) {
                double d = std::abs(x - moonX + 13. * random(y, 15) - 6.);
                QRgb c = mix(p.water, p.tree, .48 * depth);
                double v = random(x / span, y);
                if (v > .74)
                    c = mix(c, p.light, .28 + .24 * depth);
                if (d < (18 + depth * 34) * random(x / (span + 1), y))
                    c = mix(c, (v > .91 ? p.sun : p.glow), .30 + .55 * v);
                if (d < 8 + 5 * depth && v > .75)
                    c = mix(c, p.sun, .72);
                plot(x, y, c);
            }
        }
    }

    void pine(int x, int foot, int h, double mist)
    {
        QRgb trunk = mix(p.tree, p.ridge, mist);
        for (int i = 0; i < h; ++i) {
            int y = foot - h + i;
            int wings = (i * 3 / 5 + i % std::max(h / 6, 2)) / 3;
            plot(x, y, trunk);
            if (i > h * .91)
                continue;
            for (int dx = -wings; dx <= wings; ++dx) {
                if (std::abs(dx) > wings - 2 && random(x + dx, y) < .27)
                    continue;
                bool snow = (dx > 0) == (x < moonX) && random(i, dx + x) > .71;
                plot(x + dx, y + std::abs(dx) / 3, snow ? mix(trunk, p.snow, .35) : trunk);
            }
        }
    }

    void hut(int x, int y)
    {
        for (int i = -10; i <= 10; ++i) {
            int roof = std::abs(i + 2) * 4 / 5;
            for (int dy = 0; dy <= 10; ++dy)
                plot(x + i, y - dy, i > 0 ? 0x17223c : 0x1d192d);
            for (int dy = 10; dy <= 20 - roof; ++dy)
                plot(x + i, y - dy, p.tree);
            for (int t = 0; t <= 2; ++t)
                plot(x + i, y - 20 + roof - t, p.snow);
            plot(x + i, y + 1, p.light);
        }
        for (int a : { -7, -2, 5 }) {
            for (int i = 0; i < 3; ++i)
                for (int j = 0; j < 4; ++j)
                    plot(x + a + i, y - 4 - j, i == 1 ? 0xfcb364 : 0xffdc99);
        }
        for (int j = 0; j < 6; ++j)
            for (int i = 0; i < 2; ++i)
                plot(x + 4 + i, y - 15 - j, 0x251e35);
    }

    void bridge()
    {
        const int from = width * 38 / 100;
        const int to = width * 86 / 100;
        const int span = to - from;
        for (int dx = 0; dx <= span; ++dx) {
            double u = (2. * dx - span) / span;
            int cable = 80 - qRound(22. * u * u);
            int x = from + dx;
            plot(x, cable - 1, p.light);
            plot(x, cable, p.tree);
            plot(x, cable + 1, p.tree);
            if (dx % 9 == 0)
                for (int y = cable; y < 87; ++y)
                    plot(x, y, p.tree);
            for (int y = 85; y < 89; ++y)
                plot(x, y, y == 85 ? p.ridge : p.tree);
            if (dx % 18 == 0) {
                plot(x, 84, p.glow);
                plot(x + 1, 84, p.sun);
            }
        }
        for (int x : { from, to }) {
            for (int i = -3; i <= 3; ++i) {
                for (int y = 53; y < 101; ++y)
                    plot(x + i, y, i == 2 ? p.ridge : p.tree);
                plot(x + i, 52, p.light);
            }
            plot(x, 51, p.sun);
            plot(x, 50, p.glow);
        }
    }

    void skyIsland(int x, int y, int radius)
    {
        for (int i = -radius; i <= radius; ++i) {
            int depth = qRound((radius - std::abs(i)) * (.44 + .49 * terrain(x + i, 5, 37)));
            int top = y - qRound(terrain(x + i, 6, 51) * 3);
            for (int j = 0; j <= depth; ++j) {
                QRgb c = i > 0 ? mix(p.tree, p.ridge, .64) : p.tree;
                plot(x + i, top + j, !j ? p.snow : j <= 2 ? p.light : c);
            }
        }
        pine(x + radius / 2, y - 2, radius, .18);
        pine(x - radius / 5, y - 2, radius * 2 / 3, .06);
        pine(x + radius / 6, y - 2, radius / 3, .25);
    }

    void trees(unsigned scene)
    {
        for (int x = 0; x < width; ++x) {
            double dist = std::abs(x - moonX);
            if (dist > 54 && random(x, 109) > .36) {
                int h = qRound((6 + random(x, 5) * 20) * unit((dist - 43) / 80));
                pine(x, shore, h, .55);
            }
        }
        for (int sign : { -1, 1 }) {
            int length = sign == 1 ? width * 19 / 100 : width * 38 / 100;
            for (int i = 0; i < length; ++i) {
                int x = sign == 1 ? width - 1 - i : i;
                double edge = unit(1.0 - (length - i) / 34.);
                int land = qRound(85 + 24. * i / length + 4. * terrain(x, 11, 77) + 22. * edge * edge);
                for (int y = land; y < height; ++y)
                    plot(x, y, y <= land + 1 ? p.light : p.tree);
                if (i % 6 == 1) {
                    int h = qRound((27. + random(i, 58) * 58.) * (1. - i / double(length)) + 7);
                    pine(x, land + 1, h, .03);
                }
            }
        }
        if (scene % 6 == 0 || scene % 6 == 5) {
            hut(width * 85 / 100, 105);
        } else if (scene % 6 == 3) {
            bridge();
        } else if (scene % 6 == 4) {
            skyIsland(width * 46 / 100, 37, 22);
            skyIsland(width * 82 / 100, 56, 16);
        } else if (scene % 6 == 1) {
            int x = width * 86 / 100;
            for (int tower = 0; tower < 3; ++tower) {
                int tall = tower == 1 ? 39 : 28;
                for (int i = -5; i <= 5; ++i) {
                    for (int j = 0; j <= tall; ++j)
                        plot(x + i, 104 - j, j > 6 && j % 8 <= 2 && i % 4 == 0 ? p.glow : p.tree);
                    for (int j = 0; j <= 10 - std::abs(i) * 2; ++j)
                        plot(x + i, 104 - tall - j, i >= 0 ? p.ridge : p.light);
                }
                x += 11;
            }
        }
    }
};

QSize pixels(const QSize& size, qreal scale)
{
    return QSize(qBound(1, qRound(size.width() * scale), 6144), qBound(1, qRound(size.height() * scale), 2048));
}
}  // namespace

QPixmap DeepFreezeArt::cover(const QString& instanceId, const QSize& logicalSize, qreal dpr)
{
    if (logicalSize.isEmpty())
        return {};
    dpr = qBound(1., dpr, 6.);
    const unsigned scene = sceneId(instanceId);
    auto output = pixels(logicalSize, dpr);
    const QString key = QStringLiteral("deep-freeze/cover/%1/%2/%3/%4").arg(scene).arg(output.width()).arg(output.height()).arg(dpr);
    QPixmap result;
    if (QPixmapCache::find(key, &result))
        return result;
    // Quantizing the source grid avoids recomputing mountains for each resize
    // pixel. The small, GUI-thread-only CPU cache survives QPixmapCache eviction
    // on high-DPI screens and is bounded by bytes, not the library size.
    const int aspect = qRound(Landscape::height * (double(output.width()) / output.height()));
    const int w = qBound(224, ((aspect + 16) / 32) * 32, 1088);
    const unsigned frameKey = 2048u * scene + static_cast<unsigned>(w);
    static QCache<unsigned, QImage> frames(12 * 1024 * 1024);
    QImage* frame = frames.object(frameKey);
    if (!frame) {
        frame = new QImage(Landscape(w, scene).frame);
        const auto cost = frame->sizeInBytes();
        if (!frames.insert(frameKey, frame, cost))
            return {};
    }
    result = QPixmap::fromImage(frame->scaled(output, Qt::IgnoreAspectRatio, Qt::FastTransformation));
    result.setDevicePixelRatio(dpr);
    QPixmapCache::insert(key, result);
    return result;
}

QIcon DeepFreezeArt::glyph(Glyph kind, const QColor& color, qreal dpr)
{
    // Geometry is in 20 logical pixels. The selected ink is supplied by the
    // owning button so only primary actions use dark glyphs on cyan.
    dpr = qBound(1., dpr, 6.);
    const auto cacheKey = QStringLiteral("deep-freeze/glyph/%1/%2/%3")
                              .arg(static_cast<int>(kind)).arg(color.rgba()).arg(dpr);
    QPixmap pix;
    if (QPixmapCache::find(cacheKey, &pix))
        return QIcon(pix);
    pix = QPixmap(pixels({ 20, 20 }, dpr));
    pix.setDevicePixelRatio(dpr);
    pix.fill(Qt::transparent);
    QPainter q(&pix);
    q.setRenderHint(QPainter::Antialiasing);
    q.setPen(QPen(color, 1.65, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    auto line = [&](double x1, double y1, double x2, double y2) {
        q.drawLine(QPointF(x1, y1), QPointF(x2, y2));
    };
    switch (kind) {
        case Glyph::Grid:
        case Glyph::Instances:
            for (int x : { 3, 11 })
                for (int y : { 3, 11 })
                    q.drawRoundedRect(QRectF(x, y, 5.5, 5.5), 1.6, 1.6);
            break;
        case Glyph::List:
            for (int y : { 5, 10, 15 }) {
                line(2.5, y, 4, y);
                line(7.5, y, 17.5, y);
            }
            break;
        case Glyph::Search:
            q.drawEllipse(QRectF(2.5, 2.5, 11.5, 11.5));
            line(12.5, 12.5, 17.5, 17.5);
            break;
        case Glyph::Import:
            line(10, 2.5, 10, 12);
            q.drawPolyline(QPolygonF{ { 6, 8.5 }, { 10, 12.5 }, { 14, 8.5 } });
            q.drawPolyline(QPolygonF{ { 2.5, 12 }, { 2.5, 17 }, { 17.5, 17 }, { 17.5, 12 } });
            break;
        case Glyph::Play:
            q.setPen(Qt::NoPen);
            q.setBrush(color);
            q.drawPolygon(QPolygonF{ { 5.5, 2.5 }, { 17, 10 }, { 5.5, 17.5 } });
            break;
        case Glyph::Create:
            line(3, 10, 17, 10);
            line(10, 3, 10, 17);
            break;
        case Glyph::Log:
            q.drawRoundedRect(QRectF(2, 4, 16, 12), 2, 2);
            q.drawPolyline(QPolygonF{ { 5, 7 }, { 8, 10 }, { 5, 13 } });
            line(10, 12.5, 14, 12.5);
            break;
        case Glyph::Settings:
            for (int y : { 4, 10, 16 }) {
                const int x = y == 10 ? 13 : 7;
                line(2, y, x - 2, y);
                q.drawEllipse(QPointF(x, y), 1.9, 1.9);
                line(x + 2, y, 18, y);
            }
            break;
        case Glyph::Mods:
            q.drawPolygon(QPolygonF{ { 10, 2 }, { 17, 6 }, { 17, 14 }, { 10, 18 }, { 3, 14 }, { 3, 6 } });
            q.drawPolyline(QPolygonF{ { 3, 6 }, { 10, 10 }, { 17, 6 } });
            line(10, 10, 10, 18);
            break;
        case Glyph::Edit:
            q.drawPolygon(QPolygonF{ { 3, 17 }, { 4, 12.5 }, { 14, 2.5 }, { 17.5, 6 }, { 7.5, 16 } });
            line(11.5, 5, 15, 8.5);
            break;
        case Glyph::Folder:
            q.drawPolygon(QPolygonF{ { 2, 4 }, { 8, 4 }, { 10, 6.5 }, { 18, 6.5 }, { 18, 16 }, { 2, 16 } });
            break;
        case Glyph::Account:
            q.drawEllipse(QPointF(10, 6), 3.25, 3.25);
            q.drawArc(QRectF(4, 12, 12, 10), 0, 180 * 16);
            break;
    }
    q.end();
    QPixmapCache::insert(cacheKey, pix);
    return QIcon(pix);
}

QPixmap DeepFreezeArt::logo(int logicalSize, qreal dpr)
{
    if (logicalSize < 1)
        return {};
    dpr = qBound(1., dpr, 6.);
    const auto key = QStringLiteral("deep-freeze/crystal/%1/%2").arg(logicalSize).arg(dpr);
    QPixmap result;
    if (QPixmapCache::find(key, &result))
        return result;
    result = QPixmap(pixels({ logicalSize, logicalSize }, dpr));
    result.fill(Qt::transparent);
    {
        QPainter painter(&result);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setPen(Qt::NoPen);
        painter.scale(result.width() / 32., result.height() / 32.);
        const auto face = [&painter](const QColor& c, QPoint a, QPoint b, QPoint d) {
            painter.setBrush(c);
            painter.drawPolygon(QPolygon({ a, b, d }));
        };
        face(QColor(193,253,255), {16,1}, {2,10}, {16,13});
        face(QColor(91,229,244), {16,1}, {30,10}, {16,13});
        face(QColor(53,211,239), {2,10}, {16,13}, {9,22});
        face(QColor(33,147,213), {2,10}, {2,21}, {9,22});
        face(QColor(45,180,228), {9,22}, {16,13}, {16,31});
        face(QColor(22,119,189), {2,21}, {9,22}, {16,31});
        face(QColor(55,157,237), {30,10}, {16,13}, {16,31});
        face(QColor(60,94,189), {30,10}, {30,21}, {16,31});
    }
    result.setDevicePixelRatio(dpr);
    QPixmapCache::insert(key, result);
    return result;
}
