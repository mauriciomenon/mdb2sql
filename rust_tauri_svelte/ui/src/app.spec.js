// A tela do Tauri montada de verdade (jsdom + @testing-library/svelte), com um backend falso no lugar do invoke do
// Tauri: o comportamento (o que acontece ao clicar, digitar, abrir, salvar, sair, Enter, cancelar, habilitar e os textos
// mostrados) se prova executando a tela. ui.test.js fica so com o que nao tem como executar sem navegador (CSS).
import { fireEvent, render, screen, waitFor, within } from '@testing-library/svelte';
import { beforeEach, expect, test, vi } from 'vitest';
import { LANGS, translator } from './i18n.js';
import { EXPORT_MENU, MENUS } from './menus.js';
import { FIT_DELAY_MS } from './data.svelte.js';

const calls = [];
const handlers = {}; // listen(evento, funcao) do App: 'close-requested', 'export-progress'...
let dropHandler = null; // arquivo arrastado para a janela
let clipboard = [];

// resposta que espera o teste: held[comando][i].resolve(valor) / .reject(erro)
const held = {};
const hold = (cmd) => () =>
  new Promise((resolve, reject) => (held[cmd] ??= []).push({ resolve, reject }));

const ABOUT = {
  version: '1.3.0',
  build: 'commit 0123456789abcdef0123456789abcdef01234567',
  built: '2026-11-26T14:33', // 1.5.4: a hora do build ao lado do nome (dono 15/12)
  runtime: 'Rust 1.91.0, Tauri 2.9.0, Svelte 5.0.0, WebView2 142.0',
  tools: 'SQLite 3.50.4, DuckDB 1.4.2, mdbtools 1.0.1',
  author: 'Mauricio Menon',
  links: [['GitHub', 'https://github.com/mauriciomenon/mdb2sql'],
    ['GitLab', 'https://gitlab.com/mauricio.menon/mdb2sql']],
};
const opened = (path, tables, extra = {}) => ({ tables, path, file: path, source: 'DuckDB', converted: false, beside: null, ...extra });
// pagina da aba Dados: as linhas de `all` a partir de offset e as marcadas (pelas identidades que a tela mandou)
const page = (all, ids, { limit = 100, offset = 0, marked = [] } = {}) => ({
  rows: all.slice(offset, offset + limit), ids: ids.slice(offset, offset + limit),
  marked: all.filter((_, i) => marked.includes(ids[i])), marked_ids: ids.filter((id) => marked.includes(id)),
});
const TWO = () => [{ ID: 1, NAME: 'a' }, { ID: 2, NAME: 'b' }];

function freshBackend() {
  return {
    startup_path: () => 'C:\\db\\t.duckdb', display_warning: () => null, clean_stale: () => 0, file_key: () => null,
    save_setting: () => null, load_database: ({ dbPath }) => opened(dbPath, ['ALPHA', 'BETA']),
    table_rows: hold('table_rows'), close_database: () => null,
    get_table_schema: () => [
      { name: 'ID', type: 'INTEGER', null: 'NO' }, { name: 'NAME', type: 'VARCHAR', null: 'YES' },
    ],
    get_table_data: (args) => page(TWO(), [1, 2], args), get_row_count: () => 2, search_all_tables: () => [],
    run_sql: () => ({ columns: [{ name: 'n', type: 'INTEGER' }], rows: [{ n: 1 }], truncated: false, ms: 12 }),
    search_terms: hold('search_terms'),
    terms_rows: () => ({ columns: [{ name: 'ID', type: 'INTEGER' }, { name: 'NAME', type: 'VARCHAR' }], rows: [{ ID: 1, NAME: 'a' }], total: 1 }),
    cancel_terms: () => null, cancel_export: () => null, open_dir: () => 'C:\\Users\\u\\Downloads',
    'plugin:dialog|open': () => null,
    'plugin:dialog|save': ({ options }) => `C:\\out\\${options.defaultPath.split('\\').pop()}`,
    'plugin:dialog|message': () => 'Yes', 'plugin:opener|open_url': () => null, save_dialog: () => null,
    export: () => ({ count: 1 }), export_existing: () => 0, discard_converted: () => null,
    exit_app: () => null, about: () => ABOUT,
  };
}
const backend = {};

vi.mock('@tauri-apps/api/core', () => ({
  invoke: vi.fn(async (cmd, args) => {
    calls.push([cmd, args]);
    const answer = backend[cmd] ? await backend[cmd](args) : null;
    if (cmd === 'terms_rows') answer.ids ??= answer.rows.map((_, i) => i + 1); // a identidade das linhas, quando o teste nao a diz
    return answer;
  }),
}));
vi.mock('@tauri-apps/api/event', () => ({
  listen: vi.fn(async (name, handler) => ((handlers[name] = handler), () => {})),
}));
vi.mock('@tauri-apps/api/webview', () => ({
  getCurrentWebview: () => ({
    onDragDropEvent: async (handler) => {
      dropHandler = handler;
      return () => {};
    },
  }),
}));
vi.mock('@tauri-apps/api/window', () => ({
  getCurrentWindow: () => ({ setTitle: async () => {}, close: async () => {}, setTheme: async () => {} }),
}));

// o jsdom nao abre <dialog> modal: o bastante para a tela (open, close e o evento close)
if (!HTMLDialogElement.prototype.showModal) {
  HTMLDialogElement.prototype.showModal = function () {
    this.open = true;
  };
}
HTMLDialogElement.prototype.close = function () {
  if (!this.open) return;
  this.open = false;
  this.dispatchEvent(new Event('close'));
};
Element.prototype.scrollIntoView ??= function () {};
Element.prototype.setPointerCapture ??= function () {};
HTMLCanvasElement.prototype.getContext = () => null;
Object.defineProperty(navigator, 'clipboard', { configurable: true, value: { writeText: async (text) => clipboard.push(text) } });
// o jsdom nao mede nada: 7 px por letra e, num elemento sem "padding: 0; border: 0" no style, mais PAD (o padding e a
// borda que o CSS daria ao botao); left/top do style (menus de clique direito)
const PAD = 30;
HTMLElement.prototype.getBoundingClientRect = function () {
  const bare = this.style.paddingLeft === '0px' && this.style.borderLeftWidth === '0px';
  const width = this.textContent.length * 7 + (bare ? 0 : PAD);
  const left = parseFloat(this.style.left) || 0;
  const top = parseFloat(this.style.top) || 0;
  return { x: left, y: top, left, top, width, height: 20, right: left + width, bottom: top + 20 };
};

const last = (cmd) => calls.filter(([c]) => c === cmd).at(-1)?.[1];
const count = (cmd) => calls.filter(([c]) => c === cmd).length;
const settle = () => new Promise((resolve) => setTimeout(resolve, 0));
const key = (k, init = {}) => fireEvent.keyDown(window, { key: k, ...init });
const statusText = () => document.querySelector('footer .message').textContent;
const dialog = (cls) => document.querySelector(`dialog.${cls}`);
// texto de um botao sem a marca, o atalho e a seta de submenu
const labelOf = (button) => {
  const copy = button.cloneNode(true);
  copy.querySelectorAll('.check, kbd, .arrow').forEach((n) => n.remove());
  return copy.textContent.trim();
};
const labels = (root) => [...root.querySelectorAll('button')].map(labelOf);
// item de um menu aberto (barra de menus ou botao Exportar...), pelo texto
function menuItem(label) {
  const found = [...document.querySelectorAll('.dropdown button')].filter((b) => labelOf(b) === label);
  if (found.length !== 1) throw new Error(`menu item "${label}": ${found.length}`);
  return found[0];
}
// abre o menu da barra e clica em cada item do caminho (submenus incluidos)
async function pick(top, ...path) {
  await fireEvent.click(within(screen.getByRole('menubar')).getByRole('menuitem', { name: top }));
  for (const label of path) await fireEvent.click(menuItem(label));
}
const closeMenus = () => key('Escape');
const pathField = () => screen.getByRole('textbox', { name: 'Database file' });
async function openPath(path) {
  await fireEvent.input(pathField(), { target: { value: path } });
  await fireEvent.submit(pathField().closest('form'));
}
const dataGrid = (table = 'ALPHA') => screen.getByRole('region', { name: `Rows of ${table}` });
// os nomes dos cabecalhos da aba Dados como aparecem: a seta escondida (lugar reservado, dono 07/12) nao conta
const heads = () => [...dataGrid().querySelectorAll('th[data-c]')].map((th) => th.textContent.replace(th.querySelector('.arrow-place.off')?.textContent ?? '', '').trim());
const cell = (grid, text) => [...grid.querySelectorAll('td[data-c]')].find((td) => td.textContent === text);
// a linha de baixo da aba Dados, sem os botoes de pagina e sem a caixa "So as marcadas"
const tableInfo = () => {
  const line = document.querySelector('main > p.table-info > span').cloneNode(true);
  line.querySelector('.pages')?.remove();
  return line.textContent.replace(/\s+/g, ' ').trim();
};
const names = () => within(screen.getByRole('listbox', { name: 'Table list' })).queryAllByRole('option').map((o) => o.querySelector('.name').textContent);
// celula Linhas de uma tabela da lista
const rowsCell = (name) => screen.getByRole('option', { name: new RegExp(`^(★ )?${name}`) }).querySelector('.rows').textContent;
async function logText() {
  if (!document.querySelector('section.log')) await pick('View', 'Log');
  return document.querySelector('section.log textarea').value;
}

async function openApp(ready = /rows 1 to 2 of 2/) {
  const { default: App } = await import('./App.svelte');
  render(App);
  if (ready) await waitFor(() => expect(screen.getByText(ready)).toBeTruthy());
}

beforeEach(() => {
  calls.length = 0;
  clipboard = [];
  dropHandler = null;
  for (const k of Object.keys(held)) delete held[k];
  for (const k of Object.keys(handlers)) delete handlers[k];
  for (const k of Object.keys(backend)) delete backend[k];
  Object.assign(backend, freshBackend());
  window.__MDB2SQL_SETTINGS__ = { 'mdb2sql.lang': 'en' }; // os testes leem os textos em ingles
  localStorage.clear();
  vi.useRealTimers(); // um teste que falhou no meio nao deixa relogio falso nem medida falsa para o proximo
  vi.restoreAllMocks();
});

test('with no saved language the app opens in Portuguese (owner 07/12)', async () => {
  window.__MDB2SQL_SETTINGS__ = {};
  await openApp(null);
  await waitFor(() => expect(screen.getAllByText('Nenhum banco aberto').length).toBeGreaterThan(0));
});

// ---------- topo, abrir e fechar ----------

// sem banco aberto, como o Python: so "No database loaded" no meio da area da direita, sem as abas
test('nothing open: only "No database loaded" in the content area, no tabs', async () => {
  await openApp();
  await key('w', { ctrlKey: true });
  await waitFor(() => expect(document.querySelector('main > .empty')?.textContent).toBe('No database loaded'));
  expect(document.querySelector('main [role="tablist"]')).toBeNull();
});

// padrao item 1 (topo = Zig) e secao 14: so o campo do caminho, Abrir... e Exportar...; Abrir... e Arquivo > Abrir... sao
// a caixa de escolher arquivo (Access, SQLite, DuckDB nesta ordem); o escolhido vai para o campo e abre
test('top bar: path field, Open... and Export...; Open... and File > Open... show the file box, Access first', async () => {
  await openApp();
  const header = document.querySelector('header');
  expect(header.querySelector('h1, label')).toBeNull();
  expect(labels(header)).toEqual(['Open...', 'Export...']);
  expect(header.querySelector('button[type="submit"]')).toBeNull();
  const open = within(header).getByRole('button', { name: 'Open...' });
  expect(pathField().compareDocumentPosition(open) & Node.DOCUMENT_POSITION_FOLLOWING).toBeTruthy();
  await fireEvent.click(open);
  const box = last('plugin:dialog|open').options;
  expect([box.title, box.defaultPath]).toEqual(['Open database', 'C:\\Users\\u\\Downloads']);
  expect(box.filters.map((f) => f.name)).toEqual(['All databases', 'Access (.accdb, .mdb)', 'SQLite (.sqlite, .sqlite3, .db)', 'DuckDB (.duckdb)', 'All files']);
  expect(box.filters[1].extensions).toEqual(['accdb', 'mdb']);
  await pick('File', 'Open...');
  expect(count('plugin:dialog|open')).toBe(2);
  backend['plugin:dialog|open'] = () => 'C:\\db\\u.duckdb';
  await fireEvent.click(open);
  await waitFor(() => expect(last('load_database')).toEqual({ dbPath: 'C:\\db\\u.duckdb', saved: null, id: expect.any(Number) }));
  await waitFor(() => expect(pathField().value).toBe('C:\\db\\u.duckdb'));
  // abrindo: Abrir..., Exportar... e Arquivo > Abrir... desabilitados
  backend.load_database = hold('load_database');
  await openPath('C:\\db\\v.duckdb');
  expect([open.disabled, within(header).getByRole('button', { name: 'Export...' }).disabled]).toEqual([true, true]);
  await pick('File');
  expect([menuItem('Open...').disabled, menuItem('Open the typed path').disabled]).toEqual([true, true]);
  await closeMenus();
  held.load_database[0].resolve(opened('C:\\db\\v.duckdb', ['ALPHA']));
  await waitFor(() => expect(open.disabled).toBe(false));
});

// BRIEF secao 14: Enter no campo abre o caminho digitado (as aspas do "Copiar como caminho" saem), igual a Arquivo > Abrir
// o caminho digitado; Enter com o campo vazio = a caixa de escolher arquivo
test('Enter in the path field opens the typed path; File > Open the typed path too; empty Enter shows the file box', async () => {
  await openApp();
  await openPath('  "C:\\db\\u.duckdb"  ');
  await waitFor(() => expect(last('load_database')).toEqual({ dbPath: 'C:\\db\\u.duckdb', saved: null, id: expect.any(Number) }));
  await fireEvent.input(pathField(), { target: { value: 'C:\\db\\w.duckdb' } });
  await pick('File', 'Open the typed path');
  await waitFor(() => expect(last('load_database').dbPath).toBe('C:\\db\\w.duckdb'));
  await waitFor(() => expect(screen.getByText(/rows 1 to 2 of 2/)).toBeTruthy());
  await fireEvent.input(pathField(), { target: { value: '   ' } });
  await pick('File');
  expect(menuItem('Open the typed path').disabled).toBe(true);
  await closeMenus();
  await fireEvent.input(pathField(), { target: { value: ' "" ' } }); // so aspas: campo vazio, como para o Enter (1.5.2)
  await pick('File');
  expect(menuItem('Open the typed path').disabled).toBe(true);
  await closeMenus();
  await fireEvent.input(pathField(), { target: { value: '   ' } });
  const loads = count('load_database');
  await fireEvent.submit(pathField().closest('form'));
  await waitFor(() => expect(count('plugin:dialog|open')).toBe(1));
  expect(count('load_database')).toBe(loads);
});

// BRIEF secao 14: arquivo que nao existe da so "File not found: <caminho>" (sem "Could not open"); outra falha tem o prefixo
test('a missing file gives only the short message; another failure says the file could not be opened', async () => {
  await openApp();
  backend.load_database = ({ dbPath }) => {
    throw `[[err.badPath]] ${dbPath}`;
  };
  await openPath('C:\\nope\\x.accdb');
  await waitFor(() => expect(statusText()).toBe('File not found: C:\\nope\\x.accdb'));
  backend.load_database = () => {
    throw 'disk on fire';
  };
  await openPath('C:\\db\\y.duckdb');
  await waitFor(() => expect(statusText()).toBe('Could not open the file: disk on fire'));
});

// arquivo arrastado para a janela abre (o primeiro); nada com dialogo aberto, durante outra abertura ou sem soltar
test('a file dropped on the window opens, unless a dialog is open or the app is busy', async () => {
  await openApp();
  await dropHandler({ payload: { type: 'over', paths: ['C:\\db\\x.duckdb'] } });
  await dropHandler({ payload: { type: 'drop', paths: [] } });
  await settle(); // a abertura chega ao backend depois de um await (file_key/salvo)
  expect(count('load_database')).toBe(1);
  await dropHandler({ payload: { type: 'drop', paths: ['C:\\db\\u.duckdb', 'C:\\db\\v.duckdb'] } });
  await waitFor(() => expect(last('load_database').dbPath).toBe('C:\\db\\u.duckdb'));
  await waitFor(() => expect(pathField().value).toBe('C:\\db\\u.duckdb'));
  await waitFor(() => expect(screen.getByRole('button', { name: 'Open...' }).disabled).toBe(false));
  await pick('Help', 'About mdb2sql');
  await waitFor(() => expect(dialog('about').open).toBe(true));
  await dropHandler({ payload: { type: 'drop', paths: ['C:\\db\\v.duckdb'] } });
  await settle();
  expect(count('load_database')).toBe(2);
  await fireEvent.click(dialog('about').querySelector('.actions button'));
  backend.load_database = hold('load_database');
  await openPath('C:\\db\\w.duckdb');
  await waitFor(() => expect(held.load_database).toHaveLength(1));
  await dropHandler({ payload: { type: 'drop', paths: ['C:\\db\\v.duckdb'] } });
  await settle();
  expect(calls.filter(([c, a]) => c === 'load_database' && a.dbPath === 'C:\\db\\v.duckdb')).toEqual([]);
  held.load_database[0].resolve(opened('C:\\db\\w.duckdb', ['ALPHA']));
});

// caminho longo mostra o fim (o comeco sai com "..."): a vista do caminho fica sobre o campo so fora da edicao
test('the path view covers the field only while it is not being edited', async () => {
  await openApp();
  const view = () => document.querySelector('header .path-view');
  expect(view().textContent).toBe('C:\\db\\t.duckdb');
  expect(view().getAttribute('aria-hidden')).toBe('true');
  expect(pathField().classList.contains('elided')).toBe(true);
  await fireEvent.focus(pathField());
  expect(view()).toBeNull();
  expect(pathField().classList.contains('elided')).toBe(false);
  await fireEvent.blur(pathField());
  expect(view()).toBeTruthy();
});

// ---------- menus e botoes ----------

// nada duplicado na tela: cada botao aparece uma vez (Fechar/Cancelar/OK/Copiar de cada dialogo e "tabela (n)" das
// listas a parte); o Exportar... da Pesquisa Avancada alem do do topo (secao 22). Os menus saem da arvore de menus.js
test('the main window has no repeated button; every tab shows its buttons once', async () => {
  backend.search_terms = () => [{ ord: 0, table: 'ALPHA', count: 1 }];
  await openApp();
  const seen = new Set();
  // botoes na tela (fora dos dialogos fechados e dos menus), pelo nome acessivel
  const onScreen = () => [...document.querySelectorAll('button')].filter((b) => !b.closest('dialog, [role="menu"]')).map((b) => b.getAttribute('aria-label') ?? labelOf(b));
  const repeated = (list) => list.filter((label, i) => list.indexOf(label) !== i && !/^\w+ \(\d+\)$/.test(label));
  for (const tab of ['Data', 'Schema', 'SQL', 'Advanced Search']) {
    await fireEvent.click(screen.getByRole('tab', { name: tab }));
    if (tab === 'Advanced Search') {
      await fireEvent.input(screen.getByRole('textbox', { name: 'Advanced Search' }), { target: { value: 'a' } });
      await fireEvent.click(screen.getByRole('button', { name: 'Search' }));
      await waitFor(() => expect(document.querySelector('.terms-result h2')).toBeTruthy());
    }
    onScreen().forEach((label) => seen.add(label));
    // secao 22: o Exportar... da Pesquisa Avancada (o relatorio) alem do Exportar... do topo (aprovado no mockup v8)
    expect(repeated(onScreen()), tab).toEqual(tab === 'Advanced Search' ? ['Export...'] : []);
  }
  for (const label of ['Open...', 'Export...', 'Columns', 'Run', 'Search', 'Preferences...', 'Copy Data', 'Save', 'Clear']) {
    expect([...seen], label).toContain(label);
  }
  // o Log aberto: Copiar tudo uma vez; o Limpar dele, alem do da Pesquisa Avancada (dono 31/12); a seta do Log e a da barra
  // recolhem o Log (REGRA_VISUAL: as duas)
  await pick('View', 'Log');
  expect(onScreen().filter((label) => label === 'Copy all')).toHaveLength(1);
  expect(repeated(onScreen())).toEqual(['Export...', 'Clear', 'Collapse the log']);
});

// a barra de menus e o botao Exportar... desenham a arvore de menus.js; a lista de exportacao e uma so (EXPORT_MENU):
// a do menu Arquivo, a do botao Exportar... do topo e a do Exportar... da Pesquisa Avancada (o relatorio)
test('menus come from the menus.js tree and the export list is the same in File and in Export...', async () => {
  await openApp();
  const tree = (items) => items.map((item) => (item === '-' ? '-' : translator('en')(item[1])));
  const menuText = (root) =>
    [...root.children].map((node) => (node.classList.contains('separator') ? '-' : labelOf(node.querySelector('button') ?? node)));
  for (const [, text, items] of MENUS) {
    await fireEvent.click(within(screen.getByRole('menubar')).getByRole('menuitem', { name: translator('en')(text) }));
    expect(menuText(screen.getByRole('menu', { name: translator('en')(text) })), text).toEqual(tree(items));
    await closeMenus();
  }
  await pick('File', 'Export');
  const fromFile = menuText(screen.getByRole('menu', { name: 'Export' }));
  await closeMenus();
  await fireEvent.click(screen.getByRole('button', { name: 'Export...' }));
  const fromButton = menuText(document.querySelector('header .dropdown'));
  expect(fromFile).toEqual(tree(EXPORT_MENU));
  expect(fromButton).toEqual(fromFile);
});

// cada botao da tela tem o seu item de menu com a mesma acao e o mesmo estado: Fechar = Arquivo > Fechar (Ctrl+W), Copiar
// tudo do Log = Editar > Copiar todo o Log (desabilitado com o Log vazio)
test('File > Close closes the file, Copy all = Edit > Copy the whole log, both off when there is nothing to do', async () => {
  backend.startup_path = () => '';
  await openApp(null);
  await pick('File');
  expect(menuItem('Close').disabled).toBe(true);
  await closeMenus();
  await pick('Edit');
  expect(menuItem('Copy the whole log').disabled).toBe(true);
  await closeMenus();
  await pick('View', 'Log');
  expect(screen.getByRole('button', { name: 'Copy all' }).disabled).toBe(true);
  await openPath('C:\\db\\t.duckdb');
  await waitFor(() => expect(screen.getByText(/rows 1 to 2 of 2/)).toBeTruthy());
  await pick('Edit', 'Copy the whole log');
  await waitFor(() => expect(clipboard).toHaveLength(1));
  expect(clipboard[0]).toBe(document.querySelector('section.log textarea').value.split('\n').slice(0, -1).join('\n'));
  await fireEvent.click(screen.getByRole('button', { name: 'Copy all' }));
  await waitFor(() => expect(clipboard).toHaveLength(2));
  expect(clipboard[1]).toMatch(/Loaded: t\.duckdb \(2 tables\)/);
  await pick('File', 'Close');
  await waitFor(() => expect(count('close_database')).toBe(1));
  expect(statusText()).toBe('Closed t.duckdb');
  expect(screen.queryAllByRole('option')).toEqual([]);
});

test('View > Columns only on the Data tab with a table, as Go (owner 15/12)', async () => {
  await openApp();
  for (const tab of ['Data', 'Schema', 'SQL', 'Advanced Search', 'Data']) {
    await fireEvent.click(screen.getByRole('tab', { name: tab }));
    await pick('View');
    expect(menuItem('Columns').disabled, tab).toBe(tab !== 'Data');
    await closeMenus();
  }
});

// dono 15/12 ("programacao basica"): clicar na tabela que ja esta aberta nao faz nada, nas 4 (o Rust recarregava)
test('a click on the open table does nothing', async () => {
  await openApp();
  const th = (name) => [...dataGrid().querySelectorAll('th[data-c]')].find((h) => h.textContent.trim().startsWith(name));
  await fireEvent.contextMenu(th('NAME')), await fireEvent.click(screen.getByRole('menuitem', { name: 'Hide this column' }));
  const loads = count('get_table_data');
  await fireEvent.click(screen.getByRole('option', { name: /^ALPHA/ }));
  await settle();
  expect([count('get_table_data') - loads, heads()]).toEqual([0, ['ID']]);
});

// revisao 15/12: a tabela que falhou ao carregar tenta de novo no clique, como o Zig (a escolha volta para a da tela)
test('a click on a table that failed to load tries it again', async () => {
  let fail = true;
  backend.get_table_data = (args) => {
    if (args.tableName === 'BETA' && fail) throw new Error('locked');
    return page(TWO(), [1, 2], args);
  };
  await openApp();
  // revisao 16/12: a tabela da tela fica com o filtro e a ordem que o clique na outra tirou (o proximo Linhas usa os
  // dois), como o Zig
  await fireEvent.click(screen.getByRole('button', { name: /^NAME/ })), await fireEvent.contextMenu(cell(dataGrid(), 'a')), await fireEvent.click(screen.getByRole('menuitem', { name: 'Filter by this value' }));
  await waitFor(() => expect(last('get_table_data').filters).toHaveLength(1));
  await fireEvent.click(screen.getByRole('option', { name: /^BETA/ }));
  await settle();
  await pick('View', 'Rows', '500');
  await waitFor(() => expect(last('get_table_data')).toMatchObject({ tableName: 'ALPHA', limit: 500, sort: { column: 'NAME', desc: false } }));
  expect(last('get_table_data').filters).toHaveLength(1);
  fail = false;
  await fireEvent.click(screen.getByRole('option', { name: /^BETA/ }));
  await waitFor(() => expect(calls.filter(([c, a]) => c === 'get_table_data' && a.tableName === 'BETA')).toHaveLength(2));
});

// PR 35: a ordem da tabela da tela que falha volta para a das linhas da tela (o proximo Linhas nao ordena), como as 4
test('a failed sort of the table on screen goes back to the order of its rows', async () => {
  backend.get_table_data = (args) => {
    if (args.sort) throw new Error('locked');
    return page(TWO(), [1, 2], args);
  };
  await openApp();
  await fireEvent.click(screen.getByRole('button', { name: /^NAME/ }));
  await waitFor(() => expect(statusText()).toMatch(/locked/));
  await pick('View', 'Rows', '500');
  await waitFor(() => expect(last('get_table_data')).toMatchObject({ tableName: 'ALPHA', limit: 500, sort: null }));
});

// revisao 16/12 (OC-2, OC-3, OC-6): Linhas trocado e a recarga falha: Linhas volta ao das linhas da tela e a pagina seguinte
// anda esse tanto (pulava linhas); "So as marcadas" fica como esta (so da tela, nao vai na consulta); a pesquisa digitada
// antes da falha nao roda depois dela (a caixa voltou para a das linhas da tela)
test('a failed reload: Rows goes back to the rows on screen, Only marked stays, the typed search stops', async () => {
  const ids = Array.from({ length: 250 }, (_, i) => i + 1);
  const all = ids.map((id) => ({ ID: id, NAME: `n${id}` }));
  let fail = false;
  backend.get_row_count = () => 250;
  backend.get_table_data = (args) => {
    if (fail) throw new Error('locked');
    return page(all, ids, args);
  };
  await openApp(/rows 1 to 100 of 250/);
  await fireEvent.click(screen.getByRole('radio', { name: 'Current table' }));
  await fireEvent.click(screen.getByRole('button', { name: 'Next' }));
  await waitFor(() => expect(tableInfo()).toBe('ALPHA: rows 101 to 200 of 250'));
  fail = true;
  await pick('View', 'Rows', '500');
  await waitFor(() => expect(statusText()).toMatch(/locked/));
  fail = false;
  expect(screen.getByRole('combobox', { name: 'Rows' }).value).toBe('100');
  await fireEvent.click(screen.getByRole('button', { name: 'Next' }));
  await waitFor(() => expect(tableInfo()).toBe('ALPHA: rows 201 to 250 of 250'));
  expect(last('get_table_data')).toMatchObject({ limit: 100, offset: 200 });
  await fireEvent.click(within(dataGrid()).getAllByRole('checkbox', { name: 'Mark rows' })[0]);
  await fireEvent.click(screen.getByRole('checkbox', { name: 'Only marked' }));
  fail = true;
  const search = screen.getByRole('searchbox', { name: 'Search the table' });
  const loads = count('get_table_data');
  await fireEvent.input(search, { target: { value: 'z' } }); // a pesquisa sairia 300 ms depois; a ordem falha antes
  await fireEvent.click(screen.getByRole('button', { name: /^NAME/ }));
  await waitFor(() => expect(count('get_table_data')).toBe(loads + 1));
  await new Promise((resolve) => setTimeout(resolve, 400));
  expect([count('get_table_data') - loads, search.value, screen.getByRole('checkbox', { name: 'Only marked' }).checked]).toEqual([1, '', true]);
});

// PR 35: Linhas trocado recarrega a aba Dados e a grade da Pesquisa Avancada; a da aba Dados falha e
// Linhas volta: a da Pesquisa Avancada volta tambem (ficava com as linhas do Linhas que falhou)
test('a failed Data reload after another Rows reloads the Advanced Search grid with the Rows that came back', async () => {
  backend.search_terms = () => [{ ord: 0, table: 'ALPHA', count: 1 }];
  await openApp();
  await fireEvent.click(screen.getByRole('tab', { name: 'Advanced Search' }));
  await fireEvent.input(screen.getByRole('textbox', { name: 'Advanced Search' }), { target: { value: 'a' } });
  await fireEvent.click(screen.getByRole('button', { name: 'Search' }));
  await waitFor(() => expect(last('terms_rows')).toMatchObject({ table: 'ALPHA', limit: 100 }));
  backend.get_table_data = () => {
    throw new Error('locked');
  };
  await pick('View', 'Rows', '500');
  await waitFor(() => expect(statusText()).toMatch(/locked/));
  await settle();
  await fireEvent.click(screen.getByRole('tab', { name: 'Data' }));
  expect([screen.getByRole('combobox', { name: 'Rows' }).value, last('terms_rows').limit]).toEqual(['100', 100]);
});

// revisao 16/12 (Opus, MiniMax): F5 com a tabela aberta que agora falha: nenhuma fica escolhida e o clique nela tenta de
// novo, como Python, Go e Zig (ficava escolhida sem linhas e o clique nao fazia nada)
test('F5 when the open table fails: a click on it tries it again', async () => {
  let fail = false;
  backend.get_table_data = (args) => {
    if (fail) throw new Error('locked');
    return page(TWO(), [1, 2], args);
  };
  await openApp();
  fail = true;
  await key('F5');
  await waitFor(() => expect(count('load_database')).toBe(2));
  await settle();
  const loads = count('get_table_data');
  fail = false;
  await fireEvent.click(screen.getByRole('option', { name: /^ALPHA/ }));
  await waitFor(() => expect(count('get_table_data')).toBe(loads + 1));
});

// revisao 15/12: Linhas trocado duas vezes; a resposta antiga chegando por ultimo nao troca a grade Dados
test('Data grid: an older Rows answer that arrives last does not replace the newer one', async () => {
  await openApp();
  backend.get_table_data = hold('data');
  await pick('View', 'Rows', '500');
  await pick('View', 'Rows', '1000');
  const rows = (n) => page(Array.from({ length: n }, (_, i) => ({ ID: i, NAME: `r${i}` })), Array.from({ length: n }, (_, i) => i), { limit: n });
  held.data[1].resolve(rows(3)), await settle();
  held.data[0].resolve(rows(2)), await settle();
  expect(dataGrid().querySelectorAll('tr[data-r]').length).toBe(3);
});

