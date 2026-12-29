// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Perspicio OS
#include "inputmapping.h"

#include <QUrl>

#include <vterm.h>

namespace Vox {

int vtermModifiers(Qt::KeyboardModifiers m)
{
    int r = VTERM_MOD_NONE;
    if (m & Qt::ShiftModifier) r |= VTERM_MOD_SHIFT;
    if (m & Qt::AltModifier) r |= VTERM_MOD_ALT;
    if (m & Qt::ControlModifier) r |= VTERM_MOD_CTRL;
    return r;
}

namespace {

int specialKey(int qtKey, bool keypad)
{
    if (keypad) {
        switch (qtKey) {
        case Qt::Key_0: return VTERM_KEY_KP_0;
        case Qt::Key_1: return VTERM_KEY_KP_1;
        case Qt::Key_2: return VTERM_KEY_KP_2;
        case Qt::Key_3: return VTERM_KEY_KP_3;
        case Qt::Key_4: return VTERM_KEY_KP_4;
        case Qt::Key_5: return VTERM_KEY_KP_5;
        case Qt::Key_6: return VTERM_KEY_KP_6;
        case Qt::Key_7: return VTERM_KEY_KP_7;
        case Qt::Key_8: return VTERM_KEY_KP_8;
        case Qt::Key_9: return VTERM_KEY_KP_9;
        case Qt::Key_Asterisk: return VTERM_KEY_KP_MULT;
        case Qt::Key_Plus: return VTERM_KEY_KP_PLUS;
        case Qt::Key_Comma: return VTERM_KEY_KP_COMMA;
        case Qt::Key_Minus: return VTERM_KEY_KP_MINUS;
        case Qt::Key_Period: return VTERM_KEY_KP_PERIOD;
        case Qt::Key_Slash: return VTERM_KEY_KP_DIVIDE;
        case Qt::Key_Enter: return VTERM_KEY_KP_ENTER;
        case Qt::Key_Equal: return VTERM_KEY_KP_EQUAL;
        default: break;
        }
    }
    switch (qtKey) {
    case Qt::Key_Return:
    case Qt::Key_Enter: return VTERM_KEY_ENTER;
    case Qt::Key_Tab:
    case Qt::Key_Backtab: return VTERM_KEY_TAB;
    case Qt::Key_Backspace: return VTERM_KEY_BACKSPACE;
    case Qt::Key_Escape: return VTERM_KEY_ESCAPE;
    case Qt::Key_Up: return VTERM_KEY_UP;
    case Qt::Key_Down: return VTERM_KEY_DOWN;
    case Qt::Key_Left: return VTERM_KEY_LEFT;
    case Qt::Key_Right: return VTERM_KEY_RIGHT;
    case Qt::Key_Insert: return VTERM_KEY_INS;
    case Qt::Key_Delete: return VTERM_KEY_DEL;
    case Qt::Key_Home: return VTERM_KEY_HOME;
    case Qt::Key_End: return VTERM_KEY_END;
    case Qt::Key_PageUp: return VTERM_KEY_PAGEUP;
    case Qt::Key_PageDown: return VTERM_KEY_PAGEDOWN;
    default: break;
    }
    if (qtKey >= Qt::Key_F1 && qtKey <= Qt::Key_F35)
        return VTERM_KEY_FUNCTION(qtKey - Qt::Key_F1 + 1);
    return VTERM_KEY_NONE;
}

bool isControl(char32_t c)
{
    return c < 0x20 || c == 0x7f || (c >= 0x80 && c < 0xa0);
}

}   // namespace

KeyInput mapKey(int qtKey, Qt::KeyboardModifiers modifiers, const QString &text)
{
    KeyInput in;
    const bool keypad = modifiers & Qt::KeypadModifier;
    int mods = vtermModifiers(modifiers);

    if (const int key = specialKey(qtKey, keypad); key != VTERM_KEY_NONE) {
        in.type = KeyInput::Key;
        in.key = key;
        if (qtKey == Qt::Key_Backtab)
            mods |= VTERM_MOD_SHIFT;
        // No teclado numérico, Shift e Num Lock não são modificadores de verdade
        if (keypad && key >= VTERM_KEY_KP_0)
            mods &= ~VTERM_MOD_SHIFT;
        in.modifiers = mods;
        return in;
    }

    // Só modificadores (Shift, Ctrl, Alt sozinhos) ou teclas sem caractere
    if (qtKey == Qt::Key_Shift || qtKey == Qt::Key_Control || qtKey == Qt::Key_Alt
        || qtKey == Qt::Key_Meta || qtKey == Qt::Key_AltGr || qtKey == Qt::Key_Super_L
        || qtKey == Qt::Key_Super_R || qtKey == Qt::Key_CapsLock || qtKey == Qt::Key_NumLock)
        return in;

    if (modifiers & Qt::ControlModifier) {
        // Ctrl+letra vira o código de controle (Ctrl+C = 0x03). O caractere-base vem da tecla,
        // não do texto (que já é o código de controle ou fica vazio).
        char32_t base = 0;
        if (qtKey >= Qt::Key_A && qtKey <= Qt::Key_Z)
            base = char32_t('a' + (qtKey - Qt::Key_A));
        else if (qtKey >= 0x20 && qtKey < 0x7f)
            base = char32_t(qtKey);
        else if (!text.isEmpty() && !isControl(text.at(0).unicode()))
            base = text.toUcs4().value(0);
        if (base) {
            in.type = KeyInput::Chars;
            in.chars = {base};
            // Shift com letra não muda o código de controle (Ctrl+Shift+X não é atalho do Vox)
            in.modifiers = (base >= 'a' && base <= 'z') ? (mods & ~VTERM_MOD_SHIFT) : mods;
            return in;
        }
        return in;
    }

    if (text.isEmpty())
        return in;

    const QList<uint> ucs = text.toUcs4();
    for (uint c : ucs) {
        if (isControl(c))
            continue;
        in.chars.append(char32_t(c));
    }
    if (in.chars.isEmpty())
        return in;
    in.type = KeyInput::Chars;
    in.modifiers = mods & VTERM_MOD_ALT;      // Shift já está no próprio caractere
    return in;
}

PasteAnalysis analyzePaste(const QString &clipboardText)
{
    PasteAnalysis a;
    QString s = clipboardText;
    s.replace(QStringLiteral("\r\n"), QStringLiteral("\r"));
    s.replace(QLatin1Char('\n'), QLatin1Char('\r'));

    QString out;
    out.reserve(s.size());
    const QList<uint> ucs = s.toUcs4();
    for (uint c : ucs) {
        if (c == '\r' || c == '\t') {
            out += QChar(char16_t(c));
            continue;
        }
        if (isControl(c)) {
            a.hadControlChars = true;      // ESC, BEL, Ctrl+C… podem enganar o shell ou sair do modo de colagem
            continue;
        }
        out += QString::fromUcs4(reinterpret_cast<const char32_t *>(&c), 1);
    }
    a.text = out;
    a.lines = int(out.count(QLatin1Char('\r'))) + 1;
    if (out.endsWith(QLatin1Char('\r')))
        --a.lines;
    a.multiline = out.contains(QLatin1Char('\r'));
    return a;
}

bool isWordCharacter(char32_t c)
{
    if (c == 0)
        return false;
    if (c >= 0x80)
        return QChar::isLetterOrNumber(c);
    if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9'))
        return true;
    switch (c) {
    case '-': case '_': case '.': case '/': case '~': case ':': case '@': case '+': case '%':
    case '=': case '?': case '&': case '#': case ',':
        return true;
    default:
        return false;
    }
}

}   // namespace Vox

