// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Perspicio OS
//
// A grade de células do Vox (desde a 0.1.1) substitui a camada de tela da libvterm. Este teste
// usa a própria camada de tela da libvterm (VTermScreen) como referência: a mesma saída vai
// para as duas, e a tela, o cursor e o histórico precisam ficar iguais, célula por célula.
#include "core/terminalemulator.h"

#include <QRandomGenerator>
#include <QTest>

#include <vterm.h>

#include <clocale>
#include <cwchar>
#include <deque>

using namespace Vox;

namespace {

quint32 enc(const VTermColor &c)
{
    if (VTERM_COLOR_IS_DEFAULT_FG(&c) || VTERM_COLOR_IS_DEFAULT_BG(&c))
        return CellColor::Default;
    if (VTERM_COLOR_IS_INDEXED(&c))
        return CellColor::indexed(c.indexed.idx);
    return CellColor::rgb(c.rgb.red, c.rgb.green, c.rgb.blue);
}

quint16 encAttrs(const VTermScreenCellAttrs &a)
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

struct RefLine {
    std::vector<VTermScreenCell> cells;
};

// Terminal de referência: libvterm com a camada de tela dela
struct Reference {
    VTerm *vt;
    VTermScreen *screen;
    std::deque<RefLine> sb;
    int limit = 1000;

    static int push(int cols, const VTermScreenCell *cells, void *user)
    {
        auto *self = static_cast<Reference *>(user);
        RefLine l;
        l.cells.assign(cells, cells + cols);
        self->sb.push_back(std::move(l));
        while (int(self->sb.size()) > self->limit)
            self->sb.pop_front();
        return 1;
    }
    static int pop(int cols, VTermScreenCell *cells, void *user)
    {
        auto *self = static_cast<Reference *>(user);
        if (self->sb.empty())
            return 0;
        RefLine l = std::move(self->sb.back());
        self->sb.pop_back();
        for (int c = 0; c < cols; ++c) {
            if (c < int(l.cells.size())) {
                cells[c] = l.cells[size_t(c)];
            } else {
                cells[c] = VTermScreenCell{};
                cells[c].width = 1;
                vterm_state_get_default_colors(vterm_obtain_state(self->vt), &cells[c].fg, &cells[c].bg);
            }
        }
        return 1;
    }

