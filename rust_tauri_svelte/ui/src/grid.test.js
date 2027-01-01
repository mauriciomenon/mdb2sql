// Roda com: pnpm --filter mdb2sql-ui test  (node --test, sem dependencias). Funcoes puras de grid.js; o que a tela faz
// com elas (favoritas, NULL, copiar, erro do SQL) esta em app.spec.js, que monta a tela
import assert from 'node:assert/strict';
import { test } from 'node:test';
import {
  ROW_ID, cellText, columnCellWidth, filterLabel, fold, gridRows, hasAllWords, importantEntry, favoritesFirst, clipText,
  enterIsOk, groupDigits, parseTerms, sameButtonWidth, SQL_TEMPLATES, sqlTemplate, withTemplate, termLines,
  resolveContext, rowToTsv, rowsToTsv, searchWords, setListed, statusLine, termsOutcome, toggleFavorite, toggleHidden,
  toggleMarked, toggleShown, tsvField, unreadEntries, visibleColumns, withFilter, withIds, tablesDragWidth, pageRows,
} from './grid.js';
import { FIT_ROWS, rowsChoice } from './menus.js';

// dono 15/12 (1.5.4): Ajustar a janela pede as linhas que cabem inteiras sob os titulos (a moldura vazia ainda sem a
// barra de baixo da grade); fora da tela, as pedidas antes; as Linhas gravadas como o Go, 100 sem nada ou outro valor
test('Fit to window: the rows that fit whole in the grid area; the saved Rows read as Go saves them', () => {
  const area = (clientHeight, frame = false) => ({ clientHeight, classList: { contains: () => frame }, querySelector: () => null });
  const fit = (el, before) => pageRows(FIT_ROWS, el, before);
  assert.deepEqual([fit(area(28 + 27 * 7 + 4)), fit(area(28 + 27 * 7 + 4, true)), fit(area(10)), fit(area(0), 40), fit(null, 40), pageRows(500, area(300), 40)], [7, 6, 1, 40, 40, 500]);
  assert.deepEqual(['50', 'fit', '1000', '0', 'x', undefined].map(rowsChoice), [50, FIT_ROWS, 1000, 100, 100, 100]);
});

// lista de tabelas: o arraste de 160 px a metade da janela, nunca abaixo dos 262 px da lista (14/12, as 4)
test('table list drag: 160 px to half the window, never capped under 262 px', () => {
  assert.deepEqual([tablesDragWidth(100, 944), tablesDragWidth(600, 944), tablesDragWidth(300, 400)], [160, 472, 262]);
});

// item 31: as marcadas ficam sempre no topo, na ordem da tabela, qualquer que seja a pesquisa; abaixo, as linhas da
// pesquisa de agora sem repetir as marcadas. Exemplo do dono: busca kkk, marca 1 de 3; busca jjj, a de kkk continua no
// topo; marca 1 de jjj; busca hhh, marca 1: 3 marcadas no topo
test('marked rows stay on top in table order, whatever the search', () => {
  const page = (...ids) => withIds(ids.map((id) => ({ n: id })), ids);
  const shown = (marked, rows, only) => gridRows(marked, rows, only).map((row) => row[ROW_ID]);
  const kkk = page(40, 41, 42);
  let marked = toggleMarked([], kkk[1]);
  assert.deepEqual(shown(marked, kkk), [41, 40, 42], 'marked first, not repeated below');
  const jjj = page(7, 8);
  assert.deepEqual(shown(marked, jjj), [41, 7, 8], 'the kkk row stays on top of another search');
  marked = toggleMarked(marked, jjj[0]);
  const hhh = page(90, 91);
  marked = toggleMarked(marked, hhh[1]);
  assert.deepEqual(shown(marked, hhh), [7, 41, 91, 90], '3 marked on top, in table order');
  assert.deepEqual(shown(marked, hhh, true), [7, 41, 91], 'only the marked ones');
  // a mesma linha relida do banco (outro objeto, mesma identidade) desmarca; a lista antiga nao muda
  const before = marked;
  marked = toggleMarked(marked, page(41)[0]);
  assert.deepEqual(shown(marked, []), [7, 91]);
  assert.equal(before.length, 3);
  // tabela sem rowid: a identidade e texto e a linha marcada entra no fim
  const texts = withIds([{ n: 1 }, { n: 2 }], ['b', 'a']);
  assert.deepEqual(toggleMarked(toggleMarked([], texts[0]), texts[1]).map((row) => row[ROW_ID]), ['b', 'a']);
  // a identidade nao e coluna: copiar a linha nao a leva
  assert.equal(rowToTsv(['n'], kkk[0]), '40');
  assert.deepEqual(Object.keys(kkk[0]), ['n']);
});

