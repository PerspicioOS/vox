// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Perspicio OS
// Teclado -> bytes enviados ao programa, e análise do texto antes de colar.
#include "core/terminalemulator.h"
#include "ui/inputmapping.h"

#include <QSignalSpy>
#include <QTest>

using namespace Vox;

class TestInput : public QObject
{
    Q_OBJECT

    // O que o terminal manda ao programa para uma tecla
    static QByteArray bytesFor(int key, Qt::KeyboardModifiers mods, const QString &text,
                               const QByteArray &setup = {})
    {
        TerminalEmulator e(24, 80);
        if (!setup.isEmpty())
            e.feed(setup);
        QSignalSpy out(&e, &TerminalEmulator::outputReady);
        const KeyInput in = mapKey(key, mods, text);
        if (in.type == KeyInput::Key)
            e.sendKey(in.key, in.modifiers);
        else if (in.type == KeyInput::Chars)
            for (char32_t c : in.chars)
                e.sendChar(c, in.modifiers);
        QByteArray all;
        for (const auto &args : out)
            all += args.at(0).toByteArray();
        return all;
    }

private slots:
    void shellControlKeysPassThrough_data()
    {
        QTest::addColumn<int>("key");
        QTest::addColumn<QByteArray>("expected");
        QTest::newRow("Ctrl+C") << int(Qt::Key_C) << QByteArray("\x03");
        QTest::newRow("Ctrl+D") << int(Qt::Key_D) << QByteArray("\x04");
        QTest::newRow("Ctrl+Z") << int(Qt::Key_Z) << QByteArray("\x1a");
        QTest::newRow("Ctrl+L") << int(Qt::Key_L) << QByteArray("\x0c");
        QTest::newRow("Ctrl+R") << int(Qt::Key_R) << QByteArray("\x12");
        QTest::newRow("Ctrl+W") << int(Qt::Key_W) << QByteArray("\x17");
        QTest::newRow("Ctrl+Q") << int(Qt::Key_Q) << QByteArray("\x11");
    }
    void shellControlKeysPassThrough()
    {
        QFETCH(int, key);
        QFETCH(QByteArray, expected);
        // O texto do evento Qt para Ctrl+letra já é o código de controle
        QCOMPARE(bytesFor(key, Qt::ControlModifier, QString(QChar(expected.at(0)))), expected);
    }

    void printableAndUnicode()
    {
        QCOMPARE(bytesFor(Qt::Key_A, Qt::NoModifier, QStringLiteral("a")), QByteArray("a"));
        QCOMPARE(bytesFor(Qt::Key_A, Qt::ShiftModifier, QStringLiteral("A")), QByteArray("A"));
        QCOMPARE(bytesFor(Qt::Key_Ccedilla, Qt::NoModifier, QStringLiteral("ç")), QStringLiteral("ç").toUtf8());
        // Tecla morta já composta pelo sistema (´ + a = á)
        QCOMPARE(bytesFor(Qt::Key_Aacute, Qt::NoModifier, QStringLiteral("á")), QStringLiteral("á").toUtf8());
    }

    void altSendsEscapePrefix()
    {
        QCOMPARE(bytesFor(Qt::Key_B, Qt::AltModifier, QStringLiteral("b")), QByteArray("\x1b" "b"));
    }

