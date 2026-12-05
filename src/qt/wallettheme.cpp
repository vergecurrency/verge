// Copyright (c) 2026 The Verge Core developers
// Distributed under the MIT software license, see the accompanying file COPYING.

#include <qt/wallettheme.h>

#include <logging.h>

#include <QApplication>
#include <QCache>
#include <QFile>
#include <QFontDatabase>
#include <QDialog>
#include <QEvent>
#include <QIconEngine>
#include <QImage>
#include <QLabel>
#include <QMap>
#include <QPainter>
#include <QPalette>
#include <QSettings>
#include <QStyleFactory>
#include <QStyle>

namespace {
QString LoadFont(const QString& resource, const QString& fallback)
{
    const int id = QFontDatabase::addApplicationFont(resource);
    const QStringList families = QFontDatabase::applicationFontFamilies(id);
    if (families.isEmpty()) {
        LogPrintf("GUI: Unable to load font %s\n", resource.toStdString());
        return fallback;
    }
    return families.first();
}

QString headingFamily = QStringLiteral("Space Grotesk");
QString fixedFamily = QStringLiteral("JetBrains Mono");
QString selectedTheme = QStringLiteral("retrowave");

struct ThemeColors {
    QColor window, surface, raised, text, muted, border;
    QColor primary, primaryText, secondary, positive, negative, warning;
    bool light;
};

ThemeColors Colors()
{
    if (selectedTheme == QLatin1String("aurora")) {
        return {"#111716", "#192220", "#26312e", "#edf5f1", "#a3b6ad", "#3a5047",
            "#83e6be", "#10251d", "#c5a8f2", "#83e6be", "#ff8eab", "#eac77e", false};
    }
    if (selectedTheme == QLatin1String("ember")) {
        return {"#171416", "#231d21", "#32292e", "#f7eff2", "#b9a9b0", "#51404a",
            "#ff9a8b", "#311710", "#f2ca7c", "#85dbbd", "#ff879e", "#f2ca7c", false};
    }
    if (selectedTheme == QLatin1String("daylight")) {
        return {"#f3f5f7", "#ffffff", "#e7edf1", "#1d2935", "#546473", "#c5cfd8",
            "#087781", "#ffffff", "#a3337e", "#14734e", "#b12c4c", "#86560b", true};
    }
    if (selectedTheme == QLatin1String("arcade")) {
        return {"#14151a", "#1e2027", "#2c3039", "#f4f7ee", "#afb6c4", "#424957",
            "#d6f75d", "#1e2509", "#6dafff", "#76e3ad", "#ff7aa8", "#ffce6c", false};
    }
    return {"#101215", "#171a1f", "#242930", "#edf1f5", "#9ca6b3", "#363e48",
        "#57e2e5", "#102023", "#ef95ce", "#67d7ad", "#ff7185", "#f5c979", false};
}

QColor Blend(const QColor& base, const QColor& tint, double amount)
{
    return QColor::fromRgbF(base.redF() * (1 - amount) + tint.redF() * amount,
        base.greenF() * (1 - amount) + tint.greenF() * amount,
        base.blueF() * (1 - amount) + tint.blueF() * amount);
}

QString StyleSheet()
{
    QFile resource(QStringLiteral(":/styles/retrowave"));
    if (!resource.open(QIODevice::ReadOnly)) {
        LogPrintf("GUI: Unable to load wallet stylesheet\n");
        return {};
    }
    const ThemeColors c = Colors();
    const QMap<QString, QColor> tokens = {
        {"window", c.window}, {"surface", c.surface}, {"raised", c.raised},
        {"text", c.text}, {"muted", c.muted}, {"border", c.border},
        {"primary", c.primary}, {"primaryText", c.primaryText}, {"secondary", c.secondary},
        {"positive", c.positive}, {"negative", c.negative}, {"warning", c.warning},
        {"hover", Blend(c.raised, c.text, 0.05)}, {"pressed", Blend(c.surface, c.primary, 0.06)},
        {"focus", Blend(c.surface, c.primary, 0.04)}, {"subtle", Blend(c.window, c.surface, 0.5)},
        {"selection", Blend(c.surface, c.primary, c.light ? 0.13 : 0.18)},
        {"selectionText", c.text}, {"borderStrong", Blend(c.border, c.text, 0.27)},
        {"divider", Blend(c.window, c.border, 0.75)},
        {"disabled", Blend(c.muted, c.window, 0.32)},
        {"disabledBg", Blend(c.window, c.surface, 0.6)},
        {"primaryHover", Blend(c.primary, c.light ? QColor(Qt::black) : QColor(Qt::white), 0.12)},
        {"primaryDisabled", Blend(c.window, c.primary, 0.16)},
        {"primaryDisabledText", Blend(c.muted, c.primary, 0.2)},
        {"dangerBg", Blend(c.surface, c.negative, 0.12)},
        {"warningBg", Blend(c.surface, c.warning, 0.12)},
        {"secondaryBg", Blend(c.surface, c.secondary, 0.10)},
        {"secondaryHover", Blend(c.raised, c.secondary, 0.13)},
        {"secondaryBorder", Blend(c.border, c.secondary, 0.30)},
        {"popup", Blend(c.surface, c.raised, 0.3)},
        {"popupBorder", WalletTheme::color(WalletTheme::Color::PopupBorder)}
    };
    QString sheet = QString::fromUtf8(resource.readAll());
    for (auto it = tokens.cbegin(); it != tokens.cend(); ++it) {
        sheet.replace(QStringLiteral("@%1@").arg(it.key()), it.value().name());
    }
    sheet.replace(QStringLiteral("@indicatorVariant@"), c.light ? QStringLiteral("-light") : QString());
    return sheet;
}

class PopupOutline : public QWidget
{
public:
    explicit PopupOutline(QWidget* parent) : QWidget(parent)
    {
        setObjectName(QStringLiteral("WalletPopupOutline"));
        setAttribute(Qt::WA_TransparentForMouseEvents);
        setAttribute(Qt::WA_NoSystemBackground);
        setAttribute(Qt::WA_TranslucentBackground);
        setFocusPolicy(Qt::NoFocus);
    }
protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter painter(this);
        painter.setPen(WalletTheme::color(WalletTheme::Color::PopupBorder));
        painter.drawRect(rect().adjusted(0, 0, -1, -1));
    }
};