// item 34: favoritas no topo da lista de tabelas, em ordem alfabetica, depois as outras na ordem de sempre; o filtro vale
// para elas (a lista ja vem filtrada) e favorita que nao existe no arquivo aberto nao aparece
test('favorite tables come first, in alphabetical order', () => {
  const tables = ['A_ONE', 'RANGER_SOTEXT', 'B_TWO', 'RANGER_SOEQID', 'RANGER_SOSTAT', 'Z_LAST'];
  let favorites = new Set();
  for (const name of ['RANGER_SOSTAT', 'RANGER_SOEQID', 'RANGER_SOTEXT', 'NOT_IN_THIS_FILE']) favorites = toggleFavorite(favorites, name);
  assert.deepEqual(favoritesFirst(tables, favorites), ['RANGER_SOEQID', 'RANGER_SOSTAT', 'RANGER_SOTEXT', 'A_ONE', 'B_TWO', 'Z_LAST']);
  // filtro "TEXT ONE": so as que passam, favoritas primeiro
  assert.deepEqual(favoritesFirst(['A_ONE', 'RANGER_SOTEXT'], favorites), ['RANGER_SOTEXT', 'A_ONE']);
  // desfavoritar volta a tabela ao lugar de sempre; o Set antigo nao muda
  const fewer = toggleFavorite(favorites, 'RANGER_SOSTAT');
  assert.deepEqual(favoritesFirst(tables, fewer), ['RANGER_SOEQID', 'RANGER_SOTEXT', 'A_ONE', 'B_TWO', 'RANGER_SOSTAT', 'Z_LAST']);
  assert.ok(favorites.has('RANGER_SOSTAT'));
  assert.deepEqual(favoritesFirst(tables, new Set()), tables);
  // 1.5.3: a ordem das 4 (sem maiusculas, codigo a codigo): "_" (95) depois das letras maiusculas e antes das minusculas
  assert.deepEqual(favoritesFirst(['b', 'A_x', 'Ab', 'a'], new Set(['b', 'A_x', 'Ab', 'a'])), ['a', 'A_x', 'Ab', 'b']);
  // na tela (lista, estrela, clique direito, Ctrl+D, nada gravado): app.spec.js "favorite tables go on top..."
});

// item 32: termos = cada linha nao vazia, sem espacos nas pontas; repetidos (sem diferenciar maiusculas, como a
// comparacao) contam uma vez; nada de tratar cabecalho: a 1a linha colada do Excel e um termo como os outros
test('pasted terms: one per non-empty line, trimmed, repeated ones counted once', () => {
  const pasted = 'PNTNAM\r\n  GERADOR A  \r\n\r\nTURBINA B\ngerador a\n\t\nTURBINA B\rC';
  assert.deepEqual(parseTerms(pasted), { terms: ['PNTNAM', 'GERADOR A', 'TURBINA B', 'C'], repeated: 2 });
  assert.deepEqual(parseTerms('  \n\n'), { terms: [], repeated: 0 });
  assert.deepEqual(parseTerms('um termo com espacos dentro'), { terms: ['um termo com espacos dentro'], repeated: 0 });
  assert.deepEqual(parseTerms('acao\nAÇÃO'), { terms: ['acao'], repeated: 1 }); // sem acentos, como a pesquisa (dono 16/12)
  // secao 22: " - " e a linha em branco saem por padrao, "CGS-1" fica; desligadas, viram termo (o vazio uma vez so)
  const lines = 'a\n - \n\nCGS-1\n  \n-\n';
  assert.deepEqual(parseTerms(lines), { terms: ['a', 'CGS-1'], repeated: 0 });
  assert.deepEqual(parseTerms(lines, { blank: true, dash: false }), { terms: ['a', '-', 'CGS-1'], repeated: 1 });
  assert.deepEqual(parseTerms(lines, { blank: false, dash: true }), { terms: ['a', '', 'CGS-1'], repeated: 1 });
  // revisao 29/11: a caixa vazia nao tem linha, mesmo mantendo as em branco (pesquisava o termo vazio)
  assert.deepEqual(parseTerms('', { blank: false, dash: false }), { terms: [], repeated: 0 });
  // secao 17: os 8 termos do dono colados do Excel (CRLF e a quebra do fim) = 8 termos
  const owner = [
    'GENERADOR CGS VIBRACION ANORMAL 1 CANAL 1',
    'GENERADOR CGS VIBRACION ANORMAL 2 CANAL 1',
    'TURBINA CGI VIBRACION ANORMAL 1 CANAL 1',
    'GENERADOR COJ EMP VIBRACION ANORMAL 1 CANAL 1',
    'GENERADOR COJ EMP VIBRACION ANORMAL 2 CANAL 1',
    'GENERADOR GGB ALIMENTACION CONTROL 24VCC',
    'GENERADOR GGB INTERRUPTORES CONTROL CIRCUITO 2',
    'TURBINA CGI VIBRACION ANORMAL 2 CANAL 1',
  ];
  assert.deepEqual(parseTerms(`${owner.join('\r\n')}\r\n`), { terms: owner, repeated: 0 });
});

