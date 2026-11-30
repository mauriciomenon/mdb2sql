// A tela do Tauri montada de verdade (jsdom + @testing-library/svelte), com um backend falso no lugar do invoke do
// Tauri: o comportamento, nao o texto do codigo (revisao do agy 30/11). Os testes de texto (ui.test.js) continuam.
import { fireEvent, render, screen, waitFor, within } from '@testing-library/svelte';
import { beforeEach, expect, test, vi } from 'vitest';

const ROW_ID = '\u0000rowid';
const calls = [];
let searchAnswer = null; // a pesquisa de termos espera ate o teste responder
const backend = {
  startup_path: () => 'C:\\db\\t.duckdb',
  display_warning: () => null,
  clean_stale: () => 0,
  file_key: () => null,
  save_setting: () => null,
  load_database: () => ({ tables: ['ALPHA', 'BETA'], rows: [2, 1], path: 'C:\\db\\t.duckdb', file: 't.duckdb', source: 'DuckDB', converted: false }),
  get_table_schema: () => [
    { name: 'ID', type: 'INTEGER', null: 'NO' },
    { name: 'NAME', type: 'VARCHAR', null: 'YES' },
  ],
  get_table_data: () => ({ rows: [{ ID: 1, NAME: 'a', [ROW_ID]: 1 }, { ID: 2, NAME: 'b', [ROW_ID]: 2 }], ids: [1, 2], marked: [], marked_ids: [] }),
  get_row_count: () => 2,
  search_terms: () => new Promise((resolve) => (searchAnswer = resolve)),
  terms_rows: () => ({ columns: [{ name: 'ID', type: 'INTEGER' }, { name: 'NAME', type: 'VARCHAR' }], rows: [{ ID: 1, NAME: 'a' }], total: 1 }),
  cancel_terms: () => null,
  'plugin:dialog|save': () => 'C:\\out\\t - Advanced Search.xlsx',
  export: () => ({ count: 1, sheets: 1 }),
};

