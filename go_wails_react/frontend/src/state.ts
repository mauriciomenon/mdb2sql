// The state of the screen: every useState and useRef of the App, and the texts in the current language
import { useRef, useState } from 'react';
import { groupDigits, LANGS, translate, translateN, type Lang, type T, type TN } from './i18n';
import type { AppInfo, AskSome, Column, DisplayWarning, Filter, Ignore, Job, LogEntry, Marks, Match, MenuName, Progress, QueryResult, Question, Row, Scope, TableHits, TermPrefs, TermsResult, TermStep, Theme, View } from './types';
import { clampLogHeight, DEFAULT_ROWS, TABLES_LIST_MIN } from './logic';

export function useAppState() {
  // the first paint speaks the default language (index.html, pt-BR), not English, until the saved one arrives
  const [lang, setLang] = useState<Lang>(() => LANGS.find((l) => l === document.documentElement.lang) ?? 'pt-BR');
  // t reads the language when called, not when its render ran: work started by an older render (the startup file)
  // finishes in the current language
  const langRef = useRef<Lang>(lang);
  langRef.current = lang;
  const t: T = (key, ...args) => translate(langRef.current, key, ...args);
  const tn: TN = (key, n, ...args) => translateN(langRef.current, key, n, ...args); // "1 tabela", "2 tabelas"
  const [tables, setTables] = useState<string[]>([]);
  const [counts, setCounts] = useState<Record<string, number>>({}); // rows of each table (table list, as Zig)
  const [dbName, setDbName] = useState('');
  const [pathText, setPathText] = useState(''); // path field of the top bar (Open/Enter opens it)
  const [openedPath, setOpenedPath] = useState(''); // the open file, which F5 opens again
  const searchRef = useRef<HTMLInputElement>(null); // Ctrl+F
  const sqlRef = useRef<HTMLTextAreaElement>(null); // Ctrl+3
  const termsRef = useRef<HTMLTextAreaElement>(null); // Ctrl+4
  const [source, setSource] = useState('');
  const [converted, setConverted] = useState(false);
  const [filter, setFilter] = useState('');
  const [tableFilter, setTableFilter] = useState(''); // filter applied to the table list, after a pause
  const [selectedTable, setSelectedTable] = useState('');
  const [rows, setRows] = useState<Row[]>([]);
  const [rowCount, setRowCount] = useState(0);
  const [schema, setSchema] = useState<Column[]>([]);
  const [view, setView] = useState<View>('data');
  const [limit, setLimit] = useState(DEFAULT_ROWS); // Rows: 50, 100, 500, 1000 or FIT_ROWS (Preferences > General at startup)
  const [shownRows, setShownRows] = useState(DEFAULT_ROWS); // the rows asked for the Data page on screen (Fit to window: measured)
  const [defaultRows, setDefaultRows] = useState(DEFAULT_ROWS); // Preferences > General > Default rows
  const limitRef = useRef(limit); // the same Rows, for openPath started by an older render (startup file)
  limitRef.current = limit;
  const [status, setStatusText] = useState(() => translate('en', 'status.none'));
  const [error, setErrorText] = useState('');
  const [job, setJob] = useState<Job | null>(null); // the running load, export or term search
  const [progress, setProgress] = useState<Progress | null>(null);
  const [theme, setThemeState] = useState<Theme>('system');
  const [showNull, setShowNull] = useState(false); // Settings > Show NULL (off: a NULL cell is empty)
  const [openDir, setOpenDir] = useState(''); // the folder File > Open starts in (Settings > Preferences)
  const [openMenu, setOpenMenu] = useState<MenuName | null>(null);
  const [about, setAbout] = useState<AppInfo | null>(null);
  const [search, setSearch] = useState('');
  const [tableSearch, setTableSearch] = useState(''); // search applied in the database (Data tab), after a pause
  // the Data tab searches all tables unless Settings say otherwise (standard 18a: with the first table open, a search
  // of that table only found nothing)
  const [scope, setScope] = useState<Scope>('all'); // where the Data tab searches now
  const [defaultScope, setDefaultScope] = useState<Scope>('all'); // Settings > Default search scope
  const defaultScopeRef = useRef<Scope>('all'); // the same, for openPath started by an older render (startup file)
  // "All tables" result and the search it answers (null = searching or failed)
  const [hits, setHits] = useState<{ search: string; tables: TableHits[] } | null>(null);
  // the table of that list opened in Current table and the term of the list: the way back to it (owner 16/12, request 100)
  const [backTo, setBackTo] = useState<{ table: string; find: string } | null>(null);
  const [searching, setSearching] = useState(false);
  const [sel, setSel] = useState<{ row: Row; col: string } | null>(null); // selected cell
  // open context menu: of the selected cell, of a column header (header = column name), of the status bar or of a table
  // of the table list (table = its name)
  const [menu, setMenu] = useState<{ x: number; y: number; header?: string; status?: boolean; table?: string } | null>(null);
  // favorite tables, by name, while the program is open (not saved; another file or F5 keeps them)
  const [favorites, setFavorites] = useState<Set<string>>(new Set());
  const toggleFavorite = (table: string) =>
    setFavorites((old) => {
      const next = new Set(old);
      if (!next.delete(table)) next.add(table);
      return next;
    });
  const [filters, setFilters] = useState<Filter[]>([]); // of the current table, applied by Go in the query
  const [hidden, setHidden] = useState<Set<string>>(new Set()); // hidden columns of the current table
  // width of each Data column of the current table: measured when it opens (Grid) or dragged by hand
  const [widths, setWidths] = useState<Record<string, number>>({});
  const [colsOpen, setColsOpen] = useState(false); // "Columns" dialog
  const [sql, setSql] = useState('');
  const [result, setResult] = useState<QueryResult | null>(null);
  const [resultSql, setResultSql] = useState(''); // SQL of the result shown (what "Export SQL result" writes)
  const [logLines, setLogLines] = useState<LogEntry[]>([]);
  const [logOpen, setLogOpen] = useState(false); // collapsed by default
  const [readMark, setReadMark] = useState(0); // log lines before this one were seen
  const [logHeight, setLogHeight] = useState(() => clampLogHeight(Math.round(window.innerHeight * 0.1), window.innerHeight));
  const [displayWarn, setDisplayWarn] = useState<DisplayWarning | null>(null); // Linux: X11 missing, on Wayland
  // question asked on exit (export running, converted SQLite not saved); resolve gets the value of the button (null = Esc, x)
  const [question, setQuestion] = useState<(Question & { resolve: (answer: string | null) => void }) | null>(null);
  const quitting = useRef(false); // the exit questions are open: another X or Ctrl+Q asks nothing more
  const [marks, setMarks] = useState<Marks>({}); // marked rows of the Data tab
  const [markedRows, setMarkedRows] = useState<{ table: string; rows: Row[] }>({ table: '', rows: [] }); // in table order
  const [onlyMarked, setOnlyMarked] = useState(false); // View > Only marked rows
  const markReq = useRef(0);
  // Terms tab: the pasted text, Exact | Contains (default in Settings), Current table | All tables, the answer and
  // the rows of the table chosen in its list
  const [termsText, setTermsText] = useState('');
  const [match, setMatch] = useState<Match>('whole');
  const [defaultMatch, setDefaultMatch] = useState<Match>('whole');
  // the Advanced Search has its own default scope (Settings > Preferences..., All tables at first: standard 17 and 22),
  // whatever the default scope of the Data tab; and the lines that are not terms (blank, only "-")
  const [termsScope, setTermsScope] = useState<Scope>('all');
  const [ignore, setIgnore] = useState<Ignore>({ blank: true, dash: true });
  // the saved defaults of Settings > Preferences... (the Advanced Search tab of that window shows them)
  const [savedPrefs, setSavedPrefs] = useState<TermPrefs>({ match: 'whole', scope: 'all', ignoreBlank: true, ignoreDash: true });
  const [prefsOpen, setPrefsOpen] = useState<'terms' | 'settings' | null>(null); // the two Preferences windows
  const [howOpen, setHowOpen] = useState(false); // "How the search compares", the ? of the Advanced Search label line
  const [sort, setSort] = useState<{ column: string; desc: boolean } | null>(null); // the Data header order
  const sortRef = useRef<{ column: string; desc: boolean } | null>(null); // the same, read by loadTable
  // the table list width (logic.ts, one rule in the 4): fitted on opening a file, dragged at its right edge until the
  // next file, nothing saved; the panel adds the 16 px TABLES_SIDE
  const [navWidth, setNavWidth] = useState(TABLES_LIST_MIN);
  // only: the table searched with Current table ('' = all of them), told in the summary
  const [termsRes, setTermsRes] = useState<{ res: TermsResult; contains: boolean; only: string } | null>(null);
  const [termsTable, setTermsTable] = useState('');
  // the steps of the search: New search starts them over, In results adds one that looks only at the rows found
  const [termsSteps, setTermsSteps] = useState<TermStep[]>([]);
  const termsStepsRef = useRef(termsSteps); // the same, for openPath started by an older render
  termsStepsRef.current = termsSteps;
  const [inResults, setInResults] = useState(false);
  const [termsMarks, setTermsMarks] = useState<Marks>({}); // marked rows of the Advanced Search, apart from the Data tab's
  const [termsOnlyMarked, setTermsOnlyMarked] = useState(false); // "Only marked" of its grid
  // res and key: the search it came from and the grid identity (hidden columns and widths) while search and table stay
  const [termGrid, setTermGrid] = useState<(QueryResult & { table: string; res: unknown; key: object }) | null>(null);
  const [termsShare, setTermsShare] = useState([1, 1, 1]); // Advanced Search: the weights of search, found, not found (owner 13/12)
  const [termsWaiting, setTermsWaiting] = useState(''); // table of that grid whose rows passed 1 s: "Loading {table}"
  const termsReq = useRef(0);
  const termGridReq = useRef(0);
  const [exportAsk, setExportAsk] = useState<AskSome | null>(null); // the question of askSome (exporting.ts)
  const started = useRef(false);
  // the functions of the latest render, for listeners registered once (file drop, keyboard shortcuts)
  const latest = useRef<Record<string, (...args: any[]) => unknown>>({});
  // request numbers: an answer that is not the latest one (another table, query or file since) is dropped
  const tableReq = useRef(0);
  const sqlReq = useRef(0);
  const searchReq = useRef(0);
  const countReq = useRef(0);
  const loadedFind = useRef(''); // search of the last table request
  const [shownFind, setShownFind] = useState(''); // search of the rows shown in the Data tab
  const [shownTable, setShownTable] = useState(''); // table of the rows shown (the counts below belong to it)
  // the same table with the filters, order and Rows choice of its rows ('' and no Rows after clearDatabase): a load that
  // fails puts them back, as Zig, which changes nothing until the table arrives (review 16/12)
  const shownRef = useRef<{ table: string; filters: Filter[]; sort: { column: string; desc: boolean } | null; find: string; limit?: number }>({ table: '', filters: [], sort: null, find: '' });
  // the offset of the first row shown (Data tab pages, standard 13h), 0 = the first row: ◀ ▶ step from it, as Rust and Zig
  const [first, setFirst] = useState(0);
  const [waiting, setWaiting] = useState(''); // table whose load passed 1 s: "Loading {table}" and the bar (owner 07/12)
  const [querying, setQuerying] = useState(false);
  const [sqlError, setSqlError] = useState(''); // the SQL error shown beside Run (GO-D6)
  // the user cancelled the running job: its error is a warning (GO-A12); 'error': at the question about SQLite's integers
  const jobCancelled = useRef<boolean | 'error'>(false);
  const num = (n: number) => groupDigits(n, lang);
  const busy = job !== null;
  const viewName = (v: View) => t(`tab.${v}`); // "Schema" without the column count (standard item 15)
  return {
    ...{ lang, setLang, langRef, t, tn, tables, setTables, counts, setCounts, dbName, setDbName, pathText },
    ...{ setPathText, openedPath, setOpenedPath, searchRef, sqlRef, termsRef, source, setSource, converted },
    ...{ setConverted, filter, setFilter, tableFilter, setTableFilter, selectedTable, setSelectedTable, rows },
    ...{ setRows, rowCount, setRowCount, schema, setSchema, view, setView, limit, setLimit, limitRef, shownRows, setShownRows },
    ...{ defaultRows, setDefaultRows, status, setStatusText },
    ...{ error, setErrorText, job, setJob, progress, setProgress, theme, setThemeState, showNull, setShowNull },
    ...{ openMenu, setOpenMenu, about, setAbout, search, setSearch, tableSearch, setTableSearch, scope, setScope },
    ...{ defaultScope, setDefaultScope, defaultScopeRef, hits, setHits, backTo, setBackTo, searching, setSearching, sel, setSel, menu },
    ...{ setMenu, favorites, setFavorites, toggleFavorite, filters, setFilters, hidden, setHidden, widths },
    ...{ setWidths, colsOpen, setColsOpen, sql, setSql, result, setResult, resultSql, setResultSql, logLines },
    ...{ setLogLines, logOpen, setLogOpen, readMark, setReadMark, logHeight, setLogHeight, displayWarn },
    ...{ setDisplayWarn, question, setQuestion, quitting, marks, setMarks, markedRows, setMarkedRows, onlyMarked },
    ...{ setOnlyMarked, markReq, termsText, setTermsText, match, setMatch, defaultMatch, setDefaultMatch },
    ...{ termsScope, setTermsScope, ignore, setIgnore, savedPrefs, setSavedPrefs, prefsOpen, setPrefsOpen, howOpen, setHowOpen, sort },
    ...{ setSort, sortRef, navWidth, setNavWidth, termsRes, setTermsRes, termsTable, setTermsTable, termGrid },
    ...{ termsSteps, setTermsSteps, termsStepsRef, inResults, setInResults, termsMarks, setTermsMarks, termsOnlyMarked, setTermsOnlyMarked },
    ...{ setTermGrid, termsShare, setTermsShare, termsWaiting, setTermsWaiting, termsReq, termGridReq, exportAsk, setExportAsk, started, latest, tableReq, sqlReq, searchReq },
    ...{ countReq, loadedFind, shownFind, setShownFind, shownTable, setShownTable, shownRef, first, setFirst, querying },
    ...{ setQuerying, sqlError, setSqlError, jobCancelled, num, busy, viewName, openDir, setOpenDir, waiting, setWaiting },
  };
}
