// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Perspicio OS
#include "terminalview.h"

#include "core/terminalsession.h"
#include "boxdrawing.h"
#include "inputmapping.h"

#include <QClipboard>
#include <QCursor>
#include <QFontDatabase>
#include <QFontMetricsF>
#include <QGuiApplication>
#include <QInputMethodEvent>
#include <QPainter>
#include <QStyleHints>
#include <QtMath>

#include <vterm.h>

using namespace Vox;

namespace {

// Cor do vidro sem transparência (Theme.windowBg), usada quando um texto em "vídeo reverso"
// precisa pintar o fundo padrão como cor de letra
QColor glassBase(bool dark)
{
    return dark ? QColor::fromRgbF(0.09f, 0.10f, 0.12f) : QColor::fromRgbF(0.97f, 0.97f, 0.98f);
}

bool simpleAscii(const Cell &c)
{
    return c.width == 1 && c.combining == 0 && c.ch >= 0x21 && c.ch < 0x7f;
}

}   // namespace

TerminalView::TerminalView(QQuickItem *parent)
    : QQuickPaintedItem(parent)
{
    setFlag(ItemAcceptsInputMethod, true);
    setFlag(ItemHasContents, true);
    setAcceptedMouseButtons(Qt::AllButtons);
    setFillColor(Qt::transparent);
    setOpaquePainting(false);
    setAntialiasing(true);
    setCursor(Qt::IBeamCursor);

    m_font = QFontDatabase::systemFont(QFontDatabase::FixedFont);
    updateFontMetrics();
    applyPalette();

    m_blinkTimer.setInterval(530);
    connect(&m_blinkTimer, &QTimer::timeout, this, [this] {
        m_blinkOn = !m_blinkOn;
        update();
    });

    m_autoScroll.setInterval(50);
    connect(&m_autoScroll, &QTimer::timeout, this, &TerminalView::autoScrollTick);

    // Redimensionar a janela rapidamente gera muitos tamanhos; o programa recebe o último
    m_resizeTimer.setSingleShot(true);
    m_resizeTimer.setInterval(25);
    connect(&m_resizeTimer, &QTimer::timeout, this, [this] {
        if (m_session)
            m_session->setSize(m_rows, m_cols, qRound(m_cols * m_cellW), qRound(m_rows * m_cellH));
    });
}

TerminalView::~TerminalView() = default;

// ---------- Propriedades ----------

void TerminalView::setSession(TerminalSession *session)
{
    if (m_session == session)
        return;
    if (m_session)
        disconnect(m_session, nullptr, this, nullptr);
    m_session = session;
    m_emu = session ? session->emulator() : nullptr;
    m_scrollOffset = 0;
    m_selActive = false;
    m_match = {};
    if (m_session) {
        connect(m_session, &TerminalSession::contentChanged, this, &TerminalView::onContentChanged);
        connect(m_session, &TerminalSession::scrolledIntoHistory, this, &TerminalView::onScrolledIntoHistory);
        connect(m_session, &TerminalSession::modesChanged, this, [this] {
            setAcceptHoverEvents(m_emu && m_emu->mouseMode() == VTERM_PROP_MOUSE_MOVE);
            if (m_emu && m_emu->altScreen() && m_scrollOffset != 0) {
                m_scrollOffset = 0;
                emit scrollChanged();
            }
            restartBlink();
            emit modesChanged();
            update();
        });
        connect(m_session, &QObject::destroyed, this, [this] { m_emu = nullptr; });
        updateGridSize();
    }
    emit sessionChanged();
    emit scrollChanged();
    emit selectionChanged();
    emit modesChanged();
    update();
}

void TerminalView::setFontFamily(const QString &family)
{
    const QString f = family.isEmpty() ? QFontDatabase::systemFont(QFontDatabase::FixedFont).family() : family;
    if (f == m_font.family())
        return;
    m_font.setFamily(f);
    updateFontMetrics();
}

void TerminalView::setFontPointSize(qreal size)
{
    size = qBound(6.0, size, 48.0);
    if (qFuzzyCompare(size, m_font.pointSizeF()))
        return;
    m_font.setPointSizeF(size);
    updateFontMetrics();
}

void TerminalView::setColorScheme(const QString &id)
{
    if (id == m_schemeId)
        return;
    m_schemeId = id;
    applyPalette();
}

void TerminalView::setDarkTheme(bool dark)
{
    if (dark == m_dark)
        return;
    m_dark = dark;
    applyPalette();
}

void TerminalView::setCursorStyle(int style)
{
    style = qBound(0, style, 2);
    if (style == m_cursorStyle)
        return;
    m_cursorStyle = style;
    emit appearanceChanged();
    update();
}

