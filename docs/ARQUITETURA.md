# Arquitetura do Vox 0.1.3

```text
                        ┌──────────────────── QML (Perspicio UI) ───────────────────────┐
                        │ Main.qml: GlassWindow, TitleBar, abas (TabStrip), menus,     │
                        │ SearchBar, ConfirmDialog/TextInputDialog/AboutDialog, Toast   │
                        │ SettingsWindow.qml: Sidebar + páginas                         │
                        └──────────┬───────────────────────────────┬────────────────────┘
                                   │ uma por aba                   │ singletons
                      ┌────────────▼────────────┐        ┌─────────▼─────────┐
                      │ TerminalTab.qml         │        │ Settings (C++)    │ ~/.config/Perspicio/Vox.conf
                      │  TerminalView (C++)     │        │ VoxApp (C++)      │ janelas, shells, fontes
                      │  TerminalSession (C++)  │        └───────────────────┘
                      └────────────┬────────────┘
                 ┌─────────────────┴──────────────────┐
     ┌───────────▼──────────┐             ┌───────────▼───────────┐
     │ TerminalEmulator     │  saída ◄─── │ PtyProcess            │ ◄── shell/programa (PTY)
     │ (libvterm + histórico│  entrada ──►│ fork+execvp, SIGWINCH │
     └──────────────────────┘             └───────────────────────┘
```

## Responsabilidades

| Área | Arquivos | O que faz |
|---|---|---|
| Processos | `core/ptyprocess.*` | Abre o PTY, inicia o programa (fork + setsid + execvp, sem shell intermediário), lê e escreve sem bloquear, informa o tamanho (TIOCSWINSZ → SIGWINCH), detecta o fim (pidfd), descobre o programa em primeiro plano (tcgetpgrp + /proc) e encerra com SIGHUP, recolhendo os processos (SIGKILL após 3 s se preciso) |
| Motor de terminal | `core/terminalemulator.*` | libvterm (VTermState) interpreta a saída; o Vox guarda a grade da tela (anel de linhas), o histórico e as linhas alteradas; título, OSC 7, OSC 52, pesquisa e extração de texto |
| Sessões | `core/terminalsession.*` | Uma aba: junta PTY e emulador, escolhe o shell, monta o ambiente (TERM=xterm-256color, COLORTERM=truecolor), título dinâmico, pasta atual |
| Links | `core/links.*`, `ui/terminalview.cpp` (Ctrl+clique, sublinhado), `app/application.cpp` (`openLink`) | Endereços e caminhos no texto, links do programa (OSC 8, guardados por célula só nas linhas que têm link), regras para abrir sem executar nada |
| Aviso de comando demorado | `core/commandtracker.*`, `core/terminalsession.cpp`, `app/notifier.*` | Tempo em primeiro plano (só o nome do programa); notificação pelo serviço da sessão (D-Bus local, padrão freedesktop); clicar mostra a aba |
| Arrastar e soltar | `ui/terminalview.cpp`, `ui/inputmapping.cpp` (`shellQuote`, `dropText`) | Caminhos entre aspas para o shell; só aceita copiar/ligar, nunca mover |
| Cores | `core/colorscheme.*` | Esquemas Perspicio (claro/escuro), Tango, Solarized; 256 cores e RGB |
| Interface do terminal | `ui/terminalview.*`, `ui/boxdrawing.*` | Desenho da grade (QQuickPaintedItem), cursor, seleção, rolagem, pesquisa, mouse, método de entrada (acentos e teclas mortas) |
| Atalhos e teclado | `ui/inputmapping.*`, `app/settings.*`, `qml/Main.qml` | Tecla → sequência do terminal; atalhos do Vox só com Ctrl+Shift, Ctrl+(+ − 0 PgUp PgDn) e F11 |
| Área de transferência | `ui/terminalview.cpp` (copiar/colar/seleção do mouse), `ui/inputmapping.cpp` (análise da colagem), `qml/Main.qml` (confirmações) | |
| Gerência de abas | `qml/Main.qml`, `qml/TabStrip.qml`, `qml/TerminalTab.qml` | Criar, fechar (com confirmação), alternar, reordenar, renomear |
| Configurações | `app/settings.*`, `qml/SettingsWindow.qml` | QSettings em `$XDG_CONFIG_HOME/Perspicio/Vox.conf` |
| Integração com o sistema | `main.cpp`, `app/application.*`, `data/`, `debian/` | Linha de comando, janelas num só processo, .desktop, AppStream, x-terminal-emulator |

## Fluxos importantes

**Início de uma aba.** A aba é criada sem tamanho; a sessão recebe shell, pasta, comando e
título; só quando a área ganha tamanho o processo é iniciado, já com linhas e colunas certas.

**Saída do programa.** `PtyProcess` lê blocos de 64 KiB numa memória reaproveitada, por até ~8 ms
por rodada → `TerminalEmulator::feed()` (libvterm VTermState → grade do Vox) → sinal
`contentChanged` → `TerminalView` pede o redesenho só das linhas alteradas (o Qt Quick junta tudo
num quadro). Rolar a tela gira o mapa de linhas; a linha que sai pelo topo vai direto para o
histórico. O desenho usa glifos pré-calculados por estilo de fonte. Detalhes e medições em
`docs/DESEMPENHO.md`.

**Fechar.** Destruir a aba destrói a sessão; o `PtyProcess` manda SIGHUP ao grupo do shell e ao
do programa em primeiro plano, fecha o PTY e agenda o recolhimento. Ao sair do app, o Vox espera
até 2 s e encerra o que restar.

**"Abrir no terminal" do Fine.** O Fine inicia o terminal padrão com a pasta como diretório de
trabalho (e, para terminais que ele conhece, com uma opção). O Vox usa esse diretório herdado
quando a pasta inicial está em "De onde o Vox foi aberto" (o padrão) e também aceita
`--working-directory`. Caminhos nunca passam por shell.

## Decisões de interface (PHIG)

- A barra de título (56 px, `TitleBar`) mostra o título da sessão; com duas abas ou mais, as abas
  ocupam esse mesmo espaço. A área do terminal fica com todo o resto da janela.
- Menu principal no botão `⋯` (PHIG: opções secundárias); nova aba no `+`.
- Clique direito = menu de contexto do Vox, **exceto** quando o programa usa o mouse (aí o clique
  é do programa; Shift+clique direito abre o menu).
- Diferenças em relação aos atalhos do PHIG, por ser um terminal: Ctrl+X/A/F/W/Q e Esc **não**
  são do Vox (são do shell). Copiar, colar e localizar usam Ctrl+Shift, como em todo terminal Linux.
  Desde a 0.1.3, com a opção "como no Windows" (padrão), Ctrl+C copia quando há seleção (sem
  seleção, continua interrompendo) e Ctrl+V cola fora dos programas de tela cheia.