// PR 35 (item C de 16/12 22h3x): uma linha so com uma marca de acento solta (U+0301) e a linha em branco mantida davam a
// mesma chave (o fold das duas e ""): a chave e o proprio termo quando o fold fica vazio, nas duas ordens
test('a line with only a lone accent mark and a kept blank line are two terms', () => {
  const keep = { blank: false, dash: true };
  assert.deepEqual(parseTerms('\u0301\n\nb', keep), { terms: ['\u0301', '', 'b'], repeated: 0 });
  assert.deepEqual(parseTerms('\n\u0301\nb', keep), { terms: ['', '\u0301', 'b'], repeated: 0 });
});

// resultado: tabelas com acerto (linhas somadas dos termos), nao encontrados na ordem colada, termos achados e linhas
test('term search outcome: tables with hits, terms not found in pasted order, totals', () => {
  const terms = ['PNTNAM', 'A', 'B', 'C', 'D'];
  const hits = [
    { ord: 1, table: 'RANGER_SOSTAT', count: 2 },
    { ord: 3, table: 'RANGER_SOSTAT', count: 1 },
    { ord: 1, table: 'ZZ', count: 4 },
  ];
  assert.deepEqual(termsOutcome(terms, hits), {
    tables: [{ table: 'RANGER_SOSTAT', count: 3 }, { table: 'ZZ', count: 4 }],
    notFound: ['PNTNAM', 'B', 'D'],
    found: 2,
    rows: 7,
  });
  assert.deepEqual(termsOutcome(['x'], []), { tables: [], notFound: ['x'], found: 0, rows: 0 });
});

// 1.5.11, em etapas (as listas uma depois da outra: x, acao | AÇÃO, y): o termo repetido noutra etapa conta uma vez, como no
// Python (active_terms, not_found); a tabela que so passou pela primeira (0 linhas) fica de fora
test('term search outcome in steps: a term of two steps counts once, a table with 0 rows is left out', () => {
  const hits = [{ ord: 0, table: 'A', count: 0 }, { ord: 0, table: 'B', count: 0 }, { ord: 3, table: 'B', count: 2 }];
  assert.deepEqual(termsOutcome(['x', 'acao', 'AÇÃO', 'y'], hits), { tables: [{ table: 'B', count: 2 }], notFound: ['acao'], found: 2, rows: 2 });
});

// Copiar as linhas encontradas: cabecalho e linhas separados por TAB, sem linha a mais (nem no fim)
test('found rows are copied with the header and no extra line', () => {
  const rows = [{ Termo: 'A', id: 1, name: 'x\ty' }, { Termo: 'B', id: 2, name: null }];
  assert.equal(rowsToTsv(['id', 'name'], rows), 'id\tname\r\n1\t"x\ty"\r\n2\t');
  assert.equal(rowsToTsv(['id'], []), 'id');
  // todas as linhas achadas (limit 0), so com as colunas da tabela: app.spec.js "the Advanced Search cell menu copies..."
});

