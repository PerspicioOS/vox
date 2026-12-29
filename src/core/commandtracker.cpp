// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Perspicio OS
#include "commandtracker.h"

namespace Vox {

CommandTracker::Finished CommandTracker::update(const QString &foregroundProgram, qint64 nowMs)
{
    Finished done;
    if (!foregroundProgram.isEmpty()) {
        if (m_startMs < 0)
            m_startMs = nowMs;          // começou agora
        m_program = foregroundProgram;  // num "a; b", o aviso fala do último
        return done;
    }
    if (m_startMs >= 0) {               // o shell voltou: o comando terminou
        done.program = m_program;
        done.durationMs = qMax<qint64>(0, nowMs - m_startMs);
    }
    reset();
    return done;
}

void CommandTracker::reset()
{
    m_startMs = -1;
    m_program.clear();
}

QString formatDuration(qint64 ms)
{
    const qint64 total = qMax<qint64>(0, (ms + 500) / 1000);
    const qint64 h = total / 3600;
    const qint64 m = (total % 3600) / 60;
    const qint64 s = total % 60;
    if (h > 0)
        return QStringLiteral("%1 h %2 min").arg(h).arg(m, 2, 10, QLatin1Char('0'));
    if (m > 0)
        return s > 0 ? QStringLiteral("%1 min %2 s").arg(m).arg(s) : QStringLiteral("%1 min").arg(m);
    return QStringLiteral("%1 s").arg(s);
}

}   // namespace Vox
