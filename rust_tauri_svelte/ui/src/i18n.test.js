// Idiomas: os 3 catalogos tem as mesmas chaves e os mesmos {valores}, todo t('chave') usado existe, e nenhum
// texto de tela fica fora do catalogo (texto solto ou atributo fixo no markup dos .svelte).
import assert from 'node:assert/strict';
import { readdirSync, readFileSync } from 'node:fs';
import { test } from 'node:test';
import { CATALOGS, LANGS, describe, translator } from './i18n.js';

// todas as telas (.svelte): o App e os componentes que sairam dele na onda 4, e a grade
const SOURCES = readdirSync(new URL('.', import.meta.url)).filter((f) => f.endsWith('.svelte')).map((f) => `./${f}`);
// o script que saiu do App.svelte (onda 4): estado e fluxos em .svelte.js, com os t('chave') que eram do App
const MODULES = readdirSync(new URL('.', import.meta.url)).filter((f) => f.endsWith('.svelte.js')).map((f) => `./${f}`);
const read = (file) => readFileSync(new URL(file, import.meta.url), 'utf8');
// {nome} e {nome|singular|plural}: o nome do valor conta uma vez
const placeholders = (text) => [...new Set([...text.matchAll(/\{(\w+)(?:\|[^}]*)?\}/g)].map((m) => m[1]))].sort();

test('the three catalogs have the same keys and the same {values}', () => {
  assert.deepEqual(LANGS.map(([code]) => code), ['en', 'pt-BR', 'es']);
  const en = CATALOGS.en;
  for (const [code] of LANGS) {
    const catalog = CATALOGS[code];
    assert.deepEqual(Object.keys(catalog).sort(), Object.keys(en).sort(), code);
    for (const [key, text] of Object.entries(catalog)) {
      assert.ok(text.trim(), `${code} ${key} vazio`);
      assert.deepEqual(placeholders(text), placeholders(en[key]), `${code} ${key}`);
    }
  }
});

test('every key used in the screens exists in the catalog', () => {
  for (const file of [...SOURCES, ...MODULES]) {
    for (const [, key] of read(file).matchAll(/\bt\('([\w.]+)'/g)) assert.ok(key in CATALOGS.en, `${file}: ${key}`);
  }
  // chaves montadas no codigo: [[chave]] do backend, status.<step> do progresso, save.<formato>
  const backend = ['main.rs', 'backend/db_manager.rs', 'backend/export.rs', 'backend/sqlite_io.rs', 'backend/access.rs']
    .map((file) => readFileSync(new URL(`../../src/${file}`, import.meta.url), 'utf8'))
    .join(' ');
  // a frase do progresso da abertura (database.svelte.js openProgress: uma so para os passos Read e Convert)
  assert.ok('status.converting' in CATALOGS.en);
  for (const format of ['sqlite', 'duckdb', 'xlsx', 'csv']) assert.ok(`save.${format}` in CATALOGS.en && `format.${format}` in CATALOGS.en);
  for (const unit of ['Tables', 'Rows']) {
    for (const sheets of ['', 'Sheets']) assert.ok(`status.exported${unit}${sheets}` in CATALOGS.en === !sheets, unit + sheets); // dono 31/12: sem "em N abas"
  }
  for (const [, key] of backend.matchAll(/\[\[(\w+\.[\w.]+)\]\]/g)) assert.ok(key in CATALOGS.en, `backend: ${key}`);
});

test('no screen text outside the catalogs', () => {
  for (const file of SOURCES) {
    let text = read(file)
      .replace(/<script>[\s\S]*?<\/script>/, '')
      .replace(/<style>[\s\S]*?<\/style>/, '')
      .replace(/<!--[\s\S]*?-->/g, '');
    // expressoes {...} (com chaves dentro) saem; o que sobra entre tags tem de ser so simbolo
    let previous;
    do {
      previous = text;
      text = text.replace(/\{[^{}]*\}/g, '');
    } while (text !== previous);
    for (const [, attr, value] of text.matchAll(/\b(title|placeholder|aria-label|alt)="([^"]*)"/g)) {
      assert.doesNotMatch(value, /\p{L}{2,}/u, `${file}: ${attr}="${value}" fora do catalogo`);
    }
    for (const [, between] of text.matchAll(/>([^<]+)</g)) {
      assert.doesNotMatch(between, /\p{L}/u, `${file}: texto "${between.trim()}" fora do catalogo`);
    }
  }
});

