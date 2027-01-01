// NIVEL BASICO: Logica da grade sem interface: texto para copiar, colunas ocultas, filtros e busca por palavras
// NIVEL TECNICO: plain module so `node --test` can run it without a browser
import { FIT_ROWS } from './menus.js';

// por aba (data, schema, sql, terms): { table, widths } da grade dela, guardadas enquanto outra aba esta na tela (a
// grade sai da pagina)
export const kept = {};

// Valor de uma celula como texto puro; NULL vira nullText (vazio para copiar; na grade, "NULL" com Settings > Exibir NULL)
export function cellText(value, nullText = '') {
  return value === null || value === undefined ? nullText : String(value);
}

// Campo no formato que o Excel entende ao colar: TAB, quebra de linha ou aspas dentro do valor
// exigem o campo entre aspas, com as aspas internas dobradas
export function tsvField(value) {
  const text = cellText(value);
  return /[\t\r\n"]/.test(text) ? `"${text.replaceAll('"', '""')}"` : text;
}

// Linha inteira separada por TAB, na ordem das colunas; withHeader poe os nomes na linha de cima
export function rowToTsv(columnNames, row, withHeader = false) {
  const line = columnNames.map((name) => tsvField(row[name])).join('\t');
  return withHeader ? `${columnNames.map(tsvField).join('\t')}\r\n${line}` : line;
}

// Varias linhas com o cabecalho, sem nenhuma linha a mais: colar no Excel da exatamente o cabecalho e as linhas
export function rowsToTsv(columnNames, rows) {
  return [columnNames.map(tsvField).join('\t'), ...rows.map((row) => rowToTsv(columnNames, row))].join('\r\n');
}

// NIVEL BASICO: Linhas marcadas (aba Dados e Pesquisa Avancada). Cada linha leva a identidade que o backend deu (rowid do DuckDB ou, sem
// ele, o resumo de todos os valores) numa chave que nao e coluna; as marcas de uma tabela sao um Set de identidades
export const ROW_ID = Symbol('row id');

// linhas do backend com a identidade de cada uma (`ids` na mesma ordem)
export function withIds(rows, ids) {
  rows.forEach((row, i) => (row[ROW_ID] = ids[i]));
  return rows;
}

// o que a grade mostra: as marcadas no topo (ordem da tabela) e, abaixo, as linhas da pesquisa sem repetir as marcadas;
// only = so as marcadas
export function gridRows(marked, page, only = false) {
  if (only) return marked;
  const ids = new Set(marked.map((row) => row[ROW_ID]));
  return [...marked, ...page.filter((row) => !ids.has(row[ROW_ID]))];
}

// marca ou desmarca a linha: devolve a lista nova de marcadas (a antiga nao muda). rowid e numero e cresce na ordem
// da tabela, entao a lista fica nessa ordem; identidade de texto (tabela sem rowid) entra no fim
export function toggleMarked(marked, row) {
  const id = row[ROW_ID];
  if (marked.some((other) => other[ROW_ID] === id)) return marked.filter((other) => other[ROW_ID] !== id);
  const next = [...marked, row];
  return typeof id === 'number' ? next.sort((a, b) => a[ROW_ID] - b[ROW_ID]) : next;
}

// as marcas de cada tabela (Map tabela -> lista): Map novo com a lista desta tabela; a lista vazia tira a tabela
export function withMarks(marks, table, list) {
  const next = new Map(marks);
  if (list.length) next.set(table, list);
  else next.delete(table);
  return next;
}

// NIVEL BASICO: Pesquisa de termos. Termos = cada linha do texto colado, sem espacos nas pontas (a linha inteira e um
// termo, com os espacos de dentro); a quebra no fim da colagem do Excel nao abre outra linha. Preferencias (secao 22):
// linha em branco e linha so com "-" (" - " tambem; "TAG-1" fica) saem; desligadas, viram termo. Repetido (sem
// diferenciar maiusculas, como a comparacao) e pesquisado uma vez e contado em `repeated`. A primeira linha colada do
// Excel (o titulo da coluna) e um termo como os outros
// as linhas da caixa (\r\n, \n ou \r, como nas outras 3): a quebra no fim da colagem do Excel nao abre outra linha e a
// caixa vazia nao tem linha. "N linhas de entrada" e quantas sao (secao 22: nao muda com as Preferencias)
export const termLines = (text) => (text ? text.replace(/(\r\n|\n|\r)$/, '').split(/\r\n|\n|\r/) : []);

// Enter nas Preferencias = OK, como o botao padrao das outras 3: so um botao de acao com o foco (OK, Cancelar) faz a
// sua acao; numa opcao, caixa ou aba o Enter e OK. button: o botao com o foco ({ role }) ou null
export const enterIsOk = (key, button) => key === 'Enter' && (!button || button.role === 'tab');

// o texto copiado: no Windows com fim de linha CRLF, como Python (o Qt converte) e Zig; o \r\n que ja existe fica
export const clipText = (text, windows = /Windows/.test(globalThis.navigator?.userAgent ?? '')) =>
  windows ? text.replace(/\r?\n/g, '\r\n') : text;

// inteiro com o separador de milhar do idioma sempre, como o Python: 4,452 (en), 4.452 (pt-BR e es; o Intl do espanhol
// sozinho nao agrupa 4 digitos)
export const groupDigits = (n, lang) => Number(n).toLocaleString(lang, { useGrouping: 'always' });

// os numeros de sql.summary ("100+" no limite de linhas): do lado do Executar e no Log
export const sqlCounts = (fmt, { rows, columns, truncated }) => ({ rows: fmt(rows.length) + (truncated ? '+' : ''), columns: columns.length });

// largura comum dos botoes (secao 22): o maior texto nos 3 idiomas + 32 px com a borda, como Python, Go e o mockup v8
export const sameButtonWidth = (textWidths) => Math.ceil(Math.max(0, ...textWidths)) + 32;

// Lista de tabelas da esquerda, a mesma regra nas 4 (dono 14/12): ao abrir o arquivo, a largura do nome mais longo e
// da coluna Linhas, entre TABLES_LIST_MIN px e TABLES_LIST_MAX da janela; a janela redimensionada volta a lista para
// dentro desses limites; o arraste da borda vai de TABLES_DRAG_MIN px a TABLES_DRAG_MAX da janela e vale ate abrir
// outro arquivo (nada gravado). Nome maior rola de lado, inteiro.
export const TABLES_LIST_MIN = 262;
export const TABLES_LIST_MAX = 0.35;
export const TABLES_DRAG_MIN = 160;
export const TABLES_DRAG_MAX = 0.5;
export const TABLES_ROWS_SAMPLE = '0.000.000'; // a coluna Linhas guarda uma contagem de 7 digitos antes das contagens (as 4)
// em volta das duas colunas: 10 px de cada lado de cada celula (Sidebar.svelte), a linha de 1 px entre elas, a moldura
// de 2 px e o trilho de 12 px da barra fina (app.css), sempre reservado, como Python e Zig
export const TABLES_LIST_PAD = 4 * 10 + 1 + 2 + 12;
export const tablesListWidth = (needed, win) =>
  Math.round(Math.min(Math.max(TABLES_LIST_MIN, needed), Math.max(TABLES_LIST_MIN, win * TABLES_LIST_MAX)));
// numa janela estreita a metade nunca fica abaixo de TABLES_LIST_MIN (a largura com que o arquivo abre; 14/12, as 4)
export const tablesDragWidth = (w, win) =>
  Math.round(Math.min(Math.max(TABLES_DRAG_MIN, w), Math.max(TABLES_LIST_MIN, win * TABLES_DRAG_MAX)));

// NIVEL BASICO: Linhas de uma pagina (dono 15/12, 1.5.4): as de Linhas ou, em Ajustar a janela, as que cabem inteiras
// sob os titulos da area da grade `el` (ao menos 1; a ultima pode sair cortada quando a barra de rolagem de baixo
// aparece). Area fora da tela ou sem medida (o jsdom): `before`, as pedidas antes
const GRID_HEAD = 28; // px do titulo e de uma linha (Grid.svelte) antes da primeira medida
const GRID_ROW = 27;
const GRID_BAR = 5; // px da barra de baixo da grade (app.css ::-webkit-scrollbar), que a moldura vazia ainda nao tem
// a area da grade da aba Dados, do SQL ou da Pesquisa Avancada ('data', 'sql', 'terms'): a grade ou a moldura vazia
export const rowsArea = (area) => document.querySelector(`[data-rows-area="${area}"]`);
export function pageRows(limit, el, before) {
  if (limit !== FIT_ROWS) return limit;
  if (!el?.clientHeight) return before;
  const head = el.querySelector('thead')?.getBoundingClientRect().height || GRID_HEAD;
  const row = el.querySelector('tbody tr')?.getBoundingClientRect().height || GRID_ROW;
  const bar = el.classList.contains('grid-frame') ? GRID_BAR : 0;
  return Math.max(1, Math.floor((el.clientHeight - bar - head) / row));
}

// NIVEL BASICO: Modelos da aba SQL (1.5.0), o mesmo SQL nas 4 versoes: 7 consultas so de leitura com a tabela aberta
// {t} e a 1a coluna dela {c}; a chave e a do rotulo no catalogo. CAST(... AS VARCHAR): ILIKE numa coluna numerica da
// Binder Error no DuckDB. Sem JOIN e so SELECT
export const SQL_TEMPLATES = [
  ['sql.tpl.preview', 'SELECT * FROM {t} LIMIT 100;'],
  ['sql.tpl.filter', "SELECT * FROM {t} WHERE CAST({c} AS VARCHAR) ILIKE '%{text}%' LIMIT 100;"],
  ['sql.tpl.sort', 'SELECT * FROM {t} ORDER BY {c} DESC NULLS LAST LIMIT 100;'],
  ['sql.tpl.count', 'SELECT {c}, COUNT(*) AS total FROM {t} GROUP BY {c} ORDER BY total DESC LIMIT 100;'],
  ['sql.tpl.duplicates', 'SELECT {c}, COUNT(*) AS total FROM {t} GROUP BY {c} HAVING COUNT(*) > 1 ORDER BY total DESC LIMIT 100;'],
  ['sql.tpl.distinct', 'SELECT DISTINCT {c} FROM {t} ORDER BY {c} LIMIT 100;'],
  ['sql.tpl.empty', "SELECT COUNT(*) AS total, COUNT(*) FILTER (WHERE {c} IS NULL OR trim(CAST({c} AS VARCHAR)) = '') AS {empty} FROM {t};"],
];
const quoteIdent = (name) => `"${name.replace(/"/g, '""')}"`;
// o SQL do modelo `key`; sem tabela ou coluna aberta, a palavra do idioma (tabela, coluna) no lugar
export function sqlTemplate(key, table, column, t) {
  const words = { t: quoteIdent(table || t('sql.tpl.wordTable')), c: quoteIdent(column || t('sql.tpl.wordColumn')), text: t('sql.tpl.wordText'), empty: t('sql.tpl.wordEmpty') };
  return SQL_TEMPLATES.find(([k]) => k === key)[1].replace(/\{(\w+)\}/g, (_, w) => words[w]);
}
// um modelo na caixa do SQL: sozinho na caixa vazia, senao no fim depois de uma linha em branco (o SQL de antes com ";")
// depois de um comentario "--" o ";" vai na linha de baixo: na mesma linha o comentario o engoliria
export function withTemplate(sql, tpl) {
  const kept = sql.trimEnd();
  const end = /--[^\n]*$/.test(kept) ? '\n;' : kept.endsWith(';') ? '' : ';';
  return kept ? `${kept}${end}\n\n${tpl}` : tpl;
}

export function parseTerms(text, ignore = { blank: true, dash: true }) {
  const lines = termLines(text).map((line) => line.trim()).filter((term) => !(ignore.blank && !term) && !(ignore.dash && term === '-'));
  const terms = uniqueTerms(lines);
  return { terms, repeated: lines.length - terms.length };
}

// cada termo uma vez, o primeiro: sem caixa nem acentos, como a pesquisa (dono 16/12); o fold vazio (so marcas de acento)
// fica o proprio termo: nao e a linha em branco (PR 35)
export function uniqueTerms(terms) {
  const seen = new Set();
  return terms.filter((term) => {
    const key = fold(term) || term;
    return !seen.has(key) && seen.add(key);
  });
}

// resultado da pesquisa (hits = [{ ord, table, count }] do backend, na ordem das tabelas): tabelas com acerto e as
// linhas de cada uma, termos nao encontrados na ordem colada, quantos termos foram achados e o total de linhas. Em etapas
// (1.5.11): os termos de todas, uma lista depois da outra; o termo de duas etapas conta uma vez, e a tabela que so passou
// pelas anteriores (0 linhas) fica de fora
export function termsOutcome(terms, hits) {
  const tables = [];
  const found = new Set();
  for (const { ord, table, count } of hits) {
    found.add(ord);
    const last = tables.at(-1);
    if (last?.table === table) last.count += count;
    else tables.push({ table, count });
  }
  const notFound = uniqueTerms(terms.filter((_, ord) => !found.has(ord)));
  return {
    tables: tables.filter((t) => t.count),
    notFound,
    found: uniqueTerms(terms).length - notFound.length,
    rows: tables.reduce((sum, t) => sum + t.count, 0),
  };
}

// NIVEL BASICO: Os exemplos da caixa vazia da Pesquisa Avancada e de "Como a pesquisa compara" (dono 16/12, pedido 102 e
// as correcoes das 14h: dois ou mais em encontra e em nao encontra): dados, iguais nos 3 idiomas e nas 4, conferidos no
// motor (src/backend/terms.rs): [termo, celulas que encontra, celulas que nao encontra]. Dono 16/12 ~14h58: 2 por modo,
// para caberem no espacamento padrao; a linha do numero saiu (a regra dele fica no "Como a pesquisa compara"). Uma
// celula { text } seria a de uma coluna de texto. Dono 17/12 (mais exemplos, se couber): 3 por modo, o terceiro com um
// codigo curto (U9A), mais estreito que os outros em cada coluna (a largura dos 2 modos lado a lado nao muda)
export const TERM_EXAMPLES = {
  whole: [['ABC-123', ['ABC-123', 'abc-123'], ['ABC-1234', 'AB']], ['ação', ['Ação', 'ACAO'], ['reação', 'ações']], ['U9A', ['U9A', 'u9a'], ['U19A', 'U9A1']]],
  contains: [['ABC', ['ABC-123', 'xabcx'], ['AB-C', 'A BC']], ['ação', ['Reação', 'ACAO 1'], ['aça', 'ações']], ['U9', ['U9A', 'XU9'], ['U19A', 'U 9']]],
};
export const cellsText = (t, cells) => cells.map((c) => (typeof c === 'string' ? c : t('terms.textCell', { cell: c.text }))).join(', ');

// o texto mais largo em pixels na letra da pagina (PR 36: em letras, um nome mais curto de letras largas ainda
// alargava a caixa de andamento); o jsdom mede todo texto com 0 px, entao ali decidem as letras (como o Go, logic.ts)
export function widestText(texts) {
  // um span escondido por texto, todos de uma vez e lidos depois: um layout para a lista, nao um por tabela (PR 36)
  const box = document.createElement('div');
  box.style.cssText = 'position: absolute; visibility: hidden; white-space: pre';
  box.append(...texts.map((s) => Object.assign(document.createElement('span'), { textContent: s })));
  document.body.append(box);
  let [best, most] = ['', -1];
  [...box.children].forEach((span, i) => {
    const w = span.getBoundingClientRect().width;
    if (w > most || (w === most && texts[i].length > best.length)) [best, most] = [texts[i], w];
  });
  box.remove();
  return best;
}

// NIVEL BASICO: Tabelas favoritas (so na memoria, pelo nome): a lista mostra as favoritas primeiro, em ordem alfabetica,
// e depois as outras na ordem de sempre. `names` ja vem filtrada; favorita que nao esta nela nao aparece
// as favoritas na ordem do nome sem maiusculas, comparado codigo a codigo (1.5.3: o localeCompare punha "_" e acentos
// na ordem do idioma); o Go igual a este, o Python com lower e o Zig com as maiusculas ASCII e Latin-1 (14/12)
const byFoldedName = (a, b) => {
  const [x, y] = [a.toLowerCase(), b.toLowerCase()];
  return x < y ? -1 : x > y ? 1 : 0;
};
export function favoritesFirst(names, favorites) {
  const favorite = names.filter((name) => favorites.has(name)).sort(byFoldedName);
  return [...favorite, ...names.filter((name) => !favorites.has(name))];
}

// favoritar ou desfavoritar: Set novo com o nome trocado de lado (a mesma troca das colunas ocultas)
export const toggleFavorite = (favorites, name) => toggleHidden(favorites, name);

// NIVEL BASICO: Colunas ocultas: `hidden` e um Set com os nomes; a grade recebe so as visiveis
// (pesquisa e exportacao continuam com todas)
export function visibleColumns(columns, hidden) {
  return columns.filter((col) => !hidden.has(col.name));
}

// largura de uma caixa do dialogo Colunas (CSS): caixa + nome mais longo. Em `ch` (largura
// do "0"): as maiusculas largas do Segoe UI (M, W) tem ate ~1,6ch
export const COLUMN_CELL_MIN = 160; // px: a largura minima de cada caixa de Colunas, a do Go (dialogs.tsx)
export function columnCellWidth(columns) {
  const longest = (key) => Math.max(1, ...columns.map((col) => String(col[key] ?? '').length));
  // os 36 px: a caixinha (13), o espaco ate o nome (6, .column-list label) e folga (o tipo saiu, como no Python:
  // TA-A11); dono 17/12, como o Go: no minimo
  // COLUMN_CELL_MIN (o meio termo: nome inteiro e sem branco demais)
  return `max(${COLUMN_CELL_MIN}px, calc(${(longest('name') * 1.6).toFixed(1)}ch + 36px))`;
}

// novo Set com a coluna trocada de lado (oculta <-> visivel); o Set antigo nao muda
export function toggleHidden(hidden, name) {
  const next = new Set(hidden);
  if (!next.delete(name)) next.add(name);
  return next;
}

// menu do cabecalho: como toggleHidden, menos para a ultima coluna visivel (total = colunas da tabela), que fica
export function toggleShown(hidden, name, total) {
  return !hidden.has(name) && total - hidden.size <= 1 ? hidden : toggleHidden(hidden, name);
}

// Mostrar todas (hide = false) / Ocultar todas (hide = true) so nas colunas listadas no dialogo Colunas
// (com busca, so as que aparecem); devolve um Set novo. Ocultar nunca deixa a tabela (total colunas) sem coluna
// visivel: com todas ocultas, a primeira listada volta (como no Zig)
export function setListed(hidden, names, hide, total = Infinity) {
  const next = new Set(hidden);
  for (const name of names) {
    if (hide) next.add(name);
    else next.delete(name);
  }
  if (hide && next.size >= total) next.delete(names[0]);
  return next;
}

// NIVEL BASICO: Filtros da grade: lista de { column, value } somados com AND na consulta ao banco.
// Filtrar de novo pela mesma coluna troca o valor (dois valores diferentes na mesma coluna nao achariam nada)
export function withFilter(filters, column, value) {
  return [...filters.filter((f) => f.column !== column), { column, value: value ?? null }];
}

// como o filtro aparece na tela: code = 'A-01', status = 2, note IS NULL
export function filterLabel({ column, value }) {
  if (value === null) return `${column} IS NULL`;
  return `${column} = ${typeof value === 'string' ? `'${value}'` : value}`;
}

// NIVEL BASICO: Texto para comparar na busca: minusculas e sem acento (ç vira c, ã vira a)
// NIVEL TECNICO: NFD splits a letter from its accent, \p{M} drops the accent marks
export function fold(text) {
  return text.toLowerCase().normalize('NFD').replace(/\p{M}/gu, '');
}

// Palavras da busca (separadas por espaco), ja sem acento e em minusculas; busca vazia = nenhuma palavra
export function searchWords(query) {
  return fold(query).split(/\s+/).filter(Boolean);
}

// true quando o texto (ja dobrado por fold) contem todas as palavras, em qualquer ordem
export function hasAllWords(text, words) {
  return words.every((word) => text.includes(word));
}

// NIVEL BASICO: Log recolhido: entradas que contam como nao lidas (erros e avisos ainda nao resolvidos)
export function unreadEntries(entries) {
  return entries.filter((e) => e.level !== 'info' && !e.resolved);
}

// Erros de um contexto (ex.: 'err.sql') resolvidos: um SQL que rodou depois sem erro tira o erro anterior da barra de
// status e do contador; o texto continua no log
export function resolveContext(entries, context) {
  return entries.map((e) => (e.context === context && !e.resolved ? { ...e, resolved: true } : e));
}

// NIVEL BASICO: Log recolhido: a linha que a barra de status mostra entre as nao lidas: o ultimo erro, senao o ultimo
// aviso; null quando nao ha nenhum (a barra mostra a ultima acao)
export function importantEntry(entries) {
  return entries.findLast((e) => e.level === 'error') ?? entries.findLast((e) => e.level === 'warning') ?? null;
}

// NIVEL BASICO: Erro do motor (DuckDB/SQLite) na barra de status: uma linha so, com o prefixo traduzido e sem o tipo
// do motor ("Parser Error: "); o texto inteiro (LINE 1, ^^^) fica no log
export function statusLine(text) {
  return text.split('\n')[0].replace(/^([^:]+: )[A-Z][A-Za-z ]* Error: /, '$1');
}
