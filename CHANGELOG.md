# Changelog

## 0.1.3 — 29/12/2026

Facilidades para quem vem do Windows. A aparência aprovada não mudou: só entraram três opções nas
Configurações, dois itens no menu de contexto e uma pergunta antes de abrir certos links, todos
com componentes do Perspicio UI que o Vox já usava.

### Novidades
- **Ctrl+C e Ctrl+V como no Windows** (ligado por padrão, desligável em Comportamento). Com texto
  selecionado, Ctrl+C copia e tira a seleção; sem seleção, interrompe o programa, como sempre.
  Ctrl+V cola, exceto em programas de tela cheia (vim, nano, less, htop), que usam a tecla.
  Ctrl+Shift+C e Ctrl+Shift+V continuam funcionando.
- **Links clicáveis com Ctrl+clique**: endereços da web (http, https, ftp, mailto, www.),
  arquivos e pastas que aparecem na saída (inclusive nomes do `ls`, `arquivo.cpp:12:5` de
  compiladores e caminhos com `~`), e links criados pelos programas (OSC 8, como em
  `ls --hyperlink`). Com Ctrl e o mouse em cima, o link fica sublinhado na cor de destaque. O menu
  de contexto ganhou "Abrir link" e "Copiar endereço do link".
  - Segurança: nada é executado. Programas e atalhos `.desktop` abrem a pasta onde estão.
    Só http, https, ftp, mailto e arquivos desta máquina são aceitos. Quando um programa mostra um
    texto e o link leva a outro endereço, o Vox mostra o endereço real e pergunta antes de abrir.
- **Arrastar arquivos e pastas** (do Fine ou de outro gerenciador) para o terminal cola os caminhos
  prontos para o shell, entre aspas quando precisa. O Vox nunca aceita "mover" (o original não é
  apagado). Nomes com quebra de linha ou caracteres de controle não são colados. Texto arrastado
  segue as regras de colar (pergunta antes de várias linhas).
- **Aviso quando um comando demorado termina** numa aba que não está à vista (outra aba, ou a
  janela no fundo): notificação do sistema com o nome do programa e o tempo. Clicar no aviso
  mostra a aba. Opções: nunca, 10 s (padrão), 30 s, 1 min ou 5 min.

### Segurança
- A pergunta "Abrir este endereço?" mostra o texto do link como ele é, mesmo com `%1`, `%2` ou
  marcas HTML, que poderiam atrapalhar a leitura do endereço real.

### Privacidade
- O aviso nunca leva o comando digitado nem os argumentos; só o nome do programa e o tempo.
- Nada sai do computador: os links são procurados no texto da tela, na hora; o aviso vai para o
  serviço de notificações da própria sessão (D-Bus local). Nada é guardado.

### Desenvolvimento
- Novos testes: `tst_links` (endereços, caminhos, regras para abrir, OSC 8, aviso com um shell de
  verdade), `tst_view` (a área do terminal numa janela fora da tela, ligada a um programa num PTY:
  teclas, Ctrl+clique, arrastar), `tst_notifier` (aviso num barramento D-Bus particular com um
  serviço falso) e casos novos em `tst_input` e `tst_settings`.
- Nova dependência de compilação e execução: Qt D-Bus (já faz parte do `qt6-base`).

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