// tela sem instrucao, sem tom professoral e sem copyright; dica de uma linha curta
test('catalog texts are short and plain', () => {
  const preachy = /verifique|lembre-se|aten[cç][aã]o|make sure|remember to|please|by the way|copyright|\(c\) 20/i;
  for (const [code, catalog] of Object.entries(CATALOGS)) {
    for (const [key, text] of Object.entries(catalog)) {
      assert.doesNotMatch(text, preachy, `${code} ${key}`);
      if (key.endsWith('Tip')) assert.ok(text.length <= 45 && !text.includes('. '), `${code} ${key}: ${text}`);
    }
  }
});

// Schema: o titulo da coluna de nulidade era "Null"/"Nulo" e parecia um valor NULL sobre os YES/NO
test('Schema titles name the nullability column, never just NULL', () => {
  const titles = (code) => ['schema.column', 'schema.type', 'schema.nullable'].map((key) => CATALOGS[code][key]);
  assert.deepEqual(titles('en'), ['Column', 'Type', 'Nullable']);
  assert.deepEqual(titles('pt-BR'), ['Coluna', 'Tipo', 'Aceita nulo']);
  assert.deepEqual(titles('es'), ['Columna', 'Tipo', 'Admite nulo']);
  // padrao item 15: sem a coluna "#" e a nulidade traduzida (o backend manda YES/NO): a grade do Schema na tela esta em
  // app.spec.js "grid headers show only the name..."
  assert.ok(!('schema.number' in CATALOGS.en));
  const yesNo = (code) => [CATALOGS[code]['schema.yes'], CATALOGS[code]['schema.no']];
  assert.deepEqual([yesNo('pt-BR'), yesNo('es'), yesNo('en')], [['Sim', 'Não'], ['Sí', 'No'], ['Yes', 'No']]);
});

// secao 18 b: so "GPLv2", sem "ou posterior" nem nota
test('license line of the About says GPLv2 in each language', () => {
  assert.equal(CATALOGS['pt-BR']['about.license'], 'Licença: GPLv2');
  assert.equal(CATALOGS.en['about.license'], 'License: GPLv2');
  assert.equal(CATALOGS.es['about.license'], 'Licencia: GPLv2');
});

