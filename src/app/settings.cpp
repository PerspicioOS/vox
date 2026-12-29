// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Perspicio OS
#include "settings.h"

#include <QCoreApplication>
#include <QFontDatabase>
#include <QKeySequence>
#include <QVariantMap>

namespace {

struct ShortcutDef {
    const char *action;
    const char *name;           // mostrado nas configurações
    const char *sequence;
};

// Atalhos convencionais dos terminais do Linux. Nenhum usa Ctrl sem Shift com letra: Ctrl+C,
// Ctrl+D, Ctrl+Z, Ctrl+L, Ctrl+R, Ctrl+W, Ctrl+Q… continuam sendo do shell e dos programas.
const ShortcutDef kShortcuts[] = {
    {"newTab",     QT_TRANSLATE_NOOP("Vox", "Nova aba"),          "Ctrl+Shift+T"},
    {"newWindow",  QT_TRANSLATE_NOOP("Vox", "Nova janela"),       "Ctrl+Shift+N"},
    {"closeTab",   QT_TRANSLATE_NOOP("Vox", "Fechar aba"),        "Ctrl+Shift+W"},
    {"copy",       QT_TRANSLATE_NOOP("Vox", "Copiar"),            "Ctrl+Shift+C"},
    {"paste",      QT_TRANSLATE_NOOP("Vox", "Colar"),             "Ctrl+Shift+V"},
    {"find",       QT_TRANSLATE_NOOP("Vox", "Localizar"),         "Ctrl+Shift+F"},
    {"zoomIn",     QT_TRANSLATE_NOOP("Vox", "Aumentar fonte"),    "Ctrl++"},
    {"zoomOut",    QT_TRANSLATE_NOOP("Vox", "Diminuir fonte"),    "Ctrl+-"},
    {"zoomReset",  QT_TRANSLATE_NOOP("Vox", "Restaurar fonte"),   "Ctrl+0"},
    {"nextTab",    QT_TRANSLATE_NOOP("Vox", "Próxima aba"),       "Ctrl+PgDown"},
    {"prevTab",    QT_TRANSLATE_NOOP("Vox", "Aba anterior"),      "Ctrl+PgUp"},
    {"fullScreen", QT_TRANSLATE_NOOP("Vox", "Tela cheia"),        "F11"},
};

const ShortcutDef *findDef(const QString &action)
{
    for (const ShortcutDef &d : kShortcuts)
        if (action == QLatin1String(d.action))
            return &d;
    return nullptr;
}

QString normalized(const QString &sequence)
{
    const QKeySequence ks(sequence, QKeySequence::PortableText);
    return ks.toString(QKeySequence::PortableText);
}

QString pick(const QString &v, std::initializer_list<const char *> allowed, const char *fallback)
{
    for (const char *a : allowed)
        if (v == QLatin1String(a))
            return v;
    return QString::fromLatin1(fallback);
}

}   // namespace

Settings::Settings(QObject *parent)
    : QObject(parent)
    , m_s(QStringLiteral("Perspicio"), QStringLiteral("Vox"))
{
}

Settings::Settings(const QString &file, QObject *parent)
    : QObject(parent)
    , m_s(file, QSettings::IniFormat)
{
}

void Settings::set(const char *key, const QVariant &value)
{
    const QString k = QString::fromLatin1(key);
    if (m_s.value(k) == value)
        return;
    m_s.setValue(k, value);
    emit changed();
}

// ---------- Aparência ----------

QString Settings::theme() const
{
    return pick(m_s.value(QStringLiteral("appearance/theme")).toString(), {"system", "light", "dark"}, "system");
}
void Settings::setTheme(const QString &v) { set("appearance/theme", pick(v, {"system", "light", "dark"}, "system")); }

QString Settings::fontFamily() const { return m_s.value(QStringLiteral("appearance/fontFamily")).toString(); }
void Settings::setFontFamily(const QString &v) { set("appearance/fontFamily", v.trimmed()); }

qreal Settings::defaultFontSize() const
{
    const QFont f = QFontDatabase::systemFont(QFontDatabase::FixedFont);
    return f.pointSizeF() > 0 ? f.pointSizeF() : 10.0;
}

qreal Settings::fontSize() const
{
    return qBound(kMinFontSize, m_s.value(QStringLiteral("appearance/fontSize"), defaultFontSize()).toReal(), kMaxFontSize);
}
void Settings::setFontSize(qreal v) { set("appearance/fontSize", qBound(kMinFontSize, qRound(v * 2) / 2.0, kMaxFontSize)); }