void TerminalView::setCursorBlink(bool blink)
{
    if (blink == m_cursorBlinkPref)
        return;
    m_cursorBlinkPref = blink;
    restartBlink();
    emit appearanceChanged();
}

void TerminalView::setSelectionColor(const QColor &c)
{
    if (c == m_selectionColor) return;
    m_selectionColor = c;
    emit appearanceChanged();
    update();
}

void TerminalView::setHighlightColor(const QColor &c)
{
    if (c == m_highlightColor) return;
    m_highlightColor = c;
    emit appearanceChanged();
    update();
}

void TerminalView::setConfirmPaste(bool on)
{
    if (on == m_confirmPaste) return;
    m_confirmPaste = on;
    emit appearanceChanged();
}

void TerminalView::setHorizontalPadding(qreal p)
{
    if (qFuzzyCompare(p, m_padX)) return;
    m_padX = p;
    updateGridSize();
}

void TerminalView::setVerticalPadding(qreal p)
{
    if (qFuzzyCompare(p, m_padY)) return;
    m_padY = p;
    updateGridSize();
}

void TerminalView::applyPalette()
{
    m_palette = ColorSchemes::palette(m_schemeId, m_dark);
    emit appearanceChanged();
    update();
}

void TerminalView::updateFontMetrics()
{
    m_font.setStyleHint(QFont::Monospace, QFont::PreferDefault);
    m_font.setFixedPitch(true);
    m_font.setKerning(false);
    m_font.setStyleStrategy(QFont::PreferAntialias);
    m_boldFont = m_font;
    m_boldFont.setBold(true);
    m_italicFont = m_font;
    m_italicFont.setItalic(true);
    m_boldItalicFont = m_boldFont;
    m_boldItalicFont.setItalic(true);

    const QFontMetricsF fm(m_font);
    m_cellW = qMax<qreal>(1.0, fm.horizontalAdvance(QLatin1Char('M')));
    m_cellH = qMax<qreal>(1.0, qCeil(fm.height()));
    m_ascent = fm.ascent() + (m_cellH - fm.height()) / 2;
    emit fontChanged();
    updateGridSize();
    update();
}

void TerminalView::updateGridSize()
{
    if (width() <= 0 || height() <= 0)
        return;
    const int cols = qMax(2, int((width() - 2 * m_padX) / m_cellW));
    const int rows = qMax(1, int((height() - 2 * m_padY) / m_cellH));
    const bool changed = cols != m_cols || rows != m_rows;
    m_cols = cols;
    m_rows = rows;
    if (changed)
        emit layoutChanged();
    if (!m_session)
        return;
    if (!m_session->running() && !m_session->isFinished())
        m_session->setSize(m_rows, m_cols, qRound(m_cols * m_cellW), qRound(m_rows * m_cellH));
    else if (changed || m_emu->rows() != m_rows || m_emu->columns() != m_cols)
        m_resizeTimer.start();
}

void TerminalView::geometryChange(const QRectF &newGeometry, const QRectF &oldGeometry)
{
    QQuickPaintedItem::geometryChange(newGeometry, oldGeometry);
    if (newGeometry.size() != oldGeometry.size())
        updateGridSize();
}

// ---------- Rolagem ----------

int TerminalView::maxScrollOffset() const
{
    if (!m_emu || m_emu->altScreen())
        return 0;
    return m_emu->scrollbackCount();
}

void TerminalView::setScrollOffset(int offset)
{
    offset = qBound(0, offset, maxScrollOffset());
    if (offset == m_scrollOffset)
        return;
    m_scrollOffset = offset;
    emit scrollChanged();
    update();
}

void TerminalView::scrollLines(int lines)
{
    setScrollOffset(m_scrollOffset + lines);
}

void TerminalView::scrollToBottom()
{
    setScrollOffset(0);
}

void TerminalView::onScrolledIntoHistory(int lines)
{
    // Lendo o histórico: o texto na tela fica parado enquanto chega saída nova
    if (m_scrollOffset > 0)
        m_scrollOffset = qMin(m_scrollOffset + lines, maxScrollOffset());
}

void TerminalView::onContentChanged()
{
    if (!m_emu)
        return;
    if (m_scrollOffset > maxScrollOffset())
        m_scrollOffset = maxScrollOffset();
    if (m_emu->scrollbackCount() != m_lastScrollbackCount) {
        m_lastScrollbackCount = m_emu->scrollbackCount();
        emit scrollChanged();
    }
    // A seleção pode ter saído do histórico (descartado)
    if (m_selActive && m_selStart.line < m_emu->firstLine()) {
        m_selActive = false;
        emit selectionChanged();
    }
    update();
}

