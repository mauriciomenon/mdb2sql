// Layout das caixas num navegador de verdade (o Edge do sistema, sem download: vitest browser + playwright, so de
// desenvolvimento). As regras do dialog_check.py da sessao de capturas: nada fora da caixa, 20 px das 4 bordas (o X do
// app: 8; decisao 15 do PADRAO_DIALOGOS_141.md) e os botoes de uma linha do mesmo tamanho. O jsdom nao mede; o
// comportamento das caixas esta no app.spec.js
import { flushSync, mount, unmount } from 'svelte';
import { page, userEvent } from 'vitest/browser';
import { afterEach, expect, test, vi } from 'vitest';
import { translator } from './i18n.js';
import './app.css'; // o estilo comum, como no main.js (sem ele os botoes tinham a fonte e a altura do navegador)

const backend = {};
vi.mock('@tauri-apps/api/core', () => ({ invoke: async (cmd, args) => backend[cmd]?.(args) ?? null }));
vi.mock('@tauri-apps/api/event', () => ({ listen: async () => () => {} }));
vi.mock('@tauri-apps/api/webview', () => ({ getCurrentWebview: () => ({ onDragDropEvent: async () => () => {} }) }));
vi.mock('@tauri-apps/api/window', () => ({ getCurrentWindow: () => ({ setTitle: async () => {}, close: async () => {}, setTheme: async () => {} }) }));

let app = null;
let t;
const close = () => {
  if (app) unmount(app);
  app = null;
};
afterEach(close);

const frame = () => new Promise((resolve) => setTimeout(resolve, 50));
async function until(found) {
  for (let i = 0; i < 100 && !found(); i++) await frame();
  expect(found()).toBeTruthy();
  await frame(); // a largura igual dos botoes (sameSize) vem depois do showModal
}
// texto de um botao sem a marca, o atalho e a seta de submenu (como no app.spec.js)
const text = (el) => {
  const copy = el.cloneNode(true);
  copy.querySelectorAll('.check, kbd, .arrow').forEach((n) => n.remove());
  return copy.textContent.trim();
};
const press = (label, root = document) => {
  [...root.querySelectorAll('button')].find((b) => text(b) === label).click();
  flushSync(); // o menu ou a aba aparece ja
};
const key = (k, ctrlKey = false) => window.dispatchEvent(new KeyboardEvent('keydown', { key: k, ctrlKey, bubbles: true }));
// menu da barra e cada item do caminho (submenus incluidos)
function pick(top, ...path) {
  press(t(top), document.querySelector('[role="menubar"]'));
  for (const k of path) press(t(k), document.querySelector('.dropdown'));
}
const open = (cls) => document.querySelector(`dialog.${cls}[open]`);

async function openApp(lang, extra = {}) {
  // pesquisa em Esta tabela: a exportacao da tabela pesquisada pergunta inteira ou so as encontradas
  window.__MDB2SQL_SETTINGS__ = { 'mdb2sql.lang': lang, 'mdb2sql.searchScope': 'table' };
  t = translator(lang);
  Object.assign(backend, {
    startup_path: () => 'C:\\db\\t.duckdb',
    load_database: ({ dbPath }) => ({ tables: ['ALPHA'], path: dbPath, file: dbPath, source: 'DuckDB', converted: false, beside: null }),
    get_table_schema: () => [{ name: 'ID', type: 'INTEGER', null: 'NO' }, { name: 'NAME', type: 'VARCHAR', null: 'YES' }],
    get_table_data: () => ({ rows: [{ ID: 1, NAME: 'a' }], ids: [1], marked: [], marked_ids: [] }),
    get_row_count: ({ search }) => (search ? 1234567 : 2345678),
    'plugin:dialog|save': ({ options }) => `C:\\out\\${options.defaultPath.split('\\').pop()}`,
    export: () => new Promise(() => {}), // a exportacao fica em curso: o progresso e a pergunta ao sair
    about: () => ({ version: '1.5.1', build: 'commit 0123456789abcdef0123456789abcdef01234567 - 2026-12-01', runtime: 'Rust 1.91.0, Tauri 2.9.0, Svelte 5.0.0, WebView2 142.0', tools: 'SQLite 3.50.4, DuckDB 1.4.3, mdbtools 1.0.1', author: 'Mauricio Menon', links: [['GitHub', 'https://github.com/'], ['GitLab', 'https://gitlab.com/']] }),
    ...extra,
  });
  const { default: App } = await import('./App.svelte');
  app = mount(App, { target: document.body });
  await until(() => document.querySelector('td[data-c]'));
}

