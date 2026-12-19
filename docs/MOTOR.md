# Escolha do motor de emulação

**Decisão: libvterm 0.3 (licença MIT) + renderização e PTY próprios do Vox.**

O motor de emulação é a parte que entende o que os programas escrevem (sequências ANSI/VT,
cores, cursor, tela alternativa, modos de teclado e mouse). Não foi escrito do zero: a libvterm
é madura (é a mesma biblioteca usada pelo terminal embutido do Neovim e do Vim) e faz esse
trabalho. O que o Vox escreveu é o que fica em volta dela e não existe pronto em QML: o
pseudoterminal e o processo, o histórico, o desenho na tela e a interação.

## Alternativas avaliadas

| Critério | QTermWidget | QMLTermWidget | **libvterm** | Motor próprio do zero |
|---|---|---|---|---|
| Licença | GPL-2.0+ (parte LGPL-2+) | GPL-2.0+ | **MIT** | MIT |
| Compatível com o MIT do Vox sem condições extras | ✗ o binário passaria a ser GPL | ✗ idem | **✓** | ✓ |
| Qt 6 | ✓ (2.x) | só fork do KDE neon | **não depende de Qt** | ✓ |
| QML / Qt Quick | ✗ é um QWidget: não entra numa janela QML; exigiria janela com Widgets e perderia a `GlassWindow` | ✓ | **✓** (o Vox desenha num item Qt Quick) | ✓ |
| Debian 13 | `libqtermwidget6` (2.x) | só a versão Qt 5 (`qml-module-termwidget`) | **`libvterm-dev` 0.3.3** | — |
| Wayland | ✓ | ✓ | **✓** (não toca em janelas) | ✓ |
| Desempenho | bom | bom | **bom** (C puro, sem alocação no caminho principal) | incerto |
| Manutenção futura | ativo (LXQt) | parado / forks | **estável**, mantido no Debian; API pequena | tudo por nossa conta |
| Maturidade da emulação | herdada do Konsole | herdada do Konsole | **alta** (Neovim, Vim) | baixa no começo |

Fontes sobre as licenças: cópia de direitos do pacote Debian `qtermwidget` (GPL-2+, alguns
arquivos LGPL-2+), empacotamento do `qmltermwidget` (GPL-2+) e o arquivo `LICENSE` da libvterm (MIT).

Também foram descartados: **VTE** (GNOME; LGPL-3+ e depende de GTK, o que traria outro toolkit
inteiro), **a emulação do Konsole** (KPart, GPL e dependente do KDE Frameworks) e motores em
Rust (`alacritty_terminal`, Apache-2.0: compatível, mas traria uma segunda linguagem e
toolchain ao ecossistema).

## Por que a libvterm

1. **Licença MIT**, igual à do Vox: nenhuma condição extra de distribuição. Com QTermWidget ou
   QMLTermWidget o executável do Vox ficaria sujeito à GPL, o que contraria a estratégia do
   ecossistema (por isso essas opções foram apresentadas aqui e não usadas).
2. **Qt Quick nativo:** o Vox desenha a grade dentro de um item QML, na mesma janela de vidro do
   Perspicio UI, com os mesmos menus e janelinhas do Fine e do Iris.
3. **Debian 13 já tem** (`libvterm0` 0.3.3-3, 150 KB): é dependência de sistema, não cópia
   embutida.
4. **Completa no que importa:** VT100/VT220/xterm, 256 cores e RGB, UTF-8 com larguras, tela
   alternativa, modos de mouse (X10, SGR), "bracketed paste", modos de teclado da aplicação,
   reorganização das linhas ao redimensionar (reflow), consultas de atributos do terminal.

## Na 0.1.1: tela própria sobre o VTermState

A libvterm continua sendo o motor de emulação (ela interpreta todas as sequências). Desde a
0.1.1, o Vox usa só a camada **VTermState** dela (cursor, cores, modos, tela alternativa,
regiões de rolagem) e guarda a grade de células por conta própria, no lugar da camada opcional
**VTermScreen**. O motivo, medido com callgrind, está em `docs/DESEMPENHO.md`: o VTermScreen
movia a tela inteira a cada linha que rolava, e isso era cerca de 80 % do tempo com saídas de
linhas curtas. A reorganização das linhas ao redimensionar foi adaptada de `resize_buffer()` da
libvterm (MIT; aviso em `docs/DEPENDENCIAS.md`), com correções para não perder texto.

## O que o Vox faz em volta da libvterm

| Parte | Onde |
|---|---|
| PTY e processo (posix_openpt, fork, setsid, execvp, SIGWINCH, SIGHUP, pidfd) | `src/core/ptyprocess.*` |
| Grade da tela (anel de linhas; rolar = girar o mapa), linhas alteradas, reorganização ao redimensionar | `src/core/terminalemulator.*` |
| Histórico (até 100 000 linhas, só na memória; cores guardadas sem resolver, para a troca de tema recolorir o que já está na tela) | `src/core/terminalemulator.*` |
| Título (OSC 0/2, limpo), pasta atual (OSC 7), área de transferência (OSC 52 com autorização) | `src/core/terminalemulator.*` |
| Desenho (fontes, cores, cursor, seleção, pesquisa, linhas de caixa desenhadas à mão) | `src/ui/terminalview.*`, `src/ui/boxdrawing.*` |
| Teclado e colagem segura | `src/ui/inputmapping.*` |

## Limitações conhecidas da libvterm 0.3

- Não tem o atributo "fraco/escurecido" (SGR 2) nem cor de sublinhado (SGR 58); o texto aparece
  normal.
- Não tem imagens no terminal (sixel, kitty graphics) nem hyperlinks (OSC 8): o texto do link
  aparece, sem ser clicável.
- Vazão: na 0.1.0, cerca de 2,5 MB/s com linhas muito curtas (`seq`), limitada pela camada de tela
  da libvterm. Na 0.1.1, sem essa camada, cerca de 54 MB/s (6,7 milhões de linhas curtas por
  segundo) só na emulação, no ambiente de testes; veja `docs/DESEMPENHO.md`.
- O rastreador de segurança do Debian lista o CVE-2018-20786 para o pacote libvterm, de gravidade
  "unimportant": ele trata da versão 0+bzr726 e anteriores.
