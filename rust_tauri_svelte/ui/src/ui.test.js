// So o que nao tem como executar sem navegador: valores de CSS do App.svelte e do Grid.svelte (o jsdom nao calcula
// layout), textos dos catalogos de idioma e duas regras do main.rs (atributo de comando e travas). Todo comportamento
// (clicar, digitar, abrir, salvar, sair, Enter, cancelar, habilitar/desabilitar, textos na tela) esta em app.spec.js, que
// monta a tela de verdade, e no backend em src/backend/tests.rs.
import assert from 'node:assert/strict';
import { readdirSync, readFileSync } from 'node:fs';
import { test } from 'node:test';
import en from './i18n/en.js';
import CATALOG_ES from './i18n/es.js';
import CATALOG_PT from './i18n/pt-BR.js';

// checkout do Windows (core.autocrlf) traz CRLF; as regex usam \n
const source = (file) => readFileSync(new URL(file, import.meta.url), 'utf8').replace(/\r\n/g, '\n');
// o app.css volta com os 2 espacos do <style> de onde saiu (as regras abaixo conferem as linhas com eles)
const css = (file) => (file.endsWith('.css') ? `\n${source(file).replace(/^(?=.)/gm, '  ')}` : source(file).match(/<style>([\s\S]*)<\/style>/)[1]);
// o CSS que era do App.svelte: hoje no App, nos componentes que sairam dele e no app.css (onda 4)
const APP_CSS = ['./App.svelte', './Menu.svelte', './TopBar.svelte', './Dialogs.svelte', './Sidebar.svelte', './StatusBar.svelte', './SqlTab.svelte', './TermsTab.svelte', './DataTab.svelte', './RowLimit.svelte', './app.css'];
const appCss = () => APP_CSS.map(css).join('\n');
const rule = (text, sel) => text.match(new RegExp(`\\n {2}${sel.replace(/[.[\]()']/g, '\\$&')} \\{([^}]*)\\}`))[1];

// ---------- CSS ----------

// padrao dos dialogos 01/12 (TA-A10, TA-A11, TA-D3): o Sobre do tamanho do conteudo (sem os 648 px fixos); o Copiar do
// aviso sem padding proprio (29 px, como os outros botoes); o tipo fora do Colunas
test('About as wide as its content, Copy without its own padding, Columns without the type', () => {
  const dialogs = css('./Dialogs.svelte');
  assert.match(rule(dialogs, 'dialog.about'), /width: max-content;/);
  assert.doesNotMatch(rule(dialogs, 'dialog.about'), /648px/);
  assert.doesNotMatch(rule(dialogs, 'dialog.x11 .command button'), /padding/);
  assert.doesNotMatch(dialogs, /column-list small/);
});

// padrao dos dialogos 01/12 (decisao 14, TA-A8, TA-A9): Preferencias da aba com minimo de 340 px, as de Configuracoes
// com 460 (a caixa inteira); as duas paginas no mesmo lugar (grid), a inativa invisivel: a caixa nao muda ao trocar a
// aba; as abas sem estilo proprio (as da janela, so sem a margem dos botoes de dialogo)
test('Preferences: 340 and 460 px minimum, the same size on both tabs, the window tabs', () => {
  const dialogs = css('./Dialogs.svelte');
  assert.match(rule(dialogs, 'dialog.prefs'), /box-sizing: border-box;\s*min-width: 340px;/);
  assert.match(rule(dialogs, 'dialog.prefs.settings'), /min-width: 460px;/);
  assert.match(rule(dialogs, '.pref-pages'), /display: grid;/);
  assert.match(rule(dialogs, '.pref-pages > .pref-page'), /grid-area: 1 \/ 1;/);
  assert.match(rule(dialogs, '.pref-page.inactive'), /visibility: hidden;/);
  assert.equal(rule(dialogs, 'dialog.prefs .tabs button').trim(), 'margin: 0;');
  assert.doesNotMatch(dialogs, /dialog\.prefs \.tabs button\.active|inset 0 -2px/);
});

// padrao dos dialogos 01/12 (TA-A7): o progresso cresce com o texto, de 460 px; dono 17/12: com o texto mais largo do
// trabalho (nao muda com cada tabela) e ate 640 px de texto, nomes em variaveis; o Cancelar a direita, numa linha de botoes
test('the progress box grows with its text from 460 px', () => {
  const dialogs = css('./Dialogs.svelte');
  const box = rule(dialogs, 'dialog.progress');
  for (const decl of ['width: max-content;', '--progress-min: 460px;', 'min-width: var(--progress-min);', '--progress-max: 640px;', 'max-width: min(var(--progress-max), calc(100vw - 74px));']) assert.ok(box.includes(decl), decl);
  assert.doesNotMatch(box, /\n\s*width: 460px/);
  assert.match(rule(dialogs, 'dialog.progress .actions'), /justify-content: flex-end;/);
});

// padrao dos dialogos 01/12 (decisao 7): a mensagem da barra de baixo em UMA linha, cortada no fim com "…"; o texto
// inteiro fica na dica (title, app.spec.js) e no log
test('the status bar message is one line cut with an ellipsis', () => {
  const message = rule(css('./StatusBar.svelte'), '.statusbar .message');
  for (const decl of ['min-width: 0;', 'overflow: hidden;', 'text-overflow: ellipsis;', 'white-space: nowrap;']) assert.ok(message.includes(decl), decl);
  assert.doesNotMatch(message, /overflow-wrap|white-space: normal/);
});