    void specialKeys()
    {
        QCOMPARE(bytesFor(Qt::Key_Return, Qt::NoModifier, QStringLiteral("\r")), QByteArray("\r"));
        QCOMPARE(bytesFor(Qt::Key_Backspace, Qt::NoModifier, QStringLiteral("\b")), QByteArray("\x7f"));
        QCOMPARE(bytesFor(Qt::Key_Tab, Qt::NoModifier, QStringLiteral("\t")), QByteArray("\t"));
        QCOMPARE(bytesFor(Qt::Key_Backtab, Qt::ShiftModifier, QString()), QByteArray("\x1b[Z"));
        QCOMPARE(bytesFor(Qt::Key_Escape, Qt::NoModifier, QStringLiteral("\x1b")), QByteArray("\x1b"));
        QCOMPARE(bytesFor(Qt::Key_Up, Qt::NoModifier, QString()), QByteArray("\x1b[A"));
        QCOMPARE(bytesFor(Qt::Key_Left, Qt::ControlModifier, QString()), QByteArray("\x1b[1;5D"));
        QCOMPARE(bytesFor(Qt::Key_Delete, Qt::NoModifier, QString()), QByteArray("\x1b[3~"));
        QCOMPARE(bytesFor(Qt::Key_F1, Qt::NoModifier, QString()), QByteArray("\x1bOP"));
        QCOMPARE(bytesFor(Qt::Key_F5, Qt::NoModifier, QString()), QByteArray("\x1b[15~"));
        QCOMPARE(bytesFor(Qt::Key_PageUp, Qt::NoModifier, QString()), QByteArray("\x1b[5~"));
    }

    void applicationCursorKeys()
    {
        // vim/less ligam o modo de cursor da aplicação: setas viram ESC O A
        QCOMPARE(bytesFor(Qt::Key_Up, Qt::NoModifier, QString(), "\x1b[?1h"), QByteArray("\x1bOA"));
    }

    void modifiersAloneSendNothing()
    {
        QCOMPARE(bytesFor(Qt::Key_Shift, Qt::ShiftModifier, QString()), QByteArray());
        QCOMPARE(bytesFor(Qt::Key_Control, Qt::ControlModifier, QString()), QByteArray());
    }

    void bracketedPaste()
    {
        TerminalEmulator e(24, 80);
        QSignalSpy out(&e, &TerminalEmulator::outputReady);
        e.sendPaste(QStringLiteral("ls\r"));
        QCOMPARE(out.takeFirst().at(0).toByteArray(), QByteArray("ls\r"));
        e.feed("\x1b[?2004h");                        // o shell pediu colagem protegida
        e.sendPaste(QStringLiteral("ls\r"));
        QCOMPARE(out.takeFirst().at(0).toByteArray(), QByteArray("\x1b[200~ls\r\x1b[201~"));
    }

    void pasteAnalysis()
    {
        PasteAnalysis a = analyzePaste(QStringLiteral("ls -la"));
        QVERIFY(!a.needsConfirmation());
        QCOMPARE(a.text, QStringLiteral("ls -la"));

        a = analyzePaste(QStringLiteral("echo 1\necho 2\r\necho 3"));
        QVERIFY(a.multiline);
        QCOMPARE(a.lines, 3);
        QCOMPARE(a.text, QStringLiteral("echo 1\recho 2\recho 3"));

        a = analyzePaste(QStringLiteral("rm -rf ~\n"));          // uma linha que já executaria
        QVERIFY(a.needsConfirmation());
        QCOMPARE(a.lines, 1);

        // ESC escondido tentando sair do modo de colagem protegida
        a = analyzePaste(QStringLiteral("inofensivo\x1b[201~rm -rf ~"));
        QVERIFY(a.hadControlChars);
        QVERIFY(!a.text.contains(QChar(0x1b)));
        QCOMPARE(a.text, QStringLiteral("inofensivo[201~rm -rf ~"));

        a = analyzePaste(QStringLiteral("tab\tfica"));
        QVERIFY(!a.needsConfirmation());
        QCOMPARE(a.text, QStringLiteral("tab\tfica"));
    }

    void wordCharacters()
    {
        QVERIFY(isWordCharacter(U'a'));
        QVERIFY(isWordCharacter(U'ç'));
        QVERIFY(isWordCharacter(U'/'));
        QVERIFY(isWordCharacter(U'.'));
        QVERIFY(!isWordCharacter(U' '));
        QVERIFY(!isWordCharacter(U'"'));
    }
};

QTEST_GUILESS_MAIN(TestInput)
#include "tst_input.moc"
