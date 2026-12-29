// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Perspicio OS
//
// O algoritmo de reorganização das linhas ao redimensionar (resizeGrid) foi adaptado da camada
// de tela da libvterm 0.3.3 (screen.c, resize_buffer), Copyright (c) 2008 Paul Evans
// <leonerd@leonerd.org.uk>, licença MIT. O aviso de licença original está em
// LICENSES/libvterm-MIT.txt e vale para essa parte.
#include "terminalemulator.h"

#include <QUrl>

#include <vterm.h>

#include <algorithm>
#include <cstdlib>
#include <cstring>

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

inline bool cellUsed(const Cell &c)
{
    return c.ch != 0 || c.width == 0;
}

// Comprimento sem as células vazias do fim (as que não têm letra nem cor de fundo)
int usedLength(const Line &row, int cols)
{
    int used = qMin(qMin(cols, row.extent), int(row.cells.size()));
    while (used > 0) {
        const Cell &c = row.cells[used - 1];
        if (c.ch != 0 || c.width == 0 || c.bg != CellColor::Default || (c.attrs & (CellAttr::Reverse | CellAttr::WrapPad)))
            break;
        --used;
    }
    return used;
}

void appendCellText(QString &out, const Cell &c, const QStringList *combining)
{
    if (c.width == 0 || (c.attrs & CellAttr::WrapPad))
        return;
    if (c.ch == 0) {
        out += QLatin1Char(' ');
        return;
    }
    if (c.ch < 0x10000) {
        out += QChar(char16_t(c.ch));
    } else {
        out += QChar::highSurrogate(c.ch);
        out += QChar::lowSurrogate(c.ch);
    }
    if (c.combining > 0 && combining && c.combining <= combining->size())
        out += combining->at(c.combining - 1);
}

// Alocação da libvterm: ela espera memória zerada (o resize da tela troca vetores dela)
void *vtermMalloc(size_t size, void *)
{
    return std::calloc(1, size);
}
void vtermFree(void *ptr, void *)
{
    std::free(ptr);
}
VTermAllocatorFunctions kAllocator = {&vtermMalloc, &vtermFree};

}   // namespace

// ---------- Callbacks da libvterm (camada de estado) ----------
struct EmulatorCallbacks {
    static int putglyph(VTermGlyphInfo *info, VTermPos pos, void *user)
    {
        auto *self = static_cast<TerminalEmulator *>(user);
        if (pos.row < 0 || pos.row >= self->m_rows || pos.col < 0 || pos.col >= self->m_cols)
            return 1;
        Line &row = self->grid().row(pos.row);
        // As linhas da tela nunca são compartilhadas (line() devolve cópias profundas), então dá
        // para escrever direto, sem a verificação de cópia-na-escrita a cada letra
        Cell *cells = const_cast<Cell *>(row.cells.constData());
        const int width = info->width >= 2 ? 2 : 1;

        // Escrever em cima de metade de um caractere largo apaga a outra metade
        const int after = pos.col + width;
        TerminalEmulator::splitWideAt(cells, pos.col, after, self->m_cols);

        Cell &c = cells[pos.col];
        c.ch = info->chars[0];
        c.width = quint8(width);
        c.fg = self->m_penFg;
        c.bg = self->m_penBg;
        c.attrs = self->m_penAttrs | (info->protected_cell ? CellAttr::Protected : 0);
        c.combining = 0;
        if (info->chars[0] && info->chars[1]) {
            QString extra;
            for (int i = 1; i < VTERM_MAX_CHARS_PER_CELL && info->chars[i]; ++i)
                extra += QString::fromUcs4(reinterpret_cast<const char32_t *>(&info->chars[i]), 1);
            if (row.combining.size() < 255) {
                row.combining.append(extra);
                c.combining = quint8(row.combining.size());
            }
        }
        for (int i = 1; i < width && pos.col + i < self->m_cols; ++i) {
            Cell &cont = cells[pos.col + i];
            cont = c;
            cont.ch = 0;
            cont.width = 0;
            cont.combining = 0;
        }
        if (after > row.extent)
            row.extent = qMin(after, self->m_cols);
        // Link do programa (OSC 8): marca as células; sem link, apaga marcas antigas
        if (Q_UNLIKELY(self->m_penLink || !row.links.isEmpty())) {
            if (row.links.size() < self->m_cols)
                row.links.resize(self->m_cols);
            quint16 *ids = row.links.data();
            for (int i = pos.col; i < after && i < self->m_cols; ++i)
                ids[i] = self->m_penLink;
        }
        self->damageRows(pos.row, pos.row);
        // A libvterm marca a quebra automática na linha antes de escrever nela
        if (pos.col == 0) {
            row.continuation = vterm_state_get_lineinfo(self->m_state, pos.row)->continuation;
            // Caractere largo que não coube na última coluna: a célula vazia que ficou lá não é
            // texto (não entra na cópia nem na reorganização ao redimensionar)
            if (width == 2 && row.continuation && pos.row > 0) {
                Line &prev = self->grid().row(pos.row - 1);
                Cell &last = prev.cells.data()[self->m_cols - 1];
                if (last.ch == 0 && last.width == 1) {
                    last.attrs |= CellAttr::WrapPad;
                    prev.extent = self->m_cols;
                }
            }
        }
        return 1;
    }

