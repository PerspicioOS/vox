// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Perspicio OS
#include "links.h"

#include <QDir>
#include <QFileInfo>
#include <QRegularExpression>
#include <QUrl>

namespace Vox {

namespace {

bool isSentencePunctuation(QChar c)
{
    return c == QLatin1Char('.') || c == QLatin1Char(',') || c == QLatin1Char(';') || c == QLatin1Char(':')
           || c == QLatin1Char('!') || c == QLatin1Char('?') || c == QLatin1Char('\'') || c == QLatin1Char('"')
           || c == QChar(0x2019) || c == QChar(0x201D) || c == QChar(0xBB);
}

// Tira do fim a pontuação de frase e os fechamentos sem abertura correspondente
int trimEnd(const QString &s, int start, int end)
{
    while (end > start) {
        const QChar c = s.at(end - 1);
        if (isSentencePunctuation(c)) {
            --end;
            continue;
        }
        const QChar open = c == QLatin1Char(')') ? QLatin1Char('(')
                         : c == QLatin1Char(']') ? QLatin1Char('[')
                         : c == QLatin1Char('}') ? QLatin1Char('{')
                         : c == QLatin1Char('>') ? QLatin1Char('<') : QChar();
        if (open.isNull())
            break;
        const QStringView body = QStringView(s).mid(start, end - start);
        if (body.count(open) < body.count(c)) {
            --end;
            continue;
        }
        break;
    }
    return end;
}

}   // namespace

QVector<TextLink> findUrls(const QString &text)
{
    // Esquemas aceitos, ou "www." no começo de uma palavra. O endereço vai até um espaço ou um
    // caractere que não aparece em endereços escritos à mão.
    static const QRegularExpression re(
        QStringLiteral(R"((?<![\w@.])(?:(?:https?|ftp)://|mailto:|www\.)[^\s<>"'`\x{2018}-\x{201F}\x{00AB}\x{00BB}]+)"),
        QRegularExpression::CaseInsensitiveOption | QRegularExpression::UseUnicodePropertiesOption);
    QVector<TextLink> out;
    auto it = re.globalMatch(text);
    while (it.hasNext()) {
        const QRegularExpressionMatch m = it.next();
        const int start = int(m.capturedStart());
        const int end = trimEnd(text, start, int(m.capturedEnd()));
        QString target = text.mid(start, end - start);
        const QString lower = target.toLower();
        // Só o esquema não é endereço ("https://" sozinho)
        if (lower == QLatin1String("www.") || lower.endsWith(QLatin1String("://")) || lower == QLatin1String("mailto:"))
            continue;
        if (lower.startsWith(QLatin1String("www.")))
            target = QStringLiteral("https://") + target;
        const QUrl url(target, QUrl::TolerantMode);
        if (!url.isValid() || (url.scheme() != QLatin1String("mailto") && url.host().isEmpty()))
            continue;
        TextLink l;
        l.kind = TextLink::Url;
        l.start = start;
        l.length = end - start;
        l.target = target;
        out << l;
    }
    return out;
}

TextLink pathCandidateAt(const QString &text, int pos)
{
    TextLink none;
    if (pos < 0 || pos >= text.size() || text.at(pos).isSpace())
        return none;

    int start = pos;
    int end = pos + 1;
    // Entre aspas (o ls mostra 'Meu arquivo.txt' assim): o trecho é o que está entre elas
    for (const QChar q : {QLatin1Char('\''), QLatin1Char('"')}) {
        const int open = text.lastIndexOf(q, pos);
        if (open < 0 || text.at(pos) == q)
            continue;
        const int close = text.indexOf(q, pos);
        if (close < 0)
            continue;
        // Aspas de abertura: as anteriores na linha precisam estar em pares
        if (QStringView(text).left(open).count(q) % 2 != 0)
            continue;
        start = open + 1;
        end = close;
        if (end <= start)
            return none;
        TextLink l;
        l.kind = TextLink::Path;
        l.start = start;
        l.length = end - start;
        l.target = text.mid(start, end - start);
        return l;
    }

    auto isDelimiter = [](QChar c) {
        return c.isSpace() || c == QLatin1Char('"') || c == QLatin1Char('\'') || c == QLatin1Char('`')
               || c == QLatin1Char('<') || c == QLatin1Char('>') || c == QLatin1Char('|')
               || c == QLatin1Char('(') || c == QLatin1Char(')') || c == QLatin1Char('[') || c == QLatin1Char(']')
               || c == QLatin1Char('{') || c == QLatin1Char('}') || c == QLatin1Char(';')
               || c == QChar(0x2018) || c == QChar(0x2019) || c == QChar(0x201C) || c == QChar(0x201D);
    };
    if (isDelimiter(text.at(pos)))
        return none;
    while (start > 0 && !isDelimiter(text.at(start - 1)))
        --start;
    while (end < text.size() && !isDelimiter(text.at(end)))
        ++end;

    // "arquivo.cpp:12:5:" (compiladores, grep -n): só o caminho
    // "arquivo:40:texto" (grep -n): corta no primeiro ":número:"
    static const QRegularExpression lineSuffix(QStringLiteral(R"(:\d+(?::\d+)?(?::|$))"));
    QString token = text.mid(start, end - start);
    const QRegularExpressionMatch m = lineSuffix.match(token);
    if (m.hasMatch() && m.capturedStart() > 0) {
        if (start + m.capturedStart() <= pos)
            return TextLink();          // em cima do número, não do nome
        token.truncate(int(m.capturedStart()));
    }
    // "a=/caminho" (opções como --prefix=/usr): o que vem depois do "="
    const int eq = token.indexOf(QLatin1Char('='));
    if (eq >= 0 && eq + 1 < token.size() && start + eq < pos) {
        start += eq + 1;
        token = token.mid(eq + 1);
    }
    int tokenEnd = trimEnd(token, 0, int(token.size()));
    token.truncate(tokenEnd);
    if (token.isEmpty() || pos >= start + token.size())
        return none;
    TextLink l;
    l.kind = TextLink::Path;
    l.start = start;
    l.length = int(token.size());
    l.target = token;
    return l;
}

QString resolvePath(const QString &path, const QString &workingDirectory, const QString &home)
{
    if (path.isEmpty() || path.size() > 4096)
        return QString();
    QString p = path;
    if (p == QLatin1String("~"))
        p = home;
    else if (p.startsWith(QLatin1String("~/")))
        p = home + p.mid(1);
    else if (p.startsWith(QLatin1Char('~')))
        return QString();               // ~outro_usuario: não
    else if (!p.startsWith(QLatin1Char('/'))) {
        if (workingDirectory.isEmpty())
            return QString();
        p = workingDirectory + QLatin1Char('/') + p;
    }
    p = QDir::cleanPath(p);
    return QFileInfo::exists(p) ? p : QString();
}

LinkAction classifyLink(const QString &target, const QString &localHostName)
{
    LinkAction a;
    QString path;
    if (target.startsWith(QLatin1Char('/'))) {
        path = target;
    } else {
        const QUrl url(target, QUrl::StrictMode);
        if (!url.isValid())
            return a;
        const QString scheme = url.scheme().toLower();
        if (scheme == QLatin1String("http") || scheme == QLatin1String("https") || scheme == QLatin1String("ftp")) {
            if (url.host().isEmpty())
                return a;
            a.kind = LinkAction::OpenUrl;
            a.target = url.toString(QUrl::FullyEncoded);
            return a;
        }
        if (scheme == QLatin1String("mailto")) {
            a.kind = LinkAction::OpenUrl;
            a.target = url.toString(QUrl::FullyEncoded);
            return a;
        }
        if (scheme != QLatin1String("file"))
            return a;                   // javascript:, data:, ssh:, tel:, esquemas de apps… não
        const QString host = url.host();
        if (!host.isEmpty() && host != QLatin1String("localhost")
            && host.compare(localHostName, Qt::CaseInsensitive) != 0)
            return a;                   // arquivo de outra máquina (ssh): não existe aqui
        path = url.path();              // toLocalFile() poria o nome da máquina na frente
    }
    path = QDir::cleanPath(path);
    const QFileInfo fi(path);
    if (!fi.exists())
        return a;
    a.target = fi.absoluteFilePath();
    if (fi.isDir()) {
        a.kind = LinkAction::OpenFolder;
    } else if (fi.isExecutable() || fi.suffix().compare(QLatin1String("desktop"), Qt::CaseInsensitive) == 0) {
        a.kind = LinkAction::OpenContainingFolder;
        a.target = fi.absolutePath();
    } else {
        a.kind = LinkAction::OpenFile;
    }
    return a;
}

bool linkTextDiffersFromTarget(const QString &visibleText, const QString &target)
{
    const QString v = visibleText.trimmed();
    if (v.isEmpty())
        return true;
    auto bare = [](QString s) {
        s = s.trimmed();
        if (s.endsWith(QLatin1Char('/')))
            s.chop(1);
        for (const char *prefix : {"https://", "http://", "file://"})
            if (s.startsWith(QLatin1String(prefix), Qt::CaseInsensitive))
                return s.mid(int(qstrlen(prefix)));
        return s;
    };
    const QString t = bare(QUrl::fromPercentEncoding(target.toUtf8()));
    return bare(v).compare(t, Qt::CaseInsensitive) != 0;
}

}   // namespace Vox
