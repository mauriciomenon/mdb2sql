// Types of the screen and of the Go bridge (window.go.main.App: what each call takes and returns)
import type { Lang } from './i18n';

export type Row = Record<string, unknown>;
export type Column = { name: string; type: string; null: string; decl?: string; key?: number }; // decl: the type shown; key: its position in the primary key (a DuckDB file: always 1), 0 = not in it (Go: ColumnSchema)
export type Theme = 'system' | 'light' | 'dark';
export type View = 'data' | 'schema' | 'sql' | 'terms';
export type Scope = 'table' | 'all'; // Data tab search and Terms tab: the open table or all tables
export type Match = 'whole' | 'contains'; // Terms tab: the whole cell equals the term, or the cell contains it
// Advanced Search preferences (standard 22): the lines that are not terms, and the whole set saved as the defaults
export type Ignore = { blank: boolean; dash: boolean };
export type TermPrefs = { match: Match; scope: Scope; ignoreBlank: boolean; ignoreDash: boolean };
export type TableHits = { table: string; rows: number };
export type MenuName = 'file' | 'edit' | 'exportBar' | 'view' | 'settings' | 'help' | 'termsOut' | 'sqlTpl';
export type QueryResult = { columns: string[]; rows: Row[]; more: boolean; decimal?: string[]; ms?: number }; // ms: the time of a SQL tab query
export type Progress = { done: number; total: number; label: string };
// one search of the steps of "In results" (Go: backend.TermStep): what Go needs, and as the screen keeps it: the text of
// the box, the lines it ignored and the table searched ('' = all; every step looks where the first one did)
export type StepTerms = { terms: string[]; contains: boolean };
export type TermStep = StepTerms & { text: string; ignore: Ignore; only: string };
// answer of a term search (Go: backend.TermsResult): the terms searched, in pasted order, and where each one is; before:
// the earlier steps it searched in (none: a new search)
export type TermsResult = {
  terms: string[];
  repeated: number;
  hits: { term: string; table: string; rows: number }[];
  tables: TableHits[];
  notFound: string[];
  before?: StepTerms[];
  marks?: Record<string, Row[]>; // ExportTerms: only these rows of each table
};
// marked rows (Data tab, Advanced Search): per table, the key of each marked row (rowKey) and the row as Go sent it
export type Marks = Record<string, Map<string, Row>>;
// what an export wrote (Go: backend.Written), "" the box cancelled: count are rows (one table or result) or tables; cut,
// the texts cut at the limit of an Excel cell
export type Written = { path: string; count: number; rows: boolean; cut: number };
// "all, or only the n ...?" before an export or a copy: the catalog keys of its title, text and two answers; false = all
export type AskSome = { title: string; text: string; all: string; some: string; count: number; resolve: (some: boolean | null) => void };
// the running job: a file being opened, an export or save (what = its name; leaving the app asks first; file = the file it
// writes, from Go; save = File > Save) or a term search; switched: the file opened is already the open one (no Cancel)
export type Job = { kind: 'load' | 'export' | 'terms'; text: string; what?: string; file?: string; save?: boolean; switched?: boolean };
// a question with its buttons in screen order (key: catalog key of the text; the first one, or the one with focus, has
// the focus: Enter); cls
// "end" starts the right group
// forLoad: the Esc question of a file opening (it goes away when the opening ends)
// save: asked in the middle of a save, in the box of "whole table or only the rows found", the progress window away
export type Question = { title: string; text: string; forLoad?: boolean; exit?: boolean; save?: boolean; buttons: { key: string; value: string; cls?: string; focus?: boolean }[] };
// a column with integers beyond SQLite's 64 bits (Go: backend.WideColumn): how many, the farthest one and the limit
export type WideColumn = { table: string; column: string; count: number; value: string; limit: string };
// One line of a menu: a separator, a command (run), a submenu (items) or a check/radio item (checked)
export type MenuItem =
  | { sep: true }
  | {
      label: string;
      kbd?: string;
      on?: boolean; // false = disabled
      run?: () => void;
      items?: MenuItem[];
      checked?: boolean;
      radio?: boolean;
      lang?: string;
      focus?: boolean; // gets the focus when the menu opens
    };
// Linux without X11 (display.go): three short lines, the install command and the README help link
export type DisplayWarning = { text: string; missing: string; distro: string; command: string; help: string };
// all the UI reads at startup, in one call (Go: Bootstrap in app.go): the saved settings, the Log lines of the startup
// (removed leftovers), the display warning and the file of the command line or MDB2SQL_DB_PATH
type Bootstrap = {
  theme: Theme;
  language: Lang;
  showNull: boolean;
  searchScope: Scope;
  rows?: string; // Preferences > General > Default rows: "50" ... "1000" or "fit"
  termPrefs: TermPrefs;
  log: string[] | null;
  display: DisplayWarning | null;
  startupPath: string;
};
export type AppInfo = {
  version: string;
  commit?: string; // full commit hash of the build; "" = not an official build ("dev")
  buildTime?: string; // "2026-12-15T14:33", beside the name in the About; "" outside the official build
  go: string;
  wails: string;
  webview?: string; // what draws the window: "WebView2 158.0.4370.33" (runtime API), "WebKitGTK"
  duckdb: string;
  sqlite?: string; // the SQLite inside DuckDB's sqlite extension, the one that reads the files
  mdbtools?: string; // "mdbtools 1.0.1" (embedded) or "mdbtools" (on PATH); "" = none
};
export type Filter = { column: string; value: unknown }; // column = exact value, applied in the database query

