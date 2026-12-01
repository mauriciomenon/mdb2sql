// Nada duplicado na tela: cada botao/item de menu aparece uma vez e cada acao tem um lugar so.
// Le o markup dos .svelte (sem navegador), com os textos do catalogo ingles; a tela de verdade fica nas capturas.
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import { test } from 'node:test';
import en from './i18n/en.js';
import CATALOG_ES from './i18n/es.js';
import CATALOG_PT from './i18n/pt-BR.js';

// checkout do Windows (core.autocrlf) traz CRLF; as regex dos testes usam \n, como o Go (App.test.jsx)
const markup = (file) =>
  readFileSync(new URL(file, import.meta.url), 'utf8')
    .replace(/\r\n/g, '\n')
    .replace(/<script>[\s\S]*?<\/script>/, '')
    .replace(/<style>[\s\S]*?<\/style>/, '');

// {t('chave')} e {t('chave', {...})} viram o texto ingles
const english = (text) => text.replace(/\{t\('([\w.]+)'(?:,[^}]*\})?\)\}/g, (_, key) => en[key] ?? `?${key}`);

// texto fixo de cada <button>; o atributo pode ter "=>" dentro de {}, entao o fim da tag e o ">" fora de chaves
function buttonLabels(text) {
  const labels = [];
  for (let at = text.indexOf('<button'); at >= 0; at = text.indexOf('<button', at + 1)) {
    let i = at;
    for (let depth = 0; i < text.length && !(text[i] === '>' && depth === 0); i++) {
      if (text[i] === '{') depth++;
      if (text[i] === '}') depth--;
    }
    const body = text.slice(i + 1, text.indexOf('</button', i));
    const label = english(body.replace(/<kbd>[\s\S]*?<\/kbd>/g, ''))
      .replace(/<[^>]*>|\{[^}]*\}/g, '')
      .replace(/\s+/g, ' ')
      .trim();
    if (label) labels.push(label);
  }
  return labels;
}

const count = (text, needle) => text.split(needle).length - 1;
// Close/Cancel fecham cada um o seu dialogo: o mesmo nome em dialogos diferentes nao e acao repetida
// Copiar (texto do Go): o comando do aviso de X11 e a linha da barra de status, cada um no seu lugar
// "tabela (n)" (o texto do catalogo sem os valores fica "()"): a lista da busca em todas as tabelas (Dados) e a das
// tabelas com acerto (Termos), uma em cada aba, no mesmo formato (BRIEF 7d)
// OK: cada dialogo tem o seu (Preferencias, secao 22, e os outros)
const DIALOG_DISMISS = [en['common.close'], en['common.cancel'], en['common.ok'], '×', en['x11.copy'], '()'];
const repeated = (labels) => labels.filter((label, i) => labels.indexOf(label) !== i && !DIALOG_DISMISS.includes(label));

