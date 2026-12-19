# Vox e o Perspicio UI 0.1.0

O Vox não altera o Perspicio UI e não leva cópia dele: depende do pacote
`qml6-module-perspicio-ui (>= 0.1.0), (<< 0.2~)` e usa `import Perspicio.UI`.
Cores, raios, medidas, fontes e animações vêm do `Theme`; nenhum valor visual foi inventado.

## Componentes da biblioteca usados

`Theme`, `GlassWindow`, `TitleBar` (com `WindowControls`), `ToolbarButton`, `PillButton`,
`SearchField`, `GlassTextField`, `GlassSlider`, `GlassMenu`, `GlassMenuItem`,
`GlassMenuSeparator`, `ConfirmDialog`, `TextInputDialog`, `AboutDialog`, `Toast`, `GlassPanel`,
`Separator`, `Sidebar`, `SidebarItem`, `FocusRing` (indiretamente).

## Componentes próprios do Vox (feitos só com o `Theme`)

| Componente | Por que existe | Candidato à biblioteca? |
|---|---|---|
| `TerminalView` (C++) | a área do terminal; específica do app, como a grade do Fine | não |
| `TabStrip.qml` | abas dentro da barra de título (34 px de altura, raio 10, atual = `selected`) | **sim**, se outros apps tiverem abas |
| Indicador de rolagem (em `TerminalTab.qml`) | barra fina do histórico, aparece ao rolar | talvez |
| `OptionSelector.qml` | escolher uma opção: `PillButton` + `GlassMenu` com ✓ na atual | **sim** ("seletor") |
| `NumberStepper.qml` | número com − e + (`ToolbarButton`) | **sim** |
| `SettingRow.qml` | linha de configuração (nome, explicação, controle) | **sim**, para futuras telas de configurações |
| `SettingSwitch.qml` | botão liga/desliga | **é a proposta `ProposalSwitch` da Gallery**, ainda não aprovada; copiada no Vox de forma provisória |

## Pedidos para uma próxima versão da biblioteca (precisam da sua aprovação)

1. **Aprovar o botão liga/desliga** (`ProposalSwitch`) e incluir no módulo. O Vox então apaga
   `qml/controls/SettingSwitch.qml` e passa a usar o da biblioteca.
2. **Seletor de opção, contador numérico e linha de configuração** (acima), para o Vox e as
   configurações do sistema terem a mesma cara.
3. **`GlassWindow.blurEnabled`**: hoje não dá para desligar o desfoque de uma janela. O Vox
   simula "desfoque desligado" com `Theme.reduceTransparency` (fundo a 95%, o desfoque fica quase
   invisível). Com a propriedade, o pedido ao KWin seria cancelado de verdade.
4. **Ordem dos sinais do `ConfirmDialog`**: ele chama `close()` antes de emitir `confirmed()`;
   como o `closed` do Popup sai na hora, quem limpa dados em `onClosed` perde o que ia usar em
   `onConfirmed`. Sugestão: emitir `confirmed()` antes de fechar, ou documentar.
5. **`Toast` com texto longo**: o texto é cortado com reticências. Para mensagens de erro um
   pouco maiores, permitir duas linhas.
6. **Ícone de fechar (×)** nas abas e na pesquisa: não está na lista de glifos do PHIG §6; o Vox o
   usa. Sugestão: incluir no PHIG (ou no futuro conjunto de ícones SVG).
7. **`Theme.blur` global** (limitação já documentada): o Vox abre várias janelas no mesmo
   processo; como todas pedem o mesmo desfoque ao KWin, na prática não há diferença.