// auditoria 15/12: A, B e A de novo antes de B chegar comeca A sem as ocultas e larguras de antes, como Python, Go e Zig
test('another table clicked and the first one again before it arrives: the first starts over', async () => {
  backend.get_table_data = (args) => (args.tableName === 'BETA' ? hold('beta')() : page(TWO(), [1, 2], args));
  await openApp();
  const th = (name) => [...dataGrid().querySelectorAll('th[data-c]')].find((h) => h.textContent.trim().startsWith(name));
  const measured = th('ID').style.width;
  const grip = th('ID').querySelector('.grip');
  await fireEvent.pointerDown(grip, { clientX: 100, pointerId: 1 });
  await fireEvent.pointerMove(grip, { clientX: 160, pointerId: 1 });
  expect([measured, th('ID').style.width === measured]).toEqual([expect.stringMatching(/^\d+px$/), false]);
  await fireEvent.contextMenu(th('NAME')), await fireEvent.click(screen.getByRole('menuitem', { name: 'Hide this column' }));
  expect(heads()).toEqual(['ID']);
  await fireEvent.click(screen.getByRole('option', { name: /^BETA/ }));
  await fireEvent.click(screen.getByRole('option', { name: /^ALPHA/ }));
  await waitFor(() => expect(heads()).toEqual(['ID', 'NAME']));
  expect(th('ID').style.width).toBe(measured); // medida de novo, nao a arrastada
  held.beta[0].resolve(page(TWO(), [1, 2])), await settle(); // a resposta atrasada de BETA nao conta
  expect([heads(), dataGrid().isConnected]).toEqual([['ID', 'NAME'], true]);
});

// ---------- atalhos ----------

// padrao item 20 e BRIEF secao 4: os atalhos sao os dos itens de menu (passam pelo mesmo comando e valem quando ele vale)
test('keyboard shortcuts run the menu commands', async () => {
  window.__MDB2SQL_SETTINGS__ = { 'mdb2sql.lang': 'en', 'mdb2sql.lastSaveDir': 'D:\\saved' };
  await openApp();
  await key('o', { ctrlKey: true });
  expect(count('plugin:dialog|open')).toBe(1);
  await key('s', { ctrlKey: true });
  await waitFor(() => expect(last('save_dialog').path).toBe('C:\\db\\t (copy).duckdb'));
  // item 28: SQLite, DuckDB e Excel nesta ordem, ja marcado o tipo do aberto (DuckDB)
  expect(last('save_dialog')).toMatchObject({
    title: 'Save as SQLite, DuckDB or Excel (.mdb and .accdb files cannot be written)',
    types: [['SQLite database', 'sqlite'], ['DuckDB database', 'duckdb'], ['Excel workbook', 'xlsx']],
    selected: 1,
  });
  await key('S', { ctrlKey: true, shiftKey: true });
  await waitFor(() => expect(last('save_dialog').path).toBe('D:\\saved\\t.duckdb'));
  await key('f', { ctrlKey: true });
  await waitFor(() => expect(document.activeElement).toBe(screen.getByRole('searchbox', { name: 'Search the table' })));
  await key('d', { ctrlKey: true });
  expect(names()).toEqual(['★ ALPHA', 'BETA']);
  // dono 10/12: sem Ctrl+T, Ctrl+L, Ctrl+1 a 4 e sem Ctrl+Enter fora da caixa do SQL (as acoes ficam nos menus)
  const focused = document.activeElement;
  for (const k of ['t', 'l', '2', '3', '4', 'Enter']) await key(k, { ctrlKey: true });
  await settle();
  expect([document.activeElement, document.querySelector('section.log')]).toEqual([focused, null]);
  expect(screen.getByRole('tab', { name: 'Data' }).getAttribute('aria-selected')).toBe('true');
  await fireEvent.click(screen.getByRole('tab', { name: 'SQL' }));
  const sql = screen.getByRole('textbox', { name: 'SQL' });
  await fireEvent.keyDown(sql, { key: 'Enter', ctrlKey: true });
  await fireEvent.input(sql, { target: { value: 'SELECT 1' } });
  await key('Enter', { ctrlKey: true });
  await settle();
  expect(count('run_sql')).toBe(0); // caixa vazia ou fora dela: nada
  await fireEvent.keyDown(sql, { key: 'Enter', ctrlKey: true });
  await waitFor(() => expect(count('run_sql')).toBe(1));
  await settle();
  expect(count('run_sql')).toBe(1); // uma vez so
  await fireEvent.click(screen.getByRole('tab', { name: 'Advanced Search' }));
  await fireEvent.input(screen.getByRole('textbox', { name: 'Advanced Search' }), { target: { value: 'a' } });
  await key('Enter', { ctrlKey: true });
  await settle();
  expect(count('search_terms')).toBe(0);
  await key('w', { ctrlKey: true });
  await waitFor(() => expect(count('close_database')).toBe(1));
  await key('q', { ctrlKey: true });
  await waitFor(() => expect(count('exit_app')).toBe(1));
});

// F5 nunca recarrega a pagina: reabre o arquivo aberto (nao o texto do campo); sem arquivo aberto, a caixa de escolher
// arquivo; nada durante uma abertura
test('F5 reopens the open file, without one shows the file box, never reloads the page', async () => {
  await openApp();
  await fireEvent.input(pathField(), { target: { value: 'C:\\db\\typed.duckdb' } });
  expect(await key('F5')).toBe(false); // preventDefault
  await waitFor(() => expect(last('load_database').dbPath).toBe('C:\\db\\t.duckdb'));
  expect(count('load_database')).toBe(2);
  await waitFor(() => expect(screen.getByText(/rows 1 to 2 of 2/)).toBeTruthy());
  expect(await key('F5', { ctrlKey: true })).toBe(false);
  expect(count('load_database')).toBe(2);
  backend.load_database = hold('load_database');
  await key('F5');
  await key('F5');
  expect(count('load_database')).toBe(3);
  held.load_database[0].resolve(opened('C:\\db\\t.duckdb', ['ALPHA']));
  await waitFor(() => expect(screen.getByRole('button', { name: 'Open...' }).disabled).toBe(false));
  await key('w', { ctrlKey: true });
  await waitFor(() => expect(count('close_database')).toBe(1));
  await pick('File', 'Reopen');
  expect(count('plugin:dialog|open')).toBe(1);
});

// auditoria 1.5.1: o F5 (o mesmo arquivo de novo) mantem a tabela aberta, a pesquisa e o escopo, como no Python (voltava
// a 1a tabela sem pesquisa); outro arquivo comeca limpo
test('F5 keeps the open table, its search and the scope, as Python', async () => {
  await openApp();
  await fireEvent.click(screen.getByRole('option', { name: /^BETA/ }));
  await waitFor(() => expect(last('get_table_data').tableName).toBe('BETA'));
  await fireEvent.click(screen.getByRole('radio', { name: 'Current table' }));
  await fireEvent.input(screen.getByRole('searchbox', { name: 'Search the table' }), { target: { value: 'a' } });
  await waitFor(() => expect(last('get_table_data').search).toBe('a'));
  await key('F5');
  await waitFor(() => expect(count('load_database')).toBe(2));
  await waitFor(() => expect(last('get_table_data')).toMatchObject({ tableName: 'BETA', search: 'a' }));
  expect(screen.getByRole('searchbox', { name: 'Search the table' }).value).toBe('a');
  expect(screen.getByRole('radio', { name: 'Current table' }).getAttribute('aria-checked')).toBe('true');
  await fireEvent.click(screen.getByRole('radio', { name: 'All tables' })); // no Todas, o F5 refaz a lista (revisao 1.5.1)
  const searches = count('search_all_tables');
  await key('F5');
  await waitFor(() => expect(count('search_all_tables')).toBe(searches + 1));
  await openPath('C:\\db\\other.duckdb');
  await waitFor(() => expect(last('get_table_data')).toMatchObject({ tableName: 'ALPHA', search: '' }));
  await fireEvent.click(screen.getByRole('button', { name: /^NAME/ })), await fireEvent.contextMenu(cell(dataGrid(), 'a')), await fireEvent.click(screen.getByRole('menuitem', { name: 'Filter by this value' }));
  await fireEvent.contextMenu(screen.getByRole('button', { name: /^NAME/ })), await fireEvent.click(screen.getByRole('menuitem', { name: 'Hide this column' })); // e oculta
  backend.get_table_schema = () => [{ name: 'ID', type: 'INTEGER', null: 'NO' }], await key('F5'); // a coluna da ordem e do filtro saiu do arquivo: F5 sem elas, sem erro (as 4)
  await waitFor(() => expect([count('load_database'), last('get_table_data')]).toMatchObject([5, { tableName: 'ALPHA', filters: [], sort: null }])), (backend.get_table_schema = freshBackend().get_table_schema), await key('F5');
  await waitFor(() => expect(screen.getByRole('button', { name: /^NAME/ })).toBeTruthy()); // NAME de volta no arquivo: aparece (a oculta saiu no F5 de antes)
});

// com dialogo aberto (ou Alt) os atalhos da janela nao valem, menos o Ctrl+Q com a barra de progresso (pergunta antes)
test('with a dialog open or Alt held the window shortcuts do nothing', async () => {
  await openApp();
  await key('w', { ctrlKey: true, altKey: true });
  await pick('Help', 'About mdb2sql');
  await waitFor(() => expect(dialog('about').open).toBe(true));
  await key('w', { ctrlKey: true });
  await key('q', { ctrlKey: true });
  await key('F5');
  expect([count('close_database') + count('exit_app'), count('load_database')]).toEqual([0, 1]);
});

// ---------- sair e a pergunta do banco convertido ----------

const convertedApp = async () => {
  backend.startup_path = () => 'C:\\db\\x.accdb';
  backend.load_database = ({ dbPath }) => opened(dbPath, ['ALPHA', 'BETA'], { converted: /\.accdb$/.test(dbPath), source: 'Access ODBC' });
  await openApp();
};
// 1.5.2 (dono, foto 05/12): o Access convertido diz ", converted to SQLite" na barra e no Log, como nas outras 3
test('a converted Access file says "converted to SQLite" in the status bar and in the Log', async () => {
  await convertedApp();
  expect(document.querySelector('.statusbar .source[title]').textContent).toBe('Opened via Access ODBC, converted to SQLite');
  expect(await logText()).toMatch(/Opened via Access ODBC, converted to SQLite/);
});
const askButtons = () => [...dialog('ask').querySelectorAll('.actions > button')];
// largura comum dos botoes de uma caixa: o maior texto nos 3 idiomas (sameSize, com o padding do botao)
// padrao dos dialogos (decisao 2, 01/12): o maior texto nos 3 idiomas + 32 (no jsdom PAD + 6), nunca menos que os botoes
// da barra de cima (Abrir...)
const widest = (keys, pad = PAD + 6) =>
  `${Math.ceil(Math.max(parseFloat(document.getElementById('db-path').closest('form').querySelector('button').style.width) || 0, ...LANGS.flatMap(([c]) => keys.map((k) => translator(c)(k).length * 7 + pad))))}px`;

// item 27: a pergunta do convertido so ao sair: Salvar a esquerda (padrao, com o foco); Voltar e Sair a direita; os 3 com
// a mesma largura; Voltar, Esc e o X da caixa nao saem; Sair sai
test('exit with an unsaved conversion asks Save / Back / Exit; Back, Esc and the X keep the app open', async () => {
  await convertedApp();
  await key('q', { ctrlKey: true });
  await waitFor(() => expect(document.activeElement).toBe(askButtons()[2])); // dono 09/12: Enter = Sair sem salvar
  const ask = dialog('ask');
  expect(ask.open).toBe(true);
  expect(ask.querySelector('h2').textContent).toBe('Database not saved'); // dono 16/12 16h30: o titulo diz o que houve (era Exit)
  expect(ask.querySelector('p').textContent).toBe('Save the converted SQLite of x before exiting?');
  expect(askButtons().map((b) => [b.textContent, b.classList.contains('default'), b.classList.contains('close')])).toEqual([
    ['Save', false, false], ['Back', false, true], ['Exit', true, false],
  ]);
  expect(askButtons().map((b) => b.style.width)).toEqual(Array(3).fill(widest(['file.save', 'common.back', 'file.exit'])));
  expect(ask.querySelector('input[type="checkbox"]')).toBeNull();
  await fireEvent.click(askButtons()[1]);
  expect(ask.open).toBe(false);
  await key('q', { ctrlKey: true });
  await waitFor(() => expect(ask.open).toBe(true));
  await fireEvent(ask, new Event('cancel', { cancelable: true }));
  expect(ask.open).toBe(false);
  // sair com outra abertura em andamento: ela para sem perguntar (como no Go); a pergunta e o Salvar valem para o
  // banco aberto, que a abertura trocaria no meio (1.5.1)
  backend.load_database = hold('load_database');
  backend.cancel_open = () => held.load_database.at(-1).reject('[[err.openCancelled]]');
  await openPath('C:\\db\\u.duckdb');
  await waitFor(() => expect(statusText()).toBe('Opening: u.duckdb'));
  await pick('File', 'Exit');
  await waitFor(() => expect(ask.open).toBe(true));
  expect([count('cancel_open'), ask.querySelector('p').textContent]).toEqual([1, 'Save the converted SQLite of x before exiting?']);
  const x = ask.querySelector('.dialog-x');
  expect([x.textContent, x.getAttribute('aria-label')]).toEqual(['✕', 'Back']); // o ✕ da amostra aprovada (spec_x_prefs, 16/12)
  await fireEvent.click(x);
  expect(ask.open).toBe(false);
  expect(count('exit_app')).toBe(0);
  // o X da janela (o backend segurou e mandou close-requested): a mesma pergunta (quit espera a resposta: sem await)
  handlers['close-requested']();
  await waitFor(() => expect(ask.open).toBe(true));
  await fireEvent.click(askButtons()[2]);
  await waitFor(() => expect(count('exit_app')).toBe(1));
  expect(count('save_dialog')).toBe(0);
});

// 1.5.1: sair durante uma abertura espera ela parar: a pergunta vale para o banco que o backend tem (o novo, se ele ja
// passava do Cancelar; o de antes, se a abertura foi cancelada)
test('exit during an opening waits for it: the exit question is about the database the backend holds', async () => {
  await convertedApp();
  const ask = dialog('ask');
  const question = (name) => `Save the converted SQLite of ${name} before exiting?`;
  backend.load_database = hold('load_database');
  backend.cancel_open = () => null; // o backend ja passou da ultima conferencia do Cancelar
  await openPath('C:\\db\\n.accdb');
  await waitFor(() => expect(held.load_database).toHaveLength(1));
  await key('q', { ctrlKey: true });
  await waitFor(() => expect(count('cancel_open')).toBe(1));
  held.load_database[0].resolve(opened('C:\\db\\n.accdb', ['ALPHA'], { converted: true, source: 'mdbtools' }));
  await waitFor(() => expect(ask.open).toBe(true));
  expect([ask.querySelector('p').textContent, names()]).toEqual([question('n'), ['ALPHA']]);
  await fireEvent.click(askButtons()[1]);
  // cancelada a tempo: o banco de antes (n) continua aberto e a pergunta e dele
  backend.cancel_open = () => held.load_database.at(-1).reject('[[err.openCancelled]]');
  await openPath('C:\\db\\m.accdb');
  await waitFor(() => expect(held.load_database).toHaveLength(2));
  await key('q', { ctrlKey: true });
  await waitFor(() => expect(ask.open).toBe(true));
  expect([ask.querySelector('p').textContent, names(), statusText()]).toEqual([question('n'), ['ALPHA'], 'Opening cancelled: m.accdb']);
  await fireEvent.click(askButtons()[1]);
});

// Salvar da pergunta: caixa cancelada, a pergunta volta; salvo, sai. Vale mesmo com uma consulta rodando (o Salvar do
// menu, nao)
test('Save from the exit question: cancelled it asks again; saved it exits, even with a query running', async () => {
  await convertedApp();
  backend.run_sql = hold('run_sql');
  await fireEvent.click(screen.getByRole('tab', { name: 'SQL' }));
  await fireEvent.input(screen.getByRole('textbox', { name: 'SQL' }), { target: { value: 'SELECT 1' } });
  await fireEvent.keyDown(screen.getByRole('textbox', { name: 'SQL' }), { key: 'Enter', ctrlKey: true });
  await waitFor(() => expect(count('run_sql')).toBe(1));
  await key('s', { ctrlKey: true });
  expect(count('save_dialog')).toBe(0);
  await key('q', { ctrlKey: true });
  await waitFor(() => expect(dialog('ask').open).toBe(true));
  await fireEvent.click(askButtons()[0]);
  await waitFor(() => expect(count('save_dialog')).toBe(1));
  await waitFor(() => expect(dialog('ask').open).toBe(true));
  expect(count('exit_app')).toBe(0);
  backend.save_dialog = () => ['C:\\out\\x.sqlite', 0];
  await fireEvent.click(askButtons()[0]);
  await waitFor(() => expect(count('exit_app')).toBe(1));
  expect(last('export').request).toEqual({ scope: 'converted', format: 'sqlite', path: 'C:\\out\\x.sqlite' });
  const order = calls.map(([c]) => c);
  expect(order.indexOf('export')).toBeLessThan(order.indexOf('discard_converted'));
  expect(order.indexOf('discard_converted')).toBeLessThan(order.indexOf('exit_app'));
  held.run_sql[0].resolve({ columns: [], rows: [], truncated: false });
});

// exportacao em andamento: antes de tudo, Voltar / Sair (Voltar padrao); Sair cancela a exportacao e espera ela parar
test('exit during an export: Back keeps exporting; Exit cancels the export and waits for it to stop', async () => {
  await openApp();
  backend.export = hold('export');
  await pick('File', 'Export', 'Current table', 'CSV...');
  await waitFor(() => expect(held.export).toHaveLength(1));
  expect(dialog('progress').open).toBe(true);
  await key('q', { ctrlKey: true });
  await waitFor(() => expect(dialog('ask').open).toBe(true));
  expect(dialog('ask').querySelector('h2').textContent).toBe('Export in progress');
  expect(dialog('ask').querySelector('p').textContent).toBe('Exiting cancels the export of ALPHA.csv.');
  expect(askButtons().map((b) => [b.textContent, b.classList.contains('default')])).toEqual([['Back', true], ['Exit', false]]);
  await fireEvent.click(askButtons()[0]);
  expect(count('cancel_export')).toBe(0);
  expect(dialog('progress').open).toBe(true);
  await key('q', { ctrlKey: true });
  await waitFor(() => expect(dialog('ask').open).toBe(true));
  await fireEvent.click(askButtons()[1]);
  await waitFor(() => expect(count('cancel_export')).toBe(1));
  await settle();
  expect(count('exit_app')).toBe(0); // espera a exportacao parar
  held.export[0].reject('[[err.exportCancelled]]');
  await waitFor(() => expect(count('exit_app')).toBe(1));
});

// a exportacao era o Salvar da pergunta de sair: Sair cancela a copia e a pergunta do convertido volta (uma por vez)
test('exit while the Save of the exit question copies: the copy stops and the one exit question comes back', async () => {
  await convertedApp();
  backend.save_dialog = () => ['C:\\out\\x.sqlite', 0];
  backend.export = hold('export');
  await key('q', { ctrlKey: true });
  await waitFor(() => expect(dialog('ask').open).toBe(true));
  await fireEvent.click(askButtons()[0]);
  await waitFor(() => expect(held.export).toHaveLength(1));
  await key('q', { ctrlKey: true });
  await waitFor(() => expect(dialog('ask').querySelector('h2')?.textContent).toBe('Export in progress'));
  await fireEvent.click(askButtons()[1]);
  held.export[0].reject('[[err.exportCancelled]]');
  await waitFor(() => expect(dialog('ask').querySelector('h2')?.textContent).toBe('Database not saved'));
  expect(document.querySelectorAll('dialog[open]')).toHaveLength(1);
  expect(count('exit_app')).toBe(0);
});

// fechar o arquivo, abrir outro e reabrir nao perguntam: o convertido nao salvo some e o Log recebe a linha, depois que deu
// certo (abertura que falha nao descarta)
test('closing, opening another file or reopening never asks: the unsaved conversion goes with a Log line', async () => {
  await convertedApp();
  await key('w', { ctrlKey: true });
  await waitFor(() => expect(count('close_database')).toBe(1));
  expect(dialog('ask').open).toBeFalsy();
  expect(await logText()).toMatch(/SQLite converted from x\.accdb discarded/);
  await pick('View', 'Log');
  await openPath('C:\\db\\x.accdb');
  await waitFor(() => expect(screen.getByText(/rows 1 to 2 of 2/)).toBeTruthy());
  backend.load_database = () => {
    throw 'no';
  };
  await openPath('C:\\db\\u.duckdb');
  await waitFor(() => expect(statusText()).toMatch(/Could not open/));
  expect((await logText()).match(/discarded/g)).toHaveLength(1);
  await pick('View', 'Log');
  backend.load_database = ({ dbPath }) => opened(dbPath, ['ALPHA']);
  await key('F5');
  await waitFor(() => expect(statusText()).toBe('Loaded: x.accdb (1 table)'));
  expect(dialog('ask').open).toBeFalsy();
  expect((await logText()).match(/discarded/g)).toHaveLength(2);
});

// REGRA_VISUAL "Dialogos: sempre com OK": 6 dialogos, cada um com o botao padrao, que tem o foco ao abrir; Esc da janela
// de progresso cancela o que ela mostra (exportacao ou pesquisa de termos)
test('every dialog has a default button with the focus; Esc on the progress window cancels what it shows', async () => {
  await openApp();
  expect(document.querySelectorAll('dialog')).toHaveLength(7); // dono 16/12: e "Como a pesquisa compara" (pedido 102)
  await pick('Help', 'About mdb2sql');
  await waitFor(() => expect(document.activeElement).toBe(dialog('about').querySelector('button.default')));
  expect(dialog('about').querySelector('button.default').textContent).toBe('Close');
  await fireEvent.click(dialog('about').querySelector('button.default'));
  await fireEvent.click(screen.getByRole('button', { name: 'Columns' }));
  expect(dialog('columns').querySelector('button.default').textContent).toBe('Close');
  await fireEvent.keyDown(within(dialog('columns')).getByRole('searchbox', { name: 'Filter columns' }), { key: 'Enter' });
  expect(dialog('columns').open).toBe(false);
  backend.export = hold('export');
  await pick('File', 'Export', 'Current table', 'CSV...');
  await waitFor(() => expect(document.activeElement).toBe(dialog('progress').querySelector('button.default')));
  expect(dialog('progress').querySelector('button.default').textContent).toBe('Cancel');
  await fireEvent(dialog('progress'), new Event('cancel', { cancelable: true }));
  expect(count('cancel_export')).toBe(1);
  await fireEvent.click(dialog('progress').querySelector('button.default'));
  expect(count('cancel_export')).toBe(2);
  held.export[0].reject('[[err.exportCancelled]]');
  await waitFor(() => expect(dialog('progress').open).toBe(false));
  await fireEvent.click(screen.getByRole('tab', { name: 'Advanced Search' }));
  await fireEvent.input(screen.getByRole('textbox', { name: 'Advanced Search' }), { target: { value: 'a' } });
  await fireEvent.click(screen.getByRole('button', { name: 'Search' }));
  await waitFor(() => expect(dialog('progress').open).toBe(true));
  await fireEvent(dialog('progress'), new Event('cancel', { cancelable: true }));
  expect(count('cancel_terms')).toBe(1);
  expect(count('cancel_export')).toBe(2);
  held.search_terms[0].resolve([]);
  await waitFor(() => expect(dialog('progress').open).toBe(false));
  await fireEvent.click(screen.getByRole('button', { name: 'Preferences...' }));
  await waitFor(() => expect(document.activeElement).toBe(dialog('prefs').querySelector('button.default')));
  expect(document.activeElement.textContent).toBe('OK');
});

// padrao dos dialogos 01/12 (TA-A5, TA-A7, decisoes 2, 10 e 11): o progresso como o do Python: titulo Exportar ou
// Salvar, "Exportando para <arquivo>: <item>" / "Salvando em <arquivo>"; o Cancelar da largura padrao; o X = Cancelar
test('export and save progress say Export / Save and the file name, as Python; the X cancels', async () => {
  await openApp();
  backend.export = hold('export');
  await pick('File', 'Export', 'Current table', 'CSV...');
  await waitFor(() => expect(dialog('progress').open).toBe(true));
  const progress = dialog('progress');
  const text = () => progress.querySelector('p').textContent.trim();
  expect(progress.querySelector('h2').textContent).toBe('Export');
  expect(text()).toBe('Exporting to ALPHA.csv');
  await handlers['export-progress']({ payload: { done: 1, total: 3, item: 'BETA' } });
  expect(text()).toBe('Exporting to ALPHA.csv: BETA');
  await handlers['export-progress']({ payload: { done: 3, total: 3, item: '[[progress.saving]]' } });
  expect(text()).toBe('Exporting to ALPHA.csv: Saving the .xlsx file');
  expect(progress.querySelector('.actions button').style.width).toBe(widest(['common.cancel']));
  await fireEvent.click(progress.querySelector('.dialog-x'));
  expect(count('cancel_export')).toBe(1);
  held.export[0].reject('[[err.exportCancelled]]');
  await waitFor(() => expect(progress.open).toBe(false));
  backend.save_dialog = () => ['D:\\x\\copia', 2];
  await pick('File', 'Save');
  await waitFor(() => expect(held.export).toHaveLength(2));
  await waitFor(() => expect(progress.open).toBe(true));
  expect(progress.querySelector('h2').textContent).toBe('Save');
  expect(text()).toBe('Saving to copia.xlsx');
  await handlers['export-progress']({ payload: { done: 0, total: 1, item: 'ALPHA' } });
  expect(text()).toBe('Saving to copia.xlsx: ALPHA');
  held.export[1].resolve({ count: 1 });
  await waitFor(() => expect(progress.open).toBe(false));
});

// decisao 5: abrir (ou converter) mostra na barra de baixo a frase, o progresso e um Cancelar com cara de texto, com a
// tela livre (nenhuma janela); o Cancelar cancela na hora; Esc pergunta "Cancel opening {name}?" com o Nao por padrao
// (Enter, Esc e o X continuam abrindo) e o Sim cancela: aviso na barra e no Log, o banco de antes continua aberto
test('open wait: progress and a discreet Cancel in the status bar; Esc asks first, No by default', async () => {
  await openApp();
  backend.load_database = hold('load_database');
  backend.cancel_open = () => held.load_database.at(-1).reject('[[err.openCancelled]]');
  const footer = () => document.querySelector('footer.statusbar');
  const bar = () => footer().querySelector('progress');
  const cancel = () => footer().querySelector('.open-cancel');
  expect([bar(), cancel()]).toEqual([null, null]); // so durante a abertura
  await openPath('C:\\db\\DB3.accdb');
  await waitFor(() => expect(held.load_database).toHaveLength(1));
  expect(statusText()).toBe('Opening: DB3.accdb');
  expect([cancel().textContent, bar().hasAttribute('value'), document.querySelector('dialog[open]')]).toEqual(['Cancel', false, null]);
  // Enter no caminho durante a abertura espera, como o Abrir...: uma abertura so, um so Cancelar (PR 28)
  await fireEvent.submit(pathField().closest('form'));
  expect([count('file_key'), held.load_database.length]).toEqual([1, 1]);
  // 1.5.1: o andamento atrasado de outra abertura (cancelada antes desta) nao aparece nesta: o evento leva o numero
  const id = last('load_database').id;
  await handlers['open-progress']({ payload: { step: 'read', done: 0, total: 9, item: 'OLD', id: id - 1 } });
  expect(statusText()).toBe('Opening: DB3.accdb');
  await handlers['open-progress']({ payload: { step: 'read', done: 2, total: 4, item: 'BETA', id } });
  await waitFor(() => expect(statusText()).toBe('Converting DB3.accdb: table 3 of 4 (BETA)'));
  expect([bar().max, bar().value]).toEqual([8, 2]); // uma barra para as duas etapas
  await handlers['open-progress']({ payload: { step: 'convert', done: 1, total: 4, item: 'ALPHA', id } });
  await waitFor(() => expect([statusText(), bar().value]).toEqual(['Converting DB3.accdb: table 2 of 4 (ALPHA)', 5]));
  // Esc com um menu aberto so fecha o menu
  await fireEvent.click(within(screen.getByRole('menubar')).getByRole('menuitem', { name: 'File' }));
  await closeMenus();
  expect([document.querySelector('.dropdown'), dialog('ask').open]).toEqual([null, false]);
  const ask = dialog('ask');
  for (const how of ['enter', 'esc', 'x']) {
    await key('Escape');
    await waitFor(() => expect(document.activeElement).toBe(ask.querySelector('button.default')));
    expect([ask.querySelector('h2').textContent, ask.querySelector('p').textContent, labels(ask.querySelector('.actions'))]).toEqual(['Open database', 'Cancel opening DB3.accdb?', ['Yes', 'No']]);
    expect(document.activeElement.textContent).toBe('No');
    if (how === 'enter') await fireEvent.click(document.activeElement);
    else if (how === 'esc') await fireEvent(ask, new Event('cancel', { cancelable: true }));
    else await fireEvent.click(ask.querySelector('.dialog-x'));
    expect([ask.open, count('cancel_open'), statusText()]).toEqual([false, 0, 'Converting DB3.accdb: table 2 of 4 (ALPHA)']);
  }
  await key('Escape');
  await waitFor(() => expect(ask.open).toBe(true));
  await fireEvent.click(within(ask).getByRole('button', { name: 'Yes' }));
  await waitFor(() => expect(statusText()).toBe('Opening cancelled: DB3.accdb'));
  expect([count('cancel_open'), footer().classList.contains('warning'), bar(), cancel()]).toEqual([1, true, null, null]);
  // o Cancelar leva o numero da abertura que ele cancela (1.5.1): o backend nao o perde nem o usa na abertura seguinte
  expect(last('cancel_open')).toEqual({ id: last('load_database').id });
  expect(names()).toEqual(['ALPHA', 'BETA']);
  // o Cancelar da barra cancela na hora, sem pergunta
  await openPath('C:\\db\\DB3.accdb');
  await waitFor(() => expect(held.load_database).toHaveLength(2));
  await fireEvent.click(cancel());
  await waitFor(() => expect(cancel()).toBeNull());
  expect([count('cancel_open'), ask.open]).toEqual([2, false]);
  // a abertura que termina com a pergunta na tela leva a pergunta embora, e o arquivo abre
  await openPath('C:\\db\\u.duckdb');
  await waitFor(() => expect(held.load_database).toHaveLength(3));
  await key('Escape');
  await waitFor(() => expect(ask.open).toBe(true));
  held.load_database[2].resolve(opened('C:\\db\\u.duckdb', ['ALPHA']));
  await waitFor(() => expect(names()).toEqual(['ALPHA']));
  expect([ask.open, count('cancel_open')]).toEqual([false, 2]);
  expect(await logText()).toContain('Opening cancelled: DB3.accdb');
  // Cancelar antes de a conversao comecar (a tela ainda confere o arquivo salvo): nada e carregado, o banco de antes fica
  backend.file_key = hold('file_key');
  await openPath('C:\\db\\DB3.accdb');
  await waitFor(() => expect(held.file_key).toHaveLength(1));
  // o andamento atrasado da abertura anterior, com esta ainda no file_key, nao aparece: o numero vem do inicio (REVISAO7 G)
  await handlers['open-progress']({ payload: { step: 'read', done: 0, total: 9, item: 'OLD', id: last('load_database').id } });
  expect(statusText()).toBe('Opening: DB3.accdb');
  await fireEvent.click(cancel());
  held.file_key[0].resolve('k');
  await waitFor(() => expect(statusText()).toBe('Opening cancelled: DB3.accdb'));
  expect([held.load_database.length, count('cancel_open'), names(), cancel()]).toEqual([3, 2, ['ALPHA'], null]);
});

