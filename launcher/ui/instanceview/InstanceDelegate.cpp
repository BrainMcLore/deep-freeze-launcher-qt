// SPDX-License-Identifier: GPL-3.0-only
/*
 *  Prism Launcher - Minecraft Launcher
 *  Copyright (C) 2022 Sefa Eyeoglu <contact@scrumplex.net>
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
 *
 * This file incorporates work covered by the following copyright and
 * permission notice:
 *
 *      Copyright 2013-2021 MultiMC Contributors
 *
 *      Licensed under the Apache License, Version 2.0 (the "License");
 *      you may not use this file except in compliance with the License.
 *      You may obtain a copy of the License at
 *
 *          http://www.apache.org/licenses/LICENSE-2.0
 *
 *      Unless required by applicable law or agreed to in writing, software
 *      distributed under the License is distributed on an "AS IS" BASIS,
 *      WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 *      See the License for the specific language governing permissions and
 *      limitations under the License.
 */

#include "InstanceDelegate.h"
#include <QApplication>
#include <QDebug>
#include <QFontInfo>
#include <QPainter>
#include <QPainterPath>
#include <QTextLayout>
#include <QTextOption>
#include <QtMath>

#include <QIcon>
#include <QTextEdit>
#include "BaseInstance.h"
#include "InstanceList.h"
#include "InstanceView.h"
#include "minecraft/Component.h"
#include "minecraft/MinecraftInstance.h"
#include "minecraft/PackProfile.h"
#include "ui/DeepFreezeArt.h"

// Origin: Qt
static void viewItemTextLayout(QTextLayout& textLayout, int lineWidth, qreal& height, qreal& widthUsed)
{
    height = 0;
    widthUsed = 0;
    textLayout.beginLayout();
    QString str = textLayout.text();
    while (true) {
        QTextLine line = textLayout.createLine();
        if (!line.isValid())
            break;
        if (line.textLength() == 0)
            break;
        line.setLineWidth(lineWidth);
        line.setPosition(QPointF(0, height));
        height += line.height();
        widthUsed = qMax(widthUsed, line.naturalTextWidth());
    }
    textLayout.endLayout();
}

ListViewDelegate::ListViewDelegate(QObject* parent) : QStyledItemDelegate(parent) {}

void drawSelectionRect(QPainter* painter, const QStyleOptionViewItem& option, const QRect& rect)
{
    if ((option.state & QStyle::State_Selected))
        painter->fillRect(rect, option.palette.brush(QPalette::Highlight));
    else {
        QColor backgroundColor = option.palette.color(QPalette::Window);
        backgroundColor.setAlpha(160);
        painter->fillRect(rect, QBrush(backgroundColor));
    }
}

void drawBadges(QPainter* painter, const QStyleOptionViewItem& option, BaseInstance* instance, QIcon::Mode mode, QIcon::State state)
{
    QList<QString> pixmaps;
    if (instance->isRunning()) {
        pixmaps.append("status-running");
    } else if (instance->hasCrashed() || instance->hasVersionBroken()) {
        pixmaps.append("status-bad");
    }

    static const int itemSide = 24;
    static const int spacing = 1;
    const int itemsPerRow = qMax(1, qFloor(double(option.rect.width() + spacing) / double(itemSide + spacing)));
    const int rows = qCeil((double)pixmaps.size() / (double)itemsPerRow);
    QListIterator<QString> it(pixmaps);
    painter->translate(option.rect.topLeft());
    for (int y = 0; y < rows; ++y) {
        for (int x = 0; x < itemsPerRow; ++x) {
            if (!it.hasNext()) {
                return;
            }
            // FIXME: inject this.
            auto icon = QIcon::fromTheme(it.next());
            // opt.icon.paint(painter, iconbox, Qt::AlignCenter, mode, state);
            const QPixmap pixmap;
            // itemSide
            QRect badgeRect(option.rect.width() - x * itemSide + qMax(x - 1, 0) * spacing - itemSide,
                            y * itemSide + qMax(y - 1, 0) * spacing, itemSide, itemSide);
            icon.paint(painter, badgeRect, Qt::AlignCenter, mode, state);
        }
    }
    painter->translate(-option.rect.topLeft());
}

static QSize viewItemTextSize(const QStyleOptionViewItem* option)
{
    QStyle* style = option->widget ? option->widget->style() : QApplication::style();
    QTextOption textOption;
    textOption.setWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
    QTextLayout textLayout;
    textLayout.setTextOption(textOption);
    textLayout.setFont(option->font);
    textLayout.setText(option->text);
    const int textMargin = style->pixelMetric(QStyle::PM_FocusFrameHMargin, option, option->widget) + 1;
    QRect bounds(0, 0, 100 - 2 * textMargin, 600);
    qreal height = 0, widthUsed = 0;
    viewItemTextLayout(textLayout, bounds.width(), height, widthUsed);
    const QSize size(qCeil(widthUsed), qCeil(height));
    return QSize(size.width() + 2 * textMargin, size.height());
}