// padrao item 16: SQL que roda sem erro tira o erro de SQL anterior da barra de baixo e do contador (outros erros ficam)
test('a SQL run without error clears the earlier SQL error from the status bar', () => {
  const log = [
    { level: 'error', context: 'status.openFailed', n: 1 },
    { level: 'error', context: 'err.sql', n: 2 },
    { level: 'info', key: 'status.query', n: 3 },
  ];
  assert.equal(importantEntry(unreadEntries(log)).n, 2);
  const after = resolveContext(log, 'err.sql');
  assert.deepEqual(unreadEntries(after).map((e) => e.n), [1]);
  assert.equal(importantEntry(unreadEntries(after)).n, 1);
  assert.equal(after.length, 3); // o texto continua no log
  assert.equal(log[1].resolved, undefined); // o log antigo nao muda
});

// erro do SQL na linha do botao, a grade velha sai, dica "SELECT * FROM ...": app.spec.js "SQL tab: the error goes on the
// Run line..."

test('several columns are hidden at once and shown again, order kept', () => {
  const columns = [{ name: 'id' }, { name: 'SIGLA' }, { name: 'note' }];
  let hidden = new Set();
  assert.deepEqual(visibleColumns(columns, hidden), columns);
  const before = hidden;
  hidden = toggleHidden(toggleHidden(hidden, 'note'), 'id');
  assert.equal(before.size, 0); // o Set antigo nao muda (a tela so reage a um Set novo)
  assert.deepEqual(visibleColumns(columns, hidden), [{ name: 'SIGLA' }]);
  hidden = toggleHidden(hidden, 'id');
  assert.deepEqual(visibleColumns(columns, hidden).map((c) => c.name), ['id', 'SIGLA']);
  assert.deepEqual(visibleColumns(columns, new Set(['id', 'SIGLA', 'note'])), []);
});

// menu do cabecalho: a lista alterna as colunas, uma ou varias, mas a ultima visivel nunca sai
test('the header menu hides several columns but never the last visible one', () => {
  let hidden = toggleShown(toggleShown(new Set(), 'a', 3), 'b', 3);
  assert.deepEqual([...hidden], ['a', 'b']);
  assert.equal(toggleShown(hidden, 'c', 3), hidden); // c e a ultima visivel: fica
  hidden = toggleShown(hidden, 'a', 3); // mostrar de novo continua valendo
  assert.deepEqual([...hidden], ['b']);
  assert.equal(toggleShown(new Set(), 'x', 1).size, 0); // tabela de uma coluna so
});

// Colunas com busca: Mostrar/Ocultar todas valem so para as colunas listadas; as outras ficam como estavam
test('Show all / Hide all act only on the listed (searched) columns', () => {
  let hidden = new Set(['note']);
  hidden = setListed(hidden, ['RTUNO', 'RTUNAM'], true);
  assert.deepEqual([...hidden].sort(), ['RTUNAM', 'RTUNO', 'note']);
  hidden = setListed(hidden, ['RTUNO'], false);
  assert.deepEqual([...hidden].sort(), ['RTUNAM', 'note']);
  const before = hidden;
  assert.notEqual(setListed(before, [], true), before); // sempre um Set novo
  assert.deepEqual([...before].sort(), ['RTUNAM', 'note']);
  // decisao 3: Ocultar todas deixa uma visivel, a primeira listada (tabela de 4 colunas)
  const all = ['RTUNO', 'RTUNAM', 'note', 'id'];
  assert.deepEqual([...setListed(new Set(), all, true, 4)].sort(), ['RTUNAM', 'id', 'note']);
  assert.deepEqual([...setListed(new Set(['RTUNO', 'id']), ['RTUNAM', 'note'], true, 4)].sort(), ['RTUNO', 'id', 'note']);
  assert.deepEqual([...setListed(new Set(), ['note'], true, 4)], ['note']); // sobram outras visiveis: oculta
  assert.equal(setListed(new Set(), ['x'], true, 1).size, 0); // tabela de uma coluna so
});

// a grade mostra cellText: igual as outras stacks, DOUBLE inteiro sem ".0"; NULL e o texto de Settings > Exibir NULL
// (desligado por padrao: vazio; ligado: "NULL"); texto vazio continua vazio e copiar continua com NULL vazio
test('grid shows whole doubles without .0 and NULL as the Show NULL setting says', () => {
  const row = JSON.parse('{"RTUNO": 2.0, "PNTNO": 2316.0, "x": 0.1, "big": "9007199254740993", "n": null, "e": ""}');
  const shown = (nullText) => Object.values(row).map((v) => cellText(v, nullText));
  assert.deepEqual(shown('NULL'), ['2', '2316', '0.1', '9007199254740993', 'NULL', '']);
  assert.deepEqual(shown(''), ['2', '2316', '0.1', '9007199254740993', '', '']);
  assert.equal(rowToTsv(['n', 'x'], row), '\t0.1'); // copiar: NULL vazio
  // na tela (Exibir NULL nas grades, gravado): app.spec.js "NULL shows empty by default..."
});

