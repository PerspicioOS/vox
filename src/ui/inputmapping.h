// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Perspicio OS
#pragma once

#include <QString>
#include <QVector>
#include <Qt>

namespace Vox {

// Como uma tecla do Qt vira entrada para o terminal (teclas especiais ou caracteres), sem
// atalhos do Vox no meio: Ctrl+C, Ctrl+D, Ctrl+Z, Ctrl+L, Ctrl+R… passam direto para o programa.
struct KeyInput {
    enum Type { None, Key, Chars } type = None;
    int key = 0;                    // VTermKey
    int modifiers = 0;              // VTermModifier (1 shift, 2 alt, 4 ctrl)
    QVector<char32_t> chars;
};

KeyInput mapKey(int qtKey, Qt::KeyboardModifiers modifiers, const QString &text);
int vtermModifiers(Qt::KeyboardModifiers modifiers);

// Análise de um texto antes de colar.
struct PasteAnalysis {
    QString text;                   // pronto para enviar (quebras como \r, sem controles perigosos)
    int lines = 1;                  // linhas que serão enviadas
    bool multiline = false;         // contém quebra de linha (executaria comandos)
    bool hadControlChars = false;   // havia caracteres de controle (foram removidos)
    bool needsConfirmation() const { return multiline || hadControlChars; }
};

PasteAnalysis analyzePaste(const QString &clipboardText);

// Ctrl+C e Ctrl+V "como no Windows" (opcional, ligado por padrão):
// - Ctrl+C com texto selecionado copia (e tira a seleção); sem seleção, vai para o programa
//   (interrompe), como sempre.
// - Ctrl+V cola. Nos programas de tela cheia (vim, nano, less, htop: tela alternativa), Ctrl+V é
//   do programa (no vim é a seleção em bloco; no nano, "página seguinte").
// Só Ctrl sozinho: Ctrl+Shift+C/V continuam sendo os atalhos do Vox, e Ctrl+Alt fica com o programa.
enum class ClipboardKey { None, Copy, Paste };
ClipboardKey windowsClipboardKey(int qtKey, Qt::KeyboardModifiers modifiers, bool enabled,
                                 bool hasSelection, bool altScreen);

// Caminho pronto para ser colado num shell (bash, zsh, fish, sh): sem aspas quando não precisa,
// entre aspas simples quando tem espaço ou símbolos do shell. Vazio = não dá para colar com
// segurança (caracteres de controle ou quebra de linha no nome).
QString shellQuote(const QString &path);

// Texto que um arraste (do Fine, por exemplo) cola no terminal: caminhos locais entre aspas
// quando precisa, separados por espaço, com um espaço no fim. Endereços que não são arquivos
// locais entram como texto. rejected = quantos itens ficaram de fora (nome inseguro).
QString dropText(const QStringList &urls, int *rejected = nullptr);

// Caracteres que fazem parte de uma "palavra" no clique duplo (caminhos, endereços, opções)
bool isWordCharacter(char32_t c);

}   // namespace Vox