    static int movecursor(VTermPos pos, VTermPos, int visible, void *user)
    {
        auto *self = static_cast<TerminalEmulator *>(user);
        self->damageRows(qMin(self->m_cursorRow, self->m_rows - 1), qMin(self->m_cursorRow, self->m_rows - 1));
        self->m_cursorRow = pos.row;
        self->m_cursorCol = pos.col;
        self->m_cursorVisible = visible;
        self->damageRows(pos.row, pos.row);
        return 1;
    }

    // Rolagem: a parte cara da camada de tela da libvterm. Aqui, rolar a tela inteira (ou uma
    // região de linhas inteiras) só gira o mapa de linhas; as que saem pelo topo vão para o histórico.
    static int scrollrect(VTermRect rect, int downward, int rightward, void *user)
    {
        auto *self = static_cast<TerminalEmulator *>(user);
        auto &g = self->grid();
        const int top = qMax(rect.start_row, 0);
        const int bottom = qMin(rect.end_row, self->m_rows);
        const int left = qMax(rect.start_col, 0);
        const int right = qMin(rect.end_col, self->m_cols);
        if (top >= bottom || left >= right)
            return 1;
        if (top == 0 && bottom == self->m_rows && downward != 0)
            self->m_damageFull = true;          // a tela inteira andou
        else
            self->damageRows(top, bottom - 1);
        const int height = bottom - top;
        const int width = right - left;

        if (rightward == 0 && left == 0 && right == self->m_cols) {
            const int n = qBound(-height, downward, height);
            if (n > 0) {
                if (top == 0 && !self->m_altActive)
                    for (int r = 0; r < n; ++r)
                        self->pushToScrollback(g.row(r));
                std::rotate(g.map.begin() + top, g.map.begin() + top + n, g.map.begin() + bottom);
                for (int r = bottom - n; r < bottom; ++r)
                    self->clearRow(g.row(r));
            } else if (n < 0) {
                std::rotate(g.map.begin() + top, g.map.begin() + bottom + n, g.map.begin() + bottom);
                for (int r = top; r < top - n; ++r)
                    self->clearRow(g.row(r));
            }
            // A continuação das linhas acompanha as linhas; as novas não continuam nada
            return 1;
        }

        const Cell blank = self->blankCell();
        if (downward == 0) {
            // Inserir/apagar caracteres (ICH/DCH) ou margens laterais: desloca dentro de cada linha
            const int n = qBound(-width, rightward, width);
            for (int r = top; r < bottom; ++r) {
                Cell *cells = g.row(r).cells.data();
                g.row(r).extent = self->m_cols;
                TerminalEmulator::splitWideAt(cells, left, right, self->m_cols);
                if (n > 0) {
                    std::move(cells + left + n, cells + right, cells + left);
                    std::fill(cells + right - n, cells + right, blank);
                } else if (n < 0) {
                    std::move_backward(cells + left, cells + right + n, cells + right);
                    std::fill(cells + left, cells + left - n, blank);
                }
                if (!g.row(r).links.isEmpty()) {
                    quint16 *ids = g.row(r).links.data();
                    if (n > 0) {
                        std::move(ids + left + n, ids + right, ids + left);
                        std::fill(ids + right - n, ids + right, quint16(0));
                    } else if (n < 0) {
                        std::move_backward(ids + left, ids + right + n, ids + right);
                        std::fill(ids + left, ids + left - n, quint16(0));
                    }
                }
            }
            return 1;
        }

        // Rolagem vertical só de algumas colunas (margens esquerda/direita, raro): célula a célula
        const int n = qBound(-height, downward, height);
        for (int r = top; r < bottom; ++r)
            g.row(r).extent = self->m_cols;
        if (n > 0) {
            for (int r = top; r < bottom - n; ++r)
                for (int c = left; c < right; ++c)
                    self->copyCell(g.row(r), c, g.row(r + n), c);
            for (int r = bottom - n; r < bottom; ++r) {
                std::fill(g.row(r).cells.begin() + left, g.row(r).cells.begin() + right, blank);
                if (!g.row(r).links.isEmpty())
                    std::fill(g.row(r).links.begin() + left, g.row(r).links.begin() + right, quint16(0));
            }
        } else {
            for (int r = bottom - 1; r >= top - n; --r)
                for (int c = left; c < right; ++c)
                    self->copyCell(g.row(r), c, g.row(r + n), c);
            for (int r = top; r < top - n; ++r) {
                std::fill(g.row(r).cells.begin() + left, g.row(r).cells.begin() + right, blank);
                if (!g.row(r).links.isEmpty())
                    std::fill(g.row(r).links.begin() + left, g.row(r).links.begin() + right, quint16(0));
            }
        }
        return 1;
    }

    static int moverect(VTermRect dest, VTermRect src, void *user)
    {
        auto *self = static_cast<TerminalEmulator *>(user);
        self->damageRows(qMax(dest.start_row, 0), qMin(dest.end_row, self->m_rows) - 1);
        auto &g = self->grid();
        const int rows = dest.end_row - dest.start_row;
        const int cols = dest.end_col - dest.start_col;
        const bool up = src.start_row > dest.start_row
                        || (src.start_row == dest.start_row && src.start_col >= dest.start_col);
        for (int i = 0; i < rows; ++i) {
            const int k = up ? i : rows - 1 - i;
            for (int j = 0; j < cols; ++j) {
                const int m = up ? j : cols - 1 - j;
                self->copyCell(g.row(dest.start_row + k), dest.start_col + m,
                               g.row(src.start_row + k), src.start_col + m);
            }
        }
        return 1;
    }