    Reference(int rows, int cols)
    {
        vt = vterm_new(rows, cols);
        vterm_set_utf8(vt, 1);
        screen = vterm_obtain_screen(vt);
        static const VTermScreenCallbacks cbs = {nullptr, nullptr, nullptr, nullptr, nullptr, nullptr,
                                                 &Reference::push, &Reference::pop, nullptr};
        vterm_screen_set_callbacks(screen, &cbs, this);
        vterm_screen_enable_altscreen(screen, 1);
        vterm_screen_enable_reflow(screen, true);
        vterm_screen_reset(screen, 1);
    }
    ~Reference() { vterm_free(vt); }
    void feed(const QByteArray &d) { vterm_input_write(vt, d.constData(), size_t(d.size())); vterm_screen_flush_damage(screen); }
};

// Uma célula igual: mesma letra, largura, atributos e cores (a cor de letra só importa com letra)
bool sameCell(const Cell &mine, const VTermScreenCell &ref, bool rightHalfInRef, QString *why)
{
    if (rightHalfInRef) {
        if (mine.width != 0) { *why = QStringLiteral("metade de caractere largo"); return false; }
        return true;
    }
    if (mine.width == 0) { *why = QStringLiteral("continuação a mais"); return false; }
    if (mine.ch != ref.chars[0]) {
        *why = QStringLiteral("letra U+%1 x U+%2").arg(uint(mine.ch), 0, 16).arg(ref.chars[0], 0, 16);
        return false;
    }
    if (mine.bg != enc(ref.bg)) { *why = QStringLiteral("fundo"); return false; }
    const quint16 attrs = mine.attrs & ~(CellAttr::Protected | CellAttr::WrapPad);
    if (attrs != encAttrs(ref.attrs)) { *why = QStringLiteral("atributos %1 x %2").arg(attrs).arg(encAttrs(ref.attrs)); return false; }
    if (mine.ch != 0 && mine.fg != enc(ref.fg)) { *why = QStringLiteral("cor da letra"); return false; }
    return true;
}

// Divergência conhecida e proposital: quando um caractere largo é cortado ao meio (letra escrita
// por cima de uma das metades, apagar ou inserir no meio dele), a libvterm deixa a outra metade
// "órfã". O Vox apaga a metade órfã, como o xterm. As células vizinhas de um caractere largo em
// que as duas implementações discordam sobre a estrutura (largo / metade) não são comparadas.
bool naturallyWide(quint32 c)
{
    return c != 0 && c != quint32(-1) && ::wcwidth(wchar_t(c)) == 2;
}
char refShape(const VTermScreenCell *row, int c, int cols)
{
    if (c < 0 || c >= cols)
        return '.';
    const quint32 ch = row[c].chars[0];
    if (ch == quint32(-1))
        return (c > 0 && naturallyWide(row[c - 1].chars[0])) ? 'R' : 'o';
    if (naturallyWide(ch))
        return (c + 1 < cols && row[c + 1].chars[0] == quint32(-1)) ? 'W' : 'o';
    return '.';
}
char myShape(const Cell *row, int c, int count)
{
    if (c < 0 || c >= count)
        return '.';
    return row[c].width == 2 ? 'W' : row[c].width == 0 ? 'R' : '.';
}
bool skipCell(const VTermScreenCell *ref, int refCols, const Cell *mine, int myCount, int c)
{
    for (int k = c - 1; k <= c + 1; ++k)
        if (refShape(ref, k, refCols) != myShape(mine, k, myCount))
            return true;
    return false;
}

QString compare(const TerminalEmulator &mine, Reference &ref)
{
    int rows, cols;
    vterm_get_size(ref.vt, &rows, &cols);
    if (rows != mine.rows() || cols != mine.columns())
        return QStringLiteral("tamanho");
    VTermPos cur;
    vterm_state_get_cursorpos(vterm_obtain_state(ref.vt), &cur);
    if (cur.row != mine.cursorRow() || cur.col != mine.cursorColumn())
        return QStringLiteral("cursor (%1,%2) x (%3,%4)").arg(mine.cursorRow()).arg(mine.cursorColumn()).arg(cur.row).arg(cur.col);

    const qint64 top = mine.screenTopLine();
    for (int r = 0; r < rows; ++r) {
        LineView lv;
        if (!mine.lineView(top + r, lv))
            return QStringLiteral("linha %1 ausente").arg(r);
        std::vector<VTermScreenCell> rowCells;
        rowCells.resize(size_t(cols));
        for (int c = 0; c < cols; ++c)
            vterm_screen_get_cell(ref.screen, VTermPos{r, c}, &rowCells[size_t(c)]);
        for (int c = 0; c < cols; ++c) {
            const VTermScreenCell &rc = rowCells[size_t(c)];
            if (skipCell(rowCells.data(), cols, lv.cells, lv.count, c))
                continue;
            const bool rightHalf = rc.chars[0] == quint32(-1);
            QString why;
            if (!sameCell(lv.cells[c], rc, rightHalf, &why))
                return QStringLiteral("tela (%1,%2): %3").arg(r).arg(c).arg(why);
        }
    }
    // Histórico: as linhas mais recentes (as duas implementações guardam a mesma quantidade)
    if (mine.scrollbackCount() != int(ref.sb.size()))
        return QStringLiteral("histórico com %1 x %2 linhas").arg(mine.scrollbackCount()).arg(ref.sb.size());
    for (int i = 0; i < mine.scrollbackCount(); ++i) {
        LineView lv;
        mine.lineView(mine.firstLine() + i, lv);
        const RefLine &rl = ref.sb[size_t(i)];
        for (int c = 0; c < int(rl.cells.size()); ++c) {
            const VTermScreenCell &rc = rl.cells[size_t(c)];
            if (skipCell(rl.cells.data(), int(rl.cells.size()), lv.cells, lv.count, c))
                continue;
            const bool rightHalf = rc.chars[0] == quint32(-1);
            if (c >= lv.count) {
                // O Vox não guarda o fim vazio da linha: a referência também tem que estar vazia
                if (rc.chars[0] != 0 || enc(rc.bg) != CellColor::Default || rc.attrs.reverse)
                    return QStringLiteral("histórico %1 col %2: fim cortado com conteúdo").arg(i).arg(c);
                continue;
            }
            QString why;
            if (!sameCell(lv.cells[c], rc, rightHalf, &why))
                return QStringLiteral("histórico %1 col %2: %3").arg(i).arg(c).arg(why);
        }
    }
    return {};
}

// Peças de saída usadas para montar sequências aleatórias (o que programas reais escrevem)
const char *const kTokens[] = {
    "texto ", "abc", "palavra-longa-que-pode-quebrar-a-linha ", "\r\n", "\n", "\r", "\t", "\b",
    "\x1b[31m", "\x1b[42m", "\x1b[0m", "\x1b[1;4m", "\x1b[7m", "\x1b[38;5;202m", "\x1b[48;2;1;2;3m",
    "\x1b[H", "\x1b[5;10H", "\x1b[2J", "\x1b[J", "\x1b[1J", "\x1b[K", "\x1b[1K", "\x1b[2K",
    "\x1b[3@", "\x1b[2P", "\x1b[4X", "\x1b[2L", "\x1b[3M", "\x1b[3;8r", "\x1b[r", "\x1bM", "\x1b" "D",
    "\x1b" "E", "\x1b[2S", "\x1b[2T", "\x1b" "7", "\x1b" "8", "\x1b[?1049h", "\x1b[?1049l",
    "\x1b[?1047h", "\x1b[?1047l", "\x1b[10C", "\x1b[3A", "\x1b[2B", "\x1b[5D", "\x1b[20G",
    "\xe6\x97\xa5\xe6\x9c\xac", "\xc3\xa7\xc3\xa3o", "e\xcc\x81", "\xf0\x9f\x98\x80", "\xe2\x94\x80\xe2\x94\x82",
    "\x1b[1\"q", "\x1b[?2J", "\x1b[0\"q", "\x1b[?7l", "\x1b[?7h", "\x1b[?6h", "\x1b[?6l", "\x1b[4h", "\x1b[4l",
    "\x1b[3g", "\x1bH", "\x1b[2Z", "\x1b[3I",
};

}   // namespace

