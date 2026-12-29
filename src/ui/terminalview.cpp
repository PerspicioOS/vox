// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Perspicio OS
#include "terminalview.h"

#include "core/links.h"
#include "core/terminalsession.h"
#include "boxdrawing.h"
#include "inputmapping.h"

#include <QClipboard>
#include <QDir>
#include <QDropEvent>
#include <QMimeData>
#include <QCursor>
#include <QFontDatabase>
#include <QFontMetricsF>
#include <QGuiApplication>
#include <QInputMethodEvent>
#include <QGlyphRun>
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
    setFlag(ItemAcceptsDrops, true);
    setAcceptHoverEvents(m_openLinks);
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
        updateCursorArea();             // só a célula do cursor, não a tela toda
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
            updateHoverAcceptance();
            if (m_emu && m_emu->altScreen() && m_scrollOffset != 0) {
                m_scrollOffset = 0;
                emit scrollChanged();
            }
            restartBlink();
            emit modesChanged();
            updateAll();
        });
        connect(m_session, &QObject::destroyed, this, [this] { m_emu = nullptr; });
        updateGridSize();
    }
    emit sessionChanged();
    emit scrollChanged();
    emit selectionChanged();
    emit modesChanged();
    updateAll();
}

void TerminalView::setEmulatorForTesting(Vox::TerminalEmulator *emulator)
{
    m_emu = emulator;
    updateAll();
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
    updateAll();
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
    updateAll();
}

void TerminalView::setHighlightColor(const QColor &c)
{
    if (c == m_highlightColor) return;
    m_highlightColor = c;
    emit appearanceChanged();
    updateAll();
}

void TerminalView::setConfirmPaste(bool on)
{
    if (on == m_confirmPaste) return;
    m_confirmPaste = on;
    emit appearanceChanged();
}

void TerminalView::setWindowsClipboardKeys(bool on)
{
    if (on == m_windowsClipboard)
        return;
    m_windowsClipboard = on;
    emit behaviorChanged();
}

void TerminalView::setOpenLinks(bool on)
{
    if (on == m_openLinks)
        return;
    m_openLinks = on;
    if (!on)
        clearLinkHover();
    updateHoverAcceptance();
    emit behaviorChanged();
}

void TerminalView::updateHoverAcceptance()
{
    // O mouse parado em cima de um link (com Ctrl) só é acompanhado com a opção ligada
    setAcceptHoverEvents(m_openLinks || (m_emu && m_emu->mouseMode() == VTERM_PROP_MOUSE_MOVE));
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
    updateAll();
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

    invalidateGlyphCaches();
    const QFontMetricsF fm(m_font);
    m_cellW = qMax<qreal>(1.0, fm.horizontalAdvance(QLatin1Char('M')));
    m_cellH = qMax<qreal>(1.0, qCeil(fm.height()));
    m_ascent = fm.ascent() + (m_cellH - fm.height()) / 2;
    emit fontChanged();
    updateGridSize();
    updateAll();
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
    if (m_hoverLink.valid)
        updateLinkHover(m_hoverPos, QGuiApplication::queryKeyboardModifiers());
    updateAll();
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
    if (m_hoverLink.valid)              // o texto embaixo do mouse pode ter mudado
        updateLinkHover(m_hoverPos, QGuiApplication::queryKeyboardModifiers());
    if (m_scrollOffset > maxScrollOffset())
        m_scrollOffset = maxScrollOffset();
    if (m_emu->scrollbackCount() != m_lastScrollbackCount) {
        m_lastScrollbackCount = m_emu->scrollbackCount();
        // Avisado uma vez por quadro (em updatePolish), não a cada bloco de saída
        m_scrollSignalPending = true;
        polish();
    }
    // A seleção pode ter saído do histórico (descartado)
    if (m_selActive && m_selStart.line < m_emu->firstLine()) {
        m_selActive = false;
        emit selectionChanged();
    }
    int first, last;
    bool full;
    if (m_emu->takeDamage(first, last, full))
        scheduleUpdate(full, first, last);
}

void TerminalView::updatePolish()
{
    if (m_scrollSignalPending) {
        m_scrollSignalPending = false;
        emit scrollChanged();
    }
}

