// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Perspicio OS
// Interpretação das sequências ANSI/VT, cores, Unicode, histórico, título, OSC 7/52 e pesquisa.
#include "core/colorscheme.h"
#include "core/terminalemulator.h"

#include <QSignalSpy>
#include <QTest>

using namespace Vox;

class TestEmulator : public QObject
{
    Q_OBJECT

private:
    static Cell cellAt(const TerminalEmulator &e, qint64 line, int col)
    {
        Line l;
        if (!e.line(line, l) || col >= l.cells.size())
            return {};
        return l.cells[col];
    }
    static QString screenLine(const TerminalEmulator &e, int row)
    {
        return e.lineText(e.screenTopLine() + row).trimmed();
    }

private slots:
    void plainTextAndUtf8()
    {
        TerminalEmulator e(5, 40);
        e.feed("Olá, ação ç\r\n");
        QCOMPARE(screenLine(e, 0), QStringLiteral("Olá, ação ç"));
        QCOMPARE(e.cursorRow(), 1);
        QCOMPARE(e.cursorColumn(), 0);
    }

    void utf8SplitAcrossChunks()
    {
        TerminalEmulator e(5, 40);
        const QByteArray s = QStringLiteral("ção").toUtf8();
        e.feed(s.left(1));                  // metade de um caractere de 2 bytes
        e.feed(s.mid(1));
        QCOMPARE(screenLine(e, 0), QStringLiteral("ção"));
    }

    void colors16_256_trueColor()
    {
        TerminalEmulator e(5, 40);
        e.feed("\x1b[31mA\x1b[0m\x1b[38;5;202mB\x1b[48;2;10;20;30mC\x1b[0mD");
        QCOMPARE(cellAt(e, 0, 0).fg, CellColor::indexed(1));
        QCOMPARE(cellAt(e, 0, 1).fg, CellColor::indexed(202));
        QCOMPARE(cellAt(e, 0, 2).bg, CellColor::rgb(10, 20, 30));
        QCOMPARE(cellAt(e, 0, 3).fg, CellColor::Default);
        QCOMPARE(cellAt(e, 0, 3).bg, CellColor::Default);

        // Resolução das cores
        const Palette p = ColorSchemes::palette(QStringLiteral("perspicio"), true);
        QCOMPARE(p.resolve(CellColor::rgb(10, 20, 30), true), QColor(10, 20, 30));
        QCOMPARE(p.resolve(CellColor::indexed(196), true), QColor(255, 0, 0));      // cubo 6x6x6
        QCOMPARE(p.resolve(CellColor::indexed(232), true), QColor(8, 8, 8));        // cinzas
        QCOMPARE(p.resolve(CellColor::indexed(1), true), p.ansi[1]);
    }

    void attributes()
    {
        TerminalEmulator e(5, 40);
        e.feed("\x1b[1;3;4;7;9mX\x1b[0m");
        const quint16 a = cellAt(e, 0, 0).attrs;
        QVERIFY(a & CellAttr::Bold);
        QVERIFY(a & CellAttr::Italic);
        QVERIFY(a & CellAttr::Underline);
        QVERIFY(a & CellAttr::Reverse);
        QVERIFY(a & CellAttr::Strike);
    }

    void wideAndCombiningCharacters()
    {
        TerminalEmulator e(5, 40);
        e.feed(QStringLiteral("日本x").toUtf8());
        QCOMPARE(cellAt(e, 0, 0).width, quint8(2));
        QCOMPARE(cellAt(e, 0, 1).width, quint8(0));      // continuação
        QCOMPARE(cellAt(e, 0, 4).ch, U'x');
        QCOMPARE(e.cursorColumn(), 5);

        TerminalEmulator c(5, 40);
        c.feed(QString(QStringLiteral("e") + QChar(0x0301)).toUtf8());   // e + acento combinado
        QCOMPARE(c.cursorColumn(), 1);
        QCOMPARE(c.lineText(c.screenTopLine()).left(2), QString(QStringLiteral("e") + QChar(0x0301)));
    }

    void scrollbackAndGlobalLines()
    {
        TerminalEmulator e(3, 20);
        e.setScrollbackLimit(5);
        QSignalSpy pushed(&e, &TerminalEmulator::scrolledIntoHistory);
        for (int i = 1; i <= 10; ++i)
            e.feed(QByteArray::number(i) + "\r\n");
        QCOMPARE(e.scrollbackCount(), 5);
        QCOMPARE(e.firstLine(), qint64(3));            // 8 linhas saíram da tela, 3 descartadas
        QCOMPARE(e.lineText(e.firstLine()).trimmed(), QStringLiteral("4"));
        QCOMPARE(e.lineText(e.screenTopLine()).trimmed(), QStringLiteral("9"));
        QVERIFY(pushed.count() > 0);

        e.clearScrollback();
        QCOMPARE(e.scrollbackCount(), 0);
        QCOMPARE(e.lineText(e.screenTopLine()).trimmed(), QStringLiteral("9"));
    }

    void scrollbackDisabled()
    {
        TerminalEmulator e(3, 20);
        e.setScrollbackLimit(0);
        for (int i = 1; i <= 10; ++i)
            e.feed(QByteArray::number(i) + "\r\n");
        QCOMPARE(e.scrollbackCount(), 0);
    }

    void alternateScreenKeepsHistory()
    {
        TerminalEmulator e(3, 20);
        e.feed("um\r\ndois\r\n");
        e.feed("\x1b[?1049h");                         // entra (vim, less, htop)
        QVERIFY(e.altScreen());
        e.feed("\x1b[2J\x1b[Hcheio");
        QCOMPARE(screenLine(e, 0), QStringLiteral("cheio"));
        e.feed("\x1b[?1049l");                         // sai
        QVERIFY(!e.altScreen());
        QCOMPARE(screenLine(e, 0), QStringLiteral("um"));
        QCOMPARE(screenLine(e, 1), QStringLiteral("dois"));
    }