namespace Vox {

ClipboardKey windowsClipboardKey(int qtKey, Qt::KeyboardModifiers modifiers, bool enabled,
                                 bool hasSelection, bool altScreen)
{
    if (!enabled)
        return ClipboardKey::None;
    const Qt::KeyboardModifiers mods = modifiers & ~Qt::KeypadModifier;
    if (mods != Qt::ControlModifier)
        return ClipboardKey::None;
    if (qtKey == Qt::Key_C && hasSelection)
        return ClipboardKey::Copy;
    if (qtKey == Qt::Key_V && !altScreen)
        return ClipboardKey::Paste;
    return ClipboardKey::None;
}

QString shellQuote(const QString &path)
{
    if (path.isEmpty())
        return QString();
    for (const QChar c : path)
        if (c.unicode() < 0x20 || c.unicode() == 0x7f || c.category() == QChar::Other_Control
            || c == QChar(0x2028) || c == QChar(0x2029))
            return QString();
    // Só letras, números e uns poucos símbolos que nenhum shell interpreta: fica como está
    bool plain = true;
    for (const QChar c : path) {
        if (c.isLetterOrNumber() || c == QLatin1Char('/') || c == QLatin1Char('.') || c == QLatin1Char('_')
            || c == QLatin1Char('-') || c == QLatin1Char('+') || c == QLatin1Char(',') || c == QLatin1Char('@')
            || c == QLatin1Char('%') || c == QLatin1Char(':') || c == QLatin1Char('='))
            continue;
        plain = false;
        break;
    }
    // "-" no começo viraria opção do comando; "=" e ":" no começo também são estranhos ao shell
    if (plain && !path.startsWith(QLatin1Char('-')) && !path.startsWith(QLatin1Char('=')))
        return path;
    // Aspas simples: nada dentro é interpretado. Uma aspa simples no nome vira '\''
    QString out = QStringLiteral("'");
    for (const QChar c : path) {
        if (c == QLatin1Char('\''))
            out += QStringLiteral("'\\''");
        else
            out += c;
    }
    out += QLatin1Char('\'');
    return out;
}

QString dropText(const QStringList &urls, int *rejected)
{
    QStringList parts;
    int bad = 0;
    for (const QString &u : urls) {
        const QUrl url(u);
        QString piece;
        if (url.isLocalFile()) {
            QString p = url.toLocalFile();
            if (p.size() > 1 && p.endsWith(QLatin1Char('/')))
                p.chop(1);
            piece = shellQuote(p);
        } else if (url.isValid() && !url.scheme().isEmpty()) {
            piece = shellQuote(url.toString(QUrl::FullyEncoded));
        }
        if (piece.isEmpty()) {
            ++bad;
            continue;
        }
        parts << piece;
    }
    if (rejected)
        *rejected = bad;
    if (parts.isEmpty())
        return QString();
    return parts.join(QLatin1Char(' ')) + QLatin1Char(' ');
}

}   // namespace Vox
