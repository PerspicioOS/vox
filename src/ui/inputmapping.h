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

// Caracteres que fazem parte de uma "palavra" no clique duplo (caminhos, endereços, opções)
bool isWordCharacter(char32_t c);

}   // namespace Vox