// o que o dialog_check.py acusa numa caixa aberta (vazio = tudo certo)
function problems(box) {
  const b = box.getBoundingClientRect();
  const found = [];
  for (const el of box.querySelectorAll('h2, p, label, legend, input, button, a, progress, .column-list')) {
    const r = el.getBoundingClientRect();
    if (!r.width || !r.height || !el.checkVisibility({ visibilityProperty: true }) || el.closest('.column-list') !== el && el.closest('.column-list')) continue;
    const name = `${el.tagName} "${text(el).slice(0, 30)}"`;
    if (r.left < b.left - 1 || r.top < b.top - 1 || r.right > b.right + 1 || r.bottom > b.bottom + 1) found.push(`FORA DA CAIXA: ${name}`);
    const gap = Math.min(r.left - b.left, r.top - b.top, b.right - r.right, b.bottom - r.bottom);
    if (gap < (el.classList.contains('dialog-x') ? 8 : 20) - 1) found.push(`COLADO NA BORDA: ${name} a ${Math.round(gap)} px`);
  }
  const rows = Object.groupBy([...box.querySelectorAll('.actions button')], (el) => Math.round(el.getBoundingClientRect().top / 4));
  for (const row of Object.values(rows)) {
    const sizes = row.map((el) => `${Math.round(el.getBoundingClientRect().width)}x${Math.round(el.getBoundingClientRect().height)}`);
    if (new Set(sizes).size > 1) found.push(`BOTOES DIFERENTES: ${sizes.join(', ')}`);
    // decisao 1: 29 px, a altura da barra de cima
    const tall = row.map((el) => el.getBoundingClientRect().height).find((h) => Math.abs(h - 29) > 0.5);
    if (tall) found.push(`ALTURA ${tall} px (29)`);
  }
  return found;
}

// a pergunta de exportar com 1.234.567 linhas encontradas (o caso do dono): na janela de 1280 e na de 720 px
test('the export question fits in the 3 languages with 1,234,567 rows found, also at 720 px', async () => {
  for (const lang of ['en', 'pt-BR', 'es']) {
    for (const width of [1280, 720]) {
      await page.viewport(width, 800);
      await openApp(lang);
      const search = document.querySelector(`input[aria-label="${t('search.label')}"]`);
      search.value = '7';
      search.dispatchEvent(new Event('input', { bubbles: true }));
      pick('menu.file', 'file.export', 'export.table', 'format.csv');
      await until(() => open('ask'));
      expect(problems(open('ask')), `${lang} ${width}`).toEqual([]);
      close();
    }
  }
});

// a aba Pesquisa Avancada cabe na janela de 1280 x 800 (a pagina: 1264 x 761) e na de 720 (704), sem rolar: a
// caixa "Nao encontrados" e o Copiar dela dentro da area visivel
test('the Advanced Search tab fits the window: the not-found box and its Copy stay visible', async () => {
  for (const width of [1264, 704]) {
    await page.viewport(width, 761);
    await openApp('en', { search_terms: () => [{ ord: 0, table: 'ALPHA', count: 1 }], terms_rows: () => ({ columns: [{ name: 'ID', type: 'INTEGER' }], rows: [{ ID: 1 }], total: 1 }) });
    press(t('tabs.terms'), document.querySelector('[role="tablist"]'));
    const terms = document.getElementById('terms-text');
    terms.value = 'a\nb';
    terms.dispatchEvent(new Event('input', { bubbles: true }));
    flushSync(); // o Pesquisar fica habilitado
    press(t('terms.search'), document.querySelector('.terms-bar'));
    await until(() => document.querySelector('.terms-grid'));
    const tab = document.querySelector('.terms-tab').getBoundingClientRect();
    const bottoms = ['.not-found textarea', '.not-found button'].map((sel) => document.querySelector(sel).getBoundingClientRect().bottom);
    expect(bottoms.filter((b) => b > Math.min(tab.bottom, innerHeight) + 0.5), `${width}`).toEqual([]);
    // as acoes da aba com a mesma largura, dentro da aba (sem rolagem de lado): na de 720 o que nao cabe desce
    const tabEl = document.querySelector('.terms-tab');
    const sizes = [...document.querySelectorAll('.terms-actions button')].map((b) => Math.round(b.getBoundingClientRect().width));
    expect([new Set(sizes).size, tabEl.scrollWidth - tabEl.clientWidth], `${width}: ${sizes}`).toEqual([1, 0]);
    close();
  }
});

