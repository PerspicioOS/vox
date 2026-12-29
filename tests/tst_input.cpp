// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Perspicio OS
// Teclado -> bytes enviados ao programa, e análise do texto antes de colar.
#include "core/terminalemulator.h"
#include "ui/inputmapping.h"

#include <QFileInfo>
#include <QProcess>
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

    // ---------- Ctrl+C / Ctrl+V como no Windows (0.1.3) ----------
    void windowsClipboardKeys_data()
    {
        QTest::addColumn<int>("key");
        QTest::addColumn<int>("mods");
        QTest::addColumn<bool>("enabled");
        QTest::addColumn<bool>("selection");
        QTest::addColumn<bool>("altScreen");
        QTest::addColumn<int>("expected");     // 0 nada (vai ao programa), 1 copiar, 2 colar
        const int ctrl = int(Qt::ControlModifier);
        const int ctrlShift = int(Qt::ControlModifier | Qt::ShiftModifier);
        QTest::newRow("Ctrl+C com seleção copia") << int(Qt::Key_C) << ctrl << true << true << false << 1;
        QTest::newRow("Ctrl+C sem seleção interrompe") << int(Qt::Key_C) << ctrl << true << false << false << 0;
        QTest::newRow("Ctrl+C com seleção no vim copia") << int(Qt::Key_C) << ctrl << true << true << true << 1;
        QTest::newRow("Ctrl+V cola no shell") << int(Qt::Key_V) << ctrl << true << false << false << 2;
        QTest::newRow("Ctrl+V com seleção também cola") << int(Qt::Key_V) << ctrl << true << true << false << 2;
        QTest::newRow("Ctrl+V no vim/nano é do programa") << int(Qt::Key_V) << ctrl << true << false << true << 0;
        QTest::newRow("desligado: Ctrl+C sempre interrompe") << int(Qt::Key_C) << ctrl << false << true << false << 0;
        QTest::newRow("desligado: Ctrl+V é do programa") << int(Qt::Key_V) << ctrl << false << false << false << 0;
        QTest::newRow("Ctrl+Shift+C fica com o atalho do Vox") << int(Qt::Key_C) << ctrlShift << true << true << false << 0;
        QTest::newRow("Ctrl+Alt+C é do programa") << int(Qt::Key_C) << int(Qt::ControlModifier | Qt::AltModifier) << true << true << false << 0;
        QTest::newRow("Ctrl+D nunca") << int(Qt::Key_D) << ctrl << true << true << false << 0;
        QTest::newRow("C sem Ctrl") << int(Qt::Key_C) << 0 << true << true << false << 0;
    }
    void windowsClipboardKeys()
    {
        QFETCH(int, key);
        QFETCH(int, mods);
        QFETCH(bool, enabled);
        QFETCH(bool, selection);
        QFETCH(bool, altScreen);
        QFETCH(int, expected);
        const ClipboardKey r = windowsClipboardKey(key, Qt::KeyboardModifiers(mods), enabled, selection, altScreen);
        QCOMPARE(int(r), expected);
    }

    // Ctrl+C sem seleção continua chegando ao programa como ETX (interromper)
    void ctrlCWithoutSelectionStillInterrupts()
    {
        QCOMPARE(windowsClipboardKey(Qt::Key_C, Qt::ControlModifier, true, false, false), ClipboardKey::None);
        QCOMPARE(bytesFor(Qt::Key_C, Qt::ControlModifier, QStringLiteral("\x03")), QByteArray("\x03"));
    }

    // ---------- Arrastar arquivos (0.1.3) ----------
    void shellQuoting_data()
    {
        QTest::addColumn<QString>("path");
        QTest::addColumn<QString>("expected");
        QTest::newRow("simples") << "/home/ana/foto.png" << "/home/ana/foto.png";
        QTest::newRow("acentos") << "/home/ana/Músicas/canção.mp3" << "/home/ana/Músicas/canção.mp3";
        QTest::newRow("espaço") << "/home/ana/Meus Documentos" << "'/home/ana/Meus Documentos'";
        QTest::newRow("aspa simples") << "/tmp/it's" << "'/tmp/it'\\''s'";
        QTest::newRow("símbolos do shell") << "/tmp/a$(id)`x`;b&c|d" << "'/tmp/a$(id)`x`;b&c|d'";
        QTest::newRow("asterisco e til") << "/tmp/*~" << "'/tmp/*~'";
        QTest::newRow("começa com traço") << "-rf" << "'-rf'";
        QTest::newRow("aspas duplas e barra invertida") << "/tmp/a\"b\\c" << "'/tmp/a\"b\\c'";
        QTest::newRow("quebra de linha") << "/tmp/a\nb" << "";
        QTest::newRow("ESC") << "/tmp/a\x1b[31m" << "";
        QTest::newRow("tab") << "/tmp/a\tb" << "";
        QTest::newRow("vazio") << "" << "";
    }
    void shellQuoting()
    {
        QFETCH(QString, path);
        QFETCH(QString, expected);
        QCOMPARE(shellQuote(path), expected);
    }

    // O que o shell realmente entende: o caminho entre aspas volta igual, sem executar nada
    void shellQuotingRoundTripsThroughSh()
    {
        const QStringList paths = {QStringLiteral("/tmp/Meus Documentos"), QStringLiteral("/tmp/it's"),
                                   QStringLiteral("/tmp/a$(touch /tmp/vox-pwned)b"), QStringLiteral("/tmp/`id`;x"),
                                   QStringLiteral("/tmp/ç ã 日本")};
        for (const QString &p : paths) {
            QProcess sh;
            sh.start(QStringLiteral("/bin/sh"), {QStringLiteral("-c"), QStringLiteral("printf %s ") + shellQuote(p)});
            QVERIFY(sh.waitForFinished(5000));
            QCOMPARE(QString::fromUtf8(sh.readAllStandardOutput()), p);
        }
        QVERIFY(!QFileInfo::exists(QStringLiteral("/tmp/vox-pwned")));
    }

    void dropTextFromFileManager()
    {
        int rejected = -1;
        const QString t = dropText({QStringLiteral("file:///home/ana/Meus%20Documentos/"),
                                    QStringLiteral("file:///home/ana/foto.png")}, &rejected);
        QCOMPARE(t, QStringLiteral("'/home/ana/Meus Documentos' /home/ana/foto.png "));
        QCOMPARE(rejected, 0);

        QCOMPARE(dropText({QStringLiteral("https://perspicioos.github.io/a?b=1")}, &rejected),
                 QStringLiteral("'https://perspicioos.github.io/a?b=1' "));

        // Nome com quebra de linha: fica de fora e é contado
        QCOMPARE(dropText({QStringLiteral("file:///tmp/a%0Ab"), QStringLiteral("file:///tmp/ok")}, &rejected),
                 QStringLiteral("/tmp/ok "));
        QCOMPARE(rejected, 1);
        QCOMPARE(dropText({QStringLiteral("file:///tmp/a%0Ab")}, &rejected), QString());
        QCOMPARE(rejected, 1);
        QCOMPARE(dropText({}, &rejected), QString());
    }
};

QTEST_GUILESS_MAIN(TestInput)
#include "tst_input.moc"
