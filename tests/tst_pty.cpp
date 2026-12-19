// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Perspicio OS
// Pseudoterminal: início do processo sem shell intermediário, tamanho, pastas com caracteres
// especiais, programa em primeiro plano, sinais e encerramento sem processos órfãos.
#include "core/ptyprocess.h"

#include <QDir>
#include <QProcessEnvironment>
#include <QRegularExpression>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

#include <csignal>
#include <fcntl.h>
#include <sys/wait.h>
#include <unistd.h>

class TestPty : public QObject
{
    Q_OBJECT

    static QStringList env()
    {
        QProcessEnvironment e = QProcessEnvironment::systemEnvironment();
        e.insert(QStringLiteral("TERM"), QStringLiteral("xterm-256color"));
        e.insert(QStringLiteral("LC_ALL"), QStringLiteral("C.UTF-8"));
        return e.toStringList();
    }

    static bool alive(pid_t pid) { return ::kill(pid, 0) == 0; }

private slots:
    void runsWithoutShellAndReportsExit()
    {
        PtyProcess p;
        QSignalSpy finished(&p, &PtyProcess::finished);
        // Os argumentos vão como estão: ;, $() e aspas não são interpretados
        QVERIFY(p.start(QStringLiteral("printf"), {QStringLiteral("[%s]"), QStringLiteral("a; $(id) 'b'")},
                        QStringLiteral("printf"), env(), QDir::tempPath(), 24, 80));
        QByteArray out;
        connect(&p, &PtyProcess::dataReceived, this, [&](const QByteArray &d) { out += d; });
        QTRY_VERIFY_WITH_TIMEOUT(finished.count() == 1, 5000);
        QCOMPARE(out, QByteArray("[a; $(id) 'b']"));
        QCOMPARE(finished.at(0).at(0).toInt(), 0);
    }

    void startFailureIsReported()
    {
        PtyProcess p;
        QVERIFY(!p.start(QStringLiteral("/nao/existe/programa"), {}, {}, env(), QDir::tempPath(), 24, 80));
        QVERIFY(!p.errorString().isEmpty());
        QVERIFY(!p.isRunning());
    }

    void exitCode()
    {
        PtyProcess p;
        QSignalSpy finished(&p, &PtyProcess::finished);
        QVERIFY(p.start(QStringLiteral("/bin/sh"), {QStringLiteral("-c"), QStringLiteral("exit 7")},
                        QStringLiteral("sh"), env(), QDir::tempPath(), 24, 80));
        QTRY_VERIFY_WITH_TIMEOUT(finished.count() == 1, 5000);
        QCOMPARE(p.exitCode(), 7);
    }

    void terminalSizeAndResize()
    {
        PtyProcess p;
        QVERIFY(p.start(QStringLiteral("/bin/sh"),
                        {QStringLiteral("-c"), QStringLiteral("stty size; trap 'stty size' WINCH; echo pronto; read x")},
                        QStringLiteral("sh"), env(), QDir::tempPath(), 33, 101));
        QByteArray all;
        connect(&p, &PtyProcess::dataReceived, this, [&](const QByteArray &d) { all += d; });
        QTRY_VERIFY_WITH_TIMEOUT(all.contains("pronto"), 5000);
        QVERIFY(all.contains("33 101"));
        p.resize(40, 120);                         // o programa recebe SIGWINCH
        QTRY_VERIFY_WITH_TIMEOUT(all.contains("40 120"), 5000);
        p.write("\n");
    }

    void workingDirectoryWithSpecialCharacters()
    {
        QTemporaryDir base;
        const QString dir = base.path() + QStringLiteral("/Pasta com espaço & 'aspas' $(id) ção 日本");
        QVERIFY(QDir().mkpath(dir));
        PtyProcess p;
        QSignalSpy finished(&p, &PtyProcess::finished);
        QVERIFY(p.start(QStringLiteral("/bin/pwd"), {}, QStringLiteral("pwd"), env(), dir, 24, 200));
        QByteArray out;
        connect(&p, &PtyProcess::dataReceived, this, [&](const QByteArray &d) { out += d; });
        QTRY_VERIFY_WITH_TIMEOUT(finished.count() == 1, 5000);
        QCOMPARE(QString::fromUtf8(out).trimmed(), QDir(dir).canonicalPath());
    }