int Settings::opacity() const
{
    return qBound(kMinOpacity, m_s.value(QStringLiteral("appearance/opacity"), kMinOpacity).toInt(), 100);
}
void Settings::setOpacity(int v) { set("appearance/opacity", qBound(kMinOpacity, v, 100)); }

bool Settings::blur() const { return m_s.value(QStringLiteral("appearance/blur"), true).toBool(); }
void Settings::setBlur(bool v) { set("appearance/blur", v); }

int Settings::cursorShape() const { return qBound(0, m_s.value(QStringLiteral("appearance/cursorShape"), 0).toInt(), 2); }
void Settings::setCursorShape(int v) { set("appearance/cursorShape", qBound(0, v, 2)); }

bool Settings::cursorBlink() const { return m_s.value(QStringLiteral("appearance/cursorBlink"), true).toBool(); }
void Settings::setCursorBlink(bool v) { set("appearance/cursorBlink", v); }

QString Settings::colorScheme() const
{
    return pick(m_s.value(QStringLiteral("appearance/colorScheme")).toString(),
                {"perspicio", "tango", "solarized-dark", "solarized-light"}, "perspicio");
}
void Settings::setColorScheme(const QString &v)
{
    set("appearance/colorScheme", pick(v, {"perspicio", "tango", "solarized-dark", "solarized-light"}, "perspicio"));
}

// ---------- Comportamento ----------

QString Settings::shell() const { return m_s.value(QStringLiteral("behavior/shell")).toString(); }
void Settings::setShell(const QString &v) { set("behavior/shell", v.trimmed()); }

QString Settings::startDirectory() const
{
    return pick(m_s.value(QStringLiteral("behavior/startDirectory")).toString(), {"inherit", "home", "custom"}, "inherit");
}
void Settings::setStartDirectory(const QString &v) { set("behavior/startDirectory", pick(v, {"inherit", "home", "custom"}, "inherit")); }

QString Settings::customDirectory() const { return m_s.value(QStringLiteral("behavior/customDirectory")).toString(); }
void Settings::setCustomDirectory(const QString &v) { set("behavior/customDirectory", v.trimmed()); }

int Settings::scrollbackLines() const
{
    return qBound(kMinScrollback, m_s.value(QStringLiteral("behavior/scrollbackLines"), 10000).toInt(), kMaxScrollback);
}
void Settings::setScrollbackLines(int v) { set("behavior/scrollbackLines", qBound(kMinScrollback, v, kMaxScrollback)); }

bool Settings::confirmClose() const { return m_s.value(QStringLiteral("behavior/confirmClose"), true).toBool(); }
void Settings::setConfirmClose(bool v) { set("behavior/confirmClose", v); }

QString Settings::newTabDirectory() const
{
    return pick(m_s.value(QStringLiteral("behavior/newTabDirectory")).toString(), {"current", "home", "start"}, "current");
}
void Settings::setNewTabDirectory(const QString &v) { set("behavior/newTabDirectory", pick(v, {"current", "home", "start"}, "current")); }

bool Settings::confirmPaste() const { return m_s.value(QStringLiteral("behavior/confirmPaste"), true).toBool(); }
void Settings::setConfirmPaste(bool v) { set("behavior/confirmPaste", v); }

QString Settings::clipboardAccess() const
{
    return pick(m_s.value(QStringLiteral("behavior/clipboardAccess")).toString(), {"ask", "deny"}, "ask");
}
void Settings::setClipboardAccess(const QString &v) { set("behavior/clipboardAccess", pick(v, {"ask", "deny"}, "ask")); }

bool Settings::windowsClipboardKeys() const { return m_s.value(QStringLiteral("behavior/windowsClipboardKeys"), true).toBool(); }
void Settings::setWindowsClipboardKeys(bool v) { set("behavior/windowsClipboardKeys", v); }

bool Settings::openLinks() const { return m_s.value(QStringLiteral("behavior/openLinks"), true).toBool(); }
void Settings::setOpenLinks(bool v) { set("behavior/openLinks", v); }