// padrao dos dialogos 01/12 (TA-A11): a caixa so com o nome, como o Python (o tipo saiu)
test('Columns cell fits the longest name', () => {
  const columns = [{ name: 'RTUNO', type: 'DOUBLE' }, { name: 'PNTNAM', type: 'VARCHAR' }];
  assert.equal(columnCellWidth(columns), 'max(160px, calc(9.6ch + 36px))'); // dono 17/12: o piso de 160 px do Go
  assert.equal(columnCellWidth([]), 'max(160px, calc(1.6ch + 36px))'); // tabela sem colunas nao quebra o CSS
});

test('filters add up, one per column, and keep the value type', () => {
  let filters = withFilter([], 'SIGLA', 'U9A');
  filters = withFilter(filters, 'RTUNO', 2);
  filters = withFilter(filters, 'note', undefined); // celula sem valor = NULL
  assert.deepEqual(filters, [
    { column: 'SIGLA', value: 'U9A' },
    { column: 'RTUNO', value: 2 },
    { column: 'note', value: null },
  ]);
  filters = withFilter(filters, 'SIGLA', 'U18A'); // mesma coluna: troca o valor
  assert.deepEqual(filters.map(filterLabel), ['RTUNO = 2', 'note IS NULL', "SIGLA = 'U18A'"]);
  assert.equal(filterLabel({ column: 'ok', value: false }), 'ok = false');
  assert.equal(filterLabel({ column: 'n', value: '2' }), "n = '2'"); // texto '2' nao e o numero 2
});

test('plain values are copied unchanged, NULL as empty', () => {
  assert.equal(tsvField('abc'), 'abc');
  assert.equal(tsvField(12.5), '12.5');
  assert.equal(tsvField(0), '0');
  assert.equal(tsvField(false), 'false');
  assert.equal(tsvField(null), '');
  assert.equal(cellText(undefined), '');
});

test('TAB, line breaks and quotes inside a value are quoted for Excel', () => {
  assert.equal(tsvField('a\tb'), '"a\tb"');
  assert.equal(tsvField('line1\nline2'), '"line1\nline2"');
  assert.equal(tsvField('cr\r\nlf'), '"cr\r\nlf"');
  assert.equal(tsvField('say "hi"'), '"say ""hi"""');
});

test('row is TAB-separated in column order, header optional', () => {
  const names = ['id', 'name', 'note'];
  const row = { note: 'x\ty', id: 1, name: null };
  assert.equal(rowToTsv(names, row), '1\t\t"x\ty"');
  assert.equal(rowToTsv(names, row, true), 'id\tname\tnote\r\n1\t\t"x\ty"');
});

test('table filter uses the same words rule', () => {
  const tables = ['RANGER_SOANLG', 'RANGER_SOSTAT', 'Medição Área'];
  const pick = (query) => tables.filter((t) => hasAllWords(fold(t), searchWords(query)));
  assert.deepEqual(pick('anlg ranger'), ['RANGER_SOANLG']);
  assert.deepEqual(pick('area medicao'), ['Medição Área']);
  assert.deepEqual(pick(''), tables);
});

test('collapsed log shows the last error, else the last warning, else nothing', () => {
  const e = (level, n) => ({ level, n });
  assert.equal(importantEntry([e('warning', 1), e('error', 2), e('warning', 3), e('info', 4)]).n, 2);
  assert.equal(importantEntry([e('error', 1), e('error', 2)]).n, 2);
  assert.equal(importantEntry([e('info', 1), e('warning', 2), e('warning', 3)]).n, 3);
  assert.equal(importantEntry([e('info', 1)]), null);
  assert.equal(importantEntry([]), null);
});

test('engine errors show one line in the status bar, with the translated prefix', () => {
  const duck = 'SQL query error: Parser Error: syntax error at or near "selec"\n\nLINE 1: selec 1\n        ^';
  assert.equal(statusLine(duck), 'SQL query error: syntax error at or near "selec"');
  assert.equal(statusLine('Erro na consulta SQL: Catalog Error: Table with name x does not exist!'), 'Erro na consulta SQL: Table with name x does not exist!');
  assert.equal(statusLine('Opened via mdbtools, converted to SQLite'), 'Opened via mdbtools, converted to SQLite');
  assert.equal(statusLine('Export failed: IO Error: disk full'), 'Export failed: disk full');
  assert.equal(statusLine('Error: Out of Range Error: too big'), 'Error: too big');
});