// item 27 e dono 26/11: os botoes de uma caixa nao encolhem e a caixa da pergunta cresce ate a linha deles (3 botoes de
// 206 px nao cabiam nos 460 px); o botao padrao com o foco tem contorno
test('dialog buttons never shrink and the question box grows to fit them', () => {
  const app = appCss();
  assert.match(app, /\n {2}dialog \.actions button \{\s*flex-shrink: 0;/);
  // padrao dos dialogos 01/12 (TA-D1): a caixa da pergunta cresce ate caber a linha de botoes, nunca passa da janela, e a
  // linha quebra (o que nao cabe desce alinhado a direita): o Cancelar nunca sai da caixa
  // o texto quebra em 460 px (como o Python, PY-D1): so a linha de botoes alarga a caixa; 460 px de conteudo no minimo
  // (content-box: + 48 de margem + 2 de borda = 32 px de folga ate a janela)
  // decisao 15 do padrao (01/12): 20 px de margem nas 4 bordas, os botoes a 20 px do canto de baixo a direita
  assert.match(rule(css('./Dialogs.svelte'), 'dialog') + rule(css('./SqlTab.svelte'), '.sql textarea'), /--dialog-edge: 20px;[^]*padding: var\(--dialog-edge\);[^]*min-height: 90px;/); // e a caixa do SQL: 90 + 2 x 4 + 2 = 100 px nas 4 (19 x 1); a margem com nome (pedido 108: a faixa a usa)
  assert.match(app, /\n {2}dialog\.ask \{\s*position: relative;\s*width: max-content;\s*min-width: 460px;\s*max-width: calc\(100vw - 74px\);\s*\}/);
  assert.match(app, /\n {2}dialog\.ask p \{\s*max-width: 460px;\s*margin-top: 6px;\s*\}/);
  assert.match(app, /\n {2}dialog\.ask \.actions \{\s*flex-wrap: wrap;\s*justify-content: flex-end;\s*margin-top: 14px;/);
  // em toda caixa (padrao dos dialogos, decisao 3: o botao padrao aparece pelo foco, sem cor de destaque); dono 14/12:
  // sem anel, so a propria borda mais forte, no botao com o foco (o Tab a leva, como no Go e no Zig; o x e as abas nao)
  assert.match(app, /\n {2}dialog button:not\(\.dialog-x\):not\(\[role='tab'\]\):focus \{\s*outline: none;\s*border-color: var\(--muted\);/);
});

// padrao item 1: caminho longo mostra o fim (o comeco sai com "..."); o campo fica transparente sob a vista
test('the path view shows the end of a long path', () => {
  const app = appCss();
  assert.match(rule(app, '.path-view'), /direction: rtl;[\s\S]*text-overflow: ellipsis;[\s\S]*white-space: nowrap;/);
  assert.match(app, /\.path input\.elided \{\s*color: transparent;/);
});

// colunas quase so de NULL pareciam transparentes: celula de dado nao pode ter opacity nem cor apagada
test('grid cells, NULL included, keep full contrast', () => {
  const grid = css('./Grid.svelte');
  const rules = [...grid.matchAll(/([^{}]+)\{([^}]*)\}/g)].map(([, sel, body]) => [sel.replace(/\/\*[\s\S]*?\*\//g, '').trim(), body]);
  const cellRules = rules.filter(([sel]) => /(^|[\s,])(td|\.null|tbody)/.test(sel));
  assert.ok(cellRules.some(([sel]) => sel === 'td'), 'regra td'); // a frase da grade sem linhas nao e celula (1.5.11)
  for (const [sel, body] of cellRules) {
    assert.doesNotMatch(body, /opacity|var\(--muted\)|filter|mask/, sel);
  }
  // o cabecalho fixo fica por cima das celulas que rolam por baixo dele
  const th = rules.find(([sel]) => sel === 'th')[1];
  assert.match(th, /z-index:\s*1/);
  // cabecalho inteiro: a coluna cresce ate caber nome e valores, sem limite nem reticencias
  assert.match(th, /white-space:\s*nowrap/);
  for (const [sel, body] of rules.filter(([sel]) => /^(th|td)\b/.test(sel))) {
    assert.doesNotMatch(body, /max-width|text-overflow|overflow:\s*hidden/, sel);
  }
});

// decisao 5 e secao 18 e: uma letra so, Segoe UI 14 px, no body; o resto herda (nada de 11/12/15 px nem de monospace)
test('one font, Segoe UI: sizes only from the App.svelte variables (text 14, tabs 15, row numbers 13; owner 10/12)', () => {
  for (const file of [...APP_CSS, './Grid.svelte']) {
    const text = css(file);
    assert.doesNotMatch(text, /(?<!-)font-size: (?!inherit|var\(--font-size)/, file);
    assert.doesNotMatch(text, /monospace|Consolas|font-family: (?!inherit)/, file);
  }
  assert.doesNotMatch(css('./Grid.svelte'), /font(-size)?:\s*[\d.]/); // nada menor na grade
  const app = source('./App.svelte');
  assert.match(app, /--font-size: 14px; --font-size-tab: 15px; --font-size-small: 13px;[^]*:global\(body\) \{[^}]*font: var\(--font-size\)\/1\.4 'Segoe UI'/);
  assert.equal(APP_CSS.map(source).join('').split('font: var(--font-size)/').length - 1, 1); // a letra posta num lugar so
});

// dono: colunas do Schema apertadas; a grade usa --cell-x de cada lado (5 px, dono 10/12; o Schema passa 16 px, app.spec.js)
test('grid cell spacing comes from --cell-x, 5 px by default', () => {
  const grid = css('./Grid.svelte');
  assert.match(grid, /\n {2}th,\n {2}td \{[^}]*padding: 3px var\(--cell-x, 5px\);[^}]*line-height: 20px;/), assert.doesNotMatch(source('./Grid.svelte'), /marginBottom|ResizeObserver/); // dono 10/12: sem a regra da linha inteira, nenhuma sobra nem ajuste (oscilava, 09/12)
});

// regra do dono: ~65% da janela entre 420 e 900 px, ate 70% da altura, grade de 1 a 6 colunas, so rola na vertical,
// fonte base na lista
test('Columns dialog is proportional to the window', () => {
  const app = appCss();
  assert.match(rule(app, 'dialog.columns'), /width: clamp\(420px, 65vw, 900px\);[\s\S]*max-height: 70vh;/);
  const list = rule(app, '.column-list');
  assert.match(list, /repeat\(auto-fill, minmax\(min\(100%, max\(var\(--cell\), calc\(\(100% - 5 \* 12px\) \/ 6\)\)\), 1fr\)\)/); // dono 17/12: o vao do Go
  assert.match(list, /overflow: hidden auto;/);
  assert.match(rule(app, '.column-list label'), /font-size: inherit;/);
  // dono 17/12, Colunas pelo Go (.col-list de dialogs.css): a caixa da lista com o respiro e a borda nos 80 px; o rotulo e a caixinha
  assert.deepEqual([/box-sizing: border-box;/.test(list), /gap: 6px;[\s\S]*padding: 2px 0;/.test(rule(app, '.column-list label')), /margin: 0;/.test(rule(app, '.column-list label input'))], [true, true, true]);
});

// adendo 3: nome de tabela e de coluna sempre inteiro, sem "...": "..." so no caminho do topo; a lista rola de lado
test('table and column names are never cut with an ellipsis', () => {
  const app = appCss();
  // e na mensagem da barra de baixo (padrao dos dialogos, decisao 7: uma linha, o texto inteiro na dica e no log)
  assert.deepEqual([...app.matchAll(/([^{}]+)\{[^}]*text-overflow/g)].map((m) => m[1].replace(/\/\*[\s\S]*?\*\//g, '').trim()), ['.path-view', '.statusbar .message']);
  assert.match(app, /\.table-list \[role='option'\] \{[^}]*white-space: nowrap;/);
  assert.match(app, /\.table-list \{[^}]*overflow: auto;/);
  assert.match(app, /\.column-list label span \{[^}]*overflow-wrap: anywhere;/);
});

// padrao itens 8 e 24: a linha da aba Dados cabe a 1280 px (nada empurrado por margem automatica) e a 720 px quebra (nada
// cortado); a busca estica sem largura maxima (base 160 px, como o Go)
test('Data bar: nothing pushed by an automatic margin, it wraps and the search stretches', () => {
  const app = appCss();
  assert.doesNotMatch(app.match(/\n {2}\.table-bar \.scope \{[^}]*\}/)[0], /margin-left: auto/);
  assert.doesNotMatch(app.match(/\n {2}\.table-bar \.columns-button \{[^}]*\}/)[0], /margin-left: auto/);
  assert.match(app, /\n {2}\.table-bar \{[^}]*flex-wrap: wrap;/);
  const search = rule(app, '.table-bar .search-box'); // dono 16/12 (pedido 100): a caixa da busca leva a seta de voltar
  assert.match(search, /flex: 1 1 160px;/);
  assert.match(search, /min-width: 160px;/);
  assert.doesNotMatch(search, /max-width|400px/);
});

// BRIEF secao 13 f e revisao 30/11: nenhum botao maior que os outros numa linha das abas: o mesmo preenchimento dos
// seletores e campos, centrados; botoes e campos com 29 px (linha de 19 px + 4 px), o select com a altura dada
test('buttons in a tab row all have the same height', () => {
  const app = appCss();
  assert.match(app, /\n {2}\.table-bar \{[^}]*align-items: center;/);
  assert.match(app, /\n {2}\.table-bar button \{\s*padding: 4px 10px;\s*\}/);
  for (const sel of ['.scope button', '.table-bar .columns-button']) {
    assert.match(app.match(new RegExp(`\\n {2}${sel.replace(/\./g, '\\.')} \\{[^}]*\\}`))[0], /padding: 4px 10px;/, sel);
  }
  assert.match(app, /\n {2}:is\(input, select, button, textarea\):where\(:not\(\.grid \*, \.menu \*\)\) \{[^}]*line-height: 19px;[^}]*padding: 4px 12px;/);
  assert.match(app, /\n {2}\.limit select \{\s*height: 29px;\s*padding: 0 6px;\s*\}/);
  // dono 10/12: as setas de pagina na altura da linha de baixo (texto de 20 px + --tight), nao mais na dos botoes das abas; 1.5.11:
  // o Desmarcar todas da Pesquisa Avancada tambem, e a linha tem essa altura mesmo sem ele
  assert.match(app, /\n {2}\.table-info \{\s*--info-row: calc\(20px \+ var\(--tight\)\);[^}]*min-height: var\(--info-row\);/);
  assert.match(app, /\n {2}\.table-info button \{\s*height: var\(--info-row\);\s*padding: 0 10px;\s*\}/);
});

test('the table name above the grid is never squeezed', () => {
  const app = appCss();
  assert.match(app, /\.table-bar h2,\s*\.table-bar \.columns-button\s*\{\s*flex-shrink:\s*0;/);
  assert.doesNotMatch(app, /h2[^{]*\{[^}]*(text-overflow|overflow:\s*hidden)/);
});

// secao 22 (mockup v8): os px, os mesmos nas 4 (termos 170, nao encontrados 110, com a borda); a aba rola quando nao
// cabe; linha tenue; o resultado sem moldura; o Copiar dos nao encontrados a direita; o menu do Exportar... abre para cima
test('Advanced Search tab: the sizes of the mockup v8', () => {
  const app = appCss();
  // dono 13/12: pesquisa, achou e nao achou em partes iguais, 80 px no minimo, as divisorias arrastam a altura
  assert.match(app, /\n {2}\.terms-tab > \.terms-box,\n {2}\.terms-found,\n {2}\.not-found textarea \{\n {4}box-sizing: border-box;\n {4}flex: 1 1 10px;[^\n]*\n {4}min-height: 80px;\n {2}\}/); // a caixa dos termos com as regras dela (dono 16/12)
  assert.match(app, /\n {2}\.terms-tab > hr\.divider \{\n {4}cursor: row-resize;\n {4}box-sizing: content-box;[^\n]*\n {4}padding: 4px 0;\n {4}margin: 0;\n {4}background-clip: content-box;\n {2}\}/); // 9 px para pegar
  const style = appCss();
  assert.match(style, /\n {2}\.terms-tab \{[^}]*overflow-y: auto;/);
  assert.match(style, /\n {2}hr\.faint \{[^}]*height: 1px;[^}]*background: color-mix\(in srgb, var\(--text\) 10%, var\(--bg\)\);/);
  assert.match(style, /\n {2}\.terms-tab > \.terms-result,\n {2}\.terms-tab > \.not-found \{\n {4}display: contents;\n {2}\}/); // sem caixa (nem borda) propria
  assert.match(style, /\n {2}\.not-found button \{\s*align-self: flex-end;/);
  assert.match(style, /\n {2}\.dropdown\.up \{\s*top: auto;\s*bottom: 100%;/);
});

// REGRA_VISUAL "Painel de Log": ~10% da altura (3 linhas a 25%), a letra do app
test('log panel height', () => {
  assert.match(appCss(), /\.log textarea \{[^}]*height: 10vh;[^}]*min-height: calc\(3 \* 1\.4em \+ 10px\);[^}]*max-height: 25vh;[^}]*font-size: inherit;/);
});

// revisao 30/11: paleta escura do mockup v8 e cantos de 4 px, como Go e Zig
test('dark palette of the mockup v8 and 4 px corners', () => {
  const app = source('./App.svelte');
  const dark = app.slice(app.indexOf('@media (prefers-color-scheme: dark)'));
  // 1.5.2 (dono 05/12): um tom de destaque so. --accent = area cheia (azul escuro, letra clara); --mark = traco fino
  for (const [v, c] of [['--bg', '#1b1f24'], ['--surface', '#22272e'], ['--border', '#3a414b'], ['--accent', '#2f5d8f'], ['--accent-text', '#e6e9ed'], ['--mark', '#5aa0f0'], ['--row-alt', '#262b32'], ['--line', '#2c323a'], ['--list', '#1b1f24']]) {
    assert.ok(dark.includes(`${v}: ${c};`), v);
  }
  const light = app.slice(0, app.indexOf('@media (prefers-color-scheme: dark)'));
  for (const [v, c] of [['--accent', '#1a5fb4'], ['--accent-text', '#ffffff'], ['--mark', '#1a5fb4'], ['--line', '#d8dce2'], ['--list', '#ffffff']]) assert.ok(light.includes(`${v}: ${c};`), v);
  assert.doesNotMatch(app, /border-radius: 6px/);
  assert.doesNotMatch(source('./Grid.svelte'), /border-radius: 6px/); // 1.5.3: os menus da grade tambem com 4 px
  assert.ok(rule(source('./Grid.svelte'), '.menu').includes('border-radius: 4px;'));
});

// 1.5.3 (dono 14/12): a caixa de marcar nativa do WebView2 sai cinza cheia no tema escuro; a do dono 10/12 nos dois
test('a caixa de marcar e a do dono 10/12 nos dois temas, como Python e Zig', () => {
  const box = rule(appCss(), "input[type='checkbox'], input[type='radio']");
  for (const decl of ['appearance: none;', 'width: 13px;', 'height: 13px;', 'border: 1px solid var(--control-border);', 'border-radius: 2px;', 'background: var(--surface);']) assert.ok(box.includes(decl), decl);
  assert.ok(rule(appCss(), "input[type='checkbox']:checked::after").includes('background: var(--mark);'));
  // o circulo de opcao: redondo, com o ponto no traco fino (como o do Zig)
  assert.ok(rule(appCss(), "input[type='radio']:checked").includes('var(--mark) 3.5px'));
  assert.ok(rule(appCss(), "input[type='radio']").includes('border-radius: 50%;'));
  // 1.5.3 (dono 14/12): o que cada comparacao faz, na dica das opcoes das Preferencias, como Python, Go e Zig
  assert.match(source('./Dialogs.svelte'), /<label title=\{tip\}>[\s\S]*p\.match, \(match\) => setP\(\{ match \}\), t\('match\.help'\)\)/);
  // 1.5.3: titulos (caixas, Log, resumo e "Nao encontrados" da Pesquisa Avancada) no peso normal so por esta regra
  assert.ok(rule(appCss(), 'h2').includes('font-weight: 400;'));
  // a caixa da linha da grade fica de fora do anel do app (.grid *): o Grid poe o mesmo anel nela
  assert.match(source('./Grid.svelte'), /\.mark input:focus-visible,\s*\.sort-head:focus-visible \{\s*outline: 2px solid var\(--mark\);/);
});

// 1.5.2 (dono 05/12): a lista de tabelas e as grades tem o mesmo padrao: base e listra, linha tenue nas duas direcoes,
// selecao cheia no tom unico; anel de foco, sublinhado, marca e links (tracos finos) usam --mark, nunca o tom cheio
// item 19 (dono 05/12: a barra de rolagem do Python, medida na foto dele): trilho de 12 px sem setas nem fundo,
// pegador de 2 px a 1 px da borda (#97999b escuro, #8d8d8d claro), 6 px com o mouse em cima
test('scroll bars are thin, without arrows, in the measured colors of the Python version', () => {
  const style = `\n${source('./app.css')}`;
  assert.ok(style.includes('\n:root {\n  --scroll: #8d8d8d;\n}\n\n@media (prefers-color-scheme: dark) {\n  :root {\n    --scroll: #97999b;\n  }\n}'));
  assert.ok(style.includes('\n::-webkit-scrollbar {\n  width: 12px;\n  height: 5px;\n}'));
  assert.ok(style.includes('\n::-webkit-scrollbar-thumb {\n  background: var(--scroll);\n  background-clip: padding-box;\n  border: 1px solid transparent;\n}'));
  assert.ok(style.includes('\n::-webkit-scrollbar-thumb:vertical {\n  border-left-width: 9px;\n}'));
  assert.ok(style.includes('\n::-webkit-scrollbar-thumb:horizontal {\n  border-top-width: 2px;\n}'));
  assert.ok(style.includes('\n::-webkit-scrollbar-thumb:vertical:hover {\n  border-left-width: 5px;\n}'));
  assert.ok(style.includes('\n::-webkit-scrollbar-thumb:horizontal:hover {\n  border-top-width: 0;\n}'));
  assert.ok(style.includes('\n::-webkit-scrollbar-corner {\n  background: transparent;\n}'));
  assert.doesNotMatch(style, /::-webkit-scrollbar-button/), assert.match(source('./Grid.svelte'), /overflow-x: scroll;/); // sem setas (PR 32); barra horizontal sempre (dono 09/12)
  // o trilho ocupa 12 px dentro da lista de tabelas: a largura dela soma esses 12 px (o minimo e 250 + 12), senao a
  // coluna Rows ficava cortada e aparecia a barra horizontal (1.5.3: regra unica nas 4, sem largura gravada)
  assert.ok(source('./grid.js').includes('export const TABLES_LIST_MIN = 262;') && source('./grid.js').includes('+ 12;'));
  // as propriedades padrao desligariam as regras acima
  for (const file of readdirSync(new URL('.', import.meta.url)).filter((f) => /\.(svelte|css)$/.test(f))) assert.doesNotMatch(source(`./${file}`), /scrollbar-(width|color):/, file);
});

test('table list and grids share one pattern; thin marks never use the fill tone', () => {
  const grid = css('./Grid.svelte'), list = css('./Sidebar.svelte');
  for (const [text, row, cell, picked, x] of [[grid, 'tbody tr:nth-child(even)', 'td', 'td.selected', 5], [list, ".table-list [role='option']:nth-child(odd)", ".table-list [role='option'] span", ".table-list [role='option'].selected", 10]]) {
    assert.match(rule(text, row), /background: var\(--row-alt\);/);
    assert.match(rule(text, cell), new RegExp(`padding: 3px var\\(--cell-x, ${x}px\\);`), cell), assert.match(text, new RegExp(`\\n {2}${cell.replace(/[.[\]()']/g, '\\$&')} \\{[^}]*border-bottom: 1px solid var\\(--line\\);`), cell);
    assert.match(rule(text, picked), /background: var\(--accent\);\s*color: var\(--accent-text\);/);
    assert.doesNotMatch(rule(text, picked), /outline/);
  }
  assert.match(rule(grid, '.grid'), /background: var\(--list\);[^}]*border-radius: 4px;/);
  assert.match(rule(list, '.table-list'), /background: var\(--list\);[^}]*border-radius: 4px;\s*line-height: 20px;/);
  assert.ok(grid.includes('\n  td + td,\n  th + th {\n    border-left: 1px solid var(--line);'), 'grid column lines');
  // dono 14/12: a tabela termina na ultima coluna: depois dela o fundo da lista, sem titulo, listra nem linha
  assert.match(rule(grid, 'tr::after'), /^\s*content: '';\s*display: table-cell;\s*border-left: 1px solid var\(--line\);\s*background: var\(--list\);\s*$/);
  assert.doesNotMatch(grid, /thead tr::after/);
  assert.match(rule(list, ".table-list .rows,\n  .table-head span:last-child"), /border-left: 1px solid var\(--line\);/);
  assert.match(rule(css('./app.css'), '.found button.selected'), /background: var\(--accent\);/);
  // item 17 (Rust e Go): a caixa de marcar no meio da coluna, como no Go (encostava na linha da direita)
  assert.match(rule(grid, '.mark'), /width: 1px;\s*padding: 0 6px;\s*text-align: center;/);
  const all = `${appCss()}\n${grid}`;
  assert.doesNotMatch(all, /(outline|border): [^;]*var\(--accent\)|\n\s*color: var\(--accent\);|border-bottom-color: var\(--accent\)/);
  assert.match(rule(css('./app.css'), '.tabs button.active'), /border-bottom-color: var\(--mark\);/), assert.match(rule(css('./app.css'), '.tabs button'), /^(?![^]*font-weight)[^]*color: var\(--text\);/); // dono 10/12: todas na cor do texto, peso normal
});

// revisao 30/11: botoes sem negrito e com a borda dentro da largura; o nome que ordena a coluna com o foco visivel
test('buttons: normal weight, border inside the width; the sort header shows the keyboard focus', () => {
  assert.match(appCss(), /\n {2}button:where\(:not\(\.grid \*, \.menu \*\)\) \{[^}]*font-weight: 400;[^}]*box-sizing: border-box;/);
  assert.match(css('./Grid.svelte'), /\.sort-head:focus-visible \{/);
});

// ---------- catalogos ----------

test('catalog texts of the table list, the top bar and the Data tab', () => {
  assert.deepEqual([en['tables.name'], en['tables.rows'], CATALOG_PT['tables.rows'], CATALOG_ES['tables.rows']], ['Table', 'Rows', 'Linhas', 'Filas']);
  assert.deepEqual(
    [CATALOG_PT, en, CATALOG_ES].map((c) => [c['err.badPath'], c['file.open']]),
    [['Arquivo não encontrado:', 'Abrir...'], ['File not found:', 'Open...'], ['Archivo no encontrado:', 'Abrir...']],
  );
  // ordem do app: Access, SQLite, DuckDB
  const order = ['.accdb', '.sqlite', '.duckdb'].map((ext) => en['header.placeholder'].indexOf(ext));
  assert.ok(order.every((v, i) => v >= 0 && (i === 0 || v > order[i - 1])), order.join(','));
  assert.deepEqual([en['scope.table'], en['scope.all']], ['Current table', 'All tables']);
  assert.equal(en['data.showing'], '{table}: showing {shown} of {total} {total|row|rows}');
  const pt = (key, values) => CATALOG_PT[key].replace(/\{(\w+)\|([^|}]+)\|([^}]+)\}/g, (_, n, one, many) => (values[n] === '1' ? one : many)).replace(/\{(\w+)\}/g, (_, n) => values[n]);
  assert.equal(pt('data.range', { table: 'T', from: '1', to: '100', total: '36.804' }), 'T: linhas 1 a 100 de 36.804');
  assert.equal(pt('data.rangeMatches', { table: 'T', from: '101', to: '123', matching: '123' }), 'T: linhas 101 a 123 de 123 encontradas');
  assert.ok(!('app.stack' in en));
  assert.equal(en['status.opened'], 'Loaded: {name} ({count} {count|table|tables})');
  for (const [key, text] of Object.entries(en)) if (key.startsWith('status.')) assert.doesNotMatch(text, /\.\.\./, key);
});

// secao 18 b: Sobre igual nas 4: MDB2SQL (Rust) / Versao 1.3.0 - commit <hash> (1.5.5: sem a data) / runtime / Ferramentas / Suporte
// ao driver ODBC / Autor / Licenca: GPLv2; nada de Build, Stack, Janela, Bancos, Leitura do Access, Gravacao
test('About texts in the 3 languages', () => {
  assert.deepEqual([CATALOG_PT, en, CATALOG_ES].map((c) => c['about.title']), ['MDB2SQL (Rust)', 'MDB2SQL (Rust)', 'MDB2SQL (Rust)']);
  const say = (key, values) => [CATALOG_PT, en, CATALOG_ES].map((c) => c[key].replace(/\{(\w+)\}/g, (_, k) => values[k]));
  const build = 'commit 0123456789abcdef0123456789abcdef01234567';
  assert.deepEqual(say('about.version', { version: '1.3.0', build }), [`Versão 1.3.0 - ${build}`, `Version 1.3.0 - ${build}`, `Versión 1.3.0 - ${build}`]);
  const tools = 'SQLite 3.50.4, DuckDB 1.4.2, mdbtools 1.0.1';
  assert.deepEqual(say('about.tools', { tools }), [`Ferramentas: ${tools}`, `Tools: ${tools}`, `Herramientas: ${tools}`]);
  assert.deepEqual(say('about.odbc', {}), ['Suporte ao driver ODBC, caso instalado.', 'ODBC driver support, if installed.', 'Soporte del controlador ODBC, si está instalado.']);
  assert.deepEqual(say('about.author', { name: 'Mauricio Menon' }), ['Autor: Mauricio Menon', 'Author: Mauricio Menon', 'Autor: Mauricio Menon']);
  assert.deepEqual(say('about.license', {}), ['Licença: GPLv2', 'License: GPLv2', 'Licencia: GPLv2']);
  for (const gone of ['about.description', 'about.build', 'about.stack', 'about.write', 'about.licenseValue']) assert.ok(!(gone in en), gone);
});

// secao 22: os textos dos botoes da Pesquisa Avancada nos 3 idiomas
test('Advanced Search button texts in the 3 languages', () => {
  assert.deepEqual(
    ['terms.search', 'terms.clear', 'terms.preferences', 'terms.copyRows', 'file.save', 'header.export'].map((k) => [CATALOG_PT, en, CATALOG_ES].map((c) => c[k])),
    [
      ['Pesquisar', 'Search', 'Buscar'],
      ['Limpar', 'Clear', 'Limpiar'],
      ['Preferências...', 'Preferences...', 'Preferencias...'],
      ['Copiar Dados', 'Copy Data', 'Copiar Datos'],
      ['Salvar', 'Save', 'Guardar'],
      ['Exportar...', 'Export...', 'Exportar...'],
    ],
  );
});

// REGRA_X11: aviso curto, sem URL crua, o fato direto sem rotulo
test('X11 warning texts are short, without a raw URL or a label', () => {
  for (const key of ['x11.wayland', 'x11.noDisplay', 'x11.noServer']) {
    assert.doesNotMatch(en[key], /https?:|\.\.\./, key);
    assert.ok(en[key].length <= 45, key);
    assert.doesNotMatch(en[key], /Missing|Falta/, key);
  }
});

// ---------- regras do main.rs (sem como executar um comando do Tauri sem a janela) ----------

// revisao 1.4.1: save_setting grava o arquivo fora da thread da janela; toda trava com into_inner (uma trava envenenada
// nao derruba os outros comandos: src/backend/tests.rs executa isso nos comandos de abrir e contar)
test('main.rs: save_setting runs off the window thread and every lock survives a poisoned mutex', () => {
  const main = source('../../src/main.rs');
  assert.match(main, /#\[tauri::command\]\nasync fn save_setting\(app: AppHandle[^)]*\) -> Result<\(\), String> \{\n {4}blocking\(app,/);
  assert.doesNotMatch(main, /\.lock\(\)\.(map_err|unwrap\(\))/);
});

// onda 4 (item 2): nenhum comando roda o DuckDB ou arquivo nas threads do Tokio (#[tauri::command(async)] numa fn sync
// rodava ali): o trabalho de cada comando vai para blocking() (spawn_blocking)
test('main.rs: no command runs blocking work on the async runtime threads', () => {
  const main = source('../../src/main.rs');
  assert.doesNotMatch(main, /#\[tauri::command\(async\)\]/);
  assert.match(main, /async fn blocking<T: Send \+ 'static>[^\n]*\n {4}tauri::async_runtime::spawn_blocking\(/);
  for (const cmd of ['load_database', 'table_rows', 'close_database', 'clean_stale', 'discard_converted', 'file_key', 'get_table_data', 'get_row_count', 'search_all_tables', 'get_table_schema', 'run_sql', 'export', 'export_existing', 'search_terms', 'terms_rows', 'save_setting']) {
    const body = main.match(new RegExp(`#\\[tauri::command\\]\\nasync fn ${cmd}\\(\\s*app: AppHandle[\\s\\S]*?\\n\\}\\n`))?.[0] ?? '';
    assert.match(body, /\n {4}blocking\(app,/, cmd);
  }
});

// trava de estrutura (dono 01/12): o total do app (backend src e ui/src), o dos testes e os dois mains nao crescem sem
// decisao, para o codigo nao voltar para o main nem se duplicar. Sem teto por arquivo; tetos da 1.4.2: so sobem o que um conserto soma
// 1.5.0: mais as linhas exatas do Modelos... da aba SQL e do modo ativo da Pesquisa Avancada (os catalogos contam aqui)
// e da espera ao abrir: cancelar no backend, progresso e Cancelar discreto na barra de baixo, pergunta do Esc (decisao 5);
// e da extracao do mdbtools por duas instancias (access.rs place)
// 1.5.1: a base e a contagem do fecho da 1.5.1 e o teto e ela mais 3% (o teto exato quebrava a cada conserto de uma
// linha); duplicar um modulo ou voltar codigo para o main (centenas de linhas) ainda quebra. A base so muda no fecho.
test('structure caps: source total, test total and the two main files', () => {
  const BASE = { source: 10149, tests: 6806, 'src/main.rs': 875, 'ui/src/App.svelte': 286 }; // 1.5.4: a contagem do fecho da 1.5.3 (f656dfd)
  // e o que os consertos da revisao do PR 35 somaram aos testes (falha da tabela da tela; samePath pelo sistema: 15) e
  // a Pesquisa Avancada sem acentos (pedido 98 do dono: 23)
  // e Linhas 50 e Ajustar a janela (A9 do dono 15/12: 85, os testes dele e esta linha)
  // e a spec A46 do dono 16/12 (pedidos 98 b, 100 e 102, as correcoes das 14h e 14h10; a revisao: R4-2, OC-2, OC-3, OC-6,
  // R4-6): 330 no fonte e 240 nos testes, os deles e estas 2 linhas; mais o Go seguindo os textos das 14h (i18n.test.js: 2)
  // e o ? no traco fino com o mouse em cima, como Python e Go (dialogs.browser.spec.js: 4, e esta linha)
  // e o PR 35 (Linhas que volta recarrega a grade da Pesquisa Avancada: 3 no fonte, 19 no teste e esta linha)
  // e, no mesmo PR, (a tabela da lista que falha ao abrir volta a lista, sem a seta: 5 no fonte, 32 no teste e esta linha)
  // e o pedido 108 do dono 16/12 (a faixa de titulo das caixas, sem ela nas perguntas ao sair; o X do Sobre por cima da
  // faixa: 55 no fonte, 105 nos testes e estas 2 linhas)
  // e a caixa vazia da Pesquisa Avancada no espacamento padrao (dono 16/12 ~14h58: 57 no fonte, com o teste dos exemplos no
  // motor em terms.rs; 16 nos testes e estas 2 linhas)
  // e o X da amostra aprovada e as Linhas das Preferencias no controle da aba Dados (spec_x_prefs, dono 16/12: 24 no fonte,
  // com o RowLimit.svelte que saiu do DataTab; 90 nos testes, a tinta do X medida nos pixels, e estas 2 linhas)
  // e a faixa de volta nas perguntas ao sair, "Banco nao salvo" e a pergunta curta (dono 16/12 16h30: 6 a menos no fonte;
  // 21 nos testes, a frase numa linha nos 3 idiomas com um nome longo, e estas 2 linhas)
  // e o PR 35 (16/12 20h: a seta de voltar com 18 x 18 px de clique, 1 no teste e esta linha)
  // e a revisao dessas correcoes (16/12 21h: o resize durante a carga de outra tabela, 20 no teste, o import do FIT_DELAY_MS e esta linha)
  // e a padronizacao de 16/12 22h3x (a linha do modo quebrando so entre os itens, ◀ ▶ sem pular linhas
  // logo depois de um resize, a linha so de acento: 40 no teste do Edge, 21 no app.spec.js, 8 no grid.test.js e estas 2 linhas)
  // e a caixa do andamento de um tamanho so (dono 17/12: 25 nos testes, o teste do Edge, os eventos guardados, e esta linha)
  // e a lista e a grade da Pesquisa Avancada numa moldura so, com o titulo Encontrados (dono 17/12: 3 nos testes e esta linha)
  // e o nome mais largo em pixels na caixa de andamento (PR 36: 2 nos testes e esta linha)
  // e o terceiro exemplo so quando cabe (dono 17/12 "se couber": 8 no teste do Edge e esta linha)
  // e o .one medido depois do .short, sem o .short da medida anterior (PR 36: 1 no teste do Edge e esta linha)
  // e o fim da grade nos 2 temas (A15: era so o claro; 14 no teste do Edge e esta linha)
  // e as Colunas pelo Go (border-box, rotulo e caixinha: 2 no teste do estilo e esta linha)
  // e a view sobre tabela apagada nas pesquisas (PR 36: o teste em tests.rs +27, o escuro exato no Edge -3, esta linha +1)
  // e o stub getContext do jsdom em app.spec.js (+1 la, +1 esta linha)
  // e decode_odbc_ansi + escape ] em src/backend/access.rs (1.5.10: +35 fonte, +1 esta linha)
  // 28/12: o Single 0,1, o recuo ao mdbtools e o inteiro alem de 64 bits como texto (+23 fonte)
  // 28/12: a pergunta dos inteiros que nao cabem no SQLite (+85 fonte; +156 testes) e os testes do Single e do Access 97, que
  // faltavam no teto (+23), com estas 2 linhas; 29/12: Cancelar antes da pergunta (+1 fonte)
  // 29/12: o Schema com o tipo do arquivo SQLite e os nomes de tipo das outras versoes (+56 fonte; +29 testes, com esta linha) e o binario e os tipos compostos como texto (+33; +23) , o runExport em partes e os avisos do clippy (+18)
  // 31/12 (1.5.11): a pesquisa em etapas, como o Python: motor em etapas, Nova pesquisa | No resultado, Voltar e as faixas na
  // caixa (+282 fonte); os testes do motor, da tela, das medidas no Edge e da aba que rola a 720 px (+233, com estas 2 linhas)
  // 31/12 (1.5.11): as marcas da Pesquisa Avancada (motor, pergunta, "So as marcadas"), o Exportar com SQLite, DuckDB e Banco
  // inteiro, o aviso do texto cortado no Excel e o temporario so do usuario no Linux (+303 fonte, com os avisos de copia dos termos e da barra, 23 no main.rs: o pedido das
  // marcas e o dos formatos), com os testes deles no motor, na tela e nos textos (+381, com estas 3 linhas)
  // 31/12 (1.5.11): a coluna do arquivo com o nome da identidade (+5 fonte; +16), o Excel lido de volta (+12, e esta linha) e a revisao (+4)
  // 31/12 (1.5.11): a revisao do Rust: Cancelar que para a consulta da exportacao, relatorio sem view temporaria, SQL e resultado da
  // pesquisa sem segurar as travas, inf e nan (+84 fonte, 58 no main.rs), com um teste por correcao (+219, com estas 2 linhas)
  // 31/12 (1.5.11): as diferencas entre as versoes: a tabela exportada na ordem da grade, Limpar e o tempo do SQL no Log, Chave
  // primaria, Desmarcar todas (+75 fonte, 4 no main.rs), com um teste por item (+198, com estas 2 linhas)
  // 01/01 (1.5.11): Cancelar durante a copia do Access convertido (+9 fonte, no main.rs; +5, com esta linha)
  // 01/01 (1.5.11): a figura de mais de 1 MB no CSV do mdb-export (+16 testes, com esta linha)
  const MORE = { source: 330 + 3 + 5 + 55 + 57 + 24 + 35 + 23 + 85 + 1 + 56 + 33 + 18 + 7 + 282 + 303 + 5 + 84 + 75 + 9, tests: 15 + 23 + 85 + 240 + 2 + 5 + 20 + 33 + 107 + 18 + 92 + 23 + 2 + 22 + 71 + 26 + 4 + 3 + 9 + 2 + 15 + 3 + 25 + 2 + 1 + 156 + 23 + 2 + 29 + 23 + 1 + 233 + 381 + 33 + 219 + 198 + 5 + 16, 'src/main.rs': 23 + 58 + 4 + 9 };
  const CAPS = Object.fromEntries(Object.entries(BASE).map(([key, n]) => [key, Math.floor(n * 1.03) + (MORE[key] ?? 0)]));
  const root = new URL('../../', import.meta.url);
  const lines = (file) => (readFileSync(new URL(file, root), 'utf8').match(/\n/g) ?? []).length;
  const files = ['src', 'ui/src'].flatMap((dir) => readdirSync(new URL(dir, root), { recursive: true }).map((f) => `${dir}/${f.replaceAll('\\', '/')}`)).filter((f) => /\.(rs|svelte|js|css)$/.test(f));
  const isTest = (f) => /(\.test\.js|\.spec\.js|\/tests\.rs)$/.test(f);
  const sum = (list) => list.reduce((n, f) => n + lines(f), 0);
  const found = { source: sum(files.filter((f) => !isTest(f))), tests: sum(files.filter(isTest)), 'src/main.rs': lines('src/main.rs'), 'ui/src/App.svelte': lines('ui/src/App.svelte') };
  for (const [key, cap] of Object.entries(CAPS)) assert.ok(found[key] <= cap, `${key}: ${found[key]} linhas, teto ${cap}`);
});
