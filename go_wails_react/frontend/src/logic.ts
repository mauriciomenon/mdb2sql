// Rules without React: constants, terms, TSV copy, filters, the About lines, progress, log and status lines
import { groupDigits, LANGS, translate, type T } from './i18n';
import type { AppInfo, Filter, Ignore, LogEntry, Marks, Match, Progress, Row, Scope, TableHits, Theme, View } from './types';

export const ROW_LIMITS = [50, 100, 500, 1000]; // more would render too many cells (130-column tables)
// "Fit to window" (owner 15/12, 1.5.4): the rows that fit whole in the grid; never sent to Go (pageRows). The Rows
// list, View > Rows and Preferences > General offer them in this order; 100 when nothing is saved
export const FIT_ROWS = 0;
export const FIT_DELAY_MS = 150; // the height still this long: Fit to window measures the grid again (Rust FIT_DELAY_MS)
export const ROW_CHOICES = [...ROW_LIMITS, FIT_ROWS];
export const DEFAULT_ROWS = 100;
// Rows as Go saves them (Preferences > General): "50" ... "1000" or "fit"; anything else is the default
export const rowsChoice = (saved?: string) => (saved === 'fit' ? FIT_ROWS : ROW_LIMITS.includes(Number(saved)) ? Number(saved) : DEFAULT_ROWS);
export const rowsSaved = (rows: number) => (rows === FIT_ROWS ? 'fit' : String(rows));
const GRID_HEAD = 28; // px of the title row and of a row (Grid.css), before the first render measures them
const GRID_ROW = 27;
// the grid area of the Data, Schema and SQL tabs ('table') or of the Advanced Search ('terms')
export const rowsArea = (area: 'table' | 'terms') => document.querySelector<HTMLElement>(`[data-rows-area="${area}"]`);
// the rows of a page: the Rows choice or, in Fit to window, the rows that fit whole under the titles of `el` (at
// least 1; the last one may show cut when the bottom scroll bar appears). An area not on screen (or not laid out): 100
export function pageRows(limit: number, el: HTMLElement | null): number {
  if (limit !== FIT_ROWS) return limit;
  if (!el?.clientHeight) return DEFAULT_ROWS;
  const head = el?.querySelector('thead')?.getBoundingClientRect().height || GRID_HEAD;
  const row = el?.querySelector('tbody tr')?.getBoundingClientRect().height || GRID_ROW;
  return Math.max(1, Math.floor((el.clientHeight - head) / row));
}
export const TYPING_PAUSE = 300; // ms without typing before the table list filter and the Data search apply (Enter: at once)
export const THEMES: Theme[] = ['system', 'light', 'dark'];
export const SCOPES: Scope[] = ['table', 'all'];
export const MATCHES: Match[] = ['whole', 'contains'];
// the examples of the empty terms box and of "How the search compares" (owner 16/12, request 102; 14h: two or more
// found and not found): data, the same in the 3 languages and the 4 versions (Rust grid.js), true in the engine
// (backend/terms.go): [term, cells it finds, cells it does not find, the last of those is a text cell (its mark closes
// the list)]. Exact reads a number-like TERM as a number for the numeric columns (1234.5, 1234.50 and 1234 are such
// cells); a text column is text. Owner 16/12 ~14h58: 2 examples a mode, to fit the spacing of the theme (the number
// row left: its rule stays in How the search compares, as Rust grid.js) and Exact does not find "ABC-1234, AB" (was
// "ABC-1234, ABC": the Spanish frame needed 465.9 of 460 px; shorter, a part is still not enough). Owner 17/12 (more
// examples, if they fit): 3 a mode, the third with a short code (U9A), narrower than the others in each column (the
// width of the 2 modes side by side does not change), as Rust grid.js
export const TERM_EXAMPLES: Record<Match, [string, string, string, boolean?][]> = {
  whole: [['ABC-123', 'ABC-123, abc-123', 'ABC-1234, AB'], ['ação', 'Ação, ACAO', 'reação, ações'], ['U9A', 'U9A, u9a', 'U19A, U9A1']],
  contains: [['ABC', 'ABC-123, xabcx', 'AB-C, A BC'], ['ação', 'Reação, ACAO 1', 'aça, ações'], ['U9', 'U9A, XU9', 'U19A, U 9']],
};
export const missText = (miss: string, text: boolean | undefined, t: T) => (text ? t('terms.textCell', miss) : miss);
// the widest text in pixels in the font of the page (PR 36: in letters a shorter name of wider letters could still
// widen the progress box); jsdom measures every text as 0 px, so there the letters decide
export function widestText(texts: string[]): string {
  // one hidden span per text, appended at once and read after: one layout for the list, not one per table (PR 36)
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
export const VIEWS: View[] = ['data', 'schema', 'sql', 'terms']; // tab order
// the formats of the Export items, in menu order: Current table, Marked rows and SQL result; the two schemas; Advanced
// Search report; Whole database
export const TABLE_FORMATS = ['csv', 'xlsx', 'sqlite', 'duckdb'];
export const SCHEMA_FORMATS = ['csv', 'xlsx'];
export const REPORT_FORMATS = ['xlsx', 'csv', 'sqlite', 'duckdb'];
export const DATABASE_FORMATS = ['xlsx', 'sqlite', 'duckdb'];
export const WIDE_SHOWN = 5; // columns listed in the question about integers beyond SQLite's 64 bits
// standard 22: every button of the top bar and of the Advanced Search has the size of the longest of their texts in the
// 3 languages (Sized), never the size of its own text
export const SAME_BUTTONS = LANGS.flatMap((l) =>
  ['top.open', 'top.export', 'terms.clear', 'btn.back', 'terms.search', 'terms.preferences', 'terms.copyRows', 'terms.save', 'status.copy', 'sql.templates', 'sql.run'].map((k) => translate(l, k)),
);
// SQL tab templates (1.5.0), the same SQL in the 4 versions: 7 read-only queries with the open table {t} and its
// first column {c}. CAST(... AS VARCHAR): ILIKE on a numeric column is a Binder Error in DuckDB. No JOIN, SELECT only
const SQL_TEMPLATES: [string, string][] = [
  ['sql.tpl.preview', 'SELECT * FROM {t} LIMIT 100;'],
  ['sql.tpl.filter', "SELECT * FROM {t} WHERE CAST({c} AS VARCHAR) ILIKE '%{text}%' LIMIT 100;"],
  ['sql.tpl.sort', 'SELECT * FROM {t} ORDER BY {c} DESC NULLS LAST LIMIT 100;'],
  ['sql.tpl.count', 'SELECT {c}, COUNT(*) AS total FROM {t} GROUP BY {c} ORDER BY total DESC LIMIT 100;'],
  ['sql.tpl.duplicates', 'SELECT {c}, COUNT(*) AS total FROM {t} GROUP BY {c} HAVING COUNT(*) > 1 ORDER BY total DESC LIMIT 100;'],
  ['sql.tpl.distinct', 'SELECT DISTINCT {c} FROM {t} ORDER BY {c} LIMIT 100;'],
  ['sql.tpl.empty', "SELECT COUNT(*) AS total, COUNT(*) FILTER (WHERE {c} IS NULL OR trim(CAST({c} AS VARCHAR)) = '') AS {empty} FROM {t};"],
];
const quoteIdent = (name: string) => `"${name.replace(/"/g, '""')}"`;
// [label, SQL] of the 7 templates; with no table or column open, the word of the language (table, column) in its place
export function sqlTemplates(table: string, column: string, t: T): [string, string][] {
  const words: Record<string, string> = { t: quoteIdent(table || t('sql.tpl.wordTable')), c: quoteIdent(column || t('sql.tpl.wordColumn')) };
  Object.assign(words, { text: t('sql.tpl.wordText'), empty: t('sql.tpl.wordEmpty') });
  return SQL_TEMPLATES.map(([key, sql]) => [t(key), sql.replace(/\{(\w+)\}/g, (_, w) => words[w])]);
}
// a template in the SQL box: alone in an empty box, else at the end after a blank line (the SQL there ends with ";")
// after a "--" comment the ";" goes on the next line: on the same line the comment would swallow it
export function withTemplate(sql: string, tpl: string) {
  const kept = sql.trimEnd();
  const end = /--[^\n]*$/.test(kept) ? '\n;' : kept.endsWith(';') ? '' : ';';
  return kept ? `${kept}${end}\n\n${tpl}` : tpl;
}
// key Go puts in each Data row with the engine's rowid of that row (never a column name): marked rows are told apart by it
export const ROWID = '\u0000rowid';
export const NO_ROWS: Row[] = []; // one empty list, so the grid memos keep it between renders
export const sumRows = (hits: TableHits[]) => hits.reduce((n, h) => n + h.rows, 0);
// the copied text: on Windows with CRLF line ends, a cell with line breaks too, as Python, Tauri and Zig (review 1.4.1)
export const clipText = (text: string, windows = /Windows/.test(globalThis.navigator?.userAgent ?? '')) =>
  windows ? text.replace(/\r?\n/g, '\r\n') : text;
export { groupDigits }; // the thousands mark (i18n.ts): every count passed to a text gets it
// Table list on the left, one rule in the 4 versions (owner 14/12): on opening a file the list takes the width of the
// longest name plus the Rows column, between TABLES_LIST_MIN px and TABLES_LIST_MAX of the window; a resized window
// brings it back inside those limits; the border drag goes from TABLES_DRAG_MIN px to TABLES_DRAG_MAX of the window
// and lasts until another file opens (nothing saved). A longer name scrolls sideways, whole.
export const TABLES_LIST_MIN = 262;
export const TABLES_LIST_MAX = 0.35;
export const TABLES_DRAG_MIN = 160;
export const TABLES_DRAG_MAX = 0.5;
export const TABLES_ROWS_SAMPLE = '0.000.000'; // the Rows column holds a 7-digit count before the counts arrive (the 4)
export const TABLES_SIDE = 16; // the .sidebar padding-left (Sidebar.css): the list is this far from the window edge
export const tablesListWidth = (needed: number, win: number) =>
  Math.round(Math.min(Math.max(TABLES_LIST_MIN, needed), Math.max(TABLES_LIST_MIN, win * TABLES_LIST_MAX)));
// in a narrow window half of it is never under TABLES_LIST_MIN (the width a file opens with; 14/12, the 4)
export const tablesDragWidth = (w: number, win: number) =>
  Math.round(Math.min(Math.max(TABLES_DRAG_MIN, w), Math.max(TABLES_LIST_MIN, win * TABLES_DRAG_MAX)));

// Table list with favorites (standard item 34): the favorite tables of the list first, in alphabetical order, then the
// others as they were; a favorite name the open file does not have is simply not in the list
// favorites in name order without case, compared code by code (1.5.3: the plain sort put upper case first); Rust the
// same as this, Python with str.lower, Zig with the ASCII and Latin-1 capitals (14/12)
const byFoldedName = (a: string, b: string) => {
  const [x, y] = [a.toLowerCase(), b.toLowerCase()];
  return x < y ? -1 : x > y ? 1 : 0;
};
export const favoritesFirst = (tables: string[], favorites: Set<string>) => [
  ...tables.filter((tb) => favorites.has(tb)).sort(byFoldedName),
  ...tables.filter((tb) => !favorites.has(tb)),
];

// What tells a row apart from the others of its table: the engine's rowid when Go sent one, else all its values (rows
// equal in every value are then marked together)
export const rowKey = (row: Row, columns: string[]) => (ROWID in row ? `#${row[ROWID]}` : JSON.stringify(columns.map((c) => row[c] ?? null)));
// the marked rows of a table, as Go takes them; and the marks of a table with row marked or, if it was, unmarked
export const markedRows = (marks: Marks, table: string): Row[] => [...(marks[table]?.values() ?? [])];
export function withMark(marks: Marks, table: string, key: string, row: Row): Marks {
  const next = new Map(marks[table]);
  if (!next.delete(key)) next.set(key, row);
  return { ...marks, [table]: next };
}

// The lines of the terms box; the line break at the end of a paste from Excel does not start one more line
// the lines of the box (CRLF, LF or CR, as in the other three); the line break at the end of an Excel paste starts no
// line and the empty box has none. "N input lines" is how many (BRIEF 22: the preferences do not change it)
export const termLines = (text: string) => (text === '' ? [] : text.replace(/(\r\n|\n|\r)$/, '').split(/\r\n|\n|\r/));

// Terms of the text pasted in the Terms tab: one per line, without the spaces at the ends (the line is one term, its
// inner spaces kept); blank lines and lines with only "-" dropped unless the preferences keep them (standard 22); a
// term already in the list (ignoring case and accents, as the search does) counts as repeated and is searched once (Go: CleanTerms)
export function parseTerms(text: string, ignore: Ignore = { blank: true, dash: true }) {
  const seen = new Set<string>();
  const terms: string[] = [];
  let repeated = 0;
  for (const line of termLines(text)) {
    const term = line.trim();
    if ((ignore.blank && !term) || (ignore.dash && term === '-')) continue;
    const key = termKey(term); // once per line (PR 35)
    if (seen.has(key)) repeated++;
    else {
      seen.add(key);
      terms.push(term);
    }
  }
  return { terms, repeated };
}
// what tells two terms apart, as the search compares them; only an accent mark is its own key (PR 35 C)
export const termKey = (term: string) => normalizeText(term) || term;

// The lines of the About dialog, the same in the 4 versions (standard 18b), in this order, technical text only; then
// the GitHub / GitLab links (REPOS). Version from wails.json, commit and date written by the build, runtimes read now.
export function aboutLines(info: AppInfo, t: T): string[] {
  const v = (s = '') => s.replace(/^v/, '');
  const tools = [info.sqlite && `SQLite ${v(info.sqlite)}`, `DuckDB ${v(info.duckdb)}`, info.mdbtools].filter(Boolean).join(', ');
  return [
    info.buildTime ? `MDB2SQL (Go) - ${info.buildTime}` : 'MDB2SQL (Go)', // owner 15/12: which exe is open
    info.commit ? t('about.version', info.version, info.commit) /* owner 16/12: the date only beside the name */ : t('about.versionDev', info.version),
    [`Go ${info.go}`, `Wails ${v(info.wails)}`, info.webview].filter(Boolean).join(', '),
    t('about.tools', tools),
    t('about.odbc'),
    `${t('about.author')}: Mauricio Menon`,
    `${t('about.license')}: GPLv2`,
  ];
}
export const REPOS: [string, string][] = [
  ['GitHub', 'https://github.com/mauriciomenon/mdb2sql'],
  ['GitLab', 'https://gitlab.com/mauricio.menon/mdb2sql'],
];

// Texto do filtro ativo: SIGLA = 'U9A' | ID = 7 | NOTE IS NULL
// decimal: a DECIMAL comes as text since 1.5.1, but is shown as the number it is
export function filterLabel(f: Filter, decimal = false): string {
  if (f.value === null || f.value === undefined) return `${f.column} IS NULL`;
  return `${f.column} = ${typeof f.value === 'string' && !decimal ? `'${f.value}'` : String(f.value)}`;
}

// Um filtro por coluna: filtrar de novo a mesma coluna troca o valor (dois valores com AND nao casariam nada)
export const withFilter = (filters: Filter[], f: Filter) => [...filters.filter((x) => x.column !== f.column), f];

export const cellText = (v: unknown) => String(v ?? '');

// Schema > Nullable: Go sends YES/NO; shown translated (Sim/Nao, Si/No, Yes/No)
export const nullableText = (v: string, t: T) => (v === 'YES' ? t('schema.yes') : v === 'NO' ? t('schema.no') : v);

// Text a grid cell shows: NULL as nullText (Settings > Show NULL: "NULL" or empty); copy and search use cellText
export const gridText = (v: unknown, nullText: string) => (v === null || v === undefined ? nullText : String(v));

// Regra de colagem do Excel/Sheets: campo com TAB, quebra de linha ou aspas vai entre aspas, com aspas dobradas
// !T: Without the quoting, a TAB or line break inside a value would shift the pasted cells
export function tsvField(v: unknown): string {
  const s = cellText(v);
  return /[\t\r\n"]/.test(s) ? `"${s.replace(/"/g, '""')}"` : s;
}

export function rowToTsv(columns: string[], row: Row, withHeader: boolean): string {
  const line = columns.map((c) => tsvField(row[c])).join('\t');
  return withHeader ? `${columns.map(tsvField).join('\t')}\r\n${line}` : line;
}

// Minusculas sem acentos (NFD e remove as marcas combinantes): "EXCITAÇÃO" -> "excitacao", "ñ" -> "n"
export const normalizeText = (s: string) => s.toLowerCase().normalize('NFD').replace(/\p{M}/gu, '');

// Palavras da busca ja normalizadas; vazio = sem filtro
export const searchWords = (query: string) => normalizeText(query).split(/\s+/).filter(Boolean);

// Casa quando TODAS as palavras aparecem no texto (uma celula ou um nome de tabela), em qualquer ordem
export const hasAllWords = (text: string, words: string[]) => words.every((w) => text.includes(w));

// A drag started by a mousedown (1.5.3: one for the column edge, the table list edge and the Log border): move gets the
// distance from the start on every mouse move, end runs once when the button is released (a release outside the window
// may never reach the page: the first move without the button ends the drag)
export function dragFrom(e: { clientX: number; clientY: number; preventDefault(): void }, move: (dx: number, dy: number) => void, end?: () => void) {
  e.preventDefault();
  const [x0, y0] = [e.clientX, e.clientY];
  const onMove = (ev: MouseEvent) => (ev.buttons ? move(ev.clientX - x0, ev.clientY - y0) : up());
  const up = () => {
    window.removeEventListener('mousemove', onMove);
    window.removeEventListener('mouseup', up);
    end?.();
  };
  window.addEventListener('mousemove', onMove);
  window.addEventListener('mouseup', up);
}

// Os nomes que tem todas as palavras da busca, sem acento nem caixa (lista de tabelas e caixa Colunas; 1.5.3: um so)
export function filterNames(names: string[], query: string): string[] {
  const words = searchWords(query);
  return words.length ? names.filter((n) => hasAllWords(normalizeText(n), words)) : names;
}

// Go counts tables when it loads or exports a database and rows when it exports one table or result
export function progressText(verb: string, p: Progress | null, t: T): string {
  if (!p?.label) return verb;
  return p.total > 0 ? t('progress.of', verb, p.label, p.done, p.total) : t('progress.count', verb, p.label, p.done);
}

// Linha do painel Log: hora local HH:MM:SS + texto
export const logLine = (text: string, at = new Date()) => `${at.toTimeString().slice(0, 8)}  ${text}`;

// First line of a message (the status bar shows one line; the log keeps the whole text)
export const firstLine = (s: string) => s.split(/\r?\n/).find((l) => l.trim() !== '')?.trim() ?? '';

// The typed path without the spaces and the quotes of a path pasted from Explorer ("Copy as path"), as Python (GO-A13)
export const typedPath = (text: string) => text.trim().replace(/^"+|"+$/g, '');

// The same file by its path text (the file already open is F5), as Python, Zig and Go SamePath: on Windows without case
// and with / as \, elsewhere exact (review 16/12: c:/d/a.db against C:\D\A.db started clean; PR 35: the system decides,
// not the shape of the path, as the other 3)
const windowsForm = (p: string) => p.replaceAll('/', '\\').toLowerCase();
export const samePath = (a: string, b: string, windows = /Windows/.test(globalThis.navigator?.userAgent ?? '')) =>
  windows ? windowsForm(a) === windowsForm(b) : a === b;

// Engine error of the SQL tab in one line: 'Parser Error: syntax error at or near "selec"\n\nLINE 1...' becomes
// 'syntax error at or near "selec"'
export const sqlErrorSummary = (s: string) => firstLine(s).replace(/^[A-Za-z ]*Error:\s*/, '');
// Status bar line of an error without the engine's error kind, as the Python ('...: Invalid Error: x' -> '...: x')
export const statusSummary = (s: string) => firstLine(s).replace(/: (?:[A-Za-z]+ )+Error: /, ': ');

// Log panel height: about 10% of the window, at least 3 lines of the 13 px log font, at most 25% of the window
export const LOG_MIN = 68;
export const clampLogHeight = (h: number, windowHeight: number) => Math.round(Math.max(LOG_MIN, Math.min(h, windowHeight * 0.25)));

// Status bar: the last unread error, else the last unread warning, else the error or the status; with the log open
// everything is read (readMark = entries.length). An error already read keeps its whole text as the tip (1.5.2)
export function statusLine(entries: LogEntry[], readMark: number, status: string, error: string) {
  const unread = entries.slice(readMark).filter((e) => e.level !== 'info' && !e.cleared);
  const pick = unread.findLast((e) => e.level === 'error') ?? unread.findLast((e) => e.level === 'warn');
  const tip = pick ? pick.tip : error ? entries.findLast((e) => e.level === 'error' && e.text === error)?.tip : undefined;
  return { text: pick?.text ?? (error || status), tip, level: pick?.level ?? (error ? 'error' : 'info'), unread: unread.length };
}

export function getWailsBridge(t: T) {
  const bridge = window.go?.main?.App;
  if (!bridge) {
    throw new Error(t('err.bridge'));
  }
  return bridge;
}
