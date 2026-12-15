// SPDX-License-Identifier: GPL-3.0-only
#include "DeepFreezeTheme.h"

#include <QObject>

namespace {
// Mirror these colors in the scoped launcher chrome below.
const QColor window(0x0B, 0x11, 0x1D);
const QColor base(0x0F, 0x17, 0x25);
const QColor panel(0x11, 0x1B, 0x2B);
const QColor raised(0x18, 0x27, 0x3B);
const QColor ink(0xEF, 0xF7, 0xFF);
const QColor muted(0xA7, 0xB9, 0xCF);
const QColor disabledInk(0x82, 0x96, 0xAC);
const QColor accent(0x68, 0xE5, 0xEA);
const QColor accentText(0x09, 0x20, 0x29);
}  // namespace

QString DeepFreezeTheme::id()
{
    return QStringLiteral("deep-freeze");
}

QString DeepFreezeTheme::name()
{
    return QStringLiteral("Deep Freeze");
}

QString DeepFreezeTheme::tooltip()
{
    return QObject::tr("Dark polar colors with cyan highlights");
}

QPalette DeepFreezeTheme::colorScheme()
{
    QPalette palette;
    palette.setColor(QPalette::Window, window);
    palette.setColor(QPalette::WindowText, ink);
    palette.setColor(QPalette::Base, base);
    palette.setColor(QPalette::AlternateBase, panel);
    palette.setColor(QPalette::Text, ink);
    palette.setColor(QPalette::PlaceholderText, muted);
    palette.setColor(QPalette::Button, raised);
    palette.setColor(QPalette::ButtonText, ink);
    palette.setColor(QPalette::ToolTipBase, raised);
    palette.setColor(QPalette::ToolTipText, ink);
    palette.setColor(QPalette::BrightText, QColor(0xFF, 0x96, 0x9C));
    palette.setColor(QPalette::Link, accent);
    palette.setColor(QPalette::LinkVisited, QColor(0xD5, 0xBB, 0xF6));
    palette.setColor(QPalette::Highlight, accent);
    palette.setColor(QPalette::HighlightedText, accentText);
    palette.setColor(QPalette::Accent, accent);
    palette.setColor(QPalette::Light, QColor(0x39, 0x55, 0x76));
    palette.setColor(QPalette::Midlight, QColor(0x22, 0x36, 0x4D));
    palette.setColor(QPalette::Mid, QColor(0x30, 0x44, 0x5E));
    palette.setColor(QPalette::Dark, base);
    palette.setColor(QPalette::Shadow, QColor(0x06, 0x0A, 0x13));
    palette.setColor(QPalette::Disabled, QPalette::WindowText, disabledInk);
    palette.setColor(QPalette::Disabled, QPalette::Text, disabledInk);
    palette.setColor(QPalette::Disabled, QPalette::ButtonText, disabledInk);
    palette.setColor(QPalette::Disabled, QPalette::PlaceholderText, disabledInk);
    palette.setColor(QPalette::Disabled, QPalette::Link, disabledInk);
    palette.setColor(QPalette::Disabled, QPalette::LinkVisited, disabledInk);
    palette.setColor(QPalette::Disabled, QPalette::Highlight, raised);
    palette.setColor(QPalette::Disabled, QPalette::HighlightedText, disabledInk);
    palette.setColor(QPalette::Disabled, QPalette::Accent, disabledInk);
    return palette;
}

double DeepFreezeTheme::fadeAmount()
{
    return 0.4;
}

QColor DeepFreezeTheme::fadeColor()
{
    return window;
}

bool DeepFreezeTheme::hasStyleSheet()
{
    return true;
}

QString DeepFreezeTheme::appStyleSheet()
{
    // Do not resize or recolor every button: native Fusion controls and the
    // main-window layout own editor geometry, icons and keyboard behavior.
    return QString::fromLatin1(R"QSS(
QToolTip {
    color: #EFF7FF;
    background-color: #18273B;
    border: 1px solid #536A86;
    padding: 5px 8px;
}

QWidget#deepFreezeHeader,
QMainWindow QStatusBar#statusBar {
    background-color: #0F1725;
}
QWidget#deepFreezeHeader {
    border-bottom: 1px solid #30445E;
}
QMainWindow QStatusBar#statusBar {
    color: #A7B9CF;
    border-top: 1px solid #30445E;
}
QLabel#deepFreezeBrand {
    color: #EFF7FF;
    font-size: 19px;
    font-weight: 700;
}
QLabel#deepFreezeHeroTitle {
    color: #EFF7FF;
    font-size: 30px;
    font-weight: 700;
}
QLabel#deepFreezeHeroMeta {
    color: #C6D9EF;
}
QLabel#deepFreezeHeroBadge {
    color: #68E5EA;
    font-weight: 700;
}
QLabel#deepFreezeCollectionTitle {
    color: #EFF7FF;
    font-size: 20px;
    font-weight: 700;
}
QLabel#deepFreezeEmpty {
    color: #A7B9CF;
}

