# Relatório de testes — Vox

Só está marcado como aprovado o que foi **executado de verdade**.

## Vox 0.1.3 (28/12/2026)

Mesmo ambiente da 0.1.1 (abaixo), com um barramento D-Bus de sessão para o usuário de teste e um
serviço de notificações falso (só registra o que recebe e "clica" no aviso depois de 3 s).

### Testes automáticos — `ctest`: 8 suítes, 204 casos, 0 falhas (3 rodadas seguidas)

| Suíte | Casos | Novo na 0.1.3 |
|---|---|---|
| `tst_emulator` | 20 | — |
| `tst_input` | 44 | Ctrl+C/Ctrl+V (12 combinações: com e sem seleção, tela cheia, opção desligada, Ctrl+Shift, Ctrl+Alt); Ctrl+C sem seleção ainda manda ETX; aspas para o shell (12 casos) e conferência num `/bin/sh` de verdade (nomes com `$(…)`, crase e `;` voltam iguais e nada é executado); texto do arrastar |
| `tst_pty` | 11 | — |
| `tst_settings` | 15 | padrões, persistência e valores inválidos das três opções novas |
| `tst_screen_oracle` | 52 | — |
| `tst_links` (novo) | 38 | endereços (14 casos: pontuação, parênteses, aspas, www, mailto, esquemas recusados); caminhos (11 casos: ls, aspas, `arquivo:12:5`, `~`, `--prefix=`); só existentes; regras para abrir (executável e .desktop → pasta; arquivos de outra máquina, javascript:, data:, ssh:… recusados); texto × endereço de links do programa; OSC 8 no emulador (marcação, mesmo endereço, histórico, reorganização ao redimensionar, apagar/sobrescrever/reiniciar, endereços grandes ou com controles); tempo do comando; **um shell de verdade** rodando `sleep 3` gera o aviso só com "sleep", e `sleep 2` abaixo do limite ou com a opção desligada não gera |
| `tst_view` (novo) | 17 | a área do terminal de verdade numa janela fora da tela, ligada ao `cat` num PTY: Ctrl+C copia e não interrompe; Ctrl+V cola; no modo tela cheia Ctrl+V vai para o programa; opção desligada; Ctrl+clique em endereço, endereço quebrado em duas linhas, arquivo existente (e não no inexistente), link do programa; links desligados; arrastar caminhos; evento de soltar com copiar; arraste só de "mover" recusado; nome inseguro recusado; texto com várias linhas pergunta; Ctrl+C sem seleção encerra o `cat` |
| `tst_notifier` (novo) | 7 | sem serviço não avisa; o aviso leva só o título e o texto dados (e duas dicas de aparência); clicar entrega a aba e o token de ativação; avisos de outros programas, avisos fechados e abas já fechadas são ignorados |

### Aplicativo (X virtual, usuário comum, xdotool)

| Teste | Resultado |
|---|---|
| Ctrl+C com seleção → área de transferência; Ctrl+V cola no prompt; Ctrl+C sem seleção interrompe `sleep 30` | ✓ |
| Ctrl com o mouse em cima de um endereço e de `~/notas.txt` | ✓ sublinhado na cor de destaque, cursor de mão |
| Ctrl+clique no endereço e no arquivo | ✓ `xdg-open https://…` e `xdg-open file:///home/ana/notas.txt` (um `xdg-open` falso registrou as chamadas) |
| Ctrl+clique em "clique aqui" (OSC 8 para outro endereço) | ✓ pergunta "Abrir este endereço?" mostrando o endereço real; abre só depois de "Abrir" |
| Ctrl+clique em `instalar.sh` (executável) | ✓ abre a pasta, com o aviso "Por segurança…"; o script não roda |
| Clique direito em cima de um link | ✓ "Abrir link" e "Copiar endereço do link" no topo do menu |
| `sleep 12` na aba 1 e a aba 2 à vista | ✓ aviso "Comando concluído — «sleep» terminou depois de 12 s." (app Vox, ícone vox); o clique no aviso voltou para a aba 1 |
| Arrastar `Meus Documentos` e `notas.txt` de outro aplicativo (copiar ou mover) | ✓ `'/home/ana/Meus Documentos' /home/ana/notas.txt ` no prompt; a origem recebeu "copiar"; os arquivos continuam no lugar |
| Arrastar de uma origem que só permite "mover" | ✓ recusado, nada colado, arquivo intacto |
| Configurações → Comportamento | ✓ "Teclado e mouse" e "Avisos" com os controles já usados no Vox (SettingSwitch, OptionSelector) |
| Visual do terminal (7 cenas) comparado com a 0.1.1, pixel a pixel | ✓ 0 pixels diferentes |
| Emulação (`seq`, callgrind) | +3,3% de instruções em relação à 0.1.1 (a verificação de link por letra); dentro do ruído no tempo medido |

