// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Perspicio OS
// Links no terminal (endereços, caminhos, OSC 8), regras para abrir com segurança e o aviso de
// comando demorado (0.1.3).
#include "core/commandtracker.h"
#include "core/links.h"
#include "core/terminalemulator.h"
#include "core/terminalsession.h"

#include <QFile>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

using namespace Vox;

class TestLinks : public QObject
{
    Q_OBJECT

    static QString urlAt(const QString &text, int pos)
    {
        for (const TextLink &l : findUrls(text))
            if (pos >= l.start && pos < l.start + l.length)
                return l.target;
        return QString();
    }

    static QByteArray osc8(const QByteArray &uri, const QByteArray &text, const QByteArray &end = "\x1b\\")
    {
        return "\x1b]8;;" + uri + end + text + "\x1b]8;;" + end;
    }

private slots:
    // ---------- Endereços no texto ----------
    void urls_data()
    {
        QTest::addColumn<QString>("text");
        QTest::addColumn<int>("pos");
        QTest::addColumn<QString>("expected");
        QTest::newRow("simples") << "veja https://perspicioos.github.io agora" << 8 << "https://perspicioos.github.io";
        QTest::newRow("ponto final fora") << "Site: https://exemplo.org/doc." << 10 << "https://exemplo.org/doc";
        QTest::newRow("vírgula fora") << "https://a.org/x, e mais" << 2 << "https://a.org/x";
        QTest::newRow("entre parênteses") << "(https://a.org/x)" << 3 << "https://a.org/x";
        QTest::newRow("parênteses do próprio endereço") << "https://pt.wikipedia.org/wiki/Vox_(m%C3%BAsica) fim" << 5
                                                        << "https://pt.wikipedia.org/wiki/Vox_(m%C3%BAsica)";
        QTest::newRow("entre aspas") << "url=\"https://a.org/q?x=1&y=2\"" << 8 << "https://a.org/q?x=1&y=2";
        QTest::newRow("www vira https") << "acesse www.debian.org." << 9 << "https://www.debian.org";
        QTest::newRow("mailto") << "escreva para mailto:contato@exemplo.org" << 15 << "mailto:contato@exemplo.org";
        QTest::newRow("ftp") << "ftp://ftp.debian.org/debian/" << 0 << "ftp://ftp.debian.org/debian/";
        QTest::newRow("porta e caminho") << "http://localhost:8080/app" << 3 << "http://localhost:8080/app";
        QTest::newRow("fora do endereço") << "texto https://a.org" << 1 << "";
        QTest::newRow("só o esquema") << "https:// nada" << 2 << "";
        QTest::newRow("javascript não") << "javascript:alert(1)" << 3 << "";
        QTest::newRow("e-mail com www no meio não") << "ana@www.exemplo.org" << 6 << "";
    }
    void urls()
    {
        QFETCH(QString, text);
        QFETCH(int, pos);
        QFETCH(QString, expected);
        QCOMPARE(urlAt(text, pos), expected);
    }

    // ---------- Caminhos no texto ----------
    void pathCandidates_data()
    {
        QTest::addColumn<QString>("text");
        QTest::addColumn<int>("pos");
        QTest::addColumn<QString>("expected");
        QTest::newRow("absoluto") << "ls /etc/hostname -l" << 6 << "/etc/hostname";
        QTest::newRow("relativo") << "src/main.cpp" << 2 << "src/main.cpp";
        QTest::newRow("nome do ls") << "Documentos  Imagens  notas.txt" << 24 << "notas.txt";
        QTest::newRow("erro de compilador") << "src/main.cpp:12:5: error: x" << 3 << "src/main.cpp";
        QTest::newRow("grep -n") << "README.md:40:texto" << 1 << "README.md";
        QTest::newRow("ls com espaço entre aspas") << "'Meus Documentos'  Imagens" << 4 << "Meus Documentos";
        QTest::newRow("aspas duplas") << "abrindo \"/tmp/a b.txt\"..." << 12 << "/tmp/a b.txt";
        QTest::newRow("pontuação no fim") << "salvo em ~/notas.txt." << 12 << "~/notas.txt";
        QTest::newRow("opção com =") << "--prefix=/usr/local" << 12 << "/usr/local";
        QTest::newRow("espaço não") << "a b" << 1 << "";
        QTest::newRow("fora do texto") << "abc" << 7 << "";
    }
    void pathCandidates()
    {
        QFETCH(QString, text);
        QFETCH(int, pos);
        QFETCH(QString, expected);
        QCOMPARE(pathCandidateAt(text, pos).target, expected);
    }