class TestScreenOracle : public QObject
{
    Q_OBJECT

public:
    TestScreenOracle() { std::setlocale(LC_CTYPE, "C.UTF-8"); }

    void run(const QByteArray &data, int rows, int cols, int chunk, const char *what)
    {
        TerminalEmulator mine(rows, cols);
        mine.setScrollbackLimit(1000);
        Reference ref(rows, cols);
        for (qsizetype off = 0; off < data.size(); off += chunk) {
            const QByteArray part = data.mid(off, chunk);
            mine.feed(part);
            ref.feed(part);
            const QString diff = compare(mine, ref);
            if (!diff.isEmpty() && qEnvironmentVariableIsSet("ORACLE_DEBUG")) {
                // Reproduz byte a byte até a primeira diferença e mostra a última sequência
                TerminalEmulator m2(rows, cols);
                m2.setScrollbackLimit(1000);
                Reference r2(rows, cols);
                const QByteArray all = data.left(off + chunk);
                auto dumpRow = [&](const char *tag) {
                    LineView lv;
                    m2.lineView(m2.screenTopLine() + m2.cursorRow(), lv);
                    for (int c = 0; c < 4; ++c) {
                        VTermScreenCell rc;
                        vterm_screen_get_cell(r2.screen, VTermPos{m2.cursorRow(), c}, &rc);
                        qWarning() << tag << "col" << c << "vox ch" << Qt::hex << uint(lv.cells[c].ch) << "w" << lv.cells[c].width << "bg" << lv.cells[c].bg
                                   << "| ref ch" << rc.chars[0] << "w" << int(rc.width) << "bg" << enc(rc.bg);
                    }
                };
                for (qsizetype i = 0; i < all.size(); ++i) {
                    if (qEnvironmentVariableIntValue("ORACLE_AT") == i + 1) dumpRow("antes");
                    m2.feed(all.mid(i, 1));
                    r2.feed(all.mid(i, 1));
                    const QString d2 = compare(m2, r2);
                    if (!d2.isEmpty()) {
                        qWarning() << "primeira diferença no byte" << i << d2 << "contexto:" << all.mid(qMax<qsizetype>(0, i - 40), 41);
                        LineView lv;
                        m2.lineView(m2.screenTopLine() + m2.cursorRow(), lv);
                        for (int c = 0; c < 4; ++c) {
                            VTermScreenCell rc;
                            vterm_screen_get_cell(r2.screen, VTermPos{m2.cursorRow(), c}, &rc);
                            qWarning() << "col" << c << "vox ch" << Qt::hex << uint(lv.cells[c].ch) << "w" << lv.cells[c].width << "bg" << lv.cells[c].bg
                                       << "| ref ch" << rc.chars[0] << "w" << int(rc.width) << "bg" << enc(rc.bg);
                        }
                        break;
                    }
                }
            }
            QVERIFY2(diff.isEmpty(), qPrintable(QStringLiteral("%1, byte %2: %3").arg(QLatin1String(what)).arg(off).arg(diff)));
        }
    }

private slots:
    void scrollingOutput()
    {
        QByteArray d;
        for (int i = 0; i < 3000; ++i)
            d += "linha " + QByteArray::number(i) + (i % 7 == 0 ? " \x1b[44mcom fundo\x1b[0m" : "") + "\r\n";
        run(d, 10, 40, 997, "rolagem");
    }