    void cursorShapeRequestedAndRestored()
    {
        TerminalEmulator e(3, 20);
        QCOMPARE(e.cursorShape(), 0);                  // preferência do usuário
        QCOMPARE(e.cursorBlinkOverride(), -1);
        e.feed("\x1b[?1049h\x1b[6 q");                 // barra fixa
        QCOMPARE(e.cursorShape(), 3);
        QCOMPARE(e.cursorBlinkOverride(), 0);
        e.feed("\x1b[?1049l");
        QCOMPARE(e.cursorShape(), 0);
        QCOMPARE(e.cursorBlinkOverride(), -1);
    }

    void titleWithoutControlCharacters()
    {
        TerminalEmulator e(3, 20);
        QSignalSpy spy(&e, &TerminalEmulator::titleChanged);
        e.feed("\x1b]0;ana@pc: ~/Projetos\x07");
        QCOMPARE(e.title(), QStringLiteral("ana@pc: ~/Projetos"));
        e.feed("\x1b]2;abc\x1b\\");                    // terminado com ST
        QCOMPARE(e.title(), QStringLiteral("abc"));
        QCOMPARE(spy.count(), 2);
    }

    void osc7ReportsDirectory()
    {
        TerminalEmulator e(3, 20);
        e.feed("\x1b]7;file://pc/home/ana/Pasta%20com%20espa%C3%A7o\x07");
        QCOMPARE(e.reportedDirectory(), QStringLiteral("/home/ana/Pasta com espaço"));
    }

    void osc52WriteNeedsPermissionAndReadIsDenied()
    {
        TerminalEmulator e(3, 20);
        QSignalSpy request(&e, &TerminalEmulator::clipboardWriteRequested);
        QSignalSpy output(&e, &TerminalEmulator::outputReady);
        e.feed("\x1b]52;c;" + QByteArray("segredo").toBase64() + "\x07");
        QCOMPARE(request.count(), 1);
        QCOMPARE(request.at(0).at(0).toString(), QStringLiteral("segredo"));
        // Consulta (ler a área de transferência): nenhuma resposta é enviada ao programa
        e.feed("\x1b]52;c;?\x07");
        QCOMPARE(output.count(), 0);
    }

    void answersDeviceAttributes()
    {
        TerminalEmulator e(3, 20);
        QSignalSpy output(&e, &TerminalEmulator::outputReady);
        e.feed("\x1b[c");                              // programas perguntam "que terminal é você?"
        QCOMPARE(output.count(), 1);
        QVERIFY(output.at(0).at(0).toByteArray().startsWith("\x1b[?"));
        e.feed("\x1b[6n");                             // posição do cursor
        QCOMPARE(output.at(1).at(0).toByteArray(), QByteArray("\x1b[1;1R"));
    }

    void resizeKeepsContentAndReflows()
    {
        TerminalEmulator e(4, 10);
        e.feed("0123456789ABCDE");                     // quebra automática
        e.resize(4, 20);
        QCOMPARE(screenLine(e, 0), QStringLiteral("0123456789ABCDE"));
        QCOMPARE(e.columns(), 20);
    }

    void textSelectionJoinsWrappedLines()
    {
        TerminalEmulator e(4, 10);
        e.feed("0123456789ABC\r\nfim   ");
        const qint64 top = e.screenTopLine();
        QCOMPARE(e.text(top, 0, top + 2, 9), QStringLiteral("0123456789ABC\nfim"));
    }

    void search()
    {
        TerminalEmulator e(3, 30);
        e.setScrollbackLimit(100);
        for (int i = 0; i < 10; ++i)
            e.feed("linha " + QByteArray::number(i) + (i == 4 ? " Ação aqui" : "") + "\r\n");
        // Para trás a partir do fim, sem diferenciar maiúsculas
        SearchMatch m = e.find(QStringLiteral("ação"), e.lineCount() - 1, e.columns(), true);
        QVERIFY(m.valid());
        QCOMPARE(e.lineText(m.line).mid(m.column, 4), QStringLiteral("Ação"));
        QCOMPARE(m.length, 4);
        // Não existe
        QVERIFY(!e.find(QStringLiteral("zzz"), e.lineCount() - 1, 0, true).valid());
        // Para a frente
        m = e.find(QStringLiteral("linha 7"), e.firstLine(), -1, false);
        QVERIFY(m.valid());
        QCOMPARE(m.column, 0);
    }

    void clearScreenDoesNotTalkToProgram()
    {
        TerminalEmulator e(3, 20);
        QSignalSpy output(&e, &TerminalEmulator::outputReady);
        e.feed("abc");
        e.clearScreen();
        QCOMPARE(screenLine(e, 0), QString());
        QCOMPARE(output.count(), 0);
    }

    void largeOutputPerformance()
    {
        // 20 000 linhas com histórico de 10 000: precisa terminar rápido e manter o limite
        TerminalEmulator e(40, 120);
        e.setScrollbackLimit(10000);
        QByteArray data;
        for (int i = 0; i < 20000; ++i)
            data += "Linha de teste número " + QByteArray::number(i) + " \x1b[32mverde\x1b[0m\r\n";
        QElapsedTimer t;
        t.start();
        for (qsizetype off = 0; off < data.size(); off += 65536)
            e.feed(data.mid(off, 65536));
        qInfo() << "20000 linhas em" << t.elapsed() << "ms";
        QCOMPARE(e.scrollbackCount(), 10000);
        QVERIFY(t.elapsed() < 5000);
    }
};

QTEST_GUILESS_MAIN(TestEmulator)
#include "tst_emulator.moc"
