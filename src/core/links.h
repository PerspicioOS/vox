// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Perspicio OS
#pragma once

#include <QString>
#include <QVector>

namespace Vox {

// Links no texto do terminal: endereços da web e caminhos de arquivos que aparecem na saída
// (ls, mensagens de erro, find…). Tudo é feito na hora, só com o texto da tela: nada é enviado
// para a internet nem guardado.

struct TextLink {
    enum Kind { Url, Path };
    Kind kind = Url;
    int start = 0;              // posição no texto (QChar)
    int length = 0;
    QString target;             // endereço (Url) ou o caminho como está escrito (Path)
    bool valid() const { return length > 0; }
};

// Endereços (http, https, ftp, mailto e "www.") no texto. A pontuação do fim da frase não entra
// ("veja https://a.org." → sem o ponto) e parênteses só entram quando estão equilibrados.
QVector<TextLink> findUrls(const QString &text);

// Possível caminho de arquivo na posição 'pos' do texto: o trecho entre espaços (ou entre aspas,
// se a posição estiver entre aspas, como o ls mostra nomes com espaço). Tira ":linha:coluna" do
// fim (mensagens de compiladores) e a pontuação de frase. Não verifica se existe.
TextLink pathCandidateAt(const QString &text, int pos);

// Caminho absoluto de um caminho escrito na tela, se ele existir neste computador (senão, vazio).
// Caminhos relativos são resolvidos a partir de 'workingDirectory'; "~" é a pasta pessoal.
QString resolvePath(const QString &path, const QString &workingDirectory, const QString &home);

// O que fazer ao abrir um link. Nada é executado: arquivos executáveis e atalhos de programas
// (.desktop) abrem a pasta onde estão, nunca o próprio arquivo.
struct LinkAction {
    enum Kind {
        Refuse,                 // tipo de endereço não aceito (javascript:, ssh:, data:…)
        OpenUrl,                // http, https, ftp, mailto: navegador ou programa de e-mail padrão
        OpenFile,               // arquivo comum: aplicativo padrão do tipo dele
        OpenFolder,             // pasta: gerenciador de arquivos (o Fine, no Perspicio)
        OpenContainingFolder    // executável ou .desktop: só a pasta onde ele está
    };
    Kind kind = Refuse;
    QString target;             // endereço, ou caminho absoluto local
};

// Decide como abrir. 'target' é um endereço (com esquema) ou um caminho absoluto local.
// Endereços file:// só valem para esta máquina (sem nome de outra máquina).
LinkAction classifyLink(const QString &target, const QString &localHostName);

// Para links que um programa criou (OSC 8), o texto visível pode ser diferente do endereço.
// Verdadeiro quando o texto mostrado não é o próprio endereço: aí o Vox mostra o endereço real
// e pergunta antes de abrir.
bool linkTextDiffersFromTarget(const QString &visibleText, const QString &target);

}   // namespace Vox