    static int erase(VTermRect rect, int selective, void *user)
    {
        auto *self = static_cast<TerminalEmulator *>(user);
        auto &g = self->grid();
        const Cell blank = self->blankCell();
        const int top = qMax(rect.start_row, 0);
        const int bottom = qMin(rect.end_row, self->m_rows);
        const int left = qMax(rect.start_col, 0);
        const int right = qMin(rect.end_col, self->m_cols);
        if (top < bottom)
            self->damageRows(top, bottom - 1);
        const bool coloredBlank = blank.bg != CellColor::Default;
        for (int r = top; r < bottom; ++r) {
            Line &row = g.row(r);
            Cell *cells = row.cells.data();
            if (coloredBlank && right > row.extent)
                row.extent = right;
            if (!selective)
                TerminalEmulator::splitWideAt(cells, left, right, self->m_cols);
            if (!row.links.isEmpty()) {
                quint16 *ids = row.links.data();
                for (int c = left; c < right; ++c)
                    if (!selective || !(cells[c].attrs & CellAttr::Protected))
                        ids[c] = 0;
            }
            if (selective) {
                for (int c = left; c < right; ++c)
                    if (!(cells[c].attrs & CellAttr::Protected))
                        cells[c] = blank;
            } else if (left == 0 && right == self->m_cols) {
                // Linha inteira: com fundo padrão, só o trecho usado precisa ser limpo
                std::fill(cells, cells + (coloredBlank ? self->m_cols : qMin(row.extent, self->m_cols)), blank);
                row.combining.clear();
                row.links.clear();
                row.extent = coloredBlank ? self->m_cols : 0;
            } else {
                std::fill(cells + left, cells + right, blank);
            }
        }
        // Apagar o fim de linhas cancela a continuação das seguintes (a libvterm já atualizou)
        if (right == self->m_cols)
            self->syncContinuation(top + 1, bottom + 1);
        return 1;
    }

    static int initpen(void *user)
    {
        auto *self = static_cast<TerminalEmulator *>(user);
        self->m_penFg = CellColor::Default;
        self->m_penBg = CellColor::Default;
        self->m_penAttrs = 0;
        self->m_penLink = 0;            // só no reinício do terminal (SGR 0 não encerra links)
        return 1;
    }

    static int setpenattr(VTermAttr attr, VTermValue *val, void *user)
    {
        auto *self = static_cast<TerminalEmulator *>(user);
        auto flag = [self](quint16 bit, bool on) {
            if (on) self->m_penAttrs |= bit;
            else self->m_penAttrs &= quint16(~bit);
        };
        switch (attr) {
        case VTERM_ATTR_BOLD: flag(CellAttr::Bold, val->boolean); break;
        case VTERM_ATTR_ITALIC: flag(CellAttr::Italic, val->boolean); break;
        case VTERM_ATTR_UNDERLINE:
            flag(CellAttr::Underline, val->number == VTERM_UNDERLINE_SINGLE);
            flag(CellAttr::DoubleUnderline, val->number == VTERM_UNDERLINE_DOUBLE);
            flag(CellAttr::CurlyUnderline, val->number == VTERM_UNDERLINE_CURLY);
            break;
        case VTERM_ATTR_BLINK: flag(CellAttr::Blink, val->boolean); break;
        case VTERM_ATTR_REVERSE: flag(CellAttr::Reverse, val->boolean); break;
        case VTERM_ATTR_CONCEAL: flag(CellAttr::Conceal, val->boolean); break;
        case VTERM_ATTR_STRIKE: flag(CellAttr::Strike, val->boolean); break;
        case VTERM_ATTR_FOREGROUND: self->m_penFg = encodeColor(val->color); break;
        case VTERM_ATTR_BACKGROUND: self->m_penBg = encodeColor(val->color); break;
        default: break;
        }
        return 1;
    }