// padrao dos dialogos 01/12 (TA-A8, TA-A9, decisoes 2, 3, 11 e 14): Configuracoes > Preferencias do tamanho da maior aba
// (as duas paginas montadas no mesmo lugar, a outra invisivel, inerte e fora da leitura de tela), minimo de 460 px; as
// da aba, minimo de 340 px; as abas como as da janela; OK sem cor de destaque e da largura padrao; o X = Cancelar
test('Preferences keep their size across tabs; tabs as the window ones; OK without accent; the X cancels', async () => {
  await openApp();
  await pick('Settings', 'Preferences...');
  const prefs = dialog('prefs');
  await waitFor(() => expect(prefs.open).toBe(true));
  expect(prefs.classList.contains('settings')).toBe(true);
  const pages = () => [...prefs.querySelectorAll('.pref-page')].map((p) => [p.classList.contains('inactive'), p.getAttribute('aria-hidden'), !!p.inert]);
  expect(pages()).toEqual([[false, null, false], [true, 'true', true]]);
  const tabs = [...prefs.querySelectorAll('[role="tab"]')];
  expect(tabs.map((b) => [b.textContent, b.classList.contains('secondary')])).toEqual([['General', false], ['Advanced Search', false]]);
  await fireEvent.click(tabs[1]);
  expect(pages()).toEqual([[true, 'true', true], [false, null, false]]);
  const actions = [...prefs.querySelectorAll('.actions button')];
  expect(actions.map((b) => [b.textContent, b.classList.contains('default'), b.classList.contains('secondary')])).toEqual([['OK', true, true], ['Cancel', false, true]]);
  expect(actions.map((b) => b.style.width)).toEqual(Array(2).fill(widest(['common.ok', 'common.cancel'])));
  await fireEvent.click(within(prefs).getByRole('radio', { name: 'Contains' }));
  const saves = count('save_setting');
  await fireEvent.click(prefs.querySelector('.dialog-x'));
  expect(prefs.open).toBe(false);
  expect(count('save_setting')).toBe(saves);
  await fireEvent.click(screen.getByRole('tab', { name: 'Advanced Search' }));
  await fireEvent.click(screen.getByRole('button', { name: 'Preferences...' }));
  await waitFor(() => expect(prefs.open).toBe(true));
  expect(prefs.classList.contains('settings')).toBe(false);
  expect(within(prefs).getByRole('radio', { name: 'Contains' }).checked).toBe(false);
  expect(prefs.querySelectorAll('.pref-page')).toHaveLength(1);
});

// 1.5.1: Arquivo > Abrir nao comeca mais na ultima pasta usada (uma exportacao a mudava): comeca na pasta das
// Preferencias, senao em Downloads (open_dir do backend); Preferencias > Geral mostra a pasta em uso e troca
test('File > Open starts in the default folder of the Preferences, never in the last folder', async () => {
  const saved = {};
  backend.save_setting = ({ key, value }) => void (saved[key] = value);
  backend.open_dir = () => saved['mdb2sql.defaultDir'] || 'C:\\Users\\u\\Downloads';
  backend.startup_path = () => '';
  window.__MDB2SQL_SETTINGS__ = { 'mdb2sql.lang': 'en', 'mdb2sql.lastDir': 'C:\\tmp\\last' };
  await openApp(null);
  await pick('File', 'Open...');
  await waitFor(() => expect(count('plugin:dialog|open')).toBe(1));
  expect(last('plugin:dialog|open').options.defaultPath).toBe('C:\\Users\\u\\Downloads');
  await pick('Settings', 'Preferences...');
  const prefs = dialog('prefs');
  await waitFor(() => expect(prefs.open).toBe(true));
  const field = within(prefs).getByRole('textbox', { name: 'Default folder to open databases' });
  expect(field.value).toBe('C:\\Users\\u\\Downloads');
  backend['plugin:dialog|open'] = () => 'D:\\bancos';
  await fireEvent.click(within(prefs).getByRole('button', { name: 'Choose...' }));
  await waitFor(() => expect(field.value).toBe('D:\\bancos'));
  expect(last('plugin:dialog|open').options).toEqual({ title: 'Default folder to open databases', directory: true, defaultPath: 'C:\\Users\\u\\Downloads' });
  await fireEvent.click(within(prefs).getByRole('button', { name: 'OK' }));
  expect(calls).toContainEqual(['save_setting', { key: 'mdb2sql.defaultDir', value: 'D:\\bancos' }]);
  backend['plugin:dialog|open'] = () => null;
  await pick('File', 'Open...');
  await waitFor(() => expect(count('plugin:dialog|open')).toBe(3));
  expect(last('plugin:dialog|open').options.defaultPath).toBe('D:\\bancos');
});

// ---------- exportacoes ----------

// padrao item 17: tabela com pesquisa (ou filtro) pergunta tabela inteira ou so as N linhas; a pesquisa que ainda esperava
// os 300 ms vale antes (o numero mostrado e o exportado); Cancelar e Esc nao exportam; Todas as tabelas nao pergunta
test('exporting a searched table asks whole table or only the rows found; Cancel and Esc export nothing', async () => {
  backend.get_row_count = ({ search, filters }) => (search || filters.length ? 1 : 2);
  await openApp();
  await fireEvent.click(screen.getByRole('radio', { name: 'Current table' }));
  await fireEvent.input(screen.getByRole('searchbox', { name: 'Search the table' }), { target: { value: 'a' } });
  await fireEvent.click(screen.getByRole('button', { name: 'Export...' }));
  await fireEvent.click(menuItem('Current table'));
  await fireEvent.click(menuItem('CSV...'));
  await waitFor(() => expect(dialog('ask').open).toBe(true));
  expect(last('get_table_data').search).toBe('a');
  // padrao dos dialogos 01/12 (TA-A1..A4, decisoes 2 e 3): titulo Exportar e a pergunta; os 3 a direita (o 1o abre o
  // grupo da direita), nenhum em destaque (todos neutros), Tabela inteira e o padrao; o X = Cancelar
  expect(askButtons().map((b) => [b.textContent, b.classList.contains('default'), b.classList.contains('close'), b.classList.contains('secondary')])).toEqual([
    ['Whole table', true, true, true], ['Only the 1 row found', false, false, true], ['Cancel', false, false, true],
  ]);
  expect(dialog('ask').querySelector('h2').textContent).toBe('Export');
  expect(dialog('ask').querySelector('p').textContent).toBe('Export the whole table or only the 1 row found?');
  // a largura dos 3: o maior texto nos 3 idiomas + 32, nunca menor que a dos botoes da barra de cima
  const top = parseFloat(screen.getByRole('button', { name: 'Open...' }).style.width);
  const widths = askButtons().map((b) => parseFloat(b.style.width));
  expect(new Set(widths).size).toBe(1);
  expect(widths[0]).toBeGreaterThanOrEqual(top);
  expect(dialog('ask').querySelector('.dialog-x').getAttribute('aria-label')).toBe('Cancel');
  await fireEvent.click(askButtons()[1]);
  await waitFor(() => expect(last('export')).toBeTruthy());
  expect(last('plugin:dialog|save').options).toEqual({
    title: 'Current table', // o titulo do item, sem o formato, como o Python (TA-A13)
    defaultPath: 'C:\\db\\ALPHA.csv',
    filters: [{ name: 'CSV UTF-8', extensions: ['csv'] }],
  });
  expect(last('export').request).toEqual({ scope: 'table', table: 'ALPHA', format: 'csv', path: 'C:\\out\\ALPHA.csv', filters: [], search: 'a' });
  await pick('File', 'Export', 'Current table', 'Excel (.xlsx)...');
  await waitFor(() => expect(dialog('ask').open).toBe(true));
  await fireEvent.click(askButtons()[0]);
  await waitFor(() => expect(count('export')).toBe(2));
  expect(last('export').request).toEqual({ scope: 'table', table: 'ALPHA', format: 'xlsx', path: 'C:\\out\\ALPHA.xlsx' });
  await pick('File', 'Export', 'Current table', 'CSV...');
  await waitFor(() => expect(dialog('ask').open).toBe(true));
  await fireEvent.click(askButtons()[2]);
  await pick('File', 'Export', 'Current table', 'CSV...');
  await waitFor(() => expect(dialog('ask').open).toBe(true));
  await fireEvent(dialog('ask'), new Event('cancel', { cancelable: true }));
  await settle();
  await pick('File', 'Export', 'Current table', 'CSV...');
  await waitFor(() => expect(dialog('ask').open).toBe(true));
  await fireEvent.click(dialog('ask').querySelector('.dialog-x'));
  await settle();
  expect(dialog('ask').open).toBe(false);
  expect(count('export')).toBe(2);
  expect(count('plugin:dialog|save')).toBe(2);
  // Todas as tabelas com termo: a grade nao e a da tabela, exporta sem perguntar
  await fireEvent.click(screen.getByRole('radio', { name: 'All tables' }));
  await pick('File', 'Export', 'Current table', 'CSV...');
  await waitFor(() => expect(count('export')).toBe(3));
  expect(dialog('ask').open).toBeFalsy();
});

// BRIEF secao 4: nome sugerido e o pedido de cada exportacao; a pasta escolhida fica lembrada
test('each export suggests its name and sends its request', async () => {
  await openApp();
  const run = async (...path) => {
    const before = count('export');
    await pick('File', 'Export', ...path);
    await waitFor(() => expect(count('export')).toBe(before + 1));
    return [last('plugin:dialog|save').options.defaultPath, last('export').request];
  };
  const labelsEn = ['Table', 'Column', 'Type', 'Nullable', 'Yes', 'No'];
  expect(await run('Current table schema', 'Excel (.xlsx)...')).toEqual([
    'C:\\db\\ALPHA_schema.xlsx',
    { scope: 'schema', table: 'ALPHA', labels: labelsEn, format: 'xlsx', path: 'C:\\out\\ALPHA_schema.xlsx' },
  ]);
  expect(await run('Database schema', 'CSV...')).toEqual(['C:\\db\\t_schema.csv', { scope: 'schema', labels: labelsEn, format: 'csv', path: 'C:\\out\\t_schema.csv' }]);
  expect(calls).toContainEqual(['save_setting', { key: 'mdb2sql.lastSaveDir', value: 'C:\\out' }]);
  expect(calls).toContainEqual(['save_setting', { key: 'mdb2sql.lastDir', value: 'C:\\out' }]);
  // nada a exportar: desabilitado (sem marcas, sem resultado de SQL, sem busca em todas as tabelas, sem termos)
  await pick('File', 'Export');
  expect(['Marked rows', 'SQL result', 'All-tables search result (Excel)...', 'Advanced Search report'].map((l) => menuItem(l).disabled)).toEqual([true, true, true, true]);
  expect(menuItem('Current table').disabled).toBe(false);
  await closeMenus();
  // marcadas: "<tabela>_marcadas", as identidades das linhas
  await fireEvent.click(within(dataGrid()).getAllByRole('checkbox', { name: 'Mark rows' })[1]);
  expect(await run('Marked rows', 'CSV...')).toEqual(['C:\\db\\ALPHA_marcadas.csv', { scope: 'marked', table: 'ALPHA', ids: [2], format: 'csv', path: 'C:\\out\\ALPHA_marcadas.csv' }]);
  // resultado do SQL: query.csv / query.xlsx, com o SQL que gerou o resultado
  await fireEvent.click(screen.getByRole('tab', { name: 'SQL' }));
  await fireEvent.input(screen.getByRole('textbox', { name: 'SQL' }), { target: { value: 'SELECT 1 AS n' } });
  await fireEvent.click(screen.getByRole('button', { name: 'Run' }));
  await waitFor(() => expect(screen.getByRole('region', { name: 'SQL result' })).toBeTruthy());
  expect(await run('SQL result', 'Excel (.xlsx)...')).toEqual(['C:\\db\\query.xlsx', { scope: 'sql', sql: 'SELECT 1 AS n', format: 'xlsx', path: 'C:\\out\\query.xlsx' }]);
  // busca em todas as tabelas com resultado
  backend.search_all_tables = () => [{ table: 'BETA', count: 3 }];
  await fireEvent.click(screen.getByRole('tab', { name: 'Data' }));
  await fireEvent.input(screen.getByRole('searchbox', { name: 'Search the table' }), { target: { value: 'x' } });
  await fireEvent.keyDown(screen.getByRole('searchbox', { name: 'Search the table' }), { key: 'Enter' });
  await waitFor(() => expect(screen.getByRole('button', { name: 'BETA (3)' })).toBeTruthy());
  expect(await run('All-tables search result (Excel)...')).toEqual(['C:\\db\\t_busca.xlsx', { scope: 'found', search: 'x', format: 'xlsx', path: 'C:\\out\\t_busca.xlsx' }]);
});

// 1.5.11 (dono 31/12): a tabela atual sai na ordem da grade (sem ordem escolhida, o pedido dos testes acima)
test('exporting the current table sends the order of the grid', async () => {
  await openApp();
  await fireEvent.click(dataGrid().querySelectorAll('.sort-head')[1]);
  await waitFor(() => expect(last('get_table_data').sort).toEqual({ column: 'NAME', desc: false }));
  await pick('File', 'Export', 'Current table', 'CSV...');
  await waitFor(() => expect(last('export')?.request).toEqual({ scope: 'table', table: 'ALPHA', sort: { column: 'NAME', desc: false }, format: 'csv', path: 'C:\\out\\ALPHA.csv' }));
});

// 1.5.11 (dono 31/12): a aba Schema de uma tabela com chave primaria ganha a 4a coluna, e a exportacao dela tambem; a do banco, nao
test('the Schema of a table with a primary key has one more column, on the screen and in its export', async () => {
  const [id, name] = backend.get_table_schema();
  backend.get_table_schema = () => [{ ...id, key: 1 }, { ...name, key: 0 }];
  await openApp();
  await fireEvent.click(screen.getByRole('tab', { name: 'Schema' }));
  const cells = (sel) => [...screen.getByRole('region', { name: 'Schema of ALPHA' }).querySelectorAll(sel)].map((el) => el.textContent.trim());
  await pick('Settings', 'Show NULL'); // a coluna fora da chave fica vazia: nao e um NULL do banco
  expect([cells('th[data-c]'), cells('td[data-c]')]).toEqual([['Column', 'Type', 'Nullable', 'Primary key'], ['ID', 'INTEGER', 'No', '1', 'NAME', 'VARCHAR', 'Yes', '']]);
  await pick('Settings', 'Show NULL');
  const labelsEn = ['Table', 'Column', 'Type', 'Nullable', 'Yes', 'No'];
  await pick('File', 'Export', 'Current table schema', 'CSV...');
  await waitFor(() => expect(last('export')?.request.labels).toEqual([...labelsEn, 'Primary key']));
  await pick('File', 'Export', 'Database schema', 'CSV...');
  await waitFor(() => expect(last('export').request.labels).toEqual(labelsEn));
});

// 1.5.11 (dono 31/12): tabela, marcadas e SQL tambem em SQLite e DuckDB; Banco inteiro no fim da lista: uma copia, com o titulo,
// o andamento e a frase de exportacao, que nao conta como Salvar (a conversao do Access continua por salvar)
test('Export to SQLite and DuckDB, and the whole database, is never a Save', async () => {
  backend.load_database = ({ dbPath }) => opened(dbPath, ['ALPHA', 'BETA'], { converted: true });
  backend.export = () => ({ count: 2, cut: 0 });
  await openApp();
  const run = async (...path) => {
    const before = count('export');
    await pick('File', 'Export', ...path);
    await waitFor(() => expect([count('export'), dialog('progress').open]).toEqual([before + 1, false]));
    const { title, defaultPath } = last('plugin:dialog|save').options;
    return [title, defaultPath, last('export').request, statusText()];
  };
  expect(await run('Current table', 'SQLite (.sqlite)...')).toEqual([
    'Current table', 'C:\\db\\ALPHA.sqlite', { scope: 'table', table: 'ALPHA', format: 'sqlite', path: 'C:\\out\\ALPHA.sqlite' }, 'Exported 2 rows to C:\\out\\ALPHA.sqlite',
  ]);
  expect(await run('Whole database', 'SQLite (.sqlite)...')).toEqual([
    'Whole database', 'C:\\db\\t.sqlite', { scope: 'database', format: 'sqlite', path: 'C:\\out\\t.sqlite' }, 'Exported 2 tables to C:\\out\\t.sqlite',
  ]);
  expect((await run('Whole database', 'DuckDB (.duckdb)...')).slice(1, 3)).toEqual(['C:\\db\\t (copy).duckdb', { scope: 'database', format: 'duckdb', path: 'C:\\out\\t (copy).duckdb' }]); // o aberto e t.duckdb
  backend.export = hold('export');
  await pick('File', 'Export', 'Whole database', 'Excel (.xlsx)...');
  await waitFor(() => expect(held.export).toHaveLength(1));
  expect(['h2', 'p'].map((el) => dialog('progress').querySelector(el).textContent.trim())).toEqual(['Export', 'Exporting to t.xlsx']);
  held.export[0].resolve({ count: 2, cut: 0 });
  await waitFor(() => expect(dialog('progress').open).toBe(false));
  expect([count('discard_converted'), calls.filter(([cmd, args]) => cmd === 'save_setting' && args.key === 'mdb2sql.savedSqlite')]).toEqual([0, []]);
  await pick('File', 'Exit');
  await waitFor(() => expect(dialog('ask').open).toBe(true)); // a pergunta do convertido nao salvo continua
});

// 1.5.11: texto maior que uma celula do Excel sai cortado: a frase do fim diz quantos e e um aviso, no Exportar e no Salvar
test('texts cut at the Excel cell limit: a warning at the end of the export and save sentences', async () => {
  let cut = 3;
  backend.export = () => ({ count: 1, cut });
  backend.save_dialog = () => ['C:\\out\\t.xlsx', 2];
  await openApp();
  await pick('File', 'Export', 'Current table', 'Excel (.xlsx)...');
  await waitFor(() => expect(statusText()).toBe('Exported 1 row to C:\\out\\ALPHA.xlsx (3 texts cut at 32,767 characters, the limit of an Excel cell)'));
  expect(document.querySelector('footer').classList.contains('warning')).toBe(true);
  cut = 1;
  await pick('File', 'Save');
  await waitFor(() => expect(statusText()).toBe('Exported 1 table to C:\\out\\t.xlsx (1 text cut at 32,767 characters, the limit of an Excel cell)'));
  expect(await logText()).toMatch(/ALPHA\.xlsx \(3 texts cut at 32,767 characters, the limit of an Excel cell\)\n.*t\.xlsx \(1 text cut/);
  expect(statusText()).toMatch(/1 text cut at 32,767 characters, the limit of an Excel cell\)$/); // com o Log aberto, a barra diz o mesmo
});

// PR 32: Ctrl+Enter na pesquisa da tabela e no filtro da lista nao pesquisa nem filtra; dono 10/12: nem roda o
// SQL (o Ctrl+Enter so vale na caixa do SQL)
test('Ctrl+Enter in the table search or the table filter does nothing', async () => {
  await openApp();
  await fireEvent.click(screen.getByRole('tab', { name: 'SQL' }));
  await fireEvent.input(screen.getByRole('textbox', { name: 'SQL' }), { target: { value: 'SELECT 1 AS n' } });
  await fireEvent.click(screen.getByRole('tab', { name: 'Data' }));
  const search = screen.getByRole('searchbox', { name: 'Search the table' });
  await fireEvent.input(search, { target: { value: 'x' } });
  const before = count('get_table_data') + count('search_all_tables');
  await fireEvent.keyDown(search, { key: 'Enter', ctrlKey: true });
  const filter = screen.getByRole('searchbox', { name: /^Filter \d+ tables$/ });
  await fireEvent.input(filter, { target: { value: 'AL' } });
  await fireEvent.keyDown(filter, { key: 'Enter', ctrlKey: true });
  await settle();
  expect([count('run_sql'), count('get_table_data') + count('search_all_tables')]).toEqual([0, before]);
});

// exportacoes de pasta (um CSV por tabela): o seletor de pasta, e uma pergunta so se algum arquivo ja existe ali
test('folder exports pick a folder and ask once when files already exist', async () => {
  await openApp();
  backend['plugin:dialog|open'] = () => 'D:\\csv';
  backend.export_existing = () => 2;
  await pick('File', 'Export', 'All tables to CSV (one file per table)...');
  await waitFor(() => expect(dialog('ask').open).toBe(true));
  expect(last('plugin:dialog|open').options).toEqual({ title: 'All tables to CSV (one file per table)', directory: true, defaultPath: 'C:\\db' });
  expect(last('export_existing')).toEqual({ request: { scope: 'tables', format: 'csv', path: 'D:\\csv' } });
  // padrao dos dialogos (01/12, decisoes 12 e 13): a pergunta do app (nao a caixa do Windows, que nao fecha com Esc e
  // sai no idioma do sistema), titulo Exportar, Sim e Nao do catalogo; Nao e o padrao; Esc e o X sao Nao
  expect(dialog('ask').querySelector('h2').textContent).toBe('Export');
  expect(dialog('ask').querySelector('p').textContent).toBe('2 files already exist in this folder. Replace them?');
  expect(askButtons().map((b) => [b.textContent, b.classList.contains('default')])).toEqual([['Yes', false], ['No', true]]);
  expect(document.activeElement).toBe(askButtons()[1]);
  expect(count('plugin:dialog|message')).toBe(0);
  await fireEvent.click(askButtons()[1]);
  await pick('File', 'Export', 'All tables to CSV (one file per table)...');
  await waitFor(() => expect(dialog('ask').open).toBe(true));
  await fireEvent(dialog('ask'), new Event('cancel', { cancelable: true }));
  await pick('File', 'Export', 'All tables to CSV (one file per table)...');
  await waitFor(() => expect(dialog('ask').open).toBe(true));
  await fireEvent.click(dialog('ask').querySelector('.dialog-x'));
  await settle();
  expect(count('export')).toBe(0);
  await pick('File', 'Export', 'All tables to CSV (one file per table)...');
  await waitFor(() => expect(dialog('ask').open).toBe(true));
  await fireEvent.click(askButtons()[0]);
  await waitFor(() => expect(count('export')).toBe(1));
  backend.export_existing = () => 0;
  await pick('File', 'Export', 'All tables to CSV (one file per table)...');
  await waitFor(() => expect(count('export')).toBe(2));
  expect(count('plugin:dialog|message')).toBe(0);
  expect(last('export').request).toEqual({ scope: 'tables', format: 'csv', path: 'D:\\csv' });
  expect(calls).toContainEqual(['save_setting', { key: 'mdb2sql.lastSaveDir', value: 'D:\\csv' }]);
});

// PR 34: a linha de status fica no arquivo aberto (1.5.3); a pesquisa que deu certo tira dela o erro
// antigo ja visto no Log, como o Go
test('a successful Advanced Search takes an old seen error off the status line', async () => {
  backend.search_terms = () => Promise.reject('disk on fire');
  await openApp();
  await fireEvent.click(screen.getByRole('tab', { name: 'Advanced Search' }));
  await fireEvent.input(screen.getByRole('textbox', { name: 'Advanced Search' }), { target: { value: 'zz' } });
  await fireEvent.click(screen.getByRole('button', { name: 'Search' }));
  await waitFor(() => expect(statusText()).toBe('Error: disk on fire'));
  await fireEvent.click(screen.getByRole('button', { name: 'Show the log' }));
  await fireEvent.click(screen.getAllByRole('button', { name: 'Collapse the log' })[0]);
  expect(statusText()).toBe('Error: disk on fire'); // visto: continua ate a proxima acao que da certo
  backend.search_terms = () => [{ ord: 0, table: 'ALPHA', count: 1 }];
  await fireEvent.click(screen.getByRole('button', { name: 'Search' }));
  await waitFor(() => expect(document.getElementById('terms-summary')?.textContent).toMatch(/^Found \(1 of 1 term\)/));
  expect(statusText()).toBe('Loaded: t.duckdb (2 tables)');
});

// auditoria 15/12 (CHANGELOG 1.5.3: cada grade fica com as ocultas ate mostrar outra tabela ou resultado): outro Linhas
// refazia a grade da Pesquisa Avancada com todas as colunas
test('another Rows keeps the hidden columns of the Advanced Search grid', async () => {
  backend.search_terms = () => [{ ord: 0, table: 'ALPHA', count: 1 }];
  await openApp();
  await fireEvent.click(screen.getByRole('tab', { name: 'Advanced Search' }));
  await fireEvent.input(screen.getByRole('textbox', { name: 'Advanced Search' }), { target: { value: 'a' } });
  await fireEvent.click(screen.getByRole('button', { name: 'Search' }));
  const ths = () => [...document.querySelectorAll('.terms-grid th[data-c]')];
  const termHeads = () => ths().map((th) => th.textContent.replace(th.querySelector('.arrow-place.off')?.textContent ?? '', '').trim());
  await waitFor(() => expect(termHeads()).toEqual(['ID', 'NAME']));
  await fireEvent.contextMenu(ths()[1]), await fireEvent.click(screen.getByRole('menuitem', { name: 'Hide this column' }));
  expect(termHeads()).toEqual(['ID']);
  // e a largura arrastada a mao (A33)
  const grip = ths()[0].querySelector('.grip');
  await fireEvent.pointerDown(grip, { clientX: 200, pointerId: 1 });
  grip.onpointermove({ clientX: 260 });
  await settle();
  const dragged = ths()[0].style.width;
  expect([dragged, dragged === `${ths()[0].getBoundingClientRect().width}px`]).toEqual([expect.stringMatching(/^\d+px$/), false]);
  await pick('View', 'Rows', '500');
  await waitFor(() => expect(last('terms_rows').limit).toBe(500));
  await settle();
  expect([termHeads(), ths()[0].style.width]).toEqual([['ID'], dragged]);
  const loads = count('terms_rows');
  await fireEvent.click(screen.getByRole('button', { name: /^ALPHA/ })); // a da grade: nada, como P, G e Z (revisao 15/12)
  expect(count('terms_rows')).toBe(loads);
});

// revisao 15/12 (A35): A, B e A de novo antes de B chegar: a grade da Pesquisa Avancada de A comeca de novo, como o Zig
test('Advanced Search: another table and the first again before it arrives: the first starts over', async () => {
  backend.search_terms = () => [{ ord: 0, table: 'ALPHA', count: 1 }, { ord: 1, table: 'BETA', count: 1 }];
  await openApp();
  await fireEvent.click(screen.getByRole('tab', { name: 'Advanced Search' }));
  await fireEvent.input(screen.getByRole('textbox', { name: 'Advanced Search' }), { target: { value: 'a' } });
  await fireEvent.click(screen.getByRole('button', { name: 'Search' }));
  const ths = () => [...document.querySelectorAll('.terms-grid th[data-c]')];
  const termHeads = () => ths().map((th) => th.textContent.replace(th.querySelector('.arrow-place.off')?.textContent ?? '', '').trim());
  await waitFor(() => expect(termHeads()).toEqual(['ID', 'NAME']));
  await fireEvent.contextMenu(ths()[1]), await fireEvent.click(screen.getByRole('menuitem', { name: 'Hide this column' }));
  const rowsOf = backend.terms_rows;
  backend.terms_rows = (args) => (args.table === 'BETA' ? hold('beta')() : rowsOf(args));
  await fireEvent.click(screen.getByRole('button', { name: /^BETA/ }));
  await fireEvent.click(screen.getByRole('button', { name: /^ALPHA/ }));
  await settle();
  expect(termHeads()).toEqual(['ID', 'NAME']);
});

// revisao 16/12: a tabela da Pesquisa Avancada que falha: a lista volta para a da grade (sem recarregar; outro Linhas
// fica com a grade dela) e o clique na que falhou tenta de novo, como a aba Dados e o Zig
test('Advanced Search: a table that fails to load goes back to the one on screen and a click tries it again', async () => {
  backend.search_terms = () => [{ ord: 0, table: 'ALPHA', count: 1 }, { ord: 1, table: 'BETA', count: 1 }];
  await openApp();
  await fireEvent.click(screen.getByRole('tab', { name: 'Advanced Search' }));
  await fireEvent.input(screen.getByRole('textbox', { name: 'Advanced Search' }), { target: { value: 'a' } });
  await fireEvent.click(screen.getByRole('button', { name: 'Search' }));
  const ths = () => [...document.querySelectorAll('.terms-grid th[data-c]')];
  const termHeads = () => ths().map((th) => th.textContent.replace(th.querySelector('.arrow-place.off')?.textContent ?? '', '').trim());
  await waitFor(() => expect(termHeads()).toEqual(['ID', 'NAME']));
  await fireEvent.contextMenu(ths()[1]), await fireEvent.click(screen.getByRole('menuitem', { name: 'Hide this column' }));
  let fail = true;
  const rowsOf = backend.terms_rows;
  backend.terms_rows = (args) => {
    if (args.table === 'BETA' && fail) throw new Error('locked');
    return rowsOf(args);
  };
  const loads = count('terms_rows');
  await fireEvent.click(screen.getByRole('button', { name: /^BETA/ })), await settle();
  expect([count('terms_rows') - loads, screen.getByRole('button', { name: /^ALPHA/ }).classList.contains('selected')]).toEqual([1, true]);
  await pick('View', 'Rows', '500');
  await waitFor(() => expect(last('terms_rows')).toMatchObject({ table: 'ALPHA', limit: 500 }));
  await settle();
  expect(termHeads()).toEqual(['ID']);
  fail = false;
  await fireEvent.click(screen.getByRole('button', { name: /^BETA/ }));
  await waitFor(() => expect(last('terms_rows').table).toBe('BETA'));
});

// revisao 15/12: Linhas trocado duas vezes; a resposta antiga chegando por ultimo nao troca a grade da nova
test('Advanced Search grid: an older Rows answer that arrives last does not replace the newer one', async () => {
  backend.search_terms = () => [{ ord: 0, table: 'ALPHA', count: 1 }];
  await openApp();
  await fireEvent.click(screen.getByRole('tab', { name: 'Advanced Search' }));
  await fireEvent.input(screen.getByRole('textbox', { name: 'Advanced Search' }), { target: { value: 'a' } });
  await fireEvent.click(screen.getByRole('button', { name: 'Search' }));
  const shown = () => document.querySelectorAll('.terms-grid tr[data-r]').length;
  await waitFor(() => expect(shown()).toBe(1));
  backend.terms_rows = hold('terms_rows');
  await pick('View', 'Rows', '500');
  await pick('View', 'Rows', '1000');
  const rows = (n) => ({ columns: [{ name: 'ID', type: 'INTEGER' }], rows: Array.from({ length: n }, (_, i) => ({ ID: i })), total: n });
  held.terms_rows[1].resolve(rows(3)), await settle();
  held.terms_rows[0].resolve(rows(2)), await settle();
  expect(shown()).toBe(3);
});

// secao 19: relatorio da Pesquisa Avancada: "<banco> - Advanced Search.<ext>" (CSV numa pasta), so com tabela achada
test('Advanced Search report: name of the database and the tab, a folder for CSV, off with no table found', async () => {
  backend.search_terms = () => [];
  await openApp();
  await fireEvent.click(screen.getByRole('tab', { name: 'Advanced Search' }));
  await fireEvent.input(screen.getByRole('textbox', { name: 'Advanced Search' }), { target: { value: 'zz' } });
  await fireEvent.click(screen.getByRole('button', { name: 'Search' }));
  await waitFor(() => expect(document.querySelector('.terms-result h2')?.textContent).toMatch(/^Found \(0 of 1 term\)/));
  expect(document.querySelector('.found').textContent.trim()).toBe(''); // 1.5.3: a lista vazia, sem frase, como as outras 3
  await pick('File', 'Export');
  expect(menuItem('Advanced Search report').disabled).toBe(true);
  await closeMenus();
  expect(screen.getByRole('button', { name: 'Save' }).disabled).toBe(true);
  backend.search_terms = () => [{ ord: 0, table: 'ALPHA', count: 1 }];
  await fireEvent.click(screen.getByRole('button', { name: 'Search' }));
  await waitFor(() => expect(screen.getByRole('button', { name: 'Save' }).disabled).toBe(false));
  await pick('File', 'Export', 'Advanced Search report', 'DuckDB (.duckdb)...');
  await waitFor(() => expect(count('export')).toBe(1));
  expect(last('plugin:dialog|save').options.defaultPath).toBe('C:\\db\\t - Advanced Search.duckdb');
  expect(last('plugin:dialog|save').options.title).toBe('Advanced Search report');
  expect(last('export').request).toEqual({ scope: 'terms', labels: [], format: 'duckdb', path: 'C:\\out\\t - Advanced Search.duckdb' });
  backend['plugin:dialog|open'] = () => 'D:\\rel';
  await pick('File', 'Export', 'Advanced Search report', 'CSV...');
  await waitFor(() => expect(count('export')).toBe(2));
  expect(last('plugin:dialog|open').options.directory).toBe(true);
  expect(last('export').request).toEqual({ scope: 'terms', labels: [], format: 'csv', path: 'D:\\rel' });
});