declare global {
  interface Window {
    go?: {
      main: {
        App: {
          LoadDatabase: (dbPath: string) => Promise<string[]>;
          SwitchDatabase?: () => Promise<void>;
  DropPending?: () => Promise<void>;
          GetTableData: (tableName: string, limit: number, filters: Filter[], search: string, offset: number, sortColumn: string, sortDesc: boolean) => Promise<Row[]>;
          GetRowCount: (tableName: string, filters: Filter[], search: string) => Promise<number>;
          GetTableSchema?: (tableName: string) => Promise<Column[]>;
          SelectDatabase?: () => Promise<string>;
          DatabaseName?: () => Promise<string>;
          DatabasePath?: () => Promise<string>;
          SourceKind?: () => Promise<string>;
          GetBootstrap?: () => Promise<Bootstrap>;
          GetAppInfo?: () => Promise<AppInfo>;
          RunQuery?: (query: string, limit: number) => Promise<QueryResult>;
          SaveDatabase?: (saveAs: boolean) => Promise<Written>;
          ExportTable?: (table: string, format: string, filters: Filter[], search: string, sortColumn: string, sortDesc: boolean) => Promise<Written>;
          ExportQuery?: (query: string, format: string) => Promise<Written>;
          ExportDatabase?: (format: string) => Promise<Written>;
          MarkedRows?: (table: string, marks: Row[]) => Promise<Row[]>;
          ExportMarked?: (table: string, format: string, marks: Row[]) => Promise<Written>;
          ExportSchema?: (table: string, format: string) => Promise<Written>;
          ExportAllCSV?: () => Promise<Written>;
          ExportSearch?: (search: string, tables: string[]) => Promise<Written>;
          SearchTerms?: (lines: string[], contains: boolean, table: string, ignoreBlank: boolean, ignoreDash: boolean) => Promise<TermsResult>;
          SearchSteps?: (before: StepTerms[], lines: string[], contains: boolean, table: string, ignoreBlank: boolean, ignoreDash: boolean) => Promise<TermsResult>;
          TermRows?: (table: string, terms: string[], contains: boolean, limit: number) => Promise<QueryResult>;
          StepRows?: (before: StepTerms[], table: string, terms: string[], contains: boolean, limit: number, marks: Row[]) => Promise<QueryResult>;
          ExportTerms?: (res: TermsResult, contains: boolean, format: string) => Promise<Written>;
          CancelJob?: () => Promise<void>;
          ReplaceAnswer?: (yes: boolean) => Promise<void>;
          WideAnswer?: (choice: string) => Promise<void>;
          SetTheme?: (theme: Theme) => Promise<void>;
          SetLanguage?: (lang: Lang) => Promise<void>;
          SetShowNull?: (show: boolean) => Promise<void>;
          OpenDir?: () => Promise<string>;
          SetDefaultDir?: (dir: string) => Promise<string>;
          ChooseFolder?: (start: string) => Promise<string>;
          SetSearchScope?: (scope: Scope) => Promise<void>;
          SetDefaultRows?: (rows: string) => Promise<void>;
          SetTermMatch?: (match: Match) => Promise<void>;
          SetTermPrefs?: (prefs: TermPrefs) => Promise<void>;
          SearchAllTables?: (search: string) => Promise<TableHits[]>;
          TableCounts?: () => Promise<number[]>;
          PendingConversion?: () => Promise<string>;
          CloseDatabase?: () => Promise<void>;
          Exit?: () => Promise<void>;
        };
      };
    };
    runtime?: {
      BrowserOpenURL?: (url: string) => void;
      ClipboardSetText?: (text: string) => Promise<boolean>;
      EventsOn?: (name: string, cb: (...data: any[]) => void) => () => void;
      OnFileDrop?: (cb: (x: number, y: number, paths: string[]) => void, useDropTarget: boolean) => void;
      OnFileDropOff?: () => void;
      Quit?: () => void;
    };
  }
}

export type LogLevel = 'info' | 'warn' | 'error';
// sql: an error of the SQL tab; cleared: a later query ran fine, so the status bar no longer shows it
// tip: the whole text when the status bar shows a shorter line (the tip of the bar, as Python)
export type LogEntry = { line: string; text: string; level: LogLevel; sql?: boolean; cleared?: boolean; tip?: string };