    void wrappingAndWideCharacters()
    {
        QByteArray d;
        for (int i = 0; i < 200; ++i)
            d += QStringLiteral("日本語のテキスト%1 ação ").arg(i).toUtf8();
        run(d, 8, 23, 61, "quebra e largos");
    }

    void scrollRegionsAndEditing()
    {
        QByteArray d = "\x1b[3;7r";
        for (int i = 0; i < 200; ++i) {
            d += "\x1b[7;1H" + QByteArray::number(i) + " regiao\r\n";
            if (i % 5 == 0) d += "\x1b[3;1H\x1bM";        // rola para baixo
            if (i % 9 == 0) d += "\x1b[4;5H\x1b[2@\x1b[3P\x1b[1L\x1b[1M";
        }
        d += "\x1b[r";
        run(d, 10, 30, 53, "regiões");
    }

    void alternateScreen()
    {
        QByteArray d = "um\r\ndois\r\n";
        for (int i = 0; i < 20; ++i) {
            d += "\x1b[?1049h\x1b[H\x1b[2J";
            for (int r = 1; r <= 8; ++r)
                d += "\x1b[" + QByteArray::number(r) + ";1H\x1b[32mtela " + QByteArray::number(i) + "\x1b[K";
            d += "\x1b[?1049l saida " + QByteArray::number(i) + "\r\n";
        }
        run(d, 8, 30, 37, "tela alternativa");
    }

    void selectiveEraseAndColoredErase()
    {
        QByteArray d = "\x1b[44m\x1b[2J\x1b[H\x1b[1\"qprotegido\x1b[0\"q livre\x1b[?2K\r\n\x1b[42m\x1b[K\x1b[0m fim\r\n";
        for (int i = 0; i < 30; ++i)
            d += "\x1b[45mlinha colorida " + QByteArray::number(i) + "\x1b[K\x1b[0m\r\n";
        run(d, 6, 25, 41, "apagar");
    }

    void randomSequences_data()
    {
        QTest::addColumn<int>("seed");
        for (int s = 1; s <= 12; ++s)
            QTest::newRow(qPrintable(QStringLiteral("semente %1").arg(s))) << s;
    }
    void randomSequences()
    {
        QFETCH(int, seed);
        QRandomGenerator rng{quint32(seed)};
        QByteArray d;
        const int n = int(sizeof kTokens / sizeof kTokens[0]);
        for (int i = 0; i < 4000; ++i)
            d += kTokens[rng.bounded(n)];
        const int rows = 4 + int(rng.bounded(12));
        const int cols = 10 + int(rng.bounded(60));
        run(d, rows, cols, 1 + int(rng.bounded(300)), "aleatorio");
    }

