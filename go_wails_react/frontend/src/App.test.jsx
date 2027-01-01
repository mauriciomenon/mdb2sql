import React from 'react';
// readFileSync (App.css, App.tsx) stays only for static checks (review 30/11): CSS values, which jsdom cannot lay out,
// and two lints of App.tsx over every branch, also the ones no test opens; what the screen does is proven by mounting
// the App (the copies: 'copies with CRLF...'; the texts: 'show no text outside the catalogs...')
import { readdirSync, readFileSync } from 'node:fs';
import { act, render, screen, fireEvent, waitFor, within } from '@testing-library/react';
import { vi, beforeEach } from 'vitest';
import App from './App.tsx';
import { columnCellWidth } from './dialogs';
import { aboutLines, clampLogHeight, clipText, dragFrom, favoritesFirst, filterLabel, FIT_DELAY_MS, gridText, LOG_MIN, logLine, nullableText, parseTerms, progressText, ROWID, SAME_BUTTONS, tablesDragWidth, TERM_EXAMPLES, termLines, groupDigits, rowKey, rowToTsv, samePath, sqlTemplates, statusLine, statusSummary, tsvField, withFilter, withTemplate } from './logic';
import { CATALOGS, LANGS, translate, translateN } from './i18n';

const tables = ['RANGER_SOACCU', 'RANGER_SOGEN'];
const rows = [{ ID: 1, NAME: 'Alpha' }, { ID: 2, NAME: 'Beta' }];

const bridge = {
  LoadDatabase: vi.fn(async () => tables), GetTableData: vi.fn(async () => rows),
  GetRowCount: vi.fn(async () => rows.length),
  GetTableSchema: vi.fn(async () => [
    { name: 'ID', type: 'INTEGER', null: 'NO' }, { name: 'NAME', type: 'TEXT', null: 'YES' },
  ]),
};

const en = (key, ...args) => translate('en', key, ...args);
// what an export answers (Go: backend.Written)
const wrote = (path, count = 1, rows = true, cut = 0) => ({ path, count, rows, cut });

// the style rules of the screen: App.css and the .css of each component (1.4.1 split), in one text
const readCss = () =>
  readdirSync('src')
    .filter((f) => f.endsWith('.css'))
    .sort()
    .map((f) => readFileSync(`src/${f}`, 'utf8'))
    .join('\n');
// the code of the screen: App.tsx and the modules split from it (1.4.1), tests and type declarations out
const readSources = () =>
  readdirSync('src')
    .filter((f) => /\.tsx?$/.test(f) && !/\.(test|d)\.tsx?$/.test(f))
    .sort()
    .map((f) => readFileSync(`src/${f}`, 'utf8'))
    .join('\n');

// a DuckDB parser error as the SQL tab receives it: several lines, the caret under the error
const ENGINE_ERROR = 'Parser Error: syntax error at or near "selec"\n\nLINE 1: selec 1\n        ^';

// opens a menubar menu and clicks one of its items
const menu = (name, item) => {
  fireEvent.click(screen.getByRole('button', { name })); fireEvent.click(screen.getByRole('menuitem', { name: item }));
};

// the item of an open menu with this label (after its check mark, before its submenu arrow or shortcut); the last
// one: a submenu item
const item = (text) => {
  const name = new RegExp(`^[✓●]?${text.replace(/[.*+?^${}()|[\]\\]/g, '\\$&')}( ▸| (Ctrl\\+|F5|Space|Espaço).*)?$`);
  return ['menuitem', 'menuitemradio', 'menuitemcheckbox'].flatMap((role) => screen.queryAllByRole(role, { name })).at(-1);
};

// opens a menubar menu or the Export... button, hovers each submenu of the path and clicks its last item
const pick = (button, ...path) => {
  fireEvent.click(screen.getByRole('button', { name: button }));
  for (const name of path.slice(0, -1)) fireEvent.mouseEnter(item(name));
  fireEvent.click(item(path.at(-1)));
};

// the visible texts of the buttons of a dialog (a sized button also holds, invisible, the texts that set its size)
const buttonTexts = (el) => within(el).getAllByRole('button').map((b) => (b.querySelector('.sized > span') ?? b).textContent);
// the hidden texts that size a button (owner 26/11: every button of a dialog as large as the longest text in the 3 languages)
const sizers = (b) => [...b.querySelectorAll('.sized > .ghost')].map((g) => g.textContent);
// the Close button of a dialog that also has the x of its title (named Close too, dialog standard 1.4.1, decision 11)
const closeButton = (el = document.body) => within(el).getAllByRole('button', { name: 'Close' }).find((b) => !b.classList.contains('dialog-x'));

// the items of a menu as shown: a separator is "--", a submenu its name with the arrow
const menuTree = (menuEl) =>
  [...menuEl.children].map((el) => (el.tagName === 'HR' ? '--' : el.classList.contains('menu-root') ? el.querySelector('button').textContent : el.textContent));

// opens a database as a path typed in the path bar and Enter (Open..., F5 and File > Reopen with nothing open are the
// file dialog since standard 14); the field found by its class, in any language
const openDefault = (path = 'C:\\data\\sample.duckdb') => {
  const field = document.querySelector('.pathbar input');
  fireEvent.change(field, { target: { value: path } }); fireEvent.keyDown(field, { key: 'Enter' });
};

// File > Open... (the native file dialog)
const OPEN_DIALOG = /^Open\.\.\./;
HTMLCanvasElement.prototype.getContext = () => null; // jsdom lacks canvas (real measure runs in Edge)

beforeEach(() => {
  bridge.LoadDatabase.mockClear();
  bridge.GetTableData.mockClear();
  bridge.GetRowCount.mockClear();
  bridge.GetTableSchema.mockClear();
  global.window = Object.assign(window, { go: { main: { App: bridge } } });
  delete window.runtime;
});

describe('App IPC flow', () => {
  it('loads database via IPC and renders rows', async () => {
    render(<App />);

    openDefault();

    await waitFor(() => expect(bridge.LoadDatabase).toHaveBeenCalled()); expect(await screen.findByText(/Loaded:/i)).toBeInTheDocument();

    // Should list tables and allow selection
    const tableItem = screen.getAllByText('RANGER_SOACCU')[0];
    expect(tableItem).toBeInTheDocument(); fireEvent.click(tableItem);

    await waitFor(() => expect(bridge.GetTableData).toHaveBeenCalledWith('RANGER_SOACCU', 100, [], '', 0, '', false)); expect(screen.getByText('Alpha')).toBeInTheDocument();
    expect(screen.getByText(/rows 1 to 2 of 2/)).toBeInTheDocument();
  });

  it('opens the file picked in the native dialog and shows its schema', async () => {
    const [SelectDatabase, ClipboardSetText] = [vi.fn(async () => 'C:\\data\\real.duckdb'), vi.fn(async () => true)];
    global.window = Object.assign(window, { go: { main: { App: { ...bridge, SelectDatabase } } }, runtime: { ClipboardSetText } });
    render(<App />);

    menu('File', OPEN_DIALOG);

    await waitFor(() => expect(bridge.LoadDatabase).toHaveBeenCalledWith('C:\\data\\real.duckdb')); expect(await screen.findByText(/Loaded: real\.duckdb \(2 tables\)/)).toBeInTheDocument();

    // standard item 15: the tab says "Schema" without the column count; the nullability values are translated
    fireEvent.click(await screen.findByRole('tab', { name: 'Schema' })); expect(screen.getByText('INTEGER')).toBeInTheDocument();
    const schemaTable = screen.getByRole('columnheader', { name: 'Nullable' }).closest('table');
    // 1.5.2: the row number column in front, without a title, in every grid
    expect([...schemaTable.querySelectorAll('th')].map((th) => th.textContent)).toEqual(['', 'Column', 'Type', 'Nullable']); expect([...schemaTable.querySelectorAll('td.n')].map((td) => td.textContent)).toEqual(['1', '2']);
    expect([...schemaTable.querySelectorAll('tbody tr')].map((tr) => tr.lastChild.textContent)).toEqual(['No', 'Yes']);
    expect(schemaTable.className).toBe('schema'); // 6 px more on each side than the data grid (App.css)
    // item 6: the Schema grid as the others (Python, Tauri): a cell is chosen, its row copied, and it has the cell menu
    screen.getByText('INTEGER').focus(); fireEvent.contextMenu(screen.getByText('INTEGER')); fireEvent.keyDown(window, { key: 'Escape' }); // Esc gives the focus back (the 4)
    expect([screen.queryByRole('menu', { name: 'Cell' }), document.activeElement]).toEqual([null, screen.getByText('INTEGER')]);
    fireEvent.focus(screen.getByText('INTEGER')); fireEvent.contextMenu(screen.getByText('INTEGER')); expect(menuTree(screen.getByRole('menu', { name: 'Cell' }))).toEqual(['Copy value Ctrl+C', 'Copy row', 'Copy row with header']);
    fireEvent.click(screen.getByRole('menuitem', { name: 'Copy row' })); await waitFor(() => expect(ClipboardSetText).toHaveBeenLastCalledWith('ID\tINTEGER\tNo'));
    const pt = (key, ...args) => translate('pt-BR', key, ...args);
    const es = (key, ...args) => translate('es', key, ...args);
    expect(['YES', 'NO'].map((v) => nullableText(v, pt))).toEqual(['Sim', 'Não']); expect(['YES', 'NO'].map((v) => nullableText(v, es))).toEqual(['Sí', 'No']);
    expect(pt('tab.schema')).toBe('Schema'); // owner: Schema in the 3 languages
    expect(translate('es', 'export.dbSchema')).toBe('Schema de la base de datos');
  });

  // standard items 1 and 14: the path bar (field, Open..., Export...): Enter opens the typed path, Open... and Enter on
  // an empty field the file dialog (no Browse... any more); a file dropped on the window opens
  it('opens the path typed in the top bar, the one picked by Open... and a dropped file', async () => {
    const SelectDatabase = vi.fn(async () => 'C:\\data\\picked.sqlite');
    let drop;
    const OnFileDrop = vi.fn((cb, useDropTarget) => {
      drop = cb;
      expect(useDropTarget).toBe(false); // the whole window takes the drop
    });
    global.window = Object.assign(window, { go: { main: { App: { ...bridge, SelectDatabase } } }, runtime: { OnFileDrop } });
    render(<App />);
    const field = screen.getByRole('textbox', { name: 'Database file (.accdb, .mdb, .sqlite, .duckdb)' });
    expect(screen.getByRole('button', { name: 'Export...' })).toBeDisabled(); // nothing open yet

    fireEvent.change(field, { target: { value: '  C:\\data\\typed.duckdb ' } }); fireEvent.keyDown(field, { key: 'Enter' }); await waitFor(() => expect(bridge.LoadDatabase).toHaveBeenLastCalledWith('C:\\data\\typed.duckdb'));
    await screen.findByText('Alpha');
    expect(field).toHaveValue('C:\\data\\typed.duckdb');

    expect(screen.queryByRole('button', { name: 'Browse...' })).toBeNull(); fireEvent.click(screen.getByRole('button', { name: 'Open...' })); await waitFor(() => expect(SelectDatabase).toHaveBeenCalledTimes(1));
    await waitFor(() => expect(bridge.LoadDatabase).toHaveBeenLastCalledWith('C:\\data\\picked.sqlite')); await waitFor(() => expect(field).toHaveValue('C:\\data\\picked.sqlite'));

    // a drop with a dialog open (or a job running) is ignored, as Tauri: it opened another file under it (external
    // review 01/12)
    fireEvent.click(screen.getByRole('button', { name: 'Columns' }));
    await screen.findByRole('dialog');
    await act(async () => drop(10, 10, ['C:\\data\\under.mdb']));
    fireEvent.keyDown(window, { key: 'Escape' });
    await act(async () => {
      drop(10, 10, ['C:\\data\\dropped.mdb']);
    });
    await waitFor(() => expect(bridge.LoadDatabase).toHaveBeenLastCalledWith('C:\\data\\dropped.mdb'));
    expect(bridge.LoadDatabase.mock.calls.flat()).not.toContain('C:\\data\\under.mdb');
    await waitFor(() => expect(field).toHaveValue('C:\\data\\dropped.mdb'));

    // Enter on an empty field opens the file dialog, never an empty path
    const calls = bridge.LoadDatabase.mock.calls.length;
    fireEvent.change(field, { target: { value: '  ' } });
    // File > Open the typed path needs a path in the field, as Python and Tauri (audit 1.5.1: it opened the dialog)
    fireEvent.click(screen.getByRole('button', { name: 'File' })); expect(screen.getByRole('menuitem', { name: 'Open the typed path' })).toBeDisabled(); fireEvent.keyDown(window, { key: 'Escape' });
    fireEvent.change(field, { target: { value: ' "" ' } }); // quotes alone: an empty field, as for Enter (1.5.2)
    fireEvent.click(screen.getByRole('button', { name: 'File' })); expect(screen.getByRole('menuitem', { name: 'Open the typed path' })).toBeDisabled(); fireEvent.keyDown(window, { key: 'Escape' });
    fireEvent.change(field, { target: { value: '  ' } }); fireEvent.keyDown(field, { key: 'Enter' }); await waitFor(() => expect(SelectDatabase).toHaveBeenCalledTimes(2));
    await waitFor(() => expect(bridge.LoadDatabase).toHaveBeenCalledTimes(calls + 1)); expect(bridge.LoadDatabase).toHaveBeenLastCalledWith('C:\\data\\picked.sqlite');

    fireEvent.click(screen.getByRole('button', { name: 'Export...' })); expect(within(screen.getByRole('menu', { name: 'Export' })).getByRole('menuitem', { name: /^Current table ▸/ })).toBeEnabled();

    // File > Open the typed path is the Open button
    fireEvent.click(screen.getByRole('button', { name: 'Export...' })); fireEvent.change(field, { target: { value: 'C:\\data\\menu.duckdb' } });
    pick('File', 'Open the typed path');
    await waitFor(() => expect(bridge.LoadDatabase).toHaveBeenLastCalledWith('C:\\data\\menu.duckdb'));
  });

  // standard 17 (defect found by the owner 26/11): the Advanced Search starts in All tables whatever the default scope
  // of the Data tab (here Current table): the owner's 8 terms pasted from Excel (CRLF) are found in RANGER_SOEQID and
  // RANGER_SOSTAT without touching anything; with Current table the summary says where it looked
  it('searches the pasted terms in all tables even when the Data tab defaults to Current table', async () => {
    const terms = [
      'GENERADOR CGS VIBRACION ANORMAL 1 CANAL 1', 'GENERADOR CGS VIBRACION ANORMAL 2 CANAL 1', 'TURBINA CGI VIBRACION ANORMAL 1 CANAL 1',
      'GENERADOR COJ EMP VIBRACION ANORMAL 1 CANAL 1', 'GENERADOR COJ EMP VIBRACION ANORMAL 2 CANAL 1', 'GENERADOR GGB ALIMENTACION CONTROL 24VCC',
      'GENERADOR GGB INTERRUPTORES CONTROL CIRCUITO 2', 'TURBINA CGI VIBRACION ANORMAL 2 CANAL 1',
    ];
    const all = {
      terms, repeated: 0, notFound: [],
      hits: terms.flatMap((term) => [{ term, table: 'RANGER_SOEQID', rows: 1 }, { term, table: 'RANGER_SOSTAT', rows: 1 }]),
      tables: [{ table: 'RANGER_SOEQID', rows: 8 }, { table: 'RANGER_SOSTAT', rows: 8 }],
    };
    const SearchTerms = vi.fn(async (_lines, _contains, table) => (table ? { terms, repeated: 0, hits: [], tables: [], notFound: terms } : all));
    const TermRows = vi.fn(async () => ({ columns: ['Term'], rows: [], more: false }));
    global.window = Object.assign(window, { go: { main: { App: { ...bridge, SearchTerms, TermRows, GetBootstrap: vi.fn(async () => ({ searchScope: 'table' })) } } } });
    render(<App />);
    openDefault();
    await screen.findByText('Alpha');
    await waitFor(() => expect(screen.getByRole('radio', { name: 'Current table' })).toHaveAttribute('aria-checked', 'true')); // the Data tab
    fireEvent.click(screen.getByRole('tab', { name: 'Advanced Search' })); fireEvent.change(screen.getByLabelText('Advanced Search'), { target: { value: terms.join('\r\n') + '\r\n' } });
    fireEvent.click(screen.getByRole('button', { name: 'Search' })); await waitFor(() => expect(SearchTerms).toHaveBeenCalledTimes(1));
    const [lines, contains, table] = SearchTerms.mock.calls[0];
    expect([lines.map((l) => l.trim()).filter(Boolean), contains, table]).toEqual([terms, false, '']); expect(await screen.findByText('Found (8 of 8 terms): 16 rows in 2 tables (Exact)')).toBeInTheDocument();

    // Current table: in Preferences... of the tab (standard 22)
    fireEvent.click(screen.getByRole('button', { name: 'Preferences...' }));
    const prefs = within(screen.getByRole('dialog', { name: 'Preferences for this search' }));
    fireEvent.click(prefs.getByRole('radio', { name: 'Current table' })); fireEvent.click(prefs.getByRole('button', { name: 'OK' })); fireEvent.click(screen.getByRole('button', { name: 'Search' }));
    await waitFor(() => expect(SearchTerms).toHaveBeenLastCalledWith(expect.any(Array), false, 'RANGER_SOACCU', true, true));
    expect(await screen.findByText('Found (0 of 8 terms): 0 rows in 0 tables (only in RANGER_SOACCU) (Exact)')).toBeInTheDocument(); expect(translate('pt-BR', 'terms.onlyIn', 'X')).toBe('(só em X)');
    expect(translate('es', 'terms.onlyIn', 'X')).toBe('(solo en X)');
  });

  // owner 15/12 ("basic programming"): a click on the table already open does nothing, in the 4 (Go reloaded it and
  // dropped its hidden columns and widths)
  it('a click on the open table does nothing', async () => {
    render(<App />);
    openDefault();
    await screen.findByText('Alpha');
    const header = (name) => screen.queryByRole('columnheader', { name });
    fireEvent.contextMenu(header('NAME')); fireEvent.click(screen.getByRole('menuitem', { name: 'Hide this column' }));
    const loads = bridge.GetTableData.mock.calls.length;
    fireEvent.click(screen.getByRole('button', { name: 'RANGER_SOACCU' }));
    await new Promise((resolve) => setTimeout(resolve, 0));
    expect([bridge.GetTableData.mock.calls.length - loads, header('NAME')]).toEqual([0, null]);
  });

  // review 15/12: a table that failed to load is tried again by a click, as Zig (the choice goes back to the open table)
  it('a click on a table that failed to load tries it again', async () => {
    let fail = true;
    const GetTableData = vi.fn(async (table) => {
      if (table === 'RANGER_SOGEN' && fail) throw new Error('locked');
      return rows;
    });
    global.window = Object.assign(window, { go: { main: { App: { ...bridge, GetTableData } } } });
    render(<App />);
    openDefault();
    await screen.findByText('Alpha');
    // review 16/12: the table on screen keeps the filter and the order that the click on the other one cleared, as Zig
    fireEvent.click(screen.getByRole('columnheader', { name: 'NAME' })); await waitFor(() => expect(GetTableData.mock.lastCall[5]).toBe('NAME'));
    fireEvent.contextMenu(screen.getByText('Beta')); fireEvent.click(screen.getByRole('menuitem', { name: 'Filter by this value' })); await screen.findByText("Filter: NAME = 'Beta'");
    fireEvent.click(screen.getByRole('button', { name: 'RANGER_SOGEN' }));
    await waitFor(() => expect(screen.getByRole('status').textContent).toMatch(/locked/));
    expect([screen.queryByText("Filter: NAME = 'Beta'") !== null, screen.getByRole('columnheader', { name: /NAME/ }).getAttribute('aria-sort')]).toEqual([true, 'ascending']);
    fail = false;
    fireEvent.click(screen.getByRole('button', { name: 'RANGER_SOGEN' }));
    await waitFor(() => expect(GetTableData.mock.calls.filter(([t]) => t === 'RANGER_SOGEN')).toHaveLength(2));
  });

  // PR 35: a failed reload of the table on screen goes back to what its rows have: the order and the search box, the 4
  it('a failed order or search of the table on screen goes back to its rows', async () => {
    const GetTableData = vi.fn(async (_table, _limit, _filters, find, _offset, sortCol) => {
      if (sortCol || find) throw new Error('locked');
      return rows;
    });
    global.window = Object.assign(window, { go: { main: { App: { ...bridge, GetTableData } } } });
    render(<App />);
    openDefault();
    await screen.findByText('Alpha');
    fireEvent.click(screen.getByRole('columnheader', { name: 'NAME' }));
    await waitFor(() => expect(screen.getByRole('status').textContent).toMatch(/locked/));
    expect(screen.getByRole('columnheader', { name: /NAME/ }).getAttribute('aria-sort')).not.toBe('ascending');
    fireEvent.click(screen.getByRole('radio', { name: 'Current table' }));
    fireEvent.change(screen.getByLabelText('Search the table'), { target: { value: 'zz' } });
    await waitFor(() => expect(GetTableData.mock.calls.some((call) => call[3] === 'zz')).toBe(true));
    await waitFor(() => expect(screen.getByLabelText('Search the table')).toHaveValue(''));
  });

  // review 16/12 (OC-2, the 4): another Rows whose reload fails goes back to the Rows of the rows on screen, so the next
  // page walks their size and skips no row
  it('a failed reload after another Rows brings Rows back to the rows on screen', async () => {
    const GetTableData = vi.fn(async (_t, limit, _f, _s, offset) => {
      if (limit === 500) throw new Error('locked');
      return Array.from({ length: Math.min(limit, 250 - offset) }, (_, i) => ({ ID: offset + i + 1, NAME: 'n' }));
    });
    global.window = Object.assign(window, { go: { main: { App: { ...bridge, GetTableData, GetRowCount: vi.fn(async () => 250) } } } });
    render(<App />);
    openDefault();
    await screen.findByText('RANGER_SOACCU: rows 1 to 100 of 250');
    fireEvent.click(screen.getByRole('button', { name: 'Next page' }));
    await screen.findByText('RANGER_SOACCU: rows 101 to 200 of 250');
    fireEvent.change(screen.getByRole('combobox'), { target: { value: '500' } });
    await waitFor(() => expect(screen.getByRole('status').textContent).toMatch(/locked/));
    expect(screen.getByRole('combobox')).toHaveValue('100');
    fireEvent.click(screen.getByRole('button', { name: 'Next page' }));
    await screen.findByText('RANGER_SOACCU: rows 201 to 250 of 250');
  });

  // review 16/12 (Opus, MiniMax): F5 when the open table now fails to load leaves nothing selected, so a click tries it
  // again, as Python, Rust and Zig (the failed load selected the table of the render before the file opened)
  it('F5 when the open table fails: a click on it tries it again', async () => {
    let fail = false;
    const GetTableData = vi.fn(async () => {
      if (fail) throw new Error('locked');
      return rows;
    });
    const DatabasePath = vi.fn(async () => 'C:\\data\\db.duckdb');
    global.window = Object.assign(window, { go: { main: { App: { ...bridge, GetTableData, DatabasePath } } } });
    render(<App />);
    openDefault();
    await screen.findByText('Alpha');
    fail = true;
    fireEvent.keyDown(window, { key: 'F5' });
    await waitFor(() => expect(screen.getByRole('status').textContent).toMatch(/locked/));
    const loads = GetTableData.mock.calls.length;
    fail = false;
    fireEvent.click(screen.getByRole('button', { name: 'RANGER_SOACCU' }));
    await waitFor(() => expect(GetTableData.mock.calls.length).toBe(loads + 1));
  });

  // audit 15/12 (CHANGELOG 1.5.3: each grid keeps its hidden columns until it shows another table or result): another
  // Rows reloaded the Advanced Search grid with every column
  it('another Rows keeps the hidden columns of the Advanced Search grid', async () => {
    const res = { terms: ['a'], repeated: 0, notFound: [], hits: [{ term: 'a', table: 'RANGER_SOSTAT', rows: 1 }], tables: [{ table: 'RANGER_SOSTAT', rows: 1 }] };
    const TermRows = vi.fn(async () => ({ columns: ['ID', 'NAME'], rows: [{ ID: 1, NAME: 'a' }], more: false }));
    global.window = Object.assign(window, { go: { main: { App: { ...bridge, SearchTerms: vi.fn(async () => res), TermRows } } } });
    render(<App />);
    openDefault();
    await screen.findByText('Alpha');
    fireEvent.click(screen.getByRole('tab', { name: 'Advanced Search' }));
    fireEvent.change(screen.getByLabelText('Advanced Search'), { target: { value: 'a' } });
    fireEvent.click(screen.getByRole('button', { name: 'Search' }));
    const header = (name) => screen.queryByRole('columnheader', { name });
    await waitFor(() => expect(header('NAME')).toBeInTheDocument());
    fireEvent.contextMenu(header('NAME')); fireEvent.click(screen.getByRole('menuitem', { name: 'Hide this column' }));
    // and the width dragged by hand (jsdom has no layout: the header starts at 0 px)
    fireEvent.mouseDown(header('ID').querySelector('.col-resize'), { clientX: 100 }); fireEvent.mouseMove(window, { clientX: 160, buttons: 1 }); fireEvent.mouseUp(window);
    expect(header('ID').style.width).toBe('60px');
    pick('View', 'Rows', '500');
    await waitFor(() => expect(TermRows.mock.lastCall[3]).toBe(500));
    await waitFor(() => expect(screen.queryByText(/^Loading/)).not.toBeInTheDocument());
    expect([header('ID')?.textContent, header('NAME'), header('ID')?.style.width]).toEqual([expect.stringContaining('ID'), null, '60px']);
  });

  // review 15/12 (A35): table A, B and A again before B arrives: the Advanced Search grid of A starts over, as Zig
  it('the Advanced Search table, another one and the first again before it arrives: the first starts over', async () => {
    const tables2 = [{ table: 'RANGER_SOSTAT', rows: 1 }, { table: 'RANGER_SOGEN', rows: 1 }];
    const res = { terms: ['a'], repeated: 0, notFound: [], hits: tables2.map((h) => ({ term: 'a', ...h })), tables: tables2 };
    const TermRows = vi.fn((table) => (table === 'RANGER_SOGEN' ? new Promise(() => {}) : Promise.resolve({ columns: ['ID', 'NAME'], rows: [{ ID: 1, NAME: 'a' }], more: false })));
    global.window = Object.assign(window, { go: { main: { App: { ...bridge, SearchTerms: vi.fn(async () => res), TermRows } } } });
    render(<App />);
    openDefault();
    await screen.findByText('Alpha');
    fireEvent.click(screen.getByRole('tab', { name: 'Advanced Search' }));
    fireEvent.change(screen.getByLabelText('Advanced Search'), { target: { value: 'a' } });
    fireEvent.click(screen.getByRole('button', { name: 'Search' }));
    const header = (name) => screen.queryByRole('columnheader', { name });
    await waitFor(() => expect(header('NAME')).toBeInTheDocument());
    fireEvent.contextMenu(header('NAME')); fireEvent.click(screen.getByRole('menuitem', { name: 'Hide this column' }));
    const hit = (name) => within(document.querySelector('.hits')).getByRole('button', { name });
    fireEvent.click(hit(/^RANGER_SOGEN/));
    fireEvent.click(hit(/^RANGER_SOSTAT/));
    await waitFor(() => expect(TermRows).toHaveBeenCalledTimes(3));
    await waitFor(() => expect(header('NAME')).toBeInTheDocument());
  });

  // review 16/12: an Advanced Search table that fails to load: the list goes back to the table on screen (not loaded
  // again, its grid kept) and a click on the failed one tries it again, as the Data tab and Zig
  it('Advanced Search: a table that fails to load goes back to the one on screen and a click tries it again', async () => {
    const tables2 = [{ table: 'RANGER_SOSTAT', rows: 1 }, { table: 'RANGER_SOGEN', rows: 1 }];
    const res = { terms: ['a'], repeated: 0, notFound: [], hits: tables2.map((h) => ({ term: 'a', ...h })), tables: tables2 };
    let fail = true;
    const TermRows = vi.fn(async (table) => {
      if (table === 'RANGER_SOGEN' && fail) throw new Error('locked');
      return { columns: ['ID', 'NAME'], rows: [{ ID: 1, NAME: 'a' }], more: false };
    });
    global.window = Object.assign(window, { go: { main: { App: { ...bridge, SearchTerms: vi.fn(async () => res), TermRows } } } });
    render(<App />);
    openDefault();
    await screen.findByText('Alpha');
    fireEvent.click(screen.getByRole('tab', { name: 'Advanced Search' }));
    fireEvent.change(screen.getByLabelText('Advanced Search'), { target: { value: 'a' } });
    fireEvent.click(screen.getByRole('button', { name: 'Search' }));
    const header = (name) => screen.queryByRole('columnheader', { name });
    await waitFor(() => expect(header('NAME')).toBeInTheDocument());
    fireEvent.contextMenu(header('NAME')); fireEvent.click(screen.getByRole('menuitem', { name: 'Hide this column' }));
    const hit = (name) => within(document.querySelector('.hits')).getByRole('button', { name });
    const calls = (table) => TermRows.mock.calls.filter(([t]) => t === table).length;
    fireEvent.click(hit(/^RANGER_SOGEN/));
    await waitFor(() => expect(screen.getByRole('status').textContent).toMatch(/locked/));
    await new Promise((resolve) => setTimeout(resolve, 0));
    expect([hit(/^RANGER_SOSTAT/).getAttribute('aria-current'), hit(/^RANGER_SOGEN/).getAttribute('aria-current'), calls('RANGER_SOSTAT'), header('NAME')]).toEqual(['true', null, 1, null]);
    pick('View', 'Rows', '500'); // the table put back keeps its grid: another Rows keeps its hidden column
    await waitFor(() => expect(TermRows.mock.lastCall[3]).toBe(500));
    await waitFor(() => expect(screen.queryByText(/^Loading/)).not.toBeInTheDocument());
    expect([TermRows.mock.lastCall[0], header('NAME')]).toEqual(['RANGER_SOSTAT', null]);
    fail = false;
    fireEvent.click(hit(/^RANGER_SOGEN/));
    await waitFor(() => expect(calls('RANGER_SOGEN')).toBe(2));
  });

  // standard items 20 and 28: the shortcuts of the menus
  // audit 1.5.1: F5 (the same file again) keeps the open table and its Data search, as Python (it went back to the first
  // table with nothing searched); another file starts clean
  it('F5 keeps the open table and its search, as Python', async () => {
    const DatabasePath = vi.fn(async () => 'C:\\data\\db.duckdb');
    global.window = Object.assign(window, { go: { main: { App: { ...bridge, DatabasePath } } } });
    render(<App />);
    openDefault();
    await screen.findByText('Alpha');
    fireEvent.click(screen.getByText(/^RANGER_SOGEN/)); await waitFor(() => expect(bridge.GetTableData.mock.lastCall[0]).toBe('RANGER_SOGEN')); fireEvent.click(screen.getByRole('radio', { name: 'Current table' }));
    fireEvent.change(screen.getByLabelText('Search the table'), { target: { value: 'alp' } }); await waitFor(() => expect(bridge.GetTableData.mock.lastCall[3]).toBe('alp')); fireEvent.keyDown(window, { key: 'F5' });
    await waitFor(() => expect(bridge.LoadDatabase).toHaveBeenCalledTimes(2)); await waitFor(() => expect(bridge.GetTableData.mock.lastCall.slice(0, 4)).toEqual(['RANGER_SOGEN', 100, [], 'alp']));
    expect(screen.getByLabelText('Search the table')).toHaveValue('alp');
    expect(screen.getByRole('radio', { name: 'Current table' })).toHaveAttribute('aria-checked', 'true'); // not the saved default
  });

  it('has the shortcuts Ctrl+O, Ctrl+S, Ctrl+Shift+S, Ctrl+W, Ctrl+F, F5 and Ctrl+Q; no Ctrl+T, Ctrl+L or Ctrl+1/2/3/4', async () => {
    const SelectDatabase = vi.fn(async () => '');
    const DatabasePath = vi.fn(async () => 'C:\\data\\db.duckdb');
    const SaveDatabase = vi.fn(async () => '');
    const CloseDatabase = vi.fn(async () => {});
    const Quit = vi.fn();
    global.window = Object.assign(window, { go: { main: { App: { ...bridge, SelectDatabase, DatabasePath, SaveDatabase, CloseDatabase } } }, runtime: { Quit } });
    render(<App />);
    const key = (init) => fireEvent.keyDown(window, init);

    expect(key({ key: 'F5' })).toBe(false); // never the webview's page reload
    await waitFor(() => expect(SelectDatabase).toHaveBeenCalledTimes(1)); // nothing open: the file dialog (standard 14)
    pick('File', 'Reopen'); // the same from the menu
    await waitFor(() => expect(SelectDatabase).toHaveBeenCalledTimes(2));
    expect(bridge.LoadDatabase).not.toHaveBeenCalled(); // the dialog was cancelled: no default database
    openDefault();
    await screen.findByText('Alpha');
    key({ key: 'F5' });
    await waitFor(() => expect(bridge.LoadDatabase).toHaveBeenLastCalledWith('C:\\data\\db.duckdb')); // the open file again
    await screen.findByText('Alpha');

    key({ key: 'o', ctrlKey: true });
    await waitFor(() => expect(SelectDatabase).toHaveBeenCalled());
    key({ key: 'f', ctrlKey: true });
    expect(screen.getByLabelText('Search the table')).toHaveFocus();
    // owner 10/12: no Ctrl+1/2/3/4, Ctrl+T, Ctrl+L or Ctrl+Enter out of the SQL box (the menus keep the actions)
    for (const k of ['2', '3', '4', 't', 'l', 'Enter']) expect(key({ key: k, ctrlKey: true })).toBe(true);
    expect(screen.getByLabelText('Search the table')).toHaveFocus(); expect([screen.getByRole('tab', { name: 'Data' }).getAttribute('aria-selected'), document.querySelector('section.log')]).toEqual(['true', null]);
    fireEvent.click(screen.getByRole('tab', { name: 'Advanced Search' }));
    key({ key: 'f', ctrlKey: true }); // the Terms tab has no search field: back to Data, on its search
    await waitFor(() => expect(screen.getByLabelText('Search the table')).toHaveFocus());

    const idle = () => waitFor(() => expect(screen.queryByRole('dialog')).not.toBeInTheDocument());
    key({ key: 's', ctrlKey: true });
    await waitFor(() => expect(SaveDatabase).toHaveBeenLastCalledWith(false));
    await idle();
    key({ key: 'S', ctrlKey: true, shiftKey: true });
    await waitFor(() => expect(SaveDatabase).toHaveBeenLastCalledWith(true));
    await idle();
    key({ key: 'w', ctrlKey: true });
    await waitFor(() => expect(CloseDatabase).toHaveBeenCalled());
    // nothing open: as Python, only "No database loaded" in the middle of the content area (no tabs)
    await waitFor(() => expect(document.querySelector('.content > .empty.center')?.textContent).toBe(en('status.none'))); expect(screen.queryByRole('tablist')).toBeNull();
    key({ key: 's', ctrlKey: true }); // nothing open: Save is disabled, its key too
    expect(SaveDatabase).toHaveBeenCalledTimes(2);
    key({ key: 'q', ctrlKey: true });
    await waitFor(() => expect(Quit).toHaveBeenCalled());
  });

  // standard item 6: the table list shows each table's row count, as Zig; the counts of a closed file never show
  it('shows the row count of each table in the table list', async () => {
    let late;
    const TableCounts = vi
      .fn()
      .mockImplementationOnce(async () => [2, 3])
      .mockImplementationOnce(() => new Promise((resolve) => (late = resolve)));
    const CloseDatabase = vi.fn(async () => {});
    global.window = Object.assign(window, { go: { main: { App: { ...bridge, TableCounts, CloseDatabase } } } });
    render(<App />);
    openDefault();
    await screen.findByText('Alpha');
    const list = screen.getByRole('navigation', { name: 'Tables' });
    await waitFor(() => expect(within(list).getByRole('button', { name: 'RANGER_SOGEN' }).textContent).toBe('RANGER_SOGEN3'));
    expect(within(list).getByRole('button', { name: 'RANGER_SOACCU' }).querySelector('.count').textContent).toBe('2');
    expect([list.querySelector('.table-head').textContent, list.querySelector('ul').getAttribute('aria-describedby')]).toEqual(['TableRows', 'table-head']); // the titles describe the list

    openDefault(); // the second count answers after the file was closed: dropped
    await waitFor(() => expect(TableCounts).toHaveBeenCalledTimes(2));
    menu('File', /^Close/);
    await waitFor(() => expect(CloseDatabase).toHaveBeenCalled());
    await act(async () => late([7, 8]));
    expect(list.querySelector('.count')).toBeNull();
  });

  it('shows no row count for a table that could not be counted (-1), the others keep theirs (review 1.4.1)', async () => {
    const TableCounts = vi.fn(async () => [-1, 3]);
    global.window = Object.assign(window, { go: { main: { App: { ...bridge, TableCounts } } } });
    render(<App />);
    openDefault();
    await screen.findByText('Alpha');
    const list = screen.getByRole('navigation', { name: 'Tables' });
    await waitFor(() => expect(within(list).getByRole('button', { name: 'RANGER_SOGEN' }).querySelector('.count').textContent).toBe('3'));
    expect(within(list).getByRole('button', { name: 'RANGER_SOACCU' }).querySelector('.count')).toBeNull();
  });

  // 141d (2.1): opening shows the table list and the first table without waiting for the row counts (slow here);
  // another file opened while they count drops them (Go stops that count: TestSearchStopsWhenFileChanges) and shows
  // its own
  it('shows the table list and the first table before the row counts, and another file drops the old counts', async () => {
    const answers = [];
    const TableCounts = vi.fn(() => new Promise((resolve) => answers.push(resolve)));
    const LoadDatabase = vi.fn(async (path) => (path.endsWith('other.sqlite') ? ['OTHER_A', 'OTHER_B'] : tables));
    global.window = Object.assign(window, { go: { main: { App: { ...bridge, LoadDatabase, TableCounts } } } });
    render(<App />);
    openDefault();
    expect(await screen.findByText('Alpha')).toBeInTheDocument(); // the first table's rows
    const list = screen.getByRole('navigation', { name: 'Tables' });
    expect(within(list).getByRole('button', { name: 'RANGER_SOGEN' })).toBeInTheDocument(); expect(screen.getByText('Loaded: sample.duckdb (2 tables)')).toBeInTheDocument();
    expect(TableCounts).toHaveBeenCalledTimes(1); // asked, still counting
    expect(list.querySelector('.count')).toBeNull();

    const field = document.querySelector('.pathbar input');
    fireEvent.change(field, { target: { value: 'C:\\data\\other.sqlite' } }); fireEvent.keyDown(field, { key: 'Enter' }); expect(await within(list).findByRole('button', { name: 'OTHER_B' })).toBeInTheDocument();
    await waitFor(() => expect(TableCounts).toHaveBeenCalledTimes(2));
    await act(async () => answers[0]([7, 8])); // the first file's counts, late: dropped
    expect(list.querySelector('.count')).toBeNull();
    await act(async () => answers[1]([4, 5]));
    expect(within(list).getByRole('button', { name: 'OTHER_A' }).querySelector('.count').textContent).toBe('4'); expect(within(list).getByRole('button', { name: 'OTHER_B' }).querySelector('.count').textContent).toBe('5');
  });

  // standard item 24: Data tab from top to bottom - one line (search, Current table | All tables, Rows, Columns), the
  // filters line only with value filters, the grid, one line under it; nothing else (the copy notice goes to the status bar)
  it('lays out the Data tab as the standard: one bar, filters only when set, the grid and one line under it', async () => {
    const GetRowCount = vi.fn(async (_t, filters, search) => (filters.length || search ? 1 : 2));
    const ClipboardSetText = vi.fn(async () => true);
    global.window = Object.assign(window, { go: { main: { App: { ...bridge, GetRowCount } } }, runtime: { ClipboardSetText } });
    render(<App />);
    openDefault();
    await screen.findByText('Alpha');
    const content = document.querySelector('.content');
    const parts = () => [...content.children].map((el) => el.className);
    // review 30/11: the Data header sorts the whole table in the engine: ascending, descending, then the table order
    const nameHeader = screen.getByRole('columnheader', { name: 'NAME' });
    fireEvent.click(nameHeader); await waitFor(() => expect(bridge.GetTableData).toHaveBeenLastCalledWith('RANGER_SOACCU', 100, [], '', 0, 'NAME', false));
    expect([screen.getByRole('columnheader', { name: /NAME/ }).getAttribute('aria-sort'), nameHeader.tabIndex]).toEqual(['ascending', 0]);
    fireEvent.keyDown(screen.getByRole('columnheader', { name: /NAME/ }), { key: 'Enter' }); // the keyboard sorts too
    await waitFor(() => expect(bridge.GetTableData).toHaveBeenLastCalledWith('RANGER_SOACCU', 100, [], '', 0, 'NAME', true)); fireEvent.keyDown(screen.getByRole('columnheader', { name: /NAME/ }), { key: ' ' });
    await waitFor(() => expect(bridge.GetTableData).toHaveBeenLastCalledWith('RANGER_SOACCU', 100, [], '', 0, '', false));
    expect(screen.getByRole('columnheader', { name: 'NAME' })).not.toHaveAttribute('aria-sort');
    // review 30/11: Rows and Columns only in the Data tab (as Python and Zig)
    expect(screen.getByRole('button', { name: 'Columns' })).toBeInTheDocument(); fireEvent.click(screen.getByRole('tab', { name: 'Schema' })); expect(screen.queryByRole('button', { name: 'Columns' })).toBeNull();
    expect(screen.queryByRole('combobox', { name: /Rows/ })).toBeNull(); fireEvent.click(screen.getByRole('tab', { name: 'Data' }));
    // the sidebar edge drags its width until another file opens (1.5.3, owner 14/12: nothing saved, as the other 3)
    // 1.5.2: the list starts 262 px wide as the Tauri version: 250 for the names and the rows plus the 12 px lane of
    // the thin scroll bar, which cut the Rows column (278 with its 16 px to the window edge; it was 260)
    expect(document.querySelector('.app').style.gridTemplateColumns).toBe('278px minmax(0, 1fr)'); fireEvent.mouseDown(document.querySelector('.nav-resize'), { clientX: 278 }); fireEvent.mouseMove(window, { clientX: 320, buttons: 1 });
    fireEvent.mouseUp(window); expect(window.go.main.App.SetNavWidth).toBeUndefined(); expect(document.querySelector('.app').style.gridTemplateColumns).toBe('320px minmax(0, 1fr)');
    expect([tablesDragWidth(100, 944), tablesDragWidth(600, 944), tablesDragWidth(300, 400)]).toEqual([160, 472, 262]); // never under 262 px (14/12, the 4)
    // review 30/11: the tabs in their own line above the bar, as the other three
    expect(parts()).toEqual(['view-tabs', 'content-bar', 'table-container', 'info']);
    const bar = content.querySelector('.content-bar');
    const search = within(bar).getByLabelText('Search the table');
    // 1.5.2 (owner, photo 05/12): the bar has no table name before the box, as the other three (the name is in the line
    // under the grid); owner 16/12 (request 101): the box says where the search looks
    const all = within(bar).getByRole('radio', { name: 'All tables' }).getAttribute('aria-checked') === 'true';
    expect(search).toHaveAttribute('placeholder', all ? 'Search all tables' : expect.stringMatching(/^Search the current table \S+$/)); expect(within(bar).queryByRole('heading')).toBeNull(); expect(bar.firstElementChild).toBe(search.parentElement); // the box and its way back to the list (owner 16/12)
    expect(within(bar).getByRole('radiogroup', { name: 'Search in' })).toBeInTheDocument(); expect(within(bar).getByRole('combobox')).toBeInTheDocument();
    expect(within(bar).getByRole('button', { name: 'Columns' })).toBeInTheDocument(); expect(content.querySelector('.info').textContent).toBe('RANGER_SOACCU: rows 1 to 2 of 2◀▶');

    fireEvent.contextMenu(screen.getByText('Beta')); fireEvent.click(screen.getByRole('menuitem', { name: 'Filter by this value' }));
    await screen.findByText("Filter: NAME = 'Beta'");
    expect(parts()).toEqual(['view-tabs', 'content-bar', 'filters', 'table-container', 'info']); await waitFor(() => expect(content.querySelector('.info').textContent).toBe('RANGER_SOACCU: row 1 of 1 found◀▶'));

    fireEvent.contextMenu(screen.getByText('Beta')); fireEvent.click(screen.getByRole('menuitem', { name: /Copy value/ })); await waitFor(() => expect(screen.getByRole('status').textContent).toBe('Copied value'));
    expect(content.querySelector('.info').textContent).toBe('RANGER_SOACCU: row 1 of 1 found◀▶');
  });

  it('does nothing when the dialog is cancelled', async () => {
    const SelectDatabase = vi.fn(async () => '');
    global.window = Object.assign(window, { go: { main: { App: { ...bridge, SelectDatabase } } } });
    render(<App />);

    menu('File', OPEN_DIALOG);

    await waitFor(() => expect(SelectDatabase).toHaveBeenCalled());
    expect(bridge.LoadDatabase).not.toHaveBeenCalled();
    expect(screen.getAllByText('No database loaded')).toHaveLength(2); // the status bar and the content area
  });

  // an open database with no tables is not the empty screen: the tabs, "No table open" on Data/Schema, SQL available
  it('shows the tabs for an open database with no tables', async () => {
    global.window = Object.assign(window, { go: { main: { App: { ...bridge, LoadDatabase: vi.fn(async () => []) } } } });
    render(<App />);
    openDefault();
    expect(await screen.findByText('Loaded: sample.duckdb (0 tables)')).toBeInTheDocument(); expect(screen.getByRole('tablist')).toBeInTheDocument(); expect(screen.getByText('No table open')).toBeInTheDocument();
    expect(screen.queryByText('This table has no rows.')).toBeNull(); expect(screen.queryByText(': showing 0 of 0 rows')).toBeNull(); fireEvent.click(screen.getByRole('tab', { name: 'Schema' }));
    expect(screen.getByText('No table open')).toBeInTheDocument(); fireEvent.click(screen.getByRole('tab', { name: 'SQL' })); expect(screen.queryByText('No table open')).toBeNull();
    expect(screen.getByRole('textbox', { name: 'SQL' })).toBeInTheDocument();
    // 1.5.0: as Tauri and Python, Export... and View > Data... follow the open database, not the table count
    expect(screen.getByRole('button', { name: 'Export...' })).toBeEnabled();
    pick('View', 'Data');
    expect(screen.getByRole('tab', { name: 'Data' })).toHaveAttribute('aria-selected', 'true');
    // 14/12: a file without tables starts the list at 262 px too (it kept the dragged width), as Rust
    fireEvent.mouseDown(document.querySelector('.nav-resize'), { clientX: 278 }); fireEvent.mouseMove(window, { clientX: 320, buttons: 1 }); fireEvent.mouseUp(window);
    openDefault('C:\\data\\other.duckdb'); expect(await screen.findByText('Loaded: other.duckdb (0 tables)')).toBeInTheDocument();
    expect(document.querySelector('.app').style.gridTemplateColumns).toBe('278px minmax(0, 1fr)');
  });

  it('shows the real file name when the default database is loaded', async () => {
    const DatabaseName = vi.fn(async () => 'DB4.duckdb');
    global.window = Object.assign(window, { go: { main: { App: { ...bridge, DatabaseName } } } });
    render(<App />);

    openDefault();

    expect(await screen.findByText(/Loaded: DB4\.duckdb \(2 tables\)/)).toBeInTheDocument(); expect(bridge.LoadDatabase).toHaveBeenCalledWith('C:\\data\\sample.duckdb');
  });

  // coordinator 01/12, as Python (dialogs.py AboutDialog): the app icon, 72 x 72, at the left of the text, aligned to the
  // top, 16 px to the text; the text, the links and Close as before
  it('shows the app icon at the left of the About text, as Python', async () => {
    const GetAppInfo = vi.fn(async () => ({ version: '1.5.0', go: '1', wails: '2', duckdb: '3' }));
    global.window = Object.assign(window, { go: { main: { App: { ...bridge, GetAppInfo } } } });
    render(<App />);
    fireEvent.click(screen.getByRole('button', { name: 'Help' })); fireEvent.click(screen.getByRole('menuitem', { name: 'About mdb2sql' }));
    const dialog = await screen.findByRole('dialog', { name: 'About mdb2sql' });
    const icon = dialog.querySelector('img');
    expect(icon).not.toBeNull();
    expect(icon.getAttribute('src')).toMatch(/appicon\.png$/); // the icon of the exe (build\appicon.png)
    expect([icon.getAttribute('width'), icon.getAttribute('height')]).toEqual(['72', '72']);
    expect(icon.getAttribute('alt')).toBe(''); // decorative: the dialog is named by its title
    // the icon first, then the lines and the links in one column beside it; Close under both; the title in the strip of
    // the window above them, with its x (owner 16/12, request 108)
    const top = icon.parentElement;
    expect(top.children[0]).toBe(icon); expect(top.previousElementSibling.querySelector('h2')).toHaveTextContent('About mdb2sql'); expect(top.children[1].querySelectorAll('p')).toHaveLength(8);
    expect(top.nextElementSibling).toBe(closeButton(dialog));
    const css = readCss().replace(/\r\n/g, '\n').replace(/\/\*[\s\S]*?\*\//g, '');
    const rule = (sel) => css.match(new RegExp(`(?:^|\\n)${sel.replace(/[.*]/g, '\\$&')} \\{([^}]*)\\}`))?.[1] ?? '';
    expect(rule('.about-top')).toMatch(/align-items: flex-start;/); expect(rule('.about-top')).toMatch(/gap: 16px;/);
  });

  // standard 18b (owner 26/11): the About of the 4 versions, only these lines in this order (technical text), then the
  // GitHub / GitLab links, opened in the default browser
  it('shows Help > About with the lines of the 4 versions and the two links opened in the browser', async () => {
    const commit = '0123456789abcdef0123456789abcdef01234567';
    const GetAppInfo = vi.fn(async () => ({
      version: '1.3.0', commit, buildTime: '2026-11-26T14:33', go: '1.26.11', wails: 'v2.13.0', webview: 'WebView2 158.0.4370.33', duckdb: 'v2.0.0', sqlite: '3.38.1', mdbtools: 'mdbtools 1.0.1',
    }));
    const BrowserOpenURL = vi.fn();
    global.window = Object.assign(window, { go: { main: { App: { ...bridge, GetAppInfo } } }, runtime: { BrowserOpenURL } });
    render(<App />);

    fireEvent.click(screen.getByRole('button', { name: 'Help' })); fireEvent.click(screen.getByRole('menuitem', { name: 'About mdb2sql' }));

    const dialog = await screen.findByRole('dialog', { name: 'About mdb2sql' });
    expect([...dialog.querySelectorAll('p')].map((p) => p.textContent)).toEqual([
      'MDB2SQL (Go) - 2026-11-26T14:33', `Version 1.3.0 - commit ${commit}`, // owner 16/12: no date after the commit (it is beside the name)
      'Go 1.26.11, Wails 2.13.0, WebView2 158.0.4370.33', 'Tools: SQLite 3.38.1, DuckDB 2.0.0, mdbtools 1.0.1',
      'ODBC driver support, if installed.', 'Author: Mauricio Menon', 'License: GPLv2', 'GitHub / GitLab',
    ]);

    // the links open in the default browser, never inside the app's own webview
    for (const [name, url] of [['GitHub', 'https://github.com/mauriciomenon/mdb2sql'], ['GitLab', 'https://gitlab.com/mauricio.menon/mdb2sql']]) {
      const link = screen.getByRole('link', { name });
      expect(link).toHaveAttribute('href', url);
      expect(fireEvent.click(link)).toBe(false); // default navigation prevented
      expect(BrowserOpenURL).toHaveBeenLastCalledWith(url);
    }
    expect(BrowserOpenURL).toHaveBeenCalledTimes(2);

    fireEvent.click(closeButton());
    expect(screen.queryByRole('dialog')).not.toBeInTheDocument();
    // outside a build: "dev"; no SQLite extension: DuckDB only
    const pt = (key, ...args) => translate('pt-BR', key, ...args);
    expect(aboutLines({ version: '1.3.0', go: '1', wails: 'v2', duckdb: 'v3', webview: 'WebKitGTK' }, pt)).toEqual([
      'MDB2SQL (Go)', 'Versão 1.3.0 - dev', 'Go 1, Wails 2, WebKitGTK', 'Ferramentas: DuckDB 3', 'Suporte ao driver ODBC, caso instalado.',
      'Autor: Mauricio Menon', 'Licença: GPLv2',
    ]);
    expect(translate('es', 'about.tools', 'x') + ' ' + translate('es', 'about.odbc')).toBe('Herramientas: x Soporte del controlador ODBC, si está instalado.'); expect(pt('about.title')).toBe('Sobre o mdb2sql');
    // the version line with the 40-digit commit fits (640 px); a narrow window breaks it between words, not in the date
    const css = readCss().replace(/\r\n/g, '\n').replace(/\/\*[\s\S]*?\*\//g, '');
    const rule = (sel) => css.match(new RegExp(`(?:^|\\n)${sel.replace(/[.*]/g, '\\$&')} \\{([^}]*)\\}`))?.[1] ?? '';
    expect(rule('.about')).toMatch(/max-width: 640px;/); expect(rule('.about p')).toMatch(/overflow-wrap: break-word;/);
  });

  it('hides several columns at once from Columns and from the header menu', async () => {
    render(<App />);
    openDefault();
    await screen.findByText('Alpha');
    const header = (name) => screen.queryByRole('columnheader', { name });

    expect(screen.getByRole('button', { name: 'Columns' }).title).toBe('Search and export use every column'); fireEvent.click(screen.getByRole('button', { name: 'Columns' }));
    const dialog = screen.getByRole('dialog', { name: 'Columns of RANGER_SOACCU' });
    fireEvent.click(screen.getByRole('checkbox', { name: 'NAME' }));
    expect(header('NAME')).not.toBeInTheDocument();
    expect(screen.queryByText('Alpha')).not.toBeInTheDocument();
    expect(screen.getByText('1 hidden column')).toBeInTheDocument();
    // one column always stays: Hide all keeps the first; unchecking the last visible one checks it again (GO-A10)
    fireEvent.click(screen.getByRole('button', { name: 'Hide all' })); expect(screen.getByText('1 hidden column')).toBeInTheDocument(); expect(header('ID')).toBeInTheDocument();
    fireEvent.click(screen.getByRole('checkbox', { name: 'ID' })); expect(screen.getByRole('checkbox', { name: 'ID' })).toBeChecked(); expect(screen.getByText('1 hidden column')).toBeInTheDocument();
    fireEvent.click(screen.getByRole('button', { name: 'Show all' })); expect(screen.getByRole('checkbox', { name: 'NAME' })).toBeChecked(); fireEvent.click(screen.getByRole('checkbox', { name: 'ID' }));
    fireEvent.click(closeButton());
    expect(dialog).not.toBeInTheDocument();
    expect(header('ID')).not.toBeInTheDocument();
    expect(header('NAME')).toBeInTheDocument();

    // header menu: the columns with a check mark (a click toggles one); the last visible one cannot be hidden there
    fireEvent.contextMenu(header('NAME')); expect(screen.getByRole('menuitem', { name: 'Hide this column' })).toBeDisabled(); expect(screen.getByRole('menuitemcheckbox', { name: /NAME/ })).toBeDisabled();
    expect(screen.getByRole('menuitemcheckbox', { name: /ID/ })).toHaveAttribute('aria-checked', 'false'); fireEvent.click(screen.getByRole('menuitemcheckbox', { name: /ID/ })); expect(header('ID')).toBeInTheDocument();
    expect(screen.queryByRole('menu')).not.toBeInTheDocument();
    fireEvent.contextMenu(header('ID')); fireEvent.click(screen.getByRole('menuitemcheckbox', { name: /NAME/ })); expect(screen.getByText('1 hidden column')).toBeInTheDocument(); fireEvent.contextMenu(header('ID'));
    fireEvent.click(screen.getByRole('menuitem', { name: 'Show all columns' }));
    expect(screen.queryByText(/hidden columns?$/)).not.toBeInTheDocument();
    expect(screen.getByText('Alpha')).toBeInTheDocument();

    // another table starts with every column visible
    fireEvent.contextMenu(header('NAME')); fireEvent.click(screen.getByRole('menuitem', { name: 'Hide this column' })); fireEvent.click(screen.getByRole('button', { name: 'RANGER_SOGEN' }));
    expect(header('NAME')).not.toBeInTheDocument(); // the old grid keeps its hidden columns until the new table arrives
    await waitFor(() => expect(bridge.GetTableData).toHaveBeenLastCalledWith('RANGER_SOGEN', 100, [], '', 0, '', false)); await waitFor(() => expect(header('NAME')).toBeInTheDocument());
  });

  it('resizes a Data column by its header edge; Size column to fit and Size all columns to fit undo it', async () => {
    render(<App />);
    openDefault();
    await screen.findByText('Alpha');
    const header = (name) => screen.getByRole('columnheader', { name });
    const drag = (name, dx) => {
      fireEvent.mouseDown(header(name).querySelector('.col-resize'), { clientX: 100 }); fireEvent.mouseMove(window, { clientX: 100 + dx, buttons: 1 }); fireEvent.mouseUp(window);
    };
    drag('NAME', 40); // jsdom has no layout: the header starts at 0 px
    expect(header('NAME').style.maxWidth).toBe('40px');
    expect(screen.getByText('Beta').style.maxWidth).toBe('40px'); // its cells too
    drag('ID', 10);
    expect(header('ID').style.width).toBe('24px'); // never narrower than 24 px

    fireEvent.contextMenu(header('NAME'));
    const items = [...screen.getByRole('menu', { name: 'Column' }).querySelectorAll('button')].map((b) => b.textContent);
    // standard item 13: the order of Rust, "Show all columns" before the column list (disabled: none hidden)
    expect(items).toEqual(['Size column to fit', 'Size all columns to fit', 'Hide this column', 'Columns', 'Show all columns', '✓ID', '✓NAME']); expect(screen.getByRole('menuitem', { name: 'Show all columns' })).toBeDisabled();
    const menuBox = screen.getByRole('menu', { name: 'Column' });
    expect([...menuBox.children].map((el) => el.tagName)).toEqual(['BUTTON', 'BUTTON', 'HR', 'BUTTON', 'BUTTON', 'BUTTON', 'HR', 'BUTTON', 'BUTTON']); fireEvent.click(screen.getByRole('menuitem', { name: 'Size column to fit' }));
    expect(header('NAME').style.width).toBe(''); expect(header('ID').style.width).toBe('24px'); fireEvent.contextMenu(header('NAME')); fireEvent.click(screen.getByRole('menuitem', { name: 'Size all columns to fit' }));
    expect(header('ID').style.width).toBe('');

    // the widths belong to the open table: another table starts fitted
    drag('ID', 60);
    fireEvent.click(screen.getByRole('button', { name: 'RANGER_SOGEN' })); await waitFor(() => expect(header('ID').style.width).toBe(''));

    // 1.5.3: every grid, as Python, Rust and Zig (it was only Data): the Schema widths are its own and the next table
    // starts fitted
    fireEvent.click(screen.getByRole('tab', { name: 'Schema' }));
    drag('Type', 50);
    expect(header('Type').style.maxWidth).toBe('50px');
    fireEvent.click(screen.getByRole('tab', { name: 'SQL' })); // no result yet: the grid leaves the page
    fireEvent.click(screen.getByRole('tab', { name: 'Schema' }));
    expect(header('Type').style.maxWidth).toBe('50px'); // its own width came back with it
    // owner 14/12: the whole header menu in every grid; Size column to fit undoes the drag there too; the status bar
    // counts the hidden columns of the grid on screen
    fireEvent.contextMenu(header('Type'));
    expect([...screen.getByRole('menu', { name: 'Column' }).querySelectorAll('button')].map((b) => b.textContent)).toEqual(['Size column to fit', 'Size all columns to fit', 'Hide this column', 'Columns', 'Show all columns', '✓Column', '✓Type', '✓Nullable']);
    fireEvent.click(screen.getByRole('menuitem', { name: 'Size column to fit' })); expect(header('Type').style.width).toBe('');
    fireEvent.contextMenu(header('Type')); fireEvent.click(screen.getByRole('menuitem', { name: 'Hide this column' }));
    expect([screen.queryByRole('columnheader', { name: 'Type' }), document.querySelector('.statusbar').textContent]).toEqual([null, expect.stringMatching(/1 hidden column/)]);
    fireEvent.click(screen.getByRole('tab', { name: 'Data' }));
    expect(document.querySelector('.statusbar').textContent).not.toMatch(/hidden column/); // Data has none
    expect(header('ID').style.width).toBe('');
    fireEvent.click(screen.getByRole('button', { name: 'RANGER_SOACCU' }));
    await waitFor(() => expect(bridge.GetTableData).toHaveBeenLastCalledWith('RANGER_SOACCU', 100, [], '', 0, '', false));
    fireEvent.click(screen.getByRole('tab', { name: 'Schema' }));
    await waitFor(() => expect(header('Type').style.width).toBe(''));
    // review 15/12: back to the table where Type was hidden, its Schema shows every column again (as the other 3)
    fireEvent.click(screen.getByRole('tab', { name: 'Data' })); fireEvent.click(screen.getByRole('button', { name: 'RANGER_SOGEN' }));
    await waitFor(() => expect(bridge.GetTableData).toHaveBeenLastCalledWith('RANGER_SOGEN', 100, [], '', 0, '', false));
    fireEvent.click(screen.getByRole('tab', { name: 'Schema' })); expect(await screen.findByRole('columnheader', { name: 'Type' })).toBeInTheDocument();
    // 15/12: F5 (the same file) keeps the Schema hidden columns and widths, as the Data ones (the 4)
    drag('Column', 50); fireEvent.contextMenu(header('Type')); fireEvent.click(screen.getByRole('menuitem', { name: 'Hide this column' }));
    const pages = bridge.GetTableData.mock.calls.length; fireEvent.keyDown(window, { key: 'F5' });
    await waitFor(() => expect([bridge.LoadDatabase.mock.calls.length, bridge.GetTableData.mock.calls.length]).toEqual([2, pages + 1]));
    await waitFor(() => expect([screen.queryByRole('columnheader', { name: 'Type' }), header('Column').style.maxWidth]).toEqual([null, '50px']));
    // review 15/12: another language starts the Schema over, also back in the first one (as Python and Zig)
    pick('Settings', 'Language', 'Português (Brasil)'); pick('Configurações', 'Idioma', 'English');
    await waitFor(() => expect([!!screen.queryByRole('columnheader', { name: 'Type' }), header('Column').style.maxWidth]).toEqual([true, '']));
  });

  it('Show all / Hide all act only on the columns the dialog search lists', async () => {
    render(<App />);
    openDefault();
    await screen.findByText('Alpha');
    // the focus starts on Close, the default, as Python, Rust and Zig (final review 16/12; it was the filter field)
    fireEvent.click(screen.getByRole('button', { name: 'Columns' })); expect(closeButton()).toHaveFocus(); fireEvent.change(screen.getByLabelText('Filter columns'), { target: { value: 'na' } });
    expect(screen.queryByRole('checkbox', { name: 'ID' })).not.toBeInTheDocument();
    fireEvent.click(screen.getByRole('button', { name: 'Hide all' })); // only the listed ones
    expect(screen.getByText('1 of 2 visible')).toBeInTheDocument();
    expect(screen.queryByRole('columnheader', { name: 'NAME' })).not.toBeInTheDocument();
    expect(screen.getByRole('columnheader', { name: 'ID' })).toBeInTheDocument(); fireEvent.change(screen.getByLabelText('Filter columns'), { target: { value: 'id' } });
    fireEvent.click(screen.getByRole('button', { name: 'Hide all' })); // ID is the last visible one: it stays
    expect(screen.getByText('1 of 2 visible')).toBeInTheDocument(); expect(screen.getByRole('columnheader', { name: 'ID' })).toBeInTheDocument();
    fireEvent.click(screen.getByRole('button', { name: 'Show all' })); // ID is visible already; NAME stays hidden
    expect(screen.getByText('1 of 2 visible')).toBeInTheDocument(); expect(document.querySelector('.col-list').style.getPropertyValue('--col-w')).toBe('160px');

    expect(columnCellWidth(['ID', 'NAME'])).toBe(160); // short names: the 160 px floor (owner 17/12; about 4 per row at 1280x800)
    expect(columnCellWidth(['X'.repeat(30)])).toBe(30 * 8 + 44); expect(columnCellWidth([])).toBe(160);
  });

  it('searches the whole table in the database (Data tab), after a pause in typing', async () => {
    const GetRowCount = vi.fn(async (_t, _f, search) => (search ? 1 : 2));
    // Settings > Default search scope chosen Current table (the default is All tables since standard 18a)
    global.window = Object.assign(window, { go: { main: { App: { ...bridge, GetRowCount, GetBootstrap: vi.fn(async () => ({ searchScope: 'table' })) } } } });
    render(<App />);
    openDefault();
    await screen.findByText('Alpha');
    fireEvent.change(screen.getByLabelText('Search the table'), { target: { value: 'tension de campo' } });
    await waitFor(() => expect(bridge.GetTableData).toHaveBeenLastCalledWith('RANGER_SOACCU', 100, [], 'tension de campo', 0, '', false), { timeout: 2000 });
    expect(GetRowCount).toHaveBeenCalledWith('RANGER_SOACCU', [], 'tension de campo'); expect(await screen.findByText(/row 1 of 1 found$/)).toBeInTheDocument();
    // the search stays when another table is chosen
    fireEvent.click(screen.getByRole('button', { name: 'RANGER_SOGEN' })); await waitFor(() => expect(bridge.GetTableData).toHaveBeenLastCalledWith('RANGER_SOGEN', 100, [], 'tension de campo', 0, '', false));
    // Enter searches at once, without the pause
    fireEvent.change(screen.getByLabelText('Search the table'), { target: { value: 'u9a' } });
    expect(bridge.GetTableData).not.toHaveBeenLastCalledWith('RANGER_SOGEN', 100, [], 'u9a', 0);
    fireEvent.keyDown(screen.getByLabelText('Search the table'), { key: 'Enter' }); expect(bridge.GetTableData).toHaveBeenLastCalledWith('RANGER_SOGEN', 100, [], 'u9a', 0, '', false);
  });

  it('searches all tables from the Data tab and opens a table of the list with the same search', async () => {
    let answer;
    const SearchAllTables = vi.fn(() => new Promise((resolve) => (answer = resolve)));
    let goProgress;
    const EventsOn = vi.fn((name, cb) => {
      if (name === 'progress') goProgress = cb;
      return () => {};
    });
    global.window = Object.assign(window, { go: { main: { App: { ...bridge, SearchAllTables } } }, runtime: { EventsOn } });
    render(<App />);
    openDefault();
    await screen.findByText('Alpha');
    const scope = screen.getByRole('radiogroup', { name: 'Search in' });
    expect(within(scope).getAllByRole('radio').map((r) => r.textContent)).toEqual(['Current table', 'All tables']);
    // standard 18a: All tables by default, with nothing chosen in Settings
    expect(within(scope).getByRole('radio', { name: 'All tables' })).toHaveAttribute('aria-checked', 'true');
    expect(screen.queryByRole('checkbox', { name: /tables/ })).not.toBeInTheDocument();

    fireEvent.click(within(scope).getByRole('radio', { name: 'All tables' }));
    expect(SearchAllTables).not.toHaveBeenCalled(); // nothing to search yet: the table stays
    expect(screen.getByText('Alpha')).toBeInTheDocument(); fireEvent.change(screen.getByLabelText('Search the table'), { target: { value: 'tensao' } });
    fireEvent.keyDown(screen.getByLabelText('Search the table'), { key: 'Enter' }); await waitFor(() => expect(SearchAllTables).toHaveBeenCalledWith('tensao'));
    // while Go counts, the line under the grid shows the table being counted
    act(() => goProgress({ done: 1, total: 2, label: 'RANGER_SOACCU' }));
    expect(screen.getByText('Searching RANGER_SOACCU - 1 of 2')).toBeInTheDocument();
    await act(async () => answer([{ table: 'RANGER_SOGEN', rows: 3 }]));
    // standard item 10: a list of "table (n)" (Python and Rust), no 2-column table
    const hit = await screen.findByRole('button', { name: 'RANGER_SOGEN (3)' });
    expect(hit.closest('ul').className).toBe('hits');
    expect(screen.queryByRole('columnheader')).not.toBeInTheDocument();
    expect(screen.getByText('1 table with rows matching "tensao"')).toBeInTheDocument(), expect([...document.querySelectorAll('.pager button')].map((b) => b.disabled)).toEqual([true, true]); // owner 09/12: in place, disabled
    expect(bridge.GetTableData).not.toHaveBeenCalledWith('RANGER_SOACCU', 100, [], 'tensao', 0); // the grid is not queried

    fireEvent.click(hit); await waitFor(() => expect(bridge.GetTableData).toHaveBeenLastCalledWith('RANGER_SOGEN', 100, [], 'tensao', 0, '', false));
    expect(within(scope).getByRole('radio', { name: 'Current table' })).toHaveAttribute('aria-checked', 'true'); expect(await screen.findByText('Alpha')).toBeInTheDocument();
    const info = document.querySelector('footer.info'); // owner 10/12: the whole-row rule is gone, the footer never gets a margin
    expect(info.style.marginBottom).toBe(''), expect(readSources()).not.toMatch(/marginBottom|ResizeObserver/); // no remainder code left

    SearchAllTables.mockImplementationOnce(async () => []);
    fireEvent.click(within(scope).getByRole('radio', { name: 'All tables' })); expect(await screen.findByText('No table matches.')).toBeInTheDocument();
    expect(info.style.marginBottom).toBe(''); // the hit list leaves the footer without a margin too
  });

  it('keeps the default search scope in Settings and applies it', async () => {
    const SetSearchScope = vi.fn(async () => {});
    global.window = Object.assign(window, { go: { main: { App: { ...bridge, SetSearchScope, GetBootstrap: vi.fn(async () => ({ searchScope: 'all' })) } } } });
    render(<App />);
    openDefault();
    await screen.findByText('Alpha');
    expect(screen.getByRole('radio', { name: 'All tables' })).toHaveAttribute('aria-checked', 'true'); fireEvent.click(screen.getByRole('button', { name: 'Settings' })); fireEvent.mouseEnter(item('Default search scope'));
    expect(screen.getByRole('menuitemradio', { name: /All tables/ })).toHaveAttribute('aria-checked', 'true'); fireEvent.click(screen.getByRole('menuitemradio', { name: /Current table/ }));
    expect(SetSearchScope).toHaveBeenCalledWith('table'); expect(screen.getByRole('radio', { name: 'Current table' })).toHaveAttribute('aria-checked', 'true');
    // the selector beside the search does not change the saved default
    fireEvent.click(screen.getByRole('radio', { name: 'All tables' })); expect(SetSearchScope).toHaveBeenCalledTimes(1);
  });

  // owner 15/12 (1.5.4): Rows 50 and Fit to window (the rows that fit whole in the grid area, following its height);
  // the default comes from Preferences > General (Go saves it; 100 when nothing is saved)
  it('Fit to window loads the rows that fit and follows the grid height; the default rows come from Preferences', async () => {
    let height = 28 + 27 * 7;
    const spy = vi.spyOn(HTMLElement.prototype, 'clientHeight', 'get').mockImplementation(function () { return this.dataset?.rowsArea === 'table' ? height : 0; });
    try { // a failed assert still restores the spy for the next tests (PR 35)
    const SetDefaultRows = vi.fn(async () => {});
    global.window = Object.assign(window, { go: { main: { App: { ...bridge, SetDefaultRows, GetBootstrap: vi.fn(async () => ({ rows: '50' })) } } } });
    render(<App />);
    openDefault();
    await waitFor(() => expect(bridge.GetTableData.mock.lastCall[1]).toBe(50));
    pick('View', 'Rows', 'Fit to window');
    await waitFor(() => expect(bridge.GetTableData.mock.lastCall[1]).toBe(7));
    height = 28 + 27 * 12;
    fireEvent(window, new Event('resize'));
    await waitFor(() => expect(bridge.GetTableData.mock.lastCall[1]).toBe(12));
    pick('Settings', 'Preferences...'); // owner 16/12: Rows there is the list of the Data tab (it was 5 options)
    fireEvent.change(within(screen.getByRole('dialog', { name: 'Preferences' })).getByRole('combobox', { name: /Default rows/ }), { target: { value: '500' } }); fireEvent.click(screen.getByRole('button', { name: 'OK' }));
    await waitFor(() => expect([SetDefaultRows.mock.lastCall?.[0], bridge.GetTableData.mock.lastCall[1]]).toEqual(['500', 500]));
    } finally { spy.mockRestore(); }
  });

  // review of the fixes (16/12): a resize while another table loads is measured when that table arrives (the check
  // skips the table on screen while another one loads)
  it('Fit to window measures a table that arrives after a resize during its load', async () => {
    let height = 28 + 27 * 7, release;
    const spy = vi.spyOn(HTMLElement.prototype, 'clientHeight', 'get').mockImplementation(function () { return this.dataset?.rowsArea === 'table' ? height : 0; });
    try {
    const GetTableData = vi.fn((table) => (table === 'RANGER_SOGEN' && !release ? new Promise((r) => (release = () => r(rows))) : Promise.resolve(rows)));
    global.window = Object.assign(window, { go: { main: { App: { ...bridge, GetTableData } } } });
    render(<App />);
    openDefault();
    await screen.findByText('Alpha');
    pick('View', 'Rows', 'Fit to window');
    await waitFor(() => expect(GetTableData.mock.lastCall[1]).toBe(7));
    fireEvent.click(within(screen.getByRole('navigation', { name: 'Tables' })).getByRole('button', { name: 'RANGER_SOGEN' }));
    await waitFor(() => expect(release).toBeTypeOf('function'));
    height = 28 + 27 * 12;
    fireEvent(window, new Event('resize'));
    await new Promise((r) => setTimeout(r, FIT_DELAY_MS + 100)); // the fit check ran (and skipped the table on screen) before B arrives
    await act(async () => release());
    await waitFor(() => expect(GetTableData.mock.lastCall.slice(0, 2)).toEqual(['RANGER_SOGEN', 12]));
    } finally { spy.mockRestore(); }
  });

  // PR 35 A (the 4, as Rust and Zig): right after a resize in Fit to window, before its 150 ms check, ▶ starts right after
  // the last row on screen and ◀ ends right before the first one, in the rows that fit now, never before row 1 (they
  // stepped a page of the rows that fit now from row 1: rows skipped or shown again)
  it('Fit to window: the pages right after a resize skip no row, both ways', async () => {
    let height = 28 + 27 * 12;
    const fits = (n) => (height = 28 + 27 * n);
    const spy = vi.spyOn(HTMLElement.prototype, 'clientHeight', 'get').mockImplementation(function () { return this.dataset?.rowsArea === 'table' ? height : 0; });
    try {
      const GetTableData = vi.fn(async (_t, limit, _f, _s, offset) => Array.from({ length: Math.min(limit, 100 - offset) }, (_, i) => ({ ID: offset + i + 1, NAME: 'n' })));
      global.window = Object.assign(window, { go: { main: { App: { ...bridge, GetTableData, GetRowCount: vi.fn(async () => 100) } } } });
      render(<App />);
      openDefault();
      await screen.findByText('RANGER_SOACCU: rows 1 to 100 of 100');
      pick('View', 'Rows', 'Fit to window');
      await screen.findByText('RANGER_SOACCU: rows 1 to 12 of 100');
      const turn = async (name, rows, shown) => {
        if (rows) (fits(rows), fireEvent(window, new Event('resize'))); // the grid gets another height: the click comes before the check
        fireEvent.click(screen.getByRole('button', { name }));
        await screen.findByText(`RANGER_SOACCU: rows ${shown} of 100`);
      };
      await turn('Next page', 0, '13 to 24');
      await turn('Next page', 0, '25 to 36');
      await turn('Previous page', 5, '20 to 24'); // the grid shrank: the 5 rows before row 25
      await turn('Next page', 7, '25 to 31'); // it grew: right after row 24
      await turn('Previous page', 30, '1 to 30'); // never before row 1
      await new Promise((r) => setTimeout(r, FIT_DELAY_MS + 50)); // the checks after the resizes find the rows asked
      expect([GetTableData.mock.calls.slice(-5).map((c) => [c[4], c[1]]), screen.getByText(/^RANGER_SOACCU: rows/).textContent]).toEqual([[[12, 12], [24, 12], [19, 5], [24, 7], [0, 30]], 'RANGER_SOACCU: rows 1 to 30 of 100']);
    } finally { spy.mockRestore(); }
  });

  // PR 35 B: the Loading of the Advanced Search grid shows after 1 s also when a check of Fit to window that keeps the same
  // rows runs during the load (the cleanup of the check cleared the timer of the load)
  it('Fit to window: a check with the same rows keeps the Loading of the Advanced Search grid', async () => {
    const spy = vi.spyOn(HTMLElement.prototype, 'clientHeight', 'get').mockImplementation(function () { return this.dataset?.rowsArea === 'terms' ? 28 + 27 * 7 : 0; });
    const found = [{ table: 'RANGER_SOGEN', rows: 1 }, { table: 'RANGER_SOSTAT', rows: 1 }];
    const res = { terms: ['a'], repeated: 0, notFound: [], hits: found.map((h) => ({ term: 'a', ...h })), tables: found };
    let release;
    const TermRows = vi.fn((table) => (table === 'RANGER_SOSTAT' ? new Promise((r) => (release = r)) : Promise.resolve({ columns: ['ID'], rows: [{ ID: 1 }], more: false })));
    global.window = Object.assign(window, { go: { main: { App: { ...bridge, SearchTerms: vi.fn(async () => res), TermRows } } } });
    try {
      render(<App />);
      openDefault();
      await screen.findByText('Alpha');
      pick('View', 'Rows', 'Fit to window');
      fireEvent.click(screen.getByRole('tab', { name: 'Advanced Search' }));
      fireEvent.change(screen.getByLabelText('Advanced Search'), { target: { value: 'a' } });
      fireEvent.click(screen.getByRole('button', { name: 'Search' }));
      await waitFor(() => expect(TermRows).toHaveBeenLastCalledWith('RANGER_SOGEN', ['a'], false, 7));
      vi.useFakeTimers();
      fireEvent.click(screen.getByRole('button', { name: 'RANGER_SOSTAT (1)' }));
      await act(() => vi.advanceTimersByTimeAsync(500));
      fireEvent(window, new Event('resize')); // the same height: the check keeps the 7 rows
      await act(() => vi.advanceTimersByTimeAsync(FIT_DELAY_MS + 50)); // the check runs (and renders) at 0.7 s
      await act(() => vi.advanceTimersByTimeAsync(500));
      expect([TermRows.mock.calls.length, screen.queryByText('Loading RANGER_SOSTAT')?.tagName]).toEqual([2, 'FOOTER']);
      vi.useRealTimers();
      await act(async () => release({ columns: ['ID'], rows: [{ ID: 2 }], more: false }));
    } finally {
      vi.useRealTimers();
      spy.mockRestore();
    }
  });

  // PR 35 C (the 4): a line with only an accent mark folds to nothing, as the blank line: with blank lines kept both are
  // terms (the blank one finds the empty cells), neither a repeat of the other (Go: TestTermsAccentMarkLineAndBlankLine)
  it('keeps a line with only an accent mark and a blank line as two terms', () => {
    expect(parseTerms('\u0301\n\nb', { blank: false, dash: true })).toEqual({ terms: ['\u0301', '', 'b'], repeated: 0 });
  });

  // audit 2026-11-24: an older "All tables" answer never shows; a failed search shows its error and ends "Searching"
  it('drops the answer of an older All tables search and ends Searching when the search fails', async () => {
    const answers = [];
    const SearchAllTables = vi.fn(() => new Promise((resolve, reject) => answers.push({ resolve, reject })));
    global.window = Object.assign(window, { go: { main: { App: { ...bridge, SearchAllTables, GetBootstrap: vi.fn(async () => ({ searchScope: 'all' })) } } } });
    render(<App />);
    openDefault();
    await screen.findByText('Alpha');
    const box = screen.getByLabelText('Search the table');
    const searchFor = (text) => {
      fireEvent.change(box, { target: { value: text } }); fireEvent.keyDown(box, { key: 'Enter' });
    };
    searchFor('ana');
    await waitFor(() => expect(SearchAllTables).toHaveBeenLastCalledWith('ana'));
    searchFor('bob'); // a new term before the answer
    await waitFor(() => expect(SearchAllTables).toHaveBeenLastCalledWith('bob'));
    await act(async () => answers[0].resolve([{ table: 'RANGER_SOGEN', rows: 9 }]));
    expect(screen.queryByRole('button', { name: 'RANGER_SOGEN (9)' })).not.toBeInTheDocument();
    expect(screen.getByText('Searching')).toBeInTheDocument();
    searchFor(''); // the term erased: the grid comes back and the answer of "bob" is dropped too
    await act(async () => answers[1].resolve([{ table: 'RANGER_SOGEN', rows: 5 }]));
    expect(screen.queryByRole('button', { name: 'RANGER_SOGEN (5)' })).not.toBeInTheDocument();
    expect(await screen.findByText('Alpha')).toBeInTheDocument();

    searchFor('zed');
    await waitFor(() => expect(SearchAllTables).toHaveBeenLastCalledWith('zed')); expect(screen.getByText('Searching')).toBeInTheDocument();
    await act(async () => answers[2].reject(new Error('Could not count the rows: boom')));
    expect(screen.queryByText('Searching')).not.toBeInTheDocument();
    expect(screen.getByText('Error: Could not count the rows: boom')).toBeInTheDocument(); // with the prefix (GO-D5)
  });

  // decision 1 (same in the 4 apps): a table opened from the All tables list shows the count listed, so its value
  // filters are cleared, also when it is the table open now
  it('opens a table of the All tables list without its value filters', async () => {
    const SearchAllTables = vi.fn(async () => [{ table: 'RANGER_SOACCU', rows: 2 }]);
    global.window = Object.assign(window, { go: { main: { App: { ...bridge, SearchAllTables } } } });
    render(<App />);
    openDefault();
    fireEvent.contextMenu(await screen.findByText('Beta')); fireEvent.click(screen.getByRole('menuitem', { name: 'Filter by this value' }));
    await screen.findByText("Filter: NAME = 'Beta'");
    fireEvent.click(screen.getByRole('radio', { name: 'All tables' })); fireEvent.change(screen.getByLabelText('Search the table'), { target: { value: 'a' } });
    fireEvent.keyDown(screen.getByLabelText('Search the table'), { key: 'Enter' });
    const hit = await screen.findByRole('button', { name: 'RANGER_SOACCU (2)' });
    fireEvent.click(hit); await waitFor(() => expect(bridge.GetTableData).toHaveBeenLastCalledWith('RANGER_SOACCU', 100, [], 'a', 0, '', false));
    expect(screen.queryByRole('group', { name: 'Active filters' })).not.toBeInTheDocument();
  });

  // review 15/12 (A32): the open table from the list keeps its hidden columns, as Python, Rust and Zig
  it('opens the open table from the All tables list with its hidden columns', async () => {
    const SearchAllTables = vi.fn(async () => [{ table: 'RANGER_SOACCU', rows: 2 }]);
    global.window = Object.assign(window, { go: { main: { App: { ...bridge, SearchAllTables } } } });
    render(<App />);
    openDefault();
    await screen.findByText('Alpha');
    fireEvent.contextMenu(screen.getByRole('columnheader', { name: 'NAME' })); fireEvent.click(screen.getByRole('menuitem', { name: 'Hide this column' }));
    fireEvent.click(screen.getByRole('radio', { name: 'All tables' })); fireEvent.change(screen.getByLabelText('Search the table'), { target: { value: 'a' } });
    fireEvent.keyDown(screen.getByLabelText('Search the table'), { key: 'Enter' });
    fireEvent.click(await screen.findByRole('button', { name: 'RANGER_SOACCU (2)' }));
    await waitFor(() => expect(bridge.GetTableData).toHaveBeenLastCalledWith('RANGER_SOACCU', 100, [], 'a', 0, '', false));
    await screen.findByRole('columnheader', { name: 'ID' });
    await new Promise((resolve) => setTimeout(resolve, 0)); // the answer arrives (NAME hidden: no "Alpha" to wait for)
    expect(screen.queryByRole('columnheader', { name: 'NAME' })).toBeNull();
  });

  // owner 16/12 (request 100): a table opened from the All tables list shows, inside the search box, the way back to that
  // list (All tables, the same term, the list again) while it stays in Current table with that term; another term,
  // another scope or another file (F5 and Close the same way) takes it away
  it('goes back from a table of the All tables list to that list', async () => {
    const SearchAllTables = vi.fn(async () => [{ table: 'RANGER_SOGEN', rows: 3 }]);
    global.window = Object.assign(window, { go: { main: { App: { ...bridge, SearchAllTables } } } });
    render(<App />);
    openDefault();
    await screen.findByText('Alpha');
    const search = screen.getByLabelText('Search the table');
    const back = () => screen.queryByRole('button', { name: 'Back to the list of all tables' });
    const fromList = async () => {
      fireEvent.click(screen.getByRole('radio', { name: 'All tables' }));
      fireEvent.change(search, { target: { value: 'tensao' } }); fireEvent.keyDown(search, { key: 'Enter' });
      expect(back()).toBeNull();
      fireEvent.click(await screen.findByRole('button', { name: 'RANGER_SOGEN (3)' }));
      await waitFor(() => expect(bridge.GetTableData).toHaveBeenLastCalledWith('RANGER_SOGEN', 100, [], 'tensao', 0, '', false));
    };
    await fromList();
    expect([back().title, back().parentElement, !!back().querySelector('svg')]).toEqual(['Back to the list of all tables', search.parentElement, true]);
    fireEvent.click(back());
    expect(await screen.findByRole('button', { name: 'RANGER_SOGEN (3)' })).toBeInTheDocument();
    expect([screen.getByRole('radio', { name: 'All tables' }).getAttribute('aria-checked'), search.value, SearchAllTables.mock.calls.length, back(), document.activeElement]).toEqual(['true', 'tensao', 2, null, search]);
    for (const leave of [() => fireEvent.change(search, { target: { value: 'tensao x' } }), () => fireEvent.click(screen.getByRole('radio', { name: 'All tables' })), () => openDefault('C:\\data\\other.duckdb')]) {
      await fromList();
      expect(back()).not.toBeNull();
      leave();
      await waitFor(() => expect(back()).toBeNull());
    }
  });

  // spec A46 R4-3, as Rust 22a5718 and Zig: a table of the All tables list that fails to open (the one on screen with the
  // term of the list, or another) brings All tables, the box and the list back without the arrow (it stayed in Current
  // table without the list, and with the arrow for the one on screen), and a click tries again; one that opened and then
  // fails a reload (the order) keeps the arrow, the 4
  it('a table of the All tables list that fails to open brings the list back, without the back arrow', async () => {
    let fail = () => false;
    const GetTableData = vi.fn(async (...args) => {
      if (fail(args)) throw new Error('locked');
      return rows;
    });
    const SearchAllTables = vi.fn(async () => [{ table: 'RANGER_SOACCU', rows: 1 }, { table: 'RANGER_SOGEN', rows: 1 }]);
    global.window = Object.assign(window, { go: { main: { App: { ...bridge, GetTableData, SearchAllTables } } } });
    render(<App />);
    openDefault();
    await screen.findByText('Alpha');
    const search = screen.getByLabelText('Search the table');
    const back = () => screen.queryByRole('button', { name: 'Back to the list of all tables' });
    const state = () => [screen.getByRole('radio', { name: 'All tables' }).getAttribute('aria-checked'), search.value, !!screen.queryByRole('button', { name: 'RANGER_SOGEN (1)' }), !!back()];
    fireEvent.click(screen.getByRole('radio', { name: 'Current table' }));
    fireEvent.change(search, { target: { value: 'x' } }); fireEvent.keyDown(search, { key: 'Enter' });
    await waitFor(() => expect(GetTableData.mock.lastCall.slice(0, 4)).toEqual(['RANGER_SOACCU', 100, [], 'x']));
    fireEvent.click(screen.getByRole('radio', { name: 'All tables' }));
    fail = () => true;
    for (const name of ['RANGER_SOACCU (1)', 'RANGER_SOGEN (1)']) {
      const calls = GetTableData.mock.calls.length;
      fireEvent.click(await screen.findByRole('button', { name }));
      await waitFor(() => expect(GetTableData.mock.calls.length).toBe(calls + 1));
      await waitFor(() => expect(state(), name).toEqual(['true', 'x', true, false]));
    }
    fail = (args) => !!args[5]; // the order asked
    fireEvent.click(screen.getByRole('button', { name: 'RANGER_SOGEN (1)' }));
    await waitFor(() => expect(back()).not.toBeNull());
    fireEvent.click(screen.getByRole('columnheader', { name: 'NAME' }));
    await waitFor(() => expect(GetTableData.mock.lastCall[5]).toBe('NAME'));
    await waitFor(() => expect(screen.getByRole('columnheader', { name: /NAME/ })).not.toHaveAttribute('aria-sort')); // the failed order went back
    await new Promise((resolve) => setTimeout(resolve, 0));
    expect(state()).toEqual(['false', 'x', false, true]);
  });

  // Go stops a running search when the file closes, and its "cancelled" answer arrives before Close returns
  it('closes the file during an All tables search without showing the cancelled search as an error', async () => {
    let cancelSearch;
    const SearchAllTables = vi.fn(() => new Promise((_, reject) => (cancelSearch = reject)));
    const CloseDatabase = vi.fn(async () => {
      cancelSearch(new Error('Could not count the rows: context canceled'));
      await new Promise((r) => setTimeout(r, 0));
    });
    global.window = Object.assign(window, { go: { main: { App: { ...bridge, SearchAllTables, CloseDatabase, GetBootstrap: vi.fn(async () => ({ searchScope: 'all' })) } } } });
    render(<App />);
    openDefault();
    await screen.findByText('Alpha');
    fireEvent.change(screen.getByLabelText('Search the table'), { target: { value: 'ana' } }); fireEvent.keyDown(screen.getByLabelText('Search the table'), { key: 'Enter' });
    await waitFor(() => expect(SearchAllTables).toHaveBeenCalledWith('ana'));
    menu('File', /^Close/);
    await waitFor(() => expect(CloseDatabase).toHaveBeenCalled()); expect(await screen.findByText('Closed sample.duckdb')).toBeInTheDocument();
    expect(screen.queryByText(/context canceled/)).not.toBeInTheDocument();
  });

  // audit 2026-11-24: the search of the previous file ran again on the next one
  it('opens another file with no Data search, no table list filter and the search scope of Settings', async () => {
    const SearchAllTables = vi.fn(async () => [{ table: 'RANGER_SOGEN', rows: 1 }]);
    global.window = Object.assign(window, { go: { main: { App: { ...bridge, SearchAllTables, GetBootstrap: vi.fn(async () => ({ searchScope: 'all' })) } } } });
    render(<App />);
    openDefault();
    await screen.findByText('Alpha');
    fireEvent.change(screen.getByLabelText('Search the table'), { target: { value: 'ana' } }); fireEvent.keyDown(screen.getByLabelText('Search the table'), { key: 'Enter' });
    await screen.findByRole('button', { name: 'RANGER_SOGEN (1)' });
    fireEvent.click(screen.getByRole('radio', { name: 'Current table' })); fireEvent.change(screen.getByLabelText('Filter 2 tables'), { target: { value: 'gen' } });

    openDefault('C:\\data\\other.duckdb'); // another file (the same one again, F5, keeps them, as Python)
    await waitFor(() => expect(bridge.LoadDatabase).toHaveBeenCalledTimes(2)); await waitFor(() => expect(bridge.GetTableData).toHaveBeenLastCalledWith('RANGER_SOACCU', 100, [], '', 0, '', false));
    expect(screen.getByLabelText('Search the table')).toHaveValue(''); expect(screen.getByLabelText('Filter 2 tables')).toHaveValue('');
    expect(screen.getByRole('radio', { name: 'All tables' })).toHaveAttribute('aria-checked', 'true'); expect(await screen.findByText('Alpha')).toBeInTheDocument(); expect(SearchAllTables).toHaveBeenCalledTimes(1);
  });

  it('filters by the right-clicked value in the database query and shows removable chips', async () => {
    const GetRowCount = vi.fn(async (_table, filters) => (filters.length ? 1 : 2));
    global.window = Object.assign(window, { go: { main: { App: { ...bridge, GetRowCount } } } });
    render(<App />);
    openDefault();

    fireEvent.contextMenu(await screen.findByText('Beta')); expect(screen.getByRole('menuitem', { name: 'Clear filters' })).toBeDisabled(); fireEvent.click(screen.getByRole('menuitem', { name: 'Filter by this value' }));
    const byName = { column: 'NAME', value: 'Beta' };
    await waitFor(() => expect(bridge.GetTableData).toHaveBeenLastCalledWith('RANGER_SOACCU', 100, [byName], '', 0, '', false)); expect(GetRowCount).toHaveBeenCalledWith('RANGER_SOACCU', [byName], '');
    expect(await screen.findByText("Filter: NAME = 'Beta'")).toBeInTheDocument(); expect(await screen.findByText(/row 1 of 1 found$/)).toBeInTheDocument();

    // a second column is ANDed; the row limit keeps the filters
    fireEvent.contextMenu(screen.getByRole('cell', { name: '2' })); fireEvent.click(screen.getByRole('menuitem', { name: 'Filter by this value' }));
    const byId = { column: 'ID', value: 2 };
    await waitFor(() => expect(bridge.GetTableData).toHaveBeenLastCalledWith('RANGER_SOACCU', 100, [byName, byId], '', 0, '', false)); expect(await screen.findByText('Filter: ID = 2')).toBeInTheDocument();
    fireEvent.change(screen.getByRole('combobox'), { target: { value: '500' } }); await waitFor(() => expect(bridge.GetTableData).toHaveBeenLastCalledWith('RANGER_SOACCU', 500, [byName, byId], '', 0, '', false));

    fireEvent.click(screen.getByRole('button', { name: 'Remove filter NAME' })); await waitFor(() => expect(bridge.GetTableData).toHaveBeenLastCalledWith('RANGER_SOACCU', 500, [byId], '', 0, '', false));
    await waitFor(() => expect(screen.queryByText("Filter: NAME = 'Beta'")).not.toBeInTheDocument()); fireEvent.click(screen.getByRole('button', { name: 'Clear filters' }));
    await waitFor(() => expect(bridge.GetTableData).toHaveBeenLastCalledWith('RANGER_SOACCU', 500, [], '', 0, '', false));
    await waitFor(() => expect(screen.queryByRole('group', { name: 'Active filters' })).not.toBeInTheDocument());

    // changing table clears the filters
    fireEvent.contextMenu(screen.getByText('Beta'));
    fireEvent.click(screen.getByRole('menuitem', { name: 'Filter by this value' }));
    await screen.findByText("Filter: NAME = 'Beta'");
    fireEvent.click(screen.getByRole('button', { name: 'RANGER_SOGEN' }));
    await waitFor(() => expect(bridge.GetTableData).toHaveBeenLastCalledWith('RANGER_SOGEN', 500, [], '', 0, '', false));
    await waitFor(() => expect(screen.queryByRole('group', { name: 'Active filters' })).not.toBeInTheDocument());
  });

  it('labels filters and keeps one filter per column', () => {
    expect(filterLabel({ column: 'SIGLA', value: 'U9A' })).toBe("SIGLA = 'U9A'");
    expect(filterLabel({ column: 'ID', value: 7 })).toBe('ID = 7');
    expect(filterLabel({ column: 'NOTE', value: null })).toBe('NOTE IS NULL');
    const a = { column: 'A', value: 1 };
    expect(withFilter([a, { column: 'B', value: 'x' }], { column: 'B', value: null })).toEqual([a, { column: 'B', value: null }]);
  });

  it('opens the startup file and shows the reader in the status bar', async () => {
    const GetBootstrap = vi.fn(async () => ({ startupPath: 'C:\\data\\DB4.accdb' }));
    const SourceKind = vi.fn(async () => 'mdbtools');
    const PendingConversion = vi.fn(async () => 'DB4.sqlite');
    global.window = Object.assign(window, { go: { main: { App: { ...bridge, GetBootstrap, SourceKind, PendingConversion } } } });
    render(<App />);

    await waitFor(() => expect(bridge.LoadDatabase).toHaveBeenCalledWith('C:\\data\\DB4.accdb'));
    expect(await screen.findByText('Opened via mdbtools, converted to SQLite')).toBeInTheDocument();
    expect(screen.getByText(/Loaded: DB4\.accdb \(2 tables\)/)).toBeInTheDocument();
  });

  // 141d (2.2): the startup reads all it needs from Go in one call (GetBootstrap), not one per setting: each saved
  // setting applies, the startup Log lines reach the Log and the startup file opens in the saved language
  it('reads the startup settings in one call and applies each one', async () => {
    const pt = (key, ...args) => translate('pt-BR', key, ...args);
    const GetBootstrap = vi.fn(async () => ({
      theme: 'dark', language: 'pt-BR', showNull: true, navWidth: 333, searchScope: 'table',
      termPrefs: { match: 'contains', scope: 'table', ignoreBlank: false, ignoreDash: true },
      log: ['3 converted files from an earlier session removed'], display: null, startupPath: 'C:\\data\\DB3.sqlite',
    }));
    // the nine calls of before: none of them is made
    const before = ['GetTheme', 'GetLanguage', 'GetShowNull', 'GetNavWidth', 'GetSearchScope', 'GetTermPrefs', 'StartupLog', 'DisplayWarning', 'StartupPath'];
    const old = Object.fromEntries(before.map((name) => [name, vi.fn(async () => '')]));
    const GetTableData = vi.fn(async () => [{ ID: 1, NAME: null }]);
    const SearchTerms = vi.fn(async (lines) => ({ terms: lines, repeated: 0, hits: [], tables: [], notFound: lines }));
    global.window = Object.assign(window, { go: { main: { App: { ...bridge, ...old, GetBootstrap, GetTableData, SearchTerms } } } });
    render(<App />);
    expect(await screen.findByText('Aberto: DB3.sqlite (2 tabelas)')).toBeInTheDocument();
    expect(bridge.LoadDatabase).toHaveBeenCalledWith('C:\\data\\DB3.sqlite');
    expect(GetBootstrap).toHaveBeenCalledTimes(1);
    for (const name of before) expect(old[name], name).not.toHaveBeenCalled();
    expect(document.documentElement.dataset.theme).toBe('dark');
    // 1.5.3 (owner 14/12): a navWidth left in an old settings file is ignored; the list fits the opened file
    expect(document.querySelector('.app').style.gridTemplateColumns).toBe('278px minmax(0, 1fr)');
    expect(await screen.findByText('NULL')).toBeInTheDocument(); // Show NULL
    expect(screen.getByRole('radio', { name: pt('scope.table') })).toHaveAttribute('aria-checked', 'true');
    fireEvent.click(screen.getByRole('button', { name: pt('log.expand') }));
    expect(screen.getByRole('textbox', { name: 'Log' }).value).toMatch(/^\d\d:\d\d:\d\d {2}3 converted files from an earlier session removed$/m);
    // the Advanced Search defaults: Contains, blank lines kept, "-" lines ignored, and the saved scope "Current table"
    // kept after a file opens, as Python and Tauri (review 1.4.1: it was forced back to All tables): the open table
    fireEvent.click(screen.getByRole('tab', { name: pt('tab.terms') }));
    const box = screen.getByLabelText(pt('tab.terms'));
    fireEvent.change(box, { target: { value: 'U9A' } });
    fireEvent.keyDown(box, { key: 'Enter' });
    await waitFor(() => expect(SearchTerms).toHaveBeenCalledWith(['U9A'], true, 'RANGER_SOACCU', false, true));
  });

  // standard item 27: another file, F5 and Close never ask (Go deletes the unsaved SQLite and logs it); leaving the app
  // with the converted SQLite not saved asks Save | Back, Exit. Esc and the x are Back; a Save cancelled in the file
  // dialog asks again; the Go log lines of the startup (leftovers removed) reach the Log
  it('asks only on exit about the converted SQLite: Save on the left, Back and Exit on the right', async () => {
    let pending = '';
    const LoadDatabase = vi.fn(async () => {
      pending = 'DB3.accdb'; // as if each file opened were an Access file
      return tables;
    });
    const SaveDatabase = vi.fn(async () => '');
    const CloseDatabase = vi.fn(async () => {});
    const Exit = vi.fn(async () => {});
    const GetBootstrap = vi.fn(async () => ({ log: ['1 converted file from an earlier session removed'] }));
    global.window = Object.assign(window, {
      go: { main: { App: { ...bridge, LoadDatabase, PendingConversion: vi.fn(async () => pending), SaveDatabase, CloseDatabase, Exit, GetBootstrap } } },
    });
    render(<App />);
    openDefault();
    await screen.findByText('Alpha');
    fireEvent.keyDown(window, { key: 'F5' }); // the same file again: no question
    await waitFor(() => expect(LoadDatabase).toHaveBeenCalledTimes(2));
    await screen.findByText('Alpha');
    expect(screen.queryByRole('dialog')).not.toBeInTheDocument();

    const exitQuestion = async () => {
      menu('File', /^Exit/);
      return screen.findByRole('dialog', { name: 'Database not saved' }); // owner 16/12 16h30 (was "Exit")
    };
    let dialog = await exitQuestion();
    expect(dialog.textContent).toContain('Save the converted SQLite of DB3 before exiting?');
    expect(LANGS.map((l) => [translate(l, 'exit.title'), translate(l, 'exit.text', 'x')])).toEqual([
      ['Database not saved', 'Save the converted SQLite of x before exiting?'], ['Banco não salvo', 'Salvar o SQLite convertido de x antes de sair?'],
      ['Base de datos no guardada', '¿Guardar el SQLite convertido de x antes de salir?'],
    ]);
    expect(buttonTexts(dialog)).toEqual(['✕', 'Save', 'Back', 'Exit']); // the x: the ✕ of the sample (owner 16/12, request 108)
    // Save, Back and Exit of one size: each one sized by the same texts, the three of them in the three languages
    const sized = within(dialog).getAllByRole('button').slice(1).map(sizers);
    // (dialog standard 1.4.1, decision 2: and the texts of the top bar, so none is narrower than its buttons)
    expect(sized[0]).toEqual([...new Set(['Save', 'Back', 'Exit', 'Salvar', 'Voltar', 'Sair', 'Guardar', 'Volver', 'Salir', ...SAME_BUTTONS])]);
    expect(sized.every((s) => s.join() === sized[0].join())).toBe(true);
    expect(within(dialog).getByRole('button', { name: 'Exit' })).toHaveFocus(); // Enter = Exit without saving (owner 09/12)
    expect(within(dialog).getByRole('button', { name: 'Back' }).className).toBe('end'); // Back and Exit on the right
    expect(dialog.textContent).not.toMatch(/Remember/);
    fireEvent.keyDown(window, { key: 'Escape' });
    await waitFor(() => expect(screen.queryByRole('dialog')).not.toBeInTheDocument());
    dialog = await exitQuestion();
    fireEvent.click(within(dialog).getByRole('button', { name: 'Close' })); // the x
    await waitFor(() => expect(screen.queryByRole('dialog')).not.toBeInTheDocument());
    dialog = await exitQuestion();
    fireEvent.click(within(dialog).getByRole('button', { name: 'Back' }));
    await waitFor(() => expect(screen.queryByRole('dialog')).not.toBeInTheDocument());
    expect(Exit).not.toHaveBeenCalled();
    expect(screen.getByText('Alpha')).toBeInTheDocument(); // the file stays open

    // Save cancelled in the file dialog: the question comes back; saved: the app leaves
    dialog = await exitQuestion();
    fireEvent.click(within(dialog).getByRole('button', { name: 'Save' }));
    await waitFor(() => expect(SaveDatabase).toHaveBeenCalledWith(false));
    dialog = await screen.findByRole('dialog', { name: 'Database not saved' });
    SaveDatabase.mockImplementationOnce(async () => {
      pending = '';
      return wrote('C:\\data\\DB3.sqlite', 2, false);
    });
    fireEvent.click(within(dialog).getByRole('button', { name: 'Save' }));
    await waitFor(() => expect(Exit).toHaveBeenCalledTimes(1));
    expect(screen.getByRole('status').textContent).toBe('Exported 2 tables to C:\\data\\DB3.sqlite');

    // Exit: leaves without saving (Go deletes the temporary SQLite); Close asks nothing
    pending = 'DB3.accdb';
    dialog = await exitQuestion();
    fireEvent.click(within(dialog).getByRole('button', { name: 'Exit' }));
    await waitFor(() => expect(Exit).toHaveBeenCalledTimes(2));
    menu('File', /^Close/);
    await waitFor(() => expect(CloseDatabase).toHaveBeenCalled());
    expect(screen.queryByRole('dialog')).not.toBeInTheDocument();
    fireEvent.click(screen.getByRole('button', { name: 'Show the log' }));
    expect(screen.getByRole('textbox', { name: 'Log' }).value).toContain('1 converted file from an earlier session removed');
  });

  // standard item 27: the window closed (or Ctrl+Q) during an export asks first, Back or Exit; Exit cancels the export
  it('asks Back or Exit when leaving during an export, and Exit cancels it', async () => {
    let exitAsked;
    let finish;
    const EventsOn = vi.fn((name, cb) => {
      if (name === 'exit-asked') exitAsked = cb;
      return () => {};
    });
    const ExportTable = vi.fn(() => new Promise((resolve, reject) => (finish = reject)));
    const CancelJob = vi.fn(async () => finish(new Error('Export cancelled')));
    const Exit = vi.fn(async () => {});
    const PendingConversion = vi.fn(async () => '').mockResolvedValueOnce('').mockResolvedValueOnce('DB3.accdb'); // the open asks first
    global.window = Object.assign(window, { go: { main: { App: { ...bridge, ExportTable, CancelJob, Exit, PendingConversion } } }, runtime: { EventsOn } });
    render(<App />);
    openDefault();
    await screen.findByText('Alpha');
    pick('Export...', 'Current table', 'CSV...');
    await waitFor(() => expect(ExportTable).toHaveBeenCalled());

    act(() => { exitAsked(); }); // the window close button: Go asks the UI
    let dialog = await screen.findByRole('dialog', { name: 'Export in progress' });
    expect(dialog.textContent).toContain('Exiting cancels the export of RANGER_SOACCU.');
    expect(buttonTexts(dialog)).toEqual(['✕', 'Back', 'Exit']);
    const progress = () => screen.getByRole('dialog', { name: 'Export' }).closest('.backdrop'); // titled (GO-A4)
    expect(progress()).toHaveAttribute('inert'); // only the question on top takes Tab (01/12)
    fireEvent.keyDown(window, { key: 'Escape' }); // Back: the export goes on
    await waitFor(() => expect(screen.queryByRole('dialog', { name: 'Export in progress' })).not.toBeInTheDocument());
    expect(CancelJob).not.toHaveBeenCalled();
    expect(progress()).not.toHaveAttribute('inert'); // the progress window on top again

    fireEvent.keyDown(window, { key: 'q', ctrlKey: true }); // Ctrl+Q works during the export
    dialog = await screen.findByRole('dialog', { name: 'Export in progress' });
    fireEvent.click(within(dialog).getByRole('button', { name: 'Exit' }));
    // Exit cancelled the export, then Back on the converted SQLite question: the cancel is a warning, not a red
    // "Export failed" (01/12)
    fireEvent.click(within(await screen.findByRole('dialog', { name: 'Database not saved' })).getByRole('button', { name: 'Back' }));
    await waitFor(() => expect(screen.getByRole('status').textContent).toBe('Export cancelled: RANGER_SOACCU not written'));
    expect(CancelJob).toHaveBeenCalled();
    fireEvent.keyDown(window, { key: 'q', ctrlKey: true });
    await waitFor(() => expect(Exit).toHaveBeenCalled());
  });

  // dialog standard 1.4.1 (GO-D2, decisions 12-13): Go asks the UI before replacing a file (an export, File > Save): the
  // app's own question with Yes / No of the catalog, not the native box (Esc and x dead, buttons in the language of
  // Windows); No by default, Esc and the x = No
  it('asks in the app whether to replace a file, No by default, Esc and the x = No', async () => {
    let replaceAsked;
    let exitAsked;
    const EventsOn = vi.fn((name, cb) => {
      if (name === 'replace-ask') replaceAsked = cb;
      if (name === 'exit-asked') exitAsked = cb;
      return () => {};
    });
    const ReplaceAnswer = vi.fn(async () => {});
    global.window = Object.assign(window, { go: { main: { App: { ...bridge, ReplaceAnswer, PendingConversion: vi.fn(async () => 'DB3.accdb') } } }, runtime: { EventsOn } });
    render(<App />);
    const asked = async (title) => {
      act(() => {
        replaceAsked(title, 'query.csv already exists. Replace it?'); // Go waits; the answer goes back by ReplaceAnswer
      });
      return screen.findByRole('dialog', { name: title });
    };
    let dialog = await asked('Export');
    expect(dialog.textContent).toContain('query.csv already exists. Replace it?');
    expect(buttonTexts(dialog)).toEqual(['✕', 'Yes', 'No']);
    expect(within(dialog).getByRole('button', { name: 'Yes' }).className).toBe('end'); // both on the right
    expect(within(dialog).getByRole('button', { name: 'No' })).toHaveFocus(); // Enter = No
    fireEvent.keyDown(window, { key: 'Escape' });
    await waitFor(() => expect(ReplaceAnswer).toHaveBeenLastCalledWith(false));
    expect(screen.queryByRole('dialog')).not.toBeInTheDocument();
    dialog = await asked('Export');
    fireEvent.click(within(dialog).getByRole('button', { name: 'Close' })); // the x
    await waitFor(() => expect(ReplaceAnswer).toHaveBeenCalledTimes(2));
    expect(ReplaceAnswer).toHaveBeenLastCalledWith(false);
    dialog = await asked('Save');
    fireEvent.click(within(dialog).getByRole('button', { name: 'Yes' }));
    await waitFor(() => expect(ReplaceAnswer).toHaveBeenLastCalledWith(true));
    // the window closed while Go asks: the exit question goes over it and the one below is answered No (Go waited
    // forever); Esc answers the one on screen, so Ctrl+Q asks again (01/12)
    await asked('Export');
    act(() => {
      exitAsked();
    });
    await screen.findByRole('dialog', { name: 'Database not saved' });
    await waitFor(() => expect(ReplaceAnswer).toHaveBeenCalledTimes(4));
    expect(ReplaceAnswer).toHaveBeenLastCalledWith(false);
    fireEvent.keyDown(window, { key: 'Escape' });
    await waitFor(() => expect(screen.queryByRole('dialog')).not.toBeInTheDocument());
    fireEvent.keyDown(window, { key: 'q', ctrlKey: true });
    await screen.findByRole('dialog', { name: 'Database not saved' });
    expect(LANGS.map((l) => [translate(l, 'btn.yes'), translate(l, 'btn.no')])).toEqual([['Yes', 'No'], ['Sim', 'Não'], ['Sí', 'No']]);
  });

  // owner 28/12: a save as SQLite with integers beyond its 64 bits asks once, in the box of the export question: the
  // largest value (Enter), the exact text, or Cancel, Esc and the x, told as an error; on exit, the app does not leave
  it('asks what to do with integers beyond the SQLite limit, and tells Cancel as an error', async () => {
    const on = {};
    const EventsOn = vi.fn((name, cb) => ((on[name] = cb), () => {}));
    let finish;
    const SaveDatabase = vi.fn(() => new Promise((yes, no) => (finish = { yes, no })));
    const WideAnswer = vi.fn(async (choice) => (choice ? finish.yes(wrote('C:\\out\\w.sqlite', 1, false)) : finish.no(new Error('Export cancelled'))));
    const Exit = vi.fn(async () => {});
    global.window = Object.assign(window, { go: { main: { App: { ...bridge, SaveDatabase, WideAnswer, Exit, PendingConversion: vi.fn(async () => 'DB3.accdb') } } }, runtime: { EventsOn } });
    render(<App />);
    openDefault();
    await screen.findByText('Alpha');
    const column = (n, count = 1) => ({ table: 'w', column: `u${n}`, count, value: '18446744073709551615', limit: '9223372036854775807' });
    const asked = async (columns) => {
      await screen.findByRole('dialog', { name: 'Save' }); // the progress window
      act(() => {
        on['wide-ask'](columns); // Go waits; the choice goes back by WideAnswer
      });
      return screen.findByRole('dialog', { name: 'Integer beyond the SQLite limit' });
    };
    const answers = [
      ['Save the largest value', 'limit'], ['Save as text', 'text'], ['Cancel', ''], ['Close', ''], ['Escape', ''], // Close: the x
    ];
    for (const [name, choice] of answers) {
      menu('File', /^Save Ctrl\+S/);
      const dialog = await asked([column(1)]);
      expect(screen.getAllByRole('dialog')).toEqual([dialog]); // the progress window waits off the screen
      expect(dialog.querySelector('p').textContent).toBe('SQLite holds integers of up to 64 bits. 1 value does not fit:\n\nw.u1\n18446744073709551615\u00a0\u2192\u00a09223372036854775807');
      expect([dialog.className, buttonTexts(dialog)]).toEqual(['about conversion ask', ['✕', 'Save the largest value', 'Save as text', 'Cancel']]);
      expect(within(dialog).getByRole('button', { name: 'Save the largest value' })).toHaveFocus(); // Enter
      if (name === 'Escape') fireEvent.keyDown(window, { key: name });
      else fireEvent.click(within(dialog).getByRole('button', { name }));
      await waitFor(() => expect(screen.queryByRole('dialog')).not.toBeInTheDocument());
      expect(WideAnswer).toHaveBeenLastCalledWith(choice);
      const status = screen.getByRole('status');
      expect([status.textContent, status.className]).toEqual(choice ? ['Exported 1 table to C:\\out\\w.sqlite', 'status'] : ['Export cancelled: sample.duckdb not written', 'status error']);
    }
    expect(WideAnswer).toHaveBeenCalledTimes(answers.length);
    expect(screen.getByText('Alpha')).toBeInTheDocument();
    // the save asked by the exit question: Cancel brings that question back; at most 5 columns listed, all of them counted
    fireEvent.keyDown(window, { key: 'q', ctrlKey: true });
    fireEvent.click(within(await screen.findByRole('dialog', { name: 'Database not saved' })).getByRole('button', { name: 'Save' }));
    const lines = (await asked([1, 2, 3, 4, 5, 6, 7].map((n) => column(n, 1000)))).querySelector('p').textContent.split('\n');
    expect([lines[0], lines.length, lines.at(-3), lines.at(-1)]).toEqual(['SQLite holds integers of up to 64 bits. 7,000 values do not fit:', 13, 'w.u5', 'and 2 more columns']);
    fireEvent.click(screen.getByRole('button', { name: 'Cancel' }));
    await screen.findByRole('dialog', { name: 'Database not saved' });
    expect(Exit).not.toHaveBeenCalled();
    expect(LANGS.map((l) => [translate(l, 'wide.title'), translateN(l, 'wide.ask', 1, 1), translateN(l, 'wide.ask', 2, 2), translateN(l, 'wide.more', 1, 1), translate(l, 'wide.limit'), translate(l, 'wide.text')])).toEqual([
      ['Integer beyond the SQLite limit', 'SQLite holds integers of up to 64 bits. 1 value does not fit:', 'SQLite holds integers of up to 64 bits. 2 values do not fit:', 'and 1 more column', 'Save the largest value', 'Save as text'],
      ['Inteiro fora do limite do SQLite', 'O SQLite aceita inteiros de até 64 bits. 1 valor não cabe:', 'O SQLite aceita inteiros de até 64 bits. 2 valores não cabem:', 'e mais 1 coluna', 'Gravar o maior valor', 'Gravar como texto'],
      ['Entero fuera del límite de SQLite', 'SQLite acepta enteros de hasta 64 bits. 1 valor no cabe:', 'SQLite acepta enteros de hasta 64 bits. 2 valores no caben:', 'y 1 columna más', 'Guardar el mayor valor', 'Guardar como texto'],
    ]);
  });

  // dialog standard 1.4.1 (GO-D5, decisions 6-7, GO-A13): an error says what failed with the prefix of the catalog, as
  // Python ("Export failed: ...", "Error loading table: ...", "Error: ..."; it was the bare text of Go); the status bar
  // keeps it on one line (cut with "…", the whole line in its tip and in the Log); the quotes of a path pasted from
  // Explorer ("Copy as path") go away
  it('prefixes each error with what failed, on one line, and opens a quoted path', async () => {
    const ExportTable = vi.fn(async () => {
      throw new Error('open C:\\out\\t.csv: Access is denied.');
    });
    const SearchTerms = vi.fn(async () => {
      throw new Error('Catalog Error: boom');
    });
    let tableFails = false;
    const GetTableData = vi.fn(async () => {
      if (tableFails) throw new Error('Catalog Error: Table with name x does not exist!');
      return rows;
    });
    global.window = Object.assign(window, { go: { main: { App: { ...bridge, ExportTable, SearchTerms, GetTableData } } } });
    render(<App />);
    fireEvent.change(screen.getByLabelText(en('top.path')), { target: { value: ' "C:\\db\\x.duckdb" ' } });
    fireEvent.keyDown(screen.getByLabelText(en('top.path')), { key: 'Enter' });
    await waitFor(() => expect(bridge.LoadDatabase).toHaveBeenLastCalledWith('C:\\db\\x.duckdb'));
    await screen.findByText('Alpha');
    pick('Export...', 'Current table', 'CSV...');
    const exportError = 'Export failed: open C:\\out\\t.csv: Access is denied.';
    await waitFor(() => expect(screen.getByRole('status').textContent).toBe(exportError));
    expect(screen.getByRole('status')).toHaveAttribute('title', exportError); // the tip of the line the bar may cut
    tableFails = true;
    fireEvent.click(screen.getByRole('button', { name: 'RANGER_SOGEN' }));
    // the line without the engine's error kind, as Python (1.5.1); the whole text in the tip and the log
    await waitFor(() => expect(screen.getByRole('status').textContent).toBe('Error loading table: Table with name x does not exist!'));
    expect(screen.getByRole('status')).toHaveAttribute('title', 'Error loading table: Catalog Error: Table with name x does not exist!');
    fireEvent.click(screen.getByRole('tab', { name: 'Advanced Search' }));
    fireEvent.change(screen.getByLabelText('Advanced Search'), { target: { value: 'x' } });
    fireEvent.click(screen.getByRole('button', { name: 'Search' }));
    await waitFor(() => expect(screen.getByRole('status').textContent).toBe('Error: boom'));
    expect(LANGS.map((l) => translate(l, 'export.failed', 'x'))).toEqual(['Export failed: x', 'Falha na exportação: x', 'Error al exportar: x']);
    const css = readCss().replace(/\r\n/g, '\n').replace(/\/\*[\s\S]*?\*\//g, '');
    const rule = (sel) => css.match(new RegExp(`(?:^|\\n)${sel.replace(/[.*]/g, '\\$&')} \\{([^}]*)\\}`))?.[1] ?? '';
    expect(rule('.status')).toMatch(/white-space: nowrap;\s+overflow: hidden;\s+text-overflow: ellipsis;/);
  });

  // dialog standard 1.4.1 (GO-A12, decision 9): what the user cancels is a warning, not a red error, as Python ("Export
  // cancelled: {name} not written", "Search cancelled"; the load too); (GO-D6) the SQL error also shows beside Run, as
  // the other three, and a good query takes it away
  it('tells a cancelled job as a warning and the SQL error beside Run', async () => {
    let reject;
    const pending = () => new Promise((_, no) => (reject = no));
    const ExportTable = vi.fn(pending);
    const SearchTerms = vi.fn(pending);
    const CancelJob = vi.fn(async () => reject(new Error('cancelled in Go')));
    const RunQuery = vi.fn(async (q) => {
      if (q === 'bad') throw new Error(ENGINE_ERROR);
      return { columns: ['a'], rows: [{ a: 1 }], more: false };
    });
    global.window = Object.assign(window, { go: { main: { App: { ...bridge, ExportTable, SearchTerms, CancelJob, RunQuery } } } });
    render(<App />);
    openDefault();
    await screen.findByText('Alpha');
    const status = () => screen.getByRole('status');
    pick('Export...', 'Current table', 'CSV...');
    fireEvent.click(within(await screen.findByRole('dialog', { name: /Export/ })).getByRole('button', { name: 'Cancel' }));
    await waitFor(() => expect(status().textContent).toBe('Export cancelled: RANGER_SOACCU not written'));
    expect(status().className).toBe('status warn');
    fireEvent.click(screen.getByRole('tab', { name: 'Advanced Search' }));
    fireEvent.change(screen.getByLabelText('Advanced Search'), { target: { value: 'x' } });
    fireEvent.click(screen.getByRole('button', { name: 'Search' }));
    await screen.findByRole('dialog', { name: /Search/ });
    fireEvent.keyDown(window, { key: 'Escape' }); // Esc = Cancel of the progress window
    await waitFor(() => expect(status().textContent).toBe('Search cancelled'));
    expect(status().className).toBe('status warn');
    expect(LANGS.map((l) => translate(l, 'terms.cancelled'))).toEqual(['Search cancelled', 'Pesquisa cancelada', 'Búsqueda cancelada']);
    // SQL: the error beside Run (and in the status bar), gone after a good query
    fireEvent.click(screen.getByRole('tab', { name: 'SQL' }));
    fireEvent.change(screen.getByLabelText('SQL'), { target: { value: 'bad' } });
    fireEvent.click(screen.getByRole('button', { name: 'Run' }));
    await waitFor(() => expect(document.querySelector('.sql-error')?.textContent).toBe('SQL query error: syntax error at or near "selec"'));
    expect(document.querySelector('.sql-error').previousElementSibling).toBe(screen.getByRole('button', { name: 'Run' }));
    fireEvent.change(screen.getByLabelText('SQL'), { target: { value: 'select 1' } });
    fireEvent.click(screen.getByRole('button', { name: 'Run' }));
    await waitFor(() => expect(document.querySelector('.sql-error')).toBeNull());
  });

  // dialog standard 1.4.1 (GO-A4, GO-A5, decisions 10-11): the progress window has a title and an x (= Cancel) and
  // Python's texts: Export "Exporting to {file}: {item}"; Save "Saving to {file}" (not "Exporting"); Search terms;
  // opening "Opening: {name}", converting "Converting {name}: table n of N (table)"
  it('titles the progress window and says what it does, as Python', async () => {
    let fileShown;
    let goProgress;
    const EventsOn = vi.fn((name, cb) => {
      if (name === 'job-file') fileShown = cb;
      if (name === 'progress') goProgress = cb;
      return () => {};
    });
    let finish;
    const pending = () => new Promise((resolve) => (finish = resolve));
    const LoadDatabase = vi.fn(pending);
    const ExportTable = vi.fn(pending);
    const SaveDatabase = vi.fn(pending);
    const CancelJob = vi.fn(async () => {});
    global.window = Object.assign(window, { go: { main: { App: { ...bridge, LoadDatabase, ExportTable, SaveDatabase, CancelJob } } }, runtime: { EventsOn } });
    render(<App />);
    fireEvent.change(screen.getByLabelText(en('top.path')), { target: { value: 'C:\\db\\DB3.accdb' } });
    fireEvent.keyDown(screen.getByLabelText(en('top.path')), { key: 'Enter' });
    // a file opening has no window (decision 5): the same texts in the status bar, with the progress and a Cancel
    // that looks like text and cancels at once, without a question
    const status = () => screen.getByRole('status');
    await waitFor(() => expect(status().textContent).toBe('Opening: DB3.accdb'));
    act(() => goProgress({ done: 2, total: 287, label: 'RANGER_SOACCU' })); // Go sends the index of the table it converts (from 0)
    expect(status().textContent).toBe('Converting DB3.accdb: table 3 of 287 (RANGER_SOACCU)');
    const bar = document.querySelector('.statusbar progress');
    expect([bar.max, bar.value, bar.nextElementSibling.className]).toEqual([287, 2, 'open-cancel']);
    expect(screen.queryByRole('dialog')).toBeNull();
    expect(document.querySelector('.app > [inert]')).toBeNull(); // the screen stays free
    fireEvent.click(screen.getByRole('button', { name: 'Cancel' }));
    expect(CancelJob).toHaveBeenCalledTimes(1);
    expect(screen.queryByRole('dialog')).toBeNull();
    let dialog;
    await act(async () => finish(tables));
    expect(document.querySelector('.statusbar progress')).toBeNull(); // only while it opens
    expect(screen.queryByRole('button', { name: 'Cancel' })).toBeNull();
    // the cancelled opening shows nothing, even when Go had already opened the file (1.5.1): opened again for the rest
    expect(screen.queryByText('Alpha')).toBeNull();
    fireEvent.keyDown(screen.getByLabelText(en('top.path')), { key: 'Enter' });
    await waitFor(() => expect(LoadDatabase).toHaveBeenCalledTimes(2));
    await act(async () => finish(tables));
    await screen.findByText('Alpha');
    pick('Export...', 'Current table', 'CSV...');
    dialog = await screen.findByRole('dialog', { name: 'Export' });
    act(() => fileShown('t.csv')); // Go: the file chosen in the save box
    expect(dialog.textContent).toContain('Exporting to t.csv');
    act(() => goProgress({ done: 10, total: 2, label: 'RANGER_SOACCU' }));
    expect(dialog.textContent).toContain('Exporting to t.csv: RANGER_SOACCU');
    await act(async () => finish(wrote('C:\\out\\t.csv')));
    menu('File', /^Save Ctrl\+S/);
    dialog = await screen.findByRole('dialog', { name: 'Save' });
    act(() => fileShown('DB3.sqlite'));
    expect(dialog.textContent).toContain('Saving to DB3.sqlite');
    expect(dialog.textContent).not.toMatch(/Exporting/);
    await act(async () => finish(wrote('C:\\out\\DB3.sqlite', 2, false)));
    expect(LANGS.map((l) => translate(l, 'job.savingTo', 'x'))).toEqual(['Saving to x', 'Salvando em x', 'Guardando en x']);
  });

  // 1.5.1: the "Converting ..." text of an Access opening cancelled while it converted does not come back with the next
  // opening, a SQLite file
  it('never shows the converting text of a cancelled opening at the next one', async () => {
    let goProgress;
    const EventsOn = vi.fn((name, cb) => {
      if (name === 'progress') goProgress = cb;
      return () => {};
    });
    let finish;
    let refuse;
    const LoadDatabase = vi.fn(() => new Promise((yes, no) => ((finish = yes), (refuse = no))));
    const CancelJob = vi.fn(async () => refuse(new Error('Loading cancelled')));
    global.window = Object.assign(window, { go: { main: { App: { ...bridge, LoadDatabase, CancelJob } } }, runtime: { EventsOn } });
    render(<App />);
    const status = () => screen.getByRole('status');
    const open = (path) => {
      fireEvent.change(screen.getByLabelText(en('top.path')), { target: { value: path } });
      fireEvent.keyDown(screen.getByLabelText(en('top.path')), { key: 'Enter' });
    };
    open('C:\\db\\DB3.accdb');
    await waitFor(() => expect(status().textContent).toBe('Opening: DB3.accdb'));
    act(() => goProgress({ done: 2, total: 287, label: 'RANGER_SOACCU' }));
    expect(status().textContent).toBe('Converting DB3.accdb: table 3 of 287 (RANGER_SOACCU)');
    fireEvent.click(screen.getByRole('button', { name: 'Cancel' }));
    await waitFor(() => expect(screen.queryByRole('button', { name: 'Cancel' })).toBeNull());
    expect(status().textContent).not.toMatch(/Converting/);
    open('C:\\db\\DB2.sqlite');
    await waitFor(() => expect(status().textContent).toBe('Opening: DB2.sqlite'));
    await act(async () => finish(tables));
    await screen.findByText('Alpha');
    expect(status().textContent).not.toMatch(/Converting/);
  });

  // decision 5: Esc while a file opens asks "Cancel opening {name}?" with No as the default: Enter, Esc and the x keep
  // opening; Yes cancels (a warning in the bar); the question goes away when the opening ends
  it('asks before Esc cancels a file opening, with No as the default', async () => {
    let finish;
    let refuse;
    const LoadDatabase = vi.fn(() => new Promise((yes, no) => ((finish = yes), (refuse = no))));
    const CancelJob = vi.fn(async () => refuse(new Error('Loading cancelled')));
    const GetAppInfo = vi.fn(async () => ({ version: '1.5.0', go: '1', wails: '2', duckdb: '3' }));
    global.window = Object.assign(window, { go: { main: { App: { ...bridge, LoadDatabase, CancelJob, GetAppInfo } } } });
    render(<App />);
    const status = () => screen.getByRole('status');
    const open = async () => {
      fireEvent.change(screen.getByLabelText(en('top.path')), { target: { value: 'C:\\db\\DB3.accdb' } });
      fireEvent.keyDown(screen.getByLabelText(en('top.path')), { key: 'Enter' });
      await waitFor(() => expect(status().textContent).toBe('Opening: DB3.accdb'));
    };
    const esc = () => fireEvent.keyDown(window, { key: 'Escape' });
    await open();
    // the screen is free while it opens: the menus open, the three Open items off as the Open... button; Esc with a menu
    // or a dialog (About) open only closes that one
    fireEvent.click(screen.getByRole('button', { name: 'File' }));
    const fileItem = (key) => screen.getAllByRole('menuitem').find((e) => e.textContent.startsWith(en(key)));
    expect(['menu.open', 'menu.openTyped', 'menu.reopen', 'menu.exit'].map((k) => fileItem(k).disabled)).toEqual([true, true, true, false]);
    esc();
    expect(screen.queryByRole('menu')).toBeNull();
    menu('Help', 'About mdb2sql');
    await screen.findByRole('dialog', { name: 'About mdb2sql' });
    esc();
    await waitFor(() => expect(screen.queryByRole('dialog')).toBeNull());
    expect(status().textContent).toBe('Opening: DB3.accdb');
    for (const how of ['enter', 'esc', 'x']) {
      esc();
      const box = await screen.findByRole('dialog', { name: 'Open database' });
      expect(box.querySelector('p').textContent).toBe('Cancel opening DB3.accdb?');
      expect(within(box).getAllByRole('button').map((b) => b.querySelector('.sized > span')?.textContent ?? b.textContent)).toEqual(['✕', 'Yes', 'No']);
      expect(document.activeElement).toBe(within(box).getByRole('button', { name: 'No' }));
      if (how === 'enter') fireEvent.click(document.activeElement);
      else if (how === 'esc') esc();
      else fireEvent.click(within(box).getByRole('button', { name: 'Close' }));
      await waitFor(() => expect(screen.queryByRole('dialog')).toBeNull());
      expect(CancelJob).not.toHaveBeenCalled();
      expect(status().textContent).toBe('Opening: DB3.accdb');
    }
    esc();
    fireEvent.click(within(await screen.findByRole('dialog', { name: 'Open database' })).getByRole('button', { name: 'Yes' }));
    await waitFor(() => expect(status().textContent).toBe('Opening cancelled: DB3.accdb'));
    expect([CancelJob.mock.calls.length, status().className]).toEqual([1, 'status warn']);
    expect(screen.queryByRole('button', { name: 'Cancel' })).toBeNull();
    // the opening that ends with the question on the screen takes the question away, and the file opens
    await open();
    esc();
    await screen.findByRole('dialog', { name: 'Open database' });
    await act(async () => finish(tables));
    await screen.findByText('Alpha');
    expect(screen.queryByRole('dialog')).toBeNull();
    expect(CancelJob).toHaveBeenCalledTimes(1);
    // 1.5.1: the open file stays on the screen while another opens and when that opening fails; it is only left, and
    // Go told to switch to the new one, for a file that opened
    const SwitchDatabase = (window.go.main.App.SwitchDatabase = vi.fn(async () => {}));
    const names = () => [...document.querySelectorAll('.table-item .name')].map((el) => el.textContent);
    await open();
    expect(names()).toEqual(tables);
    // while the other file opens, Save, Save as, Export and Close of the open one wait, as in Python and Tauri: their job
    // would take the place (and the Cancel) of the opening; the exports of the context menus and of the Terms tab too
    fireEvent.click(screen.getByRole('button', { name: 'File' }));
    expect(['menu.save', 'menu.saveAs', 'menu.export', 'menu.close'].map((k) => fileItem(k).disabled)).toEqual([true, true, true, true]);
    esc();
    await act(async () => refuse(new Error('boom')));
    await waitFor(() => expect(status().textContent).not.toBe('Opening: DB3.accdb'));
    expect([names(), SwitchDatabase.mock.calls.length]).toEqual([tables, 0]);
    await open();
    await act(async () => finish(['OTHER']));
    await waitFor(() => expect(names()).toEqual(['OTHER']));
    expect(SwitchDatabase.mock.calls.length).toBe(1);
    // Cancel pressed before Go had the opening to stop (its first milliseconds): the file that opens then is not shown
    CancelJob.mockImplementation(async () => {});
    const DropPending = (window.go.main.App.DropPending = vi.fn(async () => {}));
    await open();
    fireEvent.click(screen.getByRole('button', { name: 'Cancel' }));
    await act(async () => finish(['LATE']));
    await waitFor(() => expect(screen.queryByRole('button', { name: 'Cancel' })).toBeNull());
    expect([names(), SwitchDatabase.mock.calls.length, DropPending.mock.calls.length]).toEqual([['OTHER'], 1, 1]);
    expect(LANGS.map((l) => translate(l, 'dlg.openCancel', 'x'))).toEqual(['Cancel opening x?', 'Cancelar a abertura de x?', '¿Cancelar la apertura de x?']);
    expect(LANGS.map((l) => translate(l, 'status.openCancelled', 'x'))).toEqual(['Opening cancelled: x', 'Abertura cancelada: x', 'Apertura cancelada: x']);
  });

  // 1.5.1: once Go switched to the new file there is nothing left to cancel: no Cancel, and Esc asks nothing, while the
  // screen still reads the rest of the file
  it('drops Cancel once the opened file is switched in; Esc asks nothing', async () => {
    let named;
    const SwitchDatabase = vi.fn(async () => {});
    const DatabaseName = vi.fn(() => new Promise((resolve) => (named = resolve)));
    global.window = Object.assign(window, { go: { main: { App: { ...bridge, SwitchDatabase, DatabaseName } } } });
    render(<App />);
    openDefault();
    await waitFor(() => expect(DatabaseName).toHaveBeenCalled());
    expect(SwitchDatabase).toHaveBeenCalled();
    expect(screen.queryByRole('button', { name: 'Cancel' })).toBeNull();
    fireEvent.keyDown(window, { key: 'Escape' });
    await act(async () => {});
    expect(screen.queryByRole('dialog')).toBeNull();
    await act(async () => named('sample.duckdb'));
    await screen.findByText('Alpha');
  });

  // REVISAO7 F (1.5.1): the Esc question of an opening goes away once the opened file is being switched in (nothing
  // left to cancel), while the switch still runs; no cancel is sent
  it('takes the Esc question away when the opened file is switched in', async () => {
    let finish;
    const LoadDatabase = vi.fn(() => new Promise((yes) => (finish = yes)));
    const SwitchDatabase = vi.fn(() => new Promise(() => {}));
    const CancelJob = vi.fn(async () => {});
    global.window = Object.assign(window, { go: { main: { App: { ...bridge, LoadDatabase, SwitchDatabase, CancelJob } } } });
    render(<App />);
    fireEvent.change(screen.getByLabelText(en('top.path')), { target: { value: 'C:\\db\\DB3.accdb' } });
    fireEvent.keyDown(screen.getByLabelText(en('top.path')), { key: 'Enter' });
    await waitFor(() => expect(screen.getByRole('status').textContent).toBe('Opening: DB3.accdb'));
    fireEvent.keyDown(window, { key: 'Escape' });
    await screen.findByRole('dialog', { name: 'Open database' });
    await act(async () => finish(tables));
    await waitFor(() => expect(SwitchDatabase).toHaveBeenCalled());
    await waitFor(() => expect(screen.queryByRole('dialog')).toBeNull());
    expect(CancelJob).not.toHaveBeenCalled();
  });

  // dialog standard 1.4.1 (GO-A7, GO-A8, decisions 11, 14): the Preferences of the tab at least 340 px and Settings >
  // Preferences at least 460, both growing with their content (no fixed 460), the second one the same size on either
  // page (both pages in one cell, the other one hidden); its pages as the app's tabs (underlined, not the segmented
  // bar); an x that cancels
  it('sizes the two Preferences windows by their content, one size for both pages, with an x', async () => {
    const SetTermPrefs = vi.fn(async () => {});
    global.window = Object.assign(window, { go: { main: { App: { ...bridge, SetTermPrefs } } } });
    render(<App />);
    openDefault();
    await screen.findByText('Alpha');
    fireEvent.click(screen.getByRole('tab', { name: 'Advanced Search' }));
    fireEvent.click(screen.getByRole('button', { name: 'Preferences...' }));
    let dialog = screen.getByRole('dialog', { name: 'Preferences for this search' });
    expect(dialog.className).toBe('about prefs');
    // owner 14/12: what each matching does, as the tip of both options (as in Python, Rust and Zig)
    expect(within(dialog).getByRole('radio', { name: 'Contains' }).closest('label').title).toBe(translate('en', 'terms.matchTip'));
    fireEvent.click(within(dialog).getByRole('radio', { name: 'Contains' }));
    fireEvent.click(within(dialog).getByRole('button', { name: 'Close' })); // the x = Cancel: nothing changes
    expect(screen.queryByRole('dialog')).not.toBeInTheDocument();
    fireEvent.click(screen.getByRole('button', { name: 'Preferences...' }));
    expect(within(screen.getByRole('dialog')).getByRole('radio', { name: 'Exact' })).toBeChecked();
    fireEvent.keyDown(window, { key: 'Escape' });
    pick('Settings', 'Preferences...');
    dialog = screen.getByRole('dialog', { name: 'Preferences' });
    expect(dialog.className).toBe('about prefs settings');
    expect(within(dialog).getByRole('tablist').className).toBe('view-tabs'); // the app's tabs
    // both pages in the same cell: the window keeps its size when the tab changes; the other page is hidden
    const pages = [...dialog.querySelectorAll('.pref-pages > .pref-page')];
    expect(pages).toHaveLength(2);
    expect(pages.map((p) => p.style.visibility)).toEqual(['hidden', '']); // opened from the Advanced Search tab
    fireEvent.click(within(dialog).getByRole('tab', { name: 'General' }));
    expect(pages.map((p) => p.style.visibility)).toEqual(['', 'hidden']);
    expect(within(dialog).queryByRole('checkbox', { name: 'Ignore blank lines' })).toBeNull(); // hidden page: out of reach
    fireEvent.click(within(dialog).getByRole('button', { name: 'Close' }));
    expect(SetTermPrefs).not.toHaveBeenCalled();
    const css = readCss().replace(/\r\n/g, '\n').replace(/\/\*[\s\S]*?\*\//g, '');
    const rule = (sel) => css.match(new RegExp(`(?:^|\\n)${sel.replace(/[.*>]/g, '\\$&')} \\{([^}]*)\\}`))?.[1] ?? '';
    expect(rule('.prefs')).toMatch(/min-width: min\(340px, 100%\);/);
    expect(rule('.prefs.settings')).toMatch(/min-width: min\(460px, 100%\);/);
    expect(rule('.prefs') + rule('.prefs.settings')).not.toMatch(/(^|[^-])width:/);
    expect(rule('.pref-pages > .pref-page')).toMatch(/grid-area: 1 \/ 1;/);
  });

  // dialog standard 1.4.1 (GO-D3, GO-A9, GO-A10, decision 11): About, Columns and the display warning close by their
  // button, their x, Enter and Esc, never by a click outside (as Python); in Columns Enter closes from a box too, and
  // unchecking the last visible column checks it again (it was a disabled box)
  it('closes About, Columns and the display warning by button, x, Enter or Esc, not by a click outside', async () => {
    const GetAppInfo = vi.fn(async () => ({ version: '1.5.0', go: '1', wails: '2', duckdb: '3' }));
    const display = { text: 'X11 unavailable; using Wayland.', missing: 'X server not set (DISPLAY)', distro: 'Debian', command: '', help: 'https://x' };
    global.window = Object.assign(window, { go: { main: { App: { ...bridge, GetAppInfo, GetBootstrap: vi.fn(async () => ({ display })) } } } });
    render(<App />);
    const x = (d) => d.querySelector('.dialog-x');
    let dialog = await screen.findByRole('alertdialog', { name: 'Display mode' });
    fireEvent.click(x(dialog));
    expect(dialog).not.toBeInTheDocument();
    fireEvent.click(screen.getByRole('button', { name: 'Help' }));
    fireEvent.click(screen.getByRole('menuitem', { name: 'About mdb2sql' }));
    dialog = await screen.findByRole('dialog', { name: 'About mdb2sql' });
    fireEvent.click(dialog.closest('.backdrop')); // a click outside the box
    expect(dialog).toBeInTheDocument();
    fireEvent.click(x(dialog));
    expect(dialog).not.toBeInTheDocument();
    openDefault();
    await screen.findByText('Alpha');
    fireEvent.click(screen.getByRole('button', { name: 'Columns' }));
    dialog = screen.getByRole('dialog', { name: 'Columns of RANGER_SOACCU' });
    fireEvent.click(dialog.closest('.backdrop'));
    expect(dialog).toBeInTheDocument();
    fireEvent.click(screen.getByRole('button', { name: 'Hide all' })); // ID stays: the last visible column
    const id = within(dialog).getByRole('checkbox', { name: 'ID' });
    expect(id).not.toBeDisabled();
    fireEvent.click(id);
    expect(id).toBeChecked();
    expect(screen.getByRole('columnheader', { name: 'ID' })).toBeInTheDocument();
    fireEvent.keyDown(id, { key: 'Enter' }); // Enter on a box = Close
    expect(dialog).not.toBeInTheDocument();
    fireEvent.click(screen.getByRole('button', { name: 'Columns' }));
    fireEvent.click(x(screen.getByRole('dialog', { name: 'Columns of RANGER_SOACCU' })));
    expect(screen.queryByRole('dialog')).not.toBeInTheDocument();
  });

  // dialog standard 1.4.1 (decisions 1-3, GO-D1, GO-A6, GO-A14): every button of a dialog as wide as the longest text of
  // the dialog in the 3 languages or the common width of the top bar, whichever is larger (text + 32, 29 px high); no
  // accent color in a dialog, the default button shown by its focus; the content 20 px from the 4 edges (decision 15)
  it('sizes every dialog button by its texts in 3 languages and the top bar, with no accent color', async () => {
    let finish;
    const ExportTable = vi.fn(() => new Promise((resolve) => (finish = resolve)));
    const GetAppInfo = vi.fn(async () => ({ version: '1.5.0', go: '1', wails: '2', duckdb: '3' }));
    const w = { text: 'X11 unavailable; using Wayland.', missing: 'X server not set (DISPLAY)', distro: 'Debian', command: 'sudo apt install xwayland', help: 'https://x' };
    global.window = Object.assign(window, { go: { main: { App: { ...bridge, ExportTable, GetAppInfo, GetBootstrap: vi.fn(async () => ({ display: w })) } } } });
    render(<App />);
    const of = (keys) => [...new Set([...LANGS.flatMap((l) => keys.map((k) => translate(l, k))), ...SAME_BUTTONS])];
    const sizedBy = (b) => [...b.querySelectorAll('.sized > .ghost')].map((g) => g.textContent);
    // the display warning: Copy and OK of one size (they were each the width of their own text)
    const warn = await screen.findByRole('alertdialog', { name: 'Display mode' });
    const display = of(['display.copy', 'display.ok']);
    expect(sizedBy(within(warn).getByRole('button', { name: 'Copy' }))).toEqual(display);
    expect(sizedBy(within(warn).getByRole('button', { name: 'OK' }))).toEqual(display);
    expect(warn.querySelector('button.primary')).toBeNull();
    fireEvent.keyDown(window, { key: 'Escape' });
    // About: Close sized, no accent
    fireEvent.click(screen.getByRole('button', { name: 'Help' }));
    fireEvent.click(screen.getByRole('menuitem', { name: 'About mdb2sql' }));
    const about = await screen.findByRole('dialog', { name: 'About mdb2sql' });
    expect(sizedBy(closeButton(about))).toEqual(of(['about.close']));
    expect(about.querySelector('button.primary')).toBeNull();
    fireEvent.keyDown(window, { key: 'Escape' });
    // the progress window: Cancel sized (the one of an export: a file opening has no window, decision 5)
    fireEvent.change(screen.getByLabelText(en('top.path')), { target: { value: 'C:\\db\\x.duckdb' } });
    fireEvent.keyDown(screen.getByLabelText(en('top.path')), { key: 'Enter' });
    await screen.findByText('Alpha');
    pick('Export...', 'Current table', 'CSV...');
    const progress = await screen.findByRole('dialog', { name: 'Export' });
    expect(sizedBy(within(progress).getByRole('button', { name: 'Cancel' }))).toEqual(of(['job.cancel']));
    await act(async () => finish(wrote('C:\\out\\t.csv')));
    // Columns and Settings > Preferences...: no accent on Close / OK
    fireEvent.click(screen.getByRole('button', { name: 'Columns' }));
    const cols = screen.getByRole('dialog', { name: /Columns of/ });
    expect(sizedBy(closeButton(cols))).toEqual(of(['cols.showAll', 'cols.hideAll', 'cols.close']));
    expect(cols.querySelector('button.primary')).toBeNull();
    fireEvent.keyDown(window, { key: 'Escape' });
    pick('Settings', 'Preferences...');
    const prefs = screen.getByRole('dialog', { name: 'Preferences' });
    expect(sizedBy(within(prefs).getByRole('button', { name: 'OK' }))).toEqual(of(['display.ok', 'job.cancel']));
    expect(prefs.querySelector('button.primary')).toBeNull();
    // every sized button: text + 32 (15 px each side + the border); the focus of a dialog button shows from the start
    const css = readCss().replace(/\r\n/g, '\n').replace(/\/\*[\s\S]*?\*\//g, '');
    const rule = (sel) => css.match(new RegExp(`(?:^|\\n)${sel.replace(/[.*()[\]]/g, '\\$&')} \\{([^}]*)\\}`))?.[1] ?? '';
    expect(rule('button:has(> .sized)')).toMatch(/padding-left: 15px;\s+padding-right: 15px;/);
    expect(rule(".backdrop button:not([role='tab'], .dialog-x):focus")).toMatch(/outline: none;\s+border-color: var\(--muted\);/); // owner 14/12: no ring, its own border stronger
    expect(rule('.about')).toMatch(/--dialog-edge: 20px;[^]*padding: var\(--dialog-edge\);/); // decision 15: 20 px from each edge, the buttons in the corner at 20 and 20
  });

  // owner: every dialog has a visible OK/Close button; Enter = default, Esc = close
  it('gives every dialog a close button, Enter for the default and Esc to close', async () => {
    const GetAppInfo = vi.fn(async () => ({ version: '1.3.0', go: '1', wails: '2', duckdb: '3' }));
    const display = { text: 'X11 unavailable; using Wayland.', missing: 'X server not set (DISPLAY)', distro: 'Debian', command: '', help: 'https://x' };
    global.window = Object.assign(window, { go: { main: { App: { ...bridge, GetAppInfo, GetBootstrap: vi.fn(async () => ({ display })) } } } });
    render(<App />);
    const warn = await screen.findByRole('alertdialog', { name: 'Display mode' });
    expect(screen.getByRole('button', { name: 'OK' })).toHaveFocus();
    fireEvent.keyDown(window, { key: 'Escape' });
    expect(warn).not.toBeInTheDocument();

    fireEvent.click(screen.getByRole('button', { name: 'Help' }));
    fireEvent.click(screen.getByRole('menuitem', { name: 'About mdb2sql' }));
    await screen.findByRole('dialog', { name: /mdb2sql/ });
    expect(closeButton()).toHaveFocus();
    fireEvent.keyDown(window, { key: 'Escape' });
    await waitFor(() => expect(screen.queryByRole('dialog')).not.toBeInTheDocument());

    openDefault();
    await screen.findByText('Alpha');
    fireEvent.click(screen.getByRole('button', { name: 'Columns' }));
    expect(closeButton()).toBeInTheDocument();
    fireEvent.keyDown(screen.getByLabelText('Filter columns'), { key: 'Enter' });
    expect(screen.queryByRole('dialog')).not.toBeInTheDocument();
    fireEvent.click(screen.getByRole('button', { name: 'Columns' }));
    fireEvent.keyDown(window, { key: 'Escape' });
    expect(screen.queryByRole('dialog')).not.toBeInTheDocument();
  });

  it('keeps the theme in Settings > Theme and saves the choice', async () => {
    const SetTheme = vi.fn(async () => {});
    const GetBootstrap = vi.fn(async () => ({ theme: 'light' }));
    global.window = Object.assign(window, { go: { main: { App: { ...bridge, SetTheme, GetBootstrap } } } });
    render(<App />);
    await waitFor(() => expect(document.documentElement.dataset.theme).toBe('light'));
    expect(screen.queryByRole('combobox', { name: /Theme/ })).not.toBeInTheDocument();

    fireEvent.click(screen.getByRole('button', { name: 'Settings' }));
    fireEvent.mouseEnter(item('Theme'));
    expect(screen.getByRole('menuitemradio', { name: /Light/ })).toHaveAttribute('aria-checked', 'true');
    fireEvent.click(screen.getByRole('menuitemradio', { name: /Dark/ }));

    expect(SetTheme).toHaveBeenCalledWith('dark');
    expect(document.documentElement.dataset.theme).toBe('dark');
  });

  // the startup file was opened by the first render, whose texts were English: pt-BR got "Loaded: ... (2 tables)"
  it('speaks the saved language when it opens the file of the command line', async () => {
    const GetBootstrap = vi.fn(async () => ({ startupPath: 'C:\\data\\DB4.sqlite', language: 'pt-BR' }));
    global.window = Object.assign(window, { go: { main: { App: { ...bridge, GetBootstrap } } } });
    document.documentElement.lang = 'pt-BR'; // index.html: the first paint is already pt-BR, no English (item 8)
    render(<App />);
    expect(screen.getAllByText(translate('pt-BR', 'status.none')).length).toBeGreaterThan(0);
    expect(await screen.findByText('Aberto: DB4.sqlite (2 tabelas)')).toBeInTheDocument();
  });

  // standard item 2: "Aberto: {name} ({n} tabelas)", the verb of Python and Zig, with the right plural
  it('says Aberto with the file name and the table count, singular for one table', async () => {
    const LoadDatabase = vi.fn(async () => ['ONLY']);
    global.window = Object.assign(window, { go: { main: { App: { ...bridge, LoadDatabase, GetBootstrap: vi.fn(async () => ({ language: 'pt-BR' })) } } } });
    render(<App />);
    expect(await screen.findAllByText('Nenhum banco aberto')).toHaveLength(2);
    openDefault();
    expect(await screen.findByText('Aberto: sample.duckdb (1 tabela)')).toBeInTheDocument();
    expect(translate('en', 'status.loaded', 'x.mdb', 2)).toBe('Loaded: x.mdb (2 tables)');
    expect(translateN('es', 'status.loaded', 1, 'x.mdb', 1)).toBe('Abierto: x.mdb (1 tabla)');
    expect(translateN('es', 'status.loaded', 0, 'x.mdb', 0)).toBe('Abierto: x.mdb (0 tablas)');
  });

  it('switches the language from Settings > Language without restarting and saves it', async () => {
    const SetLanguage = vi.fn(async () => {});
    const GetBootstrap = vi.fn(async () => ({ language: 'es' }));
    global.window = Object.assign(window, { go: { main: { App: { ...bridge, SetLanguage, GetBootstrap } } } });
    render(<App />);
    expect(await screen.findByRole('button', { name: 'Archivo' })).toBeInTheDocument(); // saved language
    expect(screen.getAllByText('Ninguna base de datos abierta')).toHaveLength(2);

    pick('Configuración', 'Idioma', 'Português (Brasil)');
    expect(SetLanguage).toHaveBeenCalledWith('pt-BR');
    expect(screen.getByRole('button', { name: 'Arquivo' })).toBeInTheDocument();
    expect(screen.getByRole('button', { name: 'Exibir' })).toBeInTheDocument();
    pick('Configurações', 'Idioma', 'English');
    expect(screen.getByRole('button', { name: 'File' })).toBeInTheDocument();
  });

  // owner 31/12: a fourth column with the position in the primary key, empty for the other columns (also with Show NULL on); a table
  // without a key has three
  it('shows the primary key in the Schema only when the table has one', async () => {
    const GetTableSchema = vi.fn(async (table) => ['ID', 'NAME', 'SUB'].map((name, i) => ({ name, type: 'TEXT', null: 'YES', key: table === 'RANGER_SOACCU' ? [2, 0, 1][i] : 0 })));
    global.window = Object.assign(window, { go: { main: { App: { ...bridge, GetTableSchema, GetBootstrap: vi.fn(async () => ({ showNull: true })) } } } });
    render(<App />);
    openDefault();
    await screen.findByText('Alpha');
    fireEvent.click(screen.getByRole('tab', { name: 'Schema' }));
    const grid = () => [...document.querySelectorAll('table.schema tr')].map((tr) => [...tr.cells].slice(1).map((c) => c.textContent));
    expect(grid()).toEqual([['Column', 'Type', 'Nullable', 'Primary key'], ['ID', 'TEXT', 'Yes', '2'], ['NAME', 'TEXT', 'Yes', ''], ['SUB', 'TEXT', 'Yes', '1']]);
    fireEvent.click(screen.getByRole('button', { name: 'RANGER_SOGEN' }));
    await waitFor(() => expect(grid()[0]).toEqual(['Column', 'Type', 'Nullable']));
    expect(LANGS.map((l) => translate(l, 'schema.key'))).toEqual(['Primary key', 'Chave primária', 'Clave primaria']);
  });

  it('keeps the session messages in View > Log, selectable, with Copy all; the status bar copies on right-click', async () => {
    const ClipboardSetText = vi.fn(async () => true);
    let goLog;
    const EventsOn = vi.fn((name, cb) => {
      if (name === 'log') goLog = cb;
      return () => {};
    });
    global.window = Object.assign(window, { runtime: { ClipboardSetText, EventsOn } });
    render(<App />);
    openDefault();
    await screen.findByText('Alpha');
    goLog('DB4.accdb converted to SQLite with mdbtools in 12s');

    fireEvent.click(screen.getByRole('button', { name: 'View' }));
    fireEvent.click(screen.getByRole('menuitemcheckbox', { name: /Log/ }));
    const log = screen.getByRole('textbox', { name: 'Log' });
    expect(log).toHaveAttribute('readonly');
    expect(log.value).toMatch(/^\d\d:\d\d:\d\d {2}Loaded: sample\.duckdb \(2 tables\)$/m);
    expect(log.value).toMatch(/converted to SQLite with mdbtools in 12s$/m);
    fireEvent.click(screen.getByRole('button', { name: 'Copy all' }));
    await waitFor(() => expect(ClipboardSetText).toHaveBeenLastCalledWith(log.value.replace(/\n/g, '\r\n')));
    // 14/12: a render without a new line leaves the scroll where the user put it; a new line goes to the bottom
    Object.defineProperty(log, 'scrollHeight', { configurable: true, value: 500 });
    log.scrollTop = 120; fireEvent.change(screen.getByLabelText('Search the table'), { target: { value: 'x' } });
    expect(log.scrollTop).toBe(120);
    goLog('another line'); await waitFor(() => expect(log.scrollTop).toBe(500));

    fireEvent.contextMenu(screen.getByRole('status'));
    fireEvent.click(screen.getByRole('menuitem', { name: 'Copy' }));
    await waitFor(() => expect(ClipboardSetText).toHaveBeenLastCalledWith(screen.getByRole('status').textContent));

    // 1.5.3: the arrow is in the Log title and in the status bar (open: both collapse), as Rust
    expect(screen.getAllByRole('button', { name: 'Collapse the log' }).map((b) => b.getAttribute('aria-expanded'))).toEqual(['true', 'true']);
    fireEvent.click(screen.getAllByRole('button', { name: 'Collapse the log' })[0]);
    expect(screen.queryByRole('textbox', { name: 'Log' })).not.toBeInTheDocument();
    expect(logLine('x', new Date(2026, 0, 2, 3, 4, 5))).toBe('03:04:05  x');
  });

  // owner 31/12: Clear at the right of Copy all erases the text of the Log and nothing else: the status bar keeps its line and
  // what comes next is written and, with the Log closed, counted as unread
  it('clears the text of the Log', async () => {
    const RunQuery = vi.fn(async () => {
      throw new Error(ENGINE_ERROR);
    });
    global.window = Object.assign(window, { go: { main: { App: { ...bridge, RunQuery } } } });
    render(<App />);
    openDefault();
    await screen.findByText('Alpha');
    pick('View', 'Log');
    const [log, line, buttons] = [screen.getByRole('textbox', { name: 'Log' }), screen.getByRole('status').textContent, [...document.querySelectorAll('.log-actions button')]];
    expect([log.value, buttons.map((b) => [b.textContent, b.disabled])]).toEqual([expect.stringContaining(line), [['Copy all', false], ['Clear', false]]]);
    fireEvent.click(buttons[1]);
    expect([log.value, buttons.map((b) => b.disabled), screen.getByRole('status').textContent]).toEqual(['', [true, true], line]);
    pick('View', 'Log');
    fireEvent.click(screen.getByRole('tab', { name: 'SQL' }));
    fireEvent.change(screen.getByLabelText('SQL'), { target: { value: 'selec 1' } });
    fireEvent.click(screen.getByRole('button', { name: 'Run' }));
    expect((await screen.findByTitle('1 unread error or warning')).textContent).toBe('1');
    pick('View', 'Log');
    expect(screen.getByRole('textbox', { name: 'Log' }).value).toMatch(/^\d\d:\d\d:\d\d {2}Parser Error/);
    expect(LANGS.map((l) => translate(l, 'terms.clear'))).toEqual(['Clear', 'Limpar', 'Limpiar']);
  });

  // owner's "Painel de Log": collapsed when the app opens (standard 18d); arrow and View > Log (no Ctrl+L); collapsed, the
  // status bar shows the last unread error (then warning) with a counter, and a click on it expands the log
  it('collapses and expands the log and shows the last unread error in the status bar', async () => {
    const RunQuery = vi.fn(async () => {
      throw new Error(ENGINE_ERROR);
    });
    global.window = Object.assign(window, { go: { main: { App: { ...bridge, RunQuery } } } });
    render(<App />);
    expect(screen.queryByRole('textbox', { name: 'Log' })).not.toBeInTheDocument(); // collapsed by default
    openDefault();
    await screen.findByText('Alpha');
    fireEvent.click(screen.getByRole('tab', { name: 'SQL' }));
    fireEvent.change(screen.getByLabelText('SQL'), { target: { value: 'select * from t' } });
    fireEvent.click(screen.getByRole('button', { name: 'Run' }));
    await waitFor(() => expect(screen.getByRole('status').className).toContain('error'));
    // one translated line in the status bar; the engine's full text (LINE 1, caret) only in the log
    expect(screen.getByRole('status').textContent).toBe('SQL query error: syntax error at or near "selec"');
    expect(screen.getByTitle('1 unread error or warning').textContent).toBe('1');

    // a later action does not hide the unread error while the log is collapsed
    fireEvent.click(screen.getByRole('tab', { name: 'Data' }));
    expect(screen.getByRole('status').textContent).toMatch(/syntax error/);

    fireEvent.click(screen.getByRole('status')); // click: expands, the error counts as read
    expect(screen.getByRole('textbox', { name: 'Log' }).value).toContain(ENGINE_ERROR);
    expect(screen.queryByTitle(/unread/)).not.toBeInTheDocument();
    expect(screen.getByRole('textbox', { name: 'Log' }).style.height).toMatch(/px$/);

    pick('View', 'Log'); // View > Log collapses
    expect(screen.queryByRole('textbox', { name: 'Log' })).not.toBeInTheDocument();
    fireEvent.click(screen.getByRole('button', { name: 'Show the log' })); // the status bar arrow expands
    expect(screen.getByRole('textbox', { name: 'Log' })).toBeInTheDocument();

    expect(clampLogHeight(10, 800)).toBe(LOG_MIN); // at least 3 lines
    expect(clampLogHeight(500, 800)).toBe(200); // at most 25% of the window
    expect(clampLogHeight(80, 800)).toBe(80);
    // 1.5.3: the column, table list and Log borders share dragFrom: the distance on each move, the end once on release
    const moves = [];
    let ends = 0;
    dragFrom({ clientX: 10, clientY: 50, preventDefault() {} }, (dx, dy) => moves.push([dx, dy]), () => (ends += 1));
    fireEvent.mouseMove(window, { clientX: 14, clientY: 40, buttons: 1 });
    fireEvent.mouseUp(window);
    fireEvent.mouseMove(window, { clientX: 30, clientY: 0, buttons: 1 }); // after the release: nothing
    expect([moves, ends]).toEqual([[[4, -10]], 1]);
    // released outside the window (no mouseup): the first move without the button ends it
    dragFrom({ clientX: 0, clientY: 0, preventDefault() {} }, (dx, dy) => moves.push([dx, dy]), () => (ends += 1));
    fireEvent.mouseMove(window, { clientX: 5, clientY: 5 });
    fireEvent.mouseMove(window, { clientX: 9, clientY: 9, buttons: 1 });
    expect([moves.length, ends]).toEqual([1, 2]);
    const entries = [
      { line: '', text: 'w', level: 'warn' }, { line: '', text: 'e', level: 'error' },
      { line: '', text: 'ok', level: 'info' },
    ];
    expect(statusLine(entries, 0, 'ok', '')).toEqual({ text: 'e', level: 'error', unread: 2 });
    expect(statusLine(entries, 2, 'ok', '')).toEqual({ text: 'ok', level: 'info', unread: 0 });
    expect(statusLine(entries.slice(0, 1), 0, 'ok', '')).toEqual({ text: 'w', level: 'warn', unread: 1 });
    // the status bar without the engine's error kind, as the Python (audit 1.5.1); the log keeps the whole text
    expect(statusSummary('Could not open the file: Invalid Error: no such table: main.gone\nmore')).toBe('Could not open the file: no such table: main.gone');
    // 1.5.2: a kind with an all-caps or lowercase word leaves too, as Tauri
    expect(statusSummary('Export failed: IO Error: disk full')).toBe('Export failed: disk full');
    expect(statusSummary('Error: Out of Range Error: too big')).toBe('Error: too big');
    // 1.5.2: the whole error stays as the tip of the bar after it is read (log opened, or closed again)
    const read = [{ line: '', text: 'short', level: 'error', tip: 'short\nwhole' }];
    expect(statusLine(read, 1, 'ok', 'short')).toEqual({ text: 'short', tip: 'short\nwhole', level: 'error', unread: 0 });
    expect(statusLine(read, 1, 'ok', '').tip).toBeUndefined();
  });

  // standard item 16: the SQL field starts empty with the hint; a query that runs fine takes the earlier error off the
  // status bar, and an error clears the old grid
  it('starts the SQL field empty and clears the earlier SQL error after a good query', async () => {
    const RunQuery = vi.fn(async (q) => {
      if (q === 'bad') throw new Error(ENGINE_ERROR);
      return { columns: ['n'], rows: [{ n: 'good' }], more: false };
    });
    global.window = Object.assign(window, { go: { main: { App: { ...bridge, RunQuery } } } });
    render(<App />);
    openDefault();
    await screen.findByText('Alpha');
    fireEvent.click(screen.getByRole('tab', { name: 'SQL' }));
    const field = screen.getByLabelText('SQL');
    expect(field).toHaveValue('');
    expect(field).toHaveAttribute('placeholder', 'SELECT * FROM ...');
    const run = (q) => {
      fireEvent.change(field, { target: { value: q } });
      fireEvent.keyDown(field, { key: 'Enter', ctrlKey: true });
    };
    run('ok');
    expect(await screen.findByText('good')).toBeInTheDocument();
    run('bad');
    await waitFor(() => expect(screen.getByRole('status').textContent).toBe('SQL query error: syntax error at or near "selec"'));
    expect(screen.queryByText('good')).not.toBeInTheDocument(); // the old grid is gone
    expect(screen.getByTitle('1 unread error or warning')).toBeInTheDocument();
    run('ok');
    expect(await screen.findByText('good')).toBeInTheDocument();
    await waitFor(() => expect(screen.getByRole('status').className).not.toContain('error'));
    expect(screen.getByRole('status').textContent).toBe('Loaded: sample.duckdb (2 tables)');
    expect(screen.queryByTitle(/unread/)).not.toBeInTheDocument();
  });

  // review 1.4.1 (found in Tauri; standard item 16): a command the SQL tab refuses (Go: the tab only reads) is a SQL
  // error as any other: in the status bar, unread, until a query runs fine; then it leaves and is not unread
  it('takes a refused command off the status bar after a good query, as any SQL error', async () => {
    const refused = translate('en', 'err.sqlReadOnly'); // Go's text (the same catalogs)
    const RunQuery = vi.fn(async (q) => {
      if (q.startsWith('DELETE')) throw refused; // Wails rejects with the text of Go's error
      return { columns: ['n'], rows: [{ n: 'good' }], more: false };
    });
    global.window = Object.assign(window, { go: { main: { App: { ...bridge, RunQuery } } } });
    render(<App />);
    openDefault();
    await screen.findByText('Alpha');
    fireEvent.click(screen.getByRole('tab', { name: 'SQL' }));
    const field = screen.getByLabelText('SQL');
    const run = (q) => {
      fireEvent.change(field, { target: { value: q } });
      fireEvent.keyDown(field, { key: 'Enter', ctrlKey: true });
    };
    run('DELETE FROM t');
    await waitFor(() => expect(screen.getByRole('status').className).toContain('error'));
    expect(screen.getByRole('status').textContent).toBe(refused); // as is, without "SQL query error:" (Python, Tauri)
    expect(screen.getByTitle('1 unread error or warning')).toBeInTheDocument();
    run('select 1');
    expect(await screen.findByText('good')).toBeInTheDocument();
    await waitFor(() => expect(screen.getByRole('status').className).not.toContain('error'));
    expect(screen.getByRole('status').textContent).toBe('Loaded: sample.duckdb (2 tables)');
    expect(screen.queryByTitle(/unread/)).not.toBeInTheDocument();
  });

  // standard 18d: the Log is collapsed when the app opens, also if an older version left it expanded
  it('opens with the log collapsed', async () => {
    const GetLogOpen = vi.fn(async () => true); // what an older Go would still answer
    global.window = Object.assign(window, { go: { main: { App: { ...bridge, GetLogOpen } } } });
    render(<App />);
    openDefault();
    await screen.findByText('Alpha');
    expect(screen.queryByRole('textbox', { name: 'Log' })).not.toBeInTheDocument();
    expect(GetLogOpen).not.toHaveBeenCalled();
  });

  // 1.5.1 (D1): File > Open starts in the folder of Settings > Preferences (Downloads when none was chosen), no longer in
  // the last folder used
  it('Settings > Preferences shows the default folder of Open; Choose... fills it and OK saves it', async () => {
    const OpenDir = vi.fn(async () => 'C:\\Users\\u\\Downloads');
    const ChooseFolder = vi.fn(async () => 'D:\\bancos');
    const SetDefaultDir = vi.fn(async (dir) => dir);
    global.window = Object.assign(window, { go: { main: { App: { ...bridge, OpenDir, ChooseFolder, SetDefaultDir } } } });
    render(<App />);
    await act(async () => {});
    pick('Settings', 'Preferences...');
    const dialog = within(screen.getByRole('dialog', { name: 'Preferences' }));
    const field = dialog.getByRole('textbox', { name: 'Default folder to open databases' });
    expect(field).toHaveValue('C:\\Users\\u\\Downloads');
    fireEvent.click(dialog.getByRole('button', { name: 'Choose...' }));
    await waitFor(() => expect(field).toHaveValue('D:\\bancos'));
    expect(ChooseFolder).toHaveBeenCalledWith('C:\\Users\\u\\Downloads');
    fireEvent.click(dialog.getByRole('button', { name: 'OK' }));
    expect(SetDefaultDir).toHaveBeenCalledWith('D:\\bancos');
  });

  it('leaves NULL cells empty by default; Settings > Show NULL shows NULL and saves the choice', async () => {
    const SetShowNull = vi.fn(async () => {});
    const ClipboardSetText = vi.fn(async () => true);
    const GetTableData = vi.fn(async () => [{ ID: 1, NAME: null }]);
    global.window = Object.assign(window, { go: { main: { App: { ...bridge, GetTableData, SetShowNull } } }, runtime: { ClipboardSetText } });
    render(<App />);
    openDefault();
    await screen.findByRole('cell', { name: '1' });
    expect(screen.queryByText('NULL')).not.toBeInTheDocument();

    fireEvent.click(screen.getByRole('button', { name: 'Settings' }));
    expect(screen.getByRole('menuitemcheckbox', { name: /Show NULL/ })).toHaveAttribute('aria-checked', 'false');
    fireEvent.click(screen.getByRole('menuitemcheckbox', { name: /Show NULL/ }));
    expect(SetShowNull).toHaveBeenCalledWith(true);
    const cell = screen.getByText('NULL');
    fireEvent.contextMenu(cell);
    fireEvent.click(screen.getByRole('menuitem', { name: /Copy value/ }));
    await waitFor(() => expect(ClipboardSetText).toHaveBeenLastCalledWith('')); // display only: copy keeps the real value
    expect(gridText(null, '')).toBe('');
    expect(gridText(0, 'NULL')).toBe('0');
  });

  it('starts with NULL shown when Show NULL was left on', async () => {
    const GetTableData = vi.fn(async () => [{ ID: 1, NAME: null }]);
    global.window = Object.assign(window, { go: { main: { App: { ...bridge, GetTableData, GetBootstrap: vi.fn(async () => ({ showNull: true })) } } } });
    render(<App />);
    openDefault();
    expect(await screen.findByText('NULL')).toBeInTheDocument();
  });

  it('right-aligns numeric columns, header included', async () => {
    render(<App />);
    openDefault();
    await screen.findByText('Alpha');
    expect(screen.getByRole('columnheader', { name: 'ID' }).className).toBe('num');
    expect(screen.getByRole('columnheader', { name: 'NAME' }).className).toBe('');
    expect(screen.getByRole('cell', { name: '2' }).className).toBe('num');
  });

  // 1.5.1: a DECIMAL comes from Go as text with its scale ("1.50", as the other three show it) and is still a number:
  // at the right, in the Data grid (by the type of the column) and in a SQL result (Go names its DECIMAL columns)
  it('keeps a DECIMAL column at the right, shown with its scale', async () => {
    const GetTableSchema = vi.fn(async () => [{ name: 'ID', type: 'DECIMAL(5,2)', null: 'NO' }, { name: 'NAME', type: 'TEXT', null: 'YES' }]);
    const GetTableData = vi.fn(async () => [{ ID: '1.50', NAME: 'x' }]);
    const RunQuery = vi.fn(async () => ({ columns: ['m', 's'], rows: [{ m: '2.50', s: '2.50' }], more: false, decimal: ['m'] }));
    global.window = Object.assign(window, { go: { main: { App: { ...bridge, GetTableSchema, GetTableData, RunQuery } } } });
    render(<App />);
    openDefault();
    const cell = await screen.findByRole('cell', { name: '1.50' });
    expect([cell.className, screen.getByRole('columnheader', { name: 'ID' }).className, screen.getByRole('cell', { name: 'x' }).className]).toEqual(['num', 'num', '']);
    // its filter chip shows the number without quotes, as before 1.5.1 (it read ID = '1.50' once it came as text)
    fireEvent.contextMenu(cell);
    fireEvent.click(screen.getByRole('menuitem', { name: 'Filter by this value' }));
    expect(await screen.findByText('Filter: ID = 1.50')).toBeInTheDocument();
    fireEvent.click(screen.getByRole('tab', { name: 'SQL' }));
    fireEvent.change(screen.getByLabelText('SQL'), { target: { value: 'select 1' } });
    fireEvent.click(screen.getByRole('button', { name: 'Run' }));
    const cells = await screen.findAllByRole('cell', { name: '2.50' });
    expect(cells.map((c) => c.className)).toEqual(['num', '']);
    expect(['m', 's'].map((name) => screen.getByRole('columnheader', { name }).className)).toEqual(['num', '']);
  });

  // standard item 28: every button has a menu item; the menu tree of the standard (the same in the 4 apps), the Export
  // list also under the Export... button; pt-BR with no English
  it('has the menu tree of the standard, in English and in pt-BR', async () => {
    render(<App />);
    openDefault();
    await screen.findByText('Alpha');
    const tree = (button, name = button) => {
      fireEvent.click(screen.getAllByRole('button', { name: button })[0]); // the top bar Export... (the Advanced Search has one too)
      const items = menuTree(screen.getByRole('menu', { name }));
      fireEvent.click(screen.getAllByRole('button', { name: button })[0]);
      return items;
    };
    expect(tree('File')).toEqual(['Open... Ctrl+O', 'Open the typed path', 'Reopen F5', '--', 'Save Ctrl+S', 'Save as... Ctrl+Shift+S', 'Export ▸', '--', 'Close Ctrl+W', '--', 'Exit Ctrl+Q']);
    expect(tree('Edit')).toEqual([
      'Copy value Ctrl+C', 'Copy row', 'Copy row with header', 'Copy the whole log', '--',
      'Search Ctrl+F', 'Filter by this value', 'Clear filters', '--', 'Mark or unmark row Space', 'Unmark all rows',
    ]);
    expect(tree('View')).toEqual([
      'Data', 'Schema', 'SQL', 'Advanced Search', '--', 'Rows ▸', 'Columns', 'Search in ▸', 'Only marked rows',
      'Go to the table list', 'Favorite or unfavorite table Ctrl+D', '--', 'Run SQL Ctrl+Enter', 'Templates...', 'Search terms Enter', '--', 'Log',
    ]);
    expect(tree('Settings')).toEqual(['Theme ▸', 'Language ▸', 'Default search scope ▸', 'Term matching ▸', 'Show NULL', '--', 'Preferences...']);
    expect(tree('Help')).toEqual(['About mdb2sql']);
    const exportList = [
      'Current table ▸', 'Marked rows ▸', 'Current table schema ▸', 'Database schema ▸', 'All tables to CSV (one file per table)...',
      'SQL result ▸', 'All-tables search result (Excel)...', 'Advanced Search report ▸', '--', 'Whole database ▸', // the last one: owner 31/12
    ];
    expect(tree('Export...', 'Export')).toEqual(exportList);
    fireEvent.click(screen.getByRole('button', { name: 'File' }));
    fireEvent.mouseEnter(item('Export'));
    expect(menuTree(screen.getByRole('menu', { name: 'Export' }))).toEqual(exportList);
    fireEvent.mouseEnter(item('Current table'));
    // owner 31/12: SQLite and DuckDB for one table, the marked rows and the SQL result too, and the whole database here
    const four = ['CSV...', 'Excel (.xlsx)...', 'SQLite (.sqlite)...', 'DuckDB (.duckdb)...'];
    expect(menuTree(screen.getByRole('menu', { name: 'Current table' }))).toEqual(four);
    for (const [name, formats] of [['Current table schema', four.slice(0, 2)], ['Database schema', four.slice(0, 2)], ['Whole database', four.slice(1)]]) {
      fireEvent.mouseEnter(item(name));
      expect([name, menuTree(screen.getByRole('menu', { name }))]).toEqual([name, formats]);
    }
    expect(LANGS.map((l) => translate(l, 'export.database'))).toEqual(['Whole database', 'Banco inteiro', 'Base de datos entera']);
    fireEvent.click(screen.getByRole('button', { name: 'View' }));
    fireEvent.mouseEnter(item('Rows'));
    expect(menuTree(screen.getByRole('menu', { name: 'Rows' }))).toEqual(['50', '●100', '500', '1000', 'Fit to window']); // 1.5.4 (owner 15/12)
    fireEvent.mouseEnter(item('Search in'));
    expect(menuTree(screen.getByRole('menu', { name: 'Search in' }))).toEqual(['Current table', '●All tables']); // standard 18a
    fireEvent.click(screen.getByRole('button', { name: 'Settings' }));
    fireEvent.mouseEnter(item('Term matching'));
    expect(menuTree(screen.getByRole('menu', { name: 'Term matching' }))).toEqual(['●Exact', 'Contains']);
    fireEvent.click(screen.getByRole('button', { name: 'Settings' }));
    // labels and data only: no how-to sentences, no copyright line
    fireEvent.click(screen.getByRole('tab', { name: 'Advanced Search' }));
    const shown = document.body.textContent + [...document.querySelectorAll('[title], [placeholder]')].map((e) => e.title || e.placeholder).join(' ');
    expect(shown).not.toMatch(/copyright|press |write a|verifi|lembre|open a database|export writes/i);

    pick('Settings', 'Language', 'Português (Brasil)');
    expect(tree('Arquivo')).toEqual([
      'Abrir... Ctrl+O', 'Abrir o caminho digitado', 'Reabrir F5', '--', 'Salvar Ctrl+S', 'Salvar como... Ctrl+Shift+S', 'Exportar ▸', '--',
      'Fechar Ctrl+W', '--', 'Sair Ctrl+Q',
    ]);
    expect(tree('Editar')).toEqual([
      'Copiar valor Ctrl+C', 'Copiar linha', 'Copiar linha com cabeçalho', 'Copiar todo o Log', '--',
      'Pesquisar Ctrl+F', 'Filtrar por este valor', 'Limpar filtros', '--', 'Marcar ou desmarcar linha Espaço', 'Desmarcar todas as linhas',
    ]);
    expect(tree('Exibir')).toEqual([
      'Dados', 'Schema', 'SQL', 'Pesquisa Avançada', '--', 'Linhas ▸', 'Colunas', 'Pesquisar em ▸', 'Só as linhas marcadas',
      'Ir para a lista de tabelas', 'Favoritar ou desfavoritar tabela Ctrl+D', '--', 'Executar SQL Ctrl+Enter', 'Modelos...', 'Pesquisar termos Enter', '--', 'Log',
    ]);
    expect(tree('Configurações')).toEqual(['Tema ▸', 'Idioma ▸', 'Escopo padrão da busca ▸', 'Comparação dos termos ▸', 'Exibir NULL', '--', 'Preferências...']);
    expect(tree('Ajuda')).toEqual(['Sobre o mdb2sql']);
    expect(tree('Exportar...', 'Exportar')).toEqual([
      'Tabela atual ▸', 'Linhas marcadas ▸', 'Schema da tabela atual ▸', 'Schema do banco ▸', 'Todas as tabelas em CSV (um arquivo por tabela)...',
      'Resultado do SQL ▸', 'Resultado da busca em todas as tabelas (Excel)...', 'Relatório da Pesquisa Avançada ▸', '--', 'Banco inteiro ▸',
    ]);
    pick('Configurações', 'Idioma', 'Español');
    expect(tree('Exportar...', 'Exportar')).toEqual([
      'Tabla actual ▸', 'Filas marcadas ▸', 'Schema de la tabla actual ▸', 'Schema de la base de datos ▸', 'Todas las tablas a CSV (un archivo por tabla)...',
      'Resultado del SQL ▸', 'Resultado de la búsqueda en todas las tablas (Excel)...', 'Informe de la Búsqueda Avanzada ▸', '--', 'Base de datos entera ▸',
    ]);
  });

  // owner 26/11 (13h): pages in the Data tab, as large as the Rows list; the line says which rows of how many; previous
  // and next are disabled at the ends; another search goes back to the first page
  it('pages through a table of more than 1000 rows, the last page short', async () => {
    const total = (search) => (search ? 3 : 1050);
    const GetTableData = vi.fn(async (_t, limit, _f, search, offset) =>
      Array.from({ length: Math.max(0, Math.min(limit, total(search) - offset)) }, (_, i) => ({ ID: offset + i + 1, NAME: 'n' })),
    );
    const GetRowCount = vi.fn(async (_t, _f, search) => total(search));
    global.window = Object.assign(window, { go: { main: { App: { ...bridge, GetTableData, GetRowCount, GetBootstrap: vi.fn(async () => ({ searchScope: 'table' })) } } } });
    render(<App />);
    openDefault();
    await screen.findByText('RANGER_SOACCU: rows 1 to 100 of 1,050');
    const prev = () => screen.getByRole('button', { name: 'Previous page' });
    const next = () => screen.getByRole('button', { name: 'Next page' });
    expect(prev()).toBeDisabled();
    fireEvent.change(screen.getByRole('combobox'), { target: { value: '500' } });
    await screen.findByText('RANGER_SOACCU: rows 1 to 500 of 1,050');
    fireEvent.click(next());
    await screen.findByText('RANGER_SOACCU: rows 501 to 1,000 of 1,050');
    expect(GetTableData).toHaveBeenLastCalledWith('RANGER_SOACCU', 500, [], '', 500, '', false);
    fireEvent.click(next());
    await screen.findByText('RANGER_SOACCU: rows 1,001 to 1,050 of 1,050');
    expect(document.querySelectorAll('.table-container tbody tr')).toHaveLength(50);
    expect(next()).toBeDisabled();
    expect(prev()).toBeEnabled();
    fireEvent.click(prev());
    await screen.findByText('RANGER_SOACCU: rows 501 to 1,000 of 1,050');
    // a search: the first page again, the rows found
    fireEvent.change(screen.getByLabelText('Search the table'), { target: { value: 'n' } });
    fireEvent.keyDown(screen.getByLabelText('Search the table'), { key: 'Enter' });
    await screen.findByText('RANGER_SOACCU: rows 1 to 3 of 3 found');
    expect(GetTableData).toHaveBeenLastCalledWith('RANGER_SOACCU', 500, [], 'n', 0, '', false);
    expect(next()).toBeDisabled();
    expect(translateN('pt-BR', 'info.page', 36804, 'T', '1', '100', (36804).toLocaleString('pt-BR'))).toBe('T: linhas 1 a 100 de 36.804');
  });

  // owner 07/12: the Data widths do not change with another page or order; the arrow has its place in every header.
  // Session (D3, not his words): measured when the table opens; F5 keeps them; another table, Size column to fit measure
  it('measures the widths when the table opens; pages and sorts keep them; another table measures again', async () => {
    const GetTableData = vi.fn(async (_t, limit, _f, _s, offset) => Array.from({ length: Math.min(limit, 250 - offset) }, (_, i) => ({ ID: offset + i + 1, NAME: 'n' })));
    global.window = Object.assign(window, { go: { main: { App: { ...bridge, GetTableData, GetRowCount: vi.fn(async () => 250), GetBootstrap: vi.fn(async () => ({ searchScope: 'table' })) } } } });
    let width = 80; // what the browser lays out for the rows on screen
    const rect = vi.spyOn(HTMLElement.prototype, 'getBoundingClientRect').mockImplementation(function () { const w = parseFloat(this.style.width) || width; return { width: w, height: 0, top: 0, left: 0, right: w, bottom: 0 }; }); // a width in the style is what the browser lays out
    // the width set is the laid out one (border-box, App.css): padding and line inside
    const laid = () => parseFloat(document.querySelector('th[title="NAME"]').style.width);
    try {
      render(<App />);
      openDefault();
      await screen.findByText('RANGER_SOACCU: rows 1 to 100 of 250');
      await waitFor(() => expect(laid()).toBe(80));
      for (const [w, next, shown] of [[60, 'Next page', 'rows 101 to 200'], [120, 'Next page', 'rows 201 to 250']]) {
        width = w; // shorter or longer values: the width stays
        fireEvent.click(screen.getByRole('button', { name: next }));
        await screen.findByText(`RANGER_SOACCU: ${shown} of 250`);
        expect(laid()).toBe(80);
      }
      fireEvent.click(document.querySelector('th[title="NAME"]'));
      await screen.findByText('RANGER_SOACCU: rows 1 to 100 of 250');
      expect(laid()).toBe(80);
      expect([...document.querySelectorAll('th .sort-mark')].map((s) => s.className)).toEqual(['sort-mark off', 'sort-mark']);
      fireEvent.contextMenu(document.querySelector('th[title="NAME"]'));
      fireEvent.click(screen.getByRole('menuitem', { name: 'Size column to fit' }));
      await waitFor(() => expect(laid()).toBe(120));
      width = 70;
      fireEvent.keyDown(window, { key: 'F5' }); // the same file again: the widths stay (D3)
      await waitFor(() => expect(GetTableData.mock.calls.length).toBe(5));
      await screen.findByText('RANGER_SOACCU: rows 1 to 100 of 250');
      expect(laid()).toBe(120);
      width = 50;
      fireEvent.click(screen.getByRole('button', { name: 'RANGER_SOGEN' }));
      await screen.findByText('RANGER_SOGEN: rows 1 to 100 of 250');
      await waitFor(() => expect(laid()).toBe(50));
    } finally {
      rect.mockRestore();
    }
  });

  // owner 07/12: the wait of a table or page shows only after 1 s ("Loading {table}" and the bar), as Python and Zig:
  // it only says the program did not freeze; a quick page does not blink it
  it('shows the table wait only after 1 s', async () => {
    let release;
    const rows = (limit, offset) => Array.from({ length: Math.min(limit, 250 - offset) }, (_, i) => ({ ID: offset + i + 1, NAME: 'n' }));
    const GetTableData = vi.fn(async (_t, limit, _f, _s, offset) => (offset ? new Promise((r) => (release = () => r(rows(limit, offset)))) : rows(limit, offset)));
    global.window = Object.assign(window, { go: { main: { App: { ...bridge, GetTableData, GetRowCount: vi.fn(async () => 250), GetBootstrap: vi.fn(async () => ({ searchScope: 'table' })) } } } });
    render(<App />);
    openDefault();
    await screen.findByText('RANGER_SOACCU: rows 1 to 100 of 250');
    vi.useFakeTimers();
    try {
      fireEvent.click(screen.getByRole('button', { name: 'Next page' }));
      await act(() => vi.advanceTimersByTimeAsync(900));
      expect([screen.queryByText('Loading RANGER_SOACCU'), screen.queryByRole('progressbar')]).toEqual([null, null]);
      await act(() => vi.advanceTimersByTimeAsync(200));
      expect(screen.getByText('Loading RANGER_SOACCU')).toBeInTheDocument();
      expect(screen.getByRole('progressbar', { name: 'Loading RANGER_SOACCU' })).toBeInTheDocument();
      fireEvent.click(screen.getByRole('tab', { name: 'Schema' })); // agy5: the wait text is the Data line, not Schema's
      expect(screen.queryByText('Loading RANGER_SOACCU')).toBeNull();
      fireEvent.click(screen.getByRole('tab', { name: 'Data' }));
    } finally {
      vi.useRealTimers();
    }
    await act(async () => release());
    await screen.findByText('RANGER_SOACCU: rows 101 to 200 of 250');
    expect(screen.queryByRole('progressbar')).toBeNull();
  });

  // review 1.4.1 (found in Tauri): on page 2 with no search, Current table | All tables changes nothing on screen (Tauri
  // said "rows 1 to 100" over rows 101-200); with a term too, the line under the grid and its rows always agree
  it('keeps the page and its rows when the search scope changes, the line and the rows always agree', async () => {
    const total = (search) => (search ? 250 : 1050);
    const GetTableData = vi.fn(async (_t, limit, _f, search, offset) =>
      Array.from({ length: Math.max(0, Math.min(limit, total(search) - offset)) }, (_, i) => ({ ID: offset + i + 1, NAME: 'n' })),
    );
    const GetRowCount = vi.fn(async (_t, _f, search) => total(search));
    const SearchAllTables = vi.fn(async () => [{ table: 'RANGER_SOACCU', rows: 250 }]);
    global.window = Object.assign(window, { go: { main: { App: { ...bridge, GetTableData, GetRowCount, SearchAllTables, GetBootstrap: vi.fn(async () => ({ searchScope: 'table' })) } } } });
    render(<App />);
    openDefault();
    await screen.findByText('RANGER_SOACCU: rows 1 to 100 of 1,050');
    fireEvent.click(screen.getByRole('button', { name: 'Next page' }));
    await screen.findByText('RANGER_SOACCU: rows 101 to 200 of 1,050');
    // 1.5.2 (owner 05/12): a row number column, as the Python version, that goes on in the next page (101, 102...)
    const numbers = [...document.querySelectorAll('.table-container tbody td.n')].map((e) => e.textContent);
    expect([numbers[0], numbers[1], numbers[99], document.querySelector('.table-container th.n').textContent]).toEqual(['101', '102', '200', '']);
    const firstId = () => document.querySelector('.table-container tbody td:not(.mark):not(.n)')?.textContent;
    const calls = GetTableData.mock.calls.length;
    for (const scope of ['All tables', 'Current table', 'All tables', 'Current table']) {
      fireEvent.click(screen.getByRole('radio', { name: scope }));
      await act(async () => {}); // a reload would start here
      expect(screen.getByText('RANGER_SOACCU: rows 101 to 200 of 1,050')).toBeInTheDocument();
      expect(firstId()).toBe('101');
    }
    expect(GetTableData).toHaveBeenCalledTimes(calls); // nothing reloaded, the page kept

    // with a term: page 2 of the rows found, All tables (the list of tables), back: the line names the rows shown
    const agree = () =>
      waitFor(() => {
        const from = document.querySelector('footer.info').textContent.match(/rows ([\d,]+) to/)[1].replace(/,/g, '');
        expect(firstId()).toBe(from);
      });
    fireEvent.change(screen.getByLabelText('Search the table'), { target: { value: 'n' } });
    fireEvent.keyDown(screen.getByLabelText('Search the table'), { key: 'Enter' });
    await screen.findByText('RANGER_SOACCU: rows 1 to 100 of 250 found');
    fireEvent.click(screen.getByRole('button', { name: 'Next page' }));
    await screen.findByText('RANGER_SOACCU: rows 101 to 200 of 250 found');
    fireEvent.click(screen.getByRole('radio', { name: 'All tables' }));
    await screen.findByRole('button', { name: 'RANGER_SOACCU (250)' });
    fireEvent.click(screen.getByRole('radio', { name: 'Current table' }));
    await agree();
    fireEvent.click(screen.getByRole('button', { name: 'Next page' }));
    await agree();
  });

  // standard item 34: favorite tables first in the table list, in alphabetical order, with a star; right-click a table
  // or View > Favorite or unfavorite table (Ctrl+D, the open table); kept by name while the program is open
  it('puts the favorite tables first in the table list, from its right-click menu and Ctrl+D', async () => {
    const LoadDatabase = vi.fn(async () => ['RANGER_SOACCU', 'RANGER_SOGEN', 'RANGER_SOSTAT']);
    global.window = Object.assign(window, { go: { main: { App: { ...bridge, LoadDatabase } } } });
    render(<App />);
    openDefault();
    await screen.findByText('Alpha');
    const list = screen.getByRole('navigation', { name: 'Tables' });
    const names = () => [...list.querySelectorAll('.table-item .name')].map((el) => el.textContent);
    expect(names()).toEqual(['RANGER_SOACCU', 'RANGER_SOGEN', 'RANGER_SOSTAT']);

    fireEvent.contextMenu(within(list).getByRole('button', { name: 'RANGER_SOSTAT' }));
    fireEvent.click(item('Add to favorites'));
    expect(names()).toEqual(['★ RANGER_SOSTAT', 'RANGER_SOACCU', 'RANGER_SOGEN']);
    fireEvent.keyDown(window, { key: 'd', ctrlKey: true }); // the open table, RANGER_SOACCU
    expect(names()).toEqual(['★ RANGER_SOACCU', '★ RANGER_SOSTAT', 'RANGER_SOGEN']);
    fireEvent.change(screen.getByLabelText('Filter 3 tables'), { target: { value: 'stat' } });
    await waitFor(() => expect(names()).toEqual(['★ RANGER_SOSTAT'])); // the filter applies to the favorites too

    // another file keeps them by name; a name the file does not have is not shown
    LoadDatabase.mockImplementation(async () => ['RANGER_SOGEN', 'RANGER_SOSTAT']);
    openDefault('C:\\data\\other.duckdb');
    await waitFor(() => expect(names()).toEqual(['★ RANGER_SOSTAT', 'RANGER_SOGEN']));
    fireEvent.contextMenu(within(list).getByRole('button', { name: 'RANGER_SOSTAT' }));
    fireEvent.click(item('Remove from favorites'));
    pick('View', 'Favorite or unfavorite table'); // the open table, RANGER_SOGEN
    expect(names()).toEqual(['★ RANGER_SOGEN', 'RANGER_SOSTAT']);
    expect(favoritesFirst(['B', 'A', 'C', 'D'], new Set(['D', 'B', 'X']))).toEqual(['B', 'D', 'A', 'C']);
    // 1.5.3: the order of the 4 (without case, code by code); the plain sort put upper case first
    expect(favoritesFirst(['b', 'A_x', 'Ab', 'a'], new Set(['b', 'A_x', 'Ab', 'a']))).toEqual(['a', 'A_x', 'Ab', 'b']);
    expect(translate('pt-BR', 'fav.add')).toBe('Favoritar');
  });

  // standard item 28: File > Save and Save as... (Go asks for the file: SQLite, DuckDB or Excel), disabled with nothing
  // open, and the new exports of the list: table and database schema, all tables to CSV, SQL result, All tables search
  it('saves from File > Save and Save as... and runs the exports of the list', async () => {
    const SaveDatabase = vi.fn(async (saveAs) => (saveAs ? wrote('D:\\other\\db.xlsx', 2, false, 3) : wrote('C:\\data\\db.sqlite', 2, false)));
    const ExportSchema = vi.fn(async (table, format) => wrote(`C:\\out\\${table || 'db'}_schema.${format}`, 1234));
    const ExportAllCSV = vi.fn(async () => wrote('C:\\out', 2, false));
    const ExportDatabase = vi.fn(async (format) => wrote(`C:\\out\\db.${format}`, 2, false, format === 'xlsx' ? 1 : 0));
    const ExportQuery = vi.fn(async () => wrote('C:\\out\\query.csv'));
    const ExportSearch = vi.fn(async () => wrote('C:\\out\\db_busca.xlsx', 1, false));
    const SearchAllTables = vi.fn(async () => [{ table: 'RANGER_SOGEN', rows: 3 }]);
    const RunQuery = vi.fn(async () => ({ columns: ['n'], rows: [{ n: 1 }], more: false, ms: 1234 }));
    global.window = Object.assign(window, {
      go: { main: { App: { ...bridge, SaveDatabase, ExportSchema, ExportAllCSV, ExportDatabase, ExportQuery, ExportSearch, SearchAllTables, RunQuery } } },
    });
    render(<App />);
    fireEvent.click(screen.getByRole('button', { name: 'File' }));
    for (const name of ['Save', 'Save as...', 'Export', 'Close']) expect(item(name)).toBeDisabled(); // nothing open
    fireEvent.click(screen.getByRole('button', { name: 'File' }));
    openDefault();
    await screen.findByText('Alpha');
    const idle = () => waitFor(() => expect(screen.queryByRole('dialog')).not.toBeInTheDocument());

    pick('File', 'Save');
    await waitFor(() => expect(SaveDatabase).toHaveBeenLastCalledWith(false));
    expect(await screen.findByText('Exported 2 tables to C:\\data\\db.sqlite')).toBeInTheDocument();
    // owner 31/12: the engine counts what it wrote and the texts cut at the limit of an Excel cell (a warning, not an error)
    const status = () => [screen.getByRole('status').textContent, screen.getByRole('status').className];
    pick('File', 'Save as...');
    await waitFor(() => expect(SaveDatabase).toHaveBeenLastCalledWith(true));
    await idle();
    expect(status()).toEqual(['Exported 2 tables to D:\\other\\db.xlsx (3 texts cut at 32,767 characters, the limit of an Excel cell)', 'status warn']);
    pick('Export...', 'Whole database', 'Excel (.xlsx)...');
    await waitFor(() => expect(ExportDatabase).toHaveBeenLastCalledWith('xlsx'));
    await idle();
    expect(status()).toEqual(['Exported 2 tables to C:\\out\\db.xlsx (1 text cut at 32,767 characters, the limit of an Excel cell)', 'status warn']);
    pick('View', 'Log'); // open and closed: the warnings are read
    pick('View', 'Log');

    pick('File', 'Export', 'Current table schema', 'Excel (.xlsx)...');
    await waitFor(() => expect(ExportSchema).toHaveBeenLastCalledWith('RANGER_SOACCU', 'xlsx'));
    await idle();
    expect(status()).toEqual(['Exported 1,234 rows to C:\\out\\RANGER_SOACCU_schema.xlsx', 'status']);
    expect(LANGS.map((l) => ['export.doneRows', 'export.doneTables', 'export.xlsxCut'].map((k) => translateN(l, k, 1, 1, 'x') + ' / ' + translateN(l, k, 2, 2, 'x')))).toEqual([
      ['Exported 1 row to x / Exported 2 rows to x', 'Exported 1 table to x / Exported 2 tables to x', '1 text cut at 32,767 characters, the limit of an Excel cell / 2 texts cut at 32,767 characters, the limit of an Excel cell'],
      ['1 linha exportada para x / 2 linhas exportadas para x', '1 tabela exportada para x / 2 tabelas exportadas para x', '1 texto cortado em 32.767 caracteres, o limite de uma célula do Excel / 2 textos cortados em 32.767 caracteres, o limite de uma célula do Excel'],
      ['1 fila exportada a x / 2 filas exportadas a x', '1 tabla exportada a x / 2 tablas exportadas a x', '1 texto cortado en 32.767 caracteres, el límite de una celda de Excel / 2 textos cortados en 32.767 caracteres, el límite de una celda de Excel'],
    ]);
    pick('Export...', 'Database schema', 'CSV...');
    await waitFor(() => expect(ExportSchema).toHaveBeenLastCalledWith('', 'csv'));
    await idle();
    pick('Export...', en('export.allCsv'));
    await waitFor(() => expect(ExportAllCSV).toHaveBeenCalled());
    await idle();

    fireEvent.click(screen.getByRole('tab', { name: 'SQL' }));
    // Run and View > Run SQL: off with an empty box; the menu item runs from the other tabs, in the SQL tab (audit
    // 1.5.1), and is off in the Advanced Search tab, as Python
    fireEvent.change(screen.getByLabelText('SQL'), { target: { value: '  ' } });
    expect(screen.getByRole('button', { name: 'Run' })).toBeDisabled();
    fireEvent.change(screen.getByLabelText('SQL'), { target: { value: 'select 1' } });
    fireEvent.click(screen.getByRole('tab', { name: 'Advanced Search' }));
    fireEvent.click(screen.getByRole('button', { name: 'View' }));
    expect(item('Run SQL')).toBeDisabled();
    fireEvent.click(screen.getByRole('button', { name: 'View' }));
    fireEvent.click(screen.getByRole('tab', { name: 'Data' }));
    pick('View', 'Run SQL');
    await waitFor(() => expect(RunQuery).toHaveBeenCalledWith('select 1', 100));
    expect(screen.getByRole('tab', { name: 'SQL' })).toHaveAttribute('aria-selected', 'true');
    await screen.findByText(/^1 row, 1 column$/); // 1.5.3: beside Run, as Python, Rust and Zig
    fireEvent.click(screen.getByRole('button', { name: 'Show the log' })); // and in the Log (PR 34)
    expect(screen.getByRole('textbox', { name: 'Log' }).value).toMatch(/^\d\d:\d\d:\d\d {2}SQL: 1 row, 1 column in 1,234 ms$/m); // owner 31/12: and the time of the query
    expect(LANGS.map((l) => translate(l, 'log.sql', `${translateN(l, 'sql.rows', 2, 2)}, ${translateN(l, 'sql.columns', 3, 3)}`, 12))).toEqual(['SQL: 2 rows, 3 columns in 12 ms', 'SQL: 2 linhas, 3 colunas em 12 ms', 'SQL: 2 filas, 3 columnas en 12 ms']);
    pick('View', 'Log'); // collapsed again, as before
    // owner 10/12: Ctrl+Enter only in the SQL field (it runs once there); in the other tabs, the path field and the
    // table search it does nothing (PR 32: it never opened the typed path nor searched the table)
    const ran = RunQuery.mock.calls.length;
    fireEvent.keyDown(screen.getByLabelText('SQL'), { key: 'Enter', ctrlKey: true });
    await waitFor(() => expect(RunQuery).toHaveBeenCalledTimes(ran + 1));
    await screen.findByText(/^1 row, 1 column$/); // 1.5.3: beside Run, as Python, Rust and Zig
    const { LoadDatabase, GetTableData } = window.go.main.App;
    const opened = LoadDatabase.mock.calls.length, fetched = GetTableData.mock.calls.length;
    fireEvent.click(screen.getByRole('tab', { name: 'Data' }));
    fireEvent.keyDown(window, { key: 'Enter', ctrlKey: true });
    fireEvent.keyDown(screen.getByLabelText('Search the table'), { key: 'Enter', ctrlKey: true });
    fireEvent.keyDown(screen.getByLabelText(en('top.path')), { key: 'Enter', ctrlKey: true });
    await new Promise((r) => setTimeout(r, 50));
    expect([RunQuery.mock.calls.length, LoadDatabase.mock.calls.length, GetTableData.mock.calls.length]).toEqual([ran + 1, opened, fetched]);
    pick('Export...', 'SQL result', 'CSV...');
    await waitFor(() => expect(ExportQuery).toHaveBeenCalledWith('select 1', 'csv'));
    await idle();

    // the All tables search result: Excel, one sheet per table found (Go)
    fireEvent.click(screen.getByRole('tab', { name: 'Data' }));
    fireEvent.click(screen.getByRole('radio', { name: 'All tables' }));
    fireEvent.change(screen.getByLabelText('Search the table'), { target: { value: 'gen' } });
    fireEvent.keyDown(screen.getByLabelText('Search the table'), { key: 'Enter' });
    await screen.findByRole('button', { name: 'RANGER_SOGEN (3)' });
    pick('Export...', en('export.searchAll'));
    await waitFor(() => expect(ExportSearch).toHaveBeenCalledWith('gen', ['RANGER_SOGEN']));
  });

  // PR 35: SQL tab open, File > Close, then another Rows runs nothing (Run is off with no file): no "no database"
  // error; Python, Rust and Zig run the SQL box only at Run
  it('does not run the SQL box when Rows changes after the file was closed', async () => {
    const RunQuery = vi.fn(async () => ({ columns: ['n'], rows: [{ n: 1 }], more: false }));
    const CloseDatabase = vi.fn(async () => {});
    global.window = Object.assign(window, { go: { main: { App: { ...bridge, RunQuery, CloseDatabase } } } });
    render(<App />);
    openDefault();
    await screen.findByText('Alpha');
    fireEvent.click(screen.getByRole('tab', { name: 'SQL' }));
    fireEvent.change(screen.getByLabelText('SQL'), { target: { value: 'select 1' } });
    menu('File', /^Close/);
    await waitFor(() => expect(CloseDatabase).toHaveBeenCalled());
    pick('View', 'Rows', '500');
    await new Promise((r) => setTimeout(r, 50));
    expect(RunQuery).not.toHaveBeenCalled();
  });

  // standard item 31: a box per row; the marked rows stay on top of the grid, in table order, during other searches;
  // Only marked, the count under the grid, the cell menu and the export of the marked rows
  // final review 16/12: with Only marked the pages are off (the marked rows show all at once) and another table turns
  // Only marked off, as Python, Rust and Zig
  it('turns the pages off with Only marked, and Only marked off on another table', async () => {
    const many = Array.from({ length: 250 }, (_, i) => ({ [ROWID]: i + 1, ID: i + 1, NAME: `n${i + 1}` }));
    const GetTableData = vi.fn(async (_t, limit, _f, _s, offset = 0) => many.slice(offset, offset + limit));
    const GetRowCount = vi.fn(async () => many.length);
    const MarkedRows = vi.fn(async (_t, marks) => many.filter((r) => marks.some((m) => m[ROWID] === r[ROWID])));
    global.window = Object.assign(window, { go: { main: { App: { ...bridge, GetTableData, GetRowCount, MarkedRows, GetBootstrap: vi.fn(async () => ({ searchScope: 'table' })) } } } });
    render(<App />);
    openDefault();
    await screen.findByText('n100');
    const pages = () => ['Previous page', 'Next page'].map((name) => screen.getByRole('button', { name }).disabled);
    expect(pages()).toEqual([true, false]);
    fireEvent.click(screen.getAllByRole('checkbox', { name: 'Mark rows' })[0]);
    // the marked row on top of every page (as Python, Rust and Zig): page 2 starts with n1, then its own rows
    fireEvent.click(screen.getByRole('button', { name: 'Next page' }));
    await screen.findByText('n101');
    const names = () => [...document.querySelectorAll('.table-container tbody tr')].map((tr) => [...tr.querySelectorAll('td')].at(-1).textContent);
    await waitFor(() => expect(names().slice(0, 2)).toEqual(['n1', 'n101']));
    fireEvent.click(screen.getByRole('button', { name: 'Previous page' }));
    await screen.findByText('n100');
    fireEvent.click(await screen.findByRole('checkbox', { name: 'Only marked' }));
    expect(pages()).toEqual([true, true]);
    fireEvent.click(screen.getByText(tables[1]));
    await waitFor(() => expect(GetTableData).toHaveBeenLastCalledWith(tables[1], 100, [], '', 0, '', false));
    fireEvent.click(screen.getAllByRole('checkbox', { name: 'Mark rows' })[0]);
    expect((await screen.findByRole('checkbox', { name: 'Only marked' })).checked).toBe(false);
  });

  it('keeps the marked rows on top during other searches, with Only marked, the count and their export', async () => {
    const all = ['kkk', 'jjj', 'hhh', 'ggg'].map((NAME, i) => ({ [ROWID]: i + 1, ID: i + 1, NAME }));
    const GetTableData = vi.fn(async (_t, _l, _f, search) => all.filter((r) => !search || r.NAME === search));
    const GetRowCount = vi.fn(async (_t, _f, search) => (search ? 1 : all.length));
    const MarkedRows = vi.fn(async (_t, marks) => all.filter((r) => marks.some((m) => m[ROWID] === r[ROWID])));
    const ExportMarked = vi.fn(async () => wrote('C:\\out\\RANGER_SOACCU_marcadas.csv', 3));
    global.window = Object.assign(window, { go: { main: { App: { ...bridge, GetTableData, GetRowCount, MarkedRows, ExportMarked, GetBootstrap: vi.fn(async () => ({ searchScope: 'table' })) } } } });
    render(<App />);
    openDefault();
    await screen.findByText('ggg');
    // cells: the row number (1.5.2), the box that marks the row, ID, NAME
    const names = () => [...document.querySelectorAll('.table-container tbody tr')].map((tr) => tr.cells[3].textContent);
    const searchFor = (text) => {
      fireEvent.change(screen.getByLabelText('Search the table'), { target: { value: text } });
      fireEvent.keyDown(screen.getByLabelText('Search the table'), { key: 'Enter' });
    };
    const mark = document.querySelector('th.mark');
    expect([mark.textContent, mark.title]).toEqual(['', 'Mark rows']); // no title, a tip

    // the owner's example: search kkk, mark it (its box); search jjj, mark it (Space); search hhh, mark it (Edit menu)
    searchFor('kkk');
    await waitFor(() => expect(names()).toEqual(['kkk']));
    fireEvent.click(screen.getByRole('checkbox', { name: 'Mark rows' }));
    searchFor('jjj');
    await waitFor(() => expect(names()).toEqual(['kkk', 'jjj']));
    fireEvent.click(screen.getByText('jjj'));
    fireEvent.keyDown(screen.getByText('jjj'), { key: ' ' });
    searchFor('hhh');
    await waitFor(() => expect(names()).toEqual(['kkk', 'jjj', 'hhh']));
    fireEvent.click(screen.getByText('hhh'));
    pick('Edit', 'Mark or unmark row');
    searchFor('ggg');
    await waitFor(() => expect(names()).toEqual(['kkk', 'jjj', 'hhh', 'ggg']));
    expect(screen.getAllByRole('checkbox', { name: 'Mark rows' }).map((c) => c.checked)).toEqual([true, true, true, false]);
    const info = document.querySelector('.info');
    expect(info.textContent).toBe('RANGER_SOACCU: row 1 of 1 found, 3 marked' + 'Only marked' + '◀▶'); // owner 09/12: fixed at the right

    // Only marked (the box under the grid and View > Only marked rows)
    fireEvent.click(screen.getByRole('checkbox', { name: 'Only marked' }));
    expect(names()).toEqual(['kkk', 'jjj', 'hhh']);
    fireEvent.click(screen.getByRole('button', { name: 'View' }));
    expect(item('Only marked rows')).toHaveAttribute('aria-checked', 'true');
    fireEvent.click(item('Only marked rows'));
    expect(names()).toEqual(['kkk', 'jjj', 'hhh', 'ggg']);

    pick('Export...', 'Marked rows', 'CSV...');
    await waitFor(() => expect(ExportMarked).toHaveBeenCalledWith('RANGER_SOACCU', 'csv', [all[0], all[1], all[2]]));
    await waitFor(() => expect(screen.queryByRole('dialog')).not.toBeInTheDocument());

    // the cell menu of Data: filters, copies, then the marks
    fireEvent.contextMenu(screen.getByText('ggg'));
    expect(menuTree(screen.getByRole('menu', { name: 'Cell' }))).toEqual([
      'Filter by this value', 'Clear filters', '--', 'Copy value Ctrl+C', 'Copy row', 'Copy row with header', '--',
      'Mark or unmark row Space', 'Export marked rows ▸', 'Unmark all rows',
    ]);
    fireEvent.click(item('Unmark all rows'));
    await waitFor(() => expect(names()).toEqual(['ggg']));
    expect(screen.queryByRole('checkbox', { name: 'Only marked' })).not.toBeInTheDocument();
    fireEvent.click(screen.getByRole('button', { name: 'Export...' }));
    expect(item('Marked rows')).toBeDisabled();

    // identity of a row: the engine's rowid; without one, all its values (equal rows are marked together)
    expect(rowKey({ [ROWID]: 7, A: 1 }, ['A'])).toBe('#7');
    expect(rowKey({ A: 1, B: null }, ['A', 'B'])).toBe(rowKey({ B: null, A: 1 }, ['A', 'B']));
    expect(rowKey({ A: 1, B: null }, ['A', 'B'])).not.toBe(rowKey({ A: 1, B: 2 }, ['A', 'B']));
    expect(translateN('pt-BR', 'mark.count', 1, 1)).toBe(', 1 marcada');
  });

  it('uses the v8 mockup dark palette and 4 px corners, as Tauri and Zig (parity review 30/11)', () => {
    const css = readCss().replace(/\r\n/g, '\n');
    const dark = css.slice(css.indexOf(":root[data-theme='dark'] {"), css.indexOf('@media (prefers-color-scheme: dark)'));
    // 1.5.2 (owner 05/12): one highlight tone. --accent = fill (dark blue, light text); --mark = thin marks
    for (const [v, c] of [['--bg', '#1b1f24'], ['--surface', '#22272e'], ['--border', '#3a414b'], ['--accent', '#2f5d8f'], ['--accent-text', '#e6e9ed'], ['--mark', '#5aa0f0'], ['--row-alt', '#262b32'], ['--line', '#2c323a'], ['--list', '#1b1f24']]) {
      expect(dark).toContain(`${v}: ${c};`);
    }
    // the light theme with the same values as the Tauri version (they differed by one or two levels)
    const light = css.slice(css.indexOf(':root {'), css.indexOf(":root[data-theme='dark'] {"));
    for (const [v, c] of [['--border', '#d5d9e0'], ['--text', '#1c2330'], ['--muted', '#5d6778'], ['--accent', '#1a5fb4'], ['--accent-text', '#ffffff'], ['--mark', '#1a5fb4'], ['--row-alt', '#f2f4f7'], ['--row-hover', '#e3edfb'], ['--line', '#d8dce2'], ['--list', '#ffffff']]) {
      expect(light).toContain(`${v}: ${c};`);
    }
    expect(css).not.toMatch(/border-radius: 6px/);
    // review 1.4.1: the grid stripes alternate rows with --row-alt, as the other three
    expect(css).toMatch(/\ntbody tr:nth-child\(even\) \{\n  background: var\(--row-alt\);\n\}/);
    // 1.5.2 (owner 05/12): the table list and the grids share one pattern: frame, base and stripe, faint lines both
    // ways, filled selection; thin marks (focus ring, underline, links, chip) never use the fill tone
    for (const frame of ['.table-container {', '.sidebar ul {']) {
      expect(css.slice(css.indexOf(`\n${frame}`)).split('}')[0]).toMatch(/background: var\(--list\);\s+border: 1px solid var\(--border\);\s+border-radius: 4px;/);
    }
    expect(css).toMatch(/\n\.sidebar li:nth-child\(odd\) \.table-item \{\n  background: var\(--row-alt\);\n\}/);
    expect(css).toMatch(/\n\.sidebar \.table-item > span \{\n  padding: 3px 10px;\n  line-height: 20px;\n  border-bottom: 1px solid var\(--line\);\n\}/);
    expect(css).toMatch(/\ntd \+ td,\nth \+ th \{\n  border-left: 1px solid var\(--line\);\n\}/);
    expect(css).toMatch(/\n\.sidebar \.rows,\n\.sidebar \.table-head span:last-child \{\n  border-left: 1px solid var\(--line\);/);
    expect(css).toMatch(/\ntd\[aria-selected='true'\] \{\n  background: var\(--accent\);\n  color: var\(--accent-text\);\n\}/);
    expect(css).not.toMatch(/(outline|border): [^;]*var\(--accent\)|\n\s*color: var\(--accent\);|border-bottom-color: var\(--accent\)/);
    // C8: the "Rows" label in the text color, as the other labels of the line (it was the faded color)
    expect(css).toMatch(/\n\.field \{[^}]*color: var\(--text\);/);
    // item 19 (owner 05/12: the scroll bar of the Python version, measured on its photo): a 12 px lane without arrows
    // or track, a 2 px handle 1 px from the edge (#97999b dark, #8d8d8d light), 6 px under the mouse
    expect(light).toContain('--scroll: #8d8d8d;');
    expect(dark).toContain('--scroll: #97999b;');
    expect(css).toMatch(/\n::-webkit-scrollbar \{\n  width: 12px;\n  height: 5px;\n\}/);
    expect(css).toMatch(/\n::-webkit-scrollbar-thumb \{\n  background: var\(--scroll\);\n  background-clip: padding-box;\n  border: 1px solid transparent;\n\}/);
    expect(css).toMatch(/\n::-webkit-scrollbar-thumb:vertical \{\n  border-left-width: 9px;\n\}/);
    expect(css).toMatch(/\n::-webkit-scrollbar-thumb:horizontal \{\n  border-top-width: 2px;\n\}/);
    expect(css).toMatch(/\n::-webkit-scrollbar-thumb:vertical:hover \{\n  border-left-width: 5px;\n\}/);
    expect(css).toMatch(/\n::-webkit-scrollbar-thumb:horizontal:hover \{\n  border-top-width: 0;\n\}/);
    expect(css).toMatch(/\n::-webkit-scrollbar-corner \{\n  background: transparent;\n\}/);
    expect(css).not.toMatch(/scrollbar-(width|color):/); // the standard properties would turn the rules above off
  });

  // standard item 32: the pasted terms (count, repeats), Exact | Contains and Current table | All tables (defaults of
  // Settings), progress, the summary, the tables found, the rows of the chosen one (its own columns, each row once:
  // standard 19d), the terms not found with Copy, the copies and the report
  it('searches the pasted terms and shows the tables found, their rows and the terms not found', async () => {
    const res = {
      terms: ['TENSAO', 'PNTNAM', 'U9A'],
      repeated: 1,
      hits: [
        { term: 'TENSAO', table: 'RANGER_SOSTAT', rows: 2 }, { term: 'U9A', table: 'RANGER_SOGEN', rows: 1 },
        { term: 'U9A', table: 'RANGER_SOSTAT', rows: 1 },
      ],
      tables: [
        { table: 'RANGER_SOGEN', rows: 1 },
        { table: 'RANGER_SOSTAT', rows: 2 }, // row 2, found by TENSAO and U9A, once
      ],
      notFound: ['PNTNAM'],
    };
    let answer;
    const SearchTerms = vi.fn(() => new Promise((resolve) => (answer = resolve)));
    const stat = [{ ID: 1, NAME: 'a' }, { ID: 2, NAME: 'b' }];
    const TermRows = vi.fn(async (table) => ({ columns: ['ID', 'NAME'], rows: table === 'RANGER_SOGEN' ? [{ ID: 7, NAME: 'g' }] : stat, more: false }));
    const ExportTerms = vi.fn(async () => wrote('C:\\out\\sample - Advanced Search.xlsx', 2, false));
    const SetTermMatch = vi.fn(async () => {});
    const SetTermPrefs = vi.fn(async () => {});
    const ClipboardSetText = vi.fn(async () => true);
    let goProgress;
    const EventsOn = vi.fn((name, cb) => {
      if (name === 'progress') goProgress = cb;
      return () => {};
    });
    global.window = Object.assign(window, {
      go: { main: { App: {
        ...bridge, SearchTerms, TermRows, ExportTerms, SetTermMatch, SetTermPrefs,
        GetBootstrap: vi.fn(async () => ({ searchScope: 'all', termPrefs: { match: 'contains', scope: 'all', ignoreBlank: true, ignoreDash: true } })),
      } } },
      runtime: { ClipboardSetText, EventsOn },
    });
    render(<App />);
    openDefault();
    await screen.findByText('Alpha');
    fireEvent.click(screen.getByRole('tab', { name: 'Advanced Search' }));
    const box = screen.getByLabelText('Advanced Search');
    // owner 29/12: no "Search terms" label, the line starts with Exact | Contains (the help and the keys at its right);
    // the empty box shows the rule and examples of each mode, the saved one (Contains here) on top; Search has no lone
    // "Enter" tip
    expect(screen.queryByText('Search terms')).toBeNull();
    expect(document.querySelector('.terms-rule').firstElementChild.textContent).toBe('Contains: the cell contains the term');
    expect(document.querySelector('.terms-head').firstElementChild).toBe(screen.getByRole('radiogroup', { name: 'Term matching' }));
    expect(translate('pt-BR', 'terms.ruleWhole')).toBe('Exato: a célula inteira é igual ao termo');
    expect(screen.getByRole('button', { name: 'Search' })).not.toHaveAttribute('title');
    expect(screen.getAllByRole('radio').map((r) => r.textContent)).toEqual(['Exact', 'Contains', 'New search', 'In results']); // the mode beside the label, the target beside Clear (1.5.11); no Current table | All tables in the tab
    fireEvent.change(box, { target: { value: 'TENSAO\n  pntnam \n\nU9A\ntensao\n - ' } });
    // standard 22: under the box only the input lines (the 6 lines of the box: the blank one, " - " and the repeat
    // count too, though they are no terms) with the mode in use beside them (1.5.0), Clear and Search; the result
    // actions wait for a result
    expect(document.querySelector('.terms-bar .info').textContent).toBe('6 input lines · Contains · All tables');
    const shown = (b) => b.querySelector('.sized > span').textContent; // the text on screen (Sized keeps the others hidden)
    const buttons = (sel) => [...document.querySelectorAll(sel)].map((b) => [shown(b), b.disabled]);
    expect(buttons('.terms-bar > button')).toEqual([['Clear', false], ['Back', true], ['Search', false]]); // Back since 1.5.11, off with no step
    const out = () => [...document.querySelectorAll('.terms-actions button')].slice(1);
    expect(buttons('.terms-actions button')).toEqual([['Preferences...', false], ['Export...', true], ['Copy Data', true], ['Save', true]]);
    expect([...document.querySelectorAll('.terms button.primary')].map(shown)).toEqual(['Search', 'Save', 'Copy']);
    expect(document.querySelector('.terms-result').textContent.trim()).toBe('Found (0)'); // before a search only the title (owner 17/12), the 2 lines keep their place
    // Ctrl+Enter starts a new line where the cursor is, Enter searches
    box.setSelectionRange(box.value.length, box.value.length);
    fireEvent.keyDown(box, { key: 'Enter', ctrlKey: true });
    expect(box).toHaveValue('TENSAO\n  pntnam \n\nU9A\ntensao\n - \n');
    expect(SearchTerms).not.toHaveBeenCalled();
    fireEvent.keyDown(box, { key: 'Enter' });
    // the line break at the end starts no line; Go drops the lines the preferences ignore
    await waitFor(() => expect(SearchTerms).toHaveBeenCalledWith(['TENSAO', '  pntnam ', '', 'U9A', 'tensao', ' - '], true, '', true, true));
    act(() => goProgress({ done: 1, total: 2, label: 'RANGER_SOGEN' }));
    expect(screen.getByText('Searching terms: table 1 of 2 (RANGER_SOGEN)')).toBeInTheDocument();
    await act(async () => answer(res));
    expect(await screen.findByText('Found (2 of 3 terms): 3 rows in 2 tables (Contains)')).toBeInTheDocument();
    // standard 22: label line, box, line, faint line, result (the summary first), actions, faint line, not found
    expect([...document.querySelector('.terms').children].map((el) => el.className)).toEqual(
      ['terms-head', 'terms-box', 'terms-bar', 'faint divider', 'terms-result', 'terms-actions', 'faint divider', 'terms-missing'],
    );
    expect(document.querySelector('.terms-result').firstElementChild.textContent).toBe('Found (2 of 3 terms): 3 rows in 2 tables (Contains)');
    // review 1.4.1: no table name bar over the tab (as Python, Tauri, Zig); the mockup v8 px, the same in the 4
    expect(document.querySelector('.content-bar')).toBeNull();
    const css = readCss().replace(/\r\n/g, '\n');
    // owner 13/12: search, found and not found in equal parts, 80 px each at least, the dividers drag the height
    expect(css).toMatch(/\n\.terms > \.terms-box,\n\.terms \.terms-hits,\n\.terms \.terms-missing textarea \{\n  flex: 1 1 10px;[^\n]*\n  min-height: 80px;\n\}/);
    expect(css).toMatch(/\n\.terms > hr\.divider \{\n  cursor: row-resize;\n  box-sizing: content-box;[^\n]*\n  padding: 4px 0;\n  margin: 0;\n  background-clip: content-box;\n\}/); // 9 px to grab
    expect(css).toMatch(/\n\* \{\n  box-sizing: border-box;\n\}/); // every box border-box: the 10 px base is the padding and border of the text boxes (4 + 1, as Rust: 6 + 1 before, owner 17/12)
    expect(out().map((b) => b.disabled)).toEqual([false, false, false]);

    // the first table found is chosen; its rows, its own columns, limited as in Data (Rows)
    await waitFor(() => expect(TermRows).toHaveBeenLastCalledWith('RANGER_SOGEN', res.terms, true, 100));
    expect([screen.getByRole('button', { name: 'RANGER_SOGEN (1)' }).getAttribute('aria-current'), (await screen.findByText('g')).tagName]).toEqual(['true', 'TD']);
    let release; // RANGER_SOSTAT held: the RANGER_SOGEN grid stays, "Loading" and the bar only after 1 s
    TermRows.mockImplementationOnce(() => new Promise((r) => (release = r)));
    vi.useFakeTimers();
    fireEvent.click(screen.getByRole('button', { name: 'RANGER_SOSTAT (2)' }));
    await act(() => vi.advanceTimersByTimeAsync(900));
    expect([screen.getByText('g').tagName, screen.queryByRole('progressbar'), screen.getByText('RANGER_SOGEN: showing 1 of 1 row').tagName]).toEqual(['TD', null, 'FOOTER']);
    await act(() => vi.advanceTimersByTimeAsync(200));
    expect([screen.getByRole('progressbar', { name: 'Loading RANGER_SOSTAT' }).tagName, screen.getByText('Loading RANGER_SOSTAT').tagName]).toEqual(['PROGRESS', 'FOOTER']);
    vi.useRealTimers();
    await act(async () => release({ columns: ['ID', 'NAME'], rows: stat, more: false }));
    await waitFor(() => expect(TermRows).toHaveBeenLastCalledWith('RANGER_SOSTAT', res.terms, true, 100));
    await waitFor(() => expect([...document.querySelectorAll('.terms-hits th')].map((th) => th.textContent)).toEqual(['', '', 'ID', 'NAME'])); // the row number, the box that marks (owner 31/12)
    expect([document.querySelectorAll('.terms-hits tbody tr').length, !!screen.getByText('RANGER_SOSTAT: showing 2 of 2 rows')]).toEqual([2, true]);

    // not found: one per line, in pasted order, with Copy
    const missing = screen.getByRole('textbox', { name: 'Not found (1)' }); // with terms: selectable and copyable, no 'empty' (owner 13/12)
    expect([!!screen.getByRole('heading', { name: 'Not found (1)' }), missing.value, missing.className, missing.tabIndex]).toEqual([true, 'PNTNAM', '', 0]);
    fireEvent.click(screen.getByRole('button', { name: 'Copy' }));
    await waitFor(() => expect(ClipboardSetText).toHaveBeenLastCalledWith('PNTNAM'));

    // the copies have the columns of the table; "Copy the rows found" copies every row found, with the header
    fireEvent.contextMenu(screen.getByText('a'));
    expect(menuTree(screen.getByRole('menu', { name: 'Cell' }))).toEqual([
      'Copy value Ctrl+C', 'Copy row', 'Copy row with header', 'Copy the rows found in this table', '--',
      'Mark or unmark row Space', 'Unmark all rows', '--', 'Advanced Search report ▸', // the marks: owner 31/12, as Python
    ]);
    fireEvent.click(item('Copy row with header'));
    await waitFor(() => expect(ClipboardSetText).toHaveBeenLastCalledWith('ID\tNAME\r\n1\ta'));
    fireEvent.contextMenu(screen.getByText('a'));
    fireEvent.click(item('Copy the rows found in this table'));
    await waitFor(() => expect(ClipboardSetText).toHaveBeenLastCalledWith('ID\tNAME\r\n1\ta\r\n2\tb'));
    expect([TermRows.mock.lastCall, screen.getByRole('status').textContent]).toEqual([['RANGER_SOSTAT', res.terms, true, 0], 'Copied 2 rows']);

    // the report: cell menu and Export
    fireEvent.contextMenu(screen.getByText('a'));
    fireEvent.mouseEnter(item('Advanced Search report'));
    expect(menuTree(screen.getByRole('menu', { name: 'Advanced Search report' }))).toEqual(['Excel (.xlsx)...', 'CSV...', 'SQLite (.sqlite)...', 'DuckDB (.duckdb)...']);
    fireEvent.click(item('Excel (.xlsx)...'));
    await waitFor(() => (expect(ExportTerms).toHaveBeenCalledWith(res, true, 'xlsx'), expect(screen.queryByRole('dialog')).toBeNull()));
    fireEvent.click(within(document.querySelector('header.top')).getByRole('button', { name: 'Export...' })); // the top bar one
    fireEvent.mouseEnter(item('Advanced Search report'));
    fireEvent.click(item('DuckDB (.duckdb)...'));
    await waitFor(() => (expect(ExportTerms).toHaveBeenLastCalledWith(res, true, 'duckdb'), expect(screen.queryByRole('dialog')).toBeNull()));

    // standard 22, the result actions: Export... (the 4 formats of the report, as Export > Advanced Search report),
    // Copy Data (the rows of the chosen table, as "Copy the rows found") and Save (the report in Excel)
    const actions = within(document.querySelector('.terms-actions'));
    fireEvent.click(actions.getByRole('button', { name: 'Export...' }));
    expect(menuTree(screen.getByRole('menu', { name: 'Advanced Search report' }))).toEqual(['Excel (.xlsx)...', 'CSV...', 'SQLite (.sqlite)...', 'DuckDB (.duckdb)...']);
    fireEvent.click(screen.getByRole('menuitem', { name: 'SQLite (.sqlite)...' }));
    await waitFor(() => (expect(ExportTerms).toHaveBeenLastCalledWith(res, true, 'sqlite'), expect(screen.queryByRole('dialog')).toBeNull()));
    const copies = ClipboardSetText.mock.calls.length;
    fireEvent.click(actions.getByRole('button', { name: 'Copy Data' }));
    await waitFor(() => expect([ClipboardSetText.mock.calls.length, ClipboardSetText.mock.lastCall]).toEqual([copies + 1, ['ID\tNAME\r\n1\ta\r\n2\tb']]));
    fireEvent.click(actions.getByRole('button', { name: 'Save' }));
    await waitFor(() => (expect(ExportTerms).toHaveBeenLastCalledWith(res, true, 'xlsx'), expect(screen.queryByRole('dialog')).toBeNull()));

    // Settings > Term matching also applies now
    pick('Settings', 'Term matching', 'Exact');
    expect(SetTermMatch).toHaveBeenCalledWith('whole');
    // owner 10/12: Ctrl+Enter outside the terms box does nothing (review 07/12 had made it search); Enter in the box does
    const searches = SearchTerms.mock.calls.length;
    fireEvent.keyDown(window, { key: 'Enter', ctrlKey: true });
    fireEvent.keyDown(box, { key: 'Enter' });
    await waitFor(() => expect(SearchTerms).toHaveBeenCalledTimes(searches + 1));
    await act(async () => answer(res));
    expect(await screen.findByText('Found (2 of 3 terms): 3 rows in 2 tables (Exact)')).toBeInTheDocument();
    // a new search: the old answer leaves at once
    fireEvent.keyDown(box, { key: 'Enter' });
    expect(screen.queryByText('Found (2 of 3 terms): 3 rows in 2 tables (Exact)')).not.toBeInTheDocument();
    await waitFor(() => expect(SearchTerms).toHaveBeenLastCalledWith(expect.any(Array), false, '', true, true));
    // Clear: the terms and the result go; the answer of the search still running shows nothing
    fireEvent.click(screen.getByRole('button', { name: 'Clear' }));
    expect(box).toHaveValue('');
    await act(async () => answer(res));
    expect([document.querySelector('.terms-result').textContent.trim(), out().map((b) => b.disabled)]).toEqual(['Found (0)', [true, true, true]]); // only the title after Clear (owner 17/12)

    // review 30/11: "N input lines" counts the lines of the box, the blank one, " - " and the repeat too (BRIEF 22)
    fireEvent.change(box, { target: { value: 'a\n - \n\nb\na\n' } });
    expect(document.querySelector('.terms-bar .info').textContent).toBe('5 input lines · Exact · All tables');
    // the numbers of the result with the thousands mark, as in the other three
    fireEvent.keyDown(box, { key: 'Enter' });
    await waitFor(() => expect(SearchTerms).toHaveBeenLastCalledWith(['a', ' - ', '', 'b', 'a'], false, '', true, true)); // the lines; Go drops what is ignored
    await act(async () => answer({ ...res, tables: [{ table: 'RANGER_SOSTAT', rows: 5381 }] }));
    expect(await screen.findByText('Found (2 of 3 terms): 5,381 rows in 1 table (Exact)')).toBeInTheDocument();
    expect(screen.getByRole('button', { name: 'RANGER_SOSTAT (5,381)' })).toBeInTheDocument();
    // review 30/11: Preferences: one group name per question (the arrows move inside it); the window behind is inert
    // and its shortcuts do nothing; Enter on an option is OK, as the default button of the other three
    fireEvent.click(actions.getByRole('button', { name: 'Preferences...' }));
    let pd = within(screen.getByRole('dialog', { name: 'Preferences for this search' }));
    expect([...new Set(pd.getAllByRole('radio').map((r) => r.name))]).toEqual(['Term matching', 'Search in']);
    expect(document.querySelector('main.content')).toHaveAttribute('inert');
    fireEvent.keyDown(window, { key: 'f', ctrlKey: true });
    expect(screen.getByRole('tab', { name: 'Advanced Search' })).toHaveAttribute('aria-selected', 'true');
    fireEvent.click(pd.getByRole('radio', { name: 'Contains' }));
    fireEvent.keyDown(pd.getByRole('radio', { name: 'Contains' }), { key: 'Enter' });
    expect(screen.queryByRole('dialog')).not.toBeInTheDocument();
    expect(document.querySelector('main.content')).not.toHaveAttribute('inert');
    fireEvent.click(actions.getByRole('button', { name: 'Preferences...' }));
    pd = within(screen.getByRole('dialog', { name: 'Preferences for this search' }));
    expect(pd.getByRole('radio', { name: 'Contains' })).toBeChecked(); // Enter kept the choice (OK, not Cancel)
    fireEvent.click(pd.getByRole('radio', { name: 'Exact' }));
    fireEvent.keyDown(pd.getByRole('button', { name: 'Cancel' }), { key: 'Enter' }); // on Cancel, Enter is not OK
    fireEvent.click(pd.getByRole('button', { name: 'Cancel' }));
    fireEvent.click(actions.getByRole('button', { name: 'Preferences...' }));
    pd = within(screen.getByRole('dialog', { name: 'Preferences for this search' }));
    expect(pd.getByRole('radio', { name: 'Contains' })).toBeChecked();
    fireEvent.click(pd.getByRole('radio', { name: 'Exact' }));
    fireEvent.click(pd.getByRole('button', { name: 'OK' }));

    // Preferences... of the tab (standard 22): this run only, nothing saved; the blank line becomes a term
    fireEvent.click(actions.getByRole('button', { name: 'Preferences...' }));
    let dialog = within(screen.getByRole('dialog', { name: 'Preferences for this search' }));
    expect(dialog.getByRole('radio', { name: 'All tables' })).toBeChecked();
    fireEvent.click(dialog.getByRole('checkbox', { name: 'Ignore blank lines' }));
    fireEvent.click(dialog.getByRole('button', { name: 'OK' }));
    fireEvent.change(box, { target: { value: 'a\n\nb' } });
    expect(document.querySelector('.terms-bar .info').textContent).toBe('3 input lines · Exact · All tables');
    fireEvent.keyDown(box, { key: 'Enter' });
    await waitFor(() => expect(SearchTerms).toHaveBeenLastCalledWith(['a', '', 'b'], false, '', false, true));
    await act(async () => answer(res));
    expect(SetTermPrefs).not.toHaveBeenCalled();
    // Settings > Preferences...: opens on the Advanced Search tab (the saved defaults), OK saves them and applies them
    pick('Settings', 'Preferences...');
    dialog = within(screen.getByRole('dialog', { name: 'Preferences' }));
    expect(dialog.getByRole('tab', { name: 'Advanced Search' })).toHaveAttribute('aria-selected', 'true');
    expect(dialog.getByRole('checkbox', { name: 'Ignore blank lines' })).toBeChecked();
    fireEvent.click(dialog.getByRole('checkbox', { name: 'Ignore lines with only "-"' }));
    fireEvent.click(dialog.getByRole('button', { name: 'OK' }));
    expect(SetTermPrefs).toHaveBeenCalledWith({ match: 'whole', scope: 'all', ignoreBlank: true, ignoreDash: false });

    // terms: one per line, trimmed, empty lines dropped, a repeat (ignoring case) searched once; the right plural
    expect(parseTerms(' a \nA\n\nb\r\nB ')).toEqual({ terms: ['a', 'b'], repeated: 2 });
    expect(parseTerms('acao\nAÇÃO')).toEqual({ terms: ['acao'], repeated: 1 }); // owner 16/12: no accents, as the search
    // the preferences: " - " and blank lines skipped by default, "CGS-1" stays; kept, they are terms (the empty one once)
    const lines = 'a\n - \n\nCGS-1\n  \n-\n';
    expect(parseTerms(lines)).toEqual({ terms: ['a', 'CGS-1'], repeated: 0 });
    expect(parseTerms(lines, { blank: true, dash: false })).toEqual({ terms: ['a', '-', 'CGS-1'], repeated: 1 });
    expect(parseTerms(lines, { blank: false, dash: true })).toEqual({ terms: ['a', '', 'CGS-1'], repeated: 1 });
    // review 29/11: the empty box has no line, even keeping blank lines (it searched the empty term)
    expect(parseTerms('', { blank: false, dash: false })).toEqual({ terms: [], repeated: 0 });
    // review 30/11: the thousands mark always, as Python (Spanish too with 4 digits)
    expect([groupDigits(4452, 'en'), groupDigits(4452, 'pt-BR'), groupDigits(4452, 'es'), groupDigits(27, 'es')]).toEqual(['4,452', '4.452', '4.452', '27']);
    // review 30/11: CRLF, LF or CR break the line, as in the other three; the break at the end starts no line
    expect(termLines('a\r\n\nb\rc\n')).toEqual(['a', '', 'b', 'c']);
    expect([termLines(''), termLines('\n'), termLines('a\r\n')]).toEqual([[], [''], ['a']]);
    // owner 26/11 (13d): the tab is the Advanced Search in the 3 languages, and so is its report
    expect(LANGS.map((l) => translate(l, 'tab.terms'))).toEqual(['Advanced Search', 'Pesquisa Avançada', 'Búsqueda Avanzada']);
    expect(translate('es', 'export.terms')).toBe('Informe de la Búsqueda Avanzada');
    const pt = (key, n, ...args) => translateN('pt-BR', key, n, ...args);
    expect(pt('terms.lines', 1, 1) + ' / ' + pt('terms.lines', 8, 8)).toBe('1 linha de entrada / 8 linhas de entrada');
    expect(translate('pt-BR', 'terms.summary', pt('terms.found', 1, 1, 1), pt('terms.rows', 1, 1), pt('terms.tables', 1, 1))).toBe('Encontrados (1 de 1 termo): 1 linha em 1 tabela');
    expect(translate('pt-BR', 'terms.summary', pt('terms.found', 3, 2, 3), pt('terms.rows', 8, 8), pt('terms.tables', 2, 2))).toBe('Encontrados (2 de 3 termos): 8 linhas em 2 tabelas');
  });

  // owner 16/12 (requests 98b and 102, spec A46): one line over the box: Exact | Contains (the scope pair of the
  // Data tab; the mode of this search, as Preferences...), the help and the ?; the summary ends with the mode it was searched in
  it('changes the mode by the pair over the box and by Preferences..., and the summary tells the mode of its search', async () => {
    const res = { terms: ['a'], repeated: 0, notFound: [], hits: [{ term: 'a', table: 'RANGER_SOGEN', rows: 1 }], tables: [{ table: 'RANGER_SOGEN', rows: 1 }] };
    const SearchTerms = vi.fn(async () => res);
    global.window = Object.assign(window, { go: { main: { App: { ...bridge, SearchTerms, TermRows: vi.fn(async () => ({ columns: [], rows: [], more: false })) } } } });
    render(<App />);
    openDefault();
    await screen.findByText('Alpha');
    fireEvent.click(screen.getByRole('tab', { name: 'Advanced Search' }));
    const head = document.querySelector('.terms-head');
    const mode = within(head).getByRole('radiogroup', { name: 'Term matching' });
    expect([head.firstElementChild === mode, mode.className, mode.title, ...within(mode).getAllByRole('radio').map((r) => `${r.textContent} ${r.getAttribute('aria-checked')}`)]).toEqual([true, 'tabs', en('terms.matchTip'), 'Exact true', 'Contains false']);
    expect([head.querySelector('.terms-help').firstChild.textContent, within(head).getByRole('button', { name: 'How the search compares' }).title]).toEqual(['One term per line; Ctrl+Enter new line', 'How the search compares']);
    // owner 16/12 14h: the ? the
    // classic help circle with the question mark (the SVG of Rust), line high, the thin mark color under the mouse and focus
    const css = readCss().replace(/\r\n/g, '\n').replace(/\/\*[\s\S]*?\*\//g, '');
    const how = within(head).getByRole('button', { name: 'How the search compares' });
    expect([head.firstElementChild.className, !!how.querySelector('svg circle[r="7"]'), how.querySelector('svg path').getAttribute('d')]).toEqual(['tabs', true, 'M6 6.2a2 2 0 1 1 2.8 1.8c-.5.3-.8.7-.8 1.3v.6M8 11.8v.01']);
    expect([css.includes('\nbutton,\nselect,\ninput {\n  font: inherit;\n  line-height: 19px;'), /\n\.terms-how svg \{\n {2}width: 1lh;\n {2}height: 1lh;/.test(css), css.includes('\n.terms-how:is(:hover, :focus-visible) {\n  color: var(--mark);\n}')]).toEqual([true, true, true]);
    fireEvent.click(within(mode).getByRole('radio', { name: 'Contains' }));
    fireEvent.click(screen.getByRole('button', { name: 'Preferences...' }));
    const prefs = within(screen.getByRole('dialog', { name: 'Preferences for this search' }));
    expect(prefs.getByRole('radio', { name: 'Contains' })).toBeChecked();
    fireEvent.click(prefs.getByRole('radio', { name: 'Exact' })); fireEvent.click(prefs.getByRole('button', { name: 'OK' }));
    expect(within(mode).getByRole('radio', { name: 'Exact' })).toHaveAttribute('aria-checked', 'true');
    fireEvent.change(screen.getByLabelText('Advanced Search'), { target: { value: 'a' } }); fireEvent.click(screen.getByRole('button', { name: 'Search' }));
    expect(await screen.findByText('Found (1 of 1 term): 1 row in 1 table (Exact)')).toBeInTheDocument();
    fireEvent.click(within(mode).getByRole('radio', { name: 'Contains' })); // the result keeps the mode of its search
    expect([SearchTerms.mock.lastCall[1], document.querySelector('.terms-summary').textContent, document.querySelector('.terms-bar .info').textContent]).toEqual([false, 'Found (1 of 1 term): 1 row in 1 table (Exact)', '1 input line · Contains · All tables']);
  });

  // 1.5.11: the search in steps, as Python (New search | In results, Back and the lines of the steps over the box). Go
  // answers one row less at each step and the MISSING_* terms of every step not found
  describe('Advanced Search in steps', () => {
    const LIST = 'U9A\nturbina\nMISSING_1';
    const FIRST = { terms: ['U9A', 'turbina', 'MISSING_1'], contains: false };
    const answer = (before, lines) => ({ terms: lines, repeated: 0, hits: [], tables: [{ table: 'RANGER_SOGEN', rows: 3 - before.length }],
      notFound: [...before.flatMap((s) => s.terms), ...lines].filter((x) => x.startsWith('MISSING')), ...(before.length && { before }) });
    const start = async (more = {}) => {
      const rowsOf = async () => ({ columns: ['ID'], rows: [{ ID: 1 }], more: false });
      const api = { ...bridge, SearchTerms: vi.fn(async (lines) => answer([], lines)), SearchSteps: vi.fn(async (before, lines) => answer(before, lines)), TermRows: vi.fn(rowsOf), StepRows: vi.fn(rowsOf), ...more };
      global.window = Object.assign(window, { go: { main: { App: api } } });
      render(<App />);
      openDefault();
      await screen.findByText('Alpha');
      fireEvent.click(screen.getByRole('tab', { name: 'Advanced Search' }));
      return api;
    };
    const [box, radio] = [() => document.querySelector('.terms-text'), (name) => screen.getByRole('radio', { name })];
    const press = (name) => fireEvent.click(screen.getByRole('button', { name }));
    const idle = () => waitFor(() => expect(screen.queryByRole('dialog')).toBeNull());
    const find = async (text, mode = 'Exact') => {
      fireEvent.click(radio(mode));
      fireEvent.change(box(), { target: { value: text } });
      press('Search');
      await idle();
    };
    const lines = () => [...document.querySelectorAll('.terms-step')].map((b) => b.textContent);
    const [summary, missing] = [() => document.querySelector('.terms-summary').textContent, () => document.querySelector('.terms-missing textarea').value];
    const chosen = () => ['New search', 'In results'].filter((name) => radio(name).getAttribute('aria-checked') === 'true');

    it('searches in the rows found, step by step, and goes back, edits and takes out a step', async () => {
      const api = await start();
      const back = () => screen.getByRole('button', { name: 'Back' }).disabled;
      expect([radio('In results').disabled, back(), chosen()]).toEqual([true, true, ['New search']]);
      await find(LIST);
      expect([radio('In results').disabled, back(), lines(), box().value]).toEqual([false, true, [], LIST]); // one step in New search: in the box, no line
      fireEvent.click(radio('In results'));
      expect([lines(), box().value, document.activeElement === box(), back()]).toEqual([['1. U9A, turbina (+1 term) · Exact'], '', true, false]);
      expect(document.querySelector('.terms-step').title).toBe(`Step 1 (Exact) — click to edit\n${LIST}`);
      await find('cgi\nMISSING_2', 'Contains');
      expect([api.SearchSteps.mock.calls, box().value, missing()]).toEqual([[[[FIRST], ['cgi', 'MISSING_2'], true, '', true, true]], '', 'MISSING_1\nMISSING_2']);
      expect([lines(), summary()]).toEqual([['1. U9A, turbina (+1 term) · Exact', '2. cgi, MISSING_2 · Contains'], 'Found (3 of 5 terms): 2 rows in 1 table (Exact → Contains)']);
      await waitFor(() => expect(api.StepRows).toHaveBeenLastCalledWith([FIRST], 'RANGER_SOGEN', ['cgi', 'MISSING_2'], true, 100, []));
      const long = Array.from({ length: 32 }, (_, i) => `t${i}`);
      await find(long.join('\n'));
      expect([...document.querySelectorAll('.terms-step')][2].title.split('\n').slice(29)).toEqual(['t28', 't29', '(+2 terms)']); // 30 in the tip
      press('Remove step 2');
      await idle();
      expect([api.SearchSteps.mock.lastCall, lines(), missing()]).toEqual([[[FIRST], long, false, '', true, true], ['1. U9A, turbina (+1 term) · Exact', '2. t0, t1 (+30 terms) · Exact'], 'MISSING_1']);
      fireEvent.click(document.querySelector('.terms-step')); // edits step 1: the one after it stays
      await idle();
      expect([lines(), box().value, chosen()]).toEqual([['1. t0, t1 (+30 terms) · Exact'], LIST, ['In results']]);
      press('Search');
      await idle();
      expect(api.SearchSteps.mock.lastCall.slice(0, 2)).toEqual([[{ terms: long, contains: false }], LIST.split('\n')]);
      press('Back'); // to the only step left: a new search, its list in the box
      await idle();
      expect([lines(), box().value, chosen(), back(), summary()]).toEqual([[], long.join('\n'), ['New search'], true, 'Found (32 of 32 terms): 3 rows in 1 table (Exact)']);
      fireEvent.click(radio('In results'));
      fireEvent.click(document.querySelector('.terms-step')); // the only one: the result goes, the list stays to be edited
      expect([lines(), box().value, summary(), radio('In results').disabled]).toEqual([[], long.join('\n'), 'Found (0)', true]);
    });

    it('keeps the steps and the result before a cancelled search, the step being edited not twice', async () => {
      let reject;
      const api = await start({ CancelJob: vi.fn(async () => reject(new Error('cancelled in Go'))) });
      const cancelled = () => new Promise((_, no) => (reject = no));
      await find(LIST);
      fireEvent.click(radio('In results'));
      await find('cgi');
      const two = summary();
      api.SearchSteps.mockImplementationOnce(cancelled);
      fireEvent.change(box(), { target: { value: '50' } });
      press('Search');
      fireEvent.click(within(await screen.findByRole('dialog')).getByRole('button', { name: 'Cancel' }));
      await screen.findByText('Search cancelled');
      expect([lines(), box().value, summary(), screen.getByRole('button', { name: 'RANGER_SOGEN (2)' }).getAttribute('aria-current')]).toEqual([['1. U9A, turbina (+1 term) · Exact', '2. cgi · Exact'], '50', two, 'true']);
      api.SearchTerms.mockImplementationOnce(cancelled);
      fireEvent.click(document.querySelector('.terms-step'));
      fireEvent.click(within(await screen.findByRole('dialog')).getByRole('button', { name: 'Cancel' }));
      await idle();
      expect([lines(), box().value, summary()]).toEqual([['1. cgi · Exact'], LIST, 'Found (0)']);
    });

    it('gives the pasted list back on F5 and another file, clears all with Clear, keeps the table of the first step and follows the language', async () => {
      const api = await start({ GetBootstrap: vi.fn(async () => ({ termPrefs: { match: 'whole', scope: 'table', ignoreBlank: true, ignoreDash: true } })) });
      const none = [[], 'Found (0)', ['New search'], true];
      const state = () => [lines(), summary(), chosen(), radio('In results').disabled];
      for (const open of [() => fireEvent.keyDown(window, { key: 'F5' }), () => openDefault('C:\\data\\other.duckdb')]) {
        await find(LIST);
        fireEvent.click(radio('In results'));
        expect([box().value, lines().length]).toEqual(['', 1]);
        open();
        await waitFor(() => expect([box()?.value, ...state()]).toEqual([LIST, ...none]));
        await waitFor(() => expect(screen.getByRole('button', { name: 'Search' })).toBeEnabled());
      }
      await find(LIST);
      fireEvent.click(radio('In results'));
      fireEvent.click(screen.getByRole('button', { name: 'RANGER_SOGEN' })); // another table chosen: the steps look where the first did
      await find('cgi');
      expect(api.SearchSteps.mock.lastCall[3]).toBe('RANGER_SOACCU');
      pick('Settings', 'Language', 'Português (Brasil)');
      expect([lines(), document.querySelector('.terms-step').title.split('\n')[0], document.querySelector('.terms-step-x').title, summary()]).toEqual([
        ['1. U9A, turbina (+1 termo) · Exato', '2. cgi · Exato'], 'Etapa 1 (Exato) — clique para editar', 'Remover etapa 1', 'Encontrados (3 de 4 termos): 2 linhas em 1 tabela (só em RANGER_SOACCU) (Exato → Exato)']);
      pick('Configurações', 'Idioma', 'English');
      press('Clear');
      expect([box().value, ...state()]).toEqual(['', ...none]);
    });
  });

  // owner 31/12, as Python (test_advanced_search_independent_marks_and_confirmations): the grid of the Advanced Search marks
  // rows with the boxes of the Data tab, per table and apart from it; Only marked asks the engine; a copy and the report
  // ask all or only the marked; the next step keeps the marks of the rows still found
  it('marks rows found by the Advanced Search, apart from the Data tab, and copies or exports only them', async () => {
    const all = ['a', 'b', 'c'].map((NAME, i) => ({ [ROWID]: i + 7, NAME }));
    const found = (lines, before) => ({ terms: lines, repeated: 0, hits: [], notFound: [], tables: [{ table: 'RANGER_SOACCU', rows: 3 }, { table: 'RANGER_SOGEN', rows: 3 }], ...(before && { before }) });
    let left = all; // what the engine finds now; the grid shows the 2 of Rows, "c" is past them
    const rowsOf = (limit, marks) => ({ columns: ['NAME'], more: false, rows: left.filter((r) => !marks.length || marks.some((m) => m[ROWID] === r[ROWID])).slice(0, limit ? 2 : 3) });
    const TermRows = vi.fn(async (_t, _terms, _c, limit) => rowsOf(limit, []));
    const StepRows = vi.fn(async (_b, _t, _terms, _c, limit, marks) => rowsOf(limit, marks));
    const [ExportTerms, ClipboardSetText] = [vi.fn(async () => wrote('C:\\out\\r.xlsx', 1, false)), vi.fn(async () => true)];
    const SearchSteps = vi.fn(async (before, lines) => found(lines, before));
    global.window = Object.assign(window, { go: { main: { App: { ...bridge, MarkedRows: vi.fn(async (_t, marks) => marks), SearchTerms: vi.fn(async (lines) => found(lines)), SearchSteps, TermRows, StepRows, ExportTerms } } }, runtime: { ClipboardSetText } });
    render(<App />);
    openDefault();
    await screen.findByText('Alpha');
    fireEvent.click(screen.getAllByRole('checkbox', { name: 'Mark rows' })[0]); // a mark of the Data tab
    await screen.findByText('Only marked');
    fireEvent.click(screen.getByRole('tab', { name: 'Advanced Search' }));
    const search = (text) => {
      fireEvent.change(document.querySelector('.terms-text'), { target: { value: text } });
      fireEvent.click(screen.getByRole('button', { name: 'Search' }));
    };
    const [info, boxes, names] = [() => document.querySelector('.terms-result .info').textContent.trim(), () => [...document.querySelectorAll('td.mark input')].map((b) => b.checked), () => [...document.querySelectorAll('.terms-hits tbody tr')].map((tr) => tr.cells[2].textContent)];
    const table = (name) => fireEvent.click(screen.getByRole('button', { name: `${name} (3)` }));
    search('x');
    await waitFor(() => expect([names(), boxes(), info()]).toEqual([['a', 'b'], [false, false], 'RANGER_SOACCU: showing 2 of 3 rows'])); // not the mark of Data
    // Space and the box; the count, Only marked; another table has its own marks and the first one keeps them
    fireEvent.click(screen.getByText('b'));
    fireEvent.keyDown(screen.getByText('b'), { key: ' ' });
    expect([boxes(), info()]).toEqual([[false, true], 'RANGER_SOACCU: showing 2 of 3 rows, 1 markedOnly markedUnmark all']);
    table('RANGER_SOGEN');
    await waitFor(() => expect(info()).toBe('RANGER_SOGEN: showing 2 of 3 rows'));
    fireEvent.keyDown(document.querySelector('[data-rows-area="terms"]'), { key: ' ' }); // the cell chosen in the other table
    expect(boxes()).toEqual([false, false]);
    fireEvent.click(document.querySelector('td.mark input'));
    table('RANGER_SOACCU');
    await waitFor(() => expect([boxes(), info()]).toEqual([[false, true], 'RANGER_SOACCU: showing 2 of 3 rows, 1 markedOnly markedUnmark all']));
    // Only marked: a new query of the marked ones; one unmarked stays until the next query, the last one turns it off
    fireEvent.click(document.querySelector('td.mark input')); // a and b
    fireEvent.click(screen.getByRole('checkbox', { name: 'Only marked' }));
    await waitFor(() => expect(StepRows).toHaveBeenLastCalledWith([], 'RANGER_SOACCU', ['x'], false, 100, [all[1], all[0]]));
    await waitFor(() => expect(info()).toBe('RANGER_SOACCU: showing 2 of 2 rows, 2 markedOnly markedUnmark all'));
    const asked = TermRows.mock.calls.length + StepRows.mock.calls.length;
    fireEvent.click(document.querySelector('td.mark input'));
    expect([names(), info(), TermRows.mock.calls.length + StepRows.mock.calls.length]).toEqual([['a', 'b'], 'RANGER_SOACCU: showing 2 of 2 rows, 1 markedOnly markedUnmark all', asked]);
    // Copy Data asks all or only the marked of this table; Esc copies nothing
    const press = (name) => fireEvent.click(within(document.querySelector('.terms-actions')).getByRole('button', { name }));
    press('Copy Data');
    let dialog = await screen.findByRole('dialog', { name: 'Copy' });
    expect([dialog.querySelector('p').textContent, buttonTexts(dialog)]).toEqual(['Copy all rows found in this table or only the 1 marked?', ['✕', 'All found', 'Only the 1 marked', 'Cancel']]);
    fireEvent.keyDown(window, { key: 'Escape' });
    await waitFor(() => expect(screen.queryByRole('dialog')).toBeNull());
    expect(ClipboardSetText).not.toHaveBeenCalled();
    press('Copy Data');
    fireEvent.click(within(await screen.findByRole('dialog')).getByRole('button', { name: 'Only the 1 marked' }));
    await waitFor(() => expect(ClipboardSetText).toHaveBeenLastCalledWith('NAME\r\nb'));
    // Save (and Export...): the marks of every table; all found = the result as it is
    press('Save');
    dialog = await screen.findByRole('dialog', { name: 'Export' });
    expect(dialog.querySelector('p').textContent).toBe('Export all rows found or only the 2 marked?');
    fireEvent.click(within(dialog).getByRole('button', { name: 'Only the 2 marked' }));
    await waitFor(() => expect(ExportTerms).toHaveBeenLastCalledWith({ ...found(['x']), marks: { RANGER_SOACCU: [all[1]], RANGER_SOGEN: [all[0]] } }, false, 'xlsx'));
    await waitFor(() => expect(screen.queryByRole('dialog')).toBeNull());
    press('Save');
    fireEvent.click(within(await screen.findByRole('dialog', { name: 'Export' })).getByRole('button', { name: 'All found' }));
    await waitFor(() => expect(ExportTerms).toHaveBeenLastCalledWith(found(['x']), false, 'xlsx'));
    await waitFor(() => expect(screen.queryByRole('dialog')).toBeNull());
    // In results: the mark of a row the step still finds stays, the other goes, and with it Only marked
    fireEvent.click(document.querySelector('td.mark input')); // a and b again
    fireEvent.click(screen.getByRole('radio', { name: 'In results' }));
    left = [all[0]];
    search('y');
    await waitFor(() => expect([names(), boxes(), info()]).toEqual([['a'], [true], 'RANGER_SOACCU: showing 1 of 1 row, 1 markedOnly markedUnmark all']));
    fireEvent.contextMenu(screen.getByText('a', { selector: 'td' }));
    fireEvent.click(item('Unmark all rows'));
    await waitFor(() => expect([boxes(), info()]).toEqual([[false], 'RANGER_SOACCU: showing 1 of 3 rows']));
    // owner 31/12: Unmark all, beside Only marked, does the same as the item of the cell menu and goes away with the marks
    fireEvent.click(document.querySelector('td.mark input'));
    fireEvent.click(screen.getByRole('button', { name: 'Unmark all' }));
    await waitFor(() => expect([boxes(), info(), screen.queryByRole('button', { name: 'Unmark all' })]).toEqual([[false], 'RANGER_SOACCU: showing 1 of 3 rows', null]));
    expect(LANGS.map((l) => translate(l, 'terms.unmark'))).toEqual(['Unmark all', 'Desmarcar todas', 'Desmarcar todas']);
    // a new search drops the marks (the ones of the other table too); the Data tab still has its own
    fireEvent.click(document.querySelector('td.mark input'));
    expect(screen.getByRole('checkbox', { name: 'Only marked' }).checked).toBe(false); // off since the last mark went
    fireEvent.click(screen.getByRole('radio', { name: 'New search' }));
    window.go.main.App.SearchTerms.mockRejectedValueOnce(new Error('broken'));
    search('w'); // one that fails gives the result back with its mark
    await screen.findAllByText(/broken/);
    await waitFor(() => expect([boxes(), info()]).toEqual([[true], 'RANGER_SOACCU: showing 1 of 3 rows, 1 markedOnly markedUnmark all']));
    search('z');
    await waitFor(() => expect([boxes(), info()]).toEqual([[false], 'RANGER_SOACCU: showing 1 of 3 rows']));
    press('Save');
    await waitFor(() => expect(ExportTerms).toHaveBeenLastCalledWith(found(['z']), false, 'xlsx')); // no mark, no question
    fireEvent.click(screen.getByRole('tab', { name: 'Data' }));
    expect(document.querySelectorAll('td.mark input:checked')).toHaveLength(1);
    expect(LANGS.map((l) => [translateN(l, 'terms.askCopy', 1, 1), translateN(l, 'terms.askExport', 2, 2), translate(l, 'terms.allFound'), translateN(l, 'terms.markedRows', 2, 2)]).slice(1)).toEqual([
      ['Copiar todas as linhas encontradas desta tabela ou só a 1 marcada?', 'Exportar todas as linhas encontradas ou só as 2 marcadas?', 'Todas as encontradas', 'Só as 2 marcadas'],
      ['¿Copiar todas las filas encontradas de esta tabla o solo la 1 marcada?', '¿Exportar todas las filas encontradas o solo las 2 marcadas?', 'Todas las encontradas', 'Solo las 2 marcadas'],
    ]);
  });

  // owner 16/12 (request 102): the empty box shows, in the hint tone, the rule and 3 examples of each mode in 3 columns,
  // the chosen mode first; they go when the box has text, as a placeholder, and take no click. 14h: only the mode and its
  // short rule, two or more cells found and not found; 14h10: the two side by side, of one width, in normal weight
  it('shows the rules of both modes in the empty terms box, the chosen one on top, and hides them with text', async () => {
    render(<App />);
    openDefault();
    await screen.findByText('Alpha');
    fireEvent.click(screen.getByRole('tab', { name: 'Advanced Search' }));
    const box = screen.getByLabelText('Advanced Search');
    const rules = () => [...document.querySelectorAll('.terms-rule')].map((b) => [...b.children].map((c) => c.textContent));
    // owner 16/12 ~14h58: 2 examples a mode (17/12: 3) (the number row stays in How the search compares); Exact does not find "ABC"
    expect(rules()).toEqual([
      ['Exact: the whole cell equals the term', 'ABC-123', 'finds: ABC-123, abc-123', 'does not find: ABC-1234, AB', 'ação', 'finds: Ação, ACAO', 'does not find: reação, ações', 'U9A', 'finds: U9A, u9a', 'does not find: U19A, U9A1'],
      ['Contains: the cell contains the term', 'ABC', 'finds: ABC-123, xabcx', 'does not find: AB-C, A BC', 'ação', 'finds: Reação, ACAO 1', 'does not find: aça, ações', 'U9', 'finds: U9A, XU9', 'does not find: U19A, U 9'],
    ]);
    expect([box.getAttribute('placeholder'), box.getAttribute('aria-describedby'), document.querySelector('.terms-rules').getAttribute('aria-hidden')]).toEqual([null, 'terms-rules', 'true']);
    fireEvent.click(within(document.querySelector('.terms-head')).getByRole('radio', { name: 'Contains' }));
    expect(rules().map((b) => b[0].split(':')[0])).toEqual(['Contains', 'Exact']);
    fireEvent.change(box, { target: { value: 'x' } });
    expect([document.querySelector('.terms-rules'), box.getAttribute('aria-describedby')]).toEqual([null, null]);
    fireEvent.change(box, { target: { value: '' } });
    expect(rules()).toHaveLength(2);
    const css = readCss().replace(/\r\n/g, '\n').replace(/\/\*[\s\S]*?\*\//g, '');
    const rule = css.match(/\n\.terms-rules \{([^}]*)\}/)?.[1] ?? '';
    // ~14h58: the frames wrap (flex) when both do not fit whole, the chosen one stays alone on the line in view; owner 17/12: --hint
    expect(['pointer-events: none;', 'color: var(--hint);', 'flex-wrap: wrap;', 'font-weight: normal;'].map((d) => rule.includes(d))).toEqual([true, true, true, true]);
  });

  // owner 16/12 (request 102): the ? of the label line opens "How the search compares": the tip of the modes, the
  // examples of the box in a table (4 since ~14h58: the number row left, its rule stays here) and the rules; the Close of
  // the app has the focus (Enter), Esc closes it
  it('opens How the search compares from the ? and closes it with Esc', async () => {
    render(<App />);
    openDefault();
    await screen.findByText('Alpha');
    fireEvent.click(screen.getByRole('tab', { name: 'Advanced Search' }));
    fireEvent.click(screen.getByRole('button', { name: 'How the search compares' }));
    const dialog = screen.getByRole('dialog', { name: 'How the search compares' });
    const texts = (sel) => [...dialog.querySelectorAll(sel)].map((c) => c.textContent);
    expect([texts('p'), texts('th'), texts('tbody tr').length, texts('tbody tr:nth-child(4) td'), texts('tbody tr:nth-child(6) td'), texts('li')]).toEqual([
      [en('terms.matchTip')], ['Mode', 'Term', 'Finds', 'Does not find'], 6, ['Contains', 'ABC', 'ABC-123, xabcx', 'AB-C, A BC'], ['Contains', 'U9', 'U9A, XU9', 'U19A, U 9'], // 3 a mode (owner 17/12)
      [en('terms.howLines'), en('terms.howIgnored'), en('terms.howNumbers'), en('terms.howWhere')],
    ]);
    expect([closeButton(dialog), document.querySelector('main.content').hasAttribute('inert')]).toEqual([document.activeElement, true]);
    fireEvent.keyDown(window, { key: 'Escape' });
    expect(screen.queryByRole('dialog')).toBeNull();
  });

  // standard item 17: texts of Rust/Zig; with the search active a table export asks: whole table or only the rows found
  it('asks whole table or only the rows found before exporting a searched table', async () => {
    const ExportTable = vi.fn(async () => wrote('C:\\out\\t.csv'));
    const GetRowCount = vi.fn(async (_t, _f, search) => (search ? 1 : 2));
    global.window = Object.assign(window, { go: { main: { App: { ...bridge, ExportTable, GetRowCount, GetBootstrap: vi.fn(async () => ({ searchScope: 'table' })) } } } });
    render(<App />);
    openDefault();
    await screen.findByText('Alpha');
    const exportCsv = () => pick('Export...', 'Current table', 'CSV...');
    exportCsv(); // no search: no question
    await waitFor(() => expect(ExportTable).toHaveBeenLastCalledWith('RANGER_SOACCU', 'csv', [], '', '', false));

    fireEvent.change(screen.getByLabelText('Search the table'), { target: { value: 'alp' } });
    fireEvent.keyDown(screen.getByLabelText('Search the table'), { key: 'Enter' });
    await screen.findByText(/row 1 of 1 found/);
    exportCsv();
    // dialog standard 1.4.1 (GO-A1..A3): titled Export with Python's question, the x of the title, the 3 buttons on the
    // right (the first starts the right group), Whole table focused (Enter)
    const dialog = await screen.findByRole('dialog', { name: 'Export' });
    expect(within(dialog).getByText('Export the whole table or only the 1 row found?')).toBeInTheDocument();
    expect(buttonTexts(dialog)).toEqual(['✕', 'Whole table', 'Only the 1 row found', 'Cancel']);
    expect(within(dialog).getByRole('button', { name: 'Whole table' })).toHaveFocus();
    expect(within(dialog).getByRole('button', { name: 'Whole table' }).className).toBe('end');
    fireEvent.click(within(dialog).getByRole('button', { name: 'Close' })); // the x = Cancel: nothing exported
    await waitFor(() => expect(screen.queryByRole('dialog')).not.toBeInTheDocument());
    expect(ExportTable).toHaveBeenCalledTimes(1);
    exportCsv();
    fireEvent.click(within(await screen.findByRole('dialog', { name: 'Export' })).getByRole('button', { name: 'Only the 1 row found' }));
    await waitFor(() => expect(ExportTable).toHaveBeenLastCalledWith('RANGER_SOACCU', 'csv', [], 'alp', '', false));
    exportCsv();
    fireEvent.click(await screen.findByRole('button', { name: 'Whole table' }));
    await waitFor(() => expect(ExportTable).toHaveBeenLastCalledWith('RANGER_SOACCU', 'csv', [], '', '', false));
    expect(ExportTable).toHaveBeenCalledTimes(3);
    exportCsv();
    await screen.findByRole('dialog', { name: 'Export' });
    fireEvent.keyDown(window, { key: 'Escape' }); // Esc = Cancel: nothing exported
    await waitFor(() => expect(screen.queryByRole('dialog')).not.toBeInTheDocument());
    expect(ExportTable).toHaveBeenCalledTimes(3);
    expect(translateN('pt-BR', 'exportAsk.found', 5, 5)).toBe('Só as 5 linhas encontradas');
    expect(translate('pt-BR', 'export.table')).toBe('Tabela atual');
    expect(LANGS.map((l) => translateN(l, 'exportAsk.text', 12345, 12345))).toEqual([
      'Export the whole table or only the 12,345 rows found?',
      'Exportar a tabela inteira ou só as 12.345 linhas encontradas?',
      '¿Exportar la tabla entera o solo las 12.345 filas encontradas?',
    ]);
    expect(LANGS.map((l) => translate(l, 'exportAsk.title'))).toEqual(['Export', 'Exportar', 'Exportar']);
  });

  // owner 31/12: the file has the order of the grid, for the whole table and for the rows found
  it('exports the current table in the order of its grid', async () => {
    const ExportTable = vi.fn(async () => wrote('C:\\out\\t.csv'));
    global.window = Object.assign(window, { go: { main: { App: { ...bridge, ExportTable, GetBootstrap: vi.fn(async () => ({ searchScope: 'table' })) } } } });
    render(<App />);
    openDefault();
    await screen.findByText('Alpha');
    for (const desc of [false, true]) {
      fireEvent.click(screen.getByRole('columnheader', { name: /NAME/ }));
      await waitFor(() => expect(bridge.GetTableData.mock.lastCall.slice(5)).toEqual(['NAME', desc]));
      pick('Export...', 'Current table', 'CSV...');
      await waitFor(() => expect(ExportTable).toHaveBeenLastCalledWith('RANGER_SOACCU', 'csv', [], '', 'NAME', desc));
      await waitFor(() => expect(screen.queryByRole('dialog')).toBeNull());
    }
    fireEvent.change(screen.getByLabelText('Search the table'), { target: { value: 'alp' } });
    fireEvent.keyDown(screen.getByLabelText('Search the table'), { key: 'Enter' });
    await screen.findByText(/found/);
    pick('Export...', 'Current table', 'CSV...');
    fireEvent.click(await screen.findByRole('button', { name: 'Only the 2 rows found' }));
    await waitFor(() => expect(ExportTable).toHaveBeenLastCalledWith('RANGER_SOACCU', 'csv', [], 'alp', 'NAME', true));
  });

  // owner 01/12: Cancel came out at the right of the box (480 px box, 3 buttons of the longest text). As Python's
  // found_rows_box: the 3 buttons one size, the longest of their texts in the 3 languages (the count included), and the
  // box as wide as they are, the window the only limit (jsdom has no layout: the rule is checked; the screen by capture)
  it('keeps the three buttons of the export question inside its box', async () => {
    const GetRowCount = vi.fn(async (_t, _f, search) => (search ? 1234567 : 2000000));
    global.window = Object.assign(window, { go: { main: { App: { ...bridge, ExportTable: vi.fn(async () => ''), GetRowCount, GetBootstrap: vi.fn(async () => ({ searchScope: 'table' })) } } } });
    render(<App />);
    openDefault();
    await screen.findByText('Alpha');
    fireEvent.change(screen.getByLabelText('Search the table'), { target: { value: 'alp' } });
    fireEvent.keyDown(screen.getByLabelText('Search the table'), { key: 'Enter' });
    await screen.findByText(/of 1,234,567 found/);
    pick('Export...', 'Current table', 'CSV...');
    const dialog = await screen.findByRole('dialog', { name: 'Export' });
    const buttons = within(dialog).getAllByRole('button').slice(1); // after the x of the title
    expect(buttons.map((b) => b.querySelector('.sized > span').textContent)).toEqual(['Whole table', 'Only the 1,234,567 rows found', 'Cancel']);
    // one size: each button holds the same 9 texts (3 buttons x 3 languages), the count in the format of each language,
    // and the texts of the top bar (dialog standard 1.4.1, decision 2)
    const texts = (b) => [...b.querySelectorAll('.sized > .ghost')].map((s) => s.textContent);
    expect(texts(buttons[0])).toHaveLength(new Set([...LANGS.flatMap((l) => [translate(l, 'exportAsk.all'), translateN(l, 'exportAsk.found', 1234567, 1234567), translate(l, 'job.cancel')]), ...SAME_BUTTONS]).size);
    expect(texts(buttons[0])).toContain('Só as 1.234.567 linhas encontradas');
    expect(texts(buttons[1])).toEqual(texts(buttons[0]));
    expect(texts(buttons[2])).toEqual(texts(buttons[0]));
    // the box grows to its buttons (no fixed 480 px, no 640 px cap); in a window narrower than them they wrap
    expect(dialog.classList.contains('ask')).toBe(true);
    const css = readCss().replace(/\r\n/g, '\n').replace(/\/\*[\s\S]*?\*\//g, '');
    const rule = (sel) => css.match(new RegExp(`(?:^|\\n)${sel.replace(/[.*]/g, '\\$&')} \\{([^}]*)\\}`))?.[1] ?? '';
    expect(rule('.about.ask')).toMatch(/width: fit-content;/); // max-content made the backdrop grid wider than a 720 px window (Edge test)
    expect(rule('.about.ask')).toMatch(/max-width: 100%;/);
    expect(rule('.about.ask .col-actions')).toMatch(/flex-wrap: wrap;/);
  });

  it('selects a cell by focus and opens its menu from the keyboard', async () => {
    render(<App />);
    openDefault();
    const cell = await screen.findByText('Beta');
    fireEvent.focus(cell);
    expect(cell).toHaveAttribute('aria-selected', 'true');
    fireEvent.contextMenu(cell); // menu key: no mouse position
    expect(screen.getByRole('menu', { name: 'Cell' }).style.left).not.toBe('0px');
    fireEvent.click(screen.getByRole('menuitem', { name: 'Filter by this value' }));
    await waitFor(() => expect(bridge.GetTableData).toHaveBeenLastCalledWith('RANGER_SOACCU', 100, [{ column: 'NAME', value: 'Beta' }], '', 0, '', false));
  });

  it('moves by the arrows in the grid, the table list, the tabs, the menu bar and a menu', async () => {
    render(<App />);
    openDefault();
    const key = (k, el = document.activeElement) => fireEvent.keyDown(el, { key: k });
    const focused = () => [document.activeElement.textContent, document.activeElement.getAttribute('aria-selected')];
    key('ArrowDown', await screen.findByText('Alpha'));
    expect(focused()).toEqual(['Beta', 'true']);
    key('ArrowLeft');
    expect(focused()).toEqual(['2', 'true']);
    key('ArrowDown', within(screen.getByRole('navigation', { name: 'Tables' })).getByRole('button', { name: 'RANGER_SOACCU' }));
    await waitFor(() => expect(bridge.GetTableData.mock.lastCall[0]).toBe('RANGER_SOGEN'));
    expect(document.activeElement).toHaveAttribute('aria-current', 'true');
    key('ArrowRight', screen.getByRole('tab', { name: /Data/ }));
    expect([screen.getByRole('tab', { name: /Schema/ }).getAttribute('aria-selected'), document.activeElement.textContent]).toEqual(['true', 'Schema']);
    key('ArrowDown', screen.getByRole('button', { name: 'File' })); // opens File and enters it
    expect(document.activeElement).toHaveTextContent('Open... Ctrl+O');
    key('ArrowUp'); // from the first item to the last
    expect(document.activeElement).toHaveTextContent('Exit Ctrl+Q');
    key('ArrowRight'); // the next menu of the bar, open, on its first enabled item (Schema: no cell to copy)
    expect([screen.queryByRole('menu', { name: 'File' }), document.activeElement.textContent]).toEqual([null, 'Copy the whole log']);
  });

  // jsdom has no layout, so the rules themselves are checked: 1.2.0 cut "RANGER_SOSTAT" to "RAN..." and the table
  // list and the Columns list used "..." for long names
  it('never cuts a name with "...": table title, headers, table list, Columns list', () => {
    const css = readCss().replace(/\r\n/g, '\n').replace(/\/\*[\s\S]*?\*\//g, '');
    const rule = (sel) => css.match(new RegExp(`(?:^|\\n)${sel.replace(/[.*]/g, '\\$&')} \\{([^}]*)\\}`))?.[1] ?? '';
    // 1.5.2: the bar lost its table title (it was 'flex: none' and 'white-space: normal' so the name was never cut);
    // the name is now only in the line under the grid, which has no "..." rule
    expect(rule('.content-bar h2')).toBe('');
    // PR 32: '.info' alone never matched; owner 14/12: the line under the grid in the text color, the empty notes muted
    expect([rule('.info'), rule('.empty')]).toEqual(['\n  margin: 0;\n  color: var(--text);\n', '\n  margin: 0;\n  color: var(--muted);\n  padding: 16px;\n']); // 1.5.3: one .empty block
    expect(rule('.content-bar')).toMatch(/flex-wrap: wrap/), expect([rule('.table-container'), rule('footer.info')]).toEqual([expect.stringMatching(/overflow-x: scroll/), expect.stringMatching(/display: flex/)]); // owner 09/12
    const cells = rule('th,\ntd');
    expect(cells).toMatch(/white-space: nowrap/);
    expect(cells + rule('th')).not.toMatch(/max-width|text-overflow|overflow: hidden/);
    // the status bar is the only line that ends with "…", its tip holds the whole text (dialog standard 1.4.1, decision
    // 7); 1.5.3: the SQL error beside Run breaks into lines, as Python, Rust and Zig; names are never cut; 1.5.11: the
    // line of a step too, all its terms in the tip, as Python
    const errorLines = ['.status', '.terms-step'].map((s) => `\n${s} {${rule(s)}}`);
    expect(errorLines.reduce((rest, r) => rest.replace(r, ''), css)).not.toMatch(/text-overflow/);
    expect(rule('.sql-error')).toMatch(/flex: 1 1 0;[^]*overflow-wrap: anywhere;/);
    // review 30/11: the table list keeps the whole name on one line and scrolls sideways (as Python and Zig)
    expect(rule('.table-item')).toMatch(/white-space: nowrap/);
    expect(rule('.table-item')).not.toMatch(/overflow: hidden/);
    expect(rule('.sidebar ul')).toMatch(/overflow: auto/);
    expect(rule('.col-list label span')).toMatch(/overflow-wrap: anywhere/);
    expect(rule('.col-list label span')).not.toMatch(/nowrap|overflow: hidden/);
    // the chosen table without bold, the tabs underlined (all in the text color, normal weight: owner 10/12), Run under the SQL box (as the other three)
    const chosen = rule(".table-item\\[aria-current='true'\\]"); // [ ] escaped: rule() escapes only . and *
    expect(chosen).toMatch(/background: var\(--accent\)/);
    expect(chosen + rule('.view-tabs button') + rule(".view-tabs button\\[aria-selected='true'\\]")).not.toMatch(/font-weight|color: var\(--muted\)/);
    expect(rule(".view-tabs button\\[aria-selected='true'\\]")).toMatch(/border-bottom-color: var\(--mark\)/);
    expect(rule('.sql-bar') + rule('.schema th,\n.schema td')).toMatch(/flex-direction: column[^]*padding: 3px 11px;/); // Schema: the 5 px of the grids + 6 (owner 10/12)
  });

  // coordinator 26/11: the box of the terms and the one of the terms not found use the app font (Segoe UI 14 px), not
  // the monospace of a textarea, as in the Python and Zig versions
  it('writes the term boxes in the app font', () => {
    const css = readCss().replace(/\r\n/g, '\n').replace(/\/\*[\s\S]*?\*\//g, '');
    const rule = (sel) => css.match(new RegExp(`(?:^|\\n)${sel.replace(/[.*]/g, '\\$&')} \\{([^}]*)\\}`))?.[1] ?? '';
    expect(rule('.terms-missing textarea')).toMatch(/font: inherit;/);
    expect(rule('.terms-missing textarea')).not.toMatch(/monospace|Consolas/);
  });

  // standard 18e (owner 26/11): one font, Segoe UI 14 px, in every tab, box, grid and label: the body sets it, every
  // other rule inherits it (SQL box, Log, titles included); no monospace, no other size
  it('uses one font, Segoe UI; sizes only from the App.css variables (text 14, tabs 15, row numbers 13; owner 10/12)', () => {
    const css = readCss().replace(/\r\n/g, '\n').replace(/\/\*[\s\S]*?\*\//g, '');
    const fonts = [...css.matchAll(/\bfont:\s*([^;]+);/g)].map((m) => m[1]);
    expect(fonts.filter((f) => f !== 'inherit')).toEqual(["var(--font-size)/1.4 'Segoe UI', system-ui, -apple-system, 'Roboto', sans-serif"]);
    expect([...new Set([...css.matchAll(/(?<!-)\bfont-size:\s*([^;]+);/g)].map((m) => m[1]))].sort()).toEqual(['inherit', 'var(--font-size)', 'var(--font-size-small)', 'var(--font-size-tab)']);
    expect(css).toMatch(/--font-size: 14px;\s*--font-size-tab: 15px;\s*--font-size-small: 13px;/);
    expect(css).not.toMatch(/monospace|Consolas|font-family/);
  });

  // coordinator 26/11: the title "Not found (n)" is not bold, as in the Python and Zig versions
  it('writes the not found title not bold', () => {
    const css = readCss().replace(/\r\n/g, '\n').replace(/\/\*[\s\S]*?\*\//g, '');
    const rule = (sel) => css.match(new RegExp(`(?:^|\\n)${sel.replace(/[.*]/g, '\\$&')} \\{([^}]*)\\}`))?.[1] ?? '';
    expect(rule('.terms-missing h3')).toMatch(/font-weight: normal;/);
  });

  // owner 26/11 (13f): no button larger than the others to show rank: the Run button of the SQL tab keeps its height
  // (not stretched to the SQL field), the default button is not bold, Run and Search terms look as the rest
  it('makes no button larger than the others', async () => {
    const css = readCss().replace(/\r\n/g, '\n').replace(/\/\*[\s\S]*?\*\//g, '');
    const rule = (sel) => css.match(new RegExp(`(?:^|\\n)${sel.replace(/[.*]/g, '\\$&')} \\{([^}]*)\\}`))?.[1] ?? '';
    expect(rule('.sql-bar') + rule('.sql-bar textarea')).toMatch(/align-items: flex-start[^]*min-height: 100px/); // 19 x 1: the SQL box 100 px in the 4
    expect(rule('button.primary') + rule('.sized > .ghost')).not.toMatch(/font-weight|padding|font-size/);
    render(<App />);
    openDefault();
    await screen.findByText('Alpha');
    fireEvent.click(screen.getByRole('tab', { name: 'SQL' }));
    expect(screen.getByRole('button', { name: 'Run' }).className).toBe('');
    fireEvent.click(screen.getByRole('tab', { name: 'Advanced Search' }));
    expect(screen.getByRole('button', { name: 'Search' }).className).toBe('primary'); // standard 22: highlighted, same size
  });

  // 1.5.0 (SPEC_142 item 1): Templates... at the left of Run; its menu has the 7 templates with the open table and its
  // first column; the one picked goes to the box (alone, or at the end after a blank line) and never runs
  it('puts a SQL template in the box without erasing or running it', async () => {
    const pt = (k, ...a) => translate('pt-BR', k, ...a);
    // no table open: the words of the language; a quote in a name is doubled
    expect(sqlTemplates('', '', pt)[1]).toEqual(['Filtrar por texto', `SELECT * FROM "tabela" WHERE CAST("coluna" AS VARCHAR) ILIKE '%texto%' LIMIT 100;`]);
    expect(sqlTemplates('a"b', 'c d', pt)[6][1]).toBe(`SELECT COUNT(*) AS total, COUNT(*) FILTER (WHERE "c d" IS NULL OR trim(CAST("c d" AS VARCHAR)) = '') AS vazios FROM "a""b";`);
    const RunQuery = vi.fn(async () => ({ columns: [], rows: [], more: false }));
    global.window = Object.assign(window, { go: { main: { App: { ...bridge, RunQuery } } } });
    render(<App />);
    openDefault();
    await screen.findByText('Alpha');
    fireEvent.click(screen.getByRole('tab', { name: 'SQL' }));
    const box = screen.getByLabelText('SQL');
    const button = screen.getByRole('button', { name: 'Templates...' });
    expect(button.parentElement.nextElementSibling).toBe(screen.getByRole('button', { name: 'Run' }));
    fireEvent.click(button);
    const labels = ['Preview rows', 'Filter by text', 'Sort by column', 'Count by value', 'Duplicate values', 'Distinct values', 'Count empty or null'];
    expect(within(screen.getByRole('menu', { name: 'Templates...' })).getAllByRole('menuitem').map((b) => b.textContent)).toEqual(labels);
    fireEvent.click(screen.getByRole('menuitem', { name: 'Preview rows' }));
    expect(box).toHaveValue('SELECT * FROM "RANGER_SOACCU" LIMIT 100;');
    expect(box).toHaveFocus();
    expect(screen.queryByRole('menu')).toBeNull();
    fireEvent.click(button);
    fireEvent.click(screen.getByRole('menuitem', { name: 'Count by value' }));
    expect(box).toHaveValue('SELECT * FROM "RANGER_SOACCU" LIMIT 100;\n\nSELECT "ID", COUNT(*) AS total FROM "RANGER_SOACCU" GROUP BY "ID" ORDER BY total DESC LIMIT 100;');
    // the SQL already there without a semicolon gets one: both commands run (1.5.1; it was a syntax error)
    fireEvent.change(box, { target: { value: 'SELECT 1 \n' } });
    fireEvent.click(button);
    fireEvent.click(screen.getByRole('menuitem', { name: 'Preview rows' }));
    expect(box).toHaveValue('SELECT 1;\n\nSELECT * FROM "RANGER_SOACCU" LIMIT 100;');
    // after a "--" comment at the end the semicolon goes on the next line (on the same line the comment would swallow it)
    expect([withTemplate('SELECT 1 -- a', 'X'), withTemplate('SELECT 1; -- a;', 'X')]).toEqual(['SELECT 1 -- a\n;\n\nX', 'SELECT 1; -- a;\n;\n\nX']);
    expect(RunQuery).not.toHaveBeenCalled();
  });

  // audit items 3 and 16: late answers of an older table, query or file must not show, and Export must not
  // keep the SQL of the previous file
  it('drops late answers and forgets the previous file', async () => {
    const later = () => {
      let resolve;
      const promise = new Promise((r) => (resolve = r));
      return { promise, resolve };
    };
    const slowTable = later();
    const slowQuery = later();
    const GetTableData = vi.fn(async (table) => (table === 'RANGER_SOGEN' && slowTable.armed ? slowTable.promise : rows));
    const RunQuery = vi.fn((q) => (q === 'slow' ? slowQuery.promise : Promise.resolve({ columns: ['n'], rows: [{ n: 'fast' }], more: false })));
    const CancelJob = vi.fn(async () => {});
    global.window = Object.assign(window, { go: { main: { App: { ...bridge, GetTableData, RunQuery, CancelJob } } } });
    render(<App />);
    openDefault();
    await screen.findByText('Alpha');

    // table B answers late, after table A was chosen again: A stays
    slowTable.armed = true;
    fireEvent.click(screen.getByRole('button', { name: 'RANGER_SOGEN' }));
    fireEvent.click(screen.getByRole('button', { name: 'RANGER_SOACCU' }));
    await waitFor(() => expect(GetTableData).toHaveBeenLastCalledWith('RANGER_SOACCU', 100, [], '', 0, '', false));
    slowTable.resolve([{ ID: 9, NAME: 'Late' }]);
    await screen.findByText('Alpha');
    expect(screen.queryByText('Late')).not.toBeInTheDocument();

    // a slow query replaced by a fast one: Cancel while running, the late slow answer is dropped
    fireEvent.click(screen.getByRole('tab', { name: 'SQL' }));
    fireEvent.change(screen.getByLabelText('SQL'), { target: { value: 'slow' } });
    fireEvent.click(screen.getByRole('button', { name: 'Run' }));
    fireEvent.click(await screen.findByRole('button', { name: 'Cancel' }));
    expect(CancelJob).toHaveBeenCalled();
    fireEvent.change(screen.getByLabelText('SQL'), { target: { value: 'fast' } });
    fireEvent.keyDown(screen.getByLabelText('SQL'), { key: 'Enter', ctrlKey: true });
    expect(await screen.findByText('fast')).toBeInTheDocument();
    slowQuery.resolve({ columns: ['n'], rows: [{ n: 'slow answer' }], more: false });
    await waitFor(() => expect(screen.getByRole('button', { name: 'Run' })).toBeInTheDocument());
    expect(screen.queryByText('slow answer')).not.toBeInTheDocument();

    // another file: the SQL result of the previous one can no longer be exported
    fireEvent.click(screen.getByRole('button', { name: 'Export...' }));
    expect(item('SQL result')).toBeEnabled();
    fireEvent.click(screen.getByRole('button', { name: 'Export...' }));
    openDefault();
    await waitFor(() => expect(bridge.LoadDatabase).toHaveBeenCalledTimes(2));
    await screen.findByText('Alpha');
    fireEvent.click(screen.getByRole('button', { name: 'Export...' }));
    expect(item('SQL result')).toBeDisabled();
  });

  it('describes progress by table or by row', () => {
    expect(progressText('Loading', null, en)).toBe('Loading'); // no "..." (owner's rule)
    expect(progressText('Loading', { done: 12, total: 287, label: 'RANGER_SOSTAT' }, en)).toBe('Loading RANGER_SOSTAT - 12 of 287');
    expect(progressText('Exporting', { done: 5000, total: 0, label: 'Result' }, en)).toBe('Exporting Result - 5,000'); // thousands mark (review 1.4.1)
  });

  it('puts the thousands mark in every count of a text, as Python and Tauri (review 1.4.1)', () => {
    expect([
      translateN('en', 'status.loaded', 5381, 'DB3', 5381),
      translateN('pt-BR', 'sql.rows', 5381, 5381),
      translateN('es', 'mark.count', 1200, 1200),
      translate('en', 'terms.progress', 1, 1500, 'T'),
      translateN('en', 'sql.rows', 1, 1),
    ]).toEqual(['Loaded: DB3 (5,381 tables)', '5.381 linhas', translate('es', 'mark.count', '1.200'), 'Searching terms: table 1 of 1,500 (T)', '1 row']); // 1.5.3: the SQL count beside Run
  });

  // every copy of the screen reaches the clipboard through clipText: in the Windows webview (its user agent) a line
  // break inside a cell or a log message goes out as CRLF; the Wails clipboard, the browser one without the runtime
  // (review 30/11: proven by running the App, no longer by reading App.tsx)
  const NOTE_ROW = { ID: 1, NAME: 'line1\nline2' };
  const WINDOWS_UA = 'Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/142.0.0.0 Safari/537.36 Edg/142.0.0.0';
  const LINUX_UA = 'Mozilla/5.0 (X11; Linux x86_64) AppleWebKit/605.1.15 (KHTML, like Gecko)';
  const withAgent = async (ua, run) => {
    Object.defineProperty(navigator, 'userAgent', { value: ua, configurable: true });
    try {
      await run();
    } finally {
      delete navigator.userAgent; // the jsdom one again
    }
  };

  it('copies with CRLF on Windows (a cell with line breaks too), as Python, Tauri and Zig (review 1.4.1)', async () => {
    expect(clipText('line1\nline2\r\nline3', true)).toBe('line1\r\nline2\r\nline3');
    expect(clipText('a\nb', false)).toBe('a\nb');
    const res = {
      terms: ['LINE1', 'X1', 'X2'], repeated: 0, hits: [{ term: 'LINE1', table: 'RANGER_SOACCU', rows: 1 }],
      tables: [{ table: 'RANGER_SOACCU', rows: 1 }], notFound: ['X1', 'X2'],
    };
    const ClipboardSetText = vi.fn(async () => true);
    let goLog;
    const EventsOn = vi.fn((name, cb) => {
      if (name === 'log') goLog = cb;
      return () => {};
    });
    const api = {
      ...bridge,
      // Go's texts, here with a line break to see it go out: the command of the display warning and the file name the
      // status bar gives
      GetBootstrap: vi.fn(async () => ({ display: { text: 'X11 unavailable.', missing: '', distro: 'Debian', command: 'sudo apt install\nxwayland', help: 'https://x' } })),
      DatabaseName: vi.fn(async () => 'two\nlines.duckdb'), GetTableData: vi.fn(async () => [NOTE_ROW]),
      SearchTerms: vi.fn(async () => res),
      TermRows: vi.fn(async () => ({ columns: ['ID', 'NAME'], rows: [NOTE_ROW], more: false })),
    };
    global.window = Object.assign(window, { go: { main: { App: api } }, runtime: { ClipboardSetText, EventsOn } });
    await withAgent(WINDOWS_UA, async () => {
      // each action copies once more, this text
      const copies = async (action, text) => {
        const before = ClipboardSetText.mock.calls.length;
        action();
        await waitFor(() => expect(ClipboardSetText).toHaveBeenCalledTimes(before + 1));
        expect(ClipboardSetText).toHaveBeenLastCalledWith(text);
      };
      render(<App />);
      const warning = await screen.findByRole('alertdialog');
      await copies(() => fireEvent.click(within(warning).getByRole('button', { name: 'Copy' })), 'sudo apt install\r\nxwayland');
      fireEvent.click(within(warning).getByRole('button', { name: 'OK' }));
      fireEvent.click(screen.getByRole('button', { name: 'Show the log' })); // open: the status bar shows the status, not the warning
      openDefault();
      await screen.findByText('line1 line2');
      const fromStatusMenu = () => {
        fireEvent.contextMenu(screen.getByRole('status'));
        fireEvent.click(screen.getByRole('menuitem', { name: 'Copy' }));
      };
      await copies(fromStatusMenu, 'Loaded: two\r\nlines.duckdb (2 tables)');
      const cell = () => screen.getByText('line1 line2');
      const fromCellMenu = (name) => () => {
        fireEvent.contextMenu(cell());
        fireEvent.click(item(name));
      };
      const VALUE = 'line1\r\nline2';
      const ROW = '1\t"line1\r\nline2"';
      await screen.findByText('line1 line2');
      await copies(fromCellMenu('Copy value'), VALUE);
      await copies(fromCellMenu('Copy row'), ROW);
      await copies(fromCellMenu('Copy row with header'), `ID\tNAME\r\n${ROW}`);
      await copies(() => fireEvent.keyDown(cell(), { key: 'c', ctrlKey: true }), VALUE);
      await copies(() => (fireEvent.keyDown(cell(), { key: 'C', ctrlKey: true, shiftKey: true }), pick('Edit', 'Copy row')), ROW); // no Ctrl+Shift+C (owner 10/12): one copy
      await copies(() => pick('Edit', 'Copy row with header'), `ID\tNAME\r\n${ROW}`);

      // the log: a message of several lines (an engine error), each line break CRLF; Edit > Copy log the same
      act(() => goLog(ENGINE_ERROR));
      const log = () => screen.getByRole('textbox', { name: 'Log' }).value;
      expect(log()).toContain('\n\nLINE 1: selec 1\n');
      await copies(() => fireEvent.click(screen.getByRole('button', { name: 'Copy all' })), log().replace(/\n/g, '\r\n'));
      await copies(() => pick('Edit', 'Copy the whole log'), log().replace(/\n/g, '\r\n')); // the log has one line more now (Copied)

      // Advanced Search: a cell of the rows found, Copy Data (every row found) and the terms not found
      fireEvent.click(screen.getByRole('tab', { name: 'Advanced Search' }));
      const box = screen.getByLabelText('Advanced Search');
      fireEvent.change(box, { target: { value: 'LINE1\nX1\nX2' } });
      fireEvent.keyDown(box, { key: 'Enter' });
      await screen.findByText('line1 line2');
      await copies(fromCellMenu('Copy value'), VALUE);
      await copies(fromCellMenu('Copy the rows found in this table'), `ID\tNAME\r\n${ROW}`);
      await copies(() => fireEvent.click(within(document.querySelector('.terms-actions')).getByRole('button', { name: 'Copy Data' })), `ID\tNAME\r\n${ROW}`);
      await copies(() => fireEvent.click(within(document.querySelector('.terms-missing')).getByRole('button', { name: 'Copy' })), 'X1\r\nX2');
    });
  });

  it('copies through the browser clipboard without the Wails runtime, and leaves LF as it is off Windows', async () => {
    const writeText = vi.fn(async () => {});
    Object.defineProperty(navigator, 'clipboard', { value: { writeText }, configurable: true });
    global.window = Object.assign(window, { go: { main: { App: { ...bridge, GetTableData: vi.fn(async () => [NOTE_ROW]) } } } });
    try {
      // Windows with no Wails runtime: the browser clipboard, CRLF
      await withAgent(WINDOWS_UA, async () => {
        const { unmount } = render(<App />);
        openDefault();
        fireEvent.contextMenu(await screen.findByText('line1 line2'));
        fireEvent.click(item('Copy value'));
        await waitFor(() => expect(writeText).toHaveBeenCalledWith('line1\r\nline2'));
        unmount();
      });
      // Linux (WebKitGTK): the Wails clipboard, the line break inside the cell kept as LF
      const ClipboardSetText = vi.fn(async () => true);
      window.runtime = { ClipboardSetText };
      await withAgent(LINUX_UA, async () => {
        render(<App />);
        openDefault();
        fireEvent.contextMenu(await screen.findByText('line1 line2'));
        fireEvent.click(item('Copy row with header'));
        await waitFor(() => expect(ClipboardSetText).toHaveBeenCalledWith('ID\tNAME\r\n1\t"line1\nline2"'));
      });
      expect(writeText).toHaveBeenCalledTimes(1); // with the runtime, never the browser clipboard
    } finally {
      delete navigator.clipboard;
    }
  });

  // review 16/12: the same file (F5) by its path text, as Python, Zig and Go SamePath
  // PR 35: the system decides (Windows: without case and / as \), not the shape of the path
  it('the same file: a Windows path without case and with / as \\, any other path exact', () => {
    expect([samePath('C:\\Dados\\A.db', 'c:/dados/a.db', true), samePath('\\\\srv\\x\\a.db', '//SRV/x/a.db', true), samePath('/d/A.db', '/d/a.db', true), samePath('C:\\d\\a.db', 'C:\\d\\b.db', true)]).toEqual([true, true, true, false]);
    expect([samePath('C:\\Dados\\A.db', 'c:/dados/a.db', false), samePath('//SRV/x/a.db', '//srv/x/a.db', false), samePath('/d/a.db', '/d/a.db', false)]).toEqual([false, false, true]);
  });

  it('formats a row as TAB-separated text that pastes right in Excel', () => {
    const row = { ID: 7, NAME: 'a\tb', NOTE: 'line1\nline2', Q: 'say "hi"', N: null };
    const cols = ['ID', 'NAME', 'NOTE', 'Q', 'N'];
    expect(tsvField('plain text')).toBe('plain text');
    expect(rowToTsv(cols, row, false)).toBe('7\t"a\tb"\t"line1\nline2"\t"say ""hi"""\t');
    expect(rowToTsv(['ID', 'N'], row, true)).toBe('ID\tN\r\n7\t');
    expect(rowToTsv(['A\tB'], { 'A\tB': 1 }, true)).toBe('"A\tB"\r\n1');
  });

  it('filters the table list with the same word rule', async () => {
    global.window = Object.assign(window, {
      go: { main: { App: { ...bridge, LoadDatabase: vi.fn(async () => ['RANGER_SOACCU', 'RANGER_SOGEN', 'TENSÃO_CAMPO']) } } },
    });
    render(<App />);
    openDefault();
    await screen.findByText('Alpha');
    // applied after a 300 ms pause in typing, like the Data search
    fireEvent.change(screen.getByLabelText('Filter 3 tables'), { target: { value: 'gen ranger' } });
    expect(screen.getByRole('button', { name: 'RANGER_SOACCU' })).toBeInTheDocument();
    await waitFor(() => expect(screen.queryByRole('button', { name: 'RANGER_SOACCU' })).not.toBeInTheDocument());
    expect(screen.getByRole('button', { name: 'RANGER_SOGEN' })).toBeInTheDocument();
    // Enter applies it at once
    fireEvent.change(screen.getByLabelText('Filter 3 tables'), { target: { value: 'campo tensao' } });
    fireEvent.keyDown(screen.getByLabelText('Filter 3 tables'), { key: 'Enter' });
    expect(screen.getByRole('button', { name: 'TENSÃO_CAMPO' })).toBeInTheDocument();
    expect(screen.queryByRole('button', { name: 'RANGER_SOGEN' })).not.toBeInTheDocument();
  });

  it('copies the selected value and row from the context menu and Ctrl+C, and leaves a SQL result unfiltered', async () => {
    const ClipboardSetText = vi.fn(async () => true);
    const RunQuery = vi.fn(async () => ({ columns: ['ID', 'NAME'], rows, more: false }));
    global.window = Object.assign(window, { go: { main: { App: { ...bridge, RunQuery } } }, runtime: { ClipboardSetText } });
    render(<App />);
    openDefault();

    fireEvent.contextMenu(await screen.findByText('Beta'));
    fireEvent.click(screen.getByRole('menuitem', { name: /Copy value/ }));
    await waitFor(() => expect(ClipboardSetText).toHaveBeenLastCalledWith('Beta'));
    fireEvent.contextMenu(screen.getByText('Beta'));
    fireEvent.click(screen.getByRole('menuitem', { name: 'Copy row with header' }));
    await waitFor(() => expect(ClipboardSetText).toHaveBeenLastCalledWith('ID\tNAME\r\n2\tBeta'));
    fireEvent.contextMenu(screen.getByText('Beta'));
    fireEvent.click(item('Copy row'));
    await waitFor(() => expect(ClipboardSetText).toHaveBeenLastCalledWith('2\tBeta'));

    fireEvent.click(screen.getByText('Alpha'));
    fireEvent.keyDown(screen.getByText('Alpha'), { key: 'c', ctrlKey: true });
    await waitFor(() => expect(ClipboardSetText).toHaveBeenLastCalledWith('Alpha'));

    // review 141b: as Python, the SQL tab has no search of its result: a search typed in the Data tab leaves the SQL
    // result whole, with no count of matches
    fireEvent.change(screen.getByLabelText('Search the table'), { target: { value: 'alp' } });
    fireEvent.click(screen.getByRole('tab', { name: 'SQL' }));
    fireEvent.change(screen.getByLabelText('SQL'), { target: { value: 'select * from t' } });
    fireEvent.click(screen.getByRole('button', { name: 'Run' }));
    await screen.findByText('Beta');
    expect(screen.getByText('Alpha')).toBeInTheDocument();
    expect(within(document.querySelector('main.content')).queryByRole('searchbox')).toBeNull();
    expect(screen.queryByText(/match/)).toBeNull();
  });

  // review 141b: as Python, only the Data tab has the bar (search, scope, Rows, Columns); Schema shows its grid and
  // SQL its box, with no search of the result; Ctrl+F there goes back to the Data search
  it('has the search bar only in the Data tab, as Python', async () => {
    render(<App />);
    openDefault();
    await screen.findByText('Alpha');
    const content = document.querySelector('main.content');
    const parts = () => [...content.children].map((el) => el.className);
    expect(parts()).toEqual(['view-tabs', 'content-bar', 'table-container', 'info']);
    for (const [tab, shown] of [
      ['Schema', ['view-tabs', 'table-container']],
      ['SQL', ['view-tabs', 'sql-bar', 'table-container']], // 1.5.3: no line under the SQL grid, as Python, Rust and Zig
    ]) {
      fireEvent.click(screen.getByRole('tab', { name: tab }));
      expect(parts()).toEqual(shown);
      expect(within(content).queryByRole('searchbox')).toBeNull();
      expect(within(content).queryByRole('heading')).toBeNull();
      fireEvent.keyDown(window, { key: 'f', ctrlKey: true });
      expect(screen.getByRole('tab', { name: 'Data' })).toHaveAttribute('aria-selected', 'true');
      await waitFor(() => expect(screen.getByLabelText('Search the table')).toHaveFocus());
    }
  });

  // review 141b: the settings Go fails to give at start are not swallowed: the error goes to the log, as every other
  // error (141d: one call, GetBootstrap, instead of one per setting); the app still opens a file after it
  it('logs the error of the settings read at start', async () => {
    const GetBootstrap = vi.fn(async () => {
      throw new Error('settings file unreadable');
    });
    global.window = Object.assign(window, { go: { main: { App: { ...bridge, GetBootstrap } } } });
    render(<App />);
    await waitFor(() => expect(GetBootstrap).toHaveBeenCalledTimes(1));
    fireEvent.click(await screen.findByRole('button', { name: 'Show the log' }));
    await waitFor(() => expect(screen.getByRole('textbox', { name: 'Log' }).value).toMatch(/^\d\d:\d\d:\d\d {2}settings file unreadable$/m));
    openDefault();
    expect(await screen.findByText('Alpha')).toBeInTheDocument();
  });

  it('shows the Linux display warning at start: 3 short lines, Copy for the command, Help link, and the log', async () => {
    const help = 'https://github.com/mauriciomenon/mdb2sql/blob/master/go_wails_react/README.md#linux-x11-e-wayland';
    const w = { text: 'X11 unavailable; using Wayland.', missing: 'X server not set (DISPLAY)', distro: 'Debian GNU/Linux 13 (trixie)', command: 'sudo apt install xwayland', help };
    const ClipboardSetText = vi.fn(async () => true);
    const BrowserOpenURL = vi.fn();
    global.window = Object.assign(window, { go: { main: { App: { ...bridge, GetBootstrap: vi.fn(async () => ({ display: w })) } } }, runtime: { ClipboardSetText, BrowserOpenURL } });
    render(<App />);
    const dialog = await screen.findByRole('alertdialog', { name: 'Display mode' });
    expect(dialog.textContent).toContain('X11 unavailable; using Wayland.');
    expect(dialog.textContent).toContain('Debian GNU/Linux 13 (trixie): sudo apt install xwayland');
    expect(dialog.textContent).not.toContain('http'); // the link is a word, not a raw URL
    fireEvent.click(screen.getByRole('button', { name: 'Copy' }));
    await waitFor(() => expect(ClipboardSetText).toHaveBeenLastCalledWith('sudo apt install xwayland'));
    expect(fireEvent.click(screen.getByRole('link', { name: 'Help' }))).toBe(false);
    expect(BrowserOpenURL).toHaveBeenCalledWith(help);
    fireEvent.click(screen.getByRole('button', { name: 'OK' }));
    expect(screen.queryByRole('alertdialog')).not.toBeInTheDocument();
    fireEvent.click(screen.getByRole('button', { name: 'View' }));
    fireEvent.click(screen.getByRole('menuitemcheckbox', { name: /Log/ }));
    expect(screen.getByRole('textbox', { name: 'Log' }).value).toContain('X11 unavailable; using Wayland. X server not set (DISPLAY)');
  });

  it('handles IPC unavailable gracefully', async () => {
    global.window = Object.assign(window, { go: undefined });
    render(<App />);
    menu('File', OPEN_DIALOG);
    expect(await screen.findByText(/IPC bridge not available/i)).toBeInTheDocument();
    // the text comes from the catalog, in the language of the screen (review 1.4.1: it was fixed English text)
    pick('Settings', 'Language', 'Português (Brasil)');
    menu('Arquivo', /^Abrir\.\.\./);
    expect(await screen.findByText('Ponte IPC indisponível')).toBeInTheDocument();
  });
});

// one catalog per language with the same keys; every text of the screen comes from them
describe('language catalogs', () => {
  // owner 26/11 (13g): the Log is called Log in the 3 languages; in Spanish its copy is "Copiar todo el log"
  it('call the Log Log in the 3 languages', () => {
    expect(LANGS.map((l) => translate(l, 'log.title'))).toEqual(['Log', 'Log', 'Log']);
    expect(translate('es', 'menu.copyLog')).toBe('Copiar todo el log');
  });

  // owner 16/12 (spec A46): Exact in every place (was Whole value), the label line, the rules of the empty box and the way
  // back to the All tables list, in the 3 languages
  it('say Exact and the new texts of the Advanced Search in the 3 languages', () => {
    const all = (key) => LANGS.map((l) => translate(l, key));
    expect(['terms.whole', 'terms.contains', 'terms.help', 'terms.how', 'terms.finds', 'terms.misses', 'search.back'].map(all)).toEqual([
      ['Exact', 'Exato', 'Exacto'], ['Contains', 'Contém', 'Contiene'],
      ['One term per line; Ctrl+Enter new line', 'Um termo por linha; Ctrl+Enter nova linha', 'Un término por línea; Ctrl+Enter nueva línea'],
      ['How the search compares', 'Como a pesquisa compara', 'Cómo compara la búsqueda'], ['finds:', 'encontra:', 'halla:'], ['does not find:', 'não encontra:', 'no halla:'],
      ['Back to the list of all tables', 'Voltar à lista de todas as tabelas', 'Volver a la lista de todas las tablas'],
    ]);
    // owner 16/12 14h (the texts of Rust, 4d68aa4): the mode and its short rule (one term per line stays in the help),
    // encontra / não encontra, never acha
    expect(['terms.matchTip', 'terms.ruleWhole', 'terms.ruleContains', 'terms.colFinds', 'terms.colMisses', 'terms.howLines', 'terms.howNumbers'].map(all)).toEqual([
      ['Exact: the whole cell equals the term. Contains: the cell contains the term. Case, accents and spaces at the ends do not count.', 'Exato: a célula inteira é igual ao termo. Contém: a célula contém o termo. Maiúsculas, acentos e espaços nas pontas não contam.', 'Exacto: la celda entera es igual al término. Contiene: la celda contiene el término. Mayúsculas, acentos y espacios en los extremos no cuentan.'],
      ['Exact: the whole cell equals the term', 'Exato: a célula inteira é igual ao termo', 'Exacto: la celda entera es igual al término'],
      ['Contains: the cell contains the term', 'Contém: a célula contém o termo', 'Contiene: la celda contiene el término'],
      ['Finds', 'Encontra', 'Halla'], ['Does not find', 'Não encontra', 'No halla'],
      ['Each line of the box is a term; case, accents and spaces at the ends do not count.', 'Cada linha da caixa é um termo; maiúsculas, acentos e espaços nas pontas não contam.', 'Cada línea del cuadro es un término; mayúsculas, acentos y espacios en los extremos no cuentan.'],
      ['Exact with a number: the term counts as a number in numeric columns (1.234,5 and 1,234.5 = 1234.5); text columns compare the text.', 'Exato com número: o termo vale como número nas colunas numéricas (1.234,5 e 1,234.5 = 1234,5); nas colunas de texto, compara o texto.', 'Exacto con número: el término vale como número en las columnas numéricas (1.234,5 y 1,234.5 = 1234,5); en las columnas de texto, compara el texto.'],
    ]);
    expect([Object.values(CATALOGS.en).join('\n'), Object.values(CATALOGS['pt-BR']).join('\n')].join('\n')).not.toMatch(/Whole value|\bacha\b/);
    // two or more cells found and not found in each example (owner 14h)
    expect(Object.values(TERM_EXAMPLES).flat().map(([, finds, miss]) => Math.min(finds.split(', ').length, miss.split(', ').length) >= 2)).toEqual(Array(6).fill(true)); // 2 a mode since ~14h58, 3 since 17/12
  });

  // static lints of App.tsx (the 2 tests below): every branch, also the error texts no test reaches; the screen itself is
  // checked by running the App in 'show no text outside the catalogs on any screen, menu or dialog'
  const source = readSources();

  it('have the same keys in the three languages, none empty', () => {
    const keys = Object.keys(CATALOGS.en).sort();
    for (const l of LANGS) {
      expect(Object.keys(CATALOGS[l]).sort()).toEqual(keys);
      expect(Object.entries(CATALOGS[l]).filter(([, v]) => !v.trim())).toEqual([]);
    }
  });

  // standard item 23: the right plural, "1 tabela" / "2 tabelas"
  it('use the singular for a count of one', () => {
    const pt = (key, n, ...args) => translateN('pt-BR', key, n, ...args);
    expect(pt('sidebar.filter', 1, 1)).toBe('Filtrar 1 tabela');
    expect(pt('sidebar.filter', 3, 3)).toBe('Filtrar 3 tabelas');
    expect(pt('info.found', 1, 'T', 1, 1)).toBe('T: mostrando 1 de 1 linha encontrada');
    expect(pt('info.found', 3, 'T', 3, 3)).toBe('T: mostrando 3 de 3 linhas encontradas');
    expect(pt('info.showing', 2, 'T', 2, 2)).toBe('T: mostrando 2 de 2 linhas');
    expect([pt('sql.rows', 1, 1), pt('sql.columns', 1, 1)]).toEqual(['1 linha', '1 coluna']); // 1.5.3: the count beside Run (was info.sql)
    expect(pt('info.searchAll', 1, 1, 'x')).toBe('1 tabela com linhas que contêm "x"');
    expect(pt('log.unread', 1, 1)).toBe('1 erro ou aviso não lido');
    // a .one text always has its plural key
    expect(Object.keys(CATALOGS.en).filter((k) => k.endsWith('.one') && !(k.slice(0, -4) in CATALOGS.en))).toEqual([]);
  });

  it('hold every key the screen uses', () => {
    const used = [...source.matchAll(/\btn?\(\s*'([^']+)'/g)].map((m) => m[1]);
    used.push(...['system', 'light', 'dark'].map((th) => `theme.${th}`), ...LANGS.map((l) => `lang.${l}`), 'scope.table', 'scope.all', 'tab.data', 'tab.schema', 'tab.sql', 'tab.terms', 'btn.back', 'terms.whole', 'terms.contains', ...['csv', 'xlsx', 'sqlite', 'duckdb'].map((f) => `export.${f}`));
    expect(used.length).toBeGreaterThan(80);
    expect(used.filter((k) => !(k in CATALOGS.en))).toEqual([]);
  });

  // shortcut: a text check of the JSX (no parser); it catches literal words between tags and in title,
  // placeholder and aria-label; key names (Ctrl+C), symbols and data (mdb2sql, GitHub links) are allowed
  it('leave no literal UI text in App.tsx', () => {
    const jsx = source.replace(/\r\n/g, '\n');
    const allowed = new Set(['mdb2sql', 'Ctrl+C', 'Ctrl+Enter', 'Ctrl+O', 'Ctrl+Q', 'Enter']); // key names, never translated
    const word = /[A-Za-zÀ-ÖØ-öø-ÿ]/;
    // text right after an opening or closing tag, on the same line
    const between = [...jsx.matchAll(/<\/?[a-zA-Z][^<>]*>([^<>{}\n]+)</g)].map((m) => m[1].trim()).filter((s) => word.test(s));
    const attrs = [...jsx.matchAll(/\b(?:title|placeholder|aria-label)="([^"]*)"/g)].map((m) => m[1]).filter((s) => word.test(s));
    // a line that is only words (JSX text on its own line); a lone identifier is code (`grid`, `value`)
    const lines = jsx
      .split('\n')
      .map((l) => l.trim())
      .filter((l) => /^[A-Za-zÀ-ÖØ-öø-ÿ][\w\s.,!?'À-ÖØ-öø-ÿ-]*$/.test(l) && !/^[A-Za-z_]\w*$/.test(l));
    expect([...between, ...attrs, ...lines].filter((s) => !allowed.has(s))).toEqual([]);
  });

  // review 30/11, proven by running the App (as Python's test_no_ui_text_outside_the_catalogs): every catalog text is
  // marked [[...]], the App goes through its screens, menus, submenus and dialogs, and what shows outside a mark (text,
  // title, placeholder, aria-label) can only be data (file, tables, columns, values, terms), a key name, a product name
  // or a symbol. A key missing from the catalogs shows bare (translate gives the key), so it is caught too.
  it('show no text outside the catalogs on any screen, menu or dialog', async () => {
    const saved = LANGS.map((l) => ({ ...CATALOGS[l] }));
    for (const l of LANGS) for (const k of Object.keys(CATALOGS[l])) CATALOGS[l][k] = `[[${CATALOGS[l][k]}]]`;
    try {
      const m = (key, ...args) => translate('en', key, ...args);
      const later = () => {
        let resolve;
        const promise = new Promise((r) => (resolve = r));
        return { promise, resolve };
      };
      const terms = later();
      const exporting = later();
      const slowQuery = later();
      const on = {};
      const EventsOn = vi.fn((name, cb) => {
        on[name] = cb;
        return () => {};
      });
      const res = { terms: ['TERM1', 'TERM2'], repeated: 0, hits: [{ term: 'TERM1', table: 'RANGER_SOACCU', rows: 2 }], tables: [{ table: 'RANGER_SOACCU', rows: 2 }], notFound: ['TERM2'] };
      const api = {
        ...bridge,
        // Go's texts come translated by Go (its own catalogs): marked here as well
        GetBootstrap: vi.fn(async () => ({ searchScope: 'table', display: { text: '[[x11]]', missing: '[[display]]', distro: '[[distro]]', command: '[[command]]', help: 'https://x' } })),
        GetTableData: vi.fn(async (table, limit, filters) => (table === 'RANGER_SOGEN' || filters.length > 0 ? [] : rows)),
        GetRowCount: vi.fn(async () => 2500), TableCounts: vi.fn(async () => [2, 0]),
        SourceKind: vi.fn(async () => 'DuckDB'), PendingConversion: vi.fn(async () => 'DB4.sqlite'),
        MarkedRows: vi.fn(async () => [rows[0]]),
        SearchAllTables: vi.fn(async () => [{ table: 'RANGER_SOGEN', rows: 1 }]),
        RunQuery: vi.fn(async (q) => {
          if (q === 'bad') throw new Error(ENGINE_ERROR);
          return q === 'slow' ? slowQuery.promise : { columns: ['ID', 'NAME'], rows, more: true };
        }),
        SearchTerms: vi.fn(() => terms.promise),
        TermRows: vi.fn(async () => ({ columns: ['ID', 'NAME'], rows, more: false })),
        ExportSchema: vi.fn(() => exporting.promise),
        GetAppInfo: vi.fn(async () => ({ version: '1.5.0', commit: 'c0ffee', go: '1.26', wails: 'v2.13.0', duckdb: 'v1.4.1', sqlite: '3.50', webview: 'WebView2 142' })),
      };
      const ClipboardSetText = vi.fn(async () => true);
      global.window = Object.assign(window, { go: { main: { App: api } }, runtime: { EventsOn, ClipboardSetText } });

      // every text shown now: text nodes and the title, placeholder and aria-label of every element, except the
      // invisible texts that size a button (aria-hidden) and the value of a box (terms, SQL, log lines are data)
      const shown = [];
      const look = (where) => {
        const walk = (el) => {
          if (el.getAttribute('aria-hidden') === 'true') return;
          for (const a of ['title', 'placeholder', 'aria-label']) if (el.getAttribute(a)) shown.push([where, el.getAttribute(a)]);
          if (el.tagName === 'TEXTAREA') return;
          // the mode line of the Advanced Search is one text cut into whole items (modeParts, owner 17/12, as Rust): read whole
          if (el.matches('.terms-bar .info')) return void shown.push([where, el.textContent]);
          for (const n of el.childNodes) {
            if (n.nodeType === Node.TEXT_NODE && n.textContent.trim()) shown.push([where, n.textContent]);
            else if (n.nodeType === Node.ELEMENT_NODE) walk(n);
          }
        };
        walk(document.body);
      };
      // a menu and each submenu in it (hovered), theirs too
      const lookMenu = (menuEl, where) => {
        look(where);
        for (const b of [...menuEl.querySelectorAll(':scope > .menu-root > button')]) {
          fireEvent.mouseEnter(b);
          const sub = b.parentElement.querySelector(':scope > [role="menu"]');
          if (sub) lookMenu(sub, `${where} > ${b.textContent}`);
        }
      };
      const closeMenu = () => fireEvent.click(document.body);
      // (the x of a title is named Close too: the button of the dialog is the one that is not the x)
      const button = (key, within_ = document.body) => within(within_).getAllByRole('button', { name: m(key) }).find((b) => !b.classList.contains('dialog-x'));

      render(<App />);
      await screen.findByRole('alertdialog');
      look('display warning');
      fireEvent.click(button('display.ok'));
      fireEvent.click(button('log.expand')); // the log open: the status bar shows the status, not the warning of the log
      look('nothing open');
      openDefault();
      await screen.findByText('Alpha');
      await waitFor(() => expect(document.querySelectorAll('.sidebar .count')).toHaveLength(2));
      look('Data');

      // the menu bar and the Export... button of the path bar, every submenu
      for (const b of [...document.querySelectorAll('.menubar > .menu-root > button'), button('top.export', document.querySelector('.pathbar'))]) {
        fireEvent.click(b);
        lookMenu(b.parentElement.querySelector('[role="menu"]'), b.textContent);
        closeMenu();
      }

      // the menus of the header, the table list and the status bar; a hidden column
      fireEvent.contextMenu(screen.getByRole('columnheader', { name: 'NAME' }));
      look('header menu');
      fireEvent.click(screen.getByRole('menuitem', { name: m('colmenu.hide') }));
      look('a hidden column');
      fireEvent.contextMenu(screen.getByRole('button', { name: 'RANGER_SOGEN' }));
      look('table list menu');
      fireEvent.click(screen.getByRole('menuitem', { name: m('fav.add') }));
      fireEvent.contextMenu(screen.getByRole('button', { name: 'RANGER_SOGEN' }));
      look('table list menu of a favorite');
      closeMenu();
      fireEvent.contextMenu(screen.getByRole('status'));
      look('status bar menu');
      closeMenu();

      // Columns: the list, then a search that lists none
      fireEvent.click(button('cols.button'));
      look('Columns');
      fireEvent.change(screen.getByLabelText(m('cols.filter')), { target: { value: 'zzz' } });
      look('Columns none listed');
      fireEvent.change(screen.getByLabelText(m('cols.filter')), { target: { value: '' } });
      fireEvent.click(button('cols.showAll')); // NAME back
      fireEvent.click(button('cols.close'));

      // the cell menu, a value filter that finds nothing, a table with no rows, a marked row
      fireEvent.contextMenu(screen.getByText('Beta'));
      lookMenu(screen.getByRole('menu', { name: m('cellmenu.label') }), 'cell menu');
      fireEvent.click(screen.getByRole('menuitem', { name: m('cellmenu.filter') }));
      await screen.findByText(m('empty.noFilterMatch'));
      look('a value filter');
      fireEvent.click(button('filters.clear'));
      await screen.findByText('Alpha');
      fireEvent.click(screen.getByRole('button', { name: 'RANGER_SOGEN' }));
      await screen.findByText(m('empty.noRows'));
      look('a table with no rows');
      fireEvent.click(screen.getByRole('button', { name: 'RANGER_SOACCU' }));
      fireEvent.click((await screen.findAllByRole('checkbox', { name: m('mark.tip') }))[0]);
      await screen.findByText(m('mark.only'));
      look('a marked row');
      const status = screen.getByRole('status').textContent;
      fireEvent.contextMenu(screen.getByText('Beta'));
      fireEvent.click(item(m('cellmenu.copy')));
      await waitFor(() => expect(screen.getByRole('status').textContent).not.toBe(status)); // whatever it says
      look('a value copied');

      // the Data search: Export asks whole table or the rows found; All tables lists the tables found
      const search = screen.getByLabelText(m('search.label'));
      fireEvent.change(search, { target: { value: 'alp' } });
      fireEvent.keyDown(search, { key: 'Enter' });
      await waitFor(() => expect(api.GetTableData).toHaveBeenLastCalledWith('RANGER_SOACCU', 100, [], 'alp', 0, '', false));
      pick(m('top.export'), m('export.table'), m('export.csv'));
      await screen.findByRole('dialog');
      look('export: whole table or rows found');
      fireEvent.click(button('job.cancel'));
      fireEvent.click(screen.getByRole('radio', { name: m('scope.all') }));
      await screen.findByRole('button', { name: m('hits.item', 'RANGER_SOGEN', 1) });
      look('All tables');
      fireEvent.click(screen.getByRole('radio', { name: m('scope.table') }));
      const tableFilter = document.querySelector('.sidebar input');
      fireEvent.change(tableFilter, { target: { value: 'zzz' } });
      fireEvent.keyDown(tableFilter, { key: 'Enter' });
      await screen.findByText(m('sidebar.noMatch'));
      look('a table list filter with no match');
      fireEvent.change(tableFilter, { target: { value: '' } });
      fireEvent.keyDown(tableFilter, { key: 'Enter' });

      // Schema, SQL (result, running, error), the log
      fireEvent.click(screen.getByRole('tab', { name: m('tab.schema') }));
      look('Schema');
      fireEvent.click(screen.getByRole('tab', { name: m('tab.sql') }));
      const sql = screen.getByLabelText(m('sql.label'));
      look('SQL');
      const run = (q) => {
        fireEvent.change(sql, { target: { value: q } });
        fireEvent.keyDown(sql, { key: 'Enter', ctrlKey: true });
      };
      run('select');
      await screen.findByText('Beta');
      look('SQL result');
      run('slow');
      await screen.findByRole('button', { name: m('sql.cancel') });
      look('SQL running');
      await act(async () => slowQuery.resolve({ columns: ['ID'], rows: [], more: false }));
      fireEvent.click(button('log.collapse')); // collapsed: the error and its count in the status bar
      run('bad');
      await screen.findByTitle(translateN('en', 'log.unread', 1, 1));
      look('SQL error');
      fireEvent.click(screen.getByRole('status'));
      look('log');

      // Advanced Search: empty, searching, the result, its cell menu, Export... and Preferences...
      fireEvent.click(screen.getByRole('tab', { name: m('tab.terms') }));
      look('Advanced Search');
      const box = screen.getByLabelText(m('tab.terms'));
      fireEvent.change(box, { target: { value: 'TERM1\nTERM2' } });
      fireEvent.keyDown(box, { key: 'Enter' });
      act(() => on.progress({ done: 1, total: 2, label: 'RANGER_SOACCU' }));
      await screen.findByRole('dialog');
      look('searching terms');
      await act(async () => terms.resolve(res));
      await screen.findByText('Beta');
      look('Advanced Search result');
      fireEvent.click(screen.getByRole('radio', { name: m('terms.inResults') })); // 1.5.11: the line of the step over the box
      look('Advanced Search in the results');
      fireEvent.contextMenu(screen.getByText('Beta'));
      lookMenu(screen.getByRole('menu', { name: m('cellmenu.label') }), 'terms cell menu');
      closeMenu();
      fireEvent.click(button('top.export', document.querySelector('.terms-actions')));
      look('Advanced Search Export...');
      closeMenu();
      fireEvent.click(button('terms.preferences'));
      look('Advanced Search Preferences...');
      fireEvent.click(button('job.cancel'));
      fireEvent.click(button('terms.how')); // owner 16/12 (request 102): the ? of the label line
      look('How the search compares');
      fireEvent.click(button('about.close'));

      // Settings > Preferences... (both pages), Help > About
      pick(m('menu.settings'), m('menu.preferences'));
      look('Preferences general');
      fireEvent.click(within(screen.getByRole('dialog')).getByRole('tab', { name: m('tab.terms') }));
      look('Preferences Advanced Search');
      fireEvent.click(button('job.cancel'));
      pick(m('menu.help'), m('about.title'));
      await screen.findByText(m('about.odbc'));
      look('About');
      fireEvent.click(button('about.close'));

      // an export running (progress, Cancel) and leaving during it; leaving with the converted SQLite not saved
      pick(m('menu.file'), m('menu.export'), m('export.tableSchema'), m('export.csv'));
      await waitFor(() => expect(api.ExportSchema).toHaveBeenCalled());
      act(() => on.progress({ done: 5000, total: 0, label: 'RANGER_SOACCU' }));
      look('exporting, rows');
      act(() => on.progress({ done: 12, total: 287, label: 'RANGER_SOACCU' }));
      look('exporting, tables');
      act(() => {
        on['wide-ask'](Array(7).fill({ table: 'RANGER_SOACCU', column: 'ID', count: 1, value: '18446744073709551615', limit: '9223372036854775807' }));
      });
      await screen.findByRole('dialog', { name: m('wide.title') });
      look('integers beyond the SQLite limit');
      fireEvent.click(button('wide.limit'));
      fireEvent.keyDown(window, { key: 'q', ctrlKey: true });
      await screen.findByRole('dialog', { name: m('exportRun.title') });
      look('leaving during an export');
      fireEvent.click(button('btn.back', screen.getByRole('dialog', { name: m('exportRun.title') })));
      await act(async () => exporting.resolve(wrote('C:\\out\\schema.csv', 2, true, 1)));
      await screen.findByText(`${m('export.doneRows', 2, 'C:\\out\\schema.csv')} (${m('export.xlsxCut.one', 1)})`);
      look('exported');
      fireEvent.keyDown(window, { key: 'q', ctrlKey: true });
      await screen.findByRole('dialog', { name: m('exit.title') });
      look('leaving with the converted SQLite not saved');
      fireEvent.click(button('btn.back', screen.getByRole('dialog', { name: m('exit.title') })));
      await waitFor(() => expect(screen.queryByRole('dialog')).not.toBeInTheDocument());
      pick(m('menu.file'), m('menu.close'));
      await screen.findByText(m('status.closed', 'sample.duckdb'));
      look('closed');

      // data of the test (column types: the engine's), key names, product names (About), symbols, digits, punctuation
      const NOT_TEXT = /https?:\/\/\S+|C:\\data\\sample\.duckdb|sample\.duckdb|RANGER_\w+|\b(?:ID|NAME|Alpha|Beta|TERM\d|INTEGER|TEXT)\b|\b(?:Ctrl|Shift)\+\S+|\b(?:F5|Enter)\b|MDB2SQL \(Go\)|\b(?:Go|Wails|WebView2|DuckDB|SQLite|GPLv2|GitHub|GitLab|Mauricio Menon)\b|[\s\d.,:;()'"=/+✓●▸▾▴◀▶×✕★▲▼→·-]/g;
      // the examples of the Advanced Search help are data, the same in the 3 languages (spec A46), the longest first
      const examples = Object.values(TERM_EXAMPLES).flat().flatMap(([term, finds, miss]) => [term, ...finds.split(', '), miss]).sort((a, b) => b.length - a.length);
      const outside = shown.filter(([, text]) => {
        let bare = text;
        for (let inner; (inner = bare.replace(/\[\[[^[\]]*\]\]/g, '')) !== bare; ) bare = inner; // nested: [[a [[b]]]]
        return examples.reduce((rest, x) => rest.replaceAll(x, ''), bare).replace(NOT_TEXT, '') !== '';
      });
      expect(outside).toEqual([]);
      expect(new Set(shown.map(([, text]) => text)).size).toBeGreaterThan(200); // the walk did see the screens
    } finally {
      LANGS.forEach((l, i) => Object.assign(CATALOGS[l], saved[i]));
    }
  });

  // safeguards 1.5.3 (F51): with a menu or a dialog open the shortcuts of the window do nothing (F5 would reopen the file)
  it('does nothing with Ctrl+O, S, W, Q and F5 while a menu or a dialog is open', async () => {
    const [SelectDatabase, SaveDatabase, CloseDatabase, Quit] = [vi.fn(async () => ''), vi.fn(async () => ''), vi.fn(async () => {}), vi.fn()];
    global.window = Object.assign(window, { go: { main: { App: { ...bridge, SelectDatabase, SaveDatabase, CloseDatabase } } }, runtime: { Quit } });
    render(<App />); openDefault(); await screen.findByText('Alpha');
    const keys = () => [['o', 1], ['s', 1], ['w', 1], ['q', 1], ['F5', 0]].forEach(([key, ctrlKey]) => fireEvent.keyDown(window, { key, ctrlKey: !!ctrlKey }));
    fireEvent.click(screen.getByRole('button', { name: 'File' })); keys(); fireEvent.keyDown(window, { key: 'Escape' }); // a menu
    pick('Settings', 'Preferences...'); await screen.findByRole('dialog'); keys(); // a dialog
    expect([SelectDatabase, SaveDatabase, CloseDatabase, Quit, bridge.LoadDatabase].map((f) => f.mock.calls.length)).toEqual([0, 0, 0, 0, 1]);
  });

  // safeguards 1.5.3 (F43, F44): F5 keeps the value filters, the order and the hidden columns BY NAME in a file that gained a column
  it('F5 keeps the value filters, the order and the hidden columns by name in a file that changed', async () => {
    let head = [], cols = ['ID', 'NAME'];
    const GetTableData = vi.fn(async () => rows.map((r) => ({ ...(head.length && { NEW: 'z' }), ...r })));
    const GetTableSchema = vi.fn(async () => [...head, ...cols].map((name) => ({ name, type: 'TEXT', null: 'YES' })));
    global.window = Object.assign(window, { go: { main: { App: { ...bridge, GetTableData, GetTableSchema } } } });
    render(<App />); openDefault(); fireEvent.contextMenu(await screen.findByText('Beta'));
    fireEvent.click(screen.getByRole('menuitem', { name: 'Filter by this value' })); await screen.findByText("Filter: NAME = 'Beta'");
    fireEvent.click(document.querySelector('th[title="NAME"]')); fireEvent.contextMenu(document.querySelector('th[title="ID"]')); fireEvent.click(screen.getByRole('menuitem', { name: 'Hide this column' }));
    head = ['NEW']; fireEvent.keyDown(window, { key: 'F5' });
    await waitFor(() => expect(GetTableData.mock.lastCall.slice(0, 7)).toEqual(['RANGER_SOACCU', 100, [{ column: 'NAME', value: 'Beta' }], '', 0, 'NAME', false]));
    await waitFor(() => expect([...document.querySelectorAll('th[scope=col]')].map((th) => th.title)).toEqual(['NEW', 'NAME']));
    cols = []; fireEvent.keyDown(window, { key: 'F5' }); // the order, filter and hidden column left the file: dropped, no error (the 4)
    await waitFor(() => expect(GetTableData.mock.lastCall.slice(0, 7)).toEqual(['RANGER_SOACCU', 100, [], '', 0, '', false])); cols = ['ID']; fireEvent.keyDown(window, { key: 'F5' }); // the hidden ID left too: back in the file, it shows
    await waitFor(() => expect(document.querySelector('th[title="ID"]')).not.toBeNull());
  });

  // safeguards 1.5.3 (F49): Enter on a box of Preferences is OK; on Choose... it is that button's own (no OK)
  it('takes Enter on a box of Preferences as OK and on Choose... as its own action', async () => {
    const SetShowNull = vi.fn(async () => {});
    global.window = Object.assign(window, { go: { main: { App: { ...bridge, SetShowNull } } } });
    render(<App />); openDefault(); await screen.findByText('Alpha'); pick('Settings', 'Preferences...');
    const prefs = screen.getByRole('dialog'); fireEvent.keyDown(within(prefs).getByRole('button', { name: 'Choose...' }), { key: 'Enter' });
    expect(screen.getByRole('dialog')).toBe(prefs);
    const box = within(prefs).getByRole('checkbox'); fireEvent.click(box); fireEvent.keyDown(box, { key: 'Enter' });
    expect([screen.queryByRole('dialog'), SetShowNull.mock.calls[0]]).toEqual([null, [true]]);
  });

  // safeguards 1.5.3 (F04): the SQL and the All tables search show the bar only after 1 s, as a table
  it('shows the bar of the SQL and of the All tables search only after 1 s', async () => {
    const never = () => new Promise(() => {});
    global.window = Object.assign(window, { go: { main: { App: { ...bridge, RunQuery: vi.fn(never), SearchAllTables: vi.fn(never), GetBootstrap: vi.fn(async () => ({ searchScope: 'all' })) } } } });
    render(<App />); openDefault(); await screen.findByText('Alpha');
    vi.useFakeTimers();
    const bar = async (ms) => { await act(() => vi.advanceTimersByTimeAsync(ms)); return !!screen.queryByRole('progressbar'); };
    try {
      fireEvent.change(screen.getByLabelText('Search the table'), { target: { value: 'x' } }); await bar(400); // the typing pause
      expect([await bar(800), await bar(200)]).toEqual([false, true]);
      fireEvent.click(screen.getByRole('tab', { name: 'SQL' })); fireEvent.change(screen.getByLabelText('SQL'), { target: { value: 'select 1' } });
      fireEvent.click(screen.getByRole('button', { name: 'Run' }));
      expect([await bar(900), await bar(200)]).toEqual([false, true]);
    } finally { vi.useRealTimers(); }
  });
});
