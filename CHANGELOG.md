# Changelog

## 0.1.2 — 2026-12-23

- Automated Debian builds and cryptographically verified build provenance.

## 0.1.1 — 19/12/2026

Versão de desempenho. A interface, a aparência e as funções são as mesmas da 0.1.0 (comparação
pixel a pixel: idênticas). Detalhes e medições em `docs/DESEMPENHO.md`.

### Desempenho
- Tela própria sobre o VTermState da libvterm, no lugar do VTermScreen: rolar não copia mais a
  tela inteira a cada linha, e as linhas vão para o histórico sem serem relidas célula a célula.
  `seq 1 2000000` no aplicativo: de 12,7 s para 0,77 s no ambiente de testes. Só a emulação:
  de 5,8–10,3 s para 0,3 s, sem depender mais do tamanho da janela.
- Desenho só das linhas que mudaram, com glifos pré-calculados (QRawFont/QGlyphRun); o cursor
  piscando redesenha só a linha dele. Um quadro inteiro ficou de 1,5 a 2,5 vezes mais rápido.
- Leitura do PTY com memória reaproveitada, sem cópia, e com limite de ~8 ms por rodada para o
  teclado continuar respondendo (Ctrl+C em 12–18 ms durante uma inundação de saída).
- Memória igual ou um pouco menor; o histórico configurado continua inteiro.

### Correções
- Redimensionar não parte mais a linha lógica que começa no histórico e continua na tela, e as
  linhas trazidas de volta do histórico são reorganizadas, em vez de cortadas. Nenhum texto se
  perde.
- Caracteres largos (CJK, emoji) não são mais partidos entre duas linhas ao reorganizar.
- Copiar uma linha em que um caractere largo pulou para a linha de baixo não insere mais um
  espaço a mais.
- Escrever em cima de meio caractere largo apaga a outra metade (como no xterm).

### Desenvolvimento
- `voxbench` (opcional, `-DVOX_BUILD_BENCH=ON`): mede emulação, desenho e salva imagens de
  referência.
- `tst_screen_oracle`: compara a tela do Vox com a da libvterm célula por célula (cenários fixos
  e sequências aleatórias) e testa que redimensionar nunca perde texto.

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