namespace {
const QColor cardBackground(QStringLiteral("#111B2B"));
const QColor cardHover(QStringLiteral("#18273B"));
const QColor cardSelection(QStringLiteral("#172F3A"));
const QColor cardOutline(QStringLiteral("#2B4058"));
const QColor cardAccent(QStringLiteral("#68E5EA"));
const QColor cardText(QStringLiteral("#EFF7FF"));
const QColor cardMuted(QStringLiteral("#A7B9CF"));

const InstanceView* presentation(const QStyleOptionViewItem& option)
{
    const QWidget* widget = option.widget;
    while (widget) {
        if (const auto* view = qobject_cast<const InstanceView*>(widget))
            return view;
        widget = widget->parentWidget();
    }
    return nullptr;
}

// The resolved/cache label can be absent on a freshly imported local copy.
// The stored pin remains an honest offline label; custom patches have no
// such equivalence between their resolved version and rollback pin.
QString displayVersion(const ComponentPtr& component)
{
    if (!component || !component->isEnabled())
        return {};
    const QString resolved = component->getVersion();
    return resolved.isEmpty() && !component->isCustom() ? component->m_version : resolved;
}

QString description(const QModelIndex& index)
{
    auto* instance = static_cast<MinecraftInstance*>(index.data(InstanceList::InstancePointerRole).value<void*>());
    if (!instance || !instance->getPackProfile())
        return {};
    PackProfile* profile = instance->getPackProfile();
    const QString minecraft = displayVersion(profile->getComponent(QStringLiteral("net.minecraft")));
    if (minecraft.isEmpty())
        return {};
    const std::pair<const char*, const char*> loaders[] = {
        { "net.fabricmc.fabric-loader", "Fabric" },
        { "org.quiltmc.quilt-loader", "Quilt" },
        { "net.minecraftforge", "Forge" },
        { "net.neoforged", "NeoForge" },
        { "com.mumfrey.liteloader", "LiteLoader" },
    };
    QStringList names;
    for (const auto& [id, label] : loaders) {
        auto component = profile->getComponent(QString::fromLatin1(id));
        if (component && component->isEnabled()) {
            const QString version = displayVersion(component);
            const QString name = QString::fromLatin1(label);
            names.append(version.isEmpty() ? name : name + u' ' + version);
        }
    }
    return minecraft + QStringLiteral("  ·  ") + (names.isEmpty() ? QObject::tr("Vanilla") : names.join(QStringLiteral(" / ")));
}

int graphicsHeight(int width)
{
    return qBound(74, qRound(width * 0.275), 116);
}

QFont labelFont(QFont font, bool title)
{
    const int pixels = QFontInfo(font).pixelSize();
    font.setPixelSize(qMax(pixels, title ? 16 : 13));
    font.setWeight(title ? QFont::DemiBold : QFont::Normal);
    return font;
}

void titleLine(QPainter* painter, const QRect& rect, const QString& text, const QColor& color, const QFont& font)
{
    if (rect.isEmpty())
        return;
    painter->setFont(font);
    painter->setPen(color);
    painter->drawText(rect, Qt::AlignLeading | Qt::AlignVCenter,
                      painter->fontMetrics().elidedText(text, Qt::ElideRight, rect.width()));
}

void pencil(QPainter* painter, const QRect& rect, const QColor& ink, const QColor& background)
{
    painter->setPen(Qt::NoPen);
    painter->setBrush(background);
    painter->drawRoundedRect(rect, 7, 7);
    painter->save();
    painter->translate(QRectF(rect).center());
    painter->setBrush(Qt::NoBrush);
    painter->setPen(QPen(ink, 1.5, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    QPolygonF shape;
    shape << QPointF(-6, 6) << QPointF(-5, 1.8) << QPointF(3.2, -6.4)
          << QPointF(6.6, -3) << QPointF(-1.6, 5.2) << QPointF(-6, 6);
    painter->drawPolyline(shape);
    painter->drawLine(QPointF(1.7,-4.9), QPointF(5.1,-1.5));
    painter->restore();
}

void paintCard(QPainter* painter, const QStyleOptionViewItem& opt, const QModelIndex& index, const InstanceView* view)
{
    const bool modern = view->usesIllustratedTiles();
    const bool compact = view->compactList();
    const bool selected = opt.state.testFlag(QStyle::State_Selected);
    const bool enabled = opt.state.testFlag(QStyle::State_Enabled);
    const bool hovered = opt.state.testFlag(QStyle::State_MouseOver);
    const bool focused = opt.state.testFlag(QStyle::State_HasFocus);
    const QColor accent = modern ? cardAccent : opt.palette.color(QPalette::Highlight);
    const QColor ink = !enabled ? opt.palette.color(QPalette::Disabled, QPalette::Text)
                              : modern ? cardText
                                       : opt.palette.color(selected ? QPalette::HighlightedText : QPalette::Text);
    const QColor secondary = modern && enabled ? cardMuted : ink;
    const QColor fill = modern ? selected ? cardSelection : hovered ? cardHover : cardBackground
                                : opt.palette.color(selected ? QPalette::Highlight : hovered ? QPalette::AlternateBase : QPalette::Base);
    const QRectF frame = QRectF(opt.rect).adjusted(1, 1, -1, -1);
    const qreal radius = compact ? 7 : 12;
    QPainterPath clip;
    clip.addRoundedRect(frame, radius, radius);
    painter->save();
    painter->setRenderHint(QPainter::Antialiasing);
    painter->setClipPath(clip);
    painter->fillPath(clip, fill);
    const QFont titleFont = labelFont(opt.font, true);
    const QFont metadataFont = labelFont(opt.font, false);
    const int titleHeight = QFontMetrics(titleFont).height();
    const int metadataHeight = QFontMetrics(metadataFont).height();
    const int heading = compact ? opt.rect.top() + 6 : opt.rect.top() + graphicsHeight(opt.rect.width()) + 8;
    const int padding = compact ? 54 : 14;
    const QRect edit = ListViewDelegate::editButtonRect(opt.rect, compact, opt.direction);
    QRect textRect(opt.rect.left() + padding, heading, qMax(0, opt.rect.width() - padding - 52), titleHeight);
    textRect = QStyle::visualRect(opt.direction, opt.rect, textRect);
    if (!compact) {
        const QRect artRect(opt.rect.left(), opt.rect.top(), opt.rect.width(), graphicsHeight(opt.rect.width()));
        const QString instanceId = index.data(InstanceList::InstanceIDRole).toString();
        const qreal dpr = painter->device()->devicePixelRatioF();
        const QPixmap art = DeepFreezeArt::cover(instanceId, artRect.size(), dpr);
        if (!art.isNull()) {
            painter->drawPixmap(artRect, art);
        } else {
            painter->fillRect(artRect, cardHover);
            opt.icon.paint(painter, artRect, Qt::AlignCenter);
        }
        if (selected) {
            const QRect spot = QStyle::visualRect(opt.direction, opt.rect,
                                                    QRect(opt.rect.left() + 10, opt.rect.top() + 10, 23, 23));
            painter->setPen(Qt::NoPen);
            painter->setBrush(accent);
            painter->drawEllipse(spot);
            QPolygonF tick;
            const QPointF center = QRectF(spot).center();
            tick << center + QPointF(-4.5, 0) << center + QPointF(-1.5, 3) << center + QPointF(4.5, -4);
            painter->setPen(QPen(QColor(QStringLiteral("#0B2026")), 1.7, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            painter->drawPolyline(tick);
        }
    } else {
        const QRect icon(opt.rect.left() + 9, opt.rect.center().y() - 15, 30, 30);
        opt.icon.paint(painter, QStyle::visualRect(opt.direction, opt.rect, icon), Qt::AlignCenter, enabled ? QIcon::Normal : QIcon::Disabled);
    }
    titleLine(painter, textRect, index.data(Qt::DisplayRole).toString(), ink, titleFont);
    textRect.translate(0, titleHeight + 2);
    textRect.setHeight(metadataHeight);
    titleLine(painter, textRect, description(index), secondary, metadataFont);
    if (enabled && opt.rect.width() >= 120)
        pencil(painter, edit, modern && (selected || hovered) ? accent : secondary,
               modern ? (selected ? QColor(QStringLiteral("#193C48")) : cardHover) : fill);
    if (auto* instance = static_cast<BaseInstance*>(index.data(InstanceList::InstancePointerRole).value<void*>());
        instance && (instance->isRunning() || instance->hasCrashed() || instance->hasVersionBroken())) {
        const int side = 20;
        const int x = opt.rect.right() - (compact ? 59 : 28);
        const int y = opt.rect.top() + 8;
        QIcon::fromTheme(instance->isRunning() ? QStringLiteral("status-running") : QStringLiteral("status-bad"))
            .paint(painter, QStyle::visualRect(opt.direction, opt.rect, QRect(x,y,side,side)));
    }
    painter->restore();
    painter->save();
    painter->setRenderHint(QPainter::Antialiasing);
    painter->setBrush(Qt::NoBrush);
    const QColor edge = modern ? (selected || focused ? accent : cardOutline) : (focused ? opt.palette.color(QPalette::Text) : opt.palette.color(QPalette::Mid));
    painter->setPen(QPen(edge, selected || focused ? 2.0 : 1.0, focused && !selected ? Qt::DashLine : Qt::SolidLine));
    painter->drawRoundedRect(frame, radius, radius);
    painter->restore();
}
}  // namespace

QRect ListViewDelegate::editButtonRect(const QRect& rect, bool compact, Qt::LayoutDirection direction)
{
    if (rect.width() < 120 || rect.height() < 33)
        return {};
    const int side = 34;
    const int y = compact ? rect.center().y() - side / 2 : rect.bottom() - side - 15;
    return QStyle::visualRect(direction, rect, QRect(rect.right() - side - 14, y, side, side));
}

void ListViewDelegate::paint(QPainter* painter, const QStyleOptionViewItem& option, const QModelIndex& index) const
{
    QStyleOptionViewItem opt = option;
    initStyleOption(&opt, index);
    if (const auto* view = presentation(opt); view && (view->usesIllustratedTiles() || view->compactList())) {
        paintCard(painter, opt, index, view);
        return;
    }
    painter->save();
    painter->setClipRect(opt.rect);

    opt.features |= QStyleOptionViewItem::WrapText;
    opt.text = index.data().toString();
    opt.textElideMode = Qt::ElideRight;
    opt.displayAlignment = Qt::AlignTop | Qt::AlignHCenter;

    QStyle* style = opt.widget ? opt.widget->style() : QApplication::style();

    const int iconSize = 48;
    QRect iconbox = opt.rect;
    const int textMargin = style->pixelMetric(QStyle::PM_FocusFrameHMargin, 0, opt.widget) + 1;
    QRect textRect = opt.rect;
    QRect textHighlightRect = textRect;
    // clip the decoration on top, remove width padding
    textRect.adjust(textMargin, iconSize + textMargin + 5, -textMargin, 0);

    textHighlightRect.adjust(0, iconSize + 5, 0, 0);

    // draw background
    drawSelectionRect(painter, opt, textHighlightRect);

    // icon mode and state, also used for badges
    QIcon::Mode mode = QIcon::Normal;
    if (!(opt.state & QStyle::State_Enabled))
        mode = QIcon::Disabled;
    else if (opt.state & QStyle::State_Selected)
        mode = QIcon::Selected;
    QIcon::State state = opt.state & QStyle::State_Open ? QIcon::On : QIcon::Off;

    // draw the icon
    {
        iconbox.setHeight(iconSize);
        opt.icon.paint(painter, iconbox, Qt::AlignCenter, mode, state);
    }
    // set the text colors
    QPalette::ColorGroup cg = opt.state & QStyle::State_Enabled ? QPalette::Normal : QPalette::Disabled;
    if (cg == QPalette::Normal && !(opt.state & QStyle::State_Active))
        cg = QPalette::Inactive;
    if (opt.state & QStyle::State_Selected) {
        painter->setPen(opt.palette.color(cg, QPalette::HighlightedText));
    } else {
        painter->setPen(opt.palette.color(cg, QPalette::Text));
    }

    // draw the text
    QTextOption textOption;
    textOption.setWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
    textOption.setTextDirection(opt.direction);
    textOption.setAlignment(QStyle::visualAlignment(opt.direction, opt.displayAlignment));
    QTextLayout textLayout;
    textLayout.setTextOption(textOption);
    textLayout.setFont(opt.font);
    textLayout.setText(opt.text);

    qreal width, height;
    viewItemTextLayout(textLayout, textRect.width(), height, width);

    const int lineCount = textLayout.lineCount();

    const QRect layoutRect = QStyle::alignedRect(opt.direction, opt.displayAlignment, QSize(textRect.width(), int(height)), textRect);
    const QPointF position = layoutRect.topLeft();
    for (int i = 0; i < lineCount; ++i) {
        const QTextLine line = textLayout.lineAt(i);
        line.draw(painter, position);
    }

    // FIXME: this really has no business of being here. Make generic.
    auto instance = (BaseInstance*)index.data(InstanceList::InstancePointerRole).value<void*>();
    if (instance) {
        drawBadges(painter, opt, instance, mode, state);
    }

    painter->restore();
}

QSize ListViewDelegate::sizeHint(const QStyleOptionViewItem& option, const QModelIndex& index) const
{
    QStyleOptionViewItem opt = option;
    initStyleOption(&opt, index);
    if (const auto* view = presentation(opt); view && (view->usesIllustratedTiles() || view->compactList())) {
        const int lines = QFontMetrics(labelFont(opt.font, true)).height() + QFontMetrics(labelFont(opt.font, false)).height();
        const int width = opt.rect.width() > 0 ? opt.rect.width() : 340;
        const int textHeight = qMax(60, lines + 20);
        return QSize(width, view->compactList() ? qMax(54, lines + 16) : graphicsHeight(width) + textHeight);
    }
    opt.features |= QStyleOptionViewItem::WrapText;
    opt.text = index.data().toString();
    opt.textElideMode = Qt::ElideRight;
    opt.displayAlignment = Qt::AlignTop | Qt::AlignHCenter;

    QStyle* style = opt.widget ? opt.widget->style() : QApplication::style();
    const int textMargin = style->pixelMetric(QStyle::PM_FocusFrameHMargin, &option, opt.widget) + 1;
    int height = 48 + textMargin * 2 + 5;  // TODO: turn constants into variables
    QSize szz = viewItemTextSize(&opt);
    height += szz.height();
    // FIXME: maybe the icon items could scale and keep proportions?
    QSize sz(100, height);
    return sz;
}

class NoReturnTextEdit : public QTextEdit {
    Q_OBJECT
   public:
    explicit NoReturnTextEdit(QWidget* parent) : QTextEdit(parent)
    {
        setTextInteractionFlags(Qt::TextEditorInteraction);
        setHorizontalScrollBarPolicy(Qt::ScrollBarPolicy::ScrollBarAlwaysOff);
        setVerticalScrollBarPolicy(Qt::ScrollBarPolicy::ScrollBarAlwaysOff);
    }
    bool event(QEvent* event) override
    {
        auto eventType = event->type();
        if (eventType == QEvent::KeyPress || eventType == QEvent::KeyRelease) {
            QKeyEvent* keyEvent = static_cast<QKeyEvent*>(event);
            auto key = keyEvent->key();
            if ((key == Qt::Key_Return || key == Qt::Key_Enter) && eventType == QEvent::KeyPress) {
                emit editingDone();
                return true;
            }
            if (key == Qt::Key_Tab) {
                return true;
            }
        }
        return QTextEdit::event(event);
    }
   signals:
    void editingDone();
};

void ListViewDelegate::updateEditorGeometry(QWidget* editor,
                                            const QStyleOptionViewItem& option,
                                            [[maybe_unused]] const QModelIndex& index) const
{
    if (const auto* view = presentation(option); view && (view->usesIllustratedTiles() || view->compactList())) {
        QRect r = option.rect.adjusted(8, view->compactList() ? 3 : graphicsHeight(option.rect.width()) + 3, -8, -3);
        editor->setGeometry(r);
        return;
    }
    const int iconSize = 48;
    QRect textRect = option.rect;
    textRect.adjust(0, iconSize + 5, 0, 0);
    editor->setGeometry(textRect);
}

void ListViewDelegate::setEditorData(QWidget* editor, const QModelIndex& index) const
{
    auto text = index.data(Qt::EditRole).toString();
    QTextEdit* realEditor = qobject_cast<NoReturnTextEdit*>(editor);
    realEditor->setAlignment(Qt::AlignHCenter | Qt::AlignTop);
    realEditor->append(text);
    realEditor->selectAll();
    realEditor->document()->clearUndoRedoStacks();
}

void ListViewDelegate::setModelData(QWidget* editor, QAbstractItemModel* model, const QModelIndex& index) const
{
    QTextEdit* realEditor = qobject_cast<NoReturnTextEdit*>(editor);
    QString text = realEditor->toPlainText();
    const auto before = model->data(index).toString();
    if (model->setData(index, text)) {
        emit textChanged(before, model->data(index).toString());
    }
}

QWidget* ListViewDelegate::createEditor(QWidget* parent,
                                        [[maybe_unused]] const QStyleOptionViewItem& option,
                                        [[maybe_unused]] const QModelIndex& index) const
{
    auto editor = new NoReturnTextEdit(parent);
    connect(editor, &NoReturnTextEdit::editingDone, this, &ListViewDelegate::editingDone);
    return editor;
}

void ListViewDelegate::editingDone()
{
    NoReturnTextEdit* editor = qobject_cast<NoReturnTextEdit*>(sender());
    emit commitData(editor);
    emit closeEditor(editor);
}

#include "InstanceDelegate.moc"