void TerminalView::ensureLineVisible(qint64 line)
{
    if (!m_emu)
        return;
    const qint64 screenTop = m_emu->screenTopLine();
    const qint64 viewTop = screenTop - m_scrollOffset;
    const int rows = m_emu->rows();
    if (line < viewTop)
        setScrollOffset(int(screenTop - line));
    else if (line >= viewTop + rows)
        setScrollOffset(int(qMax<qint64>(0, screenTop + rows - 1 - line)));
}

// ---------- Desenho ----------

void TerminalView::paint(QPainter *p)
{
    if (!m_emu)
        return;
    const int rows = m_emu->rows();
    const int cols = m_emu->columns();
    const qint64 top = m_emu->screenTopLine() - m_scrollOffset;

    QColor defFg = m_palette.foreground;
    QColor defBg = m_palette.background;          // inválida = vidro
    const bool reverseScreen = m_emu->reverseVideo();
    if (reverseScreen) {
        const QColor bg = defBg.isValid() ? defBg : glassBase(m_dark);
        p->fillRect(QRectF(0, 0, width(), height()), defFg);
        defBg = defFg;
        defFg = bg;
    }
    const QColor solidBg = defBg.isValid() ? defBg : glassBase(m_dark);

    // Pesquisa: ocorrências visíveis
    const bool searching = !m_searchText.isEmpty();
    QVector<int> charCols;

    p->setRenderHint(QPainter::TextAntialiasing, true);

    for (int r = 0; r < rows; ++r) {
        const qint64 g = top + r;
        if (!m_emu->line(g, m_lineCache))
            continue;
        const QVector<Cell> &cells = m_lineCache.cells;
        const qreal y = m_padY + r * m_cellH;
        const int n = qMin(int(cells.size()), cols);

        // 1) Fundos das células (cores pedidas pelo programa e vídeo reverso)
        for (int c = 0; c < n;) {
            const Cell &cell = cells[c];
            QColor bg;
            if (cell.attrs & CellAttr::Reverse) {
                bg = cell.fg == CellColor::Default ? defFg : m_palette.resolve(cell.fg, true);
            } else if (cell.bg != CellColor::Default) {
                bg = m_palette.resolve(cell.bg, false);
            }
            int end = c + 1;
            if (bg.isValid()) {
                while (end < n) {
                    const Cell &nx = cells[end];
                    QColor nb;
                    if (nx.attrs & CellAttr::Reverse)
                        nb = nx.fg == CellColor::Default ? defFg : m_palette.resolve(nx.fg, true);
                    else if (nx.bg != CellColor::Default)
                        nb = m_palette.resolve(nx.bg, false);
                    if (nb != bg)
                        break;
                    ++end;
                }
                p->fillRect(QRectF(m_padX + c * m_cellW, y, (end - c) * m_cellW, m_cellH), bg);
            }
            c = end;
        }

        // 2) Ocorrências da pesquisa
        if (searching) {
            const QString text = m_emu->lineText(g, &charCols);
            qsizetype from = 0;
            while ((from = text.indexOf(m_searchText, from, Qt::CaseInsensitive)) >= 0) {
                const int c0 = charCols[from];
                const int c1 = charCols[qMin(from + m_searchText.size() - 1, charCols.size() - 1)];
                QColor hl = m_highlightColor;
                if (!(m_match.valid() && m_match.line == g && m_match.column == c0))
                    hl.setAlphaF(hl.alphaF() * 0.45f);
                p->fillRect(QRectF(m_padX + c0 * m_cellW, y, (c1 - c0 + 1) * m_cellW, m_cellH), hl);
                from += qMax<qsizetype>(1, m_searchText.size());
            }
        }

        // 3) Seleção
        if (m_selActive && g >= qMin(m_selStart.line, m_selEnd.line) && g <= qMax(m_selStart.line, m_selEnd.line)) {
            int c0 = cols, c1 = -1;
            for (int c = 0; c < cols; ++c)
                if (isSelected(g, c)) { c0 = qMin(c0, c); c1 = c; }
            if (c1 >= c0)
                p->fillRect(QRectF(m_padX + c0 * m_cellW, y, (c1 - c0 + 1) * m_cellW, m_cellH), m_selectionColor);
        }

        // 4) Texto
        const qreal baseline = y + m_ascent;
        QString run;
        for (int c = 0; c < n;) {
            const Cell &cell = cells[c];
            if (cell.width == 0 || cell.ch == 0 || cell.ch == ' ' || (cell.attrs & CellAttr::Conceal)) {
                // Espaço ainda pode ter sublinhado/riscado
                if (cell.ch == ' ' && (cell.attrs & (CellAttr::Underline | CellAttr::DoubleUnderline | CellAttr::CurlyUnderline | CellAttr::Strike))) {
                    QColor fg = (cell.attrs & CellAttr::Reverse)
                        ? (cell.bg == CellColor::Default ? solidBg : m_palette.resolve(cell.bg, false))
                        : (cell.fg == CellColor::Default ? defFg : m_palette.resolve(cell.fg, true));
                    p->setPen(fg);
                    const qreal x = m_padX + c * m_cellW;
                    if (cell.attrs & (CellAttr::Underline | CellAttr::DoubleUnderline | CellAttr::CurlyUnderline))
                        p->drawLine(QPointF(x, y + m_cellH - 1.5), QPointF(x + m_cellW, y + m_cellH - 1.5));
                    if (cell.attrs & CellAttr::Strike)
                        p->drawLine(QPointF(x, y + m_cellH / 2), QPointF(x + m_cellW, y + m_cellH / 2));
                }
                ++c;
                continue;
            }
            QColor fg;
            if (cell.attrs & CellAttr::Reverse)
                fg = cell.bg == CellColor::Default ? solidBg : m_palette.resolve(cell.bg, false);
            else
                fg = cell.fg == CellColor::Default ? defFg : m_palette.resolve(cell.fg, true);
            const bool bold = cell.attrs & CellAttr::Bold;
            const bool italic = cell.attrs & CellAttr::Italic;
            const QFont &font = bold ? (italic ? m_boldItalicFont : m_boldFont) : (italic ? m_italicFont : m_font);
            int end = c + 1;
            run.clear();
            if (simpleAscii(cell)) {
                // Sequência de letras comuns com o mesmo estilo: um só drawText
                run += QChar(char16_t(cell.ch));
                while (end < n) {
                    const Cell &nx = cells[end];
                    if (!simpleAscii(nx) || nx.fg != cell.fg || nx.bg != cell.bg || nx.attrs != cell.attrs)
                        break;
                    run += QChar(char16_t(nx.ch));
                    ++end;
                }
            } else {
                run = QString::fromUcs4(&cell.ch, 1);
                if (cell.combining > 0 && cell.combining <= m_lineCache.combining.size())
                    run += m_lineCache.combining.at(cell.combining - 1);
                end = c + qMax(1, int(cell.width));
            }
            const qreal x = m_padX + c * m_cellW;
            if (cell.width == 1 && isBoxDrawing(cell.ch)) {
                drawBoxGlyph(p, cell.ch, QRectF(x, y, m_cellW, m_cellH), fg);
                c = end;
                continue;
            }
            p->setFont(font);
            p->setPen(fg);
            p->drawText(QPointF(x, baseline), run);

            const qreal w = (end - c) * m_cellW;
            if (cell.attrs & (CellAttr::Underline | CellAttr::DoubleUnderline | CellAttr::CurlyUnderline)) {
                const qreal uy = y + m_cellH - 1.5;
                p->drawLine(QPointF(x, uy), QPointF(x + w, uy));
                if (cell.attrs & CellAttr::DoubleUnderline)
                    p->drawLine(QPointF(x, uy - 2), QPointF(x + w, uy - 2));
            }
            if (cell.attrs & CellAttr::Strike)
                p->drawLine(QPointF(x, y + m_cellH / 2), QPointF(x + w, y + m_cellH / 2));
            c = end;
        }
    }

    // 5) Cursor
    const int viewRow = m_emu->cursorRow() + m_scrollOffset;
    if (m_emu->cursorVisible() && viewRow >= 0 && viewRow < rows && m_preedit.isEmpty()) {
        const int blinkOverride = m_emu->cursorBlinkOverride();
        const bool blinking = blinkOverride < 0 ? m_cursorBlinkPref : blinkOverride == 1;
        if (!blinking || m_blinkOn || !m_focused) {
            const int shape = m_emu->cursorShape() > 0 ? m_emu->cursorShape() - 1 : m_cursorStyle;
            const int col = qMin(m_emu->cursorColumn(), cols - 1);
            const QColor cc = m_palette.cursor.isValid() ? m_palette.cursor : defFg;
            const qreal x = m_padX + col * m_cellW;
            const qreal y = m_padY + viewRow * m_cellH;
            if (!m_focused) {
                p->setPen(QPen(cc, 1));
                p->setBrush(Qt::NoBrush);
                p->drawRect(QRectF(x + 0.5, y + 0.5, m_cellW - 1, m_cellH - 1));
            } else if (shape == 1) {
                p->fillRect(QRectF(x, y + m_cellH - 2, m_cellW, 2), cc);
            } else if (shape == 2) {
                p->fillRect(QRectF(x, y, 2, m_cellH), cc);
            } else {
                // Bloco: o caractere aparece "por dentro" com a cor de fundo
                Line &l = m_lineCache;
                int cellWidth = 1;
                QString ch;
                if (m_emu->line(m_emu->screenTopLine() + m_emu->cursorRow(), l) && col < l.cells.size()) {
                    const Cell &cell = l.cells[col];
                    cellWidth = qMax(1, int(cell.width));
                    if (cell.ch > ' ')
                        ch = QString::fromUcs4(&cell.ch, 1);
                }
                p->fillRect(QRectF(x, y, m_cellW * cellWidth, m_cellH), cc);
                if (!ch.isEmpty()) {
                    p->setFont(m_font);
                    p->setPen(solidBg);
                    p->drawText(QPointF(x, y + m_ascent), ch);
                }
            }
        }
    }

    // 6) Texto em composição (método de entrada)
    if (!m_preedit.isEmpty() && viewRow >= 0 && viewRow < rows) {
        const qreal x = m_padX + m_emu->cursorColumn() * m_cellW;
        const qreal y = m_padY + viewRow * m_cellH;
        const qreal w = QFontMetricsF(m_font).horizontalAdvance(m_preedit);
        p->fillRect(QRectF(x, y, w, m_cellH), solidBg);
        p->setFont(m_font);
        p->setPen(defFg);
        p->drawText(QPointF(x, y + m_ascent), m_preedit);
        p->drawLine(QPointF(x, y + m_cellH - 1), QPointF(x + w, y + m_cellH - 1));
    }
}