test('the main window has no repeated button or menu item', () => {
  const app = markup('./App.svelte');
  const labels = buttonLabels(app);
  for (const label of ['Open...', 'Export...', 'Columns...', 'Run', 'Search', 'Preferences...', 'Copy Data', 'Save', 'Clear', 'Copy all']) {
    assert.ok(labels.includes(label), `${label} in ${labels.join(', ')}`);
  }
  // secao 22: o Exportar... da Pesquisa Avancada (o relatorio dela) alem do Exportar... do topo (aprovado no mockup v8)
  assert.deepEqual(repeated(labels), ['Export...']);
  // os menus saem todos da arvore de menus.js (menus.test.js), desenhados por um snippet so; a lista de exportacao e
  // uma so (EXPORT_MENU), mostrada pelo menu Arquivo (dentro de MENUS) e pelo botao Exportar... do topo
  assert.equal(count(app, '{#snippet menuItems(items, depth)}'), 1);
  assert.equal(count(app, '{@render menuItems(items, 0)}'), 1);
  assert.equal(count(app, '{@render menuItems(EXPORT_MENU, 0)}'), 1);
  assert.match(app, /\{#each MENUS as \[id, text, items\]\}/);
  const code = readFileSync(new URL('./App.svelte', import.meta.url), 'utf8');
  // cada botao da tela tem o seu item de menu com a mesma acao
  assert.equal(count(app, 'onclick={browse}'), 1); // Abrir... do topo = Arquivo > Abrir...
  assert.match(code, /\n {6}open: \{ run: browse, off: busy \},/);
  assert.match(app, /<form onsubmit=\{openDatabase\}>/); // Enter no campo = Arquivo > Abrir o caminho digitado
  assert.match(code, /\n {6}openPath: \{ run: \(\) => openDatabase\(\), off: busy \|\| !dbPath\.trim\(\) \},/);
  assert.match(code, /\n {6}close: \{ run: closeDatabase, off: busy \|\| !open \},/);
  assert.equal(count(app, 'onclick={copyLog}'), 1); // Copiar tudo do Log = Editar > Copiar todo o Log
  assert.match(code, /\n {6}copyLog: \{ run: copyLog, off: !log\.length \},/);
  assert.deepEqual(labels.filter((label) => /^export/i.test(label)), ['Export...', 'Export...']);
});

// padrao item 17: exportar a tabela com pesquisa ou filtro ativo pergunta "tabela inteira" ou "so as N linhas
// encontradas"; a escolha manda (ou nao) os filtros e a pesquisa ao backend; Cancelar/Esc nao exporta
test('exporting a searched table asks: whole table or only the rows found', () => {
  const code = appFunction('startExport');
  // a pesquisa que ainda esperava os 300 ms vale antes da pergunta (o numero mostrado e o exportado)
  assert.match(code, /if \(kind === 'table' && !everywhere && \(search\.trim\(\) \|\| filters\.length\)\) \{\s*(?:\/\/[^\n]*\n\s*)?clearTimeout\(searchTimer\);\s*await openTable\(selectedTable\);\s*const choice = await ask\(\{/);
  assert.match(code, /\{ id: 'all', key: 'export\.wholeTable', primary: true \},\s*\{ id: 'found', key: 'export\.foundRows', values: \{ count: fmt\(matchCount\) \} \},\s*\{ id: 'cancel', key: 'common\.cancel', right: true \},/);
  assert.match(code, /if \(choice !== 'all' && choice !== 'found'\) return;[^\n]*\n\s*if \(choice === 'found'\) Object\.assign\(request, \{ filters, search: search\.trim\(\) \}\);/);
  assert.match(appFunction('runExport'), /const done = await invoke\('export', \{ request \}\);/);
  const app = readFileSync(new URL('./App.svelte', import.meta.url), 'utf8');
  assert.match(app, /sql: \(\) => \(\{ name: 'query', unit: 'Rows', request: \{ scope: 'sql', sql: lastSql \} \}\),/); // query.csv / query.xlsx
});

// BRIEF secao 4: nomes sugeridos e o que cada exportacao manda; as de pasta (um CSV por tabela) usam o seletor de pasta
// e perguntam uma vez so se algum arquivo ja existe ali
test('each export sends its request and suggests its name', () => {
  const app = readFileSync(new URL('./App.svelte', import.meta.url), 'utf8');
  const exports = app.match(/const EXPORTS = \{[\s\S]*?\n {2}\};/)[0];
  assert.match(exports, /name: `\$\{selectedTable\}_marcadas`,\s*unit: 'Rows',\s*request: \{ scope: 'marked', table: selectedTable, ids: markedRows\.map\(\(row\) => row\[ROW_ID\]\) \},/);
  assert.match(exports, /tableSchema: \(\) => \(\{ name: `\$\{selectedTable\}_schema`, unit: 'Rows', request: \{ scope: 'schema', table: selectedTable, labels: schemaLabels\(\) \} \}\),/);
  assert.match(exports, /dbSchema: \(\) => \(\{ name: `\$\{stem\(openedPath\)\}_schema`, unit: 'Rows', request: \{ scope: 'schema', labels: schemaLabels\(\) \} \}\),/);
  assert.match(exports, /tables: \(\) => \(\{ folder: true, unit: 'Tables', request: \{ scope: 'tables' \} \}\),/);
  // secao 19 e: "<banco> - Pesquisa Avançada.xlsx" (a extensao vem do tipo), nunca "_termos"
  assert.match(exports, /name: `\$\{stem\(openedPath\)\} - \$\{t\('tabs\.terms'\)\}`,[^\n]*\n\s*folder: format === 'csv',/);
  assert.doesNotMatch(app, /_termos/);
  assert.match(app, /const schemaLabels = \(\) => \['tables\.name', 'schema\.column', 'schema\.type', 'schema\.nullable', 'schema\.yes', 'schema\.no'\]\.map\(\(key\) => t\(key\)\);/);
  // secao 19 d: o relatorio e so uma aba por tabela com acerto, com as colunas da tabela (sem titulos a mandar)
  assert.match(exports, /request: \{ scope: 'terms', labels: \[\] \},/);
  const start = appFunction('startExport');
  assert.match(start, /\? await invoke\('plugin:dialog\|open', \{ options: \{ title, directory: true, defaultPath: dir \|\| undefined \} \}\)/);
  assert.match(start, /const existing = await invoke\('export_existing', \{ request \}\);\s*const message = t\('ask\.overwriteMany', \{ count: fmt\(existing\) \}\);\s*if \(existing && \(await invoke\('plugin:dialog\|message', \{ title, message, kind: 'warning', buttons: 'YesNo' \}\)\) !== 'Yes'\) return;/);
  // o que nao se aplica fica desabilitado: sem marcas, sem resultado de SQL, sem busca em todas as tabelas, sem termos
  const can = appFunction('canExport');
  assert.match(can, /if \(kind === 'marked'\) return markedRows\.length > 0;/);
  assert.match(can, /if \(kind === 'sql'\) return !!sqlResult\?\.columns\.length;/);
  assert.match(can, /if \(kind === 'found'\) return everywhere && !!found\?\.tables\?\.length;/);
  assert.match(can, /if \(kind === 'terms'\) return !!termsResult\?\.tables\.length;/); // 0 tabelas achadas: nada a exportar
});

// padrao item 6 (= Zig): a lista de tabelas tem as colunas Tabela e Linhas; as linhas vem do backend ao abrir
test('table list shows the row count of each table', () => {
  const ui = markup('./App.svelte');
  const list = ui.match(/<div\s+class="table-list"[\s\S]*?\{\/each\}/)[0];
  assert.match(list, /<div class="table-head" aria-hidden="true"><span>\{t\('tables\.name'\)\}<\/span><span>\{t\('tables\.rows'\)\}<\/span><\/div>/);
  // tabela que nao deu para contar (null): celula vazia, nunca um 0 que nao e verdade
  assert.match(list, /<span class="name">\{favorites\.has\(name\) \? '★ ' : ''\}\{name\}<\/span><span class="rows">\{tableRows\.get\(name\) == null \? '' : fmt\(tableRows\.get\(name\)\)\}<\/span>/);
  // onda 2 (1.4.1): as linhas chegam depois da 1a tabela (countRows -> table_rows), na ordem da lista
  assert.match(appFunction('openDatabase'), /tableRows = new Map\(\);\s*rowsRun\+\+;[\s\S]*if \(tables\.length > 0\) \{\s*await openTable\(tables\[0\]\);\s*countRows\(\);\s*\}/);
  assert.match(appFunction('countRows'), /const rows = await invoke\('table_rows'\);\s*if \(rows && run === rowsRun\) tableRows = new Map\(tables\.map\(\(name, i\) => \[name, rows\[i\]\]\)\);/);
  assert.match(appFunction('closeDatabase'), /tableRows = new Map\(\);\s*rowsRun\+\+;/);
  assert.deepEqual([en['tables.name'], en['tables.rows'], CATALOG_PT['tables.rows'], CATALOG_ES['tables.rows']], ['Table', 'Rows', 'Linhas', 'Filas']);
  const main = readFileSync(new URL('../../src/main.rs', import.meta.url), 'utf8');
  // o titulo so muda depois da lista (uma falha ali nao deixa o titulo do arquivo novo); a abertura nao conta linhas
  assert.match(main, /let tables = manager\.list_tables\(\)\?;\s*show_title\(&app, Some\(&opened\)\);/);
  const load = main.match(/\nfn load_database\([\s\S]*?\n\}/)[0];
  assert.doesNotMatch(load, /table_rows|row_count/);
  assert.match(main, /\nfn table_rows\(state: State<'_, AppState>\) -> Result<Option<Vec<Option<i64>>>, String> \{\s*let count = state\.db_manager\.lock\(\)\.unwrap_or_else\(PoisonError::into_inner\)\.row_count\(\)\?;\s*Ok\(count\.run\(\)\)/);
});

// secao 18 b: Sobre igual nas 4, so estas linhas, nesta ordem: MDB2SQL (Rust) / Versao 1.3.0 - commit <hash> - <data> /
// runtime / Ferramentas / Suporte ao driver ODBC / Autor / Licenca: GPLv2 / GitHub / GitLab; nada de Build, Stack,
// Janela, Bancos, Leitura do Access, Gravacao nem frase explicativa
test('About: the same lines in the 4 versions', () => {
  const ui = markup('./App.svelte');
  const about = ui.match(/<dialog bind:this=\{aboutDialog\}[\s\S]*?<\/dialog>/)[0];
  assert.match(about, /<h2 id="about-title">\{t\('about\.title'\)\}<\/h2>\s*\{#each aboutLines as line\}\s*<p>\{line\}<\/p>\s*\{\/each\}\s*<p class="links">/);
  assert.deepEqual([CATALOG_PT, en, CATALOG_ES].map((c) => c['about.title']), ['MDB2SQL (Rust)', 'MDB2SQL (Rust)', 'MDB2SQL (Rust)']);
  assert.match(about, /\{#if i\}\/\{\/if\}\s*<a href=\{url\}[\s\S]*?>\{label\}<\/a>/);
  assert.doesNotMatch(about, /<dl|tagline|class="version"/);
  const code = readFileSync(new URL('./App.svelte', import.meta.url), 'utf8');
  assert.match(code, /\n {6}about: \{ run: showAbout \},/); // Ajuda > Sobre o mdb2sql (menus.js)
  const lines = [...code.match(/let aboutLines = \$derived\([\s\S]*?\n {2}\);/)[0].matchAll(/(t\('about\.\w+'|aboutInfo\.runtime)/g)].map((m) => m[1]);
  assert.deepEqual(lines, ["t('about.version'", 'aboutInfo.runtime', "t('about.tools'", "t('about.odbc'", "t('about.author'", "t('about.license'"]);
  const say = (key, values) => [CATALOG_PT, en, CATALOG_ES].map((c) => c[key].replace(/\{(\w+)\}/g, (_, k) => values[k]));
  const build = 'commit 0123456789abcdef0123456789abcdef01234567 - 2026-11-26';
  assert.deepEqual(say('about.version', { version: '1.3.0', build }), [`Versão 1.3.0 - ${build}`, `Version 1.3.0 - ${build}`, `Versión 1.3.0 - ${build}`]);
  const tools = 'SQLite 3.50.4, DuckDB 1.4.2, mdbtools 1.0.1';
  assert.deepEqual(say('about.tools', { tools }), [`Ferramentas: ${tools}`, `Tools: ${tools}`, `Herramientas: ${tools}`]);
  assert.deepEqual(say('about.odbc', {}), ['Suporte ao driver ODBC, caso instalado.', 'ODBC driver support, if installed.', 'Soporte del controlador ODBC, si está instalado.']);
  assert.deepEqual(say('about.author', { name: 'Mauricio Menon' }), ['Autor: Mauricio Menon', 'Author: Mauricio Menon', 'Autor: Mauricio Menon']);
  assert.deepEqual(say('about.license', {}), ['Licença: GPLv2', 'License: GPLv2', 'Licencia: GPLv2']);
  for (const gone of ['about.description', 'about.build', 'about.stack', 'about.write', 'about.licenseValue']) assert.ok(!(gone in en), gone);
});

// item 27: a pergunta do banco convertido so ao sair do programa (Arquivo > Sair, Ctrl+Q, X da janela, Alt+F4): Salvar a
// esquerda; Voltar e Sair a direita, lado a lado; Esc e o X da caixa = Voltar; Salvar cancelado: a pergunta volta.
// Fechar o arquivo, abrir outro e reabrir (F5) nao perguntam: o convertido nao salvo some e o Log recebe a linha
test('the converted database question is asked only on exit', () => {
  const quit = appFunction('quit');
  assert.match(quit, /while \(converted\) \{\s*const choice = await ask\(\{\s*title: t\('convert\.title'\),\s*text: t\('exit\.text', \{ name: baseName\(openedPath\) \}\),\s*x: true,/);
  assert.match(quit, /\{ id: 'save', key: 'file\.save', primary: true \},\s*\{ id: 'back', key: 'common\.back', right: true \},\s*\{ id: 'exit', key: 'file\.exit', right: true \},/);
  // dono 26/11: Salvar, Voltar e Sair (e os botoes de toda caixa com mais de um) com a mesma largura e altura, a do maior
  // texto nos 3 idiomas; medida numa copia escondida de cada botao, com o texto de cada idioma
  assert.match(appFunction('ask'), /await tick\(\);\s*sameSize\(askDialog\.querySelector\('\.actions'\), question\.buttons\.map\(\(\{ key, values \}\) => \[key, values\]\)\);/);
  const same = appFunction('sameSize');
  assert.match(same, /for \(const \[code\] of LANGS\) \{\s*probe\.textContent = translator\(code\)\(\.\.\.labels\[i\]\);\s*width = Math\.max\(width, probe\.getBoundingClientRect\(\)\.width\);/);
  assert.match(same, /for \(const button of buttons\) button\.style\.width = `\$\{Math\.ceil\(width\)\}px`;/);
  // captura nativa: 3 botoes de 206 px nao cabiam nos 460 px da caixa e dois encolhiam; os botoes nao encolhem e a caixa
  // cresce ate a linha dos botoes
  const css = readFileSync(new URL('./App.svelte', import.meta.url), 'utf8').match(/<style>([\s\S]*)<\/style>/)[1];
  assert.match(css, /\n {2}dialog \.actions button \{\s*flex-shrink: 0;/);
  assert.match(css, /\n {2}dialog\.ask \{\s*position: relative;\s*width: min-content;[^\n]*\n\s*min-width: 460px;\s*\}/);
  assert.match(appFunction('openColumns'), /sameSize\(columnsDialog\.querySelector\('\.actions'\), \[\['columns\.showAll'\], \['columns\.hideAll'\], \['common\.close'\]\]\);/);
  assert.match(markup('./App.svelte'), /onclick=\{\(\) => reply\(button\.id\)\}>\{t\(button\.key, button\.values\)\}/);
  // Salvar vale mesmo com pesquisa ou consulta rodando (save ignora busy so quando vem daqui)
  assert.match(quit, /if \(choice === 'exit'\) break;[^\n]*\n\s*if \(choice !== 'save'\) return;[^\n]*\n\s*await save\(false, true\);\s*\}\s*await invoke\('exit_app'\);/);
  assert.match(readFileSync(new URL('./App.svelte', import.meta.url), 'utf8'), /if \(\(busy && !exiting\) \|\| !openedPath\) return false;/);
  // exportacao em andamento: antes de tudo, Voltar / Sair; Sair cancela a exportacao e espera ela parar. Se a exportacao
  // era o Salvar da pergunta de sair, a pergunta volta no quit que a abriu (uma pergunta de sair por vez)
  // revisao 1.4.1: a janela de progresso da Pesquisa Avancada nao pergunta: cancela a pesquisa (app.spec.js executa)
  assert.match(quit, /if \(progress\?\.terms\) \{\s*await invoke\('cancel_terms'\);\s*\} else if \(progress\) \{\s*const choice = await ask\(\{\s*title: t\('exportRun\.title'\),\s*text: t\('exportRun\.text', \{ name: baseName\(progress\.path\) \}\),/);
  assert.match(quit, /if \(choice !== 'exit'\) return;\s*await invoke\('cancel_export'\);\s*await exportEnd;\s*\}\s*if \(quitting\) return;[^\n]*\n\s*quitting = true;\s*try \{\s*while \(converted\)/);
  assert.match(quit, /\} finally \{\s*quitting = false;\s*\}/);
  const app = readFileSync(new URL('./App.svelte', import.meta.url), 'utf8');
  assert.match(app, /listen\('close-requested', quit\),/);
  assert.match(app, /\n {6}exit: \{ run: quit \},/);
  // a caixa: Esc e X nao escolhem nada (null = Voltar); o primeiro botao da direita vai para a ponta (os da direita
  // ficam lado a lado); foco no botao padrao
  const dialog = app.match(/<dialog\s+bind:this=\{askDialog\}[\s\S]*?<\/dialog>/)[0];
  assert.match(dialog, /oncancel=\{\(e\) => \{\s*e\.preventDefault\(\);\s*reply\(null\);/);
  assert.match(dialog, /class="dialog-x"[^>]*onclick=\{\(\) => reply\(null\)\}>×<\/button>/);
  assert.match(dialog, /class=\{button\.primary \? 'default' : 'secondary'\}\s*class:close=\{button\.right && !question\.buttons\[i - 1\]\?\.right\}/);
  assert.match(app, /askDialog\.querySelector\('button\.default'\)\?\.focus\(\)/);
  assert.match(app, /dialog\.ask button\.default:focus \{\s*outline: 2px solid/);
  assert.doesNotMatch(dialog, /checkbox/);
  // sem pergunta ao fechar, abrir outro ou reabrir: so a linha do Log (status.discarded), depois que deu certo
  assert.doesNotMatch(app, /settleConverted/);
  assert.match(appFunction('openDatabase'), /const discarded = converted \? baseName\(openedPath\) : '';[\s\S]*const opened = await invoke\('load_database', \{ dbPath: path, saved \}\);\s*if \(discarded\) note\('info', \{ key: 'status\.discarded', values: \{ name: discarded \} \}\);/);
  assert.match(appFunction('closeDatabase'), /await invoke\('close_database'\);[\s\S]*if \(converted\) note\('info', \{ key: 'status\.discarded', values: \{ name \} \}\);/);
  const main = readFileSync(new URL('../../src/main.rs', import.meta.url), 'utf8');
  // X da janela e Alt+F4: o backend segura o fechamento so com exportacao em andamento ou convertido nao salvo
  assert.match(main, /let pending = state\.exporting\.load\(Ordering::SeqCst\) \|\| state\.converted\.lock\(\)\.unwrap_or_else\(PoisonError::into_inner\)\.is_some\(\);\s*if !state\.exiting\.load\(Ordering::SeqCst\) && pending \{\s*api\.prevent_close\(\);/);
});

// padrao item 20 e BRIEF secao 4: os atalhos sao os dos itens de menu e valem quando o item vale (passam por run(id));
// F5 nunca recarrega a pagina do webview; com dialogo aberto os atalhos da janela nao valem (menos Ctrl+Q durante a
// exportacao, que pergunta antes de sair)
test('keyboard shortcuts are those of the menu items', () => {
  const code = appFunction('shortcut');
  const keys = Object.fromEntries([...code.matchAll(/\n {6}(\w+): ([^\n]+),/g)].map((m) => [m[1], m[2]]));
  assert.deepEqual(keys, {
    o: "'open'",
    s: "e.shiftKey ? 'saveAs' : 'save'",
    w: "'close'",
    q: "'exit'",
    f: "'find'",
    t: "'goTables'",
    d: "'favorite'",
    l: "'log'",
    1: "'tab.data'",
    2: "'tab.schema'",
    3: "'tab.sql'",
    4: "'tab.terms'",
    enter: "tab === 'terms' ? 'runTerms' : tab === 'sql' ? 'runSql' : ''",
  });
  assert.match(code, /if \(e\.key === 'F5'\) e\.preventDefault\(\);/);
  assert.match(code, /if \(document\.querySelector\('dialog\[open\]'\) \|\| e\.altKey\) \{[^}]*if \(e\.ctrlKey && key === 'q' && progress\) quit\(\);\s*return;\s*\}\s*if \(e\.key === 'F5' && !e\.ctrlKey\) return run\('reopen'\);/);
  const app = readFileSync(new URL('./App.svelte', import.meta.url), 'utf8');
  // Ctrl+Enter e os outros valem como o botao de cada um: nada durante uma abertura ou consulta
  assert.match(app, /\n {6}runSql: \{ run: \(\) => \(\(tab = 'sql'\), runSql\(\)\), off: busy \|\| !open \|\| !sql\.trim\(\) \},/);
  assert.match(app, /\n {6}runTerms: \{ run: \(\) => \(\(tab = 'terms'\), runTerms\(\)\), off: !canRunTerms \},/);
  // secao 14: F5 / Arquivo > Reabrir sem arquivo aberto = a caixa de escolher arquivo (nunca um banco padrao relativo)
  assert.match(app, /\n {6}reopen: \{ run: reload, off: busy \},/);
  assert.match(appFunction('reload'), /if \(busy\) return;\s*if \(!openedPath\) return browse\(\);\s*dbPath = openedPath;\s*openDatabase\(\);/);
  assert.match(markup('./App.svelte'), /<svelte:window onclick=\{[^}]*\} onkeydown=\{shortcut\} \/>/);
  // Ctrl+Enter do SQL so pela janela (o editor tinha o seu e rodaria duas vezes); a caixa dos termos tem o seu (secao
  // 21: Enter pesquisa, Ctrl+Enter quebra a linha) e para o Enter ali, o atalho da janela nao roda de novo
  assert.doesNotMatch(markup('./App.svelte').match(/<textarea\s+bind:value=\{sql\}[\s\S]*?<\/textarea>/)[0], /onkeydown/);
  assert.match(markup('./App.svelte').match(/<textarea\s+id=\"terms-text\"\s+bind:value=\{termsText\}[\s\S]*?<\/textarea>/)[0], /onkeydown=\{termsKeydown\}/);
  // na grade: Ctrl+C copia a celula, Ctrl+Shift+C a linha, Espaco marca a linha da celula escolhida
  const grid = readFileSync(new URL('./Grid.svelte', import.meta.url), 'utf8');
  assert.match(grid, /event\.ctrlKey && event\.key\.toLowerCase\(\) === 'c' && selected/);
  assert.match(grid, /copy\(event\.shiftKey \? 'row' : 'value'\);/);
  assert.match(grid, /if \(event\.key === ' ' && marks && selected && event\.target\.tagName !== 'INPUT'\) \{\s*event\.preventDefault\(\);\s*marks\.toggle\(selected\.row\);/);
});

// padrao item 1 (topo = Zig) com a secao 14: so o campo do caminho, Abrir... e Exportar... (sem titulo nem rotulo);
// caminho longo mostra o fim (o comeco sai com "..."); arquivo arrastado para a janela abre
test('top bar: path field, Open..., Export... and drag and drop', () => {
  const header = markup('./App.svelte').match(/<header>[\s\S]*?<\/header>/)[0];
  assert.doesNotMatch(header, /<h1|<label/);
  assert.deepEqual(buttonLabels(header), ['Open...', 'Export...']);
  assert.ok(header.indexOf('id="db-path"') < header.indexOf("t('file.open')"));
  assert.match(header, /aria-label=\{t\('header\.database'\)\}/);
  assert.match(header, /<span class="path-view" aria-hidden="true"><bdi dir="ltr">\{dbPath\}<\/bdi><\/span>/);
  const code = readFileSync(new URL('./App.svelte', import.meta.url), 'utf8').replace(/\r\n/g, '\n');
  const view = code.match(/\n {2}\.path-view \{([^}]*)\}/)[1];
  assert.match(view, /direction: rtl;[\s\S]*text-overflow: ellipsis;[\s\S]*white-space: nowrap;/);
  assert.match(code, /\.path input\.elided \{\s*color: transparent;/);
  assert.match(code, /onDragDropEvent\(\(\{ payload \}\) => \{\s*if \(payload\.type !== 'drop'[^\n]*\n\s*openDatabase\(null, payload\.paths\[0\]\);/);
  // arquivo escolhido ou arrastado vai para o campo e abre (abrir outro nao pergunta mais nada)
  assert.match(appFunction('openDatabase'), /const path = \(chosen \?\? dbPath\)\.trim\(\)[^\n]*\n\s*if \(!path\) return browse\(\);\n\s*dbPath = path;/);
  assert.match(appFunction('browse'), /await openDatabase\(null, String\(picked\)\);/);
});

// BRIEF secao 14 (Abrir): o botao Abrir... chama a caixa de escolher arquivo; Enter com o campo vazio tambem; o caminho
// digitado abre com Enter; arquivo que nao existe da so "Arquivo nao encontrado: {caminho}" (sem "Nao foi possivel abrir")
test('Open... opens the file box, empty Enter too, missing file gives the short message', () => {
  const header = markup('./App.svelte').match(/<header>[\s\S]*?<\/header>/)[0];
  assert.match(header, /<button type="button" class="secondary" style:width=\{sameWidth\} use:measureSame onclick=\{browse\} disabled=\{busy\}>\{t\('file\.open'\)\}<\/button>/);
  assert.doesNotMatch(header, /type="submit"|header\.browse|header\.open/);
  assert.match(header, /<form onsubmit=\{openDatabase\}>/);
  const open = appFunction('openDatabase');
  assert.match(open, /const path = \(chosen \?\? dbPath\)\.trim\(\)[^\n]*\n\s*if \(!path\) return browse\(\);/);
  assert.match(open, /showError\(err, String\(err\)\.startsWith\('\[\[err\.badPath\]\]'\) \? undefined : 'status\.openFailed'\);/);
  const backend = readFileSync(new URL('../../src/backend/db_manager.rs', import.meta.url), 'utf8');
  assert.doesNotMatch(backend, /err\.badPath\]\][^"\n]*\(\{e\}\)/); // nunca o texto do sistema
  assert.deepEqual(
    [CATALOG_PT, en, CATALOG_ES].map((c) => [c['err.badPath'], c['file.open']]),
    [['Arquivo não encontrado:', 'Abrir...'], ['File not found:', 'Open...'], ['Archivo no encontrado:', 'Abrir...']],
  );
});

// ordem do app em tudo que o usuario ve: Access, SQLite, DuckDB
test('Access comes first, then SQLite, then DuckDB', () => {
  const app = readFileSync(new URL('./App.svelte', import.meta.url), 'utf8');
  const order = (text, names) => names.map((n) => text.indexOf(n));
  const isSorted = (list) => list.every((v, i) => v >= 0 && (i === 0 || v > list[i - 1]));
  assert.ok(isSorted(order(app, ["'open.access'", "'open.sqlite'", "'open.duckdb'"])));
  const paths = readFileSync(new URL('./paths.js', import.meta.url), 'utf8');
  assert.match(paths, /export const SAVE_FORMATS = \['sqlite', 'duckdb', 'xlsx'\];/); // tipos da caixa de salvar
  assert.ok(isSorted(order(en['header.placeholder'], ['.accdb', '.sqlite', '.duckdb'])));
});

// colunas quase so de NULL pareciam transparentes: celula de dado nao pode ter opacity nem cor apagada
test('grid cells, NULL included, keep full contrast', () => {
  const css = readFileSync(new URL('./Grid.svelte', import.meta.url), 'utf8').match(/<style>([\s\S]*)<\/style>/)[1];
  const rules = [...css.matchAll(/([^{}]+)\{([^}]*)\}/g)].map(([, sel, body]) => [sel.replace(/\/\*[\s\S]*?\*\//g, '').trim(), body]);
  const cellRules = rules.filter(([sel]) => /(^|[\s,])(td|\.null|tbody)/.test(sel));
  assert.ok(cellRules.some(([sel]) => sel === '.null'), 'regra .null');
  for (const [sel, body] of cellRules) {
    assert.doesNotMatch(body, /opacity|var\(--muted\)|filter|mask/, sel);
  }
  // o cabecalho fixo fica por cima das celulas que rolam por baixo dele
  const th = rules.find(([sel]) => sel === 'th')[1];
  assert.match(th, /z-index:\s*1/);
  // cabecalho inteiro: a coluna cresce ate caber nome e valores, sem limite nem reticencias (largura fixa so na
  // coluna que o usuario arrasta, em style; Ajustar coluna volta a caber tudo)
  assert.match(th, /white-space:\s*nowrap/);
  for (const [sel, body] of rules.filter(([sel]) => /^(th|td)\b/.test(sel))) {
    assert.doesNotMatch(body, /max-width|text-overflow|overflow:\s*hidden/, sel);
  }
});

// item 5 do dono: seletor de duas opcoes (nada de checkbox) junto a pesquisa da aba Data, o mesmo par em Settings
// (escopo padrao, gravado); Todas as tabelas lista as achadas e escolher uma abre com a mesma pesquisa
test('Data search scope: two-option selector next to the field and its default in Settings', () => {
  const app = readFileSync(new URL('./App.svelte', import.meta.url), 'utf8');
  const menus = readFileSync(new URL('./menus.js', import.meta.url), 'utf8');
  assert.match(menus, /export const SCOPES = \[\s*\['table', 'scope\.table'\],\s*\['all', 'scope\.all'\],\s*\];/);
  assert.deepEqual([en['scope.table'], en['scope.all']], ['This table', 'All tables']);
  const ui = markup('./App.svelte');
  const bar = ui.match(/<div class="table-bar data-bar">[\s\S]*?\n {8}<\/div>/)[0];
  // o seletor de duas opcoes e um so (snippet choice), usado pela busca da aba Dados e pela aba Termos
  assert.match(bar, /\{@render choice\(SCOPES, scope, setScope, t\('scope\.label'\)\)\}/);
  assert.match(ui, /<div class="scope" role="radiogroup" aria-label=\{label\} title=\{tip\}>\s*\{#each options as \[id, key\]\}\s*<button type="button" role="radio" aria-checked=\{value === id\} class:active=\{value === id\} onclick=\{\(\) => pick\(id\)\}>/);
  assert.doesNotMatch(bar, /checkbox/);
  // Configuracoes > Escopo padrao da busca: os mesmos dois (menus.js), gravado
  assert.match(menus, /\['defaultScope', 'settings\.searchScope', SCOPES\.map\(\(\[id, key\]\) => \[`defaultScope\.\$\{id\}`, key\]\)\],/);
  assert.match(app, /radio\(`defaultScope\.\$\{id\}`, \(\) => setDefaultScope\(id\), defaultScope === id\);/);
  // secao 18 a: o padrao e Todas as tabelas (com Esta tabela o dono buscou na primeira tabela e nao achou nada)
  assert.match(app, /let defaultScope = \$state\(loadSetting\(SCOPE_KEY\) === 'table' \? 'table' : 'all'\);/);
  assert.match(app, /saveSetting\(SCOPE_KEY, next === 'table' \? 'table' : null\);/);
  assert.match(app, /invoke\('search_all_tables', \{ search: words \}\)/);
  assert.match(ui, /onclick=\{\(\) => openFound\(f\.table\)\}>\{t\('found\.item', \{ table: f\.table, count: fmt\(f\.count\) \}\)\}/);
  // decisao 1: a tabela achada abre sem os filtros por valor (a grade mostra o numero da lista)
  assert.match(app, /function openFound\(name\) \{\s*scope = 'table';\s*filters = \[\];\s*openTable\(name, search\);/);
});

// corpo de uma funcao do App.svelte (do nome ate a chave que fecha, com dois espacos de recuo)
const appFunction = (name) =>
  readFileSync(new URL('./App.svelte', import.meta.url), 'utf8').replace(/\r\n/g, '\n').match(
    new RegExp(`\\n  (?:async )?function ${name}\\([^)]*\\) \\{[\\s\\S]*?\\n  \\}`)
  )[0];

// apagar o termo e trocar o escopo antes de 300 ms: o recarregamento agendado continua (a grade ficava filtrada sob o
// campo vazio)
test('switching scope with an empty field keeps the pending table reload', () => {
  assert.match(appFunction('setScope'), /if \(!search\.trim\(\)\) return;\s*clearTimeout\(searchTimer\);\s*runSearch\(\);/);
});

// decisao 4 (igual nas 4 versoes): resposta velha de Todas as tabelas nunca aparece (outro termo, escopo, tabela ou
// arquivo); a pesquisa nova para a antiga no backend (src/backend/tests.rs); falha tira o "Pesquisando" e mostra o erro
test('All tables search: stale answers are dropped and a failure ends the searching state', () => {
  assert.match(appFunction('dropFound'), /searchRun\+\+;\s*found = null;/);
  const all = appFunction('searchAll');
  assert.match(all, /dropFound\(\);\s*const run = searchRun;/);
  assert.equal(count(all, 'if (run === searchRun)'), 2); // resposta e erro
  assert.match(all, /found = \{ tables: null \};\s*showError\(err\);/);
  assert.match(appFunction('onSearch'), /search = event\.currentTarget\.value;\s*offset = 0;[^\n]*\n\s*dropFound\(\);/);
  assert.match(appFunction('setScope'), /scope = next;\s*offset = 0;\s*dropFound\(\);/);
  assert.match(appFunction('openTable'), /if \(tableName !== selectedTable\) \{[^}]*dropFound\(\);\s*\}/);
  assert.match(appFunction('resetTable'), /dropFound\(\);/);
  const ui = markup('./App.svelte');
  assert.match(ui, /\{!found \? t\('found\.searching'\) : found\.tables \? t\('found\.summary'/);
  assert.match(ui, /\{#if found\?\.tables\}\s*\{#each found\.tables as f/);
});

// decisao 2 (igual nas 4 versoes): outro arquivo limpa a pesquisa e o filtro de tabelas e volta ao escopo de Settings
test('opening another file clears the searches and goes back to the default scope', () => {
  assert.match(appFunction('resetTable'), /search = '';\s*scope = defaultScope;/);
  assert.match(appFunction('openDatabase'), /tableText = tableFilter = '';[^]*resetTable\(\);/);
});

// decisao 3: nenhum caminho deixa a tabela sem coluna visivel (Ocultar todas e a caixa da ultima visivel)
test('the Columns dialog never hides the last visible column', () => {
  const dialog = markup('./App.svelte').match(/<dialog\s+bind:this=\{columnsDialog\}[\s\S]*?<\/dialog>/)[0];
  assert.match(dialog, /disabled=\{!hidden\.has\(col\.name\) && shownColumns\.length === 1\}/);
  assert.match(dialog, /onchange=\{\(\) => \(hidden = toggleShown\(hidden, col\.name, columns\.length\)\)\}/);
  assert.match(dialog, /setListed\(hidden, listedColumns\.map\(\(c\) => c\.name\), true, columns\.length\)/);
});

// decisao 5: a grade (Data, Schema e SQL) usa a fonte do app, Segoe UI 14 px como o Go/Wails; nada menor na grade
test('grid text uses the 14 px app font', () => {
  const app = readFileSync(new URL('./App.svelte', import.meta.url), 'utf8');
  assert.match(app, /:global\(body\) \{[^}]*font: 14px\/1\.4 'Segoe UI'/);
  const css = readFileSync(new URL('./Grid.svelte', import.meta.url), 'utf8').match(/<style>([\s\S]*)<\/style>/)[1];
  assert.doesNotMatch(css, /font(-size)?:\s*[\d.]/);
  // revisao 30/11: cabecalho de 1 linha, so o nome, como nas outras 3 (o tipo esta na aba Schema)
  const grid = readFileSync(new URL('./Grid.svelte', import.meta.url), 'utf8');
  assert.doesNotMatch(grid, /<small>\{col\.type\}<\/small>/);
});

// dono: o filtro de tabelas e a pesquisa da aba Data esperam a digitacao parar (300 ms, igual nas 4 versoes);
// Enter vale na hora; a lista de tabelas usa o texto que ja valeu, nao o que esta sendo digitado
test('table filter and Data search wait 300 ms, Enter runs at once', () => {
  const app = readFileSync(new URL('./App.svelte', import.meta.url), 'utf8');
  assert.match(app, /const SEARCH_DELAY_MS = 300;/);
  assert.match(app, /const delayOf = \(event\) => \(event\.key === 'Enter' \? 0 : SEARCH_DELAY_MS\);/);
  assert.match(app, /tableTimer = setTimeout\(\(\) => \(tableFilter = text\), delayOf\(event\)\);/);
  assert.match(app, /searchTimer = setTimeout\(runSearch, delayOf\(event\)\);/);
  assert.match(app, /const words = searchWords\(tableFilter\);/);
  const ui = markup('./App.svelte');
  assert.match(ui, /bind:value=\{tableText\}\s+oninput=\{onTableFilter\}\s+onkeydown=\{\(e\) => e\.key === 'Enter' && onTableFilter\(e\)\}/);
  assert.match(ui, /oninput=\{onSearch\}\s+onkeydown=\{\(e\) => e\.key === 'Enter' && onSearch\(e\)\}/);
});

// dono: colunas do Schema apertadas; so ela ganha 6 px de cada lado da celula (Data e SQL seguem com 10 px)
test('only the Schema grid gets wider cell spacing', () => {
  const app = markup('./App.svelte');
  assert.equal(count(app, '--cell-x='), 1);
  assert.match(app, /<Grid\s+bind:this=\{grid\}\s+bind:selected=\{cell\}\s+--cell-x="16px"\s+columns=\{schemaColumns\}/);
  const css = readFileSync(new URL('./Grid.svelte', import.meta.url), 'utf8').match(/<style>([\s\S]*)<\/style>/)[1];
  assert.match(css, /\n {2}th \{[^}]*padding: 6px var\(--cell-x, 10px\);/);
  assert.match(css, /\n {2}td \{[^}]*padding: 4px var\(--cell-x, 10px\);/);
});

// regra do dono: ~65% da janela entre 420 e 900 px, ate 70% da altura, grade de 1 a 6 colunas, so rola na vertical,
// fonte base na lista, busca no topo
test('Columns... dialog is proportional to the window', () => {
  const app = readFileSync(new URL('./App.svelte', import.meta.url), 'utf8');
  const rule = (sel) => app.match(new RegExp(`\\n  ${sel.replace(/[.[\]]/g, '\\$&')} \\{([^}]*)\\}`))[1];
  assert.match(rule('dialog.columns'), /width: clamp\(420px, 65vw, 900px\);[\s\S]*max-height: 70vh;/);
  const list = rule('.column-list');
  assert.match(list, /repeat\(auto-fill, minmax\(min\(100%, max\(var\(--cell\), calc\(\(100% - 5 \* 4px\) \/ 6\)\)\), 1fr\)\)/);
  assert.match(list, /overflow: hidden auto;/);
  assert.match(rule('.column-list label'), /font-size: inherit;/);
  const dialog = markup('./App.svelte').match(/<dialog\s+bind:this=\{columnsDialog\}[\s\S]*?<\/dialog>/)[0];
  assert.ok(dialog.indexOf('column-search') < dialog.indexOf('column-list'), 'busca acima da lista');
  // adendo 2: Mostrar/Ocultar todas agem so nas colunas listadas (com a busca do dialogo)
  assert.equal(count(dialog, 'setListed(hidden, listedColumns.map((c) => c.name)'), 2);
});

// adendo 3: nome de tabela e de coluna sempre inteiro, sem "...": quebra a linha em vez de cortar (DB4: tabela
// mais longa RANGER_SOM_AIN_DAY, coluna mais longa CIM_PROGRESS_START_DATE; conferido nas capturas)
test('table and column names are never cut with an ellipsis', () => {
  const app = readFileSync(new URL('./App.svelte', import.meta.url), 'utf8');
  const css = app.match(/<style>([\s\S]*)<\/style>/)[1];
  // "..." so no caminho do arquivo no topo (padrao item 1), nunca em nome de tabela ou coluna
  assert.deepEqual([...css.matchAll(/([^{}]+)\{[^}]*text-overflow/g)].map((m) => m[1].replace(/\/\*[\s\S]*?\*\//g, '').trim()), ['.path-view']);
  // nome inteiro numa linha; a lista rola de lado (como Python e Zig), nada cortado
  assert.match(css, /\.table-list \[role='option'\] \{[^}]*white-space: nowrap;/);
  assert.match(css, /\.table-list \{[^}]*overflow: auto;/);
  assert.match(css, /\.column-list label span \{[^}]*overflow-wrap: anywhere;/);
  assert.doesNotMatch(markup('./App.svelte'), /<select[^>]*size=/); // a lista nativa cortava nomes longos
});

// padrao item 24: aba Dados de cima para baixo: (a) busca | Esta tabela | Todas as tabelas | Linhas [100] | Colunas...
// numa linha; (b) filtros so com filtro; (c) a grade (ou as tabelas achadas); (d) "{tabela}: mostrando X de Y linhas"
// embaixo. Sem nome nem contagem acima da grade; Linhas sai da linha das abas
test('Data tab layout: search line, filters, grid, count line', () => {
  const ui = markup('./App.svelte');
  const data = ui.slice(ui.indexOf('<div class="table-bar data-bar">'), ui.indexOf('</main>'));
  const bar = data.match(/<div class="table-bar data-bar">[\s\S]*?\n {8}<\/div>/)[0];
  const order = ['class="search"', '{@render choice(SCOPES, scope, setScope', '{@render rowLimit()}', "t('columns.button')"].map((s) => bar.indexOf(s));
  assert.ok(order.every((v, i) => v >= 0 && (i === 0 || v > order[i - 1])), order.join(','));
  assert.doesNotMatch(bar, /<h2|t\('data\.showing/);
  const at = ['class="table-bar data-bar"', '{#if filters.length}', '<Grid', '<p class="table-info">'].map((s) => data.indexOf(s));
  assert.ok(at.every((v, i) => v >= 0 && (i === 0 || v > at[i - 1])), at.join(','));
  assert.match(data, /<p class="table-info">[\s\S]*t\('data\.showingMatches', \{ table: selectedTable, shown: fmt\(rows\.length\), matching: fmt\(matchCount\) \}\)[\s\S]*t\('data\.showing', \{ table: selectedTable, shown: fmt\(rows\.length\), total: fmt\(rowCount\) \}\)/);
  const tabs = ui.match(/<div class="tabs"[\s\S]*?<\/div>/)[0];
  assert.doesNotMatch(tabs, /<select|rowLimit|limit\.label/);
  assert.equal(count(ui, '{@render rowLimit()}'), 1); // so a aba Dados; a aba SQL sem Linhas, como o Python (revisao 1.4.1)
  assert.equal(en['data.showing'], '{table}: showing {shown} of {total} {total|row|rows}');
  // 1280 px: a linha inteira cabe (a busca estica e nada tem margem automatica empurrando para a linha de baixo)
  const css = readFileSync(new URL('./App.svelte', import.meta.url), 'utf8').match(/<style>([\s\S]*)<\/style>/)[1];
  assert.doesNotMatch(css.match(/\n {2}\.table-bar \.scope \{[^}]*\}/)[0], /margin-left: auto/);
  assert.doesNotMatch(css.match(/\n {2}\.table-bar \.columns-button \{[^}]*\}/)[0], /margin-left: auto/);
});

// padrao item 8 (= Go): a 720 px a barra da aba Data quebra a linha (nada cortado, sem rolagem horizontal); a busca estica
// sem largura maxima (base 160 px, como o Go)
// BRIEF secao 13 h: paginas ◀ ▶ na aba Dados, do tamanho de Linhas: "{tabela}: linhas 1 a 100 de N" (com busca, "de N
// encontradas"); desabilitadas na ponta; outra pesquisa, filtro, tabela ou Linhas volta a pagina 1
test('Data pages: range line, previous and next, back to page 1', () => {
  const app = readFileSync(new URL('./App.svelte', import.meta.url), 'utf8');
  assert.match(appFunction('openTable'), /invoke\('get_table_data', \{ tableName, limit, offset: at, filters: asked,/);
  assert.match(appFunction('openTable'), /\|\| at !== offset\) return;/);
  assert.match(appFunction('goPage'), /offset = Math\.max\(0, offset \+ step \* limit\);\s*openTable\(selectedTable\);/);
  for (const name of ['onSearch', 'setFilters', 'setLimit', 'setScope', 'resetTable']) assert.match(appFunction(name), /offset = 0;/, name);
  assert.match(appFunction('openTable'), /onlyMarked = false;\s*offset = 0;/); // outra tabela
  assert.match(app, /disabled=\{busy \|\| offset === 0\} onclick=\{\(\) => goPage\(-1\)\}>◀<\/button>/);
  assert.match(app, /disabled=\{busy \|\| offset \+ rows\.length >= matchCount\} onclick=\{\(\) => goPage\(1\)\}>▶<\/button>/);
  assert.match(app, /\n {2}\.pages button \{\s*padding: 4px 10px;\s*\}/);
  const pt = (key, values) => CATALOG_PT[key].replace(/\{(\w+)\|([^|}]+)\|([^}]+)\}/g, (_, n, one, many) => (values[n] === '1' ? one : many)).replace(/\{(\w+)\}/g, (_, n) => values[n]);
  assert.equal(pt('data.range', { table: 'T', from: '1', to: '100', total: '36.804' }), 'T: linhas 1 a 100 de 36.804');
  assert.equal(pt('data.rangeMatches', { table: 'T', from: '101', to: '123', matching: '123' }), 'T: linhas 101 a 123 de 123 encontradas');
});

// BRIEF secao 13 f (dono 26/11): nenhum botao maior que os outros numa linha das abas (Dados, SQL, Pesquisa Avancada):
// o mesmo preenchimento dos seletores e campos, centrados na linha (nada encosta na caixa de cima ou de baixo)
test('buttons in a tab row all have the same height', () => {
  const css = readFileSync(new URL('./App.svelte', import.meta.url), 'utf8').replace(/\r\n/g, '\n').match(/<style>([\s\S]*)<\/style>/)[1];
  assert.match(css, /\n {2}\.table-bar \{[^}]*align-items: center;/);
  assert.match(css, /\n {2}\.table-bar button \{\s*padding: 4px 10px;\s*\}/);
  for (const sel of ['.scope button', '.table-bar .columns-button']) {
    assert.match(css.match(new RegExp(`\\n {2}${sel.replace(/\./g, '\\.')} \\{[^}]*\\}`))[0], /padding: 4px 10px;/, sel);
  }
  // revisao 30/11: botoes e campos com 29 px, como Go, Zig e o mockup (linha de 19 px + 4 px); o select do Chromium
  // ignora line-height, entao a altura dele e dada
  assert.match(css, /\n {2}input,\n {2}select,\n {2}button,\n {2}textarea \{[^}]*line-height: 19px;[^}]*padding: 4px 12px;/);
  assert.match(css, /\n {2}\.limit select \{\s*height: 29px;\s*padding: 0 6px;\s*\}/);
  // as linhas com botao: Dados (seletor, Colunas...), SQL (Executar), Pesquisa Avancada (seletores, Pesquisar termos)
  const ui = markup('./App.svelte');
  // secao 22: os da Pesquisa Avancada tem a altura dos do topo (fora da table-bar), todos da mesma largura
  for (const bar of ['<div class="table-bar data-bar">', '<div class="table-bar">\n            <button type="button" title={t(\'sql.runTip\')} onclick={runSql}', '<div class="terms-bar">']) {
    assert.ok(ui.includes(bar), bar);
  }
});

test('narrow window: the Data bar wraps and the search stretches', () => {
  const css = readFileSync(new URL('./App.svelte', import.meta.url), 'utf8').match(/<style>([\s\S]*)<\/style>/)[1];
  assert.match(css, /\n {2}\.table-bar \{[^}]*flex-wrap: wrap;/);
  const search = css.match(/\n {2}\.table-bar \.search \{([^}]*)\}/)[1];
  assert.match(search, /flex: 1 1 160px;/);
  assert.match(search, /min-width: 160px;/);
  assert.doesNotMatch(search, /max-width|400px/);
});

test('the table name above the grid is never squeezed', () => {
  const css = readFileSync(new URL('./App.svelte', import.meta.url), 'utf8').match(/<style>([\s\S]*)<\/style>/)[1];
  assert.match(css, /\.table-bar h2,\s*\.table-bar \.columns-button\s*\{\s*flex-shrink:\s*0;/);
  assert.doesNotMatch(css, /h2[^{]*\{[^}]*(text-overflow|overflow:\s*hidden)/);
});

test('each grid context menu lists an action once', () => {
  const grid = markup('./Grid.svelte');
  const [header, cell] = grid.split('{:else if menu}');
  assert.deepEqual(buttonLabels(header), ['Size column to fit', 'Size all columns to fit', 'Hide this column', 'Columns...', 'Show all columns']);
  // padrao item 14 (= Go): primeiro os filtros por valor (so na aba Data), depois copiar celula / linha / com cabecalho
  // depois de copiar, os itens de quem usa a grade (texto vindo de fora; a seta e a do item com submenu)
  assert.deepEqual(buttonLabels(cell), ['Filter by this value', 'Clear filters', 'Copy value', 'Copy row', 'Copy row with header', '▸']);
  assert.ok(cell.indexOf('{#if actions}') < cell.indexOf("t('grid.filterValue')") && cell.indexOf('{/if}') < cell.indexOf("t('grid.copyValue')"));
  assert.match(cell, /use:focusNow onclick=\{\(\) => copy\('value'\)\}/);
  assert.ok(cell.indexOf("t('grid.copyRowHeader')") < cell.indexOf('{#each extra as entry, i}'));
  const app = readFileSync(new URL('./App.svelte', import.meta.url), 'utf8');
  // aba Dados (item 31): marcar ou desmarcar a linha, Exportar linhas marcadas > CSV... / Excel (.xlsx)..., Desmarcar todas
  assert.match(app, /let dataExtra = \$derived\(\[\s*\{ label: t\('edit\.mark'\), run: toggleMark \},\s*\{ label: t\('marks\.export'\), off: !canExport\('marked'\), items: exportItems\('marked', \['csv', 'xlsx'\]\) \},\s*\{ label: t\('edit\.unmarkAll'\), off: !markedRows\.length, run: unmarkAll \},\s*\]\);/);
  // aba Termos (item 32): os 3 copiar de sempre, as linhas encontradas da tabela e o relatorio nos 4 formatos
  assert.match(app, /let termsExtra = \$derived\(\[\s*\{ label: t\('terms\.copyHits'\), run: copyTermHits \},\s*\{ label: t\('export\.terms'\), off: !canExport\('terms'\), items: exportItems\('terms', \['xlsx', 'csv', 'sqlite', 'duckdb'\]\) \},\s*\]\);/);
});

// item 31: primeira coluna da grade de Dados = caixa de marcar, estreita e sem titulo (dica no cabecalho); as marcadas
// no topo; embaixo da grade ", N marcadas" e, so com marcas, a caixa "So as marcadas" (= Exibir > So as linhas marcadas)
test('Data grid: mark column, marked rows on top, only-marked box', () => {
  const grid = markup('./Grid.svelte');
  assert.match(grid, /\{#if marks\}<th class="mark" title=\{t\('marks\.tip'\)\}><\/th>\{\/if\}\s*\{#each columns as col, c \(c\)\}/);
  assert.match(grid, /<td class="mark"><input type="checkbox" aria-label=\{t\('marks\.tip'\)\} checked=\{marks\.has\(row\)\} onchange=\{\(\) => marks\.toggle\(row\)\} \/><\/td>/);
  const app = readFileSync(new URL('./App.svelte', import.meta.url), 'utf8');
  assert.match(app, /let shownRows = \$derived\(gridRows\(markedRows, rows, showOnly\)\);/);
  assert.match(app, /rows=\{shownColumns\.length \? shownRows : \[\]\}/);
  assert.match(app, /marks=\{\{ has: \(row\) => markedRows\.includes\(row\), toggle: toggleMark \}\}\s*extra=\{dataExtra\}/);
  // as marcas sao por tabela e duram enquanto o arquivo estiver aberto: fechar, abrir outro e reabrir limpam
  assert.match(appFunction('resetTable'), /marks = new Map\(\);\s*onlyMarked = false;/);
  // "So as marcadas" desliga quando a tabela fica sem marcas e ao trocar de tabela (nao volta ligado sozinho)
  assert.match(appFunction('setMarks'), /if \(!list\.length && table === selectedTable\) onlyMarked = false;/);
  assert.match(appFunction('openTable'), /filters = \[\];\s*onlyMarked = false;/);
  // sem rowid (view) a marcada entraria no fim: a tabela e relida e elas voltam na ordem dela
  assert.match(appFunction('toggleMark'), /setMarks\(selectedTable, toggleMarked\(markedRows, row\)\);\s*if \(typeof row\[ROW_ID\] !== 'number'\) openTable\(selectedTable\);/);
  // a consulta manda as identidades das marcadas e recebe as linhas delas a parte (qualquer que seja a pesquisa)
  assert.match(appFunction('openTable'), /marked: \(marked \?\? \[\]\)\.map\(\(row\) => row\[ROW_ID\]\), sort: dataSort \}\),/);
  assert.match(appFunction('openTable'), /rows = withIds\(page\.rows, page\.ids\);[^\n]*\n[^\n]*\n\s*if \(marked && marks\.get\(tableName\) === marked\) setMarks\(tableName, withIds\(page\.marked, page\.marked_ids\)\);/);
  const ui = markup('./App.svelte');
  const info = ui.slice(ui.lastIndexOf('<p class="table-info">'), ui.indexOf('</main>'));
  assert.match(info, /\{markedRows\.length \? t\('marks\.count', \{ count: fmt\(markedRows\.length\) \}\) : ''\}/);
  assert.match(info, /\{#if markedRows\.length\}\s*<label class="only-marked"><input type="checkbox" checked=\{showOnly\} onchange=\{\(e\) => \(onlyMarked = e\.currentTarget\.checked\)\} \/>\{t\('marks\.only'\)\}<\/label>\s*\{\/if\}/);
  assert.match(app, /\n {6}onlyMarked: \{ run: \(\) => \(onlyMarked = !showOnly\), on: showOnly, off: !markedRows\.length \},/);
  assert.match(app, /\n {6}mark: \{ run: \(\) => toggleMark\(cell\.row\), off: !onData \},/);
  assert.match(app, /\n {6}unmarkAll: \{ run: unmarkAll, off: !markedRows\.length \},/);
});

// secao 22 (mockup v8 aprovado pelo dono): rotulo e caixa; "N linhas de entrada" | Limpar Pesquisar (Cancelar enquanto
// roda); linha tenue; o resultado (resumo ou progresso, tabelas e grade, a contagem); Preferencias... | Exportar...
// Copiar Dados Salvar; linha tenue; os nao encontrados com Copiar embaixo a direita. Resultado velho nunca aparece
test('Terms tab: label and box, Clear and Search, faint lines, result, actions, not found (section 22)', () => {
  const ui = markup('./App.svelte');
  const terms = ui.slice(ui.indexOf("{:else if tab === 'terms'}"), ui.indexOf('{:else if !selectedTable}'));
  const order = [
    '<div class="terms-tab">',
    "<label class=\"terms-label\" for=\"terms-text\">{t('terms.label')}</label>",
    'bind:value={termsText}',
    'onkeydown={termsKeydown}',
    '<div class="terms-bar">',
    "t('terms.lines', { count: fmt(inputLines) })", // as linhas da caixa (secao 22)
    "onclick={clearTerms} disabled={!termsText && !termsResult}>{t('terms.clear')}",
    "onclick={runTerms} disabled={!canRunTerms}>{t('terms.search')}",
    '<hr class="faint" />',
    '<section class="terms-result" aria-labelledby="terms-summary">',
    '<h2 id="terms-summary">',
    't(termsKey(termsResult), termsValues(termsResult))',
    '<div class="terms-found">',
    "t('found.item'",
    '<Grid',
    "t('data.showingMatches'",
    '<div class="terms-actions">',
    "onclick={() => openPrefs(false)}>{t('terms.preferences')}",
    "disabled={!canExport('terms')}",
    "{t('header.export')}",
    '<div class="dropdown end up" role="menu" aria-label={t(\'export.terms\')}>{@render menuItems(TERMS_EXPORT, 0)}</div>',
    "onclick={copyTermHits} disabled={!termsTable}>{t('terms.copyRows')}",
    "onclick={() => startExport('terms', 'xlsx')} disabled={!canExport('terms')}>{t('file.save')}",
    '<hr class="faint" />',
    "t('terms.notFound'",
    '<textarea readonly rows="5"',
    "onclick={copyNotFound} disabled={!termsResult?.notFound.length}>{t('status.copy')}",
  ].map((needle, i, all) => (all.at = terms.indexOf(needle, i ? all.at + 1 : 0))); // cada um depois do anterior
  assert.ok(order.every((v) => v >= 0), order.join(','));
  // revisao 1.4.1: os px do mockup v8, os mesmos nas 4 (termos 170, nao encontrados 110, com a borda)
  const sizes = readFileSync(new URL('./App.svelte', import.meta.url), 'utf8').replace(/\r\n/g, '\n');
  assert.match(sizes, /\n {2}\.terms-tab > textarea \{\n {4}box-sizing: border-box;\n {4}height: 170px;\n {2}\}/);
  assert.match(sizes, /\n {2}\.not-found textarea \{\n {4}box-sizing: border-box;\n {4}height: 110px;\n {2}\}/);
  assert.match(terms, /placeholder=\{t\('terms\.hint'\)\}/);
  // saem os seletores em caixa da aba (vao para Preferencias...) e a moldura; todo botao com a mesma largura; em
  // destaque (sem a classe secondary) so Pesquisar, Salvar e o Copiar dos nao encontrados
  assert.doesNotMatch(terms, /@render choice|class="separator"|terms-out|not-found-box/);
  // o Cancelar da busca esta na janela de progresso (revisao 30/11), nao no lugar do Pesquisar
  assert.equal(count(terms, 'style:width={sameWidth}'), 7); // Limpar, Pesquisar, Preferencias..., Exportar..., Copiar Dados, Salvar, Copiar
  const css = readFileSync(new URL('./App.svelte', import.meta.url), 'utf8').match(/<style>([\s\S]*)<\/style>/)[1];
  assert.match(css, /\n {2}\.terms-tab \{[^}]*overflow-y: auto;/); // a aba rola quando nao cabe
  assert.match(css, /\n {2}hr\.faint \{[^}]*height: 1px;[^}]*background: color-mix\(in srgb, var\(--text\) 10%, var\(--bg\)\);/);
  assert.doesNotMatch(css.match(/\n {2}\.terms-tab > \.terms-result \{[^}]*\}/)[0], /border/);
  assert.match(css, /\n {2}\.not-found button \{\s*align-self: flex-end;/);
  assert.match(css, /\n {2}\.dropdown\.up \{\s*top: auto;\s*bottom: 100%;/);
  assert.match(readFileSync(new URL('./App.svelte', import.meta.url), 'utf8'), /const TERMS_EXPORT = EXPORT_MENU\.find\(\(\[id\]\) => id === 'export\.terms'\)\[2\];/);
  assert.match(appFunction('clearTerms'), /termsText = '';\s*dropTerms\(\);/);
  // Enter pesquisa; Ctrl+Enter quebra a linha (no cursor); o Enter nao chega ao atalho da janela
  const keys = appFunction('termsKeydown');
  assert.match(keys, /if \(e\.key !== 'Enter' \|\| e\.shiftKey \|\| e\.altKey\) return;\s*e\.preventDefault\(\);\s*e\.stopPropagation\(\);\s*if \(!e\.ctrlKey\) return runTerms\(\);/);
  assert.match(keys, /box\.setRangeText\('\\n', box\.selectionStart, box\.selectionEnd, 'end'\);\s*termsText = box\.value;/);
  // revisao 30/11: o Pesquisar fica no lugar durante a busca; o Cancelar esta na janela de progresso (como nas outras 3)
  assert.match(terms, /<button type="button" style:width=\{sameWidth\} onclick=\{runTerms\} disabled=\{!canRunTerms\}>\{t\('terms\.search'\)\}<\/button>\s*<\/div>/);
  const app = readFileSync(new URL('./App.svelte', import.meta.url), 'utf8');
  assert.match(app, /\['terms', 'tabs\.terms'\],\s*\];/); // a aba depois de SQL
  // Preferencias (secao 22): as desta pesquisa comecam nos padroes gravados (Todas as tabelas, secao 17; as duas caixas
  // de ignorar marcadas); Configuracoes > Preferencias... grava e ja aplica
  assert.match(app, /let termsScope = \$state\(savedPrefs\.scope\);/);
  assert.match(app, /let termList = \$derived\(parseTerms\(termsText, ignore\)\);/);
  assert.match(appFunction('loadTermPrefs'), /const scope = loadSetting\(TERMS_SCOPE_KEY\) === 'table' \? 'table' : 'all';/);
  assert.match(appFunction('savePrefs'), /applyTermPrefs\(terms\);\s*if \(!general\) return;/);
  assert.doesNotMatch(appFunction('setDefaultScope'), /termsScope/);
  assert.match(appFunction('runTerms'), /const table = termsScope === 'table' \? selectedTable : null;[\s\S]*termsResult = \{ terms, only: table, \.\.\.termsOutcome\(terms, hits\) \};\s*showStatus\(termsKey\(termsResult\), termsValues\(termsResult\)\);/);
  const run = appFunction('runTerms');
  assert.match(run, /const hits = await invoke\('search_terms', \{ terms, ignore, whole: match === 'whole', table \}\);\s*if \(run !== termsRun\) return;/);
  assert.match(run, /if \(termsResult\.tables\.length\) await openTermsTable\(termsResult\.tables\[0\]\.table\);/); // a primeira ja escolhida
  assert.match(appFunction('dropTerms'), /termsRun\+\+;\s*termsWork = null;\s*termsResult = null;/);
  // a grade: limite de linhas como em Dados (Linhas 100/500/1000)
  assert.match(appFunction('openTermsTable'), /const page = await invoke\('terms_rows', \{ table, limit \}\);\s*if \(run === termsRun && table === termsTable\) termsPage = page;/);
  // restaurado (apagado na reescrita de 29/11): o resumo, a busca nova limpa a anterior, Linhas recarrega a grade e os
  // textos dos botoes nos 3 idiomas
  assert.match(app, /const termsKey = \(r\) => \(r\.only \? 'terms\.summaryIn' : 'terms\.summary'\);/);
  assert.match(app, /const termsValues = \(r\) => \(\{[^\n]*table: r\.only \}\);/);
  assert.match(run, /dropTerms\(\);\s*const run = termsRun;/);
  assert.match(appFunction('resetTable'), /dropTerms\(\);/);
  assert.match(appFunction('setLimit'), /limit = next;\s*offset = 0;\s*openTable\(selectedTable\);\s*if \(termsTable\) openTermsTable\(termsTable\);/);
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

// item 11 do dono, como o menu do cabecalho do ImGui: Ajustar coluna/todas em toda grade (a borda do cabecalho
// arrasta a largura); na aba Data a lista das colunas com marca (clique alterna, menu aberto), sem ocultar a ultima
test('header menu sizes columns in every grid and lists the Data columns to show or hide', () => {
  const code = readFileSync(new URL('./Grid.svelte', import.meta.url), 'utf8');
  assert.match(code, /const th = event\.target\.closest\('th\[data-c\]'\);/); // cabecalho de qualquer grade
  const header = markup('./Grid.svelte').split('{:else if menu}')[0];
  assert.ok(header.indexOf("t('grid.fitAll')") < header.indexOf('{#if actions}'), 'ajustar fora do if actions');
  assert.match(header, /\{#each actions\.all as col \(col\.name\)\}/);
  assert.match(header, /role="menuitemcheckbox"\s+aria-checked=\{shown\}\s+disabled=\{shown && last\}/);
  assert.match(header, /e\.stopPropagation\(\);[^}]*actions\.hide\(col\.name\);/);
  assert.match(header, /disabled=\{last\} onclick=\{\(\) => act\('hide', menu\.header\)\}/);
  assert.match(code, /onpointerdown=\{\(e\) => startResize\(e, col\.name\)\}/);
  assert.equal(count(code, 'style={sized(col.name)}'), 2); // cabecalho e celulas da coluna
  const app = readFileSync(new URL('./App.svelte', import.meta.url), 'utf8');
  assert.match(app, /hide: \(name\) => \(hidden = toggleShown\(hidden, name, columns\.length\)\)/);
  assert.match(app, /actions=\{\{ \.\.\.gridActions, all: columns, hidden, filtered: filters\.length > 0 \}\}/);
});

// log copiavel: View > Log abre o painel (texto selecionavel, Ctrl+C), Copiar tudo; barra de status: botao direito > Copiar
test('log panel and status bar text can be copied', () => {
  const app = markup('./App.svelte');
  // Exibir > Log (menus.js) e item marcavel: o snippet dos menus desenha menuitemcheckbox para todo comando com `on`
  assert.match(readFileSync(new URL('./menus.js', import.meta.url), 'utf8'), /\['log', 'view\.log', 'Ctrl\+L'\],/);
  assert.match(readFileSync(new URL('./App.svelte', import.meta.url), 'utf8'), /\n {6}log: \{ run: \(\) => setLog\(!logOpen\), on: logOpen \},/);
  assert.match(app, /role=\{command\.on === undefined \? 'menuitem' : command\.radio \? 'menuitemradio' : 'menuitemcheckbox'\}\s*aria-checked=\{command\.on\}/);
  assert.match(app, /<textarea bind:this=\{logArea\} readonly value=\{logText\}/);
  assert.match(app, /<footer\s+class="statusbar"[\s\S]*?oncontextmenu=\{openStatusMenu\}/);
  assert.match(app, /onclick=\{copyStatus\}>\{t\('status.copy'\)\}/);
});

// padrao item 2 (barra de baixo = Go): seta do log e mensagem a esquerda; nao lidos, colunas ocultas e modo de leitura a
// direita, sem o rotulo da stack (fica no Sobre); ao abrir, "Aberto: <nome> (<n> tabelas)" sem o caminho
test('bottom bar: log arrow and message, then unread, hidden columns and read mode', () => {
  const bar = markup('./App.svelte').match(/<footer[\s\S]*?<\/footer>/)[0];
  const order = ['class="log-toggle"', 'class="message"', 'class="badge"', "'status.hiddenOne'", "t('status.via'"];
  const at = order.map((needle) => bar.indexOf(needle));
  assert.ok(at.every((v, i) => v >= 0 && (i === 0 || v > at[i - 1])), at.join(','));
  assert.doesNotMatch(bar, /app\.stack|class="stack"/);
  assert.ok(!('app.stack' in en));
  assert.match(appFunction('openDatabase'), /showStatus\('status\.opened', \{ name: baseName\(opened\.path\), count: fmt\(tables\.length\) \}\)/);
  assert.equal(en['status.opened'], 'Loaded: {name} ({count} {count|table|tables})');
});

// REGRA_X11: aviso curto (3 linhas), link Ajuda clicavel (abre o navegador), comando com botao Copiar, sem URL crua
test('X11 warning is short, with a clickable Help link and a Copy command button', () => {
  const app = markup('./App.svelte');
  const dialog = app.match(/<dialog bind:this=\{x11Dialog\}[\s\S]*?<\/dialog>/)[0];
  assert.match(dialog, /<a href=\{x11\?\.link\} onclick=\{\(e\) => openLink\(e, x11\.link\)\}[\s\S]*?>\{t\('x11\.help'\)\}<\/a>/);
  assert.match(dialog, /<code>\{x11\.command\}<\/code>/);
  assert.match(dialog, /onclick=\{\(\) => copyText\(x11\.command\)\}>\{t\('x11\.copy'\)\}/);
  for (const key of ['x11.wayland', 'x11.noDisplay', 'x11.noServer']) {
    assert.doesNotMatch(en[key], /https?:|\.\.\./, key);
    assert.ok(en[key].length <= 45, key);
    assert.doesNotMatch(en[key], /Missing|Falta/, key); // o fato direto, sem rotulo
  }
});

// REGRA_VISUAL "Painel de Log": recolhido ao abrir, seta no log e na barra, View > Log, Ctrl+L, ~10% da altura (3
// linhas a 25%), a letra unica do app (secao 18 e), linhas sem "..."
test('log panel collapses and expands in one click and always starts closed', () => {
  const app = readFileSync(new URL('./App.svelte', import.meta.url), 'utf8');
  // secao 18 d: o Log sempre comeca FECHADO (nada gravado: o dono viu o Log aberto ao abrir)
  assert.match(app, /let logOpen = \$state\(false\);/);
  assert.doesNotMatch(app, /LOG_KEY/);
  assert.equal(count(app, 'onclick={() => setLog(false)}'), 1); // seta do cabecalho do log
  assert.equal(count(app, 'onclick={() => setLog(!logOpen)}'), 1); // seta da barra de status
  assert.match(app, /\n {6}log: \{ run: \(\) => setLog\(!logOpen\), on: logOpen \},/); // Exibir > Log e Ctrl+L
  assert.match(appFunction('shortcut'), /\n\s*l: 'log',/);
  assert.match(app, /onclick=\{\(\) => setLog\(true\)\}>\{headline\.text\}/);
  const css = app.match(/<style>([\s\S]*)<\/style>/)[1];
  assert.match(css, /\.log textarea \{[^}]*height: 10vh;[^}]*min-height: calc\(3 \* 1\.4em \+ 10px\);[^}]*max-height: 25vh;[^}]*font-size: inherit;/);
  for (const [key, text] of Object.entries(en)) if (key.startsWith('status.')) assert.doesNotMatch(text, /\.\.\./, key);
});

// REGRA_VISUAL "Dialogos: sempre com OK": todo dialogo tem botao visivel de fechar/OK; Enter = botao padrao; Esc fecha
test('every dialog has a visible default button, Enter and Esc', () => {
  const app = markup('./App.svelte');
  const dialogs = [...app.matchAll(/<dialog[\s\S]*?<\/dialog>/g)].map((m) => m[0]);
  // Sobre, X11, pergunta com botoes (sair, exportacao em andamento, tabela inteira/linhas encontradas), Preferencias
  // (secao 22), Colunas, progresso
  assert.equal(dialogs.length, 6);
  // a pergunta desenha os botoes da lista: o primary e o padrao (toda pergunta de App.svelte tem um)
  for (const d of dialogs) assert.match(d, /<button type="button" class="[^"]*default[^"]*"|class=\{button\.primary \? 'default' : 'secondary'\}/, d.slice(0, 80));
  const code = readFileSync(new URL('./App.svelte', import.meta.url), 'utf8');
  for (const asked of code.matchAll(/await ask\(\{[\s\S]*?buttons: \[([\s\S]*?)\],/g)) assert.equal(count(asked[1], 'primary: true'), 1, asked[1]);
  for (const name of ['aboutDialog', 'x11Dialog', 'progressDialog', 'askDialog', 'prefsDialog']) {
    assert.ok(code.includes(`${name}.querySelector('button.default')`), name); // foco inicial no botao padrao
  }
  assert.match(code, /onkeydown=\{\(e\) => e\.key === 'Enter' && columnsDialog\.close\(\)\}/);
  // Esc cancela o que a janela mostra: a exportacao ou a busca de termos (revisao 30/11)
  assert.match(code, /oncancel=\{\(e\) => \{\s*e\.preventDefault\(\);\s*invoke\(progress\?\.terms \? 'cancel_terms' : 'cancel_export'\);/);
});

// secao 18 e (o dono viu tamanhos diferentes na Pesquisa Avancada): uma letra so, Segoe UI 14 px, em todas as abas,
// caixas, grades e rotulos: o tamanho e a familia so no body; o resto herda (nada de 11/12/15 px nem de monospace)
test('one font: Segoe UI 14 px everywhere', () => {
  for (const file of ['./App.svelte', './Grid.svelte']) {
    const css = readFileSync(new URL(file, import.meta.url), 'utf8').match(/<style>([\s\S]*)<\/style>/)[1];
    assert.doesNotMatch(css, /font-size: (?!inherit)/, file);
    assert.doesNotMatch(css, /monospace|Consolas|font-family: (?!inherit)/, file);
  }
  const app = readFileSync(new URL('./App.svelte', import.meta.url), 'utf8');
  assert.match(app, /:global\(body\) \{[^}]*font: 14px\/1\.4 'Segoe UI'/);
  assert.equal(count(app, 'font: 14px'), 1);
});

test('revisao 30/11: contagem das linhas da caixa, Enter, largura e nomes dos grupos nas Preferencias', () => {
  const app = readFileSync(new URL('./App.svelte', import.meta.url), 'utf8');
  assert.match(app, /let inputLines = \$derived\(termLines\(termsText\)\.length\);/);
  assert.match(app, /\{t\('terms\.lines', \{ count: fmt\(inputLines\) \}\)\}/);
  assert.match(app, /<dialog bind:this=\{prefsDialog\} class="prefs".*onkeydown=\{prefsKey\}>/);
  assert.match(app, /if \(!enterIsOk\(e\.key, b && \{ role: b\.getAttribute\('role'\) \}\)\) return;\s*e\.preventDefault\(\);\s*savePrefs\(\);/);
  assert.match(app, /<input type="radio" name=\{title\}/); // um grupo por pergunta: as setas andam dentro dele
  assert.match(app, /\n  button \{[^}]*font-weight: 400;[^}]*box-sizing: border-box;/);
  assert.match(app, /style:width=\{pairWidth\} onclick=\{savePrefs\}/);
  assert.match(app, /sameWidth = `\$\{sameButtonWidth\(widths\(SAME_KEYS\)\)\}px`;\s*pairWidth = `\$\{sameButtonWidth\(widths\(PAIR_KEYS\)\)\}px`;/);
  assert.match(app, /probe\.style\.cssText = '[^']*padding: 0; border: 0'/); // so o texto, a margem entra uma vez
});

test('revisao 30/11: Executar do SQL neutro, como nas outras 3 (em destaque so as acoes principais da Pesquisa Avancada)', () => {
  const app = readFileSync(new URL('./App.svelte', import.meta.url), 'utf8');
  assert.match(app, /onclick=\{runSql\}[^>]*class="secondary">\{t\('sql\.run'\)\}/);
});

test('revisao 30/11: busca com a janela de progresso, lateral e configuracoes em arquivo, como nas outras 3', () => {
  const app = readFileSync(new URL('./App.svelte', import.meta.url), 'utf8');
  const run = app.slice(app.indexOf('async function runTerms()'), app.indexOf('async function runExport('));
  assert.match(run, /progress = \{ label: t\('tabs\.terms'\), terms: true[^}]*\};\s*progressDialog\.showModal\(\);/);
  assert.match(run, /if \(progress\?\.terms\) \{\s*progress = null;\s*progressDialog\.close\(\);/);
  assert.match(app, /invoke\(progress\.terms \? 'cancel_terms' : 'cancel_export'\)/);
  assert.doesNotMatch(app, /onclick=\{\(\) => invoke\('cancel_terms'\)\}/); // sem o Cancelar no lugar do Pesquisar
  assert.doesNotMatch(app, /SAME_KEYS = \[[^\]]*common\.cancel/);
  assert.doesNotMatch(app, /<label for="table-filter">/); // sem o rotulo "Tabelas (x/y)" em cima do filtro
  assert.match(app, /<nav aria-label=\{t\('tables\.list'\)\} style:width=\{`\$\{navWidth\}px`\}>/);
  assert.match(app, /class="nav-resize" role="separator"[^>]*onpointerdown=\{startNavResize\}/);
  assert.match(app, /\.table-list \[role='option'\] \{[^}]*white-space: nowrap;/);
  assert.match(app, /const SETTINGS = window\.__MDB2SQL_SETTINGS__ \?\? \{\};/);
  assert.match(app, /invoke\('save_setting', \{ key, value: value \|\| null \}\)/);
  assert.doesNotMatch(app, /localStorage\.setItem/);
  // revisao 1.4.1: save_setting fora da thread da janela, e toda trava com into_inner (nenhum lock().map_err/unwrap)
  const main = readFileSync(new URL('../../src/main.rs', import.meta.url), 'utf8');
  assert.match(main, /#\[tauri::command\(async\)\]\r?\nfn save_setting\(state: State<'_, AppState>/);
  assert.doesNotMatch(main, /\.lock\(\)\.(map_err|unwrap\(\))/);
});

test('revisao 30/11: paleta escura do mockup v8 e cantos de 4 px, como Go e Zig', () => {
  const app = readFileSync(new URL('./App.svelte', import.meta.url), 'utf8');
  const dark = app.slice(app.indexOf('@media (prefers-color-scheme: dark)'));
  for (const [v, c] of [['--bg', '#1b1f24'], ['--surface', '#22272e'], ['--border', '#3a414b'], ['--accent', '#5aa0f0'], ['--accent-text', '#0b1a2b'], ['--row-alt', '#262b32']]) {
    assert.ok(dark.includes(`${v}: ${c};`), v);
  }
  assert.doesNotMatch(app, /border-radius: 6px/);
});

test('revisao 30/11: o cabecalho da aba Dados ordena a tabela inteira no banco, como as outras 3', () => {
  const app = readFileSync(new URL('./App.svelte', import.meta.url), 'utf8');
  const grid = readFileSync(new URL('./Grid.svelte', import.meta.url), 'utf8');
  assert.match(app, /dataSort = dataSort\?\.column !== column \? \{ column, desc: false \} : !dataSort\.desc \? \{ column, desc: true \} : null;\s*offset = 0;\s*openTable\(selectedTable\);/);
  assert.match(app, /invoke\('get_table_data', \{[^}]*sort: dataSort \}\)/);
  assert.match(app, /dataSort = null; \/\/ outra tabela/);
  assert.match(app, /sort=\{dataSort\}\s*onsort=\{sortBy\}/);
  assert.match(grid, /aria-sort=\{sort\?\.column === col\.name \? \(sort\.desc \? 'descending' : 'ascending'\) : undefined\}/);
  assert.match(grid, /<button type="button" class="sort-head" onclick=\{\(\) => onsort\(col\.name\)\}/);
  assert.match(grid, /\.sort-head:focus-visible \{/);
});