// Redesenha só as linhas da tela que mudaram. Com o histórico rolado para cima, com pesquisa ou
// seleção ativas, redesenha tudo (raro e barato).
void TerminalView::scheduleUpdate(bool full, int firstRow, int lastRow)
{
    if (!m_emu)
        return;
    if (full || m_scrollOffset != 0 || !m_searchText.isEmpty() || lastRow < firstRow) {
        updateAll();
        return;
    }
    // A linha onde o cursor estava desenhado também precisa sair
    if (m_cursorViewRow >= 0) {
        firstRow = qMin(firstRow, m_cursorViewRow);
        lastRow = qMax(lastRow, m_cursorViewRow);
    }
    const qreal y0 = m_padY + firstRow * m_cellH;
    const qreal y1 = m_padY + (lastRow + 1) * m_cellH;
    // Toda a largura (inclui as margens); linhas inteiras, arredondadas para fora
    update(QRect(0, int(std::floor(y0)), int(std::ceil(width())), int(std::ceil(y1) - std::floor(y0))));
}

// Redesenho completo. Não usa update() sem retângulo: no QQuickPaintedItem, um update(retângulo)
// chamado depois dele, antes do próximo quadro, reduz a área suja a esse retângulo, e o resto da
// tela ficaria com o desenho antigo (acontecia ao redimensionar, quando o shell redesenha o prompt)
void TerminalView::updateAll()
{
    update(QRect(0, 0, int(std::ceil(width())) + 1, int(std::ceil(height())) + 1));
}

