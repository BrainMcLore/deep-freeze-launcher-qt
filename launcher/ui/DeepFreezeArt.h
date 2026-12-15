// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QColor>
#include <QIcon>
#include <QPixmap>
#include <QSize>
#include <QString>

// UI thread only. Local, generated artwork: no gallery, file scan or network.
namespace DeepFreezeArt {
enum class Glyph { Grid, List, Search, Import, Play, Create, Log, Settings, Mods, Edit, Folder, Account, Instances };
QIcon glyph(Glyph kind, const QColor& color, qreal dpr);
QPixmap cover(const QString& instanceId, const QSize& logicalSize, qreal dpr);
QPixmap logo(int logicalSize, qreal dpr);
}