// ---------- lista de tabelas ----------

// onda 2 (1.4.1): abrir mostra a lista e a 1a tabela sem esperar as contagens; a coluna Linhas se preenche depois
test('open: the list and the first table show before the row counts, which fill the Rows column afterwards', async () => {
  await openApp(); // a 1a tabela com linhas na tela, e o contador ainda nao respondeu
  await waitFor(() => expect(held.table_rows).toHaveLength(1));
  // padrao item 6 (= Zig): as colunas Tabela e Linhas
  expect([...document.querySelectorAll('.table-head span')].map((s) => s.textContent)).toEqual(['Table', 'Rows']);
  const list = screen.getByRole('listbox', { name: 'Table list' }); // os titulos descrevem a lista (leitor de tela)
  expect(document.getElementById(list.getAttribute('aria-describedby')).textContent).toBe('TableRows');
  expect([rowsCell('ALPHA'), rowsCell('BETA')]).toEqual(['', '']);
  const order = calls.map(([c]) => c);
  expect(order.indexOf('table_rows')).toBeGreaterThan(order.indexOf('get_table_data'));
  held.table_rows[0].resolve([2000, null]); // null: a tabela que nao deu para contar fica vazia, nunca 0
  await waitFor(() => expect(rowsCell('ALPHA')).toBe('2,000'));
  expect(rowsCell('BETA')).toBe('');
});

test('opening another file or closing this one drops the row counts still on the way', async () => {
  await openApp();
  await waitFor(() => expect(held.table_rows).toHaveLength(1));
  backend.load_database = () => opened('C:\\db\\u.duckdb', ['ALPHA', 'GAMMA']);
  await openPath('C:\\db\\u.duckdb');
  await waitFor(() => expect(held.table_rows).toHaveLength(2)); // o outro arquivo abriu e pediu as contagens dele
  held.table_rows[0].resolve([7, 7]); // resposta atrasada do primeiro arquivo
  await settle();
  expect([rowsCell('ALPHA'), rowsCell('GAMMA')]).toEqual(['', '']);
  held.table_rows[1].resolve([3, 4]);
  await waitFor(() => expect([rowsCell('ALPHA'), rowsCell('GAMMA')]).toEqual(['3', '4']));
  // fechar: a contagem que estava a caminho nao preenche a lista de quem abrir depois, nem do mesmo arquivo
  backend.load_database = () => opened('C:\\db\\t.duckdb', ['ALPHA', 'BETA']);
  await fireEvent.submit(pathField().closest('form'));
  await waitFor(() => expect(held.table_rows).toHaveLength(3));
  await key('w', { ctrlKey: true });
  await waitFor(() => expect(screen.queryByRole('option', { name: /^ALPHA/ })).toBeNull());
  await fireEvent.submit(pathField().closest('form'));
  await waitFor(() => expect(held.table_rows).toHaveLength(4));
  held.table_rows[2].resolve([9, 9]); // resposta atrasada do arquivo fechado
  await settle();
  expect([rowsCell('ALPHA'), rowsCell('BETA')]).toEqual(['', '']);
  held.table_rows[3].resolve([1, 2]);
  await waitFor(() => expect([rowsCell('ALPHA'), rowsCell('BETA')]).toEqual(['1', '2']));
});

// favoritas: "★ " antes do nome, no topo da lista em ordem alfabetica (com o filtro tambem); clique direito na lista ou
// Ctrl+D; so na memoria (fechar e abrir outro mantem, nada gravado); o menu abre abaixo do ponto, o da barra de status acima
test('favorite tables go on top with a star, by right click or Ctrl+D, kept while the app runs', async () => {
  backend.load_database = ({ dbPath }) => opened(dbPath, ['ALPHA', 'BETA', 'GAMMA', 'ZULU']);
  await openApp();
  await fireEvent.contextMenu(screen.getByRole('option', { name: /^GAMMA/ }), { clientX: 30, clientY: 100 });
  const menu = screen.getByRole('menu', { name: 'Add to favorites' });
  expect(menu.style.top).toBe('104px');
  await fireEvent.click(within(menu).getByRole('menuitem', { name: 'Add to favorites' }));
  expect(names()).toEqual(['★ GAMMA', 'ALPHA', 'BETA', 'ZULU']);
  await key('d', { ctrlKey: true }); // a tabela aberta (ALPHA)
  expect(names()).toEqual(['★ ALPHA', '★ GAMMA', 'BETA', 'ZULU']);
  await fireEvent.contextMenu(screen.getByRole('option', { name: /^★ GAMMA/ }), { clientX: 30, clientY: 100 });
  expect(screen.getByRole('menu', { name: 'Remove from favorites' })).toBeTruthy();
  await key('Escape');
  // com o filtro: so as que passam, favoritas primeiro
  await fireEvent.input(screen.getByRole('searchbox', { name: 'Filter 4 tables' }), { target: { value: 'a' } });
  await fireEvent.keyDown(screen.getByRole('searchbox', { name: 'Filter 4 tables' }), { key: 'Enter' });
  await waitFor(() => expect(names()).toEqual(['★ ALPHA', '★ GAMMA', 'BETA']));
  await key('w', { ctrlKey: true });
  await openPath('C:\\db\\u.duckdb');
  await waitFor(() => expect(names()).toEqual(['★ ALPHA', '★ GAMMA', 'BETA', 'ZULU']));
  expect(calls.filter(([c, a]) => c === 'save_setting' && /favor/i.test(a.key))).toEqual([]);
  await fireEvent.contextMenu(document.querySelector('footer'), { clientX: 30, clientY: 500 });
  expect(screen.getByRole('menu', { name: 'Copy' }).style.top).toBe('480px');
  await key('Escape');
  await key('w', { ctrlKey: true });
  await waitFor(() => expect(count('close_database')).toBe(2));
  await pick('View');
  expect(menuItem('Favorite or unfavorite table').disabled).toBe(true); // sem tabela aberta
});

// lista de tabelas: setas, Home e End trocam a tabela aberta
test('arrows, Home and End in the table list open the next table', async () => {
  backend.load_database = ({ dbPath }) => opened(dbPath, ['ALPHA', 'BETA', 'GAMMA']);
  await openApp();
  const list = screen.getByRole('listbox', { name: 'Table list' });
  await fireEvent.keyDown(list, { key: 'ArrowDown' });
  await waitFor(() => expect(last('get_table_data').tableName).toBe('BETA'));
  await fireEvent.keyDown(list, { key: 'End' });
  await waitFor(() => expect(last('get_table_data').tableName).toBe('GAMMA'));
  await fireEvent.keyDown(list, { key: 'Home' });
  await waitFor(() => expect(last('get_table_data').tableName).toBe('ALPHA'));
  const loads = count('get_table_data');
  for (const k of ['ArrowUp', 'Home']) await fireEvent.keyDown(list, { key: k }); // na ponta: como o clique na aberta
  expect(count('get_table_data')).toBe(loads);
  expect(list.getAttribute('aria-activedescendant')).toBe('table-0');
  expect(list.tagName).toBe('DIV'); // a lista nativa (<select size>) cortava nomes longos
});

// ---------- Sobre e aviso de X11 ----------

// secao 18 b: Sobre igual nas 4: MDB2SQL (Rust) e so estas linhas, nesta ordem, depois GitHub / GitLab (abrem no navegador)
test('About: the same lines in the 4 versions, then the two links', async () => {
  await openApp();
  await pick('Help', 'About mdb2sql');
  const about = dialog('about');
  await waitFor(() => expect(document.activeElement).toBe(about.querySelector('.actions button')));
  expect(last('about')).toEqual({ svelteVersion: expect.stringMatching(/^5\.\d+\.\d+/) });
  expect(about.querySelector('h2').textContent).toBe('About mdb2sql'); // TA-D2: o titulo do Python, Go e Zig
  expect([...about.querySelectorAll('p:not(.links)')].map((p) => p.textContent)).toEqual([
    'MDB2SQL (Rust) - 2026-11-26T14:33', 'Version 1.3.0 - commit 0123456789abcdef0123456789abcdef01234567',
    'Rust 1.91.0, Tauri 2.9.0, Svelte 5.0.0, WebView2 142.0', 'Tools: SQLite 3.50.4, DuckDB 1.4.2, mdbtools 1.0.1',
    'ODBC driver support, if installed.', 'Author: Mauricio Menon', 'License: GPLv2',
  ]);
  // 06/12 (foto): sem espaco antes da barra saia "GitHub/ GitLab"; o Go mostra "GitHub / GitLab"
  expect(about.querySelector('.links').textContent.replace(/\s+/g, ' ').trim()).toBe('GitHub / GitLab');
  expect([...about.querySelectorAll('.links a')].map((a) => [a.textContent, a.getAttribute('href')])).toEqual(ABOUT.links);
  expect(about.querySelector('dl, .tagline, .version')).toBeNull();
  await fireEvent.click(within(about).getByRole('link', { name: 'GitLab' }));
  expect(last('plugin:opener|open_url')).toEqual({ url: 'https://gitlab.com/mauricio.menon/mdb2sql' });
});

// onda 4 (item 4): outra tabela atualiza a mesma grade em vez de recria-la ({#key} recriava a grade inteira a cada
// tabela); as larguras arrastadas a mao voltam ao conteudo, como antes. Nas outras grades, o mesmo com outro resultado
test('another table updates the same grid, and the widths dragged by hand go back', async () => {
  await openApp();
  const grid = dataGrid();
  const grip = grid.querySelector('th[data-c="1"] .grip');
  await fireEvent.pointerDown(grip, { clientX: 200, pointerId: 1 });
  grip.onpointermove({ clientX: 260 });
  await settle();
  const dragged = grid.querySelector('th[data-c="1"]').style.width;
  expect(dragged).toMatch(/px$/);
  await fireEvent.click(screen.getByRole('option', { name: /^BETA/ }));
  await waitFor(() => expect(dataGrid('BETA')).toBeTruthy());
  expect(dataGrid('BETA')).toBe(grid);
  const head = grid.querySelector('th[data-c="1"]'); // dono 07/12: medida de novo nas linhas da outra tabela
  expect([head.style.width, head.style.width === dragged]).toEqual([`${head.getBoundingClientRect().width}px`, false]);
});

// 1.5.3, como Go, Python e Zig: a largura arrastada no Schema volta com a aba (a grade sai da pagina); outra tabela mede
test('the Schema grid keeps its dragged width across tabs and another table measures again', async () => {
  await openApp();
  const head = async () => (await fireEvent.click(screen.getByRole('tab', { name: 'Schema' })), await settle(), document.querySelector('main th[data-c="1"]'));
  const grip = (await head()).querySelector('.grip');
  await fireEvent.pointerDown(grip, { clientX: 200, pointerId: 1 });
  grip.onpointermove({ clientX: 230 });
  await settle();
  const dragged = grip.parentElement.style.width;
  await fireEvent.click(screen.getByRole('tab', { name: 'Data' }));
  expect([dragged, (await head()).style.width]).toEqual([expect.stringMatching(/^\d+px$/), dragged]);
  await fireEvent.click(screen.getByRole('option', { name: /^BETA/ }));
  await waitFor(async () => expect((await head()).style.width).toBe(''));
  // 15/12: o F5 com a grade fora da tela mantem a largura, como na aba Dados; outro arquivo com a mesma tabela mede
  // de novo com a grade na tela (a 1a tabela do outro arquivo tambem e ALPHA)
  await fireEvent.click(screen.getByRole('option', { name: /^ALPHA/ })), await settle(); // a tabela chega (o backend falso responde na hora)
  const grip2 = (await head()).querySelector('.grip');
  await fireEvent.pointerDown(grip2, { clientX: 200, pointerId: 1 }), grip2.onpointermove({ clientX: 230 }), await settle();
  const width2 = grip2.parentElement.style.width, pages = count('get_table_data');
  await fireEvent.click(screen.getByRole('tab', { name: 'Data' })), await key('F5');
  await waitFor(() => expect(count('get_table_data')).toBe(pages + 1));
  expect((await head()).style.width).toBe(width2);
  await openPath('C:\\db\\other.duckdb');
  await waitFor(async () => expect([count('load_database'), (await head()).style.width]).toEqual([3, '']));
});

// dono 01/12: o Sobre tem o icone do app como o Python (72 x 72 a esquerda, no alto, antes do titulo e das linhas); o
// mesmo desenho da janela (icons\icon.png)
test('About shows the app icon at the left of the text, as Python', async () => {
  await openApp();
  await pick('Help', 'About mdb2sql');
  const about = dialog('about');
  const icon = about.querySelector('img.about-icon');
  expect(icon).not.toBeNull();
  expect([icon.getAttribute('width'), icon.getAttribute('height'), icon.getAttribute('alt')]).toEqual(['72', '72', '']);
  expect(icon.getAttribute('src')).toMatch(/icon\.png$/);
  // a imagem e o bloco do texto lado a lado: a imagem primeiro, o titulo, as linhas e os links no bloco ao lado
  const text = icon.nextElementSibling;
  expect([text.querySelector('h2')?.textContent, text.querySelectorAll('p:not(.links)').length, !!text.querySelector('.links')]).toEqual(['About mdb2sql', 7, true]);
});

// REGRA_X11: aviso curto, link Ajuda (abre no navegador), comando com Copiar; a mesma linha no Log
test('X11 warning: short lines, a Help link and a Copy button for the command', async () => {
  backend.display_warning = () => ({ missing: 'no_server', display: ':0', distro: 'Debian', command: 'sudo apt install xwayland', link: 'https://example.org/x11' });
  await openApp();
  const x11 = dialog('x11');
  await waitFor(() => expect(document.activeElement).toBe(within(x11).getByRole('button', { name: 'OK' })));
  expect([...x11.querySelectorAll('p')].map((p) => p.textContent.replace(/\s+/g, ' ').trim())).toEqual([
    'X11 unavailable; using Wayland.',
    'X server not responding (DISPLAY=:0)',
    'Debian: sudo apt install xwayland Copy',
  ]);
  await fireEvent.click(within(x11).getByRole('button', { name: 'Copy' }));
  await waitFor(() => expect(clipboard).toEqual(['sudo apt install xwayland']));
  await fireEvent.click(within(x11).getByRole('link', { name: 'Help' }));
  expect(last('plugin:opener|open_url')).toEqual({ url: 'https://example.org/x11' });
  await fireEvent.click(within(x11).getByRole('button', { name: 'OK' }));
  expect(await logText()).toMatch(/Display mode: X11 unavailable; using Wayland\. X server not responding \(DISPLAY=:0\) Debian: sudo apt install xwayland/);
});

// padrao dos dialogos 01/12 (TA-D2, TA-D3, TA-D5, TA-A10, TA-A11, decisoes 1 a 3 e 11): Sobre com o titulo "Sobre o
// mdb2sql" e "MDB2SQL (Rust)" na 1a linha; Fechar, OK e Copiar da largura padrao e sem cor de destaque; Copiar = OK;
// Colunas so com o nome e Enter fecha de qualquer lugar; o X fecha as tres
test('About, display warning and Columns: titles, same-size buttons without accent, Enter and the X', async () => {
  backend.display_warning = () => ({ missing: 'no_server', display: ':0', distro: 'Debian', command: 'sudo apt install xwayland', link: 'https://example.org/x11' });
  await openApp();
  const x11 = dialog('x11');
  await waitFor(() => expect(document.activeElement).toBe(within(x11).getByRole('button', { name: 'OK' })));
  const copy = within(x11).getByRole('button', { name: 'Copy' });
  const ok = within(x11).getByRole('button', { name: 'OK' });
  await waitFor(() => expect(copy.style.width).toBe(widest(['x11.copy', 'common.ok'])));
  expect(ok.style.width).toBe(copy.style.width);
  expect([ok.classList.contains('secondary'), ok.classList.contains('default')]).toEqual([true, true]);
  await fireEvent.click(x11.querySelector('.dialog-x'));
  expect(x11.open).toBe(false);

  await pick('Help', 'About mdb2sql');
  const about = dialog('about');
  await waitFor(() => expect(about.open).toBe(true));
  expect(about.querySelector('h2').textContent).toBe('About mdb2sql');
  expect(about.querySelector('h2 + p').textContent).toBe('MDB2SQL (Rust) - 2026-11-26T14:33');
  const close = about.querySelector('.actions button');
  expect([close.classList.contains('secondary'), close.style.width]).toEqual([true, widest(['common.close'])]);
  await fireEvent.click(about.querySelector('.dialog-x'));
  expect(about.open).toBe(false);

  await fireEvent.click(screen.getByRole('button', { name: 'Columns' }));
  const columns = dialog('columns');
  expect(columns.querySelector('.column-list small')).toBeNull();
  expect(columns.querySelector('.column-list label').textContent.trim()).toBe('ID');
  expect(columns.querySelector('.actions button.default').classList.contains('secondary')).toBe(true);
  const box = within(columns).getAllByRole('checkbox')[1];
  await fireEvent.keyDown(box, { key: 'Enter' });
  expect(columns.open).toBe(false);
  await fireEvent.click(screen.getByRole('button', { name: 'Columns' }));
  await fireEvent.keyDown(within(columns).getByRole('button', { name: 'Hide all' }), { key: 'Enter' });
  expect(columns.open).toBe(true); // num botao, Enter faz o dele
  await fireEvent.click(columns.querySelector('.dialog-x'));
  expect(columns.open).toBe(false);
});

// ---------- pesquisa da aba Dados ----------

// item 5 do dono: seletor de duas opcoes junto ao campo (nada de checkbox); o padrao em Configuracoes, gravado
// (Todas as tabelas sem valor gravado, secao 18 a)
test('Data search scope: a two-option selector by the field; its default in Settings, saved', async () => {
  await openApp();
  const bar = document.querySelector('.data-bar');
  const radios = within(within(bar).getByRole('radiogroup', { name: 'Search in' })).getAllByRole('radio');
  expect(radios.map((r) => [r.textContent, r.getAttribute('aria-checked')])).toEqual([['Current table', 'false'], ['All tables', 'true']]);
  expect(bar.querySelector('input[type="checkbox"]')).toBeNull();
  await pick('Settings', 'Default search scope', 'Current table');
  expect(last('save_setting')).toEqual({ key: 'mdb2sql.searchScope', value: 'table' });
  expect(radios.map((r) => r.getAttribute('aria-checked'))).toEqual(['true', 'false']);
  await pick('Settings', 'Default search scope');
  expect(menuItem('Current table').getAttribute('aria-checked')).toBe('true');
  await fireEvent.click(menuItem('All tables'));
  expect(last('save_setting')).toEqual({ key: 'mdb2sql.searchScope', value: null });
});

test('a saved default scope Current table is where the search starts', async () => {
  window.__MDB2SQL_SETTINGS__ = { 'mdb2sql.lang': 'en', 'mdb2sql.searchScope': 'table' };
  await openApp();
  expect(screen.getByRole('radio', { name: 'Current table' }).getAttribute('aria-checked')).toBe('true');
});

// Todas as tabelas lista as achadas; escolher uma abre com a mesma pesquisa, Tabela atual e sem os filtros por valor
// (decisao 1: a grade mostra o numero da lista)
test('All tables lists the tables found; choosing one opens it with the same search and no value filters', async () => {
  backend.search_all_tables = () => [{ table: 'ALPHA', count: 1 }];
  await openApp();
  await fireEvent.contextMenu(cell(dataGrid(), 'b'));
  await fireEvent.click(screen.getByRole('menuitem', { name: 'Filter by this value' }));
  await waitFor(() => expect(last('get_table_data').filters).toEqual([{ column: 'NAME', value: 'b' }]));
  const search = screen.getByRole('searchbox', { name: 'Search the table' });
  await fireEvent.input(search, { target: { value: ' a ' } });
  await fireEvent.keyDown(search, { key: 'Enter' });
  await waitFor(() => expect(last('search_all_tables')).toEqual({ search: 'a' }));
  await fireEvent.click(await screen.findByRole('button', { name: 'ALPHA (1)' }));
  await waitFor(() => expect(last('get_table_data')).toMatchObject({ tableName: 'ALPHA', search: 'a', filters: [] }));
  expect(screen.getByRole('radio', { name: 'Current table' }).getAttribute('aria-checked')).toBe('true');
});

// dono 16/12 (pedido 100): a tabela aberta da lista de Todas as tabelas mostra, dentro da busca, a volta a essa lista (Todas
// as tabelas, o mesmo termo, a lista pesquisada de novo) enquanto fica em Tabela atual com esse termo; outro termo, outro
// escopo, o F5 ou outro arquivo a tiram
test('a table opened from the All tables list goes back to that list by the arrow in the search box', async () => {
  backend.search_all_tables = () => [{ table: 'BETA', count: 3 }];
  await openApp();
  const search = screen.getByRole('searchbox', { name: 'Search the table' });
  const back = () => screen.queryByRole('button', { name: 'Back to the list of all tables' });
  const fromList = async () => {
    await fireEvent.click(screen.getByRole('radio', { name: 'All tables' }));
    await fireEvent.input(search, { target: { value: 'tensao' } }), await fireEvent.keyDown(search, { key: 'Enter' });
    await fireEvent.click(await screen.findByRole('button', { name: 'BETA (3)' }));
    await waitFor(() => expect(last('get_table_data')).toMatchObject({ tableName: 'BETA', search: 'tensao' }));
  };
  expect(back()).toBeNull();
  await fromList();
  expect([back().title, back().parentElement, !!back().querySelector('svg')]).toEqual(['Back to the list of all tables', search.parentElement, true]);
  const searches = count('search_all_tables');
  await fireEvent.click(back());
  expect(await screen.findByRole('button', { name: 'BETA (3)' })).toBeTruthy();
  expect([screen.getByRole('radio', { name: 'All tables' }).getAttribute('aria-checked'), search.value, count('search_all_tables'), back(), document.activeElement]).toEqual(['true', 'tensao', searches + 1, null, search]);
  const loaded = (n) => waitFor(() => expect(count('load_database')).toBe(n));
  for (const leave of [() => fireEvent.input(search, { target: { value: 'tensao x' } }), () => fireEvent.click(screen.getByRole('radio', { name: 'All tables' })), async () => (await key('F5'), await loaded(2)), async () => (await openPath('C:\\db\\other.duckdb'), await loaded(3))]) {
    await fromList();
    expect(back()).not.toBeNull();
    await leave();
    await waitFor(() => expect(back()).toBeNull());
  }
});

// PR 35 e spec A46 R4-3: a tabela da lista que falha ao abrir (a da tela, com o termo da lista, ou
// outra): o escopo e a caixa voltam ao que eram, a lista volta e a seta sai (ficava com a da tela), como o Zig; a que
// abriu e depois falha numa recarga (a ordem) fica com a seta, como Python, Go e Zig
test('a table of the All tables list that fails to open brings the list back, without the back arrow', async () => {
  backend.search_all_tables = () => [{ table: 'ALPHA', count: 1 }, { table: 'BETA', count: 1 }];
  let fail = () => false;
  backend.get_table_data = (args) => {
    if (fail(args)) throw new Error('locked');
    return page(TWO(), [1, 2], args);
  };
  await openApp();
  const search = screen.getByRole('searchbox', { name: 'Search the table' });
  const back = () => screen.queryByRole('button', { name: 'Back to the list of all tables' });
  const state = () => [screen.getByRole('radio', { name: 'All tables' }).getAttribute('aria-checked'), search.value, !!screen.queryByRole('button', { name: 'BETA (1)' }), !!back()];
  await fireEvent.click(screen.getByRole('radio', { name: 'Current table' }));
  await fireEvent.input(search, { target: { value: 'x' } }), await fireEvent.keyDown(search, { key: 'Enter' });
  await waitFor(() => expect(last('get_table_data')).toMatchObject({ tableName: 'ALPHA', search: 'x' }));
  await fireEvent.click(screen.getByRole('radio', { name: 'All tables' }));
  fail = () => true;
  for (const name of ['ALPHA (1)', 'BETA (1)']) {
    await fireEvent.click(await screen.findByRole('button', { name }));
    await settle();
    expect(state(), name).toEqual(['true', 'x', true, false]);
  }
  fail = (args) => !!args.sort;
  await fireEvent.click(screen.getByRole('button', { name: 'BETA (1)' }));
  await waitFor(() => expect(back()).not.toBeNull());
  await fireEvent.click(screen.getByRole('button', { name: /^NAME/ }));
  await waitFor(() => expect(statusText()).toMatch(/locked/));
  expect(state()).toEqual(['false', 'x', false, true]);
});

// spec A46 secao 8 (dono confirma): outra tabela clicada fica com o termo da caixa e ja vem filtrada, como Python e Go (o
// Rust limpava a caixa); em Todas as tabelas a lista do termo fica
test('another table clicked keeps the term of the search box', async () => {
  backend.search_all_tables = () => [{ table: 'ALPHA', count: 1 }];
  await openApp();
  const search = screen.getByRole('searchbox', { name: 'Search the table' });
  await fireEvent.click(screen.getByRole('radio', { name: 'Current table' }));
  await fireEvent.input(search, { target: { value: 'b' } }), await fireEvent.keyDown(search, { key: 'Enter' });
  await waitFor(() => expect(last('get_table_data')).toMatchObject({ tableName: 'ALPHA', search: 'b' }));
  await fireEvent.click(screen.getByRole('option', { name: /^BETA/ }));
  await waitFor(() => expect(last('get_table_data')).toMatchObject({ tableName: 'BETA', search: 'b' }));
  expect(search.value).toBe('b');
  await fireEvent.click(screen.getByRole('radio', { name: 'All tables' }));
  await screen.findByRole('button', { name: 'ALPHA (1)' });
  await fireEvent.click(screen.getByRole('option', { name: /^ALPHA/ }));
  await waitFor(() => expect(last('get_table_data')).toMatchObject({ tableName: 'ALPHA', search: 'b' }));
  expect([search.value, tableInfo()]).toEqual(['b', '1 table with matching rows']);
});

// revisao 16/12 (R4-2): a recarga que falha com a lista de Todas as tabelas na tela deixa na caixa o termo da lista; so em
// Tabela atual a caixa volta para a pesquisa das linhas da tela (como o Zig)
test('a failed reload under the All tables list keeps the term of the list in the box', async () => {
  backend.search_all_tables = () => [{ table: 'ALPHA', count: 1 }];
  await openApp();
  backend.get_table_data = () => {
    throw new Error('locked');
  };
  const search = screen.getByRole('searchbox', { name: 'Search the table' });
  await fireEvent.input(search, { target: { value: 'x' } }), await fireEvent.keyDown(search, { key: 'Enter' });
  await screen.findByRole('button', { name: 'ALPHA (1)' });
  await pick('View', 'Rows', '500');
  await waitFor(() => expect(statusText()).toMatch(/locked/));
  expect([search.value, !!screen.queryByRole('button', { name: 'ALPHA (1)' })]).toEqual(['x', true]);
});

// apagar o termo e trocar o escopo antes de 300 ms: o recarregamento agendado continua (a grade ficava filtrada sob o
// campo vazio)
test('switching scope with the field just emptied keeps the pending table reload', async () => {
  await openApp();
  await fireEvent.click(screen.getByRole('radio', { name: 'Current table' }));
  const search = screen.getByRole('searchbox', { name: 'Search the table' });
  await fireEvent.input(search, { target: { value: 'a' } });
  await fireEvent.keyDown(search, { key: 'Enter' });
  await waitFor(() => expect(last('get_table_data').search).toBe('a'));
  await fireEvent.input(search, { target: { value: '' } });
  await fireEvent.click(screen.getByRole('radio', { name: 'All tables' }));
  await waitFor(() => expect(last('get_table_data').search).toBe(''), { timeout: 1000 });
});

// decisao 4: resposta velha de Todas as tabelas nunca aparece (outro termo, outro escopo); falha tira o "Pesquisando"
// e mostra o erro
test('All tables: a stale answer never shows and a failure ends the searching state', async () => {
  backend.search_all_tables = hold('search_all_tables');
  await openApp();
  const search = screen.getByRole('searchbox', { name: 'Search the table' });
  const type = async (text) => {
    const before = held.search_all_tables?.length ?? 0;
    await fireEvent.input(search, { target: { value: text } });
    await fireEvent.keyDown(search, { key: 'Enter' });
    await waitFor(() => expect(held.search_all_tables).toHaveLength(before + 1));
  };
  await type('a');
  await waitFor(() => expect(held.search_all_tables).toHaveLength(1));
  expect(tableInfo()).toBe('Searching all tables'), expect([...document.querySelectorAll('.pages button')].map((b) => b.disabled)).toEqual([true, true]); // dono 09/12: no lugar, desabilitadas
  await type('b');
  await type('c');
  await waitFor(() => expect(held.search_all_tables).toHaveLength(3));
  held.search_all_tables[0].resolve([{ table: 'ALPHA', count: 9 }]); // resposta de "a"
  held.search_all_tables[1].reject('old failure'); // falha de "b"
  await settle();
  expect(screen.queryByRole('button', { name: 'ALPHA (9)' })).toBeNull();
  expect(tableInfo()).toBe('Searching all tables');
  expect(statusText()).not.toBe('old failure');
  held.search_all_tables[2].reject('boom');
  await waitFor(() => expect(tableInfo()).toBe(''));
  expect(statusText()).toBe('Error: boom'); // TA-D7: o prefixo do Python
  // outro escopo e volta: a resposta da pesquisa anterior a troca nao aparece
  await type('d');
  await waitFor(() => expect(held.search_all_tables).toHaveLength(4));
  await fireEvent.click(screen.getByRole('radio', { name: 'Current table' }));
  await fireEvent.click(screen.getByRole('radio', { name: 'All tables' }));
  await waitFor(() => expect(held.search_all_tables).toHaveLength(5));
  held.search_all_tables[3].resolve([{ table: 'ALPHA', count: 9 }]);
  held.search_all_tables[4].resolve([{ table: 'BETA', count: 1 }]);
  await waitFor(() => expect(tableInfo()).toBe('1 table with matching rows'));
  expect(labels(screen.getByRole('group', { name: 'Tables with matching rows' }))).toEqual(['BETA (1)']);
});

// decisao 2: outro arquivo limpa o filtro de tabelas e a pesquisa e volta ao escopo de Configuracoes
test('opening another file clears the table filter and the search and goes back to the default scope', async () => {
  await openApp();
  const filter = screen.getByRole('searchbox', { name: 'Filter 2 tables' });
  await fireEvent.input(filter, { target: { value: 'BE' } });
  await fireEvent.keyDown(filter, { key: 'Enter' });
  await waitFor(() => expect(names()).toEqual(['BETA']));
  await fireEvent.click(screen.getByRole('radio', { name: 'Current table' }));
  await fireEvent.input(screen.getByRole('searchbox', { name: 'Search the table' }), { target: { value: 'x' } });
  await openPath('C:\\db\\u.duckdb');
  await waitFor(() => expect(names()).toEqual(['ALPHA', 'BETA']));
  expect(screen.getByRole('searchbox', { name: 'Filter 2 tables' }).value).toBe('');
  expect(screen.getByRole('searchbox', { name: 'Search the table' }).value).toBe('');
  expect(screen.getByRole('radio', { name: 'All tables' }).getAttribute('aria-checked')).toBe('true');
});