// padrao item 23: o mesmo item com o mesmo texto do catalogo do Go (a referencia de redacao), nas 3 linguas. Ficam com o
// texto que o padrao manda em outro lugar: topo e menu Arquivo (Zig), exportacao e menu do cabecalho (Rust/Zig), Sobre
// (Rust, titulo do Zig), "Aberto: ..." (Python/Zig), Todas as tabelas (Rust)
test('texts of the same item match the Go catalog in the 3 languages', (t) => {
  const goDir = new URL('../../../go_wails_react/i18n/', import.meta.url);
  let go;
  try {
    go = Object.fromEntries(['en', 'pt-BR', 'es'].map((code) => [code, JSON.parse(readFileSync(new URL(`${code}.json`, goDir), 'utf8'))]));
  } catch {
    t.skip('catalogo do Go fora deste checkout');
    return;
  }
  // R4-6 (revisao 16/12): um par com chave que o Go nao tem falha (antes era pulado calado e nao comparava nada)
  const goText = (code, key, ...args) => (assert.ok(key in go[code], `Go ${code} sem a chave ${key}`), go[code][key].replace(/\{(\d)\}/g, (_, i) => String(args[i])));
  const same = [
    ['menu.main', 'menu.main'], ['menu.file', 'menu.file'], ['menu.view', 'menu.view'], ['menu.settings', 'menu.settings'],
    ['menu.help', 'menu.help'], ['view.log', 'menu.log'], ['settings.theme', 'menu.theme'], ['settings.language', 'menu.language'],
    ['settings.showNull', 'menu.showNull'], ['settings.searchScope', 'menu.searchScope'], ['edit.find', 'menu.search'], ['theme.system', 'theme.system'],
    ['theme.light', 'theme.light'], ['theme.dark', 'theme.dark'], ['open.title', 'dlg.open'], ['open.all', 'filter.all'],
    // Autor e Licenca: os textos da secao 18 b, iguais nas 4 (o Go passa a ter os mesmos)
    ['about.linkTip', 'about.openLink'], ['common.close', 'about.close'], ['common.cancel', 'job.cancel'],
    ['convert.title', 'exit.title'], ['columns.search', 'cols.filter'], // dono 16/12 16h30: "Banco nao salvo", o Go seguiu em 42a57b5
    ['columns.none', 'cols.none'], ['columns.showAll', 'cols.showAll'], ['columns.hideAll', 'cols.hideAll'],
    ['columns.button', 'cols.button'], ['columns.tip', 'cols.tip'], ['tabs.view', 'tab.label'], ['tabs.data', 'tab.data'],
    ['tabs.sql', 'tab.sql'], ['limit.label', 'rows.label'], ['sql.label', 'sql.label'], ['sql.run', 'sql.run'],
    ['sql.result', 'sql.result'], ['data.allHidden', 'empty.noColumns'], ['data.noMatch', 'empty.noFilterMatch'],
    ['data.empty', 'empty.noRows'], ['search.placeholderAll', 'search.placeholderAll'], ['search.label', 'search.label'],
    ['scope.label', 'scope.label'], ['scope.table', 'scope.table'], ['scope.all', 'scope.all'], ['filters.label', 'filters.group'],
    ['filters.removeTip', 'filters.removeTip'], ['filters.clear', 'filters.clear'], ['schema.column', 'schema.column'],
    ['schema.type', 'schema.type'], ['schema.nullable', 'schema.nullable'], ['grid.cell', 'cellmenu.label'],
    ['grid.copyValue', 'cellmenu.copy'], ['grid.copyRow', 'cellmenu.copyRow'], ['grid.copyRowHeader', 'cellmenu.copyRowHeader'],
    ['grid.fitColumn', 'colmenu.fit'], ['grid.fitAll', 'colmenu.fitAll'], ['grid.hideColumn', 'colmenu.hide'],
    ['grid.columns', 'colmenu.columns'], ['grid.showAll', 'colmenu.showAll'], ['grid.filterValue', 'cellmenu.filter'],
    ['grid.clearFilters', 'cellmenu.clear'], ['grid.copiedValue', 'copied.value'], ['grid.copiedRow', 'copied.row'],
    ['grid.copiedRowHeader', 'copied.rowHeader'], ['log.title', 'log.title'], ['log.copyAll', 'log.copyAll'],
    ['log.show', 'log.expand'], ['log.hide', 'log.collapse'], ['status.copy', 'status.copy'],
    ['status.openFailed', 'err.openFailed'], ['status.viaTip', 'status.sourceTip'], ['status.hiddenOne', 'hidden.one'],
    ['status.logCopied', 'copied.log'], ['status.textCopied', 'copied.status'], ['x11.title', 'display.title'], ['x11.wayland', 'display.wayland'],
    ['x11.noDisplay', 'display.missingServer'], ['x11.copy', 'display.copy'], ['x11.help', 'display.help'],
    ['common.ok', 'display.ok'], ['err.exportCancelled', 'err.exportCancelled'],
    // 1.5.0: Modelos... da aba SQL e os textos da Pesquisa Avancada (SPEC_142 itens 1 e 2)
    ['settings.match', 'menu.termMatch'],
    // dono 16/12 (spec A46): Exato em todo lugar, a linha do rotulo, as regras da caixa vazia, "Como a pesquisa compara"
    // e a volta a lista de Todas as tabelas
    ['match.whole', 'terms.whole'], ['match.contains', 'terms.contains'], ['match.help', 'terms.matchTip'], ['search.back', 'search.back'],
    ...['help', 'how', 'colMode', 'colTerm', 'howIgnored', 'howWhere'].map((k) => [`terms.${k}`, `terms.${k}`]),
    // e os que o dono trocou as 14h (secao 0), que o Go seguiu em 9c15f02
    ...['ruleWhole', 'ruleContains', 'finds', 'misses', 'colFinds', 'colMisses', 'howLines', 'howNumbers'].map((k) => [`terms.${k}`, `terms.${k}`]),
    ...['templates', 'tpl.preview', 'tpl.filter', 'tpl.sort', 'tpl.count', 'tpl.duplicates', 'tpl.distinct', 'tpl.empty', 'tpl.wordTable', 'tpl.wordColumn', 'tpl.wordText', 'tpl.wordEmpty'].map((k) => [`sql.${k}`, `sql.${k}`]),
    ['limit.fit', 'rows.fit'], ['prefs.rows', 'prefs.rows'], // 1.5.4 (dono 15/12): Ajustar a janela e Linhas padrao
  ];
  // [chave daqui, valores, chave do Go, argumentos do Go]
  const filled = [
    ['columns.title', { table: 'T' }, 'cols.title', ['T']],
    ['columns.count', { shown: 2, total: 5 }, 'cols.count', [2, 5]],
    ['filters.remove', { filter: 'F' }, 'filters.remove', ['F']],
    ['status.via', { source: 'S' }, 'status.source', ['S']], ['status.viaConverted', { source: 'S' }, 'status.sourceConverted', ['S']],
    ['status.hiddenMany', { count: 3 }, 'hidden', [3]],
    ['status.closed', { name: 'x.mdb' }, 'status.closed', ['x.mdb']],
    ['status.opening', { name: 'x.mdb' }, 'job.opening', ['x.mdb']], ['status.converting', { name: 'x.mdb', done: 2, total: 5, item: 'T' }, 'job.converting', ['x.mdb', 2, 5, 'T']],
    // status.sqliteSaved fica sem par: o Go nao tem mais essa linha do Log (log.convertedSaved saiu do catalogo dele)
    ['terms.textCell', { cell: '1045,5' }, 'terms.textCell', ['1045,5']],
    ['status.staleRemoved', { count: 3 }, 'log.staleRemoved', [3]],
    ['tables.filter', { count: 3 }, 'sidebar.filter', [3]],
    ['log.unread', { count: 2 }, 'log.unread', [2]],
    ['terms.copied', { count: 3 }, 'copied.hits', [3]], ['terms.copiedTerms', { count: 3 }, 'copied.terms', [3]],
    // 1.5.0, decisao 5: a pergunta do Esc e o aviso da abertura cancelada
    ['open.cancelAsk', { name: 'x.mdb' }, 'dlg.openCancel', ['x.mdb']],
    ['status.openCancelled', { name: 'x.mdb' }, 'status.openCancelled', ['x.mdb']],
    ['data.showing', { table: 'T', shown: 1, total: 2 }, 'info.showing', ['T', 1, 2]],
  ];
  // texto que o dono trocou aqui antes do Go: o par fica nesta lista ate o Go seguir; ai este assert falha e o par vai
  // para `same` (hoje nenhum difere: o Go seguiu os textos de 16/12 14h em 9c15f02 e o titulo da pergunta de sair em 42a57b5)
  for (const [key, goKey] of []) {
    assert.notDeepEqual(LANGS.map(([code]) => translator(code)(key)), LANGS.map(([code]) => goText(code, goKey)), `${key}: o Go ja segue, volta para same`);
  }
  for (const [code] of LANGS) {
    const tr = translator(code);
    for (const [key, goKey] of same) assert.equal(tr(key), goText(code, goKey), `${code} ${key} = Go ${goKey}`);
    // 1.5.3: a contagem do SQL (era status.query = Go info.sql, que saiu: o par nao comparava mais nada)
    // o singular e o misto tambem (PR 34): "1 linha, 1 coluna", "1 linha, 3 colunas", "5 linhas, 1 coluna"
    for (const [rows, columns] of [[5, 3], [1, 1], [1, 3], [5, 1]]) {
      const want = `${goText(code, rows === 1 ? 'sql.rows.one' : 'sql.rows', rows)}, ${goText(code, columns === 1 ? 'sql.columns.one' : 'sql.columns', columns)}`;
      assert.equal(tr('sql.summary', { rows, columns }), want, `${code} sql.summary ${rows}/${columns} = Go sql.rows, sql.columns`);
    }
    for (const [key, values, goKey, args] of filled) assert.equal(tr(key, values), goText(code, goKey, ...args), `${code} ${key}`);
  }
});