vi.mock('@tauri-apps/api/core', () => ({
  invoke: vi.fn(async (cmd, args) => {
    calls.push([cmd, args]);
    return backend[cmd] ? backend[cmd](args) : null;
  }),
}));
vi.mock('@tauri-apps/api/event', () => ({ listen: vi.fn(async () => () => {}) }));
vi.mock('@tauri-apps/api/webview', () => ({ getCurrentWebview: () => ({ onDragDropEvent: async () => () => {} }) }));
vi.mock('@tauri-apps/api/window', () => ({
  getCurrentWindow: () => ({ setTitle: async () => {}, close: async () => {}, onCloseRequested: async () => () => {} }),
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

const last = (cmd) => calls.filter(([c]) => c === cmd).at(-1)?.[1];

async function openApp() {
  const { default: App } = await import('./App.svelte');
  render(App);
  await waitFor(() => expect(screen.getByText(/rows 1 to 2 of 2/)).toBeTruthy());
}

beforeEach(() => {
  calls.length = 0;
  searchAnswer = null;
  window.__MDB2SQL_SETTINGS__ = {};
});

test('the Data header sorts the whole table in the backend: ascending, descending, the table order', async () => {
  await openApp();
  const header = () => screen.getByRole('button', { name: /^NAME/ });
  await fireEvent.click(header());
  await waitFor(() => expect(last('get_table_data').sort).toEqual({ column: 'NAME', desc: false }));
  expect(last('get_table_data').offset).toBe(0);
  await fireEvent.click(header());
  await waitFor(() => expect(last('get_table_data').sort).toEqual({ column: 'NAME', desc: true }));
  await fireEvent.click(header());
  await waitFor(() => expect(last('get_table_data').sort).toBeNull());
});

test('Advanced Search: lines of the box, Enter on an option is OK, progress window with Cancel, Save writes Excel', async () => {
  await openApp();
  await fireEvent.click(screen.getByRole('tab', { name: 'Advanced Search' }));
  const box = screen.getByRole('textbox', { name: 'Advanced Search' });
  await fireEvent.input(box, { target: { value: 'a\n - \n\nb\na\n' } });
  expect(screen.getByText('5 input lines')).toBeTruthy(); // as linhas da caixa (BRIEF 22)

  // Preferencias: Enter numa opcao e OK (a escolha vale na proxima pesquisa)
  await fireEvent.click(screen.getByRole('button', { name: 'Preferences...' }));
  const prefs = screen.getByRole('dialog', { name: 'Preferences for this search' });
  const contains = within(prefs).getByRole('radio', { name: 'Contains' });
  await fireEvent.click(contains);
  await fireEvent.keyDown(contains, { key: 'Enter' });
  expect(prefs.open).toBe(false);

  // a pesquisa: a janela de progresso com Cancelar enquanto roda; Contem chegou ao backend
  await fireEvent.click(screen.getByRole('button', { name: 'Search' }));
  await waitFor(() => expect(last('search_terms')).toBeTruthy());
  // o backend limpa as linhas de novo com as mesmas Preferencias (terms.rs clean, revisao 30/11)
  expect(last('search_terms')).toMatchObject({ terms: ['a', 'b'], ignore: { blank: true, dash: true }, whole: false });
  const progress = document.querySelector('dialog.progress');
  expect(progress.open).toBe(true);
  await fireEvent.click(within(progress).getByRole('button', { name: 'Cancel' }));
  expect(calls.some(([c]) => c === 'cancel_terms')).toBe(true); // cancel_terms vai sem argumentos
  searchAnswer([{ ord: 0, table: 'ALPHA', count: 1 }]);
  await waitFor(() => expect(document.getElementById('terms-summary')?.textContent).toMatch(/1 of 2 terms found/)); // tambem na barra de status
  expect(progress.open).toBe(false);

  // Salvar: a caixa de salvar e a exportacao do relatorio em Excel
  await fireEvent.click(screen.getByRole('button', { name: 'Save' }));
  await waitFor(() => expect(last('export')).toBeTruthy());
  expect(last('plugin:dialog|save').options.defaultPath).toMatch(/t - Advanced Search\.xlsx$/);
  // revisao 1.4.1: o titulo da caixa como Python, Go e Zig (antes "Advanced Search report - Excel (.xlsx)")
  expect(last('plugin:dialog|save').options.title).toBe('Advanced Search report');
  expect(last('export').request).toMatchObject({ format: 'xlsx' });
});

// revisao 1.4.1: Sair (Ctrl+Q) com a janela de progresso da Pesquisa Avancada cancela a pesquisa e sai sem perguntar
// (antes perguntava "Exportacao em andamento" e mandava cancel_export)
test('Exit during the Advanced Search cancels the search and exits without asking', async () => {
  await openApp();
  await fireEvent.click(screen.getByRole('tab', { name: 'Advanced Search' }));
  await fireEvent.input(screen.getByRole('textbox', { name: 'Advanced Search' }), { target: { value: 'a' } });
  await fireEvent.click(screen.getByRole('button', { name: 'Search' }));
  await waitFor(() => expect(last('search_terms')).toBeTruthy());
  expect(document.querySelector('dialog.progress').open).toBe(true);
  await fireEvent.keyDown(window, { key: 'q', ctrlKey: true });
  await waitFor(() => expect(calls.some(([c]) => c === 'exit_app')).toBe(true));
  const order = calls.map(([c]) => c);
  expect(order.indexOf('cancel_terms')).toBeGreaterThan(-1);
  expect(order.indexOf('cancel_terms')).toBeLessThan(order.indexOf('exit_app'));
  expect(order).not.toContain('cancel_export');
  expect(document.querySelector('dialog.ask').open).toBeFalsy(); // nenhuma pergunta
  searchAnswer([]);
});

// revisao 1.4.1: a lista das pastas de sobras (mdb2sql.tempDirs) so e apagada quando existe
test('start: no leftover folders stored, nothing is cleared', async () => {
  await openApp();
  expect(last('clean_stale')).toEqual({ beside: [] });
  expect(calls.some(([c, a]) => c === 'save_setting' && a.key === 'mdb2sql.tempDirs')).toBe(false);
});

test('start: the stored leftover folders are cleaned and the list is cleared', async () => {
  window.__MDB2SQL_SETTINGS__ = { 'mdb2sql.tempDirs': JSON.stringify(['C:\\db\\mdb2sql']) };
  await openApp();
  expect(last('clean_stale')).toEqual({ beside: ['C:\\db\\mdb2sql'] });
  await waitFor(() => expect(calls).toContainEqual(['save_setting', { key: 'mdb2sql.tempDirs', value: null }]));
});

// revisao 1.4.1: aba SQL igual ao Python, sem Linhas na linha do Executar; a aba Dados continua com ele
test('SQL tab: no Rows selector on the Run line; the Data tab keeps it', async () => {
  await openApp();
  expect(screen.getByRole('combobox', { name: 'Rows' })).toBeTruthy();
  await fireEvent.click(screen.getByRole('tab', { name: 'SQL' }));
  expect(screen.getByRole('button', { name: 'Run' })).toBeTruthy();
  expect(screen.queryByRole('combobox', { name: 'Rows' })).toBeNull();
});

test('settings go to the backend file (save_setting), not to the WebView storage', async () => {
  await openApp();
  await waitFor(() => expect(calls.some(([c, a]) => c === 'save_setting' && a.key === 'mdb2sql.lastDir')).toBe(true));
  expect(localStorage.getItem('mdb2sql.lastDir')).toBeNull();
});