### Não testado nesta versão (limitações do ambiente)

- KDE Plasma de verdade: o aviso foi testado com um serviço falso no padrão freedesktop (o mesmo
  que o Plasma usa), não com o Plasma. Trazer a janela para frente no Wayland usa o token de
  ativação do aviso (`XDG_ACTIVATION_TOKEN`); isso só pode ser conferido no Dell.
- O Fine de verdade como origem do arraste: foi usado um aplicativo Qt de teste que oferece
  copiar+mover (ou só mover), como gerenciadores de arquivos fazem.
- Navegador e aplicativos padrão: os links foram verificados até a chamada do `xdg-open`.

---

## Vox 0.1.1 (19/12/2026)

Mesmo ambiente da 0.1.0 (abaixo), com a tela virtual em **1366×768**, como no Dell Latitude
3400. Medições de desempenho em `docs/DESEMPENHO.md`.

### Testes automáticos — `ctest`: 5 suítes, 114 casos, 0 falhas

| Suíte | Casos | Observação |
|---|---|---|
| `tst_emulator` | 20 | os mesmos da 0.1.0, todos passando com a tela nova |
| `tst_input` | 17 | sem mudança |
| `tst_pty` | 11 | sem mudança |
| `tst_settings` | 14 | sem mudança |
| `tst_screen_oracle` (novo) | 52 | compara a tela do Vox com a da libvterm (VTermScreen) célula por célula: rolagem com histórico, quebra de linha e caracteres largos, regiões de rolagem e edição (inserir/apagar linhas e caracteres), tela alternativa, apagamento seletivo e com cor de fundo, 12 sequências aleatórias com milhares de comandos (enviadas em pedaços de tamanhos variados); redimensionar sem perder texto (60 linhas e 8 tamanhos; prompt com linhas vazias embaixo; 30 sequências aleatórias de 25 tamanhos com acentos, CJK e espaços na borda); marcação da sobra na borda |

### Visual: 0.1.0 × 0.1.1, pixel a pixel

7 cenas desenhadas pelas duas versões (`voxbench snap`): atributos nos temas escuro, claro e
Solarized, `seq`, linhas coloridas, Unicode e linhas de caixa, tela do htop. **0 pixels
diferentes em todas.** Barra, abas, menus, vidro e transparência são o mesmo QML da 0.1.0 (nenhum
arquivo QML foi alterado).

### Aplicativo (X virtual, usuário comum, xdotool)

| Teste | Resultado |
|---|---|
| `time seq 1 2000000` (0.1.0 × 0.1.1, 4 e 7 repetições) | 12,7 s × 0,77 s; a última tela mostra `2000000` e o prompt |
| Atributos, cores, CJK, emoji, acentos | ✓ |
| Estreitar e alargar a janela com linhas longas, CJK e prompt | ✓ texto reorganizado nos dois sentidos, sem perdas nem repetições (**um defeito da 0.1.1 em desenvolvimento foi encontrado aqui e corrigido**: ao redimensionar, parte da tela ficava com o desenho antigo; veja abaixo) |
| htop, vim (com realce de sintaxe), tmux com duas divisões (`seq` numa, `top` na outra), saída do tmux | ✓ tela alternativa restaurada |
| Histórico: 50 mil linhas e Shift+PgUp | ✓ |
| Seleção com o mouse numa linha quebrada com CJK + Ctrl+Shift+C | ✓ texto copiado numa linha só, sem espaço a mais |
| Ctrl+C durante inundação de saída (3 vezes) | ✓ 12, 17 e 18 ms até o programa receber SIGINT; o prompt volta |
| Memória (1 aba, 10 mil linhas, histórico cheio, 3 abas), abertura, CPU ociosa | ✓ igual ou menor que na 0.1.0 (tabela em `docs/DESEMPENHO.md`) |