// BRIEF de 25/11, secao 8: os textos novos, identicos nas 4 versoes, nas 3 linguas (valores de exemplo nos {campos})
test('new texts of Save, exit, marked rows and Terms are the agreed ones', () => {
  const texts = [
    // dono 16/12 16h30 (opcao 3): o titulo diz o que houve e a frase so pergunta
    ['exit.text', { name: 'DB3.accdb' }, 'Salvar o SQLite convertido de DB3.accdb antes de sair?', 'Save the converted SQLite of DB3.accdb before exiting?', '¿Guardar el SQLite convertido de DB3.accdb antes de salir?'],
    ['convert.title', {}, 'Banco não salvo', 'Database not saved', 'Base de datos no guardada'],
    ['file.save', {}, 'Salvar', 'Save', 'Guardar'],
    ['common.back', {}, 'Voltar', 'Back', 'Volver'],
    ['file.exit', {}, 'Sair', 'Exit', 'Salir'],
    ['status.discarded', { name: 'DB3.accdb' }, 'SQLite convertido de DB3.accdb descartado', 'SQLite converted from DB3.accdb discarded', 'SQLite convertido de DB3.accdb descartado'],
    ['exportRun.title', {}, 'Exportação em andamento', 'Export in progress', 'Exportación en curso'],
    ['exportRun.text', { name: 'x.csv' }, 'Sair cancela a exportação de x.csv.', 'Exiting cancels the export of x.csv.', 'Salir cancela la exportación de x.csv.'],
    ['save.title', {}, 'Salvar como SQLite, DuckDB ou Excel (arquivos .mdb e .accdb não podem ser gravados)', 'Save as SQLite, DuckDB or Excel (.mdb and .accdb files cannot be written)', 'Guardar como SQLite, DuckDB o Excel (los archivos .mdb y .accdb no se pueden escribir)'],
    ['save.copyName', { name: 'DB3' }, 'DB3 (cópia)', 'DB3 (copy)', 'DB3 (copia)'],
    ['ask.overwriteMany', { count: 3 }, '3 arquivos já existem nesta pasta. Substituir?', '3 files already exist in this folder. Replace them?', '3 archivos ya existen en esta carpeta. ¿Reemplazarlos?'],
    ['ask.overwriteMany', { count: 1 }, '1 arquivo já existe nesta pasta. Substituir?', '1 file already exists in this folder. Replace it?', '1 archivo ya existe en esta carpeta. ¿Reemplazarlo?'],
    // dono 28/12: a pergunta dos inteiros que nao cabem no SQLite
    ['wide.title', {}, 'Inteiro fora do limite do SQLite', 'Integer beyond the SQLite limit', 'Entero fuera del límite de SQLite'],
    ['wide.ask', { count: 4 }, 'O SQLite aceita inteiros de até 64 bits. 4 valores não cabem:', 'SQLite holds integers of up to 64 bits. 4 values do not fit:', 'SQLite acepta enteros de hasta 64 bits. 4 valores no caben:'],
    ['wide.ask', { count: 1 }, 'O SQLite aceita inteiros de até 64 bits. 1 valor não cabe:', 'SQLite holds integers of up to 64 bits. 1 value does not fit:', 'SQLite acepta enteros de hasta 64 bits. 1 valor no cabe:'],
    ['wide.more', { count: 3 }, 'e mais 3 colunas', 'and 3 more columns', 'y 3 columnas más'],
    ['wide.more', { count: 1 }, 'e mais 1 coluna', 'and 1 more column', 'y 1 columna más'],
    ['wide.limit', {}, 'Gravar o maior valor', 'Save the largest value', 'Guardar el mayor valor'],
    ['wide.text', {}, 'Gravar como texto', 'Save as text', 'Guardar como texto'],
    ['err.sqlReadOnly', {}, 'A aba SQL só lê o banco: este comando não é permitido', 'The SQL tab only reads the database: this command is not allowed', 'La pestaña SQL solo lee la base de datos: este comando no está permitido'],
    ['marks.tip', {}, 'Marcar linhas', 'Mark rows', 'Marcar filas'],
    ['marks.count', { count: 3 }, ', 3 marcadas', ', 3 marked', ', 3 marcadas'],
    ['marks.count', { count: 1 }, ', 1 marcada', ', 1 marked', ', 1 marcada'],
    ['marks.only', {}, 'Só as marcadas', 'Only marked', 'Solo las marcadas'],
    ['marks.export', {}, 'Exportar linhas marcadas', 'Export marked rows', 'Exportar filas marcadas'],
    // dono 29/12: sem o rotulo "Termos para pesquisa" (a ajuda e as teclas a direita do Exato | Contem); a caixa
    // vazia mostra a regra e os exemplos de cada modo; a linha de baixo junta as linhas e o modo em uso
    // dono 16/12 14h: na caixa so o modo e a regra curta (o "um termo por linha" fica na ajuda); encontra, nunca acha
    ['terms.ruleWhole', {}, 'Exato: a célula inteira é igual ao termo', 'Exact: the whole cell equals the term', 'Exacto: la celda entera es igual al término'],
    ['terms.ruleContains', {}, 'Contém: a célula contém o termo', 'Contains: the cell contains the term', 'Contiene: la celda contiene el término'],
    ['terms.help', {}, 'Um termo por linha; Ctrl+Enter nova linha', 'One term per line; Ctrl+Enter new line', 'Un término por línea; Ctrl+Enter nueva línea'],
    ['terms.how', {}, 'Como a pesquisa compara', 'How the search compares', 'Cómo compara la búsqueda'],
    ['terms.finds', {}, 'encontra:', 'finds:', 'halla:'], ['terms.misses', {}, 'não encontra:', 'does not find:', 'no halla:'],
    ['match.whole', {}, 'Exato', 'Exact', 'Exacto'], ['match.contains', {}, 'Contém', 'Contains', 'Contiene'],
    ['search.back', {}, 'Voltar à lista de todas as tabelas', 'Back to the list of all tables', 'Volver a la lista de todas las tablas'],
    ['terms.mode', { lines: 'L', match: 'M', scope: 'S' }, 'L · M · S', 'L · M · S', 'L · M · S'],
    ['sql.templates', {}, 'Modelos...', 'Templates...', 'Plantillas...'],
    ['terms.preferences', {}, 'Preferências...', 'Preferences...', 'Preferencias...'],
    ['terms.ignoreDash', {}, 'Ignorar linhas só com "-"', 'Ignore lines with only "-"', 'Ignorar líneas solo con "-"'],
    ['match.help', {}, 'Exato: a célula inteira é igual ao termo. Contém: a célula contém o termo. Maiúsculas, acentos e espaços nas pontas não contam.', 'Exact: the whole cell equals the term. Contains: the cell contains the term. Case, accents and spaces at the ends do not count.', 'Exacto: la celda entera es igual al término. Contiene: la celda contiene el término. Mayúsculas, acentos y espacios en los extremos no cuentan.'],
    ['settings.match', {}, 'Comparação dos termos', 'Term matching', 'Comparación de términos'],
    // secao 21: a linha logo abaixo da caixa comeca com as linhas coladas; o botao, a barra de saida
    ['terms.lines', { count: 8 }, '8 linhas de entrada', '8 input lines', '8 líneas de entrada'],
    ['terms.search', {}, 'Pesquisar', 'Search', 'Buscar'],
    ['terms.copyRows', {}, 'Copiar Dados', 'Copy Data', 'Copiar Datos'],
    ['terms.clear', {}, 'Limpar', 'Clear', 'Limpiar'],
    ['terms.lines', { count: 1 }, '1 linha de entrada', '1 input line', '1 línea de entrada'],
    // dono 16/12 (pedido 98 b): o resumo termina com o modo da pesquisa que o deu; dono 17/12: comeca no titulo Encontrados
    ['terms.summary', { found: 8, total: 9, rows: 8, tables: 1, mode: 'M' }, 'Encontrados (8 de 9 termos): 8 linhas em 1 tabela (M)', 'Found (8 of 9 terms): 8 rows in 1 table (M)', 'Encontrados (8 de 9 términos): 8 filas en 1 tabla (M)'],
    ['terms.summary', { found: 1, total: 1, rows: 1, tables: 2, mode: 'M' }, 'Encontrados (1 de 1 termo): 1 linha em 2 tabelas (M)', 'Found (1 of 1 term): 1 row in 2 tables (M)', 'Encontrados (1 de 1 término): 1 fila en 2 tablas (M)'],
    // secao 17: com Tabela atual o resumo diz onde pesquisou
    ['terms.summaryIn', { found: 0, total: 8, rows: 0, tables: 0, table: 'T', mode: 'M' }, 'Encontrados (0 de 8 termos): 0 linhas em 0 tabelas (só em T) (M)', 'Found (0 of 8 terms): 0 rows in 0 tables (only in T) (M)', 'Encontrados (0 de 8 términos): 0 filas en 0 tablas (solo en T) (M)'],
    ['terms.foundTitle', { count: 0 }, 'Encontrados (0)', 'Found (0)', 'Encontrados (0)'],
    ['terms.progress', { done: 2, total: 287, item: 'T' }, 'Pesquisando termos: tabela 2 de 287 (T)', 'Searching terms: table 2 of 287 (T)', 'Buscando términos: tabla 2 de 287 (T)'],
    ['terms.notFound', { count: 1 }, 'Não encontrados (1)', 'Not found (1)', 'No encontrados (1)'],
    ['terms.copyHits', {}, 'Copiar as linhas encontradas desta tabela', 'Copy the rows found in this table', 'Copiar las filas encontradas en esta tabla'],
    // item 34 (BRIEF secao 11)
    // BRIEF secao 13 b: o Log diz o formato real do arquivo salvo
    ['status.reused', { name: 'DB3.accdb', format: 'DuckDB', path: 'P' }, 'DB3.accdb: aberto o DuckDB salvo dele (P)', 'DB3.accdb: opened the DuckDB saved from it (P)', 'DB3.accdb: abierto el DuckDB guardado de él (P)'],
    // BRIEF secao 13 g: "Copiar todo el log" (a aba se chama Log nos 3 idiomas)
    ['edit.copyLog', {}, 'Copiar todo o Log', 'Copy the whole log', 'Copiar todo el log'],
    ['view.log', {}, 'Log', 'Log', 'Log'],
    // BRIEF secao 13 d: a aba Termos vira Pesquisa Avancada (Exibir e o relatorio em Exportar); o botao fica
    ['tabs.terms', {}, 'Pesquisa Avançada', 'Advanced Search', 'Búsqueda Avanzada'],
    ['export.terms', {}, 'Relatório da Pesquisa Avançada', 'Advanced Search report', 'Informe de la Búsqueda Avanzada'],
    ['terms.run', {}, 'Pesquisar termos', 'Search terms', 'Buscar términos'],
    // BRIEF secao 13 c: a aba e tudo que dizia esquema na tela viram "Schema"
    ['tabs.schema', {}, 'Schema', 'Schema', 'Schema'],
    ['export.tableSchema', {}, 'Schema da tabela atual', 'Current table schema', 'Schema de la tabla actual'],
    ['export.dbSchema', {}, 'Schema do banco', 'Database schema', 'Schema de la base de datos'],
    ['schema.label', { table: 'T' }, 'Schema de T', 'Schema of T', 'Schema de T'],
    ['fav.add', {}, 'Favoritar', 'Add to favorites', 'Añadir a favoritas'],
    ['fav.remove', {}, 'Desfavoritar', 'Remove from favorites', 'Quitar de favoritas'],
    ['view.favorite', {}, 'Favoritar ou desfavoritar tabela', 'Favorite or unfavorite table', 'Marcar o desmarcar tabla favorita'],
    // 1.5.11 (dono 31/12): as marcas da Pesquisa Avancada, o Banco inteiro e o texto cortado no Excel, os do Python
    ['export.database', {}, 'Banco inteiro', 'Whole database', 'Base de datos entera'],
    ['terms.allFound', {}, 'Todas as encontradas', 'All found', 'Todas las encontradas'],
    ['terms.markedRows', { count: 2 }, 'Só as 2 marcadas', 'Only the 2 marked', 'Solo las 2 marcadas'],
    ['terms.markedRows', { count: 1 }, 'Só a 1 marcada', 'Only the 1 marked', 'Solo la 1 marcada'],
    ['terms.askCopy', { count: 2 }, 'Copiar todas as linhas encontradas desta tabela ou só as 2 marcadas?', 'Copy all rows found in this table or only the 2 marked?', '¿Copiar todas las filas encontradas de esta tabla o solo las 2 marcadas?'],
    ['terms.askExport', { count: 1 }, 'Exportar todas as linhas encontradas ou só a 1 marcada?', 'Export all rows found or only the 1 marked?', '¿Exportar todas las filas encontradas o solo la 1 marcada?'],
    ['terms.unmark', {}, 'Desmarcar todas', 'Unmark all', 'Desmarcar todas'],
    ['schema.key', {}, 'Chave primária', 'Primary key', 'Clave primaria'],
    ['log.sqlDone', { result: 'R', ms: '1' }, 'SQL: R em 1 ms', 'SQL: R in 1 ms', 'SQL: R en 1 ms'],
    ['export.cut', { count: 1 }, '1 texto cortado em 32.767 caracteres, o limite de uma célula do Excel', '1 text cut at 32,767 characters, the limit of an Excel cell', '1 texto cortado en 32.767 caracteres, el límite de una celda de Excel'],
    ['export.cut', { count: 2 }, '2 textos cortados em 32.767 caracteres, o limite de uma célula do Excel', '2 texts cut at 32,767 characters, the limit of an Excel cell', '2 textos cortados en 32.767 caracteres, el límite de una celda de Excel'],
  ];
  const [pt, en, es] = ['pt-BR', 'en', 'es'].map(translator);
  for (const [key, values, inPt, inEn, inEs] of texts) {
    assert.deepEqual([pt(key, values), en(key, values), es(key, values)], [inPt, inEn, inEs], key);
  }
  // "Lembrar nesta sessao" saiu da tela, do codigo e do catalogo; os 3 "Banco para ..." sairam de Exportar
  // secao 13 c: nenhum texto da tela diz "esquema"
  for (const [code, catalog] of Object.entries(CATALOGS)) {
    assert.deepEqual(Object.entries(catalog).filter(([, text]) => /esquema/i.test(text)), [], code);
    assert.deepEqual(Object.values(catalog).filter((text) => /Valor inteiro|Whole value|Valor completo|\bacha\b/i.test(text)), [], code); // dono 16/12: Exato; encontra, nunca acha
  }
  for (const gone of ['convert.remember', 'convert.text', 'convert.delete', 'export.dbSqlite', 'export.dbDuckdb', 'export.dbXlsx']) {
    assert.ok(!(gone in CATALOGS.en), gone);
  }
  // a pergunta de sair sem a caixa "Lembrar": app.spec.js "exit with an unsaved conversion asks..."
});