// Só valores da lista (os que aparecem nas configurações)
static int pickSeconds(int v)
{
    static const int allowed[] = {0, 10, 30, 60, 300};
    for (int a : allowed)
        if (v == a)
            return v;
    return 10;
}
int Settings::notifyAfterSeconds() const
{
    return pickSeconds(m_s.value(QStringLiteral("behavior/notifyAfterSeconds"), 10).toInt());
}
void Settings::setNotifyAfterSeconds(int v) { set("behavior/notifyAfterSeconds", pickSeconds(v)); }

// ---------- Atalhos ----------

QVariantList Settings::shortcutActions() const
{
    QVariantList list;
    for (const ShortcutDef &d : kShortcuts) {
        QVariantMap m;
        m.insert(QStringLiteral("action"), QString::fromLatin1(d.action));
        m.insert(QStringLiteral("name"), QCoreApplication::translate("Vox", d.name));
        list.append(m);
    }
    return list;
}

QString Settings::defaultShortcut(const QString &action) const
{
    const ShortcutDef *d = findDef(action);
    return d ? QString::fromLatin1(d->sequence) : QString();
}

QString Settings::shortcut(const QString &action) const
{
    const QString v = m_s.value(QStringLiteral("shortcuts/") + action).toString();
    return v.isEmpty() ? defaultShortcut(action) : v;
}

QString Settings::validateShortcut(const QString &action, const QString &sequence) const
{
    if (!findDef(action))
        return tr("Ação desconhecida.");
    const QKeySequence ks(sequence, QKeySequence::PortableText);
    if (ks.isEmpty() || ks.count() != 1)
        return tr("Use uma só combinação de teclas.");
    const QKeyCombination combo = ks[0];
    const Qt::KeyboardModifiers mods = combo.keyboardModifiers();
    const int key = int(combo.key());

    const bool function = key >= Qt::Key_F1 && key <= Qt::Key_F35;
    const bool navigation = key == Qt::Key_PageUp || key == Qt::Key_PageDown;
    const bool ctrl = mods & Qt::ControlModifier;
    const bool shift = mods & Qt::ShiftModifier;
    const bool alt = mods & Qt::AltModifier;
    const bool zoomKey = key == Qt::Key_Plus || key == Qt::Key_Minus || key == Qt::Key_Equal || key == Qt::Key_0;

    // Combinações que os programas do terminal precisam receber
    if (!function && !ctrl && !alt)
        return tr("Use Ctrl, Alt ou uma tecla F (F1 a F12).");
    if (ctrl && !shift && !alt && !function && !navigation && !zoomKey)
        return tr("Ctrl com letra é do terminal (Ctrl+C, Ctrl+R…). Use também Shift.");
    if (alt && !ctrl && !function)
        return tr("Alt com letra é do shell (Alt+B, Alt+F…). Use também Ctrl.");

    const QString norm = ks.toString(QKeySequence::PortableText);
    for (const ShortcutDef &d : kShortcuts) {
        if (action == QLatin1String(d.action))
            continue;
        if (normalized(shortcut(QString::fromLatin1(d.action))) == norm)
            return tr("Já é o atalho de «%1».").arg(QCoreApplication::translate("Vox", d.name));
    }
    return {};
}

QString Settings::setShortcut(const QString &action, const QString &sequence)
{
    const QString error = validateShortcut(action, sequence);
    if (!error.isEmpty())
        return error;
    const QString norm = normalized(sequence);
    const QString key = QStringLiteral("shortcuts/") + action;
    if (norm == normalized(defaultShortcut(action)))
        m_s.remove(key);
    else
        m_s.setValue(key, norm);
    ++m_shortcutsRevision;
    emit shortcutsChanged();
    return {};
}

void Settings::resetShortcuts()
{
    m_s.remove(QStringLiteral("shortcuts"));
    ++m_shortcutsRevision;
    emit shortcutsChanged();
}

QString Settings::shortcutText(const QString &sequence) const
{
    QString t = QKeySequence(sequence, QKeySequence::PortableText).toString(QKeySequence::NativeText);
    t.replace(QStringLiteral("PgDown"), tr("Page Down"));
    t.replace(QStringLiteral("PgUp"), tr("Page Up"));
    return t;
}

QString Settings::sequenceFor(int key, int modifiers) const
{
    const Qt::KeyboardModifiers mods = Qt::KeyboardModifiers(modifiers)
        & (Qt::ShiftModifier | Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier);
    return QKeySequence(QKeyCombination(mods, Qt::Key(key))).toString(QKeySequence::PortableText);
}
