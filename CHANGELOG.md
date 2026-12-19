# Changelog

## 0.1.0 — 19/12/2026

Primeira versão do Vox, o terminal do Perspicio OS.

### Terminal
- Emulação com a libvterm 0.3 (MIT): sequências ANSI/VT (xterm), 16 e 256 cores, cor real,
  UTF-8 e Unicode (caracteres largos e combinados), tela alternativa, mouse (X10/SGR), colagem
  protegida, modos de teclado da aplicação, reorganização das linhas ao redimensionar.
- Um pseudoterminal e um processo por aba (fork + execvp, sem shell intermediário). Funciona com
  Bash, Zsh e Fish; testado com nano, vim, top, htop, less, tmux e sudo.
- Histórico de saída configurável (padrão 10 000 linhas, só na memória).
- Linhas de caixa e blocos (tmux, htop, mc) desenhados sem falhas entre as linhas.
- `TERM=xterm-256color`, `COLORTERM=truecolor`.

### Interface (Perspicio UI 0.1)
- Janela Liquid Glass; barra compacta com título dinâmico, nova aba e menu `⋯`.
- Abas que só aparecem com duas ou mais, dentro da barra: fechar, alternar, arrastar para
  reordenar, clique duplo para renomear.
- Menu de contexto, menu principal, pesquisa, "Sobre o Vox", várias janelas num só processo.
- Configurações: Aparência (tema, opacidade, desfoque, fonte, tamanho, esquema de cores,
  cursor), Comportamento (shell, pasta inicial, novas abas, histórico, confirmações, área de
  transferência) e Atalhos (personalizáveis, com proteção das teclas do shell).
- Esquemas de cores: Perspicio (claro/escuro), Tango, Solarized escuro e claro.

### Segurança e privacidade
- Sem rede, telemetria, anúncios ou registro de comandos.
- Confirmação ao colar várias linhas ou caracteres de controle (que são removidos).
- OSC 52: escrever na área de transferência só com autorização; ler, nunca.
- Confirmação ao fechar aba ou janela com programa em execução; SIGHUP e recolhimento dos
  processos ao fechar.
- Recusa abrir como root (`--allow-root` para forçar).

### Sistema
- `vox --working-directory`, `-e`, `-T/--title`, `--hold`, `--help`, `--version`.
- `.desktop` (TerminalEmulator, chaves do xdg-terminal-exec), AppStream, manual `vox.1`,
  ícone oficial (SVG e PNG de 16 a 256).
- Pacote Debian com alternativa `x-terminal-emulator` de prioridade baixa: não muda o terminal
  padrão nem remove o Konsole.
- Licença MIT.