    void utf8RoundTripAndControlCharacters()
    {
        PtyProcess p;
        QVERIFY(p.start(QStringLiteral("/bin/cat"), {}, QStringLiteral("cat"), env(), QDir::tempPath(), 24, 80));
        QByteArray all;
        connect(&p, &PtyProcess::dataReceived, this, [&](const QByteArray &d) { all += d; });
        p.write(QStringLiteral("ação 日本 😀\n").toUtf8());
        QTRY_VERIFY_WITH_TIMEOUT(all.count(QStringLiteral("ação 日本 😀").toUtf8()) >= 2, 5000);   // eco + saída
        p.write("\x03");                           // Ctrl+C encerra o cat (SIGINT pelo terminal)
        QSignalSpy finished(&p, &PtyProcess::finished);
        QTRY_VERIFY_WITH_TIMEOUT(finished.count() == 1, 5000);
        QCOMPARE(p.exitCode(), 128 + SIGINT);
    }

    void foregroundProgramDetection()
    {
        PtyProcess p;
        // Um shell interativo que roda "sleep" em primeiro plano
        QVERIFY(p.start(QStringLiteral("/bin/sh"), {QStringLiteral("-i")}, QStringLiteral("sh"), env(),
                        QDir::tempPath(), 24, 80));
        QTest::qWait(300);
        QVERIFY(!p.hasForegroundProgram());
        p.write("sleep 30\n");
        QTRY_VERIFY_WITH_TIMEOUT(p.hasForegroundProgram(), 5000);
        QCOMPARE(p.foregroundProgramName(), QStringLiteral("sleep"));
        QCOMPARE(QDir(p.currentDirectory()).canonicalPath(), QDir(QDir::tempPath()).canonicalPath());
        p.write("\x03");                           // Ctrl+C só para o sleep
        QTRY_VERIFY_WITH_TIMEOUT(!p.hasForegroundProgram(), 5000);
        QVERIFY(p.isRunning());
    }

    void hangupLeavesNoProcesses()
    {
        pid_t shell = -1;
        pid_t child = -1;
        {
            // Bash, como no uso real: ao receber SIGHUP ele repassa o sinal aos próprios jobs.
            // (Programas iniciados com nohup ou disown continuam rodando de propósito.)
            PtyProcess p;
            QVERIFY(p.start(QStringLiteral("/bin/bash"), {QStringLiteral("--norc"), QStringLiteral("-i")},
                            QStringLiteral("bash"), env(), QDir::tempPath(), 24, 80));
            QByteArray all;
            connect(&p, &PtyProcess::dataReceived, this, [&](const QByteArray &d) { all += d; });
            p.write("sleep 100 & echo PID=$!\n");
            // "PID=" seguido de número (o eco do comando digitado também tem "PID=$!")
            const QRegularExpression re(QStringLiteral("PID=(\\d+)"));
            QTRY_VERIFY_WITH_TIMEOUT(re.match(QString::fromUtf8(all)).hasMatch(), 5000);
            child = re.match(QString::fromUtf8(all)).captured(1).toInt();
            shell = p.pid();
            QVERIFY(child > 0 && alive(child));
        }   // fechar a aba: o objeto é destruído
        QTRY_VERIFY_WITH_TIMEOUT(!alive(shell) || ::waitpid(shell, nullptr, WNOHANG) == shell, 5000);
        // O programa em segundo plano recebe SIGHUP quando o terminal fecha
        QTRY_VERIFY_WITH_TIMEOUT(!alive(child), 5000);
        PtyProcess::reapAll(1000);
        // Sem zumbis do shell
        QVERIFY(::waitpid(shell, nullptr, WNOHANG) <= 0);
    }

    void childDoesNotInheritVoxDescriptors()
    {
        // Um descritor aberto no Vox não pode vazar para o shell
        const int fd = ::open("/dev/null", O_RDONLY);       // sem O_CLOEXEC de propósito
        QVERIFY(fd > 2);
        PtyProcess p;
        QSignalSpy finished(&p, &PtyProcess::finished);
        QVERIFY(p.start(QStringLiteral("/bin/sh"), {QStringLiteral("-c"), QStringLiteral("ls /proc/self/fd | tr '\\n' ' '")},
                        QStringLiteral("sh"), env(), QDir::tempPath(), 24, 200));
        QByteArray out;
        connect(&p, &PtyProcess::dataReceived, this, [&](const QByteArray &d) { out += d; });
        QTRY_VERIFY_WITH_TIMEOUT(finished.count() == 1, 5000);
        ::close(fd);
        // Só 0, 1, 2 e o próprio diretório que o ls abriu (3)
        const QList<QByteArray> fds = out.trimmed().split(' ');
        for (const QByteArray &f : fds)
            QVERIFY2(f.toInt() <= 3, out.constData());
    }
};

QTEST_GUILESS_MAIN(TestPty)
#include "tst_pty.moc"