test('revisao 30/11: linhas da caixa, Enter nas Preferencias e largura comum', () => {
  // \r\n, \n ou \r quebram a linha, como nas outras 3; a quebra no fim nao abre linha; a caixa vazia nao tem linha
  assert.deepEqual(termLines('a\r\n\nb\rc\n'), ['a', '', 'b', 'c']);
  assert.deepEqual([termLines(''), termLines('\n'), termLines('a\r\n')], [[], [''], ['a']]);
  assert.equal(termLines('a\n - \n\nb\na\n').length, 5); // "N linhas de entrada": todas, a em branco e a repetida
  // Enter = OK numa opcao, caixa ou aba; num botao de acao (OK, Cancelar) o botao faz a sua acao
  assert.deepEqual(
    [enterIsOk('Enter', null), enterIsOk('Enter', { role: 'tab' }), enterIsOk('Enter', { role: null }), enterIsOk('Escape', null)],
    [true, true, false, false],
  );
  assert.equal(sameButtonWidth([90.2, 101.4]), 134); // o maior texto + 32 px
});

test('1.5.0: os 7 modelos da aba SQL com a tabela e a 1a coluna; sem tabela, a palavra do idioma; a caixa nao perde nada', () => {
  const pt = (key) => ({ 'sql.tpl.wordTable': 'tabela', 'sql.tpl.wordColumn': 'coluna', 'sql.tpl.wordText': 'texto', 'sql.tpl.wordEmpty': 'vazios' })[key];
  assert.equal(SQL_TEMPLATES.length, 7);
  assert.equal(sqlTemplate('sql.tpl.filter', '', '', pt), `SELECT * FROM "tabela" WHERE CAST("coluna" AS VARCHAR) ILIKE '%texto%' LIMIT 100;`);
  // aspa no nome dobrada; o nome com espaco entre aspas
  assert.equal(sqlTemplate('sql.tpl.empty', 'a"b', 'c d', pt), `SELECT COUNT(*) AS total, COUNT(*) FILTER (WHERE "c d" IS NULL OR trim(CAST("c d" AS VARCHAR)) = '') AS vazios FROM "a""b";`);
  for (const [key] of SQL_TEMPLATES) assert.doesNotMatch(sqlTemplate(key, 'T', 'C', pt), /[{}]|^(?!SELECT )/, key);
  // o SQL que ja estava sem ponto e virgula ganha um: os dois comandos rodam (1.5.1; dava erro de sintaxe)
  assert.deepEqual([withTemplate('', 'X'), withTemplate(' \n', 'X'), withTemplate('SELECT 1 \n', 'X'), withTemplate('SELECT 1;', 'X')], ['X', 'X', 'SELECT 1;\n\nX', 'SELECT 1;\n\nX']);
  // depois de um comentario "--" no fim, o ponto e virgula vai na linha de baixo (na mesma linha o comentario o engoliria)
  assert.deepEqual([withTemplate('SELECT 1 -- a', 'X'), withTemplate('SELECT 1; -- a;', 'X')], ['SELECT 1 -- a\n;\n\nX', 'SELECT 1; -- a;\n;\n\nX']);
});

test('revisao 30/11: copiar no Windows com CRLF, como Python e Zig (log, celula, linhas); fora dele, o texto como esta', () => {
  assert.equal(clipText('10:00  a\n10:01  b\r\nc', true), '10:00  a\r\n10:01  b\r\nc');
  assert.equal(clipText('a\nb', false), 'a\nb');
  // a grade e o Log copiam com CRLF no Windows: app.spec.js "copying on Windows ends lines with CRLF..."
});

test('revisao 30/11: milhar sempre, como o Python (o espanhol tambem em 4 digitos)', () => {
  assert.deepEqual(
    [groupDigits(4452, 'en'), groupDigits(4452, 'pt-BR'), groupDigits(4452, 'es'), groupDigits(36804, 'es'), groupDigits(27, 'es')],
    ['4,452', '4.452', '4.452', '36.804', '27'],
  );
});