class PopupFrames : public QObject
{
public:
    explicit PopupFrames(QObject* parent) : QObject(parent) {}
    bool eventFilter(QObject* watched, QEvent* event) override
    {
        if (event->type() == QEvent::Resize || event->type() == QEvent::WindowActivate) {
            if (QWidget* widget = qobject_cast<QWidget*>(watched)) {
                if (widget->property("walletPopup").toBool()) {
                    if (QWidget* outline = widget->findChild<QWidget*>(QStringLiteral("WalletPopupOutline"), Qt::FindDirectChildrenOnly)) {
                        outline->setGeometry(widget->rect());
                        outline->raise();
                    }
                }
            }
        }
        if (event->type() == QEvent::Show || event->type() == QEvent::ParentChange) {
            if (QWidget* widget = qobject_cast<QWidget*>(watched)) {
                const bool popup = widget->isWindow() && (qobject_cast<QDialog*>(widget)
                    || widget->objectName() == QLatin1String("RPCConsole"));
                if (widget->property("walletPopup").toBool() != popup) {
                    widget->setProperty("walletPopup", popup);
                    widget->style()->unpolish(widget);
                    widget->style()->polish(widget);
                }
                QWidget* outline = widget->findChild<QWidget*>(QStringLiteral("WalletPopupOutline"), Qt::FindDirectChildrenOnly);
                if (popup) {
                    // Frameless title bars can cover the root stylesheet's border.
                    if (!outline) outline = new PopupOutline(widget);
                    outline->setGeometry(widget->rect());
                    outline->raise();
                    outline->show();
                } else if (outline) {
                    outline->hide();
                }
            }
        }
        return false;
    }
};