// ---------- Cursor piscando ----------

void TerminalView::restartBlink()
{
    m_blinkOn = true;
    const int override = m_emu ? m_emu->cursorBlinkOverride() : -1;
    const bool blinking = override < 0 ? m_cursorBlinkPref : override == 1;
    // Sem piscar com "animações reduzidas" do sistema (intervalo zero no KDE)
    if (blinking && m_focused && QGuiApplication::styleHints()->cursorFlashTime() > 0)
        m_blinkTimer.start();
    else
        m_blinkTimer.stop();
    update();
}

void TerminalView::focusInEvent(QFocusEvent *event)
{
    QQuickPaintedItem::focusInEvent(event);
    m_focused = true;
    if (m_emu)
        m_emu->focusChanged(true);
    restartBlink();
}

void TerminalView::focusOutEvent(QFocusEvent *event)
{
    QQuickPaintedItem::focusOutEvent(event);
    m_focused = false;
    if (m_emu)
        m_emu->focusChanged(false);
    restartBlink();
}

// ---------- Teclado ----------

bool TerminalView::event(QEvent *event)
{
    // Tab e Shift+Tab são do programa (completar comandos), não da troca de foco
    if (event->type() == QEvent::KeyPress) {
        auto *ke = static_cast<QKeyEvent *>(event);
        if (ke->key() == Qt::Key_Tab || ke->key() == Qt::Key_Backtab) {
            keyPressEvent(ke);
            return true;
        }
    }
    return QQuickPaintedItem::event(event);
}

