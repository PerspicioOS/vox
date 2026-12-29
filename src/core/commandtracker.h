// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Perspicio OS
#pragma once

#include <QString>

namespace Vox {

// Acompanha quanto tempo um programa ficou em primeiro plano numa aba, para avisar quando um
// comando demorado termina. Só usa o nome do programa (nunca os argumentos nem o que foi
// digitado) e nada é guardado: o aviso sai na hora e é esquecido.
//
// A sessão chama update() a cada verificação (uma vez por segundo) com o programa em primeiro
// plano, ou vazio quando o shell voltou ao prompt.
class CommandTracker
{
public:
    struct Finished {
        QString program;            // o último programa em primeiro plano
        qint64 durationMs = -1;
        bool valid() const { return durationMs >= 0; }
    };

    Finished update(const QString &foregroundProgram, qint64 nowMs);
    void reset();
    bool running() const { return m_startMs >= 0; }

private:
    qint64 m_startMs = -1;
    QString m_program;
};

// "45 s", "2 min 13 s", "1 h 05 min"
QString formatDuration(qint64 ms);

}   // namespace Vox
