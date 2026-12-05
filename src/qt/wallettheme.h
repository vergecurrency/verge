// Copyright (c) 2026 The Verge Core developers
// Distributed under the MIT software license, see the accompanying file COPYING.

#ifndef VERGE_QT_WALLETTHEME_H
#define VERGE_QT_WALLETTHEME_H

#include <QFont>
#include <QIcon>
#include <QColor>
#include <QStringList>

class QApplication;
class QLabel;
class QWidget;

namespace WalletTheme {
enum class Color {
    Window, Surface, Raised, Text, Muted, Border, Primary, PrimaryText,
    Secondary, Positive, Negative, Warning, Selection, Icon, PopupBorder
};
enum class IconTone { Normal, Text, Primary };
void apply(QApplication& application);
QStringList themeIds();
QString themeLabel(const QString& id);
QString currentId();
bool setTheme(const QString& id, bool save = false);
QColor color(Color role);
QString name();
QFont headingFont(int pointSize = 18);
QFont fixedFont(int pointSize = 10);
QIcon icon(const QString& name, bool primary = false);
QIcon themedIcon(const QIcon& source, IconTone tone = IconTone::Normal);
QLabel* pageTitle(const QString& text, QWidget* parent);
void polish(QWidget* root);
}

#endif // VERGE_QT_WALLETTHEME_H