class ThemeIcon : public QIconEngine
{
    QIcon source;
    WalletTheme::IconTone tone;
public:
    ThemeIcon(const QIcon& icon, WalletTheme::IconTone iconTone) : source(icon), tone(iconTone) {}
    QIconEngine* clone() const override { return new ThemeIcon(source, tone); }
    QPixmap pixmap(const QSize& size, QIcon::Mode mode, QIcon::State state) override
    {
        return scaledPixmap(size, mode, state, 1);
    }
    QPixmap scaledPixmap(const QSize& size, QIcon::Mode mode, QIcon::State state, qreal scale)
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
        override
#endif
    {
        QPixmap original = source.pixmap(size * scale, QIcon::Normal, state);
        if (original.isNull()) return {};
        original.setDevicePixelRatio(1);
        QImage image(original.size(), QImage::Format_ARGB32_Premultiplied);
        image.fill(Qt::transparent);
        QPainter painter(&image);
        painter.drawPixmap(0, 0, original);
        painter.setCompositionMode(QPainter::CompositionMode_SourceIn);
        using Color = WalletTheme::Color;
        QColor tint = WalletTheme::color(tone == WalletTheme::IconTone::Primary ? Color::PrimaryText
            : state == QIcon::On ? Color::Primary
            : tone == WalletTheme::IconTone::Text ? Color::Text : Color::Icon);
        if (mode == QIcon::Disabled) tint = Blend(tint, WalletTheme::color(Color::Window), 0.5);
        painter.fillRect(image.rect(), tint);
        painter.end();
        image.setDevicePixelRatio(scale);
        return QPixmap::fromImage(image);
    }
    void paint(QPainter* painter, const QRect& rect, QIcon::Mode mode, QIcon::State state) override
    {
        painter->drawPixmap(rect, scaledPixmap(rect.size(), mode, state, painter->device()->devicePixelRatioF()));
    }
};
}

QStringList WalletTheme::themeIds()
{
    return {QStringLiteral("retrowave"), QStringLiteral("aurora"), QStringLiteral("ember"),
        QStringLiteral("daylight"), QStringLiteral("arcade")};
}

QString WalletTheme::themeLabel(const QString& id)
{
    if (id == QLatin1String("aurora")) return QApplication::translate("WalletTheme", "Aurora");
    if (id == QLatin1String("ember")) return QApplication::translate("WalletTheme", "Ember");
    if (id == QLatin1String("daylight")) return QApplication::translate("WalletTheme", "Daylight");
    if (id == QLatin1String("arcade")) return QApplication::translate("WalletTheme", "Arcade");
    return QApplication::translate("WalletTheme", "Retrowave");
}

QString WalletTheme::currentId() { return selectedTheme; }

QColor WalletTheme::color(Color role)
{
    const ThemeColors c = Colors();
    switch (role) {
    case Color::Window: return c.window;
    case Color::Surface: return c.surface;
    case Color::Raised: return c.raised;
    case Color::Text: return c.text;
    case Color::Muted: return c.muted;
    case Color::Border: return c.border;
    case Color::Primary: return c.primary;
    case Color::PrimaryText: return c.primaryText;
    case Color::Secondary: return c.secondary;
    case Color::Positive: return c.positive;
    case Color::Negative: return c.negative;
    case Color::Warning: return c.warning;
    case Color::Selection: return Blend(c.surface, c.primary, c.light ? 0.13 : 0.18);
    case Color::Icon: return c.light ? c.muted : Blend(c.muted, c.text, 0.22);
    case Color::PopupBorder: return Blend(c.border, c.primary, 0.26);
    }
    return c.text;
}