// grupos colados (escopo, tabelas achadas): o anel do foco pelo teclado fica dentro do item, com o fio da cor do fundo
// por dentro (aparece sobre o escolhido)
test('the keyboard focus ring of a glued group item stays whole inside it, also on the chosen one', async () => {
  await openApp('en', { search_all_tables: () => [{ table: 'ALPHA', count: 3 }] });
  const ring = (s = getComputedStyle(document.activeElement)) => [document.activeElement.matches(':focus-visible'), s.outlineOffset, s.boxShadow.includes('inset')];
  const search = document.querySelector(`input[aria-label="${t('search.label')}"]`);
  search.focus();
  await userEvent.keyboard('{Tab}'); // Esta tabela, a escolhida
  expect(ring()).toEqual([true, '-2px', true]);
  await userEvent.keyboard('{Tab}{Enter}'); // Todas as tabelas: a lista das achadas
  search.value = 'a';
  search.dispatchEvent(new Event('input', { bubbles: true }));
  await until(() => document.querySelector('.found button'));
  document.querySelector('.found button').focus(); // o teclado ja foi usado: o foco continua visivel
  expect(ring()).toEqual([true, '-2px', true]);
});

// as outras caixas: sair com o convertido, exportacao em curso e o progresso, as duas Preferencias, Sobre e Colunas
test('every other dialog keeps 20 px from its borders and same-size buttons in a row', async () => {
  await page.viewport(1280, 800);
  const seen = {};
  const check = async (name, cls) => {
    await until(() => open(cls));
    seen[name] = problems(open(cls));
  };
  // 67 colunas de 6 letras largas (como as do DB3): a lista rola e o contador e o mais longo
  const schema = () => Array.from({ length: 67 }, (_, i) => ({ name: `HWNM${String.fromCharCode(65 + (i % 26), 65 + Math.floor(i / 26))}`, type: 'VARCHAR', null: 'YES' }));
  await openApp('en', { get_table_schema: schema, startup_path: () => 'C:\\db\\x.accdb', load_database: ({ dbPath }) => ({ tables: ['ALPHA'], path: dbPath, file: dbPath, source: 'ODBC → SQLite', converted: true, beside: null }) });
  key('q', true);
  await check('exit', 'ask');
  press(t('common.back'), open('ask'));
  pick('menu.settings', 'settings.preferences');
  await check('preferences, General', 'prefs');
  press(t('tabs.terms'), open('prefs'));
  await check('preferences, Advanced Search', 'prefs');
  press(t('common.cancel'), open('prefs').querySelector('.actions'));
  pick('menu.help', 'help.about');
  await check('about', 'about');
  open('about').close();
  press(t('columns.button'));
  await check('columns', 'columns');
  await page.viewport(704, 761); // a pagina da janela de 720 x 800: a linha de botoes e os nomes inteiros, sem quebrar
  await check('columns at 720', 'columns');
  seen['column names'] = [...open('columns').querySelectorAll('.column-list span')].filter((s) => s.getClientRects().length > 1 || s.offsetHeight > 22).map(text);
  await page.viewport(1280, 800);
  open('columns').close();
  press(t('tabs.terms'), document.querySelector('[role="tablist"]'));
  press(t('terms.preferences'));
  await check('preferences of this search', 'prefs');
  open('prefs').close();
  pick('menu.file', 'file.export', 'export.table', 'format.csv');
  await check('progress', 'progress');
  key('q', true);
  await check('export running', 'ask');
  expect(seen).toEqual(Object.fromEntries(Object.keys(seen).map((k) => [k, []])));
});