    void resolvesOnlyExistingPaths()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        QFile f(dir.filePath(QStringLiteral("notas.txt")));
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.close();
        QVERIFY(QDir(dir.path()).mkdir(QStringLiteral("Meus Documentos")));
        const QString home = dir.path();
        QCOMPARE(resolvePath(QStringLiteral("notas.txt"), dir.path(), home), dir.filePath(QStringLiteral("notas.txt")));
        QCOMPARE(resolvePath(QStringLiteral("./notas.txt"), dir.path(), home), dir.filePath(QStringLiteral("notas.txt")));
        QCOMPARE(resolvePath(QStringLiteral("~/Meus Documentos"), QString(), home), dir.filePath(QStringLiteral("Meus Documentos")));
        QCOMPARE(resolvePath(QStringLiteral("~"), QString(), home), home);
        QCOMPARE(resolvePath(dir.filePath(QStringLiteral("notas.txt")), QString(), home), dir.filePath(QStringLiteral("notas.txt")));
        QCOMPARE(resolvePath(QStringLiteral("nao-existe.txt"), dir.path(), home), QString());
        QCOMPARE(resolvePath(QStringLiteral("notas.txt"), QString(), home), QString());     // sem pasta atual
        QCOMPARE(resolvePath(QStringLiteral("~root/x"), dir.path(), home), QString());
    }

    // ---------- Abrir com segurança ----------
    void classifyNeverExecutes()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString text = dir.filePath(QStringLiteral("relatorio.pdf"));
        const QString script = dir.filePath(QStringLiteral("instalar.sh"));
        const QString desktop = dir.filePath(QStringLiteral("app.desktop"));
        for (const QString &p : {text, script, desktop}) {
            QFile f(p);
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write("x");
        }
        QVERIFY(QFile::setPermissions(script, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner));
        const QString host = QStringLiteral("minha-maquina");

        LinkAction a = classifyLink(text, host);
        QCOMPARE(a.kind, LinkAction::OpenFile);
        QCOMPARE(a.target, text);

        a = classifyLink(script, host);
        QCOMPARE(a.kind, LinkAction::OpenContainingFolder);
        QCOMPARE(a.target, dir.path());

        a = classifyLink(desktop, host);                    // não é executável, mas lança programas
        QCOMPARE(a.kind, LinkAction::OpenContainingFolder);

        a = classifyLink(dir.path(), host);
        QCOMPARE(a.kind, LinkAction::OpenFolder);

        a = classifyLink(QUrl::fromLocalFile(text).toString(), host);
        QCOMPARE(a.kind, LinkAction::OpenFile);
        a = classifyLink(QStringLiteral("file://minha-maquina") + text, host);
        QCOMPARE(a.kind, LinkAction::OpenFile);
        a = classifyLink(QStringLiteral("file://outra-maquina") + text, host);   // de um ssh, por exemplo
        QCOMPARE(a.kind, LinkAction::Refuse);
        a = classifyLink(dir.filePath(QStringLiteral("sumiu.txt")), host);
        QCOMPARE(a.kind, LinkAction::Refuse);

        QCOMPARE(classifyLink(QStringLiteral("https://perspicioos.github.io/"), host).kind, LinkAction::OpenUrl);
        QCOMPARE(classifyLink(QStringLiteral("mailto:a@b.org"), host).kind, LinkAction::OpenUrl);
        QCOMPARE(classifyLink(QStringLiteral("ftp://ftp.debian.org"), host).kind, LinkAction::OpenUrl);
        for (const char *bad : {"javascript:alert(1)", "data:text/html,<b>x</b>", "ssh://servidor", "tel:123",
                                "vbscript:x", "steam://run/1", "https://", "smb://servidor/pasta", "apt:vim"})
            QCOMPARE(classifyLink(QString::fromLatin1(bad), host).kind, LinkAction::Refuse);
    }

    void programLinkTextCheck()
    {
        QVERIFY(!linkTextDiffersFromTarget(QStringLiteral("https://a.org/x"), QStringLiteral("https://a.org/x")));
        QVERIFY(!linkTextDiffersFromTarget(QStringLiteral("a.org/x"), QStringLiteral("https://a.org/x/")));
        QVERIFY(!linkTextDiffersFromTarget(QStringLiteral("/home/ana/Meus Documentos"),
                                           QStringLiteral("file:///home/ana/Meus%20Documentos")));
        QVERIFY(linkTextDiffersFromTarget(QStringLiteral("clique aqui"), QStringLiteral("https://a.org")));
        QVERIFY(linkTextDiffersFromTarget(QStringLiteral("https://banco.com.br"), QStringLiteral("https://banco.com.br.golpe.io")));
        QVERIFY(linkTextDiffersFromTarget(QString(), QStringLiteral("https://a.org")));
    }

    // ---------- OSC 8 no emulador ----------
    void osc8MarksCells()
    {
        TerminalEmulator e(5, 40);
        e.feed("antes " + osc8("https://a.org/doc", "DOC") + " depois");
        const qint64 top = e.screenTopLine();
        int s = -1, len = -1;
        QCOMPARE(e.hyperlinkAt(top, 7, &s, &len), QStringLiteral("https://a.org/doc"));
        QCOMPARE(s, 6);
        QCOMPARE(len, 3);
        QCOMPARE(e.hyperlinkAt(top, 3), QString());
        QCOMPARE(e.hyperlinkAt(top, 10), QString());
        QCOMPARE(e.lineText(top).trimmed(), QStringLiteral("antes DOC depois"));
        // BEL também termina a sequência
        e.feed("\r\n" + osc8("https://b.org", "B", "\x07"));
        QCOMPARE(e.hyperlinkAt(top + 1, 0), QStringLiteral("https://b.org"));
        // Linhas sem link não gastam memória com links
        LineView lv;
        e.feed("\r\nlinha comum");
        QVERIFY(e.lineView(top + 2, lv));
        QVERIFY(lv.links == nullptr);
    }

    void osc8SameUriSharesId()
    {
        TerminalEmulator e(5, 40);
        e.feed(osc8("https://a.org", "um") + " " + osc8("https://a.org", "dois"));
        const qint64 top = e.screenTopLine();
        LineView lv;
        QVERIFY(e.lineView(top, lv));
        QVERIFY(lv.links);
        QCOMPARE(lv.links[0], lv.links[3]);
        QCOMPARE(lv.links[2], quint16(0));
    }

    void osc8SurvivesScrollAndResize()
    {
        TerminalEmulator e(3, 30);
        e.setScrollbackLimit(100);
        e.feed(osc8("https://a.org/longo", "LINK-NO-HISTORICO") + "\r\n");
        for (int i = 0; i < 5; ++i)
            e.feed("linha\r\n");
        const qint64 first = e.firstLine();
        QVERIFY(first < e.screenTopLine());                     // foi para o histórico
        QCOMPARE(e.hyperlinkAt(first, 2), QStringLiteral("https://a.org/longo"));
        e.resize(3, 8);                                         // reorganiza (quebra em 3 linhas)
        bool found = false;
        for (qint64 g = e.firstLine(); g < e.lineCount(); ++g)
            for (int c = 0; c < 8; ++c)
                if (e.hyperlinkAt(g, c) == QLatin1String("https://a.org/longo"))
                    found = true;
        QVERIFY(found);
        e.resize(3, 30);
        QCOMPARE(e.hyperlinkAt(e.firstLine(), 16), QStringLiteral("https://a.org/longo"));
    }

    void osc8ClearedByOverwriteEraseAndReset()
    {
        TerminalEmulator e(4, 30);
        e.feed(osc8("https://a.org", "ABCDEF"));
        const qint64 top = e.screenTopLine();
        e.feed("\r" "xy");                                      // escreve por cima de A e B sem link
        QCOMPARE(e.hyperlinkAt(top, 0), QString());
        QCOMPARE(e.hyperlinkAt(top, 2), QStringLiteral("https://a.org"));
        e.feed("\x1b[1;4H\x1b[K");                              // apaga do C em diante
        QCOMPARE(e.hyperlinkAt(top, 3), QString());
        QCOMPARE(e.hyperlinkAt(top, 2), QStringLiteral("https://a.org"));
        e.feed("\x1b[2J");
        QCOMPARE(e.hyperlinkAt(top, 2), QString());
        // Link aberto e nunca fechado: SGR 0 não fecha; reiniciar o terminal (RIS) fecha
        e.feed("\x1b[H\x1b]8;;https://c.org\x1b\\" "a\x1b[0mb");
        QCOMPARE(e.hyperlinkAt(top, 1), QStringLiteral("https://c.org"));
        e.feed("\x1b" "c" "z");
        QCOMPARE(e.hyperlinkAt(e.screenTopLine(), 0), QString());
    }

    void osc8RejectsBadUris()
    {
        TerminalEmulator e(4, 40);
        const QByteArray huge = "https://a.org/" + QByteArray(TerminalEmulator::kMaxHyperlinkLength, 'x');
        e.feed(osc8(huge, "grande"));
        QCOMPARE(e.hyperlinkAt(e.screenTopLine(), 1), QString());
        e.feed("\r\n" + osc8("", "vazio"));
        QCOMPARE(e.hyperlinkAt(e.screenTopLine() + 1, 1), QString());
        // Parâmetros (id=…) antes do endereço são aceitos
        e.feed("\r\n\x1b]8;id=42;https://d.org\x1b\\D\x1b]8;;\x1b\\");
        QCOMPARE(e.hyperlinkAt(e.screenTopLine() + 2, 0), QStringLiteral("https://d.org"));
    }

    // ---------- Comando demorado ----------
    void commandTracker()
    {
        CommandTracker t;
        QVERIFY(!t.update(QString(), 0).valid());               // shell parado
        QVERIFY(!t.update(QStringLiteral("make"), 1000).valid());
        QVERIFY(t.running());
        QVERIFY(!t.update(QStringLiteral("make"), 5000).valid());
        QVERIFY(!t.update(QStringLiteral("cc1plus"), 9000).valid());   // "a; b": o último vale
        const CommandTracker::Finished f = t.update(QString(), 31000);
        QVERIFY(f.valid());
        QCOMPARE(f.program, QStringLiteral("cc1plus"));
        QCOMPARE(f.durationMs, qint64(30000));
        QVERIFY(!t.running());
        QVERIFY(!t.update(QString(), 32000).valid());           // só uma vez
    }

    void durationText()
    {
        QCOMPARE(formatDuration(0), QStringLiteral("0 s"));
        QCOMPARE(formatDuration(45000), QStringLiteral("45 s"));
        QCOMPARE(formatDuration(60000), QStringLiteral("1 min"));
        QCOMPARE(formatDuration(133000), QStringLiteral("2 min 13 s"));
        QCOMPARE(formatDuration(3900000), QStringLiteral("1 h 05 min"));
    }

    // De verdade: um shell num PTY roda "sleep" e o aviso sai quando o prompt volta, só com o
    // nome do programa (o argumento "3" não aparece em lugar nenhum)
    void sessionReportsLongCommand()
    {
        TerminalSession s;
        s.setShell(QStringLiteral("/bin/sh"));
        s.setNotifyAfterSeconds(1);
        QSignalSpy finished(&s, &TerminalSession::commandFinished);
        s.setSize(24, 80, 800, 400);
        QTRY_VERIFY_WITH_TIMEOUT(s.running(), 5000);
        QTest::qWait(500);
        s.sendText(QStringLiteral("sleep 3\r"));
        QTRY_COMPARE_WITH_TIMEOUT(finished.count(), 1, 10000);
        const QList<QVariant> args = finished.takeFirst();
        QCOMPARE(args.at(0).toString(), QStringLiteral("sleep"));
        QVERIFY(args.at(1).toInt() >= 1);
        QVERIFY(!args.at(2).toString().isEmpty());

        // Abaixo do limite: nada
        s.setNotifyAfterSeconds(30);
        s.sendText(QStringLiteral("sleep 2\r"));
        QTest::qWait(4000);
        QCOMPARE(finished.count(), 0);

        // Desligado: nada
        s.setNotifyAfterSeconds(0);
        s.sendText(QStringLiteral("sleep 2\r"));
        QTest::qWait(4000);
        QCOMPARE(finished.count(), 0);
    }
};

QTEST_GUILESS_MAIN(TestLinks)
#include "tst_links.moc"