// dono: o filtro de tabelas e a pesquisa esperam a digitacao parar 300 ms (igual nas 4); Enter vale na hora; a lista usa
// o texto que ja valeu
test('table filter and Data search wait 300 ms after typing; Enter runs at once', async () => {
  await openApp();
  const filter = screen.getByRole('searchbox', { name: 'Filter 2 tables' });
  let at = performance.now();
  await fireEvent.input(filter, { target: { value: 'be' } });
  expect(names()).toEqual(['ALPHA', 'BETA']);
  await waitFor(() => expect(names()).toEqual(['BETA']), { timeout: 1000 });
  expect(performance.now() - at).toBeGreaterThanOrEqual(290);
  await fireEvent.input(filter, { target: { value: '' } });
  at = performance.now();
  await fireEvent.keyDown(filter, { key: 'Enter' });
  await waitFor(() => expect(names()).toEqual(['ALPHA', 'BETA']), { timeout: 1000 });
  expect(performance.now() - at).toBeLessThan(250);
  await fireEvent.click(screen.getByRole('radio', { name: 'Current table' }));
  const search = screen.getByRole('searchbox', { name: 'Search the table' });
  at = performance.now();
  await fireEvent.input(search, { target: { value: 'a' } });
  expect(last('get_table_data').search).toBe('');
  await waitFor(() => expect(last('get_table_data').search).toBe('a'), { timeout: 1000 });
  expect(performance.now() - at).toBeGreaterThanOrEqual(290);
  at = performance.now();
  await fireEvent.input(search, { target: { value: 'b' } });
  await fireEvent.keyDown(search, { key: 'Enter' });
  await waitFor(() => expect(last('get_table_data').search).toBe('b'), { timeout: 1000 });
  expect(performance.now() - at).toBeLessThan(250);
});

// ---------- dialogo Colunas e menus da grade ----------

// decisao 3: nenhum caminho deixa a tabela sem coluna visivel; Mostrar/Ocultar todas agem so nas listadas (busca do
// dialogo, que fica acima da lista); os 3 botoes com a mesma largura
test('the Columns dialog never hides the last visible column and acts on the listed columns', async () => {
  await openApp();
  await fireEvent.click(screen.getByRole('button', { name: 'Columns' }));
  const box = dialog('columns');
  expect(box.open).toBe(true);
  expect(box.querySelector('h2').textContent).toBe('Columns of ALPHA');
  const searchBox = within(box).getByRole('searchbox', { name: 'Filter columns' });
  const list = within(box).getByRole('group', { name: 'Visible columns' });
  expect(searchBox.compareDocumentPosition(list) & Node.DOCUMENT_POSITION_FOLLOWING).toBeTruthy();
  expect(labels(box.querySelector('.actions')).length).toBe(3); // os 3 da linha de baixo (o X fica no canto)
  const actions = [...box.querySelectorAll('.actions > button')];
  expect(actions.map((b) => b.style.width)).toEqual(Array(3).fill(widest(['columns.showAll', 'columns.hideAll', 'common.close'])));
  const boxes = () => within(list).queryAllByRole('checkbox').map((c) => [c.closest('label').querySelector('span').textContent, c.checked, c.disabled]);
  await fireEvent.click(within(box).getByRole('button', { name: 'Hide all' }));
  expect(boxes()).toEqual([['ID', true, true], ['NAME', false, false]]);
  expect(heads()).toEqual(['ID']);
  await fireEvent.input(searchBox, { target: { value: 'na' } });
  expect(boxes()).toEqual([['NAME', false, false]]);
  await fireEvent.click(within(box).getByRole('button', { name: 'Show all' }));
  expect(heads()).toEqual(['ID', 'NAME']);
  await fireEvent.input(searchBox, { target: { value: 'id' } });
  await fireEvent.click(within(box).getByRole('button', { name: 'Hide all' }));
  expect(heads()).toEqual(['NAME']);
  await fireEvent.input(searchBox, { target: { value: '' } });
  expect(boxes()).toEqual([['ID', false, false], ['NAME', true, true]]); // a ultima visivel: caixa desabilitada
  await fireEvent.click(within(list).getAllByRole('checkbox')[0]);
  expect(boxes()).toEqual([['ID', true, false], ['NAME', true, false]]);
  expect(box.querySelector('.col-top span').textContent).toBe('2 of 2 visible');
  await fireEvent.click(within(list).getAllByRole('checkbox')[1]);
  expect(boxes()).toEqual([['ID', true, true], ['NAME', false, false]]);
  expect(heads()).toEqual(['ID']);
  expect(box.querySelector('.col-top span').textContent).toBe('1 of 2 visible');
});

// item 11: menu do cabecalho: Ajustar coluna / todas; na aba Dados as colunas (sem ocultar a ultima); a borda arrasta
// item 6 (teclado): setas na grade, nas abas, na barra de menus e num menu, como nas outras 3
test('moves by the arrows in the grid, the tabs, the menu bar and a menu', async () => {
  await openApp();
  const key = (k, el = document.activeElement) => fireEvent.keyDown(el, { key: k });
  const chosen = () => dataGrid().querySelector('td.selected')?.textContent;
  await key('ArrowDown', dataGrid()); // sem celula escolhida: entra na primeira
  expect(chosen()).toBe('1');
  for (const k of ['ArrowRight', 'ArrowDown', 'ArrowDown', 'ArrowRight']) await key(k, dataGrid()); // nas bordas fica
  expect(chosen()).toBe('b');
  await key('ArrowRight', screen.getByRole('tab', { name: 'Data' }));
  expect([document.activeElement.textContent, screen.getByRole('tab', { name: 'Schema' }).getAttribute('aria-selected')]).toEqual(['Schema', 'true']);
  await key('ArrowDown', within(screen.getByRole('menubar')).getByRole('menuitem', { name: 'File' })); // abre Arquivo e entra nele
  expect(document.activeElement.textContent).toMatch(/^Open\.\.\./);
  await key('ArrowUp'); // do primeiro ao ultimo
  expect(document.activeElement.textContent).toMatch(/^Exit/);
  await key('ArrowRight'); // o menu seguinte da barra, aberto, no primeiro item ligado
  expect([screen.queryByRole('menu', { name: 'File' }), document.activeElement.closest('[role="menu"]').getAttribute('aria-label')]).toEqual([null, 'Edit']);
});

test('header menu: size columns in every grid; in Data it lists the columns to show or hide, never the last', async () => {
  await openApp();
  const th = (name) => [...dataGrid().querySelectorAll('th[data-c]')].find((h) => h.textContent.trim().startsWith(name));
  await fireEvent.contextMenu(th('NAME'));
  let menu = screen.getByRole('menu', { name: 'Column NAME' });
  expect(labels(menu)).toEqual(['Size column to fit', 'Size all columns to fit', 'Hide this column', 'Columns', 'Show all columns', 'ID', 'NAME']);
  const check = (name) => within(menu).getByRole('menuitemcheckbox', { name: new RegExp(`${name}$`) });
  expect([check('ID'), check('NAME')].map((c) => c.getAttribute('aria-checked'))).toEqual(['true', 'true']);
  expect(within(menu).getByRole('menuitem', { name: 'Show all columns' }).disabled).toBe(true);
  await fireEvent.click(check('NAME'));
  expect(menu.isConnected).toBe(false); // marcar fecha o menu, como no Python e no Go (item 6; ficava aberto)
  await fireEvent.contextMenu(th('ID'));
  menu = screen.getByRole('menu', { name: 'Column ID' });
  expect(check('NAME').getAttribute('aria-checked')).toBe('false');
  expect(check('ID').disabled).toBe(true);
  expect(within(menu).getByRole('menuitem', { name: 'Hide this column' }).disabled).toBe(true);
  expect(document.querySelector('footer').textContent).toMatch(/1 hidden column/);
  await fireEvent.click(within(menu).getByRole('menuitem', { name: 'Show all columns' }));
  expect(heads()).toEqual(['ID', 'NAME']);
  // arrastar a borda: largura fixa no cabecalho e nas celulas da coluna; Ajustar coluna volta a caber tudo
  const grip = th('NAME').querySelector('.grip');
  await fireEvent.pointerDown(grip, { clientX: 100, pointerId: 1 });
  await fireEvent.pointerMove(grip, { clientX: 160, pointerId: 1 });
  const width = th('NAME').style.width;
  expect(width).toMatch(/^\d+px$/);
  expect(cell(dataGrid(), 'b').style.width).toBe(width);
  await fireEvent.contextMenu(th('NAME'));
  await fireEvent.click(screen.getByRole('menuitem', { name: 'Size column to fit' }));
  expect([th('NAME').style.width === width, th('NAME').style.width]).toEqual([false, `${th('NAME').getBoundingClientRect().width}px`]);
  await fireEvent.contextMenu(th('NAME'));
  await fireEvent.click(screen.getByRole('menuitem', { name: 'Columns' })); // a acao era lida antes de existir (revisao)
  expect(dialog('columns').open).toBe(true);
  dialog('columns').close();
  // aba Schema (dono 14/12, o menu inteiro em toda grade): ajustar, ocultar, Colunas, mostrar e a lista; a barra de baixo
  // conta as ocultas da grade na tela
  await fireEvent.click(screen.getByRole('tab', { name: 'Schema' }));
  const schema = screen.getByRole('region', { name: 'Schema of ALPHA' });
  await fireEvent.contextMenu(schema.querySelector('th[data-c]'));
  expect(labels(screen.getByRole('menu', { name: 'Column Column' }))).toEqual(['Size column to fit', 'Size all columns to fit', 'Hide this column', 'Columns', 'Show all columns', 'Column', 'Type', 'Nullable']);
  await fireEvent.click(screen.getByRole('menuitem', { name: 'Hide this column' }));
  expect([[...schema.querySelectorAll('th[data-c]')].map((h) => h.textContent.trim()), document.querySelector('footer').textContent]).toEqual([['Type', 'Nullable'], expect.stringMatching(/1 hidden column/)]);
  await fireEvent.click(screen.getByRole('option', { name: /^BETA/ })), await fireEvent.click(screen.getByRole('option', { name: /^ALPHA/ })); // revisao 15/12
  await waitFor(() => expect(screen.getByRole('region', { name: 'Schema of ALPHA' }).querySelectorAll('th[data-c]')).toHaveLength(3)); // ida e volta: todas
  // 15/12: Colunas... do menu do Schema mostra e muda as colunas do Schema; o F5 as mantem, como as da aba Dados
  const schemaHeads = () => [...screen.getByRole('region', { name: 'Schema of ALPHA' }).querySelectorAll('th[data-c]')].map((h) => h.textContent.trim());
  await fireEvent.contextMenu(screen.getByRole('region', { name: 'Schema of ALPHA' }).querySelector('th[data-c]')), await fireEvent.click(screen.getByRole('menuitem', { name: 'Columns' }));
  const cols = within(dialog('columns')).getByRole('group', { name: 'Visible columns' });
  expect(within(cols).getAllByRole('checkbox').map((c) => c.closest('label').querySelector('span').textContent)).toEqual(['Column', 'Type', 'Nullable']);
  await fireEvent.click(within(cols).getAllByRole('checkbox')[1]), dialog('columns').close(), await key('F5');
  await waitFor(() => expect(count('load_database')).toBe(2)), await settle();
  expect(schemaHeads()).toEqual(['Column', 'Nullable']);
  await pick('Settings', 'Language', 'Português (Brasil)'), await pick('Configurações', 'Idioma', 'English'); // outro idioma
  expect(schemaHeads()).toEqual(['Column', 'Type', 'Nullable']); // comeca o Schema de novo, tambem de volta ao 1o (revisao)
  await fireEvent.click(screen.getByRole('tab', { name: 'Data' })); // outra tabela chegando: a grade fica com as ocultas
  await fireEvent.contextMenu(th('NAME')), await fireEvent.click(screen.getByRole('menuitem', { name: 'Hide this column' }));
  backend.get_table_data = hold('get_table_data');
  await fireEvent.click(screen.getByRole('option', { name: /^BETA/ })), expect(dataGrid('BETA').querySelectorAll('th[data-c]')).toHaveLength(1);
});

// padrao item 14 (= Go): menu da celula com cada acao uma vez: filtros por valor so na aba Dados, depois copiar (foco em
// Copiar valor), depois os itens de quem usa a grade (Dados: marcar, exportar marcadas, desmarcar todas)
test('the cell menu lists each action once: value filters only in Data, then copy, then the tab items', async () => {
  await openApp();
  dataGrid().focus(), await fireEvent.contextMenu(cell(dataGrid(), 'b')), await key('F5'), await key('w', { ctrlKey: true }), await key('Escape'); // F51: nada age atras do menu; o Esc devolve o foco (as 4)
  expect([count('load_database'), count('close_database'), screen.queryByRole('menu', { name: 'Cell' }), document.activeElement]).toEqual([1, 0, null, dataGrid()]);
  await fireEvent.contextMenu(cell(dataGrid(), 'b'));
  const menu = screen.getByRole('menu', { name: 'Cell' });
  expect(labels(menu)).toEqual(['Filter by this value', 'Clear filters', 'Copy value', 'Copy row', 'Copy row with header', 'Mark or unmark row', 'Export marked rows', 'Unmark all rows']);
  expect(document.activeElement.textContent).toMatch(/^Copy value/);
  const item = (name) => within(menu).getByRole('menuitem', { name: new RegExp(`^${name}`) });
  expect([item('Clear filters'), item('Export marked rows'), item('Unmark all rows')].map((b) => b.disabled)).toEqual([true, true, true]);
  await fireEvent.click(item('Copy row with header'));
  await waitFor(() => expect(clipboard).toEqual(['ID\tNAME\r\n2\tb']));
  await fireEvent.contextMenu(cell(dataGrid(), 'b'));
  await fireEvent.click(screen.getByRole('menuitem', { name: 'Mark or unmark row' }));
  await fireEvent.contextMenu(cell(dataGrid(), 'a'));
  const sub = screen.getByRole('menuitem', { name: /^Export marked rows/ });
  expect(sub.disabled).toBe(false);
  await fireEvent.click(sub);
  expect(labels(screen.getByRole('menu', { name: 'Export marked rows' }))).toEqual(['CSV...', 'Excel (.xlsx)...', 'SQLite (.sqlite)...', 'DuckDB (.duckdb)...']);
  await fireEvent.click(screen.getByRole('menuitem', { name: 'Excel (.xlsx)...' }));
  await waitFor(() => expect(last('export')?.request).toMatchObject({ scope: 'marked', ids: [2], format: 'xlsx' }));
  await fireEvent.click(screen.getByRole('tab', { name: 'Schema' }));
  const schema = screen.getByRole('region', { name: 'Schema of ALPHA' });
  await fireEvent.contextMenu(cell(schema, 'NAME'));
  expect(labels(screen.getByRole('menu', { name: 'Cell' }))).toEqual(['Copy value', 'Copy row', 'Copy row with header']);
});

// item 32: menu da celula da Pesquisa Avancada: os 3 copiar, as linhas achadas da tabela e o relatorio nos 4 formatos
test('the Advanced Search cell menu copies the rows found and exports the report in 4 formats', async () => {
  backend.search_terms = () => [{ ord: 0, table: 'ALPHA', count: 1 }];
  await openApp();
  await fireEvent.click(screen.getByRole('tab', { name: 'Advanced Search' }));
  await fireEvent.input(screen.getByRole('textbox', { name: 'Advanced Search' }), { target: { value: 'a' } });
  await fireEvent.click(screen.getByRole('button', { name: 'Search' }));
  const grid = await screen.findByRole('region', { name: 'Rows of ALPHA' });
  // 15/12: o menu do cabecalho tambem aqui; a oculta so sai da grade (copiar os achados leva todas)
  const termHeads = () => [...grid.querySelectorAll('th[data-c]')].map((h) => h.textContent.trim());
  const [first, ...rest] = termHeads();
  await fireEvent.contextMenu(grid.querySelector('th[data-c]')), await fireEvent.click(screen.getByRole('menuitem', { name: 'Hide this column' }));
  expect([first, termHeads()]).toEqual(['ID', rest]);
  await fireEvent.contextMenu(cell(grid, 'a'));
  expect(labels(screen.getByRole('menu', { name: 'Cell' }))).toEqual(['Copy value', 'Copy row', 'Copy row with header', 'Copy the rows found in this table', 'Mark or unmark row', 'Unmark all rows', 'Advanced Search report']);
  await fireEvent.click(screen.getByRole('menuitem', { name: /^Advanced Search report/ }));
  expect(labels(screen.getByRole('menu', { name: 'Advanced Search report' }))).toEqual(['Excel (.xlsx)...', 'CSV...', 'SQLite (.sqlite)...', 'DuckDB (.duckdb)...']);
  await key('Escape');
  await fireEvent.contextMenu(cell(grid, 'a'));
  await fireEvent.click(screen.getByRole('menuitem', { name: 'Copy the rows found in this table' }));
  await waitFor(() => expect(last('terms_rows')).toEqual({ table: 'ALPHA', limit: 0 }));
  await waitFor(() => expect(clipboard).toEqual(['ID\tNAME\r\n1\ta']));
  expect(statusText()).toBe('Copied 1 row');
});

// ---------- linhas marcadas ----------

// item 31: 1a coluna da grade de Dados = caixa de marcar sem titulo (dica no cabecalho); as marcadas no topo; ", N marcadas"
// e, so com marcas, "So as marcadas" (= Exibir > So as linhas marcadas), que desliga quando a tabela fica sem marcas
test('Data grid: mark column, marked rows on top, the count and the only-marked box', async () => {
  await openApp();
  const grid = dataGrid();
  const [number, mark] = grid.querySelectorAll('th'); // 1.5.2: o numero da linha vem antes da caixa de marcar
  expect([number.classList.contains('n'), number.textContent]).toEqual([true, '']);
  expect([mark.classList.contains('mark'), mark.textContent, mark.title]).toEqual([true, '', 'Mark rows']);
  const rowsShown = () => [...dataGrid().querySelectorAll('tbody tr')].map((tr) => tr.querySelector('td[data-c="1"]')?.textContent);
  const boxes = () => within(dataGrid()).getAllByRole('checkbox', { name: 'Mark rows' });
  await pick('Edit');
  expect(menuItem('Mark or unmark row').disabled).toBe(true);
  await closeMenus();
  await fireEvent.click(boxes()[1]);
  expect(rowsShown()).toEqual(['b', 'a']);
  expect(boxes().map((box) => box.checked)).toEqual([true, false]); // a caixa clicada ficou no lugar e mostra outra linha
  expect(tableInfo()).toBe('ALPHA: rows 1 to 2 of 2, 1 marked');
  const only = screen.getByRole('checkbox', { name: 'Only marked' });
  await fireEvent.click(only);
  expect(rowsShown()).toEqual(['b']);
  await pick('View');
  expect(menuItem('Only marked rows').getAttribute('aria-checked')).toBe('true');
  await closeMenus();
  await fireEvent.click(boxes()[0]); // desmarca a unica: "So as marcadas" desliga e some
  expect(rowsShown()).toEqual(['a', 'b']);
  expect(screen.queryByRole('checkbox', { name: 'Only marked' })).toBeNull();
  // Espaco na celula escolhida marca a linha; Editar > Marcar vale com a celula na aba Dados
  await fireEvent.click(cell(dataGrid(), 'a'));
  await fireEvent.keyDown(dataGrid(), { key: ' ' });
  expect(rowsShown()).toEqual(['a', 'b']);
  expect(tableInfo()).toMatch(/, 1 marked$/);
  await fireEvent.keyDown(boxes()[1], { key: ' ' }); // na caixa de marcar o Espaco e dela: a grade nao marca de novo
  expect(tableInfo()).toMatch(/, 1 marked$/);
  await pick('Edit', 'Mark or unmark row');
  expect(tableInfo()).not.toMatch(/marked/);
  // as marcas sao por tabela e vao na consulta; outra tabela desliga "So as marcadas"; reabrir limpa
  await fireEvent.click(boxes()[1]);
  await fireEvent.click(screen.getByRole('checkbox', { name: 'Only marked' }));
  await fireEvent.click(screen.getByRole('option', { name: /^BETA/ }));
  await waitFor(() => expect(last('get_table_data')).toMatchObject({ tableName: 'BETA', marked: [] }));
  expect(screen.queryByRole('checkbox', { name: 'Only marked' })).toBeNull();
  await fireEvent.click(screen.getByRole('option', { name: /^ALPHA/ }));
  await waitFor(() => expect(last('get_table_data')).toMatchObject({ tableName: 'ALPHA', marked: [2] }));
  await waitFor(() => expect(tableInfo()).toMatch(/, 1 marked$/));
  expect(rowsShown()).toEqual(['b', 'a']);
  await key('F5');
  await waitFor(() => expect(count('load_database')).toBe(2));
  await waitFor(() => expect(tableInfo()).toBe('ALPHA: rows 1 to 2 of 2'));
});

// sem rowid (view) a identidade e texto e a marcada entraria no fim: a tabela e relida e elas voltam na ordem dela
test('marking a row without a numeric id reloads the table so the marked rows come in table order', async () => {
  backend.get_table_data = (args) => page(TWO(), ['k1', 'k2'], args);
  await openApp();
  const before = count('get_table_data');
  await fireEvent.click(within(dataGrid()).getAllByRole('checkbox', { name: 'Mark rows' })[1]);
  await waitFor(() => expect(count('get_table_data')).toBe(before + 1));
  expect(last('get_table_data').marked).toEqual(['k2']);
});

// 1.5.11: com outra tabela ainda chegando, a grade e a da tela: a marca feita nela e da tabela dela (ia para a outra, na linha
// de mesmo numero)
test('a row marked while another table loads is marked in the table on screen', async () => {
  backend.get_table_data = (args) => (args.tableName === 'BETA' && !held.beta ? hold('beta')() : page(TWO(), [1, 2], args));
  await openApp();
  await fireEvent.click(screen.getByRole('option', { name: /^BETA/ }));
  await waitFor(() => expect(held.beta).toHaveLength(1));
  await fireEvent.click(within(dataGrid('BETA')).getAllByRole('checkbox', { name: 'Mark rows' })[1]);
  held.beta[0].resolve(page(TWO(), [1, 2]));
  await waitFor(() => expect(tableInfo()).toBe('BETA: rows 1 to 2 of 2'));
  await fireEvent.click(screen.getByRole('option', { name: /^ALPHA/ }));
  await waitFor(() => expect(tableInfo()).toBe('ALPHA: rows 1 to 2 of 2, 1 marked'));
  expect(last('get_table_data')).toMatchObject({ tableName: 'ALPHA', marked: [2] });
});

// ---------- paginas, linha de baixo e ordem ----------

// BRIEF secao 13 h: paginas do tamanho de Linhas; ◀ ▶ desabilitadas na ponta; outra pesquisa, filtro, escopo, Linhas,
// tabela ou arquivo voltam a pagina 1; resposta de uma pagina anterior nao entra
// dono 07/12: a largura da aba Dados nao muda com pagina ou ordem. Sessao (D3, nao fala dele): medida quando a tabela
// abre; outra aba e F5 ficam com ela;
// outra tabela e Ajustar coluna medem de novo. A espera de tabela ou pagina so aparece depois de 1 s
test('Data widths fixed when the table opens; the table wait only after 1 s', async () => {
  const [ids, all] = [Array.from({ length: 250 }, (_, i) => i + 1), []];
  for (const id of ids) all.push({ ID: id, NAME: `n${id}` });
  [backend.get_row_count, backend.get_table_data] = [() => 250, (args) => page(all, ids, args)];
  let width = 80; // o que o navegador desenha para as linhas da tela
  vi.spyOn(HTMLElement.prototype, 'getBoundingClientRect').mockImplementation(function () { const w = parseFloat(this.style.width) || width; return { width: w, height: 0, top: 0, left: 0, right: w, bottom: 0 }; }); // a width in the style is what the browser lays out
  const head = () => document.querySelector('.grid th[data-c="1"]');
  const shows = async (line, w = '80px') => (await waitFor(() => expect(tableInfo()).toBe(`ALPHA: ${line} of 250`)), await settle(), expect(head().style.width).toBe(w));
  const act = async (w, action, line, wide) => ((width = w), await action(), await shows(line, wide));
  const next = () => fireEvent.click(screen.getByRole('button', { name: 'Next' }));
  await openApp(/rows 1 to 100 of 250/);
  await act(60, next, 'rows 101 to 200'); // valores mais curtos ou mais longos: a largura fica
  await act(120, next, 'rows 201 to 250');
  await act(120, () => fireEvent.click(within(head()).getByRole('button')), 'rows 1 to 100'); // ordena: a seta tem lugar
  expect([...document.querySelectorAll('.grid th .arrow-place')].map((s) => s.classList.contains('off'))).toEqual([true, false]);
  await act(120, async () => { for (const tab of ['Schema', 'Data']) await fireEvent.click(screen.getByRole('tab', { name: tab })); }, 'rows 1 to 100');
  await act(120, async () => (await fireEvent.contextMenu(head()), fireEvent.click(screen.getByRole('menuitem', { name: 'Size column to fit' }))), 'rows 1 to 100', '120px');
  await act(70, () => key('F5'), 'rows 1 to 100', '120px'); // o mesmo arquivo de novo (D3)
  backend.get_table_data = (args) => (args.offset === 100 || args.tableName === 'BETA' ? hold('get_table_data')() : page(all, ids, args));
  vi.useFakeTimers(); // a espera: nada antes de 1 s; depois o texto e a barra, ate a pagina chegar
  await next();
  await vi.advanceTimersByTimeAsync(900);
  expect(screen.queryByRole('progressbar')).toBeNull();
  await vi.advanceTimersByTimeAsync(200);
  expect([tableInfo(), screen.getByRole('progressbar', { name: 'Loading ALPHA' }).tagName]).toEqual(['Loading ALPHA', 'PROGRESS']);
  vi.useRealTimers();
  held.get_table_data[0].resolve(page(all, ids, { offset: 100 }));
  await shows('rows 101 to 200', '120px');
  expect(screen.queryByRole('progressbar')).toBeNull(), (width = 50);
  await fireEvent.click(screen.getByRole('option', { name: /^BETA/ }));
  expect(tableInfo()).toMatch(/^ALPHA: rows 101 to 200/), held.get_table_data[1].resolve(page(all, ids)); // 09/12: ate BETA chegar, a linha e a de ALPHA (Go, Python)
  await waitFor(() => expect(head().style.width).toBe('50px'));
});

test('Data pages: range line, previous and next, back to page 1 on every change', async () => {
  const ids = Array.from({ length: 250 }, (_, i) => i + 1);
  const all = ids.map((id) => ({ ID: id, NAME: `n${id}` }));
  backend.get_row_count = ({ search, filters }) => (search || filters.length ? 150 : 250);
  backend.get_table_data = (args) => page(all, ids, args);
  await openApp(/rows 1 to 100 of 250/);
  const prev = () => screen.getByRole('button', { name: 'Previous' });
  const next = () => screen.getByRole('button', { name: 'Next' });
  expect([prev().disabled, next().disabled]).toEqual([true, false]);
  // 1.5.2 (dono 05/12): coluna do numero da linha, como o Python, que continua na pagina seguinte (101, 102...)
  const numbers = () => [...document.querySelectorAll('.grid td.n')].map((e) => e.textContent);
  expect([numbers()[0], numbers()[99], document.querySelector('.grid th.n').textContent]).toEqual(['1', '100', '']);
  let release; // item 8: ate a pagina chegar, a linha e os numeros sao os da pagina na tela (diziam 101 a 200 antes)
  backend.get_table_data = (args) => new Promise((done) => (release = () => done(page(all, ids, args))));
  await fireEvent.click(next());
  await settle();
  expect([tableInfo(), numbers()[0]]).toEqual(['ALPHA: rows 1 to 100 of 250', '1']);
  backend.get_table_data = (args) => page(all, ids, args);
  release();
  await waitFor(() => expect(tableInfo()).toBe('ALPHA: rows 101 to 200 of 250'));
  expect([numbers()[0], numbers()[1], numbers()[99]]).toEqual(['101', '102', '200']);
  expect(last('get_table_data')).toMatchObject({ limit: 100, offset: 100 });
  await fireEvent.click(next());
  await waitFor(() => expect(tableInfo()).toBe('ALPHA: rows 201 to 250 of 250'));
  expect([prev().disabled, next().disabled]).toEqual([false, true]);
  await fireEvent.click(prev());
  await waitFor(() => expect(tableInfo()).toBe('ALPHA: rows 101 to 200 of 250'));
  // trocar o escopo sem termo nao muda a tabela: a pagina fica
  const loads = count('get_table_data');
  await fireEvent.click(screen.getByRole('radio', { name: 'Current table' }));
  await settle();
  expect(count('get_table_data')).toBe(loads);
  expect(tableInfo()).toBe('ALPHA: rows 101 to 200 of 250');
  expect(cell(dataGrid(), 'n101')).toBeTruthy();
  const backToFirst = async (change) => {
    await fireEvent.click(next());
    await waitFor(() => expect(last('get_table_data').offset).toBeGreaterThan(0));
    await change();
    await waitFor(() => expect(last('get_table_data').offset).toBe(0));
  };
  const search = screen.getByRole('searchbox', { name: 'Search the table' });
  await backToFirst(async () => {
    await fireEvent.input(search, { target: { value: 'n' } });
    await fireEvent.keyDown(search, { key: 'Enter' });
  });
  await waitFor(() => expect(tableInfo()).toBe('ALPHA: rows 1 to 100 of 150 found'));
  await backToFirst(async () => {
    await fireEvent.click(screen.getByRole('radio', { name: 'All tables' }));
    await fireEvent.click(screen.getByRole('radio', { name: 'Current table' }));
  });
  await backToFirst(async () => {
    await fireEvent.input(search, { target: { value: '' } });
    await fireEvent.keyDown(search, { key: 'Enter' });
  });
  await backToFirst(async () => {
    await fireEvent.contextMenu(cell(dataGrid(), 'n101'));
    await fireEvent.click(screen.getByRole('menuitem', { name: 'Filter by this value' }));
  });
  await backToFirst(() => fireEvent.click(screen.getByRole('button', { name: 'Clear filters' })));
  await backToFirst(() => fireEvent.change(screen.getByRole('combobox', { name: 'Rows' }), { target: { value: '500' } }));
  expect(last('get_table_data').limit).toBe(500);
  await fireEvent.change(screen.getByRole('combobox', { name: 'Rows' }), { target: { value: '100' } });
  await backToFirst(() => fireEvent.click(screen.getByRole('option', { name: /^BETA/ })));
  await backToFirst(() => key('F5'));
  // a pagina 2 ainda a caminho quando Linhas muda: a resposta dela nao entra
  await waitFor(() => expect(next().disabled).toBe(false));
  const late = hold('get_table_data');
  backend.get_table_data = (args) => (args.offset === 100 ? late() : page(all, ids, args));
  await fireEvent.click(next());
  await waitFor(() => expect(held.get_table_data).toHaveLength(1));
  await fireEvent.change(screen.getByRole('combobox', { name: 'Rows' }), { target: { value: '500' } });
  await waitFor(() => expect(tableInfo()).toBe('BETA: rows 1 to 250 of 250')); // o F5 acima manteve a BETA (1.5.1)
  held.get_table_data[0].resolve(page(all.map((r) => ({ ...r, NAME: 'stale' })), ids, { offset: 100 }));
  await settle();
  expect(cell(dataGrid('BETA'), 'stale')).toBeUndefined();
});

// dono 15/12 (1.5.4): Linhas 50 e Ajustar a janela (as linhas que cabem inteiras na area da grade, seguindo a altura
// dela, a partir da pagina que tem a 1a linha da tela); o padrao vem de Preferencias > Geral (gravado; 100 sem nada)
test('Fit to window loads the rows that fit and follows the grid height; the default rows come from Preferences', async () => {
  const ids = Array.from({ length: 250 }, (_, i) => i + 1);
  const all = ids.map((id) => ({ ID: id, NAME: `n${id}` }));
  [backend.get_row_count, backend.get_table_data] = [() => 250, (args) => page(all, ids, args)];
  let height = 20 + 20 * 7; // o jsdom daqui mede 20 px o titulo e cada linha (getBoundingClientRect acima)
  vi.spyOn(HTMLElement.prototype, 'clientHeight', 'get').mockImplementation(function () { return this.dataset?.rowsArea === 'data' ? height : 0; });
  window.__MDB2SQL_SETTINGS__ = { 'mdb2sql.lang': 'en', 'mdb2sql.rows': '50' };
  await openApp(/rows 1 to 50 of 250/);
  await pick('View', 'Rows', 'Fit to window');
  await waitFor(() => expect(tableInfo()).toBe('ALPHA: rows 1 to 7 of 250'));
  for (const line of ['rows 8 to 14', 'rows 15 to 21']) {
    await fireEvent.click(screen.getByRole('button', { name: 'Next' }));
    await waitFor(() => expect(tableInfo()).toBe(`ALPHA: ${line} of 250`));
  }
  height = 20 + 20 * 12;
  window.dispatchEvent(new Event('resize'));
  await waitFor(() => expect(tableInfo()).toBe('ALPHA: rows 13 to 24 of 250')); // a pagina com a linha 15
  await pick('Settings', 'Preferences...');
  await fireEvent.change(within(dialog('prefs')).getByRole('combobox', { name: 'Default rows' }), { target: { value: '500' } }); // a lista da aba Dados (16/12)
  await fireEvent.click(within(dialog('prefs')).getByRole('button', { name: 'OK' }));
  await waitFor(() => expect(tableInfo()).toBe('ALPHA: rows 1 to 250 of 250'));
  expect(calls).toContainEqual(['save_setting', { key: 'mdb2sql.rows', value: '500' }]);
});