**Defeito encontrado e corrigido durante os testes.** Com o redesenho parcial novo, ao
redimensionar, a parte de cima da tela às vezes continuava com o desenho antigo. Causa: no
`QQuickPaintedItem`, um `update()` (tudo) seguido, no mesmo quadro, de um `update(retângulo)`
(o shell redesenhando o prompt) reduz a área a redesenhar só ao retângulo. Agora todo redesenho
completo passa o retângulo inteiro explicitamente (`TerminalView::updateAll()`).

### Não testado nesta versão (limitações do ambiente)

- O Dell Latitude 3400, KWin, Wayland, desfoque real e GPU: os números de desempenho são do
  contêiner e precisam ser confirmados no Dell (instruções em `docs/DESEMPENHO.md`, seção 6).
- O Konsole (não disponível aqui): a comparação com ele só pode ser feita no Dell.
- Zsh, Fish, nano, less, sudo e ssh não foram repetidos nesta versão (a parte de PTY, teclado e
  QML não mudou; a tela nova foi coberta pelos testes acima).
- Pacote `.deb`: só a compilação a partir do zip foi verificada, não a instalação.

---

## Vox 0.1.0

Data: 19/12/2026.

### Ambiente usado

| Item | Usado nos testes | Alvo (Perspicio OS) |
|---|---|---|
| Sistema | Ubuntu 24.04 (contêiner de desenvolvimento, kernel 6.18) | Debian 13 |
| Qt | 6.8.4 (conda-forge; o Ubuntu 24.04 só tem Qt 6.4) | 6.8.2 |
| libvterm | 0.3.3 | 0.3.3-3 |
| Perspicio UI | 0.1.0 compilado do repositório (testes da própria biblioteca: 2/2 aprovados), **sem desfoque** (sem KF6WindowSystem) | 0.1.0 com desfoque |
| Tela | Xvfb 1280×800 (X11) + xcompmgr (transparência), **sem gerenciador de janelas**, renderização por software | KDE Plasma (KWin), Wayland e X11 |
| Usuário | comum (`ana`), sem root | — |
| Shells e programas | bash 5.2.21, zsh 5.9, fish 3.7.0, vim 9.1, nano 7.2, htop 3.3.0, top, less 590, tmux 3.4, sudo 1.9.15, OpenSSH 9.6 (só cliente) | — |

Os testes de interface foram feitos com `xdotool` (teclado e mouse de verdade no X) e capturas de
tela. Capturas em `docs/images/`.

### Testes automáticos (QtTest) — `ctest` na pasta de compilação

**62 casos aprovados, 0 falhas** (também repetidos 3 vezes seguidas sem falha).

| Suíte | Casos | Cobre |
|---|---|---|
| `tst_emulator` | 20 | UTF-8 (inclusive cortado entre leituras), 16/256 cores e RGB, atributos, caracteres largos e combinados, histórico com limite e linhas globais, histórico desligado, tela alternativa preservando o histórico, cursor pedido pelo programa e restaurado, título sem caracteres de controle, OSC 7, OSC 52 (escrita pede autorização, leitura negada), respostas a consultas do terminal, reflow ao redimensionar, extração de texto com quebras, pesquisa, "limpar tela" sem falar com o programa, desempenho (20 000 linhas em ~150 ms) |
| `tst_input` | 17 | Ctrl+C/D/Z/L/R/W/Q chegam ao programa, letras, ç, teclas mortas compostas, Alt, Enter, Backspace, Tab, Shift+Tab, Esc, setas (com Ctrl), F1/F5, Page Up, modo de cursor da aplicação, modificadores sozinhos, colagem protegida (bracketed paste), análise da colagem (várias linhas, ESC escondido, tabulação) |
| `tst_pty` | 11 | Início sem shell intermediário (argumentos com `;`, `$()` e aspas não são interpretados), falha ao iniciar, código de saída, tamanho e SIGWINCH, pasta com espaço, `&`, aspas, `$(id)`, ç e 日本, UTF-8 ida e volta, Ctrl+C pelo terminal, detecção do programa em primeiro plano e da pasta atual, fechar a aba sem deixar processos (nem zumbis), nenhum descritor do Vox vaza para o shell |
| `tst_settings` | 14 | Padrões, limites (opacidade mínima de 74%, histórico máximo), persistência, validação de atalhos (recusa Ctrl+letra, Alt+letra, tecla sozinha, repetidos), troca e restauração dos atalhos |