void TerminalView::keyPressEvent(QKeyEvent *event)
{
    if (!m_emu || !m_session) {
        event->ignore();
        return;
    }
    const Qt::KeyboardModifiers mods = event->modifiers() & ~Qt::KeypadModifier;

    // Rolagem do histórico pelo teclado (não vai para o programa)
    if (mods == Qt::ShiftModifier && (event->key() == Qt::Key_PageUp || event->key() == Qt::Key_PageDown)) {
        scrollLines(event->key() == Qt::Key_PageUp ? m_emu->rows() - 1 : -(m_emu->rows() - 1));
        event->accept();
        return;
    }
    if (mods == (Qt::ShiftModifier | Qt::ControlModifier) && (event->key() == Qt::Key_Home || event->key() == Qt::Key_End)) {
        setScrollOffset(event->key() == Qt::Key_Home ? maxScrollOffset() : 0);
        event->accept();
        return;
    }

    const KeyInput in = mapKey(event->key(), event->modifiers(), event->text());
    if (in.type == KeyInput::Key) {
        m_emu->sendKey(in.key, in.modifiers);
    } else if (in.type == KeyInput::Chars) {
        for (char32_t c : in.chars)
            m_emu->sendChar(c, in.modifiers);
    } else {
        event->accept();
        return;
    }
    scrollToBottom();
    restartBlink();
    event->accept();
}

void TerminalView::inputMethodEvent(QInputMethodEvent *event)
{
    if (m_emu && !event->commitString().isEmpty()) {
        const QList<uint> ucs = event->commitString().toUcs4();
        for (uint c : ucs)
            m_emu->sendChar(char32_t(c), 0);
        scrollToBottom();
    }
    m_preedit = event->preeditString();
    update();
    event->accept();
}