void TerminalView::updateCursorArea()
{
    if (!m_emu)
        return;
    const int row = m_emu->cursorRow() + m_scrollOffset;
    if (row < 0 || row >= m_emu->rows()) {
        if (m_cursorViewRow >= 0)
            scheduleUpdate(false, m_cursorViewRow, m_cursorViewRow);
        return;
    }
    scheduleUpdate(false, row, row);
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

// Cache de glifos de uma variação da fonte (normal, negrito, itálico, negrito itálico).
// As letras viram índices de glifo uma vez só; o desenho usa QGlyphRun com posições exatas por
// coluna, sem passar pelo motor de texto (formatação/shaping) a cada quadro.
quint32 TerminalView::GlyphCache::glyph(char32_t c)
{
    if (c < 128) {
        quint32 &g = ascii[c];
        if (g == kUnknown)
            g = lookup(c);
        return g;
    }
    auto it = other.constFind(c);
    if (it != other.constEnd())
        return it.value();
    const quint32 g = lookup(c);
    if (other.size() < 4096)
        other.insert(c, g);
    return g;
}

quint32 TerminalView::GlyphCache::lookup(char32_t c) const
{
    const QString s = QString::fromUcs4(&c, 1);
    QList<quint32> idx = raw.glyphIndexesForString(s);
    // 0 = a fonte não tem a letra (vai pelo caminho com fonte substituta)
    return idx.size() == 1 ? idx.first() : 0;
}

void TerminalView::prepareGlyphCaches(QPainter *p)
{
    // As fontes são resolvidas para o dispositivo de desenho, como o QPainter faria com drawText
    const int dpi = p->device() ? p->device()->logicalDpiY() : 96;
    if (dpi == m_glyphDpi && m_glyphs[0].raw.isValid())
        return;
    m_glyphDpi = dpi;
    const QFont *fonts[4] = {&m_font, &m_boldFont, &m_italicFont, &m_boldItalicFont};
    for (int i = 0; i < 4; ++i) {
        GlyphCache &gc = m_glyphs[i];
        gc.raw = QRawFont::fromFont(QFont(*fonts[i], p->device()));
        gc.ascii.fill(GlyphCache::kUnknown);
        gc.other.clear();
    }
}

void TerminalView::invalidateGlyphCaches()
{
    m_glyphDpi = -1;
    for (GlyphCache &gc : m_glyphs)
        gc.raw = QRawFont();
}

void TerminalView::paint(QPainter *p)
{
    if (!m_emu)
        return;
    const int rows = m_emu->rows();
    const int cols = m_emu->columns();
    const qint64 top = m_emu->screenTopLine() - m_scrollOffset;
    prepareGlyphCaches(p);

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

    // Só as linhas dentro da área a redesenhar
    int firstRow = 0;
    int lastRow = rows - 1;
    if (p->hasClipping()) {
        const QRectF clip = p->clipBoundingRect();
        firstRow = qBound(0, int(std::floor((clip.top() - m_padY) / m_cellH)), rows - 1);
        lastRow = qBound(0, int(std::ceil((clip.bottom() - m_padY) / m_cellH)), rows - 1);
    }


    // Pesquisa: ocorrências visíveis
    const bool searching = !m_searchText.isEmpty();
    QVector<int> charCols;

    p->setRenderHint(QPainter::TextAntialiasing, true);

    auto fgOf = [&](const Cell &cell) {
        if (cell.attrs & CellAttr::Reverse)
            return cell.bg == CellColor::Default ? solidBg : m_palette.resolve(cell.bg, false);
        return cell.fg == CellColor::Default ? defFg : m_palette.resolve(cell.fg, true);
    };
    auto bgOf = [&](const Cell &cell) {
        if (cell.attrs & CellAttr::Reverse)
            return cell.fg == CellColor::Default ? defFg : m_palette.resolve(cell.fg, true);
        return cell.bg != CellColor::Default ? m_palette.resolve(cell.bg, false) : QColor();
    };

    LineView lv;
    for (int r = firstRow; r <= lastRow; ++r) {
        const qint64 g = top + r;
        if (!m_emu->lineView(g, lv))
            continue;
        const Cell *cells = lv.cells;
        const qreal y = m_padY + r * m_cellH;
        const int n = qMin(lv.count, cols);

        // 1) Fundos das células (cores pedidas pelo programa e vídeo reverso)
        for (int c = 0; c < n;) {
            const Cell &cell = cells[c];
            int end = c + 1;
            if (cell.bg == CellColor::Default && !(cell.attrs & CellAttr::Reverse)) {
                c = end;
                continue;
            }
            const QColor bg = bgOf(cell);
            if (bg.isValid()) {
                while (end < n) {
                    const Cell &nx = cells[end];
                    if (nx.bg == cell.bg && nx.fg == cell.fg && (nx.attrs & CellAttr::Reverse) == (cell.attrs & CellAttr::Reverse)) {
                        ++end;
                        continue;
                    }
                    if (bgOf(nx) != bg)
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
        if (m_selActive && g >= m_selStart.line && g <= m_selEnd.line) {
            const int c0 = g == m_selStart.line ? m_selStart.col : 0;
            const int c1 = g == m_selEnd.line ? m_selEnd.col : cols - 1;
            if (c1 >= c0)
                p->fillRect(QRectF(m_padX + c0 * m_cellW, y, (c1 - c0 + 1) * m_cellW, m_cellH), m_selectionColor);
        }

        // 4) Texto
        const qreal baseline = y + m_ascent;
        for (int c = 0; c < n;) {
            const Cell &cell = cells[c];
            if (cell.width == 0 || cell.ch == 0 || cell.ch == ' ' || (cell.attrs & CellAttr::Conceal)) {
                // Espaço ainda pode ter sublinhado/riscado
                if (cell.ch == ' ' && (cell.attrs & (CellAttr::Underline | CellAttr::DoubleUnderline | CellAttr::CurlyUnderline | CellAttr::Strike))) {
                    p->setPen(fgOf(cell));
                    const qreal x = m_padX + c * m_cellW;
                    if (cell.attrs & (CellAttr::Underline | CellAttr::DoubleUnderline | CellAttr::CurlyUnderline))
                        p->drawLine(QPointF(x, y + m_cellH - 1.5), QPointF(x + m_cellW, y + m_cellH - 1.5));
                    if (cell.attrs & CellAttr::Strike)
                        p->drawLine(QPointF(x, y + m_cellH / 2), QPointF(x + m_cellW, y + m_cellH / 2));
                }
                ++c;
                continue;
            }
            const QColor fg = fgOf(cell);
            const bool bold = cell.attrs & CellAttr::Bold;
            const bool italic = cell.attrs & CellAttr::Italic;
            const int style = (bold ? 1 : 0) | (italic ? 2 : 0);
            const QFont &font = bold ? (italic ? m_boldItalicFont : m_boldFont) : (italic ? m_italicFont : m_font);
            const qreal x = m_padX + c * m_cellW;
            int end = c + 1;

            if (cell.width == 1 && isBoxDrawing(cell.ch)) {
                drawBoxGlyph(p, cell.ch, QRectF(x, y, m_cellW, m_cellH), fg);
            } else {
                GlyphCache &gc = m_glyphs[style];
                const quint32 glyph = (cell.combining == 0 && gc.raw.isValid()) ? gc.glyph(cell.ch) : 0;
                if (glyph != 0 && cell.width == 1) {
                    // Sequência de letras com o mesmo estilo que a fonte tem: um só QGlyphRun
                    m_glyphIndexes.clear();
                    m_glyphPositions.clear();
                    m_glyphIndexes.append(glyph);
                    m_glyphPositions.append(QPointF(x, baseline));
                    while (end < n) {
                        const Cell &nx = cells[end];
                        if (nx.width != 1 || nx.combining != 0 || nx.ch <= ' ' || nx.fg != cell.fg
                            || nx.bg != cell.bg || nx.attrs != cell.attrs || isBoxDrawing(nx.ch))
                            break;
                        const quint32 ng = gc.glyph(nx.ch);
                        if (ng == 0)
                            break;
                        m_glyphIndexes.append(ng);
                        m_glyphPositions.append(QPointF(m_padX + end * m_cellW, baseline));
                        ++end;
                    }
                    QGlyphRun run;
                    run.setRawFont(gc.raw);
                    run.setGlyphIndexes(m_glyphIndexes);
                    run.setPositions(m_glyphPositions);
                    p->setPen(fg);
                    p->drawGlyphRun(QPointF(0, 0), run);
                } else {
                    // Letras que a fonte não tem (fonte substituta), acentos combinados, emoji
                    QString text = QString::fromUcs4(&cell.ch, 1);
                    if (cell.combining > 0 && lv.combining && cell.combining <= lv.combining->size())
                        text += lv.combining->at(cell.combining - 1);
                    end = c + qMax(1, int(cell.width));
                    p->setFont(font);
                    p->setPen(fg);
                    p->drawText(QPointF(x, baseline), text);
                }
            }

            const qreal w = (end - c) * m_cellW;
            if (cell.attrs & (CellAttr::Underline | CellAttr::DoubleUnderline | CellAttr::CurlyUnderline)) {
                p->setPen(fg);
                const qreal uy = y + m_cellH - 1.5;
                p->drawLine(QPointF(x, uy), QPointF(x + w, uy));
                if (cell.attrs & CellAttr::DoubleUnderline)
                    p->drawLine(QPointF(x, uy - 2), QPointF(x + w, uy - 2));
            }
            if (cell.attrs & CellAttr::Strike) {
                p->setPen(fg);
                p->drawLine(QPointF(x, y + m_cellH / 2), QPointF(x + w, y + m_cellH / 2));
            }
            c = end;
        }
    }

    // Link sob o mouse com Ctrl: sublinhado na cor de destaque
    if (m_hoverLink.valid) {
        QColor lc = m_highlightColor;
        lc.setAlpha(255);
        p->setPen(QPen(lc, 1.5));
        for (int r = firstRow; r <= lastRow; ++r) {
            const qint64 g = top + r;
            if (g < m_hoverLink.start.line || g > m_hoverLink.end.line)
                continue;
            const int c0 = g == m_hoverLink.start.line ? m_hoverLink.start.col : 0;
            const int c1 = g == m_hoverLink.end.line ? m_hoverLink.end.col : cols - 1;
            const qreal uy = m_padY + r * m_cellH + m_cellH - 1.5;
            p->drawLine(QPointF(m_padX + c0 * m_cellW, uy), QPointF(m_padX + (c1 + 1) * m_cellW, uy));
        }
    }

    // 5) Cursor
    const int viewRow = m_emu->cursorRow() + m_scrollOffset;
    m_cursorViewRow = -1;
    if (m_emu->cursorVisible() && viewRow >= 0 && viewRow < rows && m_preedit.isEmpty()) {
        m_cursorViewRow = viewRow;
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
                int cellWidth = 1;
                QString ch;
                if (m_emu->lineView(m_emu->screenTopLine() + m_emu->cursorRow(), lv) && col < lv.count) {
                    const Cell &cell = lv.cells[col];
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
    updateCursorArea();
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

    if (event->key() == Qt::Key_Control)
        updateLinkHover(m_hoverPos, Qt::ControlModifier);

    // Ctrl+C (com seleção) e Ctrl+V como no Windows, se ligado
    switch (windowsClipboardKey(event->key(), event->modifiers(), m_windowsClipboard, m_selActive,
                                m_emu->altScreen())) {
    case ClipboardKey::Copy:
        copySelection();
        clearSelection();
        event->accept();
        return;
    case ClipboardKey::Paste:
        paste(false, m_confirmPaste);
        event->accept();
        return;
    case ClipboardKey::None:
        break;
    }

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
    updateAll();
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

    // Ctrl+clique num link: abre (antes do programa, mesmo nos que usam o mouse)
    if (event->button() == Qt::LeftButton && m_openLinks
        && (mods & (Qt::ControlModifier | Qt::ShiftModifier | Qt::AltModifier | Qt::MetaModifier)) == Qt::ControlModifier) {
        const LinkHit hit = linkAtGrid(posAt(pos, false));
        if (hit.valid) {
            emit linkActivated(hit.target, hit.text, hit.fromProgram);
            event->accept();
            return;
        }
    }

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
    updateAll();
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
    m_hoverPos = event->position();
    updateLinkHover(m_hoverPos, event->modifiers());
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
    updateAll();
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
    updateAll();
}

void TerminalView::clearSelection()
{
    if (!m_selActive)
        return;
    m_selActive = false;
    emit selectionChanged();
    updateAll();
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
    updateAll();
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
    updateAll();
    return m.valid();
}

// ---------- Links ----------

void TerminalView::hoverLeaveEvent(QHoverEvent *event)
{
    m_hoverPos = QPointF(-1, -1);
    clearLinkHover();
    QQuickPaintedItem::hoverLeaveEvent(event);
}

void TerminalView::keyReleaseEvent(QKeyEvent *event)
{
    if (event->key() == Qt::Key_Control)
        clearLinkHover();
    QQuickPaintedItem::keyReleaseEvent(event);
}

TerminalView::LinkHit TerminalView::linkAtGrid(const GridPos &pos) const
{
    LinkHit hit;
    if (!m_emu || pos.col < 0 || pos.col >= m_emu->columns())
        return hit;
    LineView lv;
    if (!m_emu->lineView(pos.line, lv) || pos.col >= lv.count)
        return hit;

    // 1) Link criado pelo programa (OSC 8)
    int s = 0, len = 0;
    const QString programLink = m_emu->hyperlinkAt(pos.line, pos.col, &s, &len);
    if (!programLink.isEmpty()) {
        hit.valid = true;
        hit.target = programLink;
        hit.fromProgram = true;
        hit.start = {pos.line, s};
        hit.end = {pos.line, s + len - 1};
        hit.text = m_emu->text(pos.line, s, pos.line, s + len - 1);
        return hit;
    }

    // 2) Endereço ou caminho escrito no texto: junta a linha lógica (linhas quebradas)
    constexpr int kMaxLines = 40;
    qint64 first = pos.line;
    for (int i = 0; i < kMaxLines && first > m_emu->firstLine(); ++i) {
        LineView v;
        if (!m_emu->lineView(first, v) || !v.continuation)
            break;
        --first;
    }
    qint64 last = pos.line;
    for (int i = 0; i < kMaxLines; ++i) {
        LineView v;
        if (!m_emu->lineView(last + 1, v) || !v.continuation)
            break;
        ++last;
    }
    QString text;
    QVector<GridPos> where;             // posição de cada QChar do texto
    int index = -1;
    for (qint64 g = first; g <= last; ++g) {
        QVector<int> cols;
        const QString t = m_emu->lineText(g, &cols);
        for (int i = 0; i < t.size(); ++i) {
            const int col = i < cols.size() ? cols[i] : 0;
            if (g == pos.line && index < 0) {
                LineView v;
                const bool wide = m_emu->lineView(g, v) && col < v.count && v.cells[col].width == 2;
                if (col == pos.col || (wide && col + 1 == pos.col))
                    index = int(text.size());
            }
            text += t.at(i);
            where << GridPos{g, col};
        }
    }
    if (index < 0)
        return hit;

    TextLink found;
    for (const TextLink &u : findUrls(text))
        if (index >= u.start && index < u.start + u.length) {
            found = u;
            break;
        }
    if (!found.valid()) {
        const TextLink p = pathCandidateAt(text, index);
        if (p.valid()) {
            const QString cwd = m_session ? m_session->currentDirectory() : QString();
            const QString abs = resolvePath(p.target, cwd, QDir::homePath());
            if (!abs.isEmpty()) {
                found = p;
                found.target = abs;
            }
        }
    }
    if (!found.valid())
        return hit;
    hit.valid = true;
    hit.target = found.target;
    hit.text = text.mid(found.start, found.length);
    hit.start = where[found.start];
    hit.end = where[found.start + found.length - 1];
    LineView v;
    if (m_emu->lineView(hit.end.line, v) && hit.end.col < v.count && v.cells[hit.end.col].width == 2)
        ++hit.end.col;
    return hit;
}

void TerminalView::updateLinkHover(const QPointF &pos, Qt::KeyboardModifiers mods)
{
    if (!m_openLinks || !m_emu || pos.x() < 0 || !(mods & Qt::ControlModifier)
        || (mods & (Qt::ShiftModifier | Qt::AltModifier))) {
        clearLinkHover();
        return;
    }
    const LinkHit hit = linkAtGrid(posAt(pos, false));
    const bool same = hit.valid == m_hoverLink.valid && hit.start.line == m_hoverLink.start.line
                      && hit.start.col == m_hoverLink.start.col && hit.end.line == m_hoverLink.end.line
                      && hit.end.col == m_hoverLink.end.col && hit.target == m_hoverLink.target;
    if (same)
        return;
    m_hoverLink = hit;
    setCursor(hit.valid ? Qt::PointingHandCursor : Qt::IBeamCursor);
    updateAll();
}

void TerminalView::clearLinkHover()
{
    if (!m_hoverLink.valid)
        return;
    m_hoverLink = LinkHit();
    setCursor(Qt::IBeamCursor);
    updateAll();
}

bool TerminalView::isInHoverLink(qint64 line, int col) const
{
    if (!m_hoverLink.valid)
        return false;
    const auto before = [](qint64 l1, int c1, qint64 l2, int c2) { return l1 < l2 || (l1 == l2 && c1 < c2); };
    return !before(line, col, m_hoverLink.start.line, m_hoverLink.start.col)
           && !before(m_hoverLink.end.line, m_hoverLink.end.col, line, col);
}

QVariantMap TerminalView::linkAt(qreal x, qreal y)
{
    QVariantMap m;
    const LinkHit hit = linkAtGrid(posAt(QPointF(x, y), false));
    if (!hit.valid)
        return m;
    m.insert(QStringLiteral("target"), hit.target);
    m.insert(QStringLiteral("text"), hit.text);
    m.insert(QStringLiteral("fromProgram"), hit.fromProgram);
    return m;
}

// ---------- Arrastar e soltar (do Fine, por exemplo) ----------

static Qt::DropAction safeDropAction(Qt::DropActions possible)
{
    // Nunca aceita "mover": o gerenciador de arquivos apagaria o original depois de soltar
    if (possible & Qt::CopyAction)
        return Qt::CopyAction;
    if (possible & Qt::LinkAction)
        return Qt::LinkAction;
    return Qt::IgnoreAction;
}

void TerminalView::dragEnterEvent(QDragEnterEvent *event)
{
    const QMimeData *md = event->mimeData();
    const Qt::DropAction action = safeDropAction(event->possibleActions());
    if (!m_session || !md || (!md->hasUrls() && !md->hasText()) || action == Qt::IgnoreAction) {
        event->ignore();
        return;
    }
    event->setDropAction(action);
    event->accept();
}

void TerminalView::dragMoveEvent(QDragMoveEvent *event)
{
    const Qt::DropAction action = safeDropAction(event->possibleActions());
    if (!m_session || action == Qt::IgnoreAction) {
        event->ignore();
        return;
    }
    event->setDropAction(action);
    event->accept();
}

void TerminalView::dropEvent(QDropEvent *event)
{
    const QMimeData *md = event->mimeData();
    const Qt::DropAction action = safeDropAction(event->possibleActions());
    if (!m_session || !md || action == Qt::IgnoreAction) {
        event->ignore();
        return;
    }
    if (md->hasUrls()) {
        QStringList urls;
        for (const QUrl &u : md->urls())
            urls << u.toString(QUrl::FullyEncoded);
        dropUrls(urls);
    } else if (md->hasText()) {
        // Texto solto: as mesmas regras de colar (pergunta antes de várias linhas)
        const PasteAnalysis a = analyzePaste(md->text());
        if (m_confirmPaste && a.needsConfirmation())
            emit pasteNeedsConfirmation(a.text, a.lines, a.hadControlChars);
        else
            pasteConfirmed(a.text);
    }
    event->setDropAction(action);
    event->accept();
    forceActiveFocus(Qt::OtherFocusReason);
}

void TerminalView::dropUrls(const QStringList &urls)
{
    int rejected = 0;
    const QString text = dropText(urls, &rejected);
    if (!text.isEmpty())
        pasteConfirmed(text);
    if (rejected > 0)
        emit dropRejected(rejected);
}
