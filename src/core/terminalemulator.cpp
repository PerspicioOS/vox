// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Perspicio OS
#include "terminalemulator.h"

#include <QUrl>

#include <vterm.h>

#include <algorithm>

namespace Vox {

namespace {

quint32 encodeColor(const VTermColor &c)
{
    if (VTERM_COLOR_IS_DEFAULT_FG(&c) || VTERM_COLOR_IS_DEFAULT_BG(&c))
        return CellColor::Default;
    if (VTERM_COLOR_IS_INDEXED(&c))
        return CellColor::indexed(c.indexed.idx);
    return CellColor::rgb(c.rgb.red, c.rgb.green, c.rgb.blue);
}

void decodeColor(quint32 value, VTermColor *out, const VTermColor &defaultColor)
{
    switch (CellColor::kind(value)) {
    case CellColor::IndexedTag:
        vterm_color_indexed(out, quint8(value & 0xff));
        break;
    case CellColor::RgbTag:
        vterm_color_rgb(out, quint8(value >> 16), quint8(value >> 8), quint8(value));
        break;
    default:
        *out = defaultColor;
        break;
    }
}

quint16 encodeAttrs(const VTermScreenCellAttrs &a)
{
    quint16 r = 0;
    if (a.bold) r |= CellAttr::Bold;
    if (a.italic) r |= CellAttr::Italic;
    if (a.underline == VTERM_UNDERLINE_SINGLE) r |= CellAttr::Underline;
    if (a.underline == VTERM_UNDERLINE_DOUBLE) r |= CellAttr::DoubleUnderline;
    if (a.underline == VTERM_UNDERLINE_CURLY) r |= CellAttr::CurlyUnderline;
    if (a.blink) r |= CellAttr::Blink;
    if (a.reverse) r |= CellAttr::Reverse;
    if (a.conceal) r |= CellAttr::Conceal;
    if (a.strike) r |= CellAttr::Strike;
    return r;
}

void toCell(const VTermScreenCell &src, Cell &dst, QStringList &combining)
{
    const quint32 first = src.chars[0];
    if (first == quint32(-1)) {             // metade direita de um caractere largo
        dst.ch = 0;
        dst.width = 0;
    } else {
        dst.ch = first;
        dst.width = quint8(qBound(1, int(src.width), 2));
        if (first && src.chars[1]) {
            QString extra;
            for (int i = 1; i < VTERM_MAX_CHARS_PER_CELL && src.chars[i]; ++i)
                extra += QString::fromUcs4(reinterpret_cast<const char32_t *>(&src.chars[i]), 1);
            combining.append(extra);
            dst.combining = quint8(qMin(combining.size(), 255));
        }
    }
    dst.fg = encodeColor(src.fg);
    dst.bg = encodeColor(src.bg);
    dst.attrs = encodeAttrs(src.attrs);
}

void appendCellText(QString &out, const Cell &c, const Line &line)
{
    if (c.width == 0)
        return;
    if (c.ch == 0) {
        out += QLatin1Char(' ');
        return;
    }
    out += QString::fromUcs4(&c.ch, 1);
    if (c.combining > 0 && c.combining <= line.combining.size())
        out += line.combining.at(c.combining - 1);
}

}   // namespace

// ---------- Callbacks da libvterm ----------
struct EmulatorCallbacks {
    static int damage(VTermRect, void *user)
    {
        Q_UNUSED(user);
        return 1;
    }
    static int moveCursor(VTermPos pos, VTermPos, int visible, void *user)
    {
        auto *self = static_cast<TerminalEmulator *>(user);
        self->m_cursorRow = pos.row;
        self->m_cursorCol = pos.col;
        self->m_cursorVisible = visible;
        return 1;
    }
    static int setTermProp(VTermProp prop, VTermValue *val, void *user)
    {
        auto *self = static_cast<TerminalEmulator *>(user);
        switch (prop) {
        case VTERM_PROP_CURSORVISIBLE:
            self->m_cursorVisible = val->boolean;
            break;
        case VTERM_PROP_CURSORBLINK:
            self->m_cursorBlink = val->boolean;
            self->m_cursorBlinkSet = true;
            emit self->modesChanged();
            break;
        case VTERM_PROP_CURSORSHAPE:
            self->m_cursorShape = val->number;
            emit self->modesChanged();
            break;
        case VTERM_PROP_ALTSCREEN:
            self->m_altScreen = val->boolean;
            // Ao sair do vim, less, htop…: volta o cursor escolhido pelo usuário. Feito no fim do
            // feed(), porque a libvterm ainda restaura o cursor salvo logo depois desta chamada.
            if (!self->m_altScreen)
                self->m_restoreCursorPref = true;
            emit self->modesChanged();
            break;
        case VTERM_PROP_MOUSE:
            self->m_mouseMode = val->number;
            emit self->modesChanged();
            break;
        case VTERM_PROP_REVERSE:
            self->m_reverse = val->boolean;
            emit self->modesChanged();
            break;
        case VTERM_PROP_TITLE: {
            if (val->string.initial)
                self->m_titleBuffer.clear();
            if (self->m_titleBuffer.size() < 4096)
                self->m_titleBuffer.append(val->string.str, int(val->string.len));
            if (val->string.final) {
                // Sem caracteres de controle no título (proteção contra títulos forjados)
                QString t = QString::fromUtf8(self->m_titleBuffer);
                t.erase(std::remove_if(t.begin(), t.end(), [](QChar c) { return c.category() == QChar::Other_Control; }), t.end());
                t = t.trimmed().left(256);
                if (t != self->m_title) {
                    self->m_title = t;
                    emit self->titleChanged();
                }
            }
            break;
        }
        default:
            break;
        }
        return 1;
    }
    static int bell(void *user)
    {
        emit static_cast<TerminalEmulator *>(user)->bell();
        return 1;
    }
    static int pushLine(int cols, const VTermScreenCell *cells, void *user)
    {
        auto *self = static_cast<TerminalEmulator *>(user);
        if (self->m_limit <= 0)
            return 1;
        Line line;
        // Espaços no fim da linha não ocupam memória
        int used = cols;
        while (used > 0 && cells[used - 1].chars[0] == 0
               && VTERM_COLOR_IS_DEFAULT_BG(&cells[used - 1].bg) && !cells[used - 1].attrs.reverse)
            --used;
        line.cells.resize(used);
        for (int c = 0; c < used; ++c)
            toCell(cells[c], line.cells[c], line.combining);
        if (const VTermLineInfo *info = vterm_state_get_lineinfo(self->m_state, 0))
            line.continuation = info->continuation;
        self->m_scrollback.push_back(std::move(line));
        ++self->m_pushedSinceFeed;
        self->trimScrollback();
        return 1;
    }
    static int popLine(int cols, VTermScreenCell *cells, void *user)
    {
        auto *self = static_cast<TerminalEmulator *>(user);
        if (self->m_scrollback.empty())
            return 0;
        const Line line = std::move(self->m_scrollback.back());
        self->m_scrollback.pop_back();
        VTermColor dfg, dbg;
        vterm_state_get_default_colors(self->m_state, &dfg, &dbg);
        for (int c = 0; c < cols; ++c) {
            VTermScreenCell &out = cells[c];
            out = VTermScreenCell{};
            if (c < line.cells.size()) {
                const Cell &in = line.cells[c];
                out.chars[0] = in.width == 0 ? quint32(-1) : quint32(in.ch);
                out.width = char(in.width == 0 ? 1 : in.width);
                out.attrs.bold = (in.attrs & CellAttr::Bold) != 0;
                out.attrs.italic = (in.attrs & CellAttr::Italic) != 0;
                out.attrs.underline = (in.attrs & CellAttr::DoubleUnderline) ? VTERM_UNDERLINE_DOUBLE
                                    : (in.attrs & CellAttr::CurlyUnderline) ? VTERM_UNDERLINE_CURLY
                                    : (in.attrs & CellAttr::Underline) ? VTERM_UNDERLINE_SINGLE
                                                                       : VTERM_UNDERLINE_OFF;
                out.attrs.blink = (in.attrs & CellAttr::Blink) != 0;
                out.attrs.reverse = (in.attrs & CellAttr::Reverse) != 0;
                out.attrs.conceal = (in.attrs & CellAttr::Conceal) != 0;
                out.attrs.strike = (in.attrs & CellAttr::Strike) != 0;
                decodeColor(in.fg, &out.fg, dfg);
                decodeColor(in.bg, &out.bg, dbg);
            } else {
                out.width = 1;
                out.fg = dfg;
                out.bg = dbg;
            }
        }
        return 1;
    }
    static int clearScrollback(void *user)
    {
        static_cast<TerminalEmulator *>(user)->clearScrollback();
        return 1;
    }
    // OSC 7: o shell informa a pasta atual (file://máquina/caminho)
    static int osc(int command, VTermStringFragment frag, void *user)
    {
        auto *self = static_cast<TerminalEmulator *>(user);
        if (command != 7)
            return 0;
        if (frag.initial)
            self->m_oscBuffer.clear();
        if (self->m_oscBuffer.size() < 8192)
            self->m_oscBuffer.append(frag.str, int(frag.len));
        if (frag.final) {
            const QUrl url(QString::fromUtf8(self->m_oscBuffer));
            if (url.isLocalFile() || url.scheme() == QLatin1String("file")) {
                const QString path = url.path();
                if (path.startsWith(QLatin1Char('/')) && path != self->m_reportedDir) {
                    self->m_reportedDir = path;
                    emit self->directoryReported();
                }
            }
        }
        return 1;
    }
    // OSC 52: um programa quer escrever na área de transferência. Nunca é feito direto: o Vox
    // pergunta antes (veja TerminalSession). Ler a área de transferência (consulta) é sempre negado.
    static int selectionSet(VTermSelectionMask mask, VTermStringFragment frag, void *user)
    {
        auto *self = static_cast<TerminalEmulator *>(user);
        if (frag.initial)
            self->m_selectionBuffer.clear();
        if (self->m_selectionBuffer.size() < 1024 * 1024)
            self->m_selectionBuffer.append(frag.str, int(frag.len));
        if (frag.final && (mask & VTERM_SELECTION_CLIPBOARD) && !self->m_selectionBuffer.isEmpty())
            emit self->clipboardWriteRequested(QString::fromUtf8(self->m_selectionBuffer));
        return 1;
    }
    static int selectionQuery(VTermSelectionMask, void *)
    {
        return 1;           // negado: nenhuma resposta é enviada
    }
    static void output(const char *s, size_t len, void *user)
    {
        static_cast<TerminalEmulator *>(user)->m_outputBuffer.append(s, qsizetype(len));
    }
};

namespace {
const VTermScreenCallbacks kScreenCallbacks = {
    &EmulatorCallbacks::damage,
    nullptr,                                    // moverect: redesenhamos a tela toda
    &EmulatorCallbacks::moveCursor,
    &EmulatorCallbacks::setTermProp,
    &EmulatorCallbacks::bell,
    nullptr,                                    // resize
    &EmulatorCallbacks::pushLine,
    &EmulatorCallbacks::popLine,
    &EmulatorCallbacks::clearScrollback,
};
const VTermStateFallbacks kFallbacks = {
    nullptr, nullptr, &EmulatorCallbacks::osc, nullptr, nullptr, nullptr, nullptr,
};
const VTermSelectionCallbacks kSelectionCallbacks = {
    &EmulatorCallbacks::selectionSet,
    &EmulatorCallbacks::selectionQuery,
};
}   // namespace

TerminalEmulator::TerminalEmulator(int rows, int columns, QObject *parent)
    : QObject(parent)
    , m_rows(qMax(rows, 1))
    , m_cols(qMax(columns, 1))
{
    m_vt = vterm_new(m_rows, m_cols);
    vterm_set_utf8(m_vt, 1);
    vterm_output_set_callback(m_vt, &EmulatorCallbacks::output, this);

    m_state = vterm_obtain_state(m_vt);
    m_screen = vterm_obtain_screen(m_vt);
    vterm_screen_set_callbacks(m_screen, &kScreenCallbacks, this);
    vterm_screen_set_unrecognised_fallbacks(m_screen, &kFallbacks, this);
    vterm_state_set_selection_callbacks(m_state, &kSelectionCallbacks, this,
                                        m_selectionScratch, sizeof m_selectionScratch);
    vterm_screen_enable_altscreen(m_screen, 1);
    vterm_screen_enable_reflow(m_screen, true);
    vterm_screen_set_damage_merge(m_screen, VTERM_DAMAGE_SCROLL);
    vterm_screen_reset(m_screen, 1);

    // O reset acima "pede" cursor em bloco piscando; o padrão do Vox é a preferência do usuário
    m_cursorShape = 0;
    m_cursorBlinkSet = false;
    m_outputBuffer.clear();
}

TerminalEmulator::~TerminalEmulator()
{
    vterm_free(m_vt);
}

void TerminalEmulator::feed(const QByteArray &data)
{
    m_inFeed = true;
    m_pushedSinceFeed = 0;
    vterm_input_write(m_vt, data.constData(), size_t(data.size()));
    vterm_screen_flush_damage(m_screen);
    m_inFeed = false;
    if (m_restoreCursorPref) {
        m_restoreCursorPref = false;
        m_cursorShape = 0;
        m_cursorBlinkSet = false;
        emit modesChanged();
    }
    const int pushed = m_pushedSinceFeed;
    m_pushedSinceFeed = 0;
    flushOutput();          // respostas a consultas do programa (posição do cursor etc.)
    if (pushed > 0)
        emit scrolledIntoHistory(pushed);
    emit contentChanged();
}

void TerminalEmulator::flushOutput()
{
    if (m_outputBuffer.isEmpty())
        return;
    const QByteArray out = m_outputBuffer;
    m_outputBuffer.clear();
    emit outputReady(out);
}

void TerminalEmulator::resize(int rows, int columns)
{
    rows = qMax(rows, 1);
    columns = qMax(columns, 1);
    if (rows == m_rows && columns == m_cols)
        return;
    m_rows = rows;
    m_cols = columns;
    vterm_set_size(m_vt, rows, columns);
    vterm_screen_flush_damage(m_screen);
    flushOutput();
    emit contentChanged();
}

void TerminalEmulator::sendKey(int vtermKey, int modifiers)
{
    vterm_keyboard_key(m_vt, VTermKey(vtermKey), VTermModifier(modifiers));
    flushOutput();
}

void TerminalEmulator::sendChar(char32_t ch, int modifiers)
{
    vterm_keyboard_unichar(m_vt, uint32_t(ch), VTermModifier(modifiers));
    flushOutput();
}

void TerminalEmulator::sendPaste(const QString &text)
{
    vterm_keyboard_start_paste(m_vt);
    m_outputBuffer.append(text.toUtf8());
    vterm_keyboard_end_paste(m_vt);
    flushOutput();
}

void TerminalEmulator::sendMouseMove(int row, int col, int modifiers)
{
    vterm_mouse_move(m_vt, row, col, VTermModifier(modifiers));
    flushOutput();
}

void TerminalEmulator::sendMouseButton(int button, bool pressed, int modifiers)
{
    vterm_mouse_button(m_vt, button, pressed, VTermModifier(modifiers));
    flushOutput();
}

void TerminalEmulator::focusChanged(bool focused)
{
    if (focused)
        vterm_state_focus_in(m_state);
    else
        vterm_state_focus_out(m_state);
    flushOutput();
}

void TerminalEmulator::setScrollbackLimit(int lines)
{
    m_limit = qBound(0, lines, 1000000);
    trimScrollback();
}

void TerminalEmulator::trimScrollback()
{
    while (int(m_scrollback.size()) > m_limit) {
        m_scrollback.pop_front();
        ++m_dropped;
    }
}

void TerminalEmulator::clearScrollback()
{
    m_dropped += qint64(m_scrollback.size());
    m_scrollback.clear();
    m_scrollback.shrink_to_fit();
    emit contentChanged();
}

void TerminalEmulator::clearScreen()
{
    // Só na nossa cópia da tela: nada é enviado ao programa
    static const char kClear[] = "\x1b[H\x1b[2J";
    vterm_input_write(m_vt, kClear, sizeof kClear - 1);
    vterm_screen_flush_damage(m_screen);
    emit contentChanged();
}

bool TerminalEmulator::line(qint64 globalLine, Line &out) const
{
    out.cells.clear();
    out.combining.clear();
    out.continuation = false;
    const qint64 top = screenTopLine();
    if (globalLine < m_dropped || globalLine >= top + m_rows)
        return false;
    if (globalLine < top) {
        out = m_scrollback[size_t(globalLine - m_dropped)];
        return true;
    }
    const int row = int(globalLine - top);
    out.cells.resize(m_cols);
    VTermScreenCell vc;
    for (int c = 0; c < m_cols; ++c) {
        if (vterm_screen_get_cell(m_screen, VTermPos{row, c}, &vc))
            toCell(vc, out.cells[c], out.combining);
    }
    if (const VTermLineInfo *info = vterm_state_get_lineinfo(m_state, row))
        out.continuation = info->continuation;
    return true;
}

QString TerminalEmulator::lineText(qint64 globalLine, QVector<int> *columnOfChar) const
{
    Line l;
    if (!line(globalLine, l))
        return {};
    QString s;
    if (columnOfChar)
        columnOfChar->clear();
    for (int c = 0; c < l.cells.size(); ++c) {
        const int before = int(s.size());
        appendCellText(s, l.cells[c], l);
        if (columnOfChar)
            for (int i = before; i < s.size(); ++i)
                columnOfChar->append(c);
    }
    return s;
}

QString TerminalEmulator::text(qint64 fromLine, int fromCol, qint64 toLine, int toCol) const
{
    if (fromLine > toLine || (fromLine == toLine && fromCol > toCol)) {
        std::swap(fromLine, toLine);
        std::swap(fromCol, toCol);
    }
    fromLine = qMax(fromLine, firstLine());
    toLine = qMin(toLine, lineCount() - 1);
    QString result;
    Line l;
    for (qint64 g = fromLine; g <= toLine; ++g) {
        if (!line(g, l))
            continue;
        if (g > fromLine && !l.continuation)
            result += QLatin1Char('\n');
        const int start = g == fromLine ? fromCol : 0;
        const int end = g == toLine ? qMin(toCol, int(l.cells.size()) - 1) : int(l.cells.size()) - 1;
        QString piece;
        for (int c = qMax(start, 0); c <= end; ++c)
            appendCellText(piece, l.cells[c], l);
        // Espaços sobrando no fim só saem se a linha não continua na próxima
        const bool wraps = g < toLine && [&] {
            Line next;
            return line(g + 1, next) && next.continuation;
        }();
        if (!wraps) {
            int len = int(piece.size());
            while (len > 0 && piece.at(len - 1) == QLatin1Char(' '))
                --len;
            piece.truncate(len);
        }
        result += piece;
    }
    return result;
}

SearchMatch TerminalEmulator::find(const QString &query, qint64 fromLine, int fromCol, bool backward) const
{
    SearchMatch m;
    if (query.isEmpty())
        return m;
    const qint64 first = firstLine();
    const qint64 last = lineCount() - 1;
    fromLine = qBound(first, fromLine, last);
    QVector<int> cols;
    for (qint64 g = fromLine; backward ? g >= first : g <= last; backward ? --g : ++g) {
        const QString s = lineText(g, &cols);
        if (s.isEmpty())
            continue;
        qsizetype idx = -1;
        if (backward) {
            qsizetype from = -1;
            if (g == fromLine) {
                // primeiro caractere à esquerda de fromCol
                from = -1;
                for (qsizetype i = 0; i < cols.size(); ++i)
                    if (cols[i] < fromCol)
                        from = i;
                if (from < 0)
                    continue;
            }
            idx = s.lastIndexOf(query, from, Qt::CaseInsensitive);
            if (g == fromLine && idx >= 0 && cols[idx] >= fromCol)
                idx = -1;
        } else {
            qsizetype from = 0;
            if (g == fromLine) {
                from = s.size();
                for (qsizetype i = 0; i < cols.size(); ++i)
                    if (cols[i] > fromCol || (fromCol < 0 && cols[i] >= 0)) {
                        from = i;
                        break;
                    }
            }
            idx = s.indexOf(query, from, Qt::CaseInsensitive);
        }
        if (idx >= 0) {
            m.line = g;
            m.column = cols[idx];
            const qsizetype endChar = idx + query.size() - 1;
            m.length = cols[qMin(endChar, qsizetype(cols.size() - 1))] - m.column + 1;
            return m;
        }
    }
    return m;
}

}   // namespace Vox