    // Redimensionar não pode perder nem trocar texto. (Aqui a libvterm não serve de referência:
    // quando a primeira linha da tela é continuação de uma linha que já foi para o histórico, ela
    // descarta o fim dessa linha; o Vox preserva.) Junta histórico + tela respeitando as quebras
    // automáticas e confere com as linhas originais, a cada tamanho.
    void resizeKeepsAllText()
    {
        TerminalEmulator mine(10, 30);
        mine.setScrollbackLimit(100000);
        QStringList expected;
        QByteArray d;
        for (int i = 0; i < 60; ++i) {
            const QString l = QStringLiteral("linha numero %1 com texto comprido para quebrar a linha").arg(i);
            expected << l;
            d += l.toUtf8() + "\r\n";
        }
        mine.feed(d);
        auto logicalLines = [&] {
            QStringList out;
            for (qint64 g = mine.firstLine(); g < mine.lineCount(); ++g) {
                LineView lv;
                mine.lineView(g, lv);
                QString t = mine.lineText(g);
                if (lv.continuation && !out.isEmpty())
                    out.last() += t;
                else
                    out << t;
            }
            for (QString &l : out)
                l = l.trimmed();
            while (!out.isEmpty() && out.last().isEmpty())
                out.removeLast();
            return out;
        };
        {
            const QStringList got = logicalLines();
            if (got != expected)
                for (int i = 0; i < got.size(); ++i)
                    if (i >= expected.size() || got[i] != expected[i]) {
                        qWarning() << "linha" << i << got[i] << "esperado" << expected.value(i);
                        break;
                    }
        }
        QCOMPARE(logicalLines(), expected);
        const int sizes[][2] = {{10, 50}, {12, 20}, {6, 80}, {20, 33}, {10, 30}, {3, 15}, {25, 100}, {10, 30}};
        for (const auto &sz : sizes) {
            mine.resize(sz[0], sz[1]);
            QCOMPARE(mine.rows(), sz[0]);
            QCOMPARE(mine.columns(), sz[1]);
            const QStringList got = logicalLines();
            if (got != expected)
                for (int i = 0; i < got.size(); ++i)
                    if (i >= expected.size() || got[i] != expected[i]) {
                        qWarning() << sz[0] << sz[1] << "linha" << i << got[i] << "esperado" << expected.value(i);
                        for (qint64 g = mine.lineCount() - mine.rows() - 4; g < mine.lineCount(); ++g) {
                            LineView lv;
                            mine.lineView(g, lv);
                            qWarning() << g << (g >= mine.screenTopLine() ? "tela" : "hist") << lv.continuation << lv.count << mine.lineText(g);
                        }
                        break;
                    }
            QCOMPARE(got, expected);
        }
    }

    // Como no aplicativo: tela alta com poucas linhas, o prompt embaixo do texto e muitas linhas
    // vazias abaixo do cursor
    void resizeWithPromptAndBlankRows()
    {
        TerminalEmulator t(33, 150);
        t.setScrollbackLimit(10000);
        QStringList expected;
        QByteArray d = "ana@vm:~$ clear\r\n\x1b[H\x1b[2J\x1b[3J";
        for (int i = 1; i <= 12; ++i) {
            const QString l = QStringLiteral("linha %1 com um texto bem comprido para testar a quebra automatica 日本語日本語 quando a janela fica estreita").arg(i);
            expected << l;
            d += l.toUtf8() + "\r\n";
        }
        d += "ana@vm:~$ ";
        expected << QStringLiteral("ana@vm:~$");
        t.feed(d);
        auto logical = [&] {
            QStringList out;
            for (qint64 g = t.firstLine(); g < t.lineCount(); ++g) {
                LineView lv;
                t.lineView(g, lv);
                const QString x = t.lineText(g);
                if (lv.continuation && !out.isEmpty())
                    out.last() += x;
                else
                    out << x;
            }
            for (QString &l : out)
                while (l.endsWith(QLatin1Char(' ')))
                    l.chop(1);
            while (!out.isEmpty() && out.last().isEmpty())
                out.removeLast();
            return out;
        };
        QCOMPARE(logical(), expected);
        const int sizes[][2] = {{33, 60}, {33, 150}, {33, 40}, {20, 100}, {33, 150}, {10, 30}, {40, 200}};
        for (const auto &sz : sizes) {
            t.resize(sz[0], sz[1]);
            const QStringList got = logical();
            if (got != expected)
                for (qint64 g = t.firstLine(); g < t.lineCount(); ++g) {
                    LineView lv;
                    t.lineView(g, lv);
                    qWarning() << sz[0] << sz[1] << g << (g >= t.screenTopLine() ? "tela" : "hist") << lv.continuation << t.lineText(g);
                }
            QCOMPARE(got, expected);
            QCOMPARE(t.cursorColumn(), 10 % sz[1]);
        }
    }