QVariant TerminalView::inputMethodQuery(Qt::InputMethodQuery query) const
{
    switch (query) {
    case Qt::ImEnabled:
        return true;
    case Qt::ImHints:
        return int(Qt::ImhNoPredictiveText | Qt::ImhNoAutoUppercase | Qt::ImhPreferLatin);
    case Qt::ImFont:
        return m_font;
    case Qt::ImCursorRectangle:
    case Qt::ImAnchorRectangle: {
        if (!m_emu)
            return QRectF();
        const qreal x = m_padX + m_emu->cursorColumn() * m_cellW;
        const qreal y = m_padY + (m_emu->cursorRow() + m_scrollOffset) * m_cellH;
        return QRectF(x, y, m_cellW, m_cellH);
    }
    case Qt::ImCursorPosition:
    case Qt::ImAnchorPosition:
        return 0;
    case Qt::ImSurroundingText:
    case Qt::ImCurrentSelection:
        return QString();
    default:
        return QQuickPaintedItem::inputMethodQuery(query);
    }
}

// ---------- Mouse ----------

bool TerminalView::mouseTracking() const
{
    return m_emu && m_emu->mouseMode() != VTERM_PROP_MOUSE_NONE;
}

bool TerminalView::forwardMouseToProgram(Qt::KeyboardModifiers mods) const
{
    // Shift sempre fica com o Vox (selecionar e menu), mesmo em programas que usam o mouse
    return mouseTracking() && !(mods & Qt::ShiftModifier) && m_scrollOffset == 0;
}

bool TerminalView::screenCellAt(const QPointF &p, int &row, int &col) const
{
    if (!m_emu)
        return false;
    row = qBound(0, int((p.y() - m_padY) / m_cellH), m_emu->rows() - 1);
    col = qBound(0, int((p.x() - m_padX) / m_cellW), m_emu->columns() - 1);
    return true;
}

TerminalView::GridPos TerminalView::posAt(const QPointF &p, bool clampToGrid) const
{
    GridPos pos;
    if (!m_emu)
        return pos;
    int row = int(std::floor((p.y() - m_padY) / m_cellH));
    int col = int(std::floor((p.x() - m_padX) / m_cellW));
    if (clampToGrid) {
        row = qBound(0, row, m_emu->rows() - 1);
        col = qBound(0, col, m_emu->columns() - 1);
    }
    pos.line = m_emu->screenTopLine() - m_scrollOffset + row;
    pos.col = col;
    return pos;
}

static int vtermButton(Qt::MouseButton b)
{
    switch (b) {
    case Qt::LeftButton: return 1;
    case Qt::MiddleButton: return 2;
    case Qt::RightButton: return 3;
    default: return 0;
    }
}

void TerminalView::mousePressEvent(QMouseEvent *event)
{
    forceActiveFocus(Qt::MouseFocusReason);
    if (!m_emu) {
        event->ignore();
        return;
    }
    const QPointF pos = event->position();
    const Qt::KeyboardModifiers mods = event->modifiers();

    if (forwardMouseToProgram(mods)) {
        int row, col;
        const int btn = vtermButton(event->button());
        if (btn && screenCellAt(pos, row, col)) {
            const int vmods = vtermModifiers(mods);
            m_emu->sendMouseMove(row, col, vmods);
            m_emu->sendMouseButton(btn, true, vmods);
            m_mouseButtonsToProgram |= event->button();
        }
        event->accept();
        return;
    }

    if (event->button() == Qt::RightButton) {
        emit contextMenuRequested(pos.x(), pos.y());
        event->accept();
        return;
    }
    if (event->button() == Qt::MiddleButton) {
        paste(true, m_confirmPaste);
        event->accept();
        return;
    }
    if (event->button() != Qt::LeftButton) {
        event->ignore();
        return;
    }

    // Clique simples, duplo (palavra) e triplo (linha)
    const int interval = QGuiApplication::styleHints()->mouseDoubleClickInterval();
    if (m_lastClick.isValid() && m_lastClick.elapsed() < interval
        && (pos - m_pressPos).manhattanLength() < 6)
        m_clickCount = m_clickCount % 3 + 1;
    else
        m_clickCount = 1;
    m_lastClick.restart();
    m_pressPos = pos;

    const GridPos gp = posAt(pos);
    if ((mods & Qt::ShiftModifier) && m_selActive && m_clickCount == 1) {
        updateSelection(gp);
    } else {
        m_selMode = m_clickCount - 1;
        m_selAnchor = gp;
        m_selStart = gp;
        m_selEnd = gp;
        const bool was = m_selActive;
        m_selActive = m_selMode > 0;
        if (m_selActive)
            expandSelection();
        if (was != m_selActive)
            emit selectionChanged();
    }
    m_selecting = true;
    update();
    event->accept();
}