// revisao das correcoes (16/12): um resize durante a carga de outra tabela mede essa tabela quando ela chega
// (o Ajustar pula a tabela da tela enquanto outra carrega), como o Go
test('Fit to window measures a table that arrives after a resize during its load', async () => {
  const ids = Array.from({ length: 250 }, (_, i) => i + 1);
  const all = ids.map((id) => ({ ID: id, NAME: `n${id}` }));
  [backend.get_row_count, backend.get_table_data] = [() => 250, (args) => (args.tableName === 'BETA' && !held.beta ? hold('beta')() : page(all, ids, args))];
  let height = 20 + 20 * 7;
  vi.spyOn(HTMLElement.prototype, 'clientHeight', 'get').mockImplementation(function () { return this.dataset?.rowsArea === 'data' ? height : 0; });
  await openApp(/rows 1 to 100 of 250/);
  await pick('View', 'Rows', 'Fit to window');
  await waitFor(() => expect(tableInfo()).toBe('ALPHA: rows 1 to 7 of 250'));
  await fireEvent.click(screen.getByRole('option', { name: /^BETA/ }));
  await waitFor(() => expect(held.beta).toHaveLength(1));
  height = 20 + 20 * 12;
  window.dispatchEvent(new Event('resize'));
  await new Promise((r) => setTimeout(r, FIT_DELAY_MS + 100)); // o Ajustar ja mediu (e pulou a tabela da tela) antes de BETA chegar
  held.beta[0].resolve(page(all, ids, { limit: 7 })), await settle();
  await waitFor(() => expect(last('get_table_data')).toMatchObject({ tableName: 'BETA', limit: 12 }));
});

// PR 35 (item A de 16/12 22h3x): ▶ logo depois de um resize em Ajustar a janela, antes da recarga de FIT_DELAY_MS,
// andava as linhas medidas agora (12) e pulava as linhas 8 a 12: ▶ comeca na linha depois da tela; ◀ termina na linha
// antes da tela (a grade menor: a pagina que vem e menor), nenhuma linha pulada
test('Fit to window: Previous and Next right after a resize skip no row', async () => {
  const ids = Array.from({ length: 250 }, (_, i) => i + 1);
  const all = ids.map((id) => ({ ID: id, NAME: `n${id}` }));
  [backend.get_row_count, backend.get_table_data] = [() => 250, (args) => page(all, ids, args)];
  let height = 20 + 20 * 7;
  vi.spyOn(HTMLElement.prototype, 'clientHeight', 'get').mockImplementation(function () { return this.dataset?.rowsArea === 'data' ? height : 0; });
  await openApp(/rows 1 to 100 of 250/);
  await pick('View', 'Rows', 'Fit to window');
  await waitFor(() => expect(tableInfo()).toBe('ALPHA: rows 1 to 7 of 250'));
  for (const [rows, button, line] of [[12, 'Next', 'rows 8 to 19'], [5, 'Previous', 'rows 3 to 7']]) {
    height = 20 + 20 * rows;
    window.dispatchEvent(new Event('resize'));
    await fireEvent.click(screen.getByRole('button', { name: button }));
    await new Promise((r) => setTimeout(r, FIT_DELAY_MS + 100)); // a recarga do Ajustar ja passou: a pagina fica
    expect(tableInfo()).toBe(`ALPHA: ${line} of 250`);
  }
});

// dono 15/12 (1.5.4): em Ajustar a janela o SQL mede a grade dele no Executar (antes do 1o, a moldura vazia, sem a barra
// de baixo) e a grade da Pesquisa Avancada segue a altura da area dela
test('Fit to window: the SQL result measures its grid at Run and the Advanced Search grid follows its height', async () => {
  const heights = { sql: 5 + 28 + 27 * 9, terms: 5 + 28 + 27 * 4 };
  vi.spyOn(HTMLElement.prototype, 'clientHeight', 'get').mockImplementation(function () { return heights[this.dataset?.rowsArea] ?? 0; });
  backend.search_terms = () => [{ ord: 0, table: 'ALPHA', count: 1 }];
  window.__MDB2SQL_SETTINGS__ = { 'mdb2sql.lang': 'en', 'mdb2sql.rows': 'fit' };
  await openApp();
  await fireEvent.click(screen.getByRole('tab', { name: 'SQL' }));
  await fireEvent.input(screen.getByRole('textbox', { name: 'SQL' }), { target: { value: 'SELECT 1' } });
  await fireEvent.click(screen.getByRole('button', { name: 'Run' }));
  await waitFor(() => expect(last('run_sql')).toEqual({ sql: 'SELECT 1', limit: 9 }));
  await fireEvent.click(screen.getByRole('tab', { name: 'Advanced Search' }));
  await fireEvent.input(screen.getByRole('textbox', { name: 'Advanced Search' }), { target: { value: 'a' } });
  await fireEvent.click(screen.getByRole('button', { name: 'Search' }));
  await waitFor(() => expect(document.querySelector('.terms-grid .grid')).toBeTruthy());
  expect(last('terms_rows')).toEqual({ table: 'ALPHA', limit: 4 });
  heights.terms = 20 + 20 * 6;
  window.dispatchEvent(new Event('resize'));
  await waitFor(() => expect(last('terms_rows')).toEqual({ table: 'ALPHA', limit: 6 }));
});

// padrao item 24: aba Dados de cima para baixo: (a) busca | escopo | Linhas | Colunas numa linha; (b) filtros so com
// filtro; (c) a grade; (d) "{tabela}: ..." embaixo. Linhas nao fica na linha das abas, nem na aba SQL
test('Data tab layout: search line, filters only with a filter, grid, count line', async () => {
  await openApp();
  const main = document.querySelector('main');
  const bar = main.querySelector('.data-bar');
  const parts = [
    within(bar).getByRole('searchbox', { name: 'Search the table' }),
    within(bar).getByRole('radiogroup', { name: 'Search in' }),
    within(bar).getByRole('combobox', { name: 'Rows' }),
    within(bar).getByRole('button', { name: 'Columns' }),
  ];
  parts.slice(1).forEach((part, i) => expect(parts[i].compareDocumentPosition(part) & Node.DOCUMENT_POSITION_FOLLOWING).toBeTruthy());
  expect(bar.querySelector('h2')).toBeNull();
  expect(bar.textContent).not.toMatch(/showing|rows \d/);
  expect(screen.queryByRole('group', { name: 'Active filters' })).toBeNull();
  expect(within(screen.getByRole('tablist', { name: 'Table view' })).queryByRole('combobox')).toBeNull();
  await fireEvent.contextMenu(cell(dataGrid(), 'a'));
  await fireEvent.click(screen.getByRole('menuitem', { name: 'Filter by this value' }));
  const filters = await screen.findByRole('group', { name: 'Active filters' });
  expect(filters.textContent.replace(/\s+/g, ' ').trim()).toBe("Filter: NAME = 'a' × Clear filters");
  const order = [bar, filters, dataGrid(), main.querySelector('p.table-info')];
  order.slice(1).forEach((part, i) => expect(order[i].compareDocumentPosition(part) & Node.DOCUMENT_POSITION_FOLLOWING).toBeTruthy());
  await waitFor(() => expect(tableInfo()).toBe('ALPHA: rows 1 to 2 of 2 found'));
  backend.get_table_data = () => page([], []);
  backend.get_row_count = ({ filters }) => (filters.length ? 0 : 2);
  await fireEvent.click(within(filters).getByRole('button', { name: "Remove filter NAME = 'a'" }));
  await waitFor(() => expect(tableInfo()).toBe('ALPHA: showing 0 of 2 rows'));
});

// revisao 30/11: o cabecalho da aba Dados ordena a tabela inteira no banco (crescente, decrescente, a ordem da tabela),
// volta a pagina 1; outra tabela volta a ordem dela
test('the Data header sorts the whole table in the backend: ascending, descending, the table order', async () => {
  await openApp();
  const header = () => screen.getByRole('button', { name: /^NAME/ });
  const th = () => header().closest('th');
  await fireEvent.click(header());
  await waitFor(() => expect(last('get_table_data').sort).toEqual({ column: 'NAME', desc: false }));
  expect(last('get_table_data').offset).toBe(0);
  expect([th().getAttribute('aria-sort'), header().textContent]).toEqual(['ascending', 'NAME ▲']);
  await fireEvent.click(header());
  await waitFor(() => expect(last('get_table_data').sort).toEqual({ column: 'NAME', desc: true }));
  expect([th().getAttribute('aria-sort'), header().textContent]).toEqual(['descending', 'NAME ▼']);
  await fireEvent.click(header());
  await waitFor(() => expect(last('get_table_data').sort).toBeNull());
  expect(th().getAttribute('aria-sort')).toBeNull();
  await fireEvent.click(header());
  await fireEvent.click(screen.getByRole('option', { name: /^BETA/ }));
  await waitFor(() => expect(last('get_table_data')).toMatchObject({ tableName: 'BETA', sort: null }));
});

// decisao 5 e revisao 30/11: cabecalho so com o nome (o tipo esta na aba Schema); so a grade do Schema tem as celulas mais
// largas (--cell-x: as 5 px das outras + 6 = 11 px, dono 10/12)
test('grid headers show only the name; only the Schema grid gets the wider cell spacing', async () => {
  await openApp();
  expect(heads()).toEqual(['ID', 'NAME']);
  expect(dataGrid().closest('[style*="--cell-x"]')).toBeNull();
  await fireEvent.click(screen.getByRole('tab', { name: 'Schema' }));
  const schema = screen.getByRole('region', { name: 'Schema of ALPHA' });
  expect(schema.parentElement.style.getPropertyValue('--cell-x')).toBe('11px');
  // padrao item 15: Coluna, Tipo, Aceita nulo (sem "#"), a nulidade traduzida (o backend manda YES/NO)
  expect([...schema.querySelectorAll('th[data-c]')].map((th) => th.textContent.trim())).toEqual(['Column', 'Type', 'Nullable']);
  expect([...schema.querySelectorAll('tbody tr')].map((tr) => [...tr.querySelectorAll('td')].map((td) => td.textContent))).toEqual([
    ['1', 'ID', 'INTEGER', 'No'], // 1.5.2: o numero da linha na frente, em todas as grades
    ['2', 'NAME', 'VARCHAR', 'Yes'],
  ]);
  await fireEvent.click(screen.getByRole('tab', { name: 'SQL' }));
  await fireEvent.input(screen.getByRole('textbox', { name: 'SQL' }), { target: { value: 'SELECT 1' } });
  await fireEvent.click(screen.getByRole('button', { name: 'Run' }));
  const sql = await screen.findByRole('region', { name: 'SQL result' });
  expect(sql.closest('[style*="--cell-x"]')).toBeNull();
});

// ---------- aba SQL ----------

// revisao 1.4.1: aba SQL igual ao Python, sem Linhas na linha do Executar; a aba Dados continua com ele. Executar neutro
// (secondary), como nas outras 3
test('SQL tab: no Rows selector on the Run line, Run is a neutral button; the Data tab keeps Rows', async () => {
  await openApp();
  expect(screen.getByRole('combobox', { name: 'Rows' })).toBeTruthy();
  await fireEvent.click(screen.getByRole('tab', { name: 'SQL' }));
  const runButton = screen.getByRole('button', { name: 'Run' });
  expect(runButton.classList.contains('secondary')).toBe(true);
  expect(runButton.title).toBe('Ctrl+Enter');
  expect(runButton.parentElement.classList.contains('table-bar')).toBe(true); // a mesma altura dos botoes das abas
  expect(screen.queryByRole('combobox', { name: 'Rows' })).toBeNull();
});

// 1.5.0 (SPEC_142 item 1): Modelos... a esquerda do Executar, da mesma largura; o menu tem os 7 modelos com a tabela
// aberta e a 1a coluna dela; o escolhido entra na caixa (sozinho, ou no fim depois de uma linha em branco) e nao executa
test('SQL tab: Templates... puts a template in the box without erasing or running it', async () => {
  await openApp();
  await fireEvent.click(screen.getByRole('tab', { name: 'SQL' }));
  const editor = screen.getByRole('textbox', { name: 'SQL' });
  const button = screen.getByRole('button', { name: 'Templates...' });
  const runButton = screen.getByRole('button', { name: 'Run' });
  expect(button.parentElement.nextElementSibling).toBe(runButton);
  expect([button.style.width, button.className]).toEqual([runButton.style.width, 'secondary']);
  await fireEvent.click(button);
  expect(labels(screen.getByRole('menu', { name: 'Templates...' }))).toEqual(['Preview rows', 'Filter by text', 'Sort by column', 'Count by value', 'Duplicate values', 'Distinct values', 'Count empty or null']);
  await fireEvent.click(screen.getByRole('menuitem', { name: 'Preview rows' }));
  await waitFor(() => expect(editor.value).toBe('SELECT * FROM "ALPHA" LIMIT 100;'));
  await waitFor(() => expect(document.activeElement).toBe(editor));
  expect(screen.queryByRole('menu')).toBeNull();
  await fireEvent.click(button);
  await fireEvent.click(screen.getByRole('menuitem', { name: 'Count by value' }));
  await waitFor(() => expect(editor.value).toBe('SELECT * FROM "ALPHA" LIMIT 100;\n\nSELECT "ID", COUNT(*) AS total FROM "ALPHA" GROUP BY "ID" ORDER BY total DESC LIMIT 100;'));
  expect(count('run_sql')).toBe(0);
  // outra tabela ainda chegando: o modelo nao leva a coluna da tabela anterior, leva a palavra do catalogo (PR 28)
  backend.get_table_schema = hold('get_table_schema');
  await fireEvent.click(screen.getByRole('option', { name: /BETA/ }));
  await fireEvent.input(editor, { target: { value: '' } });
  await fireEvent.click(screen.getByRole('button', { name: 'Templates...' }));
  await fireEvent.click(screen.getByRole('menuitem', { name: 'Count by value' }));
  await waitFor(() => expect(editor.value).toBe('SELECT "column", COUNT(*) AS total FROM "BETA" GROUP BY "column" ORDER BY total DESC LIMIT 100;'));
});

// 1.5.11 (dono 31/12): o Log diz quanto cada SQL levou, com as linhas e colunas do lado do Executar e no idioma da tela
test('the log says how long each SQL took', async () => {
  const columns = ['a', 'b'].map((name) => ({ name, type: 'INTEGER' }));
  backend.run_sql = () => ({ columns, rows: [{ a: 1, b: 2 }, { a: 3, b: 4 }], truncated: true, ms: 1234 });
  await openApp();
  await fireEvent.click(screen.getByRole('tab', { name: 'SQL' }));
  await fireEvent.input(screen.getByRole('textbox', { name: 'SQL' }), { target: { value: 'SELECT 1' } });
  await fireEvent.click(screen.getByRole('button', { name: 'Run' }));
  await waitFor(() => expect(document.querySelector('.sql .table-bar span:last-child')?.textContent).toBe('2+ rows, 2 columns'));
  expect(await logText()).toMatch(/SQL: 2\+ rows, 2 columns in 1,234 ms$/);
  await pick('Settings', 'Language', 'Português (Brasil)');
  expect(await logText()).toMatch(/SQL: 2\+ linhas, 2 colunas em 1\.234 ms$/);
});

// erro do SQL na linha do Executar (prefixo traduzido, uma linha) e na barra de baixo; a grade do SQL anterior sai;
// comando recusado: so a frase do catalogo; SQL que roda sem erro, outro arquivo ou fechar tiram o erro dos dois lugares
test('SQL tab: the error goes on the Run line and the status bar, the old grid leaves, and a good run clears it', async () => {
  await openApp();
  await fireEvent.click(screen.getByRole('tab', { name: 'SQL' }));
  const editor = screen.getByRole('textbox', { name: 'SQL' });
  expect(editor.placeholder).toBe('SELECT * FROM ...');
  const runSql = async (text) => {
    await fireEvent.input(editor, { target: { value: text } });
    await fireEvent.click(screen.getByRole('button', { name: 'Run' }));
  };
  await runSql('SELECT 1');
  await screen.findByRole('region', { name: 'SQL result' });
  expect(statusText()).toBe('Loaded: t.duckdb (2 tables)'); // dono 14/12: a barra fica no arquivo, como Go e Zig
  expect(document.querySelector('.sql .table-bar span:last-child').textContent).toBe('1 row, 1 column'); // o resultado ao lado do Executar
  await fireEvent.click(screen.getByRole('tab', { name: 'Advanced Search' }));
  await pick('View');
  expect(menuItem('Run SQL').disabled).toBe(true); // desligado na Pesquisa Avancada, como no Python
  await closeMenus();
  // o item roda das outras abas e vai para a aba SQL (o Ctrl+Enter, dono 10/12, so na caixa do SQL)
  const ran = count('run_sql');
  await fireEvent.click(screen.getByRole('tab', { name: 'Data' }));
  await pick('View', 'Run SQL');
  await waitFor(() => expect(count('run_sql')).toBe(ran + 1));
  expect(screen.getByRole('tab', { name: 'SQL' }).getAttribute('aria-selected')).toBe('true');
  await waitFor(() => expect(document.querySelector('.sql .table-bar span:last-child')?.textContent).toBe('1 row, 1 column'));
  await fireEvent.click(screen.getByRole('tab', { name: 'SQL' }));
  backend.run_sql = () => {
    throw 'Parser Error: syntax error at or near "SELEC"\nLINE 1: SELEC 1';
  };
  await runSql('SELEC 1');
  await waitFor(() => expect(document.querySelector('.sql-error')?.textContent).toBe('SQL query error: syntax error at or near "SELEC"'));
  expect(statusText()).toBe('SQL query error: syntax error at or near "SELEC"');
  expect(screen.queryByRole('region', { name: 'SQL result' })).toBeNull();
  backend.run_sql = () => ({ columns: [], rows: [], truncated: false });
  await runSql('PRAGMA x');
  await waitFor(() => expect(document.querySelector('.sql-error')).toBeNull());
  expect(statusText()).toBe('Loaded: t.duckdb (2 tables)'); // o erro saiu da barra: volta o arquivo aberto
  expect(document.querySelector('footer .badge')).toBeNull();
  backend.run_sql = () => {
    throw '[[err.sqlReadOnly]]';
  };
  await runSql('DELETE FROM t');
  await waitFor(() => expect(document.querySelector('.sql-error')?.textContent).toBe('The SQL tab only reads the database: this command is not allowed'));
  backend.run_sql = () => ({ columns: [], rows: [], truncated: false });
  await runSql('PRAGMA x');
  await waitFor(() => expect(document.querySelector('.sql-error')).toBeNull());
  // padrao item 16: o comando recusado tambem sai da barra de baixo depois de um SQL certo (revisao 1.4.1)
  expect(statusText()).toBe('Loaded: t.duckdb (2 tables)');
  expect(document.querySelector('footer .badge')).toBeNull();
  await pick('View', 'Log'); // Log visto: nada nao lido
  await pick('View', 'Log');
  for (const leave of [() => openPath('C:\\db\\u.duckdb'), () => key('w', { ctrlKey: true })]) {
    backend.run_sql = () => {
      throw 'Binder Error: no table';
    };
    await runSql('SELECT * FROM nope');
    await waitFor(() => expect(document.querySelector('.sql-error')).toBeTruthy());
    expect(document.querySelector('footer .badge')).toBeTruthy();
    await leave();
    await waitFor(() => expect(document.querySelector('.sql-error')).toBeNull());
    expect(document.querySelector('footer .badge')).toBeNull();
    expect(statusText()).not.toMatch(/SQL query error/);
  }
});

// 1.5.11: a tabela clicada abre com o SQL ainda rodando; abrir outro arquivo espera ele acabar (receberia o resultado dele)
test('a table opens while a SQL runs, and the window stays busy until the SQL ends', async () => {
  backend.run_sql = hold('run_sql');
  await openApp();
  await fireEvent.click(screen.getByRole('tab', { name: 'SQL' }));
  await fireEvent.input(screen.getByRole('textbox', { name: 'SQL' }), { target: { value: 'SELECT 1' } });
  await fireEvent.click(screen.getByRole('button', { name: 'Run' }));
  await waitFor(() => expect(held.run_sql).toHaveLength(1));
  await fireEvent.click(screen.getByRole('option', { name: /^BETA/ }));
  await fireEvent.click(screen.getByRole('tab', { name: 'Data' }));
  await waitFor(() => expect(tableInfo()).toBe('BETA: rows 1 to 2 of 2'));
  const open = screen.getByRole('button', { name: 'Open...' });
  expect(open.disabled).toBe(true);
  held.run_sql[0].resolve({ columns: [], rows: [], truncated: false });
  await waitFor(() => expect(open.disabled).toBe(false));
});

// ---------- Pesquisa Avancada ----------

const termsTab = async () => {
  await fireEvent.click(screen.getByRole('tab', { name: 'Advanced Search' }));
  return screen.getByRole('textbox', { name: 'Advanced Search' });
};

test('Advanced Search: lines of the box, Enter on an option is OK, progress window with Cancel, Save writes Excel', async () => {
  await openApp();
  const box = await termsTab();
  await fireEvent.input(box, { target: { value: 'a\n - \n\nb\na\n' } });
  // as linhas da caixa (BRIEF 22) e, ao lado, o modo em uso (1.5.0, SPEC_142 item 2c)
  expect(document.querySelector('.terms-lines').textContent).toBe('5 input lines · Exact · All tables');

  // Preferencias: Enter numa opcao e OK (a escolha vale na proxima pesquisa)
  await fireEvent.click(screen.getByRole('button', { name: 'Preferences...' }));
  const prefs = screen.getByRole('dialog', { name: 'Preferences for this search' });
  const contains = within(prefs).getByRole('radio', { name: 'Contains' });
  await fireEvent.click(contains);
  await fireEvent.keyDown(contains, { key: 'Enter' });
  expect(prefs.open).toBe(false);
  expect(document.querySelector('.terms-lines').textContent).toBe('5 input lines · Contains · All tables');

  // a pesquisa: a janela de progresso com Cancelar enquanto roda; Contem chegou ao backend
  await fireEvent.click(screen.getByRole('button', { name: 'Search' }));
  await waitFor(() => expect(last('search_terms')).toBeTruthy());
  // o backend limpa as linhas de novo com as mesmas Preferencias (terms.rs clean, revisao 30/11)
  expect(last('search_terms')).toEqual({ terms: ['a', 'b'], ignore: { blank: true, dash: true }, whole: false, table: null });
  const progress = dialog('progress');
  expect(progress.open).toBe(true);
  expect(progress.querySelector('h2').textContent).toBe('Search terms'); // o titulo do Python (TA-A5)
  // ja comeca em "tabela 1 de N (a primeira)" e com o foco no Cancelar (TA-A6, TA-D6)
  expect(progress.querySelector('p').textContent.trim()).toBe('Searching terms: table 1 of 2 (ALPHA)');
  await waitFor(() => expect(document.activeElement).toBe(progress.querySelector('.actions button.default')));
  // o Pesquisar fica no lugar durante a busca (desabilitado); o Cancelar esta so na janela de progresso
  expect(within(document.querySelector('.terms-bar')).getByRole('button', { name: 'Search' }).disabled).toBe(true);
  expect(within(document.querySelector('.terms-tab')).queryByRole('button', { name: 'Cancel' })).toBeNull();
  await handlers['terms-progress']({ payload: { done: 0, total: 2, item: 'ALPHA' } });
  expect(progress.querySelector('p').textContent.trim()).toBe('Searching terms: table 1 of 2 (ALPHA)');
  await handlers['terms-progress']({ payload: { done: 1233, total: 1234, item: 'BETA' } });
  expect(progress.querySelector('p').textContent.trim()).toBe('Searching terms: table 1,234 of 1,234 (BETA)'); // com milhar
  await fireEvent.click(progress.querySelector('.actions button'));
  expect(calls).toContainEqual(['cancel_terms', undefined]); // cancel_terms vai sem argumentos
  held.search_terms[0].resolve([{ ord: 0, table: 'ALPHA', count: 1 }]);
  await waitFor(() => expect(document.getElementById('terms-summary')?.textContent).toMatch(/Found \(1 of 2 terms\)/));
  expect(statusText()).toBe('Loaded: t.duckdb (2 tables)'); // 1.5.3: a linha de status fica com o arquivo aberto, como Python, Go e Zig (o resumo so na aba)
  expect(progress.open).toBe(false);

  // Salvar: a caixa de salvar e a exportacao do relatorio em Excel
  await fireEvent.click(screen.getByRole('button', { name: 'Save' }));
  await waitFor(() => expect(last('export')).toBeTruthy());
  expect(last('plugin:dialog|save').options.defaultPath).toMatch(/t - Advanced Search\.xlsx$/);
  // revisao 1.4.1: o titulo da caixa como Python, Go e Zig (antes "Advanced Search report - Excel (.xlsx)")
  expect(last('plugin:dialog|save').options.title).toBe('Advanced Search report');
  expect(last('export').request).toMatchObject({ format: 'xlsx' });
});

