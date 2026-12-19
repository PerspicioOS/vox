// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Perspicio OS
#pragma once

#include <QByteArray>
#include <QObject>
#include <QSocketNotifier>
#include <QString>
#include <QStringList>

#include <sys/types.h>

// Um processo (normalmente o shell) ligado a um pseudoterminal (PTY).
//
// - O processo é iniciado com fork + execvp, sem shell intermediário: programa e argumentos vão
//   como estão, nunca concatenados numa linha de comando.
// - O lado "mestre" do PTY fica com o Vox; o processo recebe o lado "escravo" como terminal de
//   controle (nova sessão, setsid), igual a qualquer emulador de terminal do Linux.
// - Leitura e escrita não bloqueiam a interface (QSocketNotifier).
// - Ao destruir o objeto, o terminal é desligado (SIGHUP, como ao fechar a janela de um terminal
//   comum) e os processos são recolhidos em segundo plano, sem deixar zumbis.
class PtyProcess : public QObject
{
    Q_OBJECT

public:
    explicit PtyProcess(QObject *parent = nullptr);
    ~PtyProcess() override;

    // program: caminho ou nome no PATH. argv0: nome mostrado ao processo (ex.: "bash").
    // environment: variáveis completas ("NOME=valor"). Devolve false (e errorString) se falhar.
    bool start(const QString &program, const QStringList &arguments, const QString &argv0,
               const QStringList &environment, const QString &workingDirectory,
               int rows, int columns);

    void write(const QByteArray &data);
    void resize(int rows, int columns, int pixelWidth = 0, int pixelHeight = 0);
    void hangup();                              // encerra a sessão (SIGHUP) e recolhe o processo

    bool isRunning() const { return m_pid > 0 && !m_exited; }
    pid_t pid() const { return m_pid; }
    int exitCode() const { return m_exitCode; }
    QString errorString() const { return m_error; }

    // Grupo de processos em primeiro plano no terminal (o shell ou o programa que ele rodou)
    pid_t foregroundProcessGroup() const;
    // Verdadeiro quando um programa (e não o próprio shell) está em primeiro plano
    bool hasForegroundProgram() const;
    // Nome do programa em primeiro plano (vazio se for o próprio shell)
    QString foregroundProgramName() const;
    // Pasta atual do processo principal (lida de /proc, só leitura)
    QString currentDirectory() const;

    // Recolhe processos ainda pendentes (chamado ao sair do aplicativo)
    static void reapAll(int graceMs);

signals:
    // Os dados só valem durante a chamada (o buffer é reaproveitado); quem precisar guardar copia
    void dataReceived(const QByteArray &data);
    void finished(int exitCode);

private:
    void onReadable();
    void onWritable();
    void checkExited();
    void closeMaster();

    int m_master = -1;
    pid_t m_pid = -1;
    bool m_exited = false;
    int m_exitCode = 0;
    QString m_error;
    QByteArray m_pending;                        // dados ainda não aceitos pelo PTY
    QByteArray m_readBuffer;                     // reaproveitado em todas as leituras
    QSocketNotifier *m_readNotifier = nullptr;
    QSocketNotifier *m_writeNotifier = nullptr;
};