// padrao item 23: plural certo ("1 tabela", "2 tabelas", "0 tabelas") nas 3 linguas; cada forma escolhida pelo numero
// que o proprio texto mostra
test('counts agree in number', () => {
  const pt = translator('pt-BR');
  const en = translator('en');
  const es = translator('es');
  assert.equal(pt('schema.columns', { count: 1 }), '1 coluna');
  assert.equal(pt('schema.columns', { count: 0 }), '0 colunas');
  assert.equal(pt('data.showing', { table: 'T', shown: 1, total: 1 }), 'T: mostrando 1 de 1 linha');
  assert.equal(pt('data.showing', { table: 'T', shown: '1', total: '1.234' }), 'T: mostrando 1 de 1.234 linhas');
  assert.equal(pt('data.showingMatches', { table: 'T', shown: 1, matching: 1 }), 'T: mostrando 1 de 1 linha encontrada');
  assert.equal(es('data.showingMatches', { table: 'T', shown: 10, matching: 10 }), 'T: mostrando 10 de 10 filas encontradas');
  assert.equal(en('sql.summary', { rows: '1', columns: 3 }), '1 row, 3 columns');
  assert.equal(en('sql.summary', { rows: '100+', columns: 1 }), '100+ rows, 1 column');
  assert.equal(es('found.summary', { count: 1 }), '1 tabla con filas encontradas');
  assert.equal(pt('status.exportedRows', { count: 1, path: 'x' }), '1 linha exportada para x');
  assert.equal(pt('export.foundRows', { count: '1' }), 'Só a 1 linha encontrada'); // com o artigo, como o Python (TA-A4)
  assert.equal(pt('export.foundRows', { count: '1.234' }), 'Só as 1.234 linhas encontradas');
  assert.equal(es('export.foundRows', { count: 1 }), 'Solo la 1 fila encontrada');
  assert.equal(en('export.foundRows', { count: 1 }), 'Only the 1 row found');
  assert.equal(pt('export.ask', { count: '12.345' }), 'Exportar a tabela inteira ou só as 12.345 linhas encontradas?');
  assert.equal(es('export.ask', { count: 1 }), '¿Exportar la tabla entera o solo la 1 fila encontrada?');
  assert.equal(en('export.foundRows', { count: 2 }), 'Only the 2 rows found');
  for (const [code, catalog] of Object.entries(CATALOGS)) {
    for (const [key, text] of Object.entries(catalog)) {
      for (const [marker, name] of text.matchAll(/\{(\w+)\|[^}]*\}/g)) {
        assert.match(marker, /^\{\w+\|[^|}]+\|[^|}]+\}$/, `${code} ${key}: ${marker}`);
        assert.ok(text.includes(`{${name}}`), `${code} ${key}: ${name} sem o numero`);
      }
    }
  }
});

test('translator fills {values}, falls back to English, describes backend keys', () => {
  const pt = translator('pt-BR');
  assert.equal(pt('status.hiddenMany', { count: 3 }), '3 colunas ocultas');
  assert.equal(translator('xx')('menu.file'), 'File');
  assert.equal(pt('missing.key'), 'missing.key');
  assert.equal(describe(pt, '[[err.unsupported]] .txt'), 'Formato de banco não suportado: .txt');
  assert.equal(describe(translator('es'), 'T1: [[err.exportCancelled]]'), 'T1: Exportación cancelada');
  // falha da pesquisa em todas as tabelas: frase no idioma da tela, detalhe do motor igual
  assert.equal(describe(pt, '[[err.countRows]] z: Invalid Input Error: test'), 'Não foi possível contar as linhas de z: Invalid Input Error: test');
  assert.equal(describe(pt, 'Binder Error: x'), 'Binder Error: x');
});