// secao 22 (mockup v8): rotulo e caixa; "N linhas" | Limpar Pesquisar; linha tenue; resultado (resumo, tabelas, grade,
// contagem); Preferencias... | Exportar... Copiar Dados Salvar; linha tenue; nao encontrados com Copiar. Botoes com a mesma
// largura; o Exportar... da aba e a lista do relatorio
test('Advanced Search tab: the parts in order, the buttons the same width, its Export... is the report list', async () => {
  backend.search_terms = () => [{ ord: 1, table: 'ALPHA', count: 1 }];
  await openApp();
  const box = await termsTab();
  // dono 16/12 (pedido 102): a caixa vazia mostra as regras dos modos (era o texto de fundo); o modo ao lado do rotulo,
  // nada de Tabela atual | Todas as tabelas na aba
  expect(document.querySelector('.terms-rule p').textContent).toBe('Exact: the whole cell equals the term');
  expect([...document.querySelectorAll('.terms-tab [role="radio"]')].map((r) => r.textContent)).toEqual(['Exact', 'Contains', 'New search', 'In results']); // 1.5.11: o par das etapas
  await fireEvent.input(box, { target: { value: 'zz\na' } });
  await fireEvent.click(screen.getByRole('button', { name: 'Search' }));
  await waitFor(() => expect(document.getElementById('terms-summary').textContent.trim()).toMatch(/^Found \(\d+ of /)); // the result is shown (the line is always there, 1.5.3)
  const tab = document.querySelector('.terms-tab');
  const order = [
    tab.querySelector('.terms-head .scope'),
    box,
    tab.querySelector('.terms-lines'),
    within(tab).getByRole('button', { name: 'Clear' }),
    within(tab).getByRole('button', { name: 'Search' }),
    tab.querySelectorAll('hr.faint')[0],
    document.getElementById('terms-summary'),
    within(tab).getByRole('button', { name: 'ALPHA (1)' }),
    screen.getByRole('region', { name: 'Rows of ALPHA' }),
    tab.querySelector('.terms-result .table-info'),
    within(tab).getByRole('button', { name: 'Preferences...' }),
    within(tab).getByRole('button', { name: 'Export...' }),
    within(tab).getByRole('button', { name: 'Copy Data' }),
    within(tab).getByRole('button', { name: 'Save' }),
    tab.querySelectorAll('hr.faint')[1],
    document.getElementById('not-found-title'),
    tab.querySelector('.not-found textarea'),
    within(tab.querySelector('.not-found')).getByRole('button', { name: 'Copy' }),
  ];
  order.slice(1).forEach((node, i) => expect(order[i].compareDocumentPosition(node) & Node.DOCUMENT_POSITION_FOLLOWING, String(i)).toBeTruthy());
  expect(tab.querySelector('.terms-head').firstElementChild).toBe(tab.querySelector('.terms-head .scope')); // dono 29/12: sem o rotulo antes
  expect(document.getElementById('not-found-title').textContent).toBe('Not found (1)');
  expect(tab.querySelector('.not-found textarea').value).toBe('zz');
  expect([tab.querySelector('.not-found textarea').className.includes('empty'), tab.querySelector('.not-found textarea').tabIndex]).toEqual([false, 0]); // com termos: selecionavel (dono 13/12)
  expect(tab.querySelector('.not-found textarea').readOnly).toBe(true);
  expect(tab.querySelector('.terms-result .table-info').textContent.trim()).toBe('ALPHA: showing 1 of 1 row'); // the text of Python, Go and Zig (1.5.3)
  // Limpar, Pesquisar, Preferencias..., Exportar..., Copiar Dados, Salvar, Copiar e Abrir.../Exportar... do topo: a mesma
  // largura (o maior texto deles nos 3 idiomas + 32 px), so Pesquisar, Salvar e o Copiar em destaque
  const same = ['Clear', 'Search', 'Preferences...', 'Export...', 'Copy Data', 'Save', 'Copy'].map((name) => within(tab).getByRole('button', { name }));
  const width = `${Math.ceil(Math.max(...LANGS.flatMap(([c]) => ['file.open', 'header.export', 'terms.clear', 'terms.search', 'terms.preferences', 'terms.copyRows', 'file.save', 'status.copy', 'sql.templates', 'sql.run'].map((k) => translator(c)(k).length * 7)))) + 32}px`;
  expect(same.concat(labels(document.querySelector('header')).map((name) => within(document.querySelector('header')).getByRole('button', { name }))).map((b) => b.style.width)).toEqual(Array(9).fill(width));
  expect(same.filter((b) => !b.classList.contains('secondary')).map((b) => b.textContent)).toEqual(['Search', 'Save', 'Copy']);
  await fireEvent.click(within(tab).getByRole('button', { name: 'Export...' }));
  const list = screen.getByRole('menu', { name: 'Advanced Search report' });
  expect(labels(list)).toEqual(EXPORT_MENU.find(([id]) => id === 'export.terms')[2].map(([, k]) => translator('en')(k)));
  await fireEvent.click(within(list).getByRole('menuitem', { name: 'SQLite (.sqlite)...' }));
  await waitFor(() => expect(last('export')?.request.format).toBe('sqlite'));
  await fireEvent.click(within(tab.querySelector('.not-found')).getByRole('button', { name: 'Copy' }));
  await waitFor(() => expect(clipboard).toEqual(['zz']));
  // a aba depois de SQL
  expect(screen.getAllByRole('tab').slice(0, 4).map((t) => t.textContent)).toEqual(['Data', 'Schema', 'SQL', 'Advanced Search']);
});

// dono 16/12 (pedidos 98 b e 102, spec A46): uma linha sobre a caixa: o rotulo, Exato | Contem (o seletor do escopo da aba
// Dados; o modo desta pesquisa, o mesmo das Preferencias...), a ajuda e o ?; o resumo termina com o modo da pesquisa dele
test('Advanced Search: the pair by the label and Preferences... change one mode; the summary ends with the mode of its search', async () => {
  backend.search_terms = () => [{ ord: 0, table: 'ALPHA', count: 1 }];
  await openApp();
  const box = await termsTab();
  const head = document.querySelector('.terms-head');
  const mode = within(head).getByRole('radiogroup', { name: 'Term matching' });
  const radios = () => within(mode).getAllByRole('radio').map((r) => `${r.textContent} ${r.getAttribute('aria-checked')}`);
  const how = within(head).getByRole('button', { name: 'How the search compares' }); // dono 14h: o circulo com o ? dentro
  expect([head.firstElementChild === mode, mode.className, mode.title, radios(), head.querySelector('.terms-help').firstChild.textContent, how.title, how.textContent.trim(), !!how.querySelector('svg circle')])
    .toEqual([true, 'scope', translator('en')('match.help'), ['Exact true', 'Contains false'], 'One term per line; Ctrl+Enter new line', 'How the search compares', '', true]);
  await fireEvent.click(within(mode).getByRole('radio', { name: 'Contains' }));
  await fireEvent.click(screen.getByRole('button', { name: 'Preferences...' }));
  expect(within(dialog('prefs')).getByRole('radio', { name: 'Contains' }).checked).toBe(true);
  await fireEvent.click(within(dialog('prefs')).getByRole('radio', { name: 'Exact' }));
  await fireEvent.click(within(dialog('prefs')).getByRole('button', { name: 'OK' }));
  expect(radios()).toEqual(['Exact true', 'Contains false']);
  await fireEvent.input(box, { target: { value: 'a' } });
  await fireEvent.click(screen.getByRole('button', { name: 'Search' }));
  await waitFor(() => expect(document.getElementById('terms-summary').textContent).toBe('Found (1 of 1 term): 1 row in 1 table (Exact)'));
  await fireEvent.click(within(mode).getByRole('radio', { name: 'Contains' })); // o resultado fica com o modo da pesquisa dele
  expect([last('search_terms').whole, document.getElementById('terms-summary').textContent, document.querySelector('.terms-lines').textContent]).toEqual([true, 'Found (1 of 1 term): 1 row in 1 table (Exact)', '1 input line · Contains · All tables']);
});

// dono 16/12 (pedido 102): a caixa vazia mostra a regra e 2 exemplos de cada modo em 3 colunas, o modo escolhido primeiro
// (a esquerda, 14h10); somem com texto na caixa, como um placeholder (o tom, o lado a lado e o clique: dialogs.browser.spec.js)
test('the empty terms box shows the rules of both modes, the chosen one first, and hides them with text', async () => {
  await openApp();
  const box = await termsTab();
  const rules = () => [...document.querySelectorAll('.terms-rule')].map((b) => [...b.children].map((c) => c.textContent));
  // dono 16/12 14h: so o modo e a regra curta (o "um termo por linha" fica na ajuda), dois ou mais em cada coluna
  expect(rules()).toEqual([
    // dono 16/12 ~14h58: 2 exemplos por modo (a linha do numero saiu; a regra dele fica no "Como a pesquisa compara")
    ['Exact: the whole cell equals the term', 'ABC-123', 'finds: ABC-123, abc-123', 'does not find: ABC-1234, AB', 'ação', 'finds: Ação, ACAO', 'does not find: reação, ações', 'U9A', 'finds: U9A, u9a', 'does not find: U19A, U9A1'],
    ['Contains: the cell contains the term', 'ABC', 'finds: ABC-123, xabcx', 'does not find: AB-C, A BC', 'ação', 'finds: Reação, ACAO 1', 'does not find: aça, ações', 'U9', 'finds: U9A, XU9', 'does not find: U19A, U 9'],
  ]);
  expect([box.placeholder, box.getAttribute('aria-describedby'), document.querySelector('.terms-rules').getAttribute('aria-hidden')]).toEqual(['', 'terms-rules', 'true']);
  await fireEvent.click(within(document.querySelector('.terms-head')).getByRole('radio', { name: 'Contains' }));
  expect(rules().map((b) => b[0].split(':')[0])).toEqual(['Contains', 'Exact']);
  await fireEvent.input(box, { target: { value: 'x' } });
  expect([document.querySelector('.terms-rules'), box.getAttribute('aria-describedby')]).toEqual([null, null]);
  await fireEvent.input(box, { target: { value: '' } });
  expect(rules()).toHaveLength(2);
});

// dono 16/12 (pedido 102): o ? da linha do rotulo abre "Como a pesquisa compara": a dica dos modos, os 4 exemplos da caixa
// numa tabela e as regras; o Fechar do app com o foco (Enter); o Esc do <dialog> esta no dialogs.browser.spec.js
test('the ? of the label line opens How the search compares with Close focused', async () => {
  await openApp();
  await termsTab();
  await fireEvent.click(screen.getByRole('button', { name: 'How the search compares' }));
  const how = screen.getByRole('dialog', { name: 'How the search compares' });
  const texts = (sel) => [...how.querySelectorAll(sel)].map((c) => c.textContent);
  const en = translator('en');
  expect([texts('p'), texts('th'), texts('tbody tr').length, texts('tbody tr:nth-child(4) td'), texts('tbody tr:nth-child(6) td'), texts('li')]).toEqual([
    [en('match.help')], ['Mode', 'Term', 'Finds', 'Does not find'], 6, ['Contains', 'ABC', 'ABC-123, xabcx', 'AB-C, A BC'], ['Contains', 'U9', 'U9A, XU9', 'U19A, U 9'], // os 6 exemplos da caixa (3 por modo, dono 17/12)
    ['terms.howLines', 'terms.howIgnored', 'terms.howNumbers', 'terms.howWhere'].map((k) => en(k)),
  ]);
  await waitFor(() => expect(document.activeElement).toBe(how.querySelector('.actions button.default')));
  expect([document.activeElement.textContent, document.activeElement.style.width]).toEqual(['Close', widest(['common.close'])]);
  await fireEvent.click(document.activeElement);
  expect(how.open).toBe(false);
});

// secao 21: Enter pesquisa (uma vez so: o atalho da janela nao roda de novo); Ctrl+Enter quebra a linha no cursor;
// Shift/Alt+Enter ficam com a caixa; Limpar apaga termos e resultado (e cancela a busca em andamento)
test('the terms box: Enter searches once, Ctrl+Enter breaks the line at the cursor; Clear empties box and result', async () => {
  await openApp();
  const box = await termsTab();
  await fireEvent.input(box, { target: { value: 'ab' } });
  box.setSelectionRange(1, 1);
  await fireEvent.keyDown(box, { key: 'Enter', ctrlKey: true });
  expect(box.value).toBe('a\nb');
  expect(count('search_terms')).toBe(0);
  expect(await fireEvent.keyDown(box, { key: 'Enter', shiftKey: true })).toBe(true);
  expect(count('search_terms')).toBe(0);
  await fireEvent.keyDown(box, { key: 'Enter' });
  await waitFor(() => expect(count('search_terms')).toBe(1));
  await settle();
  expect(count('search_terms')).toBe(1);
  expect(last('search_terms').terms).toEqual(['a', 'b']);
  held.search_terms[0].resolve([{ ord: 0, table: 'ALPHA', count: 1 }]);
  await waitFor(() => expect(document.getElementById('terms-summary').textContent.trim()).toMatch(/^Found \(\d+ of /)); // the result is shown (the line is always there, 1.5.3)
  await fireEvent.click(screen.getByRole('button', { name: 'Clear' }));
  expect(box.value).toBe('');
  expect(document.getElementById('terms-summary').textContent.trim()).toBe('Found (0)'); // the line stays, with the title (1.5.3; owner 17/12)
  expect(screen.getByRole('button', { name: 'Clear' }).disabled).toBe(true);
  expect(count('cancel_terms')).toBe(0);
  await fireEvent.input(box, { target: { value: 'c' } });
  await fireEvent.click(screen.getByRole('button', { name: 'Search' }));
  await waitFor(() => expect(held.search_terms).toHaveLength(2));
  await fireEvent.click(screen.getByRole('button', { name: 'Clear' }));
  expect(count('cancel_terms')).toBe(1);
  held.search_terms[1].resolve([{ ord: 0, table: 'ALPHA', count: 1 }]);
  await settle();
  expect(document.getElementById('terms-summary').textContent.trim()).toBe('Found (0)'); // the line stays, with the title (1.5.3; owner 17/12)
});

// Preferencias (secao 22): as desta pesquisa comecam nos padroes gravados (Todas as tabelas; ignorar as duas); a do botao
// da aba vale so nesta execucao; Configuracoes > Preferencias... grava e ja aplica; o escopo da aba Dados nao muda o dela;
// "so em {tabela}" no resumo quando a busca foi so na tabela aberta
test('Advanced Search preferences: saved defaults, this-search changes, and only-in-table summary', async () => {
  backend.search_terms = () => [{ ord: 0, table: 'ALPHA', count: 2 }];
  window.__MDB2SQL_SETTINGS__ = { 'mdb2sql.lang': 'en', 'mdb2sql.termScope': 'table', 'mdb2sql.termKeep': 'blank' };
  await openApp();
  const box = await termsTab();
  await fireEvent.input(box, { target: { value: 'a\n\n-' } });
  await fireEvent.click(screen.getByRole('button', { name: 'Search' }));
  await waitFor(() => expect(last('search_terms')).toEqual({ terms: ['a', ''], ignore: { blank: false, dash: true }, whole: true, table: 'ALPHA' }));
  await waitFor(() => expect(document.getElementById('terms-summary').textContent).toBe('Found (1 of 2 terms): 2 rows in 1 table (only in ALPHA) (Exact)'));
  // o botao da aba: so esta execucao (nada gravado)
  const saves = count('save_setting');
  await fireEvent.click(screen.getByRole('button', { name: 'Preferences...' }));
  await fireEvent.click(within(dialog('prefs')).getByRole('radio', { name: 'All tables' }));
  await fireEvent.click(within(dialog('prefs')).getByRole('button', { name: 'OK' }));
  expect(count('save_setting')).toBe(saves);
  await fireEvent.click(screen.getByRole('button', { name: 'Search' }));
  await waitFor(() => expect(last('search_terms').table).toBeNull());
  await waitFor(() => expect(document.getElementById('terms-summary').textContent).toBe('Found (1 of 2 terms): 2 rows in 1 table (Exact)'));
  // Settings > Default search scope (aba Dados) nao muda a Pesquisa Avancada
  await pick('Settings', 'Default search scope', 'Current table');
  await fireEvent.click(screen.getByRole('button', { name: 'Search' }));
  await waitFor(() => expect(count('search_terms')).toBe(3));
  expect(last('search_terms').table).toBeNull();
  // Configuracoes > Preferencias...: grava e aplica (aba Pesquisa Avancada da janela)
  await pick('Settings', 'Preferences...');
  await waitFor(() => expect(dialog('prefs').open).toBe(true));
  expect(dialog('prefs').querySelector('h2').textContent).toBe('Preferences');
  await fireEvent.click(within(dialog('prefs')).getByRole('checkbox', { name: 'Ignore blank lines' }));
  await fireEvent.click(within(dialog('prefs')).getByRole('radio', { name: 'Current table' }));
  await fireEvent.click(within(dialog('prefs')).getByRole('button', { name: 'OK' }));
  expect(calls).toContainEqual(['save_setting', { key: 'mdb2sql.termScope', value: 'table' }]);
  expect(calls).toContainEqual(['save_setting', { key: 'mdb2sql.termKeep', value: null }]);
  await fireEvent.click(screen.getByRole('button', { name: 'Search' }));
  await waitFor(() => expect(last('search_terms')).toEqual({ terms: ['a'], ignore: { blank: true, dash: true }, whole: true, table: 'ALPHA' }));
});

// revisao 30/11: Enter nas Preferencias = OK, menos com o foco num botao de acao (Cancelar faz a sua); um grupo de radio
// por pergunta (as setas andam dentro dele); OK e Cancelar com a mesma largura
test('Preferences: Enter on Cancel does not save, one radio group per question, OK and Cancel the same width', async () => {
  await openApp();
  await termsTab();
  await fireEvent.click(screen.getByRole('button', { name: 'Preferences...' }));
  const prefs = dialog('prefs');
  const groups = [...prefs.querySelectorAll('fieldset')].map((f) => [f.querySelector('legend').textContent, [...new Set([...f.querySelectorAll('input[type="radio"]')].map((r) => r.name))]]);
  expect(groups).toEqual([['Term matching', ['Term matching']], ['Search in', ['Search in']], ['Input lines', []]]);
  const ok = within(prefs).getByRole('button', { name: 'OK' });
  const cancel = within(prefs).getByRole('button', { name: 'Cancel' });
  // padrao dos dialogos (decisao 2): nunca menos que os botoes da barra de cima
  expect([ok.style.width, cancel.style.width]).toEqual(Array(2).fill(widest(['common.ok', 'common.cancel'])));
  await fireEvent.click(within(prefs).getByRole('radio', { name: 'Contains' }));
  await fireEvent.keyDown(cancel, { key: 'Enter' });
  expect(prefs.open).toBe(true);
  await fireEvent.click(cancel);
  expect(prefs.open).toBe(false);
  await fireEvent.input(screen.getByRole('textbox', { name: 'Advanced Search' }), { target: { value: 'a' } });
  await fireEvent.click(screen.getByRole('button', { name: 'Search' }));
  await waitFor(() => expect(last('search_terms').whole).toBe(true));
});

// a 1a tabela achada ja vem escolhida, com o limite de Linhas (que recarrega a grade); as linhas de uma tabela escolhida
// antes nao entram por cima da escolhida depois; abrir outro arquivo tira o resultado
test('Advanced Search: the first table comes chosen, Rows reloads it, a late page is dropped, another file clears it', async () => {
  const late = hold('terms_rows');
  let holds = 2;
  backend.terms_rows = ({ table }) => (table === 'BETA' && holds-- > 0 ? late() : { columns: [{ name: 'ID', type: 'INTEGER' }], rows: [{ ID: table === 'ALPHA' ? 1 : 2 }], total: 1 });
  await openApp();
  const box = await termsTab();
  await fireEvent.input(box, { target: { value: 'b' } });
  await fireEvent.click(screen.getByRole('button', { name: 'Search' }));
  held.search_terms[0].resolve([{ ord: 0, table: 'BETA', count: 1 }, { ord: 0, table: 'ALPHA', count: 3 }]);
  await waitFor(() => expect(held.terms_rows).toHaveLength(1));
  expect(last('terms_rows')).toEqual({ table: 'BETA', limit: 100 });
  const found = () => document.querySelector('.terms-found');
  expect(within(found()).getByRole('button', { name: 'BETA (1)' }).classList.contains('selected')).toBe(true);
  await fireEvent.click(within(found()).getByRole('button', { name: 'ALPHA (3)' }));
  const grid = await screen.findByRole('region', { name: 'Rows of ALPHA' });
  held.terms_rows[0].resolve({ columns: [{ name: 'ID', type: 'INTEGER' }], rows: [{ ID: 99 }], total: 1 });
  await settle();
  expect([...grid.querySelectorAll('td')].map((td) => td.textContent)).toEqual(['1', '', '1']); // numero da linha, a caixa de marcar (1.5.11) e o ID
  vi.useFakeTimers(); // BETA presa de novo: a grade de ALPHA fica; "Loading BETA" e a barra so depois de 1 s
  await fireEvent.click(within(found()).getByRole('button', { name: 'BETA (1)' }));
  const info = async (ms) => (await vi.advanceTimersByTimeAsync(ms), [grid.isConnected, screen.queryByRole('progressbar')?.getAttribute('aria-label'), document.querySelector('.terms-result .table-info').textContent.trim()]);
  expect([await info(900), await info(200)]).toEqual([[true, undefined, 'ALPHA: showing 1 of 3 rows'], [true, 'Loading BETA', 'Loading BETA']]);
  vi.useRealTimers(), held.terms_rows[1].resolve({ columns: [{ name: 'ID', type: 'INTEGER' }], rows: [{ ID: 2 }], total: 1 });
  await waitFor(() => expect(last('terms_rows')).toEqual({ table: 'BETA', limit: 100 }));
  await fireEvent.click(screen.getByRole('tab', { name: 'Data' }));
  await fireEvent.change(screen.getByRole('combobox', { name: 'Rows' }), { target: { value: '500' } });
  await waitFor(() => expect(last('terms_rows')).toEqual({ table: 'BETA', limit: 500 }));
  await openPath('C:\\db\\u.duckdb');
  await waitFor(() => expect(screen.getByText(/rows 1 to 2 of 2/)).toBeTruthy());
  await termsTab();
  expect(document.getElementById('terms-summary').textContent.trim()).toBe('Found (0)'); // the line stays, with the title (1.5.3; owner 17/12)
});

// 1.5.11: pesquisa em etapas, como o Python (test_main_window.py test_advanced_search_filter_on_filter_...). O ord dos
// acertos segue de uma etapa para a outra; o backend so conta as linhas da ultima (tests.rs search_steps_...)
const ANY = { blank: true, dash: true };
const strips = () => [...document.querySelectorAll('.step-edit')].map((b) => b.textContent);
const part = (name, role = 'button') => within(document.querySelector('.terms-bar')).getByRole(role, { name });
// a caixa, as faixas, o resumo, as tabelas achadas e os nao encontrados na tela
const onTab = () => ({
  box: document.getElementById('terms-text').value, strips: strips(), summary: document.getElementById('terms-summary').textContent,
  tables: [...document.querySelectorAll('.terms-found .found button')].map((b) => b.textContent), missing: document.querySelector('.not-found textarea').value,
});
async function searchTerms(text) {
  const n = count('search_terms');
  await fireEvent.input(document.getElementById('terms-text'), { target: { value: text } });
  await fireEvent.click(part('Search'));
  await waitFor(() => expect([count('search_terms'), dialog('progress').open]).toEqual([n + 1, false]));
}

test('Advanced Search in steps: In results filters the rows found, strips above the box, remove, edit and Back', async () => {
  const HITS = [
    [{ ord: 0, table: 'ALPHA', count: 2 }, { ord: 1, table: 'BETA', count: 1 }],
    [{ ord: 0, table: 'ALPHA', count: 0 }, { ord: 1, table: 'BETA', count: 0 }, { ord: 3, table: 'BETA', count: 1 }],
    [{ ord: 0, table: 'ALPHA', count: 0 }, { ord: 3, table: 'ALPHA', count: 0 }, { ord: 5, table: 'ALPHA', count: 1 }],
  ];
  backend.search_terms = ({ before = [] }) => HITS[before.length];
  await openApp();
  await termsTab();
  expect([part('New search', 'radio').getAttribute('aria-checked'), part('In results', 'radio').disabled, part('Back').disabled]).toEqual(['true', true, true]);
  const first = { box: 'U9A\nturbina cgi\nMISSING_1', strips: [], summary: 'Found (2 of 3 terms): 3 rows in 2 tables (Exact)', tables: ['ALPHA (2)', 'BETA (1)'], missing: 'MISSING_1' };
  await searchTerms(first.box);
  expect([onTab(), part('In results', 'radio').disabled, part('Back').disabled]).toEqual([first, false, true]); // uma etapa em Nova pesquisa: nada a voltar
  // No resultado: a etapa 1 vira faixa e a caixa fica livre; Voltar com uma etapa so sai dele, sem pesquisar
  await fireEvent.click(part('In results', 'radio'));
  const strip = '1. U9A, turbina cgi (+1 term) · Exact';
  expect([onTab(), part('Back').disabled, document.activeElement.id]).toEqual([{ ...first, box: '', strips: [strip] }, false, 'terms-text']);
  await fireEvent.click(part('Back'));
  expect([onTab(), count('search_terms')]).toEqual([first, 1]);
  // etapa 2: so nas linhas ja achadas (before); a tabela que so passou pela 1 sai; os nao encontrados das duas
  await fireEvent.click(part('In results', 'radio'));
  await fireEvent.click(within(document.querySelector('.terms-head')).getByRole('radio', { name: 'Contains' }));
  await searchTerms('cgi\nMISSING_2');
  const one = { terms: ['U9A', 'turbina cgi', 'MISSING_1'], ignore: ANY, whole: true };
  const two = { terms: ['cgi', 'MISSING_2'], ignore: ANY, whole: false };
  expect(last('search_terms')).toEqual({ before: [one], ...two, table: null });
  expect(onTab()).toEqual({ box: '', strips: [strip, '2. cgi, MISSING_2 · Contains'], summary: 'Found (3 of 5 terms): 1 row in 1 table (Exact → Contains)', tables: ['BETA (1)'], missing: 'MISSING_1\nMISSING_2' });
  await searchTerms('50');
  const three = { terms: ['50'], ignore: ANY, whole: false };
  expect(last('search_terms')).toEqual({ before: [one, two], ...three, table: null });
  // o × da etapa do meio: as outras duas de novo, na ordem
  await fireEvent.click(screen.getByRole('button', { name: 'Remove step 2' }));
  await waitFor(() => expect([last('search_terms'), dialog('progress').open]).toEqual([{ before: [one], ...three, table: null }, false]));
  expect(strips()).toEqual([strip, '2. 50 · Contains']);
  // clicar na faixa 1 edita: o texto e o modo dela na caixa, a outra fica
  await fireEvent.click(screen.getByRole('button', { name: strip }));
  await waitFor(() => expect([last('search_terms'), dialog('progress').open]).toEqual([{ ...three, table: null }, false]));
  expect([onTab().box, strips(), document.querySelector('.terms-lines').textContent]).toEqual([first.box, ['1. 50 · Contains'], '3 input lines · Exact · All tables']);
  await searchTerms(first.box);
  expect([last('search_terms').before, strips()]).toEqual([[three], ['1. 50 · Contains', strip.replace('1.', '2.')]]);
  // Voltar: a ultima etapa sai, o texto e o modo da que fica, em Nova pesquisa
  await fireEvent.click(part('Back'));
  await waitFor(() => expect([last('search_terms'), dialog('progress').open]).toEqual([{ ...three, table: null }, false]));
  expect([onTab().box, strips(), part('New search', 'radio').getAttribute('aria-checked'), part('Back').disabled]).toEqual(['50', [], 'true', true]);
});

test('Advanced Search in steps: Cancel keeps the result and never duplicates a step', async () => {
  backend.search_terms = ({ before = [] }) => [{ ord: before.length, table: 'ALPHA', count: 1 }];
  await openApp();
  await termsTab();
  await searchTerms('Ana');
  await fireEvent.click(part('In results', 'radio'));
  await searchTerms('9.5');
  const two = onTab();
  expect(two).toMatchObject({ box: '', strips: ['1. Ana · Exact', '2. 9.5 · Exact'], tables: ['ALPHA (1)'], summary: 'Found (1 of 2 terms): 1 row in 1 table (Exact → Exact)' });
  backend.search_terms = () => Promise.reject('[[err.searchCancelled]]');
  await searchTerms('x'); // mais uma etapa, cancelada: nada muda, o texto fica na caixa
  expect([onTab(), statusText()]).toEqual([{ ...two, box: 'x' }, 'Search cancelled']);
  await fireEvent.click(screen.getByRole('button', { name: '1. Ana · Exact' })); // editar, cancelado: a etapa so na caixa, como o Python
  await waitFor(() => expect([count('search_terms'), dialog('progress').open]).toEqual([4, false]));
  expect(onTab()).toEqual({ box: 'Ana', strips: ['1. 9.5 · Exact'], summary: 'Found (0)', tables: [], missing: '' }); // o resultado era o das duas
  expect(screen.queryByRole('region', { name: 'Rows of ALPHA' })).toBeNull(); // e a grade
});

test('Advanced Search in steps: F5 and another file give the pasted list back and drop the steps; Clear empties all', async () => {
  backend.search_terms = () => [{ ord: 0, table: 'ALPHA', count: 1 }];
  await openApp();
  await termsTab();
  const reset = { strips: [], summary: 'Found (0)', tables: [], missing: '' };
  for (const again of [() => key('F5'), () => openPath('C:\\db\\u.duckdb')]) {
    await searchTerms('a\nb');
    await fireEvent.click(part('In results', 'radio'));
    expect(onTab().box).toBe('');
    const loads = count('load_database');
    await again();
    await waitFor(() => expect([count('load_database'), onTab()]).toEqual([loads + 1, { box: 'a\nb', ...reset }]));
    expect([part('New search', 'radio').getAttribute('aria-checked'), part('In results', 'radio').disabled]).toEqual(['true', true]);
    await waitFor(() => expect(part('Search').disabled).toBe(false));
  }
  await searchTerms('a\nb');
  await fireEvent.click(part('In results', 'radio'));
  await fireEvent.click(part('Clear'));
  expect([onTab(), part('In results', 'radio').disabled, part('Clear').disabled]).toEqual([{ box: '', ...reset }, true, true]);
  // o × da unica etapa: tudo sai, sem a lista de volta na caixa (como o Python)
  await searchTerms('a');
  await fireEvent.click(part('In results', 'radio')), await fireEvent.click(screen.getByRole('button', { name: 'Remove step 1' }));
  expect(onTab()).toEqual({ box: '', ...reset });
});

// 1.5.11 (dono 31/12): marcas das linhas achadas, com a coluna da aba Dados e a parte dela. O motor falso: ALPHA tem 3
// linhas achadas e a consulta sem marcas traz 2 (o limite); com `marked`, so elas
const foundGrid = (table = 'ALPHA') => screen.getByRole('region', { name: `Rows of ${table}` });
const markBoxes = (table) => within(foundGrid(table)).getAllByRole('checkbox', { name: 'Mark rows' });
const foundLine = () => document.querySelector('.terms-result .info-text').textContent;
const onlyMarked = () => screen.queryByRole('checkbox', { name: 'Only marked' });
const openFound = async (table) => (await fireEvent.click(screen.getByRole('button', { name: new RegExp(`^${table} \\(`) })), await waitFor(() => foundGrid(table)));
async function searchMarks() {
  const rows = { ALPHA: [11, 12, 13], BETA: [21] };
  backend.search_terms = () => [{ ord: 0, table: 'ALPHA', count: 3 }, { ord: 0, table: 'BETA', count: 1 }];
  backend.terms_rows = ({ table, limit, marked }) => {
    const ids = marked ?? rows[table].slice(0, limit ? 2 : 3);
    return { columns: [{ name: 'ID', type: 'INTEGER' }], rows: ids.map((ID) => ({ ID })), ids };
  };
  await openApp();
  await termsTab();
  await searchTerms('a');
}

test('Advanced Search marks: per table, by the box, Space and the cell menu; Only marked asks the engine for them', async () => {
  await searchMarks();
  const shown = (table) => [markBoxes(table).map((box) => box.checked), foundLine(), onlyMarked()?.checked];
  expect(shown()).toEqual([[false, false], 'ALPHA: showing 2 of 3 rows', undefined]);
  await fireEvent.click(cell(foundGrid(), '11'));
  await fireEvent.keyDown(foundGrid(), { key: ' ' });
  await fireEvent.contextMenu(cell(foundGrid(), '12'));
  const menu = screen.getByRole('menu', { name: 'Cell' }); // a ordem do Python: copiar, marcar, relatorio
  expect([...menu.children].map((node) => (node.classList.contains('separator') ? '-' : labelOf(node.querySelector('button') ?? node))).slice(3)).toEqual(['-', 'Copy the rows found in this table', '-', 'Mark or unmark row', 'Unmark all rows', '-', 'Advanced Search report']);
  await fireEvent.click(screen.getByRole('menuitem', { name: 'Mark or unmark row' }));
  expect(shown()).toEqual([[true, true], 'ALPHA: showing 2 of 3 rows, 2 marked', false]);
  await openFound('BETA');
  expect(shown('BETA')).toEqual([[false], 'BETA: showing 1 of 1 row', undefined]);
  await openFound('ALPHA');
  expect(shown()).toEqual([[true, true], 'ALPHA: showing 2 of 3 rows, 2 marked', false]);
  // So as marcadas: outra consulta, so delas; a desmarcada fica na grade ate a proxima
  await fireEvent.click(onlyMarked());
  await waitFor(() => expect(last('terms_rows')).toEqual({ table: 'ALPHA', limit: 100, marked: [11, 12] }));
  await waitFor(() => expect(shown()).toEqual([[true, true], 'ALPHA: showing 2 of 2 rows, 2 marked', true]));
  const loads = count('terms_rows');
  await fireEvent.click(markBoxes()[0]);
  expect([...shown(), count('terms_rows')]).toEqual([[false, true], 'ALPHA: showing 2 of 2 rows, 1 marked', true, loads]);
  await openFound('BETA'); // sem marcas: a caixa desliga
  expect([last('terms_rows'), onlyMarked()]).toEqual([{ table: 'BETA', limit: 100 }, null]);
  await openFound('ALPHA');
  await fireEvent.click(onlyMarked());
  await waitFor(() => expect(markBoxes()).toHaveLength(1));
  await fireEvent.contextMenu(cell(foundGrid(), '12'));
  await fireEvent.click(screen.getByRole('menuitem', { name: 'Unmark all rows' })); // a ultima desliga e a tabela volta inteira
  await waitFor(() => expect(shown()).toEqual([[false, false], 'ALPHA: showing 2 of 3 rows', undefined]));
  expect(last('terms_rows')).toEqual({ table: 'ALPHA', limit: 100 });
  // a consulta das marcadas que falha: a grade e a caixa ficam como estavam
  await fireEvent.click(markBoxes()[0]);
  backend.terms_rows = () => Promise.reject('disk on fire');
  await fireEvent.click(onlyMarked());
  await waitFor(() => expect(statusText()).toMatch(/disk on fire/));
  expect(shown()).toEqual([[true, false], 'ALPHA: showing 2 of 3 rows, 1 marked', false]);
  await fireEvent.click(screen.getByRole('tab', { name: 'Data' }));
  expect(tableInfo()).toBe('ALPHA: rows 1 to 2 of 2'); // as da aba Dados sao outras
});

// 1.5.11 (dono 31/12): Desmarcar todas a direita de "So as marcadas", so com uma linha marcada na tabela mostrada; faz o mesmo
// que o item do menu da celula
test('Advanced Search marks: the Unmark all button, only when the table has a marked row', async () => {
  await searchMarks();
  const unmark = () => screen.queryByRole('button', { name: 'Unmark all' });
  expect(unmark()).toBeNull();
  for (const box of markBoxes()) await fireEvent.click(box);
  expect(onlyMarked().closest('label').nextElementSibling).toBe(unmark());
  await openFound('BETA');
  expect(unmark()).toBeNull();
  await openFound('ALPHA');
  await fireEvent.click(onlyMarked());
  await waitFor(() => expect(foundLine()).toBe('ALPHA: showing 2 of 2 rows, 2 marked'));
  await fireEvent.click(unmark());
  await waitFor(() => expect([markBoxes().map((box) => box.checked), foundLine(), onlyMarked(), unmark()]).toEqual([[false, false], 'ALPHA: showing 2 of 3 rows', null, null]));
});

test('Advanced Search marks: In results keeps the ones still found, New search starts without any', async () => {
  await searchMarks();
  for (const box of markBoxes()) await fireEvent.click(box);
  await openFound('BETA');
  await fireEvent.click(markBoxes('BETA')[0]);
  backend.terms_marks = () => ({ ALPHA: [12] }); // o motor diz quais continuam no resultado
  const checked = () => markBoxes().map((box) => box.checked);
  await fireEvent.click(part('In results', 'radio'));
  await searchTerms('b');
  expect(last('search_terms').marks).toEqual({ ALPHA: [11, 12], BETA: [21] });
  await waitFor(() => expect(checked()).toEqual([false, true]));
  await openFound('BETA');
  expect(markBoxes('BETA')[0].checked).toBe(false);
  await openFound('ALPHA');
  await fireEvent.click(onlyMarked());
  await waitFor(() => expect(checked()).toEqual([true]));
  const found = backend.search_terms;
  backend.search_terms = () => Promise.reject('[[err.searchCancelled]]');
  await searchTerms('c'); // mais uma etapa, cancelada: ficam o resultado e as marcas
  expect([checked(), onlyMarked().checked]).toEqual([[true], true]);
  await fireEvent.click(part('New search', 'radio'));
  await searchTerms('d'); // Nova pesquisa cancelada: o resultado fica, com as marcas
  await waitFor(() => expect([checked(), foundLine(), onlyMarked().checked]).toEqual([[true], 'ALPHA: showing 1 of 1 row, 1 marked', true]));
  backend.search_terms = found;
  await searchTerms('e');
  expect([last('search_terms').marks, count('terms_marks')]).toEqual([undefined, 1]);
  await waitFor(() => expect(checked()).toEqual([false, false]));
  await fireEvent.click(markBoxes()[0]);
  await fireEvent.click(part('Clear'));
  await searchTerms('f');
  expect(checked()).toEqual([false, false]);
});

test('Advanced Search with marks: Copy Data and the report ask all the rows found or only the marked ones', async () => {
  await searchMarks();
  for (const box of markBoxes()) await fireEvent.click(box);
  await openFound('BETA');
  await fireEvent.click(markBoxes('BETA')[0]);
  await openFound('ALPHA');
  const asked = async (press, choice) => {
    await press();
    await waitFor(() => expect(dialog('ask').open).toBe(true));
    const text = [dialog('ask').querySelector('h2'), dialog('ask').querySelector('p'), ...askButtons()].map((node) => node.textContent);
    expect([askButtons()[0].classList.contains('default'), dialog('ask').querySelector('.dialog-x').getAttribute('aria-label')]).toEqual([true, 'Cancel']);
    await fireEvent.click(askButtons()[choice]);
    await settle();
    return text;
  };
  const copy = () => fireEvent.click(screen.getByRole('button', { name: 'Copy Data' }));
  const loads = count('terms_rows');
  expect(await asked(copy, 2)).toEqual(['Copy', 'Copy all rows found in this table or only the 2 marked?', 'All found', 'Only the 2 marked', 'Cancel']);
  expect([count('terms_rows') - loads, clipboard]).toEqual([0, []]);
  await asked(copy, 1);
  expect([last('terms_rows'), clipboard.pop()]).toEqual([{ table: 'ALPHA', limit: 0, marked: [11, 12] }, 'ID\r\n11\r\n12']);
  await asked(copy, 0);
  expect([last('terms_rows'), clipboard.pop()]).toEqual([{ table: 'ALPHA', limit: 0 }, 'ID\r\n11\r\n12\r\n13']);
  const save = () => fireEvent.click(document.querySelector('.terms-actions > button:last-child'));
  expect(await asked(save, 2)).toEqual(['Export', 'Export all rows found or only the 3 marked?', 'All found', 'Only the 3 marked', 'Cancel']);
  expect(count('export')).toBe(0);
  await asked(save, 1);
  await waitFor(() => expect(last('export')?.request).toMatchObject({ scope: 'terms', format: 'xlsx', marks: { ALPHA: [11, 12], BETA: [21] } }));
  await asked(() => pick('File', 'Export', 'Advanced Search report', 'SQLite (.sqlite)...'), 0);
  await waitFor(() => expect(last('export').request).toEqual({ scope: 'terms', labels: [], format: 'sqlite', path: 'C:\\out\\t - Advanced Search.sqlite' }));
  // so as marcadas em CSV: a pergunta dos arquivos que ja existem conta so os das tabelas com marca
  backend['plugin:dialog|open'] = () => 'C:\\out';
  await asked(() => pick('File', 'Export', 'Advanced Search report', 'CSV...'), 1);
  await waitFor(() => expect(last('export_existing').request.marks).toEqual({ ALPHA: [11, 12], BETA: [21] }));
});

test('Advanced Search in steps: the tip lists up to 30 terms; another language redoes strips, tips and summary', async () => {
  backend.search_terms = () => [{ ord: 0, table: 'ALPHA', count: 1 }];
  await openApp();
  await termsTab();
  const terms = Array.from({ length: 32 }, (_, i) => `t${i + 1}`);
  await searchTerms(terms.join('\n'));
  await fireEvent.click(part('In results', 'radio'));
  await searchTerms('x');
  const tips = () => [...document.querySelectorAll('.terms-step button')].map((b) => b.title);
  const shown = terms.slice(0, 30).join('\n');
  expect(tips()).toEqual([`Step 1 (Exact) — click to edit\n${shown}\n(+2 terms)`, 'Remove step 1', 'Step 2 (Exact) — click to edit\nx', 'Remove step 2']);
  await pick('Settings', 'Language', 'Português (Brasil)');
  expect([strips(), tips()]).toEqual([['1. t1, t2 (+30 termos) · Exato', '2. x · Exato'], [`Etapa 1 (Exato) — clique para editar\n${shown}\n(+2 termos)`, 'Remover etapa 1', 'Etapa 2 (Exato) — clique para editar\nx', 'Remover etapa 2']]);
  expect(onTab().summary).toBe('Encontrados (1 de 33 termos): 1 linha em 1 tabela (Exato → Exato)');
  expect([...document.querySelectorAll('.terms-bar button')].map((b) => b.textContent)).toEqual(['Nova pesquisa', 'No resultado', 'Limpar', 'Voltar', 'Pesquisar']);
});

// revisao 1.4.1: Sair (Ctrl+Q) com a janela de progresso da Pesquisa Avancada cancela a pesquisa e sai sem perguntar
// (antes perguntava "Exportacao em andamento" e mandava cancel_export)
test('Exit during the Advanced Search cancels the search and exits without asking', async () => {
  await openApp();
  await fireEvent.input(await termsTab(), { target: { value: 'a' } });
  await fireEvent.click(screen.getByRole('button', { name: 'Search' }));
  await waitFor(() => expect(last('search_terms')).toBeTruthy());
  expect(dialog('progress').open).toBe(true);
  await key('q', { ctrlKey: true });
  await waitFor(() => expect(calls.some(([c]) => c === 'exit_app')).toBe(true));
  const order = calls.map(([c]) => c);
  expect(order.indexOf('cancel_terms')).toBeGreaterThan(-1);
  expect(order.indexOf('cancel_terms')).toBeLessThan(order.indexOf('exit_app'));
  expect(order).not.toContain('cancel_export');
  expect(dialog('ask').open).toBeFalsy(); // nenhuma pergunta
  held.search_terms[0].resolve([]);
});

// ---------- Log e barra de status ----------

// REGRA_VISUAL "Painel de Log": sempre comeca fechado (nada gravado), abre e fecha pelas setas, Exibir > Log (item
// marcavel) e pelo clique na mensagem, sem Ctrl+L (dono 10/12); texto selecionavel (readonly)
test('log panel: starts closed, opens and closes by the arrows, View > Log and the message, not by Ctrl+L', async () => {
  await openApp();
  const panel = () => document.querySelector('section.log');
  expect(panel()).toBeNull();
  const footer = document.querySelector('footer');
  await fireEvent.click(within(footer).getByRole('button', { name: 'Show the log' }));
  expect(panel().querySelector('textarea').readOnly).toBe(true);
  expect(panel().querySelector('textarea').value).toMatch(/Loaded: t\.duckdb \(2 tables\)\n.*Opened via DuckDB/);
  await fireEvent.click(within(panel()).getByRole('button', { name: 'Collapse the log' }));
  expect(panel()).toBeNull();
  await key('l', { ctrlKey: true });
  expect(panel()).toBeNull();
  await pick('View', 'Log');
  expect(panel()).toBeTruthy();
  await pick('View');
  const item = menuItem('Log');
  expect([item.getAttribute('role'), item.getAttribute('aria-checked')]).toEqual(['menuitemcheckbox', 'true']);
  await fireEvent.click(item);
  expect(panel()).toBeNull();
  await fireEvent.click(footer.querySelector('.message'));
  expect(panel()).toBeTruthy();
  expect(calls.filter(([c, a]) => c === 'save_setting' && /log/i.test(a.key))).toEqual([]);
});

// 1.5.11 (dono 31/12): Limpar, a direita do Copiar tudo, apaga o texto do Log; a barra de status e os nao lidos seguem como estao
test('Clear in the log empties its text and leaves the status bar alone', async () => {
  backend.export = () => {
    throw 'disk on fire';
  };
  await openApp();
  const failed = async () => {
    await pick('File', 'Export', 'Current table', 'CSV...');
    await waitFor(() => expect(document.querySelector('footer .badge')?.textContent).toBe('1'));
    return statusText();
  };
  expect(await failed()).toBe('Export failed: disk on fire');
  expect(await logText()).toMatch(/Export failed: disk on fire$/);
  const buttons = [...document.querySelectorAll('.log-actions button')];
  expect(buttons.map((b) => [b.textContent, b.disabled])).toEqual([['Copy all', false], ['Clear', false]]);
  await fireEvent.click(buttons[1]);
  expect([await logText(), statusText(), buttons.map((b) => b.disabled)]).toEqual(['', 'Export failed: disk on fire', [true, true]]);
  await pick('View', 'Log');
  expect(await failed()).toBe('Export failed: disk on fire');
});

// padrao item 2 (barra de baixo = Go): seta e mensagem a esquerda; nao lidos, colunas ocultas e o leitor a direita;
// clique direito > Copiar copia a linha
test('status bar: arrow, message, unread count, hidden columns and reader; right click > Copy copies the line', async () => {
  await openApp();
  backend.get_table_data = () => {
    throw 'boom';
  };
  await fireEvent.click(screen.getByRole('option', { name: /^BETA/ }));
  await waitFor(() => expect(statusText()).toBe('Error loading table: boom')); // TA-D7: o prefixo do Python
  backend.get_table_data = (args) => page(TWO(), [1, 2], args);
  await fireEvent.click(screen.getByRole('option', { name: /^ALPHA/ }));
  await waitFor(() => expect(dataGrid()).toBeTruthy());
  await fireEvent.contextMenu([...dataGrid().querySelectorAll('th[data-c]')][1]);
  await fireEvent.click(screen.getByRole('menuitem', { name: 'Hide this column' }));
  const footer = document.querySelector('footer');
  // dono 10/12: a seta do Log e a do Python, desenhada (Log fechado: para cima), sem o glifo "▴"
  expect([...footer.children].map((n) => n.querySelector('path')?.getAttribute('d') ?? n.textContent.trim())).toEqual(['M.6 5.4 5 1l4.4 4.4', 'Error loading table: boom', '1', '1 hidden column', 'Opened via DuckDB']);
  expect(footer.querySelector('.badge').title).toBe('1 unread error or warning');
  expect(statusText()).toBe('Error loading table: boom');
  await fireEvent.contextMenu(footer, { clientX: 10, clientY: 500 });
  await fireEvent.click(screen.getByRole('menuitem', { name: 'Copy' }));
  await waitFor(() => expect(clipboard).toEqual(['Error loading table: boom']));
  await pick('View', 'Log');
  expect(footer.querySelector('.badge')).toBeNull();
});

// padrao dos dialogos 01/12 (TA-D7, TA-A12, decisoes 7 a 9): o erro diz onde aconteceu com o prefixo traduzido (os do
// Python); arquivo preso e a frase do catalogo (o caminho e o texto do sistema so no log); exportacao e pesquisa
// canceladas sao aviso, nao erro; a barra tem uma linha e o texto inteiro fica na dica
test('errors say where they happened; a locked file is the catalog sentence; cancelled export and search are warnings', async () => {
  await openApp();
  const footer = () => document.querySelector('footer');
  const seen = async () => {
    await pick('View', 'Log');
    await pick('View', 'Log');
  };
  backend.get_table_data = () => {
    throw 'Catalog Error: Table BETA does not exist!\nDid you mean "ALPHA"?';
  };
  await fireEvent.click(screen.getByRole('option', { name: /^BETA/ }));
  await waitFor(() => expect(statusText()).toBe('Error loading table: Table BETA does not exist!'));
  expect(footer().querySelector('.message').title).toBe('Error loading table: Catalog Error: Table BETA does not exist!\nDid you mean "ALPHA"?');
  backend.get_table_data = (args) => page(TWO(), [1, 2], args);
  await fireEvent.click(screen.getByRole('option', { name: /^ALPHA/ }));
  await waitFor(() => expect(dataGrid()).toBeTruthy());
  backend.export = () => {
    throw 'C:\\out\\ALPHA.csv: disk on fire';
  };
  await pick('File', 'Export', 'Current table', 'CSV...');
  await waitFor(() => expect(statusText()).toBe('Export failed: C:\\out\\ALPHA.csv: disk on fire'));
  backend.export = () => {
    throw '[[err.cannotWrite]]\nC:\\out\\ALPHA.csv: Access is denied. (os error 5)';
  };
  await pick('File', 'Export', 'Current table', 'CSV...');
  await waitFor(() => expect(statusText()).toBe('Cannot write the file: it is open in another program or the folder is read-only'));
  await seen();
  backend.export = () => {
    throw '[[err.exportCancelled]]';
  };
  await pick('File', 'Export', 'Current table', 'CSV...');
  await waitFor(() => expect(statusText()).toBe('Export cancelled: ALPHA.csv not written'));
  expect([footer().classList.contains('warning'), footer().classList.contains('error')]).toEqual([true, false]);
  await fireEvent.click(screen.getByRole('tab', { name: 'Advanced Search' }));
  await fireEvent.input(screen.getByRole('textbox', { name: 'Advanced Search' }), { target: { value: 'a' } });
  backend.search_terms = () => {
    throw 'Binder Error: no table';
  };
  await fireEvent.click(screen.getByRole('button', { name: 'Search' }));
  await waitFor(() => expect(statusText()).toBe('Error: no table'));
  await seen();
  backend.search_terms = () => {
    throw '[[err.searchCancelled]]';
  };
  await fireEvent.click(screen.getByRole('button', { name: 'Search' }));
  await waitFor(() => expect(statusText()).toBe('Search cancelled'));
  expect([footer().classList.contains('warning'), footer().classList.contains('error')]).toEqual([true, false]);
  await pick('View', 'Log');
  expect(document.querySelector('.log textarea').value).toContain(
    'Cannot write the file: it is open in another program or the folder is read-only\nC:\\out\\ALPHA.csv: Access is denied. (os error 5)',
  );
});

// ---------- configuracoes e lateral ----------

// revisao 30/11: configuracoes num arquivo do backend (save_setting), lidas de window.__MDB2SQL_SETTINGS__; o que uma
// versao antiga deixou no WebView passa para o arquivo e sai de la
test('settings go to the backend file (save_setting), not to the WebView storage', async () => {
  await openApp();
  await waitFor(() => expect(calls.some(([c, a]) => c === 'save_setting' && a.key === 'mdb2sql.lastDir')).toBe(true));
  expect(localStorage.getItem('mdb2sql.lastDir')).toBeNull();
});

test('a value an old version left in the WebView storage moves to the settings file once', async () => {
  window.__MDB2SQL_SETTINGS__ = {};
  localStorage.setItem('mdb2sql.lang', 'es');
  const setItem = vi.spyOn(Storage.prototype, 'setItem');
  try {
    await openApp(null);
    await waitFor(() => expect(screen.getByRole('button', { name: 'Abrir...' })).toBeTruthy());
    expect(calls).toContainEqual(['save_setting', { key: 'mdb2sql.lang', value: 'es' }]);
    expect(localStorage.getItem('mdb2sql.lang')).toBeNull();
    await pick('Configuración', 'Mostrar NULL');
    expect(calls).toContainEqual(['save_setting', { key: 'mdb2sql.showNull', value: 'on' }]);
    expect(setItem).not.toHaveBeenCalled();
  } finally {
    setItem.mockRestore();
  }
});

// a lateral (1.5.3, dono 14/12: regra unica nas 4, grid.js): a largura do arquivo aberto (262 px no minimo), nunca a
// gravada; arrastada pela borda (160 px a metade da janela) ate abrir outro arquivo, sem gravar; sem o rotulo
// "Tabelas (x/y)" sobre o filtro
test('sidebar: width of the opened file, never a saved one, dragged by its border without saving', async () => {
  window.__MDB2SQL_SETTINGS__ = { 'mdb2sql.lang': 'en', 'mdb2sql.navWidth': '90' };
  await openApp();
  const nav = screen.getByRole('navigation', { name: 'Table list' });
  expect(nav.style.width).toBe('262px');
  expect(nav.querySelector('label')).toBeNull();
  const border = screen.getByRole('separator', { name: 'Table list' });
  await fireEvent.pointerDown(border, { clientX: 262 });
  await fireEvent.pointerMove(window, { clientX: 362, buttons: 1 });
  expect(nav.style.width).toBe('362px');
  await fireEvent.pointerUp(window, { clientX: 362 });
  expect(last('save_setting')?.key).not.toBe('mdb2sql.navWidth');
  await fireEvent.pointerMove(window, { clientX: 400, buttons: 1 });
  expect(nav.style.width).toBe('362px'); // soltou: a borda nao segue mais
  // soltou fora da janela (sem pointerup): o primeiro movimento sem o botao acaba o arraste, como no Go
  await fireEvent.pointerDown(border, { clientX: 362 });
  await fireEvent.pointerMove(window, { clientX: 300 });
  await fireEvent.pointerMove(window, { clientX: 350, buttons: 1 });
  expect(nav.style.width).toBe('362px');
});

// a lista das pastas de sobras (mdb2sql.tempDirs) so e apagada quando existe
test('start: no leftover folders stored, nothing is cleared', async () => {
  await openApp();
  expect(last('clean_stale')).toEqual({ beside: [] });
  expect(calls.some(([c, a]) => c === 'save_setting' && a.key === 'mdb2sql.tempDirs')).toBe(false);
});

test('start: the stored leftover folders are cleaned and the list is cleared', async () => {
  window.__MDB2SQL_SETTINGS__ = { 'mdb2sql.lang': 'en', 'mdb2sql.tempDirs': JSON.stringify(['C:\\db\\mdb2sql']) };
  backend.clean_stale = () => 2;
  await openApp();
  expect(last('clean_stale')).toEqual({ beside: ['C:\\db\\mdb2sql'] });
  await waitFor(() => expect(calls).toContainEqual(['save_setting', { key: 'mdb2sql.tempDirs', value: null }]));
  expect(await logText()).toMatch(/Removed 2 converted files left by a previous session/);
});

// ---------- NULL na grade e copiar ----------

// Configuracoes > Exibir NULL (so a tela): desligado por padrao a celula NULL fica vazia; ligado mostra "NULL" nas grades
// de Dados, SQL e Pesquisa Avancada (o Schema nao tem NULL); gravado; copiar continua com o NULL vazio
test('NULL shows empty by default and "NULL" with Settings > Show NULL in every grid; copying keeps it empty', async () => {
  backend.get_table_data = (args) => page([{ ID: 1, NAME: null }, { ID: 2, NAME: 'b' }], [1, 2], args);
  backend.run_sql = () => ({ columns: [{ name: 'n', type: 'INTEGER' }], rows: [{ n: null }], truncated: false });
  backend.terms_rows = () => ({ columns: [{ name: 'ID', type: 'INTEGER' }, { name: 'NAME', type: 'VARCHAR' }], rows: [{ ID: 1, NAME: null }], total: 1 });
  backend.search_terms = () => [{ ord: 0, table: 'ALPHA', count: 1 }];
  await openApp();
  const cells = (grid) => [...grid.querySelectorAll('td[data-c]')].map((td) => td.textContent);
  expect(cells(dataGrid())).toEqual(['1', '', '2', 'b']);
  await pick('Settings', 'Show NULL');
  expect(last('save_setting')).toEqual({ key: 'mdb2sql.showNull', value: 'on' });
  expect(cells(dataGrid())).toEqual(['1', 'NULL', '2', 'b']);
  await fireEvent.click(cell(dataGrid(), 'NULL'));
  await fireEvent.keyDown(dataGrid(), { key: 'c', ctrlKey: true });
  await waitFor(() => expect(clipboard).toEqual(['']));
  expect(statusText()).toBe('Copied value');
  await fireEvent.click(screen.getByRole('tab', { name: 'SQL' }));
  await fireEvent.input(screen.getByRole('textbox', { name: 'SQL' }), { target: { value: 'SELECT NULL AS n' } });
  await fireEvent.click(screen.getByRole('button', { name: 'Run' }));
  expect(cells(await screen.findByRole('region', { name: 'SQL result' }))).toEqual(['NULL']);
  await fireEvent.input(await termsTab(), { target: { value: 'a' } });
  await fireEvent.click(screen.getByRole('button', { name: 'Search' }));
  expect(cells(await screen.findByRole('region', { name: 'Rows of ALPHA' }))).toEqual(['1', 'NULL']);
  await pick('Settings', 'Show NULL');
  expect(last('save_setting')).toEqual({ key: 'mdb2sql.showNull', value: 'off' });
  expect(cells(screen.getByRole('region', { name: 'Rows of ALPHA' }))).toEqual(['1', '']);
});

test('Show NULL saved on: the grid starts showing NULL', async () => {
  window.__MDB2SQL_SETTINGS__ = { 'mdb2sql.lang': 'en', 'mdb2sql.showNull': 'on' };
  backend.get_table_data = (args) => page([{ ID: 1, NAME: null }], [1], args);
  await openApp(/rows 1 to 1 of 2/);
  expect([...dataGrid().querySelectorAll('td[data-c]')].map((td) => td.textContent)).toEqual(['1', 'NULL']);
});

// revisao 30/11: no Windows o texto copiado tem CRLF, como Python (o Qt converte) e Zig: celula da grade e o Log
test('copying on Windows ends lines with CRLF: a grid cell and the log', async () => {
  Object.defineProperty(navigator, 'userAgent', { configurable: true, get: () => 'Mozilla/5.0 (Windows NT 10.0; Win64; x64)' });
  try {
    backend.get_table_data = (args) => page([{ ID: 1, NAME: 'x\ny' }], [1], args);
    await openApp(/rows 1 to 1 of 2/);
    await fireEvent.click(cell(dataGrid(), 'x\ny'));
    await fireEvent.keyDown(dataGrid(), { key: 'c', ctrlKey: true });
    await waitFor(() => expect(clipboard).toEqual(['x\r\ny']));
    await fireEvent.keyDown(dataGrid(), { key: 'C', ctrlKey: true, shiftKey: true }); // sem Ctrl+Shift+C (dono 10/12)
    await pick('Edit', 'Copy row');
    await waitFor(() => expect(clipboard[1]).toBe('1\t"x\r\ny"'));
    await pick('Edit', 'Copy the whole log');
    await waitFor(() => expect(clipboard).toHaveLength(3));
    expect(clipboard[2]).toMatch(/\r\n/);
    expect(clipboard[2]).not.toMatch(/[^\r]\n/);
  } finally {
    delete navigator.userAgent;
  }
});

// ---------- Salvar ----------

// item 28: Salvar comeca na pasta do arquivo aberto ("(copy)" so quando a sugestao e o proprio arquivo lido); Salvar
// como, na ultima pasta em que salvou ou exportou; SQLite e Access: SQLite marcado; o tipo gravado e o da extensao
// digitada, senao o marcado; o banco inteiro vai pela exportacao com a frase das tabelas
test('Save: the folder, the suggested name, the selected type and the format of the typed name', async () => {
  backend.load_database = ({ dbPath }) => opened(dbPath, ['ALPHA', 'BETA'], { source: /\.sqlite$/.test(dbPath) ? 'SQLite' : 'DuckDB' });
  backend.save_dialog = () => ['D:\\x\\copia', 2];
  await openApp();
  await pick('File', 'Save');
  await waitFor(() => expect(last('export')).toBeTruthy());
  expect(last('save_dialog')).toMatchObject({ path: 'C:\\db\\t (copy).duckdb', selected: 1 });
  expect(last('export').request).toEqual({ scope: 'database', format: 'xlsx', path: 'D:\\x\\copia.xlsx' });
  expect(statusText()).toBe('Exported 1 table to D:\\x\\copia.xlsx');
  expect(calls).toContainEqual(['save_setting', { key: 'mdb2sql.lastSaveDir', value: 'D:\\x' }]);
  backend.save_dialog = () => null;
  await pick('File', 'Save as...');
  await waitFor(() => expect(count('save_dialog')).toBe(2));
  expect(last('save_dialog').path).toBe('D:\\x\\t.duckdb');
  await openPath('C:\\db\\s.sqlite');
  await waitFor(() => expect(statusText()).toBe('Loaded: s.sqlite (2 tables)'));
  await pick('File', 'Save');
  await waitFor(() => expect(count('save_dialog')).toBe(3));
  expect(last('save_dialog')).toMatchObject({ path: 'C:\\db\\s (copy).sqlite', selected: 0 });
  expect(count('export')).toBe(1);
});

// dono 28/12: inteiros que nao cabem no SQLite: nada foi gravado e a pergunta mostra cada coluna (5 no maximo) com o valor e
// o que seria gravado; Enter = o maior valor; a gravacao recomeca com a escolha; Cancelar, Esc e o X: erro na barra
const wideError = (n) => `[[wide.title]]\n${JSON.stringify(Array.from({ length: n }, (_, i) => ({ column: `T.C${i}`, count: 1, value: '18446744073709551615', limit: '9223372036854775807' })))}`;
test('integers beyond SQLite: Save asks largest value, text or cancel, and saves again with the choice', async () => {
  let columns = 1;
  backend.export = ({ request }) => {
    if (!request.wide) throw wideError(columns);
    return { count: 2 };
  };
  backend.save_dialog = () => ['C:\\out\\x.sqlite', 0];
  await openApp();
  const ask = dialog('ask');
  const text = () => ask.querySelector('p').textContent.split('\n');
  const save = async () => {
    await pick('File', 'Save');
    await waitFor(() => expect(ask.open && document.activeElement).toBe(askButtons()[0]));
  };
  const request = { scope: 'database', format: 'sqlite', path: 'C:\\out\\x.sqlite' };
  await save();
  expect([ask.querySelector('h2').textContent, ...text()]).toEqual([
    'Integer beyond the SQLite limit', 'SQLite holds integers of up to 64 bits. 1 value does not fit:', '', 'T.C0', '18446744073709551615\u00a0→\u00a09223372036854775807',
  ]);
  expect(askButtons().map((b) => [b.textContent, b.classList.contains('default'), b.style.width])).toEqual(
    ['Save the largest value', 'Save as text', 'Cancel'].map((label, i) => [label, i === 0, widest(['wide.limit', 'wide.text', 'common.cancel'])]),
  );
  expect([dialog('progress').open, last('export').request]).toEqual([false, request]);
  await fireEvent.click(askButtons()[0]);
  await waitFor(() => expect(statusText()).toBe('Exported 2 tables to C:\\out\\x.sqlite'));
  expect(last('export').request).toEqual({ ...request, wide: 'limit' });
  await save();
  await fireEvent.click(askButtons()[1]);
  await waitFor(() => expect(last('export').request).toEqual({ ...request, wide: 'text' }));
  await waitFor(() => expect(dialog('progress').open).toBe(false));
  columns = 7;
  const cancels = [() => fireEvent.click(askButtons()[2]), () => fireEvent(ask, new Event('cancel', { cancelable: true })), () => fireEvent.click(ask.querySelector('.dialog-x'))];
  for (const cancel of cancels) {
    await save();
    expect([text()[0], text().length, text().at(-1)]).toEqual(['SQLite holds integers of up to 64 bits. 7 values do not fit:', 13, 'and 2 more columns']);
    await cancel();
    await waitFor(() => expect(statusText()).toBe('Export cancelled: x.sqlite not written'));
    expect([ask.open, last('export').request, document.querySelector('.statusbar').classList.contains('error')]).toEqual([false, request, true]);
  }
  // com o Log aberto a barra continua no erro; o banco aberto e a tabela ficam
  expect((await logText()).match(/Export cancelled: x\.sqlite not written/g)).toHaveLength(3);
  expect([statusText(), document.querySelector('.statusbar').classList.contains('error'), names()]).toEqual(['Export cancelled: x.sqlite not written', true, ['ALPHA', 'BETA']]);
});

// dono 28/12: Cancelar nessa pergunta, quando a gravacao veio da pergunta de sair, nao sai; a pergunta de sair com a gravacao em
// andamento da lugar a ela (uma por vez)
test('integers beyond SQLite while exiting: Cancel does not exit, and it replaces the export-running question', async () => {
  await convertedApp();
  backend.save_dialog = () => ['C:\\out\\x.sqlite', 0];
  backend.export = hold('export');
  const title = (text) => waitFor(() => expect(dialog('ask').querySelector('h2')?.textContent).toBe(text));
  await key('q', { ctrlKey: true });
  await title('Database not saved');
  await fireEvent.click(askButtons()[0]);
  await waitFor(() => expect(held.export).toHaveLength(1));
  await key('q', { ctrlKey: true });
  await title('Export in progress');
  held.export[0].reject(wideError(1));
  await title('Integer beyond the SQLite limit');
  await fireEvent.click(askButtons()[2]);
  await title('Database not saved');
  expect([count('exit_app'), count('cancel_export'), count('export')]).toEqual([0, 0, 1]);
});

// padrao item 22: o Access convertido e salvo (SQLite ou DuckDB) fica lembrado pela chave do arquivo; abrir de novo o
// mesmo Access sem mudanca abre o salvo (a linha do Log diz o formato que o backend leu); mudou, converte de novo. Excel
// nao e lembrado. Salvo, sair nao pergunta mais
test('a saved Access conversion is remembered and reopened while neither file changed', async () => {
  const keys = { 'C:\\db\\x.accdb': 'c:\\db\\x.accdb|10|1', 'C:\\out\\x.sqlite': 'c:\\out\\x.sqlite|5|1' };
  backend.file_key = ({ path }) => keys[path] ?? null;
  backend.save_dialog = () => ['C:\\out\\x.sqlite', 0];
  await convertedApp();
  expect(last('save_dialog')).toBeUndefined();
  await pick('File', 'Save');
  await waitFor(() => expect(count('discard_converted')).toBe(1));
  expect(last('save_dialog')).toMatchObject({ path: 'C:\\db\\x.sqlite', selected: 0 });
  expect(last('export').request).toEqual({ scope: 'converted', format: 'sqlite', path: 'C:\\out\\x.sqlite' });
  expect(statusText()).toBe('Saved the converted file to C:\\out\\x.sqlite');
  const saved = { 'c:\\db\\x.accdb|10|1': { dest: 'C:\\out\\x.sqlite', destKey: 'c:\\out\\x.sqlite|5|1' } };
  expect(calls).toContainEqual(['save_setting', { key: 'mdb2sql.savedSqlite', value: JSON.stringify(saved) }]);
  await key('q', { ctrlKey: true });
  await waitFor(() => expect(count('exit_app')).toBe(1)); // salvo: sair nao pergunta
  // abrir de novo o mesmo Access: abre o salvo (o backend diz o formato que leu)
  backend.load_database = ({ dbPath, saved: file }) => opened(dbPath, ['ALPHA'], { source: file ? 'DuckDB' : 'Access ODBC', file: file ?? dbPath, converted: !file });
  await key('F5');
  await waitFor(() => expect(last('load_database')).toEqual({ dbPath: 'C:\\db\\x.accdb', saved: 'C:\\out\\x.sqlite', id: expect.any(Number) }));
  expect(await logText()).toMatch(/x\.accdb: opened the DuckDB saved from it \(C:\\out\\x\.sqlite\)/);
  await pick('View', 'Log');
  // um Access reaberto pelo .duckdb salvo continua com SQLite marcado ao salvar
  backend.save_dialog = () => null;
  await pick('File', 'Save');
  await waitFor(() => expect(count('save_dialog')).toBe(2));
  expect(last('save_dialog')).toMatchObject({ path: 'C:\\db\\x.sqlite', selected: 0 });
  // o salvo mudou: converte de novo
  keys['C:\\out\\x.sqlite'] = 'c:\\out\\x.sqlite|6|2';
  await key('F5');
  await waitFor(() => expect(count('load_database')).toBe(3));
  expect(last('load_database')).toEqual({ dbPath: 'C:\\db\\x.accdb', saved: null, id: expect.any(Number) });
  // Excel nao e lembrado
  await waitFor(() => expect(statusText()).toMatch(/^Loaded: x\.accdb/));
  backend.save_dialog = () => ['C:\\out\\x.xlsx', 2];
  const saves = calls.filter(([c, a]) => c === 'save_setting' && a.key === 'mdb2sql.savedSqlite').length;
  await pick('File', 'Save');
  await waitFor(() => expect(count('discard_converted')).toBe(2));
  // PR 32: salvar nao muda como o arquivo aberto foi lido; a barra continua dizendo que foi convertido
  expect([...document.querySelectorAll('footer .source')].at(-1).textContent).toBe('Opened via Access ODBC, converted to SQLite');
  expect(last('export').request).toEqual({ scope: 'database', format: 'xlsx', path: 'C:\\out\\x.xlsx' });
  expect(calls.filter(([c, a]) => c === 'save_setting' && a.key === 'mdb2sql.savedSqlite')).toHaveLength(saves);
});