void TerminalView::mouseDoubleClickEvent(QMouseEvent *event)
{
    mousePressEvent(event);
}

void TerminalView::mouseMoveEvent(QMouseEvent *event)
{
    if (!m_emu)
        return;
    const QPointF pos = event->position();
    if (m_mouseButtonsToProgram) {
        int row, col;
        if (m_emu->mouseMode() >= VTERM_PROP_MOUSE_DRAG && screenCellAt(pos, row, col))
            m_emu->sendMouseMove(row, col, vtermModifiers(event->modifiers()));
        return;
    }
    if (!m_selecting)
        return;
    if (!m_selActive && (pos - m_pressPos).manhattanLength() < 4)
        return;
    // Fora da área: rola o histórico enquanto seleciona
    m_autoScrollDir = pos.y() < 0 ? 1 : (pos.y() > height() ? -1 : 0);
    if (m_autoScrollDir != 0 && !m_autoScroll.isActive())
        m_autoScroll.start();
    else if (m_autoScrollDir == 0)
        m_autoScroll.stop();
    const bool was = m_selActive;
    m_selActive = true;
    updateSelection(posAt(pos));
    if (!was)
        emit selectionChanged();
}

void TerminalView::mouseReleaseEvent(QMouseEvent *event)
{
    if (m_mouseButtonsToProgram & event->button()) {
        m_mouseButtonsToProgram &= ~int(event->button());
        int row, col;
        if (m_emu && screenCellAt(event->position(), row, col)) {
            m_emu->sendMouseMove(row, col, vtermModifiers(event->modifiers()));
            m_emu->sendMouseButton(vtermButton(event->button()), false, vtermModifiers(event->modifiers()));
        }
        return;
    }
    if (m_selecting && event->button() == Qt::LeftButton) {
        m_selecting = false;
        m_autoScroll.stop();
        if (m_selActive)
            setPrimarySelection();
    }
}

void TerminalView::hoverMoveEvent(QHoverEvent *event)
{
    if (m_emu && m_emu->mouseMode() == VTERM_PROP_MOUSE_MOVE && !m_mouseButtonsToProgram
        && forwardMouseToProgram(event->modifiers())) {
        int row, col;
        if (screenCellAt(event->position(), row, col))
            m_emu->sendMouseMove(row, col, vtermModifiers(event->modifiers()));
    }
}

void TerminalView::wheelEvent(QWheelEvent *event)
{
    if (!m_emu) {
        event->ignore();
        return;
    }
    m_wheelAccum += event->angleDelta().y();
    const int steps = m_wheelAccum / 120;
    m_wheelAccum %= 120;
    event->accept();
    if (steps == 0)
        return;

    if (event->modifiers() & Qt::ControlModifier) {
        emit zoomRequested(steps > 0 ? 1 : -1);
        return;
    }
    if (forwardMouseToProgram(event->modifiers())) {
        int row, col;
        if (screenCellAt(event->position(), row, col)) {
            const int vmods = vtermModifiers(event->modifiers());
            m_emu->sendMouseMove(row, col, vmods);
            for (int i = 0; i < qAbs(steps); ++i)
                m_emu->sendMouseButton(steps > 0 ? 4 : 5, true, vmods);
        }
        return;
    }
    if (m_emu->altScreen()) {
        // less, man, vim sem mouse: a roda vira setas (como em outros terminais)
        for (int i = 0; i < qAbs(steps) * 3; ++i)
            m_emu->sendKey(steps > 0 ? VTERM_KEY_UP : VTERM_KEY_DOWN, 0);
        return;
    }
    scrollLines(steps * 3);
}

// ---------- Seleção ----------

void TerminalView::updateSelection(const GridPos &to)
{
    const GridPos &a = m_selAnchor;
    const bool forward = to.line > a.line || (to.line == a.line && to.col >= a.col);
    m_selStart = forward ? a : to;
    m_selEnd = forward ? to : a;
    expandSelection();
    update();
}