### Testes da lista (manuais, no ambiente acima)

| Teste | Resultado | Observação |
|---|---|---|
| Compilação | ✅ | Debug e Release; `-Wall -Wextra` sem avisos; `qmllint`: 1 aviso de estilo (acesso a id em componente embutido) |
| Instalação | ⚠️ parcial | `cmake --install` num diretório de teste: binário, .desktop, AppStream, ícones (SVG + 8 PNG) e manual nos lugares certos. **O .deb não foi gerado** (veja limitações) |
| .desktop e AppStream | ✅ | `desktop-file-validate` e `appstreamcli validate` sem erros |
| Inicialização | ✅ | Janela visível em ~130 ms (Release) |
| Carregamento do Perspicio UI | ✅ | Janela, barra, menus, diálogos, Toast, Sidebar, seletor e campos |
| Execução de comandos | ✅ | |
| Bash, Zsh, Fish | ✅ | Os três como shell da aba (`-e zsh`, `-e fish`); cores e realce do fish corretos |
| Aplicativos interativos | ✅ | vim (realce, números, tela alternativa), nano, top, htop, less (com busca), tmux (painéis divididos), sudo (pede a senha sem mostrar) |
| SSH | ⚠️ parcial | O cliente roda e mostra erros e avisos normalmente; **não havia servidor SSH** para uma sessão completa |
| Cores ANSI e True Color | ✅ | 16, 256 e degradê RGB; negrito, itálico, sublinhado, riscado, reverso |
| Unicode | ✅ | Acentos, CJK (largura dupla), combinação, emoji (monocromático com a fonte do ambiente), linhas de caixa desenhadas sem falhas |
| Redimensionamento | ✅ | `stty size` e `tput` corretos; reflow; tmux reorganiza |
| Histórico de saída | ✅ | Roda do mouse, Shift+Page Up, indicador de rolagem, limite de linhas |
| Múltiplas abas | ✅ | Criar, alternar (Ctrl+Page Up/Down), fechar, renomear (clique duplo), reordenar (arrastar), nova aba na pasta da aba atual |
| Múltiplas janelas | ✅ | Ctrl+Shift+N; um só processo; fechar uma não afeta a outra |
| Encerramento de sessões | ✅ | Confirmação com programa rodando (aba e janela); depois de fechar, nenhum processo do usuário nem zumbi |
| Copiar e colar | ✅ | Seleção com o mouse, palavra e linha, Ctrl+Shift+C/V, seleção primária (botão do meio), confirmação de várias linhas, remoção de caracteres de controle, colagem protegida no bash |
| OSC 52 (área de transferência) | ✅ | Pergunta antes; "Permitir" copia, "Bloquear" não |
| Atalhos de teclado | ✅ | Todos da tabela, exceto F11 (abaixo); gravação de atalho nas configurações, recusa de Ctrl+T |
| Tela cheia (F11) | ⚠️ não verificável | Sem gerenciador de janelas, o X ignora o pedido de tela cheia. Mesmo código do Iris (`showFullScreen`) |
| Mouse nos programas | ✅ | Cliques, botão direito e roda chegam ao programa no modo SGR |
| Pesquisa | ✅ | Destaque de todas as ocorrências e da atual, para cima e para baixo, "Nada encontrado" |
| Configurações | ✅ | As três páginas; todas as opções gravam e valem na hora |
| Persistência de preferências | ✅ | `~/.config/Perspicio/Vox.conf` (respeita `$XDG_CONFIG_HOME`) |
| Temas claro e escuro | ✅ | Claro, escuro, "igual ao sistema"; Solarized escuro troca o tema da janela junto |
| Transparência | ✅ | Com compositor (xcompmgr), 74% a 100% |
| Desfoque | ❌ não testado | Depende do KWin; não existe neste ambiente |
| X11 | ✅ | Xvfb |
| Wayland | ❌ não testado | Não havia compositor Wayland. O Vox não usa nada específico de X11; mover/redimensionar e desfoque são do Perspicio UI, já usado no Fine e no Iris no Wayland |
| Abertura em pasta específica | ✅ | `--working-directory` e pasta herdada (caminho usado pelo Fine via `x-terminal-emulator`) |
| Caminhos com caracteres especiais | ✅ | `Pasta com espaço & 'aspas' $(id) ção 日本` |
| `-e`, `-T`, `--hold`, `--help`, `--version` | ✅ | Argumentos com espaços preservados; comando inexistente mostra erro na aba; ajuda e versão sem tela |
| Recusa como root | ✅ | Mensagem e saída com código 1; `--allow-root` libera |
| Grandes volumes de saída | ✅ | `seq 1 2000000` em 9,0 s e 40 MB de texto em 5,0 s (com interface); a janela continua respondendo e **Ctrl+C interrompe em menos de 0,3 s** |
| Consumo de memória | ✅ | ~66 MB com 1 aba, ~73 MB com 3 abas, +2 MB com 10 000 linhas de histórico; volta a ~69 MB ao fechar abas (Release, renderização por software) |
| Encerramento e limpeza de processos | ✅ | Ver "Encerramento de sessões" e `tst_pty` |
| Teclas mortas / método de entrada (teclado ABNT2) | ⚠️ parcial | Coberto no teste automático (texto já composto); não deu para simular um método de entrada no Xvfb |