bool WalletTheme::setTheme(const QString& id, bool save)
{
    if (!themeIds().contains(id)) return false;
    selectedTheme = id;
    const ThemeColors c = Colors();

    QPalette palette;
    palette.setColor(QPalette::Window, c.window);
    palette.setColor(QPalette::WindowText, c.text);
    palette.setColor(QPalette::Base, c.surface);
    palette.setColor(QPalette::AlternateBase, Blend(c.surface, c.raised, 0.4));
    palette.setColor(QPalette::Text, c.text);
    palette.setColor(QPalette::Button, c.raised);
    palette.setColor(QPalette::ButtonText, c.text);
    palette.setColor(QPalette::BrightText, QColor("#ffffff"));
    palette.setColor(QPalette::Highlight, color(Color::Selection));
    palette.setColor(QPalette::HighlightedText, c.text);
    palette.setColor(QPalette::Link, c.primary);
    palette.setColor(QPalette::LinkVisited, c.secondary);
    palette.setColor(QPalette::ToolTipBase, c.raised);
    palette.setColor(QPalette::ToolTipText, c.text);
    palette.setColor(QPalette::PlaceholderText, c.muted);
    for (QPalette::ColorRole role : {QPalette::Text, QPalette::ButtonText, QPalette::WindowText}) {
        palette.setColor(QPalette::Disabled, role, Blend(c.muted, c.window, 0.32));
    }
    qApp->setPalette(palette);
    qApp->setStyleSheet(StyleSheet());
    for (QWidget* widget : QApplication::allWidgets()) widget->update();
    if (save) QSettings().setValue(QStringLiteral("uiTheme"), id);
    return true;
}

void WalletTheme::apply(QApplication& application)
{
    static bool initialized = false;
    if (!initialized) {
        application.setStyle(QStyleFactory::create(QStringLiteral("Fusion")));
        const QString family = LoadFont(QStringLiteral(":/fonts/inter"), application.font().family());
        headingFamily = LoadFont(QStringLiteral(":/fonts/space-grotesk"), family);
        fixedFamily = LoadFont(QStringLiteral(":/fonts/jetbrains-mono"), QFontDatabase::systemFont(QFontDatabase::FixedFont).family());
        QFont font(family, 10);
        font.setStyleHint(QFont::SansSerif);
        application.setFont(font);
        application.setApplicationDisplayName(name());
        application.installEventFilter(new PopupFrames(&application));
        initialized = true;
    }
    const QString saved = QSettings().value(QStringLiteral("uiTheme"), QStringLiteral("retrowave")).toString();
    if (!setTheme(saved)) setTheme(QStringLiteral("retrowave"));
}

QFont WalletTheme::headingFont(int pointSize)
{
    QFont font(headingFamily, pointSize);
    font.setWeight(QFont::DemiBold);
    return font;
}

QLabel* WalletTheme::pageTitle(const QString& text, QWidget* parent)
{
    QLabel* label = new QLabel(text, parent);
    label->setProperty("heading", true);
    label->setFont(headingFont(20));
    label->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
    return label;
}

void WalletTheme::polish(QWidget* root)
{
    QList<QWidget*> widgets = root->findChildren<QWidget*>();
    widgets.prepend(root);
    // Designer can polish a field before its controller assigns semantic names/properties.
    for (QWidget* widget : widgets) {
        widget->style()->unpolish(widget);
        widget->style()->polish(widget);
        widget->updateGeometry();
    }
}

QFont WalletTheme::fixedFont(int pointSize)
{
    QFont font(fixedFamily, pointSize);
    font.setStyleHint(QFont::Monospace);
    return font;
}

QString WalletTheme::name()
{
    return QStringLiteral("vergeQX");
}

QIcon WalletTheme::icon(const QString& name, bool primary)
{
    static QCache<QString, QIcon> cache(64);
    const QString key = (primary ? QStringLiteral("primary/") : QStringLiteral("normal/")) + name;
    if (const QIcon* cached = cache.object(key)) return *cached;
    const QIcon result = themedIcon(QIcon(QStringLiteral(":/lucide/") + name),
        primary ? IconTone::Primary : IconTone::Normal);
    cache.insert(key, new QIcon(result));
    return result;
}

QIcon WalletTheme::themedIcon(const QIcon& source, IconTone tone)
{
    return source.isNull() ? QIcon() : QIcon(new ThemeIcon(source, tone));
}