/* The hero and its cover are painted by the native hero widget. */
QAbstractButton#deepFreezeNavInstances,
QAbstractButton#deepFreezeNavLog,
QAbstractButton#deepFreezeNavSettings,
QAbstractButton#deepFreezeAccount {
    color: #A7B9CF;
    background-color: transparent;
    border: 1px solid transparent;
    border-radius: 9px;
    padding: 4px 11px;
    font-weight: 600;
}
QAbstractButton#deepFreezeNavInstances:hover,
QAbstractButton#deepFreezeNavLog:hover,
QAbstractButton#deepFreezeNavSettings:hover,
QAbstractButton#deepFreezeAccount:hover {
    color: #EFF7FF;
    background-color: #18273B;
}
QAbstractButton#deepFreezeNavInstances:checked,
QAbstractButton#deepFreezeNavLog:checked,
QAbstractButton#deepFreezeNavSettings:checked {
    color: #68E5EA;
    background-color: #153542;
}

QLineEdit#deepFreezeSearch,
QComboBox#deepFreezeGroup {
    color: #EFF7FF;
    background-color: #111B2B;
    border: 1px solid #30445E;
    border-radius: 8px;
    padding: 4px 8px;
}
QAbstractButton#deepFreezeGrid,
QAbstractButton#deepFreezeList,
QAbstractButton#deepFreezeImport,
QAbstractButton#deepFreezeEdit,
QAbstractButton#deepFreezeFolder,
QAbstractButton#deepFreezeMods,
QAbstractButton#deepFreezeOverflow {
    color: #EFF7FF;
    background-color: #18273B;
    border: 1px solid #30445E;
    border-radius: 8px;
    padding: 4px 8px;
    font-weight: 600;
}
QAbstractButton#deepFreezeGrid:hover,
QAbstractButton#deepFreezeList:hover,
QAbstractButton#deepFreezeImport:hover,
QAbstractButton#deepFreezeEdit:hover,
QAbstractButton#deepFreezeFolder:hover,
QAbstractButton#deepFreezeMods:hover,
QAbstractButton#deepFreezeOverflow:hover {
    background-color: #21354C;
    border-color: #536A86;
}
QAbstractButton#deepFreezeGrid:checked,
QAbstractButton#deepFreezeList:checked {
    background-color: #17323E;
    color: #68E5EA;
    border-color: #42616E;
}

QAbstractButton#deepFreezeLaunch,
QAbstractButton#deepFreezeCreate {
    color: #092029;
    background-color: #68E5EA;
    border: 1px solid #68E5EA;
    border-radius: 8px;
    padding: 5px 12px;
    font-weight: 700;
}
QAbstractButton#deepFreezeLaunch:hover,
QAbstractButton#deepFreezeCreate:hover {
    background-color: #9AF2F1;
    border-color: #9AF2F1;
}
QAbstractButton#deepFreezeLaunch:pressed,
QAbstractButton#deepFreezeCreate:pressed {
    background-color: #48BFC8;
    border-color: #48BFC8;
}

QAbstractButton#deepFreezeNavInstances:focus,
QAbstractButton#deepFreezeNavLog:focus,
QAbstractButton#deepFreezeNavSettings:focus,
QAbstractButton#deepFreezeAccount:focus,
QAbstractButton#deepFreezeImport:focus,
QAbstractButton#deepFreezeEdit:focus,
QAbstractButton#deepFreezeFolder:focus,
QAbstractButton#deepFreezeMods:focus,
QAbstractButton#deepFreezeOverflow:focus,
QAbstractButton#deepFreezeGrid:focus,
QAbstractButton#deepFreezeList:focus,
QLineEdit#deepFreezeSearch:focus,
QComboBox#deepFreezeGroup:focus {
    border-color: #68E5EA;
}
QAbstractButton#deepFreezeLaunch:focus,
QAbstractButton#deepFreezeCreate:focus {
    border: 2px solid #163745;
    padding: 4px 11px;
}
QAbstractButton#deepFreezeNavInstances:disabled,
QAbstractButton#deepFreezeNavLog:disabled,
QAbstractButton#deepFreezeNavSettings:disabled,
QAbstractButton#deepFreezeAccount:disabled,
QAbstractButton#deepFreezeLaunch:disabled,
QAbstractButton#deepFreezeCreate:disabled,
QAbstractButton#deepFreezeImport:disabled,
QAbstractButton#deepFreezeEdit:disabled,
QAbstractButton#deepFreezeFolder:disabled,
QAbstractButton#deepFreezeMods:disabled,
QAbstractButton#deepFreezeOverflow:disabled,
QAbstractButton#deepFreezeGrid:disabled,
QAbstractButton#deepFreezeList:disabled,
QComboBox#deepFreezeGroup:disabled,
QLineEdit#deepFreezeSearch:disabled {
    color: #8296AC;
    background-color: #18273B;
    border-color: #30445E;
}
)QSS");
}