void TerminalView::expandSelection()
{
    if (!m_emu)
        return;
    if (m_selMode == 2) {               // linha inteira
        m_selStart.col = 0;
        m_selEnd.col = m_emu->columns() - 1;
        return;
    }
    if (m_selMode == 1) {               // palavra
        Line l;
        if (m_emu->line(m_selStart.line, l)) {
            int c = qMin(m_selStart.col, int(l.cells.size()) - 1);
            if (c >= 0 && isWordCharacter(l.cells[c].ch)) {
                while (c > 0 && (l.cells[c - 1].width == 0 || isWordCharacter(l.cells[c - 1].ch)))
                    --c;
                m_selStart.col = c;
            }
        }
        if (m_emu->line(m_selEnd.line, l)) {
            int c = qMin(m_selEnd.col, int(l.cells.size()) - 1);
            if (c >= 0 && isWordCharacter(l.cells[c].ch)) {
                while (c + 1 < l.cells.size() && (l.cells[c + 1].width == 0 || isWordCharacter(l.cells[c + 1].ch)))
                    ++c;
                m_selEnd.col = c;
            }
        }
    }
}

bool TerminalView::isSelected(qint64 line, int col) const
{
    if (!m_selActive)
        return false;
    if (line < m_selStart.line || line > m_selEnd.line)
        return false;
    if (line == m_selStart.line && col < m_selStart.col)
        return false;
    if (line == m_selEnd.line && col > m_selEnd.col)
        return false;
    return true;
}

void TerminalView::autoScrollTick()
{
    if (!m_selecting || m_autoScrollDir == 0) {
        m_autoScroll.stop();
        return;
    }
    scrollLines(m_autoScrollDir);
    const QPointF edge(m_pressPos.x(), m_autoScrollDir > 0 ? m_padY : height() - m_padY - 1);
    updateSelection(posAt(edge));
}

QString TerminalView::selectedText() const
{
    if (!m_selActive || !m_emu)
        return {};
    return m_emu->text(m_selStart.line, m_selStart.col, m_selEnd.line, m_selEnd.col);
}

void TerminalView::setPrimarySelection()
{
    QClipboard *cb = QGuiApplication::clipboard();
    if (cb->supportsSelection()) {
        const QString t = selectedText();
        if (!t.isEmpty())
            cb->setText(t, QClipboard::Selection);
    }
}

void TerminalView::copySelection()
{
    const QString t = selectedText();
    if (!t.isEmpty())
        QGuiApplication::clipboard()->setText(t, QClipboard::Clipboard);
}

void TerminalView::selectAll()
{
    if (!m_emu)
        return;
    m_selMode = 0;
    m_selStart = {m_emu->firstLine(), 0};
    m_selEnd = {m_emu->lineCount() - 1, m_emu->columns() - 1};
    m_selAnchor = m_selStart;
    m_selActive = true;
    setPrimarySelection();
    emit selectionChanged();
    update();
}

void TerminalView::clearSelection()
{
    if (!m_selActive)
        return;
    m_selActive = false;
    emit selectionChanged();
    update();
}

// ---------- Colar ----------

void TerminalView::paste(bool fromPrimarySelection, bool confirm)
{
    if (!m_session)
        return;
    QClipboard *cb = QGuiApplication::clipboard();
    const QClipboard::Mode mode = fromPrimarySelection && cb->supportsSelection()
                                      ? QClipboard::Selection : QClipboard::Clipboard;
    const QString raw = cb->text(mode);
    if (raw.isEmpty())
        return;
    const PasteAnalysis a = analyzePaste(raw);
    if (confirm && a.needsConfirmation())
        emit pasteNeedsConfirmation(a.text, a.lines, a.hadControlChars);
    else
        pasteConfirmed(a.text);
}

void TerminalView::pasteConfirmed(const QString &text)
{
    if (!m_session || text.isEmpty())
        return;
    m_session->paste(text);
    scrollToBottom();
}

// ---------- Pesquisa ----------

void TerminalView::setSearchText(const QString &text)
{
    if (text == m_searchText)
        return;
    m_searchText = text;
    m_match = {};
    if (!text.isEmpty())
        findNext(true);
    emit searchChanged();
    update();
}

bool TerminalView::findNext(bool backward)
{
    if (!m_emu || m_searchText.isEmpty()) {
        m_match = {};
        emit searchChanged();
        return false;
    }
    qint64 line;
    int col;
    if (m_match.valid()) {
        line = m_match.line;
        col = m_match.column;
    } else if (backward) {
        line = m_emu->lineCount() - 1;
        col = m_emu->columns();
    } else {
        line = m_emu->firstLine();
        col = -1;
    }
    SearchMatch m = m_emu->find(m_searchText, line, col, backward);
    if (!m.valid()) {
        // Recomeça do outro extremo
        m = backward ? m_emu->find(m_searchText, m_emu->lineCount() - 1, m_emu->columns(), true)
                     : m_emu->find(m_searchText, m_emu->firstLine(), -1, false);
    }
    m_match = m;
    if (m.valid())
        ensureLineVisible(m.line);
    emit searchChanged();
    update();
    return m.valid();
}