### Limitações do ambiente de desenvolvimento

1. **Sem Debian 13**: o servidor de pacotes do Debian não estava acessível daqui e o Ubuntu 24.04
   tem Qt 6.4 (o Vox, como o Fine e o Iris, exige 6.7). Por isso o `vox_0.1.0_amd64.deb` **não
   foi gerado**: o `build-deb.sh` precisa rodar no seu notebook com Debian 13. Os arquivos de
   empacotamento foram revisados à mão; o `debian/rules` roda os testes automáticos durante a
   geração do pacote.
2. **Sem KDE Plasma/KWin**: desfoque, sombra, decoração e escolha do terminal padrão nas
   Configurações do sistema não foram vistos funcionando.
3. **Sem Wayland**.
4. **Sem gerenciador de janelas**: tela cheia e ativação de janelas não verificáveis.
5. **Renderização por software**: números de memória e velocidade vão mudar com OpenGL no notebook.
6. Variáveis do ambiente de teste vazaram para o shell numa primeira rodada
   (`LD_LIBRARY_PATH` do Qt de desenvolvimento) e fizeram o htop falhar; sem a variável, o htop
   funcionou. No Debian isso não acontece.

### Limitações conhecidas do Vox 0.1.0

- Saídas gigantes com linhas muito curtas são mais lentas que no Konsole (limite da libvterm, veja
  `docs/MOTOR.md`). A interface continua respondendo. *(Resolvido na 0.1.1: veja
  `docs/DESEMPENHO.md`.)*
- Sem imagens no terminal (sixel), sem links clicáveis (OSC 8), sem texto "fraco" (SGR 2).
- Emoji aparecem com a fonte de emoji do sistema, um a um (sem ligaduras de emoji compostos).
- "Desfoque desligado" deixa o fundo a 95% em vez de cancelar o desfoque (falta uma opção no
  Perspicio UI; veja `docs/PERSPICIO-UI.md`).
- `vox -e "a; b"` (num argumento só) não executa dois comandos: o Vox nunca usa shell para
  interpretar `-e`. Use `vox -e bash -c "a; b"`.
- Textos fixos do Qt na ajuda da linha de comando (`Usage`, `Options`) aparecem em inglês se as
  traduções do Qt não estiverem instaladas.
- Interface só em português nesta versão (os textos já usam `qsTr`, prontos para tradução).
- Cada `vox` chamado de fora (menu, Fine) abre um processo novo; dentro do Vox, "Nova janela"
  usa o mesmo processo.
- Programas iniciados com `nohup`/`disown` continuam rodando depois de fechar a aba (de propósito,
  como em qualquer terminal); no Bash, os outros jobs em segundo plano recebem SIGHUP.