    // Caractere largo que não cabe na última coluna: a sobra fica marcada e não vira texto
    void wrapPadIsMarked()
    {
        TerminalEmulator t(4, 10);
        t.feed(QByteArray("aaaaaaaaa") + QStringLiteral("日").toUtf8() + "b\r\n");
        LineView lv;
        QVERIFY(t.lineView(t.screenTopLine(), lv));
        QVERIFY(lv.cells[9].attrs & CellAttr::WrapPad);
        QVERIFY(t.lineView(t.screenTopLine() + 1, lv));
        QVERIFY(lv.continuation);
        QCOMPARE(t.text(t.screenTopLine(), 0, t.screenTopLine() + 1, 9).trimmed(), QStringLiteral("aaaaaaaaa日b"));
    }

    // Texto variado (espaços na borda da quebra, caracteres largos, linhas vazias) e uma sequência
    // aleatória de tamanhos: o texto de cada linha lógica tem que sobreviver a todos eles
    void resizeRandomKeepsText_data()
    {
        QTest::addColumn<int>("seed");
        for (int i = 1; i <= 30; ++i)
            QTest::addRow("semente %d", i) << i;
    }
    void resizeRandomKeepsText()
    {
        QFETCH(int, seed);
        QRandomGenerator rng{quint32(seed)};
        TerminalEmulator mine(8, 24);
        mine.setScrollbackLimit(100000);
        const QStringList words = {QStringLiteral("a"), QStringLiteral("palavra"), QStringLiteral("日本語"),
                                   QStringLiteral("x  y"), QStringLiteral("        "), QStringLiteral("çãõ"),
                                   QStringLiteral("0123456789")};
        QStringList expected;
        QByteArray d;
        for (int i = 0; i < 80; ++i) {
            QString l;
            const int n = rng.bounded(0, 12);
            for (int w = 0; w < n; ++w)
                l += words.at(rng.bounded(words.size())) + QLatin1Char(' ');
            l = QStringLiteral("%1:").arg(i) + l;
            while (l.endsWith(QLatin1Char(' ')))
                l.chop(1);
            expected << l;
            d += l.toUtf8() + "\r\n";
        }
        mine.feed(d);
        auto logicalLines = [&] {
            QStringList out;
            for (qint64 g = mine.firstLine(); g < mine.lineCount(); ++g) {
                LineView lv;
                mine.lineView(g, lv);
                // Junta os pedaços sem tirar os espaços do meio
                QString t;
                for (int c = 0; c < lv.count; ++c) {
                    if (lv.cells[c].width == 0 || (lv.cells[c].attrs & CellAttr::WrapPad))
                        continue;
                    t += lv.cells[c].ch ? QString::fromUcs4(reinterpret_cast<const char32_t *>(&lv.cells[c].ch), 1)
                                        : QStringLiteral(" ");
                }
                if (lv.continuation && !out.isEmpty())
                    out.last() += t;
                else
                    out << t;
            }
            for (QString &l : out)
                while (l.endsWith(QLatin1Char(' ')))
                    l.chop(1);
            while (!out.isEmpty() && out.last().isEmpty())
                out.removeLast();
            return out;
        };
        {
            const QStringList got = logicalLines();
            for (int i = 0; i < got.size(); ++i)
                if (i >= expected.size() || got[i] != expected[i]) {
                    qWarning() << "inicio linha" << i << got[i] << "esperado" << expected.value(i);
                    break;
                }
        }
        QCOMPARE(logicalLines(), expected);
        for (int step = 0; step < 25; ++step) {
            const int r = rng.bounded(2, 30);
            const int c = rng.bounded(4, 120);
            mine.resize(r, c);
            QVERIFY(mine.cursorRow() >= 0 && mine.cursorRow() < r);
            QVERIFY(mine.cursorColumn() >= 0 && mine.cursorColumn() < c);
            const QStringList got = logicalLines();
            if (got != expected)
                for (int i = 0; i < got.size(); ++i)
                    if (i >= expected.size() || got[i] != expected[i]) {
                        qWarning() << "passo" << step << r << c << "linha" << i << got[i] << "esperado" << expected.value(i);
                        break;
                    }
            QCOMPARE(got, expected);
        }
    }
};

QTEST_GUILESS_MAIN(TestScreenOracle)
#include "tst_screen_oracle.moc"