    static int settermprop(VTermProp prop, VTermValue *val, void *user)
    {
        auto *self = static_cast<TerminalEmulator *>(user);
        switch (prop) {
        case VTERM_PROP_CURSORVISIBLE:
            self->m_cursorVisible = val->boolean;
            self->damageRows(qBound(0, self->m_cursorRow, self->m_rows - 1), qBound(0, self->m_cursorRow, self->m_rows - 1));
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
            // Troca de tela; ao entrar, a libvterm apaga a tela alternativa em seguida
            self->m_damageFull = true;
            self->m_altActive = val->boolean;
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
            self->m_damageFull = true;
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

    static int resize(int rows, int cols, VTermStateFields *fields, void *user)
    {
        auto *self = static_cast<TerminalEmulator *>(user);
        const bool altActive = self->m_altActive;
        self->resizeGrid(self->m_primary, true, !altActive, rows, cols, fields);
        self->resizeGrid(self->m_alt, false, altActive, rows, cols, fields);
        self->m_rows = rows;
        self->m_cols = cols;
        self->m_damageFull = true;
        return 1;
    }

    static int setlineinfo(int, const VTermLineInfo *, const VTermLineInfo *, void *)
    {
        return 1;           // linhas de largura/altura dupla: aceitas, desenhadas normais
    }

    static int sbClear(void *user)
    {
        static_cast<TerminalEmulator *>(user)->clearScrollback();
        return 1;
    }

    // OSC 7: o shell informa a pasta atual (file://máquina/caminho)
    static int osc(int command, VTermStringFragment frag, void *user)
    {
        auto *self = static_cast<TerminalEmulator *>(user);
        if (command != 7 && command != 8)
            return 0;
        if (frag.initial)
            self->m_oscBuffer.clear();
        if (self->m_oscBuffer.size() < 8192)
            self->m_oscBuffer.append(frag.str, int(frag.len));
        if (frag.final && command == 8) {
            self->setHyperlink(self->m_oscBuffer);
            return 1;
        }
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
const VTermStateCallbacks kStateCallbacks = {
    &EmulatorCallbacks::putglyph,
    &EmulatorCallbacks::movecursor,
    &EmulatorCallbacks::scrollrect,
    &EmulatorCallbacks::moverect,
    &EmulatorCallbacks::erase,
    &EmulatorCallbacks::initpen,
    &EmulatorCallbacks::setpenattr,
    &EmulatorCallbacks::settermprop,
    &EmulatorCallbacks::bell,
    &EmulatorCallbacks::resize,
    &EmulatorCallbacks::setlineinfo,
    &EmulatorCallbacks::sbClear,
};
const VTermStateFallbacks kFallbacks = {
    nullptr, nullptr, &EmulatorCallbacks::osc, nullptr, nullptr, nullptr, nullptr,
};
const VTermSelectionCallbacks kSelectionCallbacks = {
    &EmulatorCallbacks::selectionSet,
    &EmulatorCallbacks::selectionQuery,
};
}   // namespace

// ---------- Grade ----------

// Antes de mexer nas colunas [from, to): um caractere largo cortado pela borda perde a outra
// metade (vira espaço), em vez de deixar meio caractere solto
void TerminalEmulator::splitWideAt(Cell *cells, int from, int to, int cols)
{
    if (from > 0 && from < cols && cells[from].width == 0) {
        cells[from - 1].ch = 0;
        cells[from - 1].width = 1;
        cells[from - 1].combining = 0;
    }
    if (to > 0 && to < cols && cells[to].width == 0)
        cells[to] = Cell{};
}

Cell TerminalEmulator::blankCell() const
{
    // Como no xterm: as áreas apagadas ficam com a cor de fundo atual
    Cell c;
    c.fg = m_penFg;
    c.bg = m_penBg;
    return c;
}

void TerminalEmulator::clearRow(Line &row)
{
    const Cell blank = blankCell();
    Cell *cells = const_cast<Cell *>(row.cells.constData());
    if (blank.bg == CellColor::Default) {
        // Depois de "extent" a linha já está vazia: limpa só o trecho usado
        std::fill(cells, cells + qMin(row.extent, int(row.cells.size())), blank);
        row.extent = 0;
    } else {
        std::fill(cells, cells + row.cells.size(), blank);
        row.extent = int(row.cells.size());
    }
    if (!row.combining.isEmpty())
        row.combining.clear();
    if (Q_UNLIKELY(!row.links.isEmpty()))
        row.links.clear();
    row.continuation = false;
}

void TerminalEmulator::syncContinuation(int fromRow, int toRow)
{
    Grid &g = grid();
    for (int r = qMax(fromRow, 0); r < qMin(toRow, m_rows); ++r)
        g.row(r).continuation = vterm_state_get_lineinfo(m_state, r)->continuation;
}

static void copyCellTo(Line &dst, int dstCol, const Line &src, int srcCol)
{
    Cell c = src.cells[srcCol];
    if (c.combining > 0 && &dst != &src) {
        if (c.combining <= src.combining.size() && dst.combining.size() < 255) {
            dst.combining.append(src.combining.at(c.combining - 1));
            c.combining = quint8(dst.combining.size());
        } else {
            c.combining = 0;
        }
    }
    dst.cells[dstCol] = c;
    if (dstCol + 1 > dst.extent)
        dst.extent = dstCol + 1;
    const quint16 id = srcCol < src.links.size() ? src.links[srcCol] : quint16(0);
    if (id || !dst.links.isEmpty()) {
        if (dst.links.size() < dst.cells.size())
            dst.links.resize(dst.cells.size());
        dst.links[dstCol] = id;
    }
}

void TerminalEmulator::copyCell(Line &dst, int dstCol, const Line &src, int srcCol)
{
    copyCellTo(dst, dstCol, src, srcCol);
}

// ---------- Reorganização das linhas (reflow) ----------
namespace {
struct CellRef {
    const Line *line;
    int col;
    int piece;                              // índice do pedaço (linha física) de origem
};

// As letras de uma linha lógica, na ordem: sem metades direitas nem sobras de borda
void collectCells(std::vector<CellRef> &out, const Line *line, int take, int piece)
{
    take = qMin(take, int(line->cells.size()));
    for (int c = 0; c < take; ++c) {
        const Cell &x = line->cells[c];
        if (x.width == 0 || (x.attrs & CellAttr::WrapPad))
            continue;
        out.push_back({line, c, piece});
    }
}

inline int unitWidth(const CellRef &r, int cols)
{
    return (r.line->cells[r.col].width == 2 && cols >= 2) ? 2 : 1;
}

// Quantas linhas físicas a linha lógica ocupa com 'cols' colunas (um caractere largo nunca é
// partido entre duas linhas)
int layoutHeight(const std::vector<CellRef> &refs, int cols)
{
    int row = 0, col = 0;
    for (const CellRef &r : refs) {
        const int w = unitWidth(r, cols);
        if (col + w > cols) {
            ++row;
            col = 0;
        }
        col += w;
    }
    return row + 1;
}
} // namespace

// Escreve a linha lógica nas linhas rows[start..]; devolve, para cada letra, a posição nova
// (linha, coluna) em 'placed', na mesma ordem de 'refs'
static void layoutCells(const std::vector<CellRef> &refs, std::vector<Line> &rows, int start,
                        int cols, VTermLineInfo *info, std::vector<std::pair<int, int>> *placed)
{
    const Cell blank;
    const int height = layoutHeight(refs, cols);
    for (int r = start; r < start + height; ++r) {
        Line &dst = rows[size_t(r)];
        dst.cells.fill(blank, cols);
        dst.combining.clear();
        dst.links.clear();
        dst.continuation = r > start;
        if (info)
            info[r].continuation = r > start;
    }
    int row = start, col = 0;
    if (placed)
        placed->reserve(refs.size());
    for (const CellRef &ref : refs) {
        const int w = unitWidth(ref, cols);
        if (col + w > cols) {
            if (col < cols) {
                Cell pad;
                pad.attrs = CellAttr::WrapPad;
                rows[size_t(row)].cells[col] = pad;
            }
            ++row;
            col = 0;
        }
        Line &dst = rows[size_t(row)];
        copyCellTo(dst, col, *ref.line, ref.col);
        if (w == 2) {
            Cell partner = dst.cells[col];
            partner.ch = 0;
            partner.width = 0;
            partner.combining = 0;
            dst.cells[col + 1] = partner;
            if (!dst.links.isEmpty())
                dst.links[col + 1] = dst.links[col];
        } else if (dst.cells[col].width == 2) {
            dst.cells[col] = blank;         // tela de 1 coluna: o caractere largo não cabe
        }
        if (placed)
            placed->emplace_back(row, col);
        col += w;
    }
}

// Uma linha que continua na seguinte foi quebrada na largura da tela: os espaços do fim dela
// fazem parte do texto e precisam voltar antes de juntar as duas
static void padForWrap(Line &l, int width)
{
    const int n = int(l.cells.size());
    if (n < width) {
        l.cells.resize(width);
        Cell *c = l.cells.data();
        for (int i = n; i < width; ++i)
            c[i] = Cell{};
        if (!l.links.isEmpty())
            l.links.resize(width);
    }
}

void TerminalEmulator::pushToScrollback(const Line &row)
{
    if (m_limit <= 0) {
        ++m_dropped;
        ++m_pushedSinceFeed;
        return;
    }
    // Histórico cheio: a linha mais antiga sai e a memória dela é reaproveitada (sem malloc)
    Line line;
    if (int(m_scrollback.size()) >= m_limit) {
        line = std::move(m_scrollback.front());
        m_scrollback.pop_front();
        ++m_dropped;
    }
    const int used = usedLength(row, m_cols);
    line.cells.resize(used);
    if (used > 0)
        std::memcpy(static_cast<void *>(line.cells.data()), row.cells.constData(), size_t(used) * sizeof(Cell));
    if (row.combining.isEmpty())
        line.combining.clear();
    else
        line.combining = row.combining;
    if (Q_UNLIKELY(!line.links.isEmpty()))
        line.links.clear();
    if (Q_UNLIKELY(!row.links.isEmpty())) {
        const int n = qMin(used, int(row.links.size()));
        if (std::any_of(row.links.constBegin(), row.links.constBegin() + n, [](quint16 v) { return v != 0; }))
            line.links = row.links.mid(0, n);
    }
    line.continuation = row.continuation;
    if (row.continuation && !m_scrollback.empty())
        padForWrap(m_scrollback.back(), m_cols);
    m_scrollback.push_back(std::move(line));
    ++m_pushedSinceFeed;
}

// Redimensiona uma tela reorganizando as linhas (reflow). Adaptado de resize_buffer() da libvterm
// (MIT), com duas diferenças: a linha lógica que começa no histórico e continua na tela é
// reorganizada inteira, e as linhas trazidas de volta do histórico também são reorganizadas, em
// vez de cortadas na nova largura. Nenhum texto se perde.
void TerminalEmulator::resizeGrid(Grid &g, bool primary, bool active, int newRows, int newCols, void *fieldsPtr)
{
    auto *fields = static_cast<VTermStateFields *>(fieldsPtr);
    const int bufidx = primary ? 0 : 1;
    const int oldRows = m_rows;
    const int oldCols = m_cols;
    VTermLineInfo *oldInfo = fields->lineinfos[bufidx];

    const Cell blank;                       // célula vazia padrão
    const size_t newRowCount = size_t(newRows);
    std::vector<Line> newBuf(newRowCount);
    for (Line &l : newBuf)
        l.cells.fill(blank, newCols);
    auto *newInfo = static_cast<VTermLineInfo *>(vtermMalloc(sizeof(VTermLineInfo) * size_t(newRows), nullptr));

    // Começo (já no histórico) da linha lógica que a primeira linha da tela continua
    std::vector<Line> prefix;
    if (primary && oldInfo && oldInfo[0].continuation && !m_scrollback.empty()) {
        size_t head = m_scrollback.size() - 1;
        while (head > 0 && m_scrollback[head].continuation)
            --head;
        prefix.assign(std::make_move_iterator(m_scrollback.begin() + qsizetype(head)),
                      std::make_move_iterator(m_scrollback.end()));
        m_scrollback.erase(m_scrollback.begin() + qsizetype(head), m_scrollback.end());
        for (Line &l : prefix)
            padForWrap(l, oldCols);
    }
    const int k = int(prefix.size());
    const int total = k + oldRows;
    auto srcRow = [&](int r) -> const Line & { return r < k ? prefix[size_t(r)] : g.row(r - k); };
    auto srcCont = [&](int r) -> bool {
        if (r < k)
            return r > 0 && prefix[size_t(r)].continuation;
        return oldInfo ? bool(oldInfo[r - k].continuation) : false;
    };
    auto srcWidth = [&](int r) { return r < k ? int(prefix[size_t(r)].cells.size()) : oldCols; };
    auto popcount = [&](int r) {
        const Line &l = srcRow(r);
        int col = qMin(srcWidth(r), int(l.cells.size())) - 1;
        while (col >= 0 && !cellUsed(l.cells[col]))
            --col;
        return col + 1;
    };

    VTermPos oldCursor = fields->pos;
    oldCursor.row += k;
    VTermPos newCursor = {-1, -1};

    int oldRow = total - 1;
    int newRow = newRows - 1;
    int finalBlankRow = newRows;

    while (oldRow >= 0) {
        const int oldRowEnd = oldRow;
        while (oldRow > 0 && srcCont(oldRow))
            --oldRow;
        const int oldRowStart = oldRow;

        std::vector<CellRef> refs;
        for (int row = oldRowStart; row <= oldRowEnd; ++row)
            collectCells(refs, &srcRow(row), row < oldRowEnd ? srcWidth(row) : popcount(row), row - oldRowStart);
        if (finalBlankRow == newRow + 1 && refs.empty())
            finalBlankRow = newRow;

        const int newHeight = layoutHeight(refs, newCols);
        int newRowEnd = newRow;
        int newRowStart = newRow - newHeight + 1;
        oldRow = oldRowStart;

        const int spareRows = newRows - finalBlankRow;
        if (newRowStart < 0 && spareRows >= 0
            && (!active || newCursor.row == -1 || (newCursor.row - newRowStart) < newRows)) {
            // Desce o conteúdo para as linhas vazias de baixo, se couber
            int downwards = -newRowStart;
            if (downwards > spareRows)
                downwards = spareRows;
            const int rowcount = newRows - downwards;
            std::move_backward(newBuf.begin(), newBuf.begin() + rowcount, newBuf.begin() + rowcount + downwards);
            for (int i = 0; i < downwards; ++i) {
                newBuf[size_t(i)].cells.fill(blank, newCols);
                newBuf[size_t(i)].combining.clear();
                newBuf[size_t(i)].links.clear();
            }
            std::memmove(&newInfo[downwards], &newInfo[0], size_t(rowcount) * sizeof(VTermLineInfo));
            newRow += downwards;
            newRowStart += downwards;
            newRowEnd += downwards;
            if (newCursor.row >= 0)
                newCursor.row += downwards;
            finalBlankRow += downwards;
        }

        if (newRowStart < 0) {
            if (oldRowStart <= oldCursor.row && oldCursor.row <= oldRowEnd) {
                newCursor.row = 0;
                newCursor.col = qMin(oldCursor.col, newCols - 1);
            }
            oldRow = oldRowEnd;             // a linha lógica inteira vai para o histórico
            break;
        }

        std::vector<std::pair<int, int>> placed;
        layoutCells(refs, newBuf, newRowStart, newCols, newInfo, &placed);

        // Cursor: vai junto com a letra em que está, ou fica à mesma distância da última letra antes dele
        if (oldRowStart <= oldCursor.row && oldCursor.row <= oldRowEnd) {
            const int cp = oldCursor.row - oldRowStart;
            int before = -1;
            for (size_t i = 0; i < refs.size(); ++i) {
                const CellRef &r = refs[i];
                const int w = r.line->cells[r.col].width == 2 ? 2 : 1;
                if (r.piece < cp || (r.piece == cp && r.col <= oldCursor.col)) {
                    before = int(i);
                    if (r.piece == cp && oldCursor.col < r.col + w)
                        break;
                } else {
                    break;
                }
            }
            if (before < 0) {
                newCursor.row = newRowStart;
                newCursor.col = qMin(oldCursor.col, newCols - 1);
            } else {
                const CellRef &r = refs[size_t(before)];
                const int w = r.line->cells[r.col].width == 2 ? 2 : 1;
                const auto [pr, pc] = placed[size_t(before)];
                int extra;
                if (r.piece == cp)
                    extra = oldCursor.col - r.col; // 0 = em cima da letra
                else
                    extra = w + oldCursor.col;      // cursor numa linha seguinte, depois do texto
                if (extra < w) {
                    newCursor.row = pr;
                    newCursor.col = pc;
                } else {
                    // Depois da última letra: avança, quebrando linha se precisar
                    int col = pc + extra;
                    int row = pr;
                    while (col >= newCols && row < newRowEnd) {
                        col -= newCols;
                        ++row;
                    }
                    newCursor.row = row;
                    newCursor.col = qMin(col, newCols - 1);
                }
            }
        }
        oldRow = oldRowStart - 1;
        newRow = newRowStart - 1;
    }

    if (oldCursor.row <= oldRow) {
        newCursor.row = 0;
        newCursor.col = qMin(oldCursor.col, newCols - 1);
    }
    if (newCursor.row < 0) newCursor.row = 0;
    if (newCursor.col < 0) newCursor.col = 0;

    if (oldRow >= 0 && primary) {
        // O que não coube vai para o histórico
        for (int row = 0; row <= oldRow; ++row) {
            if (row < k) {
                m_scrollback.push_back(std::move(prefix[size_t(row)]));
                continue;
            }
            Line &l = g.row(row - k);
            l.continuation = oldInfo ? bool(oldInfo[row - k].continuation) : false;
            pushToScrollback(l);            // m_cols ainda é a largura antiga
        }
    }
    if (newRow >= 0 && primary) {
        // Janela maior: traz de volta linhas lógicas inteiras do histórico, reorganizadas
        while (newRow >= 0 && !m_scrollback.empty()) {
            const size_t end = m_scrollback.size();
            size_t head = end - 1;
            while (head > 0 && m_scrollback[head].continuation)
                --head;
            std::vector<CellRef> refs;
            for (size_t i = head; i < end; ++i) {
                const Line &l = m_scrollback[i];
                int take = int(l.cells.size());
                if (i + 1 == end)
                    while (take > 0 && !cellUsed(l.cells[take - 1]))
                        --take;
                collectCells(refs, &l, take, int(i - head));
            }
            const int height = layoutHeight(refs, newCols);
            if (height > newRow + 1)
                break;                      // não cabe inteira: fica no histórico, sem cortes
            const int start = newRow - height + 1;
            layoutCells(refs, newBuf, start, newCols, newInfo, nullptr);
            m_scrollback.erase(m_scrollback.begin() + qsizetype(head), m_scrollback.end());
            newRow = start - 1;
        }
    }
    if (newRow >= 0) {
        // Sobe o conteúdo e completa com linhas vazias embaixo
        const int moverows = newRows - newRow - 1;
        std::move(newBuf.begin() + newRow + 1, newBuf.begin() + newRow + 1 + moverows, newBuf.begin());
        std::memmove(&newInfo[0], &newInfo[newRow + 1], size_t(moverows) * sizeof(VTermLineInfo));
        newCursor.row -= (newRow + 1);
        for (int r = moverows; r < newRows; ++r) {
            newBuf[size_t(r)].cells.fill(blank, newCols);
            newBuf[size_t(r)].combining.clear();
            newBuf[size_t(r)].links.clear();
            newBuf[size_t(r)].continuation = false;
            newInfo[r] = VTermLineInfo{};
        }
    }

    for (Line &l : newBuf)
        l.extent = newCols;                 // conservador: recalculado na próxima limpeza
    g.rows = std::move(newBuf);
    g.map.resize(size_t(newRows));
    for (int r = 0; r < newRows; ++r)
        g.map[size_t(r)] = r;

    vtermFree(oldInfo, nullptr);
    fields->lineinfos[bufidx] = newInfo;
    if (active) {
        fields->pos = newCursor;
        if (fields->pos.row < 0) fields->pos.row = 0;
        if (fields->pos.row >= newRows) fields->pos.row = newRows - 1;
        if (fields->pos.col >= newCols) fields->pos.col = newCols - 1;
    }
}

// ---------- TerminalEmulator ----------

TerminalEmulator::TerminalEmulator(int rows, int columns, QObject *parent)
    : QObject(parent)
    , m_rows(qMax(rows, 1))
    , m_cols(qMax(columns, 1))
{
    for (Grid *g : {&m_primary, &m_alt}) {
        g->rows.resize(size_t(m_rows));
        g->map.resize(size_t(m_rows));
        for (int r = 0; r < m_rows; ++r) {
            g->rows[size_t(r)].cells.fill(Cell{}, m_cols);
            g->map[size_t(r)] = r;
        }
    }

    m_vt = vterm_new_with_allocator(m_rows, m_cols, &kAllocator, nullptr);
    vterm_set_utf8(m_vt, 1);
    vterm_output_set_callback(m_vt, &EmulatorCallbacks::output, this);

    m_state = vterm_obtain_state(m_vt);
    vterm_state_set_callbacks(m_state, &kStateCallbacks, this);
    vterm_state_set_unrecognised_fallbacks(m_state, &kFallbacks, this);
    vterm_state_set_selection_callbacks(m_state, &kSelectionCallbacks, this,
                                        m_selectionScratch, sizeof m_selectionScratch);
    vterm_state_reset(m_state, 1);

    // O reset acima "pede" cursor em bloco piscando; o padrão do Vox é a preferência do usuário
    m_cursorShape = 0;
    m_cursorBlinkSet = false;
    m_restoreCursorPref = false;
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
    vterm_set_size(m_vt, rows, columns);
    VTermPos pos;
    vterm_state_get_cursorpos(m_state, &pos);
    m_cursorRow = pos.row;
    m_cursorCol = pos.col;
    m_pushedSinceFeed = 0;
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

int TerminalEmulator::cursorRow() const
{
    VTermPos pos;
    vterm_state_get_cursorpos(m_state, &pos);
    return qBound(0, pos.row, m_rows - 1);
}

int TerminalEmulator::cursorColumn() const
{
    VTermPos pos;
    vterm_state_get_cursorpos(m_state, &pos);
    return qBound(0, pos.col, m_cols - 1);
}

bool TerminalEmulator::takeDamage(int &firstRow, int &lastRow, bool &full)
{
    full = m_damageFull;
    firstRow = qMax(m_damageFirst, 0);
    lastRow = qMin(m_damageLast, m_rows - 1);
    const bool any = m_damageFull || m_damageFirst >= 0;
    m_damageFull = false;
    m_damageFirst = -1;
    m_damageLast = -1;
    return any;
}

void TerminalEmulator::clearScrollback()
{
    m_damageFull = true;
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
    emit contentChanged();
}

bool TerminalEmulator::lineView(qint64 globalLine, LineView &out) const
{
    const qint64 top = screenTopLine();
    if (globalLine < m_dropped || globalLine >= top + m_rows)
        return false;
    const Line &l = globalLine < top ? m_scrollback[size_t(globalLine - m_dropped)]
                                     : grid().row(int(globalLine - top));
    out.cells = l.cells.constData();
    out.count = int(l.cells.size());
    out.combining = &l.combining;
    out.links = l.links.size() >= l.cells.size() && !l.links.isEmpty() ? l.links.constData() : nullptr;
    out.continuation = l.continuation;
    return true;
}

bool TerminalEmulator::line(qint64 globalLine, Line &out) const
{
    const qint64 top = screenTopLine();
    if (globalLine < m_dropped || globalLine >= top + m_rows) {
        out = Line();
        return false;
    }
    if (globalLine < top) {
        out = m_scrollback[size_t(globalLine - m_dropped)];
    } else {
        // Cópia profunda: as linhas da tela nunca podem ficar compartilhadas (veja putglyph)
        const Line &l = grid().row(int(globalLine - top));
        out.cells = QVector<Cell>(l.cells.constBegin(), l.cells.constEnd());
        out.combining = l.combining;
        out.links = QVector<quint16>(l.links.constBegin(), l.links.constEnd());
        out.continuation = l.continuation;
        out.extent = l.extent;
    }
    return true;
}

QString TerminalEmulator::lineText(qint64 globalLine, QVector<int> *columnOfChar) const
{
    LineView l;
    if (columnOfChar)
        columnOfChar->clear();
    if (!lineView(globalLine, l))
        return {};
    QString s;
    s.reserve(l.count);
    for (int c = 0; c < l.count; ++c) {
        const int before = int(s.size());
        appendCellText(s, l.cells[c], l.combining);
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
    LineView l;
    for (qint64 g = fromLine; g <= toLine; ++g) {
        if (!lineView(g, l))
            continue;
        if (g > fromLine && !l.continuation)
            result += QLatin1Char('\n');
        const int start = g == fromLine ? fromCol : 0;
        const int end = g == toLine ? qMin(toCol, l.count - 1) : l.count - 1;
        QString piece;
        for (int c = qMax(start, 0); c <= end; ++c)
            appendCellText(piece, l.cells[c], l.combining);
        // Espaços sobrando no fim só saem se a linha não continua na próxima
        LineView next;
        const bool wraps = g < toLine && lineView(g + 1, next) && next.continuation;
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
                    if (cols[i] > fromCol) {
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

namespace Vox {

// ---------- Links do programa (OSC 8) ----------

// OSC 8 ; parâmetros ; endereço ST: abre um link (as próximas letras fazem parte dele);
// endereço vazio fecha. O endereço só é guardado; abrir depende do usuário (Ctrl+clique) e das
// regras de Vox::classifyLink.
void TerminalEmulator::setHyperlink(const QByteArray &data)
{
    const int sep = data.indexOf(';');
    const QByteArray uri = sep >= 0 ? data.mid(sep + 1) : QByteArray();
    if (uri.isEmpty() || uri.size() > kMaxHyperlinkLength) {
        m_penLink = 0;
        return;
    }
    for (char c : uri)
        if (uchar(c) < 0x20 || uchar(c) == 0x7f) {
            m_penLink = 0;
            return;
        }
    const QString target = QString::fromUtf8(uri);
    const auto it = m_linkIds.constFind(target);
    if (it != m_linkIds.constEnd()) {
        m_penLink = it.value();
        return;
    }
    if (m_links.size() >= 0xffff || m_linkBytes + target.size() * 2 > kMaxHyperlinkBytes) {
        m_penLink = 0;                  // limite atingido: o texto aparece, sem link
        return;
    }
    m_links.push_back(target);
    m_linkBytes += target.size() * 2;
    m_penLink = quint16(m_links.size());
    m_linkIds.insert(target, m_penLink);
}

QString TerminalEmulator::hyperlink(quint16 id) const
{
    return id > 0 && id <= m_links.size() ? m_links[id - 1] : QString();
}

QString TerminalEmulator::hyperlinkAt(qint64 globalLine, int column, int *start, int *length) const
{
    LineView lv;
    if (!lineView(globalLine, lv) || !lv.links || column < 0 || column >= lv.count)
        return QString();
    const quint16 id = lv.links[column];
    if (!id)
        return QString();
    if (start || length) {
        int a = column;
        int b = column + 1;
        while (a > 0 && lv.links[a - 1] == id)
            --a;
        while (b < lv.count && lv.links[b] == id)
            ++b;
        if (start)
            *start = a;
        if (length)
            *length = b - a;
    }
    return hyperlink(id);
}

}   // namespace Vox
