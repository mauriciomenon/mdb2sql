// Layout das caixas num navegador de verdade (o Edge do sistema, sem download: vitest browser + playwright, so de
// desenvolvimento). As regras do dialog_check.py da sessao de capturas: nada fora da caixa, 20 px das 4 bordas (o X do
// app: 8; decisao 15 do PADRAO_DIALOGOS_141.md) e os botoes de uma linha do mesmo tamanho. O jsdom nao mede; o
// comportamento das caixas esta no app.spec.js
import { flushSync, mount, unmount } from 'svelte';
import { cdp, page, userEvent } from 'vitest/browser';
import { afterEach, expect, test, vi } from 'vitest';
import { translator } from './i18n.js';
import { widestText } from './grid.js';
import './app.css'; // o estilo comum, como no main.js (sem ele os botoes tinham a fonte e a altura do navegador)

const backend = {};
const invoke = async (cmd, args) => {
  const answer = (await backend[cmd]?.(args)) ?? null;
  if (cmd === 'terms_rows') answer.ids ??= answer.rows.map((_, i) => i + 1); // a identidade das linhas, quando o teste nao a diz
  return answer;
};
vi.mock('@tauri-apps/api/core', () => ({ invoke: (cmd, args) => invoke(cmd, args) }));
// os eventos do backend guardados para o teste chama-los (o andamento da pesquisa, dono 17/12)
vi.mock('@tauri-apps/api/event', () => ({ listen: async (name, cb) => (((globalThis.__events ??= {})[name] = cb), () => {}) }));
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
  // pesquisa em Tabela atual: a exportacao da tabela pesquisada pergunta inteira ou so as encontradas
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
    about: () => ({ version: '1.5.11', build: 'commit 0123456789abcdef0123456789abcdef01234567', runtime: 'Rust 1.91.0, Tauri 2.9.0, Svelte 5.0.0, WebView2 142.0', tools: 'SQLite 3.50.4, DuckDB 1.4.3, mdbtools 1.0.1', author: 'Mauricio Menon', links: [['GitHub', 'https://github.com/'], ['GitLab', 'https://gitlab.com/']] }),
    ...extra,
  });
  const { default: App } = await import('./App.svelte');
  app = mount(App, { target: document.body });
  await until(() => document.querySelector('td[data-c]'));
}

// dono 16/12 (pedido 108, opcao 1 do questionario): a faixa de titulo de uma janela; o que ela acusa (vazio = certo):
// 32 px com a linha de baixo, de borda a borda, no fundo da janela, a linha de 1 px na cor da borda da caixa; o titulo a
// 20 px da esquerda e o X (8 a 11 px da direita) no meio da faixa; a 1a linha do corpo 16 px abaixo da linha. Dono 16/12
// 16h30: as duas perguntas ao sair tambem com a faixa ("e evidente que tem que ser com a barra"; sem ela foi engano), a
// frase numa linha so
const STRIP = { height: 32, title: 20, body: 16 };
// dono 16/12 (spec_x_prefs, a amostra aprovada: questionario 108, opcao 1): o X de toda caixa propria e o ✕ (U+2715) na
// letra do texto, no tom apagado; a tinta 10 px antes da borda de dentro da direita e com o meio 16 px abaixo da borda de
// cima (o meio da faixa); o clique com 24 x 24 px no minimo, sem cobrir o titulo. A tinta medida nos pixels, como o
// medir_caixa.py mede as capturas (a da amostra: 11 x 10 px)
const X = { glyph: '✕', ink: '11x10', right: 10, middle: 16, hit: 24 };
const INK = 24; // o que difere mais que isto do fundo e tinta (o medir_caixa.py); a borda, ate 2
const X_AREA = [45, 9]; // o X fica entre 45 e 9 px da borda da direita (fora do canto de 8 px) e nos 32 px de cima

// a tinta do X numa foto da caixa: a coluna da borda da direita e a linha da borda de cima (a cor da borda da caixa) e o
// que difere do fundo perto do X; rect na pagina, para as regras de margem
async function xInk(box) {
  const shot = new Image();
  shot.src = `data:image/png;base64,${await page.screenshot({ element: box, save: false })}`;
  await shot.decode();
  const ctx = new OffscreenCanvas(shot.width, shot.height).getContext('2d');
  ctx.drawImage(shot, 0, 0);
  const { data, width, height } = ctx.getImageData(0, 0, shot.width, shot.height);
  const at = (x, y) => [...data.subarray(4 * (y * width + x), 4 * (y * width + x) + 3)];
  const near = (c, ref, tol) => c.every((v, i) => Math.abs(v - ref[i]) <= tol);
  const edge = getComputedStyle(box).borderTopColor.match(/\d+/g).map(Number);
  const right = [...Array(width).keys()].findLast((x) => near(at(x, X.middle), edge, 2));
  const [from, to] = X_AREA.map((d) => right - d);
  const top = [...Array(height).keys()].find((y) => near(at(from - 15, y), edge, 2));
  const bg = at(from, top + X.middle);
  const ink = [];
  for (let y = top + 1; y < top + STRIP.height; y++) for (let x = from; x < to; x++) if (!near(at(x, y), bg, INK)) ink.push([x, y]);
  const [x0, x1, y0, y1] = [Math.min(...ink.map(([x]) => x)), Math.max(...ink.map(([x]) => x)), Math.min(...ink.map(([, y]) => y)), Math.max(...ink.map(([, y]) => y))];
  const b = box.getBoundingClientRect();
  return {
    // a caixa centrada fica numa fracao de px na horizontal: o texto vai a fracao (o Edge posiciona a letra em subpixel)
    // e a borda nao, entao a tinta passa 1 px a mais da borda; numa posicao inteira, a medida exata
    whole: b.left % 1 === 0,
    size: `${x1 - x0 + 1}x${y1 - y0 + 1}`, right: right - x1 - 1, middle: (y0 + y1 + 1) / 2 - top,
    rect: { left: b.right - (right + 1 - x0), right: b.right - (right - x1), top: b.top + y0 - top, bottom: b.top + y1 + 1 - top },
  };
}

// o X: o glifo da amostra, na letra do texto e no tom apagado (o de .actions), no lugar dela; o clique com 24 x 24 px
// no minimo e sem cobrir o titulo ao lado
function xLook(box, xEl, ink) {
  if (!xEl) return {};
  const look = getComputedStyle(xEl);
  const hit = xEl.getBoundingClientRect();
  const range = document.createRange();
  range.selectNodeContents(box.querySelector('h2'));
  const covers = [...range.getClientRects()].some((r) => r.left < hit.right && r.right > hit.left && r.top < hit.bottom && r.bottom > hit.top);
  return {
    'X SEM O ✕ DA LETRA DO TEXTO NO TOM APAGADO': xEl.textContent === X.glyph && look.fontSize === getComputedStyle(document.body).fontSize && look.color === getComputedStyle(box.querySelector('.actions')).color,
    [`X ${ink.size}, ${ink.right} PX DA DIREITA, MEIO A ${ink.middle} PX DO ALTO`]: ink.size === X.ink && ink.right - X.right <= (ink.whole ? 0 : 1) && ink.right >= X.right && ink.middle === X.middle,
    'X COM CLIQUE MENOR QUE 24 X 24': hit.width >= X.hit && hit.height >= X.hit,
    'X COBRE O TEXTO': !covers,
  };
}

async function strip(box, ink = undefined) {
  const b = box.getBoundingClientRect();
  const title = box.querySelector('h2');
  const xEl = box.querySelector('.dialog-x');
  const hit = xEl?.getBoundingClientRect();
  ink ??= xEl && (await xInk(box));
  const x = ink?.rect; // o X desenhado (a tinta), nao a area de clique; 1 px a mais com a caixa numa fracao (xInk)
  const nearRight = (gap) => gap >= 8 && gap <= 11 + (ink.whole ? 0 : 1);
  // o X por cima de tudo: o clique no meio dele chega nele (o titulo do Sobre, na faixa por cima, o cobria)
  const onTop = !hit || document.elementFromPoint((hit.left + hit.right) / 2, (hit.top + hit.bottom) / 2)?.closest('.dialog-x') === xEl;
  // as perguntas ao sair: a frase numa linha so (a caixa de 580 px, dono 13/12)
  const exit = box.matches('.exit') ? { 'SAIR: FRASE EM 2 LINHAS': box.querySelector('p').getBoundingClientRect().height < 25 } : {};
  const fails = (checks) => Object.entries({ ...checks, ...exit, ...xLook(box, xEl, ink) }).filter(([, ok]) => !ok).map(([name]) => name);
  const s = title.getBoundingClientRect();
  const look = getComputedStyle(title);
  const range = document.createRange();
  range.selectNodeContents(title);
  const text = range.getBoundingClientRect();
  const line = s.bottom - 1;
  const middle = (r) => r.top >= s.top && r.bottom <= line && Math.abs(r.top + r.bottom - s.top - line) <= 2;
  const shown = [...box.querySelectorAll('p, label, legend, input, button, progress, img, table, a')].filter((el) => el !== title && !el.classList.contains('dialog-x') && el.getBoundingClientRect().height && el.checkVisibility({ visibilityProperty: true }));
  const body = Math.min(...shown.map((el) => el.getBoundingClientRect().top));
  return fails({
    'FAIXA SEM 32 PX DE BORDA A BORDA': Math.round(s.height) === STRIP.height && Math.round(s.top - b.top) === 1 && Math.round(b.width - s.width) === 2,
    'FAIXA SEM O FUNDO DA JANELA': look.backgroundColor === getComputedStyle(document.body).backgroundColor,
    'FAIXA SEM A LINHA DE BAIXO': look.borderBottom === `1px solid ${getComputedStyle(box).borderTopColor}`,
    'TITULO FORA DOS 20 PX DA ESQUERDA': Math.round(text.left - s.left) === STRIP.title,
    'TITULO FORA DO MEIO DA FAIXA': middle(text),
    'X FORA DA FAIXA': !x || (middle(x) && nearRight(b.right - x.right)),
    'X COBERTO': onTop,
    [`CORPO A ${Math.round(body - s.bottom)} PX DA LINHA`]: Math.round(body - s.bottom) === STRIP.body,
  });
}

// o que o dialog_check.py acusa numa caixa aberta (vazio = tudo certo); a faixa de titulo (pedido 108) por strip; o X
// pela tinta dele (spec_x_prefs: o clique passa da tinta ate 2 px da borda, sem nada desenhado)
async function problems(box) {
  const b = box.getBoundingClientRect();
  const found = [];
  const title = box.querySelector('h2');
  const bar = title?.checkVisibility(); // o titulo e o X na faixa: a margem deles e a da faixa (strip)
  const ink = box.querySelector('.dialog-x') && (await xInk(box));
  for (const el of box.querySelectorAll('h2, p, label, legend, input, button, a, progress, .column-list')) {
    const r = el.classList.contains('dialog-x') ? ink.rect : el.getBoundingClientRect();
    if (!r.width || !r.height || !el.checkVisibility({ visibilityProperty: true }) || el.closest('.column-list') !== el && el.closest('.column-list')) continue;
    if (bar && (el === title || el.classList.contains('dialog-x'))) continue;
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
  return [...found, ...(await strip(box, ink))];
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
      expect(await problems(open('ask')), `${lang} ${width}`).toEqual([]);
      close();
    }
  }
});

// dono 28/12: a pergunta dos inteiros que nao cabem no SQLite com os maiores valores de 128 bits: cada valor e o seu limite
// numa linha so, como o texto os separa
test('the question of the integers beyond SQLite fits in the 3 languages, each value on one line, also at 720 px', async () => {
  const wide = (value, limit) => ({ column: 'medidores.acumulado', count: 1234567, value, limit });
  const columns = [wide('-170141183460469231731687303715884105728', '-9223372036854775808'), ...Array(6).fill(wide('340282366920938463463374607431768211455', '9223372036854775807'))];
  const refuse = () => { throw `[[wide.title]]\n${JSON.stringify(columns)}`; };
  for (const lang of ['en', 'pt-BR', 'es']) {
    for (const width of [1280, 720]) {
      await page.viewport(width, 800);
      await openApp(lang, { save_dialog: () => ['C:\\out\\x.sqlite', 0], export: refuse });
      pick('menu.file', 'file.save');
      await until(() => open('ask'));
      const p = open('ask').querySelector('p');
      const lines = Math.round(p.getBoundingClientRect().height / parseFloat(getComputedStyle(p).lineHeight));
      expect([await problems(open('ask')), lines, document.activeElement.textContent], `${lang} ${width}`).toEqual([[], 13, t('wide.limit')]);
      close();
    }
  }
});

// a aba Pesquisa Avancada cabe na janela de 1280 x 800 (a pagina: 1264 x 761) sem rolar: a caixa "Nao encontrados" e o
// Copiar dela dentro da area visivel. 1.5.11: na de 720 (704) Nova pesquisa | No resultado e o Voltar poem os botoes em 2
// linhas e a aba rola, so na vertical, como o Python e o C++ nessa largura; so com as 3 caixas ja no minimo de 80 px, e o
// Copiar aparece inteiro no fim da rolagem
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
    const tabEl = document.querySelector('.terms-tab');
    const heights = ['.terms-box', '.terms-found', '.not-found textarea'].map((sel) => document.querySelector(sel).getBoundingClientRect().height);
    const scrolls = tabEl.scrollHeight > tabEl.clientHeight;
    expect([scrolls, scrolls && heights.some((h) => h > 80)], `${width}: ${heights}`).toEqual([width === 704, false]);
    tabEl.scrollTop = tabEl.scrollHeight; // a 1264 nao ha o que rolar
    const tab = tabEl.getBoundingClientRect();
    const bottoms = ['.not-found textarea', '.not-found button'].map((sel) => document.querySelector(sel).getBoundingClientRect().bottom);
    expect(bottoms.filter((b) => b > Math.min(tab.bottom, innerHeight) + 0.5), `${width}`).toEqual([]);
    // as acoes da aba com a mesma largura, dentro da aba (sem rolagem de lado): na de 720 o que nao cabe desce
    const sizes = [...document.querySelectorAll('.terms-actions button')].map((b) => Math.round(b.getBoundingClientRect().width));
    expect([new Set(sizes).size, tabEl.scrollWidth - tabEl.clientWidth], `${width}: ${sizes}`).toEqual([1, 0]);
    close();
  }
});

// 1.5.11: as etapas no topo da caixa dos termos, as medidas do Python (terms_tab.py TermsStepsBar): dentro da borda, 24 px
// cada e a linha de baixo, ate metade da caixa (dai em diante rolam), o × de 18 px a 12 da direita, tambem com a barra de
// rolagem; a caixa nao muda de tamanho e o texto e a dica comecam embaixo delas; a dica some sem altura para ela
test('Advanced Search in steps: 24 px strips inside the terms box, half of it at most, the text under them', async () => {
  const seen = {};
  for (const width of [1264, 704]) {
    await page.viewport(width, 761);
    await openApp('pt-BR', { search_terms: ({ before = [] }) => [{ ord: before.length, table: 'ALPHA', count: 1 }], terms_rows: () => ({ columns: [{ name: 'ID', type: 'INTEGER' }], rows: [{ ID: 1 }], total: 1 }) });
    press(t('tabs.terms'), document.querySelector('[role="tablist"]'));
    const terms = document.getElementById('terms-text');
    const bar = document.querySelector('.terms-bar');
    const rect = (el) => el.getBoundingClientRect();
    const search = async (text) => {
      terms.value = text;
      terms.dispatchEvent(new Event('input', { bubbles: true }));
      flushSync();
      press(t('terms.search'), bar);
      await until(() => !open('progress') && !terms.value === (document.querySelectorAll('.terms-step').length > 0));
    };
    await search('a');
    const before = rect(terms);
    press(t('terms.inResults'), bar);
    await frame();
    const measure = () => {
      const [box, steps] = [terms, document.querySelector('.terms-steps')].map(rect);
      const rows = [...document.querySelectorAll('.terms-step')].map(rect);
      const close = [...document.querySelectorAll('.step-remove')].map(rect);
      const rules = document.querySelector('.terms-rules');
      return {
        steps: [steps.left - box.left, steps.top - box.top, box.right - steps.right, Math.round(steps.height)], half: Math.round((box.height - 2) / 2),
        rows: [...new Set(rows.map((r) => r.height))], close: close.map((r, i) => [r.width, r.height, box.right - 1 - r.right, r.top - rows[i].top]),
        text: Math.round(terms.clientTop - steps.height), rules: [getComputedStyle(rules).visibility, rules.clientTop === terms.clientTop], same: [box.height - before.height, box.width - before.width],
      };
    };
    seen[`${width} 1`] = measure();
    await search('b'), await search('c');
    seen[`${width} 3`] = measure();
    const line = [...bar.children].map(rect);
    seen[`${width} bar`] = [new Set(line.slice(1).map((r) => r.height)).size, line[1].height, line.some((r) => r.right > rect(bar).right + 0.5 || r.width < 1), line[0].width >= 160];
    close();
  }
  const x = [18, 18, 12, 3];
  const strip = (height, half, count, rules) => ({ steps: [1, 1, 1, height], half, rows: [24], close: Array(count).fill(x), text: 1, rules: [rules, true], same: [0, 0] });
  const [wide, narrow] = [seen['1264 3'].half, seen['704 3'].half];
  expect([wide < 73, narrow]).toEqual([true, 39]); // 3 faixas (73 px) passam da metade nas duas; a caixa de 80 px a 704
  expect(seen).toEqual({
    '1264 1': strip(25, wide, 1, 'visible'), '1264 3': strip(wide, wide, 3, 'hidden'), '1264 bar': [1, 29, false, true],
    '704 1': strip(25, narrow, 1, 'hidden'), '704 3': strip(narrow, narrow, 3, 'hidden'), '704 bar': [1, 29, false, true],
  });
});

// grupos colados (escopo, tabelas achadas): o anel do foco pelo teclado fica dentro do item, com o fio da cor do fundo
// por dentro (aparece sobre o escolhido)
test('the keyboard focus ring of a glued group item stays whole inside it, also on the chosen one', async () => {
  await openApp('en', { search_all_tables: () => [{ table: 'ALPHA', count: 3 }] });
  const ring = (s = getComputedStyle(document.activeElement)) => [document.activeElement.matches(':focus-visible'), s.outlineOffset, s.boxShadow.includes('inset')];
  const search = document.querySelector(`input[aria-label="${t('search.label')}"]`);
  search.focus();
  await userEvent.keyboard('{Tab}'); // Tabela atual, a escolhida
  expect(ring()).toEqual([true, '-2px', true]);
  await userEvent.keyboard('{Tab}{Enter}'); // Todas as tabelas: a lista das achadas
  search.value = 'a';
  search.dispatchEvent(new Event('input', { bubbles: true }));
  await until(() => document.querySelector('.found button'));
  document.querySelector('.found button').focus(); // o teclado ja foi usado: o foco continua visivel
  expect(ring()).toEqual([true, '-2px', true]);
});

// as outras caixas: sair com o convertido, exportacao em curso e o progresso, as duas Preferencias, Sobre e Colunas
// dono 13/12: pesquisa, achou e nao achou dividem a aba em partes iguais, 80 px no minimo cada
test('the 3 boxes of the Advanced Search have the same height, 80 px at least', async () => {
  await page.viewport(1280, 800);
  await openApp('en');
  press(t('tabs.terms'), document.querySelector('[role="tablist"]'));
  await frame();
  const h = ['.terms-tab > .terms-box', '.terms-found', '.not-found textarea'].map((s) => Math.round(document.querySelector(s).getBoundingClientRect().height)); // a caixa dos termos com as regras dela (dono 16/12)
  expect([Math.max(...h) - Math.min(...h) <= 1, Math.min(...h) >= 80]).toEqual([true, true]);
  // dono 13/12: antes de pesquisar a lista e a grade aparecem vazias; dono 17/12: as duas numa moldura so, a borda da
  // caixa dos termos e dos nao encontrados (#8690a0, 4 px nos cantos), e a linha tenue (--border) entre elas
  const frames = ['.terms-found .found', '.terms-found .grid-frame'].map((s) => document.querySelector(s));
  const edge = (s) => getComputedStyle(document.querySelector(s)); const border = (st) => [st.borderTopWidth, st.borderTopColor, st.borderTopLeftRadius];
  expect([['.terms-found', '#terms-text', '.not-found textarea'].map((s) => border(edge(s))), frames.map((f) => f && [getComputedStyle(f).borderTopWidth, Math.round(f.getBoundingClientRect().height) === h[1] - 2]), [getComputedStyle(frames[0]).borderRightWidth, getComputedStyle(frames[0]).borderRightColor]]).toEqual([Array(3).fill(['1px', 'rgb(134, 144, 160)', '4px']), [['0px', true], ['0px', true]], ['1px', 'rgb(213, 217, 224)']]);
  const [list, grid] = frames.map((f) => f.getBoundingClientRect()); // a lista com 220 px (com a linha), a grade colada nela
  expect([Math.round(list.width), Math.round(grid.left - list.right), document.getElementById('terms-summary').textContent]).toEqual([220, 0, 'Found (0)']);
  // a lista de tabelas com 262 px a 16 px da borda e o conteudo 16 px depois, as 4 (1.5.3; aqui eram 24)
  const [nav, terms] = ['nav .table-list', '#terms-text'].map((s) => document.querySelector(s).getBoundingClientRect());
  expect([nav.left, nav.width, terms.left - nav.right].map(Math.round)).toEqual([16, 262, 16]);
  const nf = document.querySelector('.not-found textarea'); // vazia: nao e entrada, como os encontrados (dono 13/12)
  expect([getComputedStyle(nf).pointerEvents, nf.tabIndex]).toEqual(['none', -1]);
  // o resumo e o "mostrando" ja ocupam a linha (a caixa nao anda com o resultado); titulos em texto normal, como as outras 3
  const lines = ['#terms-summary', '.terms-result p.table-info'].map((s) => Math.round(document.querySelector(s)?.getBoundingClientRect().height ?? 0) > 10);
  expect([lines, ['terms-summary', 'not-found-title'].map((id) => getComputedStyle(document.getElementById(id)).fontWeight)]).toEqual([[true, true], ['400', '400']]);
  // dono 14/12: a linha embaixo da grade na cor do texto, como a linha do modo, Python e Zig (era a apagada)
  expect(getComputedStyle(document.querySelector('.terms-result p.table-info')).color).toBe(getComputedStyle(document.body).color);
});

// dono 16/12 (pedido 102): a linha do rotulo da Pesquisa Avancada numa linha so na janela de 1280, a ajuda e o ? na ponta
// direita, no tom apagado; na de 720 a ajuda e o ? descem inteiros para a linha de baixo (nada cortado, nada rola de
// lado); as regras da caixa vazia ficam dentro dela e o clique nelas chega a caixa; "Como a pesquisa compara" segue as
// regras das caixas (20 px, o Fechar de 29 px) e o Esc fecha, nos 3 idiomas
test('the Advanced Search label line, the rules of the empty box and How the search compares, at 1280 and 720 px', async () => {
  const seen = {};
  for (const lang of ['en', 'pt-BR', 'es']) {
    for (const width of [1264, 704]) {
      await page.viewport(width, 761);
      await openApp(lang);
      press(t('tabs.terms'), document.querySelector('[role="tablist"]'));
      await frame();
      const [head, pair, help, how, box, rule, circle] = ['.terms-head', '.terms-head .scope', '.terms-help', '.terms-how', '.terms-box', '.terms-rule', '.terms-how svg'].map((s) => document.querySelector(s).getBoundingClientRect());
      const tab = document.querySelector('.terms-tab');
      const muted = ['.terms-help', '.terms-rules'].map((s) => getComputedStyle(document.querySelector(s)).color);
      const hit = document.elementFromPoint(rule.left + 10, rule.top + 10) === document.getElementById('terms-text');
      // dono 29/12: a linha comeca no par, na esquerda da caixa; o ? num circulo da altura da linha do texto (dono 16/12 14h)
      const boxed = [Math.round(pair.height), Math.round(pair.left - box.left), Math.round(circle.width), Math.round(circle.height), getComputedStyle(document.querySelector('.terms-rule')).borderTopColor]; // dono 17/12: sem moldura em cada modo
      // dono 16/12 14h10: os dois modos lado a lado, da mesma largura, o escolhido (Exato) a esquerda, as colunas dos
      // exemplos alinhadas em cada um, tudo no peso normal. Dono 16/12 ~14h58: no espacamento padrao (o respiro das caixas
      // de texto, 4px 12px, dentro das molduras e da caixa ate elas; 12 px entre as colunas; 8 px entre as molduras), 3
      // exemplos por modo (dono 17/12, eram 2: 9 celulas); na janela de 1280 os dois inteiros, na de 720 so o escolhido, inteiro
      const blocks = [...document.querySelectorAll('.terms-rule')].filter((el) => el.checkVisibility());
      const [left, right = left] = blocks.map((el) => el.getBoundingClientRect());
      const aligned = blocks.every((el) => [0, 1, 2].every((c) => new Set([...el.querySelectorAll('span')].filter((s, i) => i % 3 === c && s.checkVisibility()).map((s) => Math.round(s.getBoundingClientRect().left))).size === 1)); // os visiveis (o terceiro exemplo some na caixa curta)
      const weights = [...new Set([...document.querySelectorAll('.terms-rules, .terms-rules *')].map((el) => getComputedStyle(el).fontWeight))];
      const pads = [getComputedStyle(document.querySelector('.terms-rules')), getComputedStyle(blocks[0])].map((s) => [s.padding, s.gap]).flat();
      // inteira: a copia da moldura na largura do conteudo (o texto, o respiro e a borda) cabe nela
      const whole = (el) => {
        const copy = el.cloneNode(true);
        copy.style.cssText = 'position: absolute; width: max-content; visibility: hidden';
        el.parentElement.append(copy);
        const need = copy.getBoundingClientRect().width;
        copy.remove();
        return need <= el.getBoundingClientRect().width + 0.5;
      };
      const side = [blocks.length, blocks.length < 2 || (Math.round(left.top) === Math.round(right.top) && left.right < right.left && Math.round(left.width) === Math.round(right.width)), blocks[0].firstElementChild.textContent === t('terms.ruleWhole'), aligned, weights, right.right <= box.right, blocks.every(whole), pads, blocks[0].querySelectorAll('span').length];
      // o ? com o mouse em cima no traco fino (--mark), como o Python e o Go (era a cor do texto)
      await userEvent.hover(document.querySelector('.terms-how'));
      const hovered = getComputedStyle(document.querySelector('.terms-how')).color;
      await userEvent.unhover(document.querySelector('.terms-how'));
      const shape = [Math.abs(help.top - pair.top) < 10, Math.round(head.right - how.right), box.top >= head.bottom, rule.left > box.left && rule.top > box.top, hit, tab.scrollWidth - tab.clientWidth, muted, boxed, side, hovered];
      // dono 17/12 ("se couber"): o terceiro exemplo escondido numa caixa de 80 px e mostrado numa de 140, nunca cortado;
      // a altura nao muda os modos lado a lado (PR 36: o .short da medida anterior entrava na medida do .one)
      const tbox = document.querySelector('.terms-box'), fits = [];
      for (const h of [80, 140]) {
        tbox.style.cssText = `flex: none; height: ${h}px`;
        await new Promise((r) => requestAnimationFrame(() => requestAnimationFrame(r)));
        fits.push(getComputedStyle(document.querySelector('.terms-rule > :nth-child(8)')).display === 'none', document.querySelector('.terms-rules').classList.contains('one'));
      }
      tbox.style.cssText = '';
      document.querySelector('.terms-how').click();
      await until(() => open('how'));
      const dlg = open('how').getBoundingClientRect();
      const out = [...open('how').querySelectorAll('table, li')].filter((el) => el.getBoundingClientRect().right > dlg.right - 20 || el.getBoundingClientRect().left < dlg.left + 20);
      const found = [...(await problems(open('how'))), ...out.map((el) => el.tagName)];
      await userEvent.keyboard('{Escape}');
      await frame();
      seen[`${lang} ${width}`] = [shape, found, !!open('how'), fits];
      close();
    }
  }
  // os dois modos inteiros lado a lado a 1280 nos 3 idiomas (o Exato do es pedia 465,9 px com "ABC-1234, ABC" e a metade
  // da caixa tem 460: mudou o texto para "ABC-1234, AB", nunca o espacamento); na de 720 so o escolhido
  const frames = (k) => (k.endsWith('1264') ? 2 : 1);
  const want = (one, k) => [[one, 0, true, true, true, 0, ['rgb(180, 185, 193)', 'rgb(180, 185, 193)'], [29, 0, 19, 19, 'rgba(0, 0, 0, 0)'], [frames(k), true, true, true, ['400'], true, true, ['4px 12px', '8px', '4px 12px', 'normal 12px'], 9], 'rgb(26, 95, 180)'], [], false, [true, !one, false, !one]];
  expect(seen).toEqual(Object.fromEntries(Object.keys(seen).map((k) => [k, want(k.endsWith('1264'), k)])));
});

// dono 16/12 (pedido 100): a seta de voltar a lista de Todas as tabelas fica dentro da busca a direita, a esquerda do X de
// limpar (8 px de respiro + o X de 10 px + 4 px), do tamanho do X, no meio da altura e no tom apagado; o clique traz a lista
test('the way back to the All tables list sits inside the search box, left of its clear x', async () => {
  await page.viewport(1280, 800);
  await openApp('en', { search_all_tables: () => [{ table: 'ALPHA', count: 1 }] });
  press(t('scope.all'), document.querySelector('.data-bar .scope'));
  const search = document.querySelector('input.search');
  search.value = 'a';
  search.dispatchEvent(new Event('input', { bubbles: true }));
  await until(() => document.querySelector('.found button'));
  document.querySelector('.found button').click();
  await until(() => document.querySelector('.search-back'));
  const back = document.querySelector('.search-back');
  const [b, s, icon] = [back, search, back.querySelector('svg')].map((el) => el.getBoundingClientRect());
  // a seta (o svg) no mesmo pixel; a area do clique 18 x 18 px (PR 35: era a seta de 10 px)
  const shape = [Math.round(s.right - icon.right), Math.round(b.top + b.height / 2 - (s.top + s.height / 2)), Math.round(icon.width), [Math.round(b.width), Math.round(b.height)], getComputedStyle(back).color];
  back.click();
  await until(() => document.querySelector('.found button'));
  expect(shape).toEqual([22, 0, 10, [18, 18], 'rgb(93, 103, 120)']);
});

// 1.5.3: antes de executar, a area do resultado e a moldura vazia da grade, da largura da caixa do SQL, como Python e Go
// (aqui nao havia nada; o Zig so uma linha)
test('the SQL tab shows the empty result frame before a run, as wide as the SQL box', async () => {
  await page.viewport(1280, 800);
  await openApp('en');
  press(t('tabs.sql'), document.querySelector('[role="tablist"]'));
  await frame();
  const [box, result] = ['.sql textarea', '.grid-frame'].map((s) => document.querySelector(s)?.getBoundingClientRect());
  expect(result && [result.left, result.right, result.top > box.bottom, result.height > 200].map((v) => (typeof v === 'number' ? Math.round(v) : v))).toEqual([Math.round(box.left), Math.round(box.right), true, true]);
});

// 1.5.3 (dono 14/12): a regra unica da lista de tabelas nas 4: o nome mais longo e a coluna Linhas, de 262 px ate 35% da
// janela; a janela redimensionada volta a lista para dentro desses limites
test('the table list fits the longest name, 262 px to 35% of the window, also after a resize', async () => {
  await page.viewport(1200, 800);
  const long = (dbPath) => ({ tables: ['ALPHA', `RANGER_${'X'.repeat(90)}`], path: dbPath, file: dbPath, source: 'DuckDB', converted: false, beside: null });
  await openApp('en', { load_database: ({ dbPath }) => long(dbPath) });
  const list = () => Math.round(document.querySelector('nav[aria-label]').getBoundingClientRect().width);
  expect(list()).toBe(420);
  await page.viewport(900, 800);
  await until(() => list() === 315);
  close();
  await page.viewport(1280, 800);
  await openApp('en'); // um nome curto: o minimo
  expect(list()).toBe(262);
  close();
  // 14/12: um nome entre os dois: a largura dele, nem o minimo nem os 35%
  await openApp('en', { load_database: ({ dbPath }) => ({ ...long(dbPath), tables: ['ALPHA', `RANGER_${'X'.repeat(30)}`] }) });
  expect(list() > 262 && list() < 448).toBe(true);
});

// 1.5.3 (revisao 14/12): a contagem ao lado do Executar e a mesma nas 4 ("100+ rows, 3 columns" no
// limite), na cor do texto (aqui era a apagada) e dentro da janela de 720 px
test('the SQL count beside Run is the text color and stays inside a 720 px window', async () => {
  await page.viewport(704, 761);
  const cols = ['ALPHA_LONG_NAME', 'BETA_LONG_NAME', 'GAMMA_LONG_NAME'].map((name) => ({ name, type: 'INTEGER' }));
  await openApp('en', { run_sql: () => ({ columns: cols, rows: Array.from({ length: 100 }, (_, i) => ({ ALPHA_LONG_NAME: i, BETA_LONG_NAME: i, GAMMA_LONG_NAME: i })), truncated: true }) });
  press(t('tabs.sql'), document.querySelector('[role="tablist"]'));
  const sql = document.querySelector('.sql textarea');
  sql.value = 'select 1';
  sql.dispatchEvent(new Event('input', { bubbles: true }));
  await frame();
  press(t('sql.run'), document.querySelector('.sql'));
  await until(() => document.querySelector('.sql .table-bar span:last-child'));
  const count = document.querySelector('.sql .table-bar span:last-child');
  expect([count.textContent, getComputedStyle(count).color === getComputedStyle(document.body).color, count.getBoundingClientRect().right <= innerWidth - 16]).toEqual(['100+ rows, 3 columns', true, true]);
});

test('every other dialog keeps 20 px from its borders and same-size buttons in a row', async () => {
  await page.viewport(1280, 800);
  const seen = {};
  const check = async (name, cls) => {
    await until(() => open(cls));
    seen[name] = await problems(open(cls));
  };
  // 67 colunas de 6 letras largas (como as do DB3): a lista rola e o contador e o mais longo
  const schema = () => Array.from({ length: 67 }, (_, i) => ({ name: `HWNM${String.fromCharCode(65 + (i % 26), 65 + Math.floor(i / 26))}`, type: 'VARCHAR', null: 'YES' }));
  await openApp('en', { get_table_schema: schema, startup_path: () => 'C:\\db\\x.accdb', load_database: ({ dbPath }) => ({ tables: ['ALPHA'], path: dbPath, file: dbPath, source: 'Access ODBC', converted: true, beside: null }) });
  key('q', true);
  await check('exit', 'ask');
  expect([...['outlineStyle', 'borderTopColor', 'borderTopWidth'].map((k) => getComputedStyle(document.activeElement)[k]), ...['width', 'height'].map((k) => Math.round(open('ask').getBoundingClientRect()[k]))]).toEqual(['none', 'rgb(93, 103, 120)', '1px', 580, 133]), press(t('common.back'), open('ask')); // dono 14/12: o padrao sem anel, so a propria borda no apagado #5d6778; a caixa de sair 580 px (13/12); 133 de altura com a faixa (dono 16/12 16h30; 105 sem ela)
  pick('menu.settings', 'settings.preferences');
  await check('preferences, General', 'prefs');
  press(t('tabs.terms'), open('prefs'));
  await check('preferences, Advanced Search', 'prefs');
  press(t('common.cancel'), open('prefs').querySelector('.actions'));
  pick('menu.help', 'help.about');
  await check('about', 'about');
  expect(getComputedStyle(open('about').querySelector('h2')).fontWeight).toBe('400'); // titulo no peso normal, como Python e Zig (dono 10/12)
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

// PR 32: o Tauri nao tem tamanho minimo de janela; a pergunta de sair (580 px) cabe numa de 560
test('the exit question stays inside a narrow window', async () => {
  await page.viewport(560, 800);
  await openApp('en', { startup_path: () => 'C:\\db\\x.accdb', load_database: ({ dbPath }) => ({ tables: ['ALPHA'], path: dbPath, file: dbPath, source: 'Access ODBC', converted: true, beside: null }) });
  key('q', true);
  await until(() => open('ask'));
  const box = open('ask').getBoundingClientRect();
  expect([box.left >= 0, box.right <= innerWidth, await problems(open('ask'))]).toEqual([true, true, []]);
});

// dono 16/12 16h30 (opcao 3): a pergunta de sair do convertido nao salvo diz "Banco nao salvo" na faixa e so pergunta,
// numa linha da caixa de 580 px nos 3 idiomas, tambem com o nome longo de um arquivo do dono; Sair e o padrao
test('the exit question of an unsaved conversion: its title in the strip and the short question on one line, 3 languages', async () => {
  await page.viewport(1280, 800);
  const seen = {};
  for (const lang of ['en', 'pt-BR', 'es']) {
    await openApp(lang, { startup_path: () => 'C:\\db\\2026-06-25 DB3 1.accdb', load_database: ({ dbPath }) => ({ tables: ['ALPHA'], path: dbPath, file: dbPath, source: 'Access ODBC', converted: true, beside: null }) });
    key('q', true);
    await until(() => open('ask'));
    const box = open('ask');
    seen[lang] = [box.querySelector('h2').textContent, box.querySelector('p').textContent, Math.round(box.getBoundingClientRect().width), document.activeElement.textContent, await problems(box)];
    close();
  }
  const name = '2026-06-25 DB3 1';
  expect(seen).toEqual({
    en: ['Database not saved', `Save the converted SQLite of ${name} before exiting?`, 580, 'Exit', []],
    'pt-BR': ['Banco não salvo', `Salvar o SQLite convertido de ${name} antes de sair?`, 580, 'Sair', []],
    es: ['Base de datos no guardada', `¿Guardar el SQLite convertido de ${name} antes de salir?`, 580, 'Salir', []],
  });
});

// dono 16/12 (pedido 108, opcao 1 do questionario): a faixa de titulo em toda caixa propria, nos 2 temas (strip): o aviso
// de modo de tela, as duas Preferencias, Sobre, Colunas, Como a pesquisa compara, a pergunta de exportar e o progresso;
// as duas perguntas ao sair tambem (dono 16/12 16h30, que desfez o "sem faixa" das 15h; o nome do teste e o de antes, a
// trava de remocao de testes nao deixa renomear), com o titulo como o nome da caixa (o leitor de tela o le)
test('request 108: every own dialog has the title strip of a window in both themes; the exit questions have none', async () => {
  await page.viewport(1280, 800);
  const seen = {};
  const named = (key) => page.getByRole('dialog', { name: t(key), exact: true }).query() === open('ask');
  const x11 = () => ({ missing: 'no_server', display: ':0', distro: 'Debian', command: 'sudo apt install xwayland', link: 'https://example.org/x11' });
  try {
    for (const theme of ['light', 'dark']) {
      await cdp().send('Emulation.setEmulatedMedia', { features: [{ name: 'prefers-color-scheme', value: theme }] });
      await openApp('en', { display_warning: x11, startup_path: () => 'C:\\db\\x.accdb', load_database: ({ dbPath }) => ({ tables: ['ALPHA'], path: dbPath, file: dbPath, source: 'Access ODBC', converted: true, beside: null }) });
      const check = async (name, cls) => {
        await until(() => open(cls));
        seen[`${theme} ${name}`] = await strip(open(cls));
      };
      await check('display', 'x11');
      open('x11').close();
      key('q', true);
      await check('exit', 'ask');
      seen[`${theme} exit name`] = named('convert.title');
      press(t('common.back'), open('ask'));
      pick('menu.settings', 'settings.preferences');
      await check('preferences, General', 'prefs');
      press(t('tabs.terms'), open('prefs'));
      await check('preferences, Advanced Search', 'prefs');
      press(t('common.cancel'), open('prefs').querySelector('.actions'));
      pick('menu.help', 'help.about');
      await check('about', 'about');
      // spec_x_prefs: com o mouse em cima o X fica na cor do texto, como a amostra (a da caixa)
      const xEl = open('about').querySelector('.dialog-x');
      await userEvent.hover(xEl);
      seen[`${theme} x hovered`] = getComputedStyle(xEl).color === getComputedStyle(open('about')).color ? [] : ['X SEM A COR DO TEXTO COM O MOUSE'];
      await userEvent.unhover(xEl);
      open('about').close();
      press(t('columns.button'));
      await check('columns', 'columns');
      open('columns').close();
      press(t('tabs.terms'), document.querySelector('[role="tablist"]'));
      press(t('terms.preferences'));
      await check('preferences of this search', 'prefs');
      open('prefs').close();
      document.querySelector('.terms-how').click();
      await check('how', 'how');
      open('how').close();
      press(t('tabs.data'), document.querySelector('[role="tablist"]'));
      await frame();
      const search = document.querySelector(`input[aria-label="${t('search.label')}"]`);
      search.value = '7';
      search.dispatchEvent(new Event('input', { bubbles: true }));
      pick('menu.file', 'file.export', 'export.table', 'format.csv');
      await check('export question', 'ask');
      press(t('export.wholeTable'), open('ask'));
      await check('progress', 'progress');
      key('q', true);
      await check('export running', 'ask');
      seen[`${theme} export running name`] = named('exportRun.title');
      close();
    }
  } finally {
    // os outros testes como antes: o tema claro que o Playwright emula por padrao e sem o aviso de modo de tela
    await cdp().send('Emulation.setEmulatedMedia', { features: [{ name: 'prefers-color-scheme', value: 'light' }] });
    delete backend.display_warning;
  }
  expect(seen).toEqual(Object.fromEntries(Object.keys(seen).map((k) => [k, k.endsWith(' name') || []])));
});

// dono 16/12 (spec_x_prefs): as Preferencias cabem na janela padrao (a pagina da de 1280 x 800: 1264 x 761) com os 20 px
// de margem e sem rolar, nas 2 abas e nos 3 idiomas (a Geral, com as 5 Linhas da 1.5.4 em lista, tinha 754 px e rolava);
// Linhas e o controle da aba Dados: o rotulo e a lista numa linha, a lista da mesma largura e altura; o resto como estava
test('Preferences fit the 1280 x 800 window with 20 px around and no scroll bar; Rows is the Data tab control', async () => {
  await page.viewport(1264, 761);
  const seen = {};
  for (const lang of ['en', 'pt-BR', 'es']) {
    await openApp(lang);
    const data = document.getElementById('row-limit').getBoundingClientRect();
    pick('menu.settings', 'settings.preferences');
    await until(() => open('prefs'));
    const rows = open('prefs').querySelector('.pref-page .limit');
    const [label, list] = [rows?.querySelector('label'), rows?.querySelector('select')].map((el) => el?.getBoundingClientRect());
    seen[`${lang} rows`] = rows && [Math.round(list.width) === Math.round(data.width), Math.round(list.height) === Math.round(data.height), Math.abs(label.top + label.bottom - list.top - list.bottom) <= 1, [...rows.querySelectorAll('option')].map((o) => o.textContent).join()];
    for (const tab of ['prefs.general', 'tabs.terms']) {
      press(t(tab), open('prefs').querySelector('[role="tablist"]'));
      await frame();
      const box = open('prefs');
      const b = box.getBoundingClientRect();
      seen[`${lang} ${tab}`] = [Math.min(b.left, b.top, innerWidth - b.right, innerHeight - b.bottom) >= 20, box.scrollHeight <= box.clientHeight];
    }
    close();
  }
  expect(seen).toEqual(Object.fromEntries(Object.keys(seen).map((k) => [k, k.endsWith(' rows') ? [true, true, true, `50,100,500,1000,${translator(k.split(' ')[0])('limit.fit')}`] : [true, true]])));
});

// dono 10/12: a linha de baixo da aba Dados no minimo (texto + 2 px em cima e embaixo; setas da altura dela, 34 px de
// largura), a 4 px da grade e a 4 px da caixa da barra de status (sem sobra: a regra da linha inteira saiu), que fica a
// 16 px dos lados e 6 do fundo, com o texto apagado; a seta do Log e desenhada (a do Python: 10 x 6 px), sem glifo
test('the line under the Data grid and the status box take the least room; the Log arrow is drawn', async () => {
  await page.viewport(944, 539);
  await openApp('pt-BR');
  const [grid, line, arrow, bar, toggle, tabs, top] = ['main .grid', 'p.table-info', '.pages button', '.statusbar', '.statusbar .log-toggle', 'main > .tabs', 'header'].map((s) => document.querySelector(s));
  const box = (el) => el.getBoundingClientRect();
  await vi.waitFor(() => expect([box(line).top - box(grid).bottom, box(line).height, box(arrow).height, box(arrow).width, box(bar).top - box(line).bottom].map(Math.round)).toEqual([4, 24, 24, 34, 4]));
  expect([box(bar).left, innerWidth - box(bar).right, innerHeight - box(bar).bottom, box(bar).height, box(tabs).top - box(top).bottom].map(Math.round)).toEqual([16, 16, 6, 30, 4]); // dono 10/12: as abas a 4 px da barra de cima
  const drawn = box(toggle.querySelector('svg') ?? toggle);
  expect([toggle.textContent.trim(), drawn.width, drawn.height, getComputedStyle(bar).color]).toEqual(['', 10, 6, 'rgb(93, 103, 120)']); // o apagado #5d6778 (as abas sairam dele, dono 10/12; a linha embaixo da grade e do texto desde 14/12)
});

// 1.5.11 (dono 31/12): Copiar tudo e Limpar do Log do mesmo tamanho, a 8 px um do outro, na ponta direita; Desmarcar todas da altura
// da linha de baixo da grade (24 px), que ja a tem sem ele: a grade nao anda quando ele aparece; inteiros nas janelas de 1280 e 720
test('the Log buttons have one size, and Unmark all fits its line without moving the grid', async () => {
  const seen = {};
  const box = (el) => el.getBoundingClientRect();
  for (const lang of ['en', 'pt-BR', 'es']) {
    for (const width of [1264, 704]) {
      await page.viewport(width, 761);
      const rows = () => ({ columns: [{ name: 'ID', type: 'INTEGER' }], rows: [{ ID: 1 }] });
      await openApp(lang, { search_terms: () => [{ ord: 0, table: 'ALPHA', count: 1 }], terms_rows: rows });
      pick('menu.view', 'view.log');
      const [copy, clear, area] = [...document.querySelectorAll('.log-actions button'), document.querySelector('.log textarea')].map(box);
      press(t('tabs.terms'), document.querySelector('[role="tablist"]'));
      const terms = document.getElementById('terms-text');
      terms.value = 'a';
      terms.dispatchEvent(new Event('input', { bubbles: true }));
      await frame();
      press(t('terms.search'), document.querySelector('.terms-bar'));
      await until(() => document.querySelector('.terms-grid td[data-c]'));
      const [found, line] = ['.terms-found', '.terms-result .table-info'].map((s) => document.querySelector(s));
      const before = [box(found).bottom, box(line).height];
      document.querySelector('.terms-grid .mark input').click();
      await frame();
      const [button, tab] = [line.querySelector('button'), document.querySelector('.terms-tab')];
      seen[`${lang} ${width}`] = [
        [copy.width === clear.width, copy.height === clear.height, Math.round(clear.left - copy.right), Math.round(area.right - clear.right)],
        [box(button).height, Math.round(box(line).right - box(button).right), button.scrollWidth <= button.clientWidth, tab.scrollWidth <= tab.clientWidth],
        width === 704 || [box(found).bottom, box(line).height].every((v, i) => v === before[i]),
      ];
      close();
    }
  }
  expect(seen).toEqual(Object.fromEntries(Object.keys(seen).map((k) => [k, [[true, true, 8, 0], [24, 0, true, true], true]])));
});

// dono 14/12: a tabela termina na ultima coluna, no lugar de sempre da grade: a celula vazia depois dela tem o fundo da
// lista, sem titulo, listra nem linha (a listra fica na linha ate a ultima coluna); so a linha que fecha a ultima coluna
test('the grid ends at its last column: after it only the list background and the closing line', async () => {
  await page.viewport(1280, 800);
  const seen = {};
  try {
    for (const theme of ['light', 'dark']) { // A15: era so o claro
      await cdp().send('Emulation.setEmulatedMedia', { features: [{ name: 'prefers-color-scheme', value: theme }] });
      await openApp('en', { get_table_data: () => ({ rows: [{ ID: 1, NAME: 'a' }, { ID: 2, NAME: 'b' }], ids: [1, 2], marked: [], marked_ids: [] }) });
      await until(() => document.querySelector('main tbody tr:nth-child(2)'));
      const [last, grid, stripe] = ['main th[data-c]:last-of-type', 'main .grid', 'main tbody tr:nth-child(2)'].map((s) => document.querySelector(s));
      const after = ['thead tr', 'tbody tr:nth-child(1)', 'tbody tr:nth-child(2)'].map((s) => ['backgroundColor', 'borderBottomWidth', 'borderLeftColor'].map((k) => getComputedStyle(document.querySelector(`main ${s}`), '::after')[k]).join());
      // nos 2 temas: o fundo depois da ultima coluna e o da lista, sem linha embaixo, e a listra e outra (os valores de App.svelte)
      seen[theme] = [grid.getBoundingClientRect().right - last.getBoundingClientRect().right > 20, after, getComputedStyle(stripe).backgroundColor];
      document.body.innerHTML = '';
    }
  } finally {
    await cdp().send('Emulation.setEmulatedMedia', { features: [{ name: 'prefers-color-scheme', value: 'light' }] }); // como os outros: a maquina pode estar no escuro
  }
  expect(seen).toEqual({ light: [true, Array(3).fill('rgb(255, 255, 255),0px,rgb(216, 220, 226)'), 'rgb(242, 244, 247)'], dark: [true, Array(3).fill('rgb(27, 31, 36),0px,rgb(44, 50, 58)'), 'rgb(38, 43, 50)'] }); // --list, --line e --row-alt do escuro
});
test('Rust guards: look, menus, keys and F5 by names (F10 F17 F19 F22 F28 F32 F36 F38 F43 F44 F48 F62 F64)', async () => { // dono 10/12: colunas do conteudo, caixas de 13 px, menu sem anel, Linhas e titulos em texto normal, texto selecionavel, bordas #8690a0/#677080, menus de 29 px, tecla Menu e Shift+F10, abas sem depender do foco, so a grade rola; o F5 mantem filtro, ordem e coluna oculta pelo NOME
  const [m, args, cs] = [{}, [], (el, ...p) => p.map((k) => getComputedStyle(el)[k])]; const q = (s, root = document) => root.querySelector(s); const names = () => [...document.querySelectorAll('th[data-c]')].map((th) => th.textContent.trim()); const menuOf = () => q('.menu')?.getAttribute('aria-label'); const menu = async (el, name) => { el.dispatchEvent(new MouseEvent('contextmenu', { bubbles: true, cancelable: true, clientX: 400, clientY: 300 })); await until(() => q('.menu')); press(name, q('.menu')); await frame(); }; await page.viewport(1280, 800); await openApp('en', { run_sql: () => ({ columns: [{ name: 'n', type: 'INTEGER' }], rows: [{ n: 1 }], truncated: false }), get_table_data: (a) => (args.push(a), { rows: [{ ID: 1, NAME: 'a' }, { ID: 2, NAME: 'b' }], ids: [1, 2], marked: [], marked_ids: [] }) }); const [id, name] = document.querySelectorAll('th[data-c]'); const tab = q('main > .tabs button.active'), tabs = q('main > .tabs'); m.F10 = q("main .grid").getBoundingClientRect().right - name.getBoundingClientRect().right > 300; m.F22 = [cs(q('.limit label'), 'color')[0] === cs(document.body, 'color')[0], ...cs(q('.limit label'), 'fontWeight'), ...cs(q('#row-limit'), 'fontWeight')]; m.F28 = [...cs(name, 'fontWeight', 'textAlign'), ...cs(id, 'textAlign')]; m.F32 = [...new Set(['p.table-info', '.statusbar .message', '.limit label', 'nav .table-head span', 'main .grid td[data-c]'].map((s) => cs(q(s), 'userSelect')[0]))]; m.F36 = [...new Set(['button.columns-button', 'input.search', '#row-limit'].map((s) => cs(q(s), 'borderTopColor')[0]))]; m.F36dark = (await import('./App.svelte?raw')).default.match(/prefers-color-scheme: dark[\s\S]*?--control-border: (#\w+)/)[1]; const look = () => JSON.stringify([cs(tab, 'color', 'borderBottomColor'), cs(tabs, 'borderBottomColor')]); tab.focus(); const before = look(); window.dispatchEvent(new Event('blur')); tab.blur(); m.F62 = look() === before;
  pick('menu.view'); const items = [...document.querySelectorAll('.dropdown button')]; m.F38 = [[...new Set(items.map((b) => b.getBoundingClientRect().height))], items.filter((b) => b.querySelector('.arrow')).map(text), [...new Set(items.map((b) => b.querySelector('.check')?.textContent ?? ''))]]; items[1].focus(); await userEvent.keyboard('{ArrowDown}'); m.F19 = [document.activeElement.matches(':focus-visible'), ...cs(document.activeElement, 'outlineStyle')]; document.body.click(); flushSync(); pick('menu.settings', 'settings.theme'); m.F38.push([...document.querySelectorAll('.dropdown.sub button')].map((b) => b.querySelector('.check').textContent)); document.body.click(); flushSync(); const sizes = () => [...new Set([...document.querySelectorAll('dialog[open] input:not([type=text],[type=search])')].map((i) => i.getBoundingClientRect().width))]; pick('menu.settings', 'settings.preferences'); await until(() => open('prefs')); m.F17 = sizes(); close(); document.body.innerHTML = ''; await openApp('en', { get_table_data: (a) => (args.push(a), { rows: [{ ID: 1, NAME: 'a' }, { ID: 2, NAME: 'b' }], ids: [1, 2], marked: [], marked_ids: [] }) }); press(t('columns.button')); await until(() => open('columns')); m.F17.push(...sizes()); open('columns').close(); q('.mark input').click(); await until(() => q('.only-marked input')); m.F17.push(q('.only-marked input').getBoundingClientRect().width); q('td[data-c="1"]').click(); q('main .grid').focus(); await userEvent.keyboard('{ContextMenu}'); await frame(); m.F48 = [menuOf()]; await userEvent.keyboard('{Escape}'); await frame(); q('th[data-c] .sort-head').focus(); await userEvent.keyboard('{Shift>}{F10}{/Shift}'); await frame(); m.F48.push(menuOf()); await userEvent.keyboard('{Escape}'); await frame(); const scrolls = () => [...q('main').querySelectorAll('*')].filter((e) => /scroll|auto/.test(cs(e, 'overflowX', 'overflowY').join()) && !/TEXTAREA|SELECT/.test(e.tagName)).map((e) => e.classList[0]);
  press(t('tabs.sql'), q('[role="tablist"]')); q('.sql textarea').value = 'select 1'; q('.sql textarea').dispatchEvent(new Event('input', { bubbles: true })); flushSync(); press(t('sql.run'), q('.sql')); await until(() => q('main .grid')); m.F64 = [scrolls()]; press(t('tabs.schema'), q('[role="tablist"]')); m.F64.push(scrolls()); press(t('tabs.data'), q('[role="tablist"]')); await frame(); await menu(q('td[data-c="1"]'), t('grid.filterValue')); await menu(q('th[data-c="0"]'), t('grid.hideColumn')); q('th[data-c] .sort-head').click(); await frame(); backend.get_table_schema = () => [{ name: 'NEW', type: 'INTEGER', null: 'NO' }, { name: 'ID', type: 'INTEGER', null: 'NO' }, { name: 'NAME', type: 'VARCHAR', null: 'YES' }]; args.length = 0; key('F5'); await until(() => args.length); await frame(); m.F44 = [names(), q('th[aria-sort]')?.textContent.trim(), args.at(-1).sort?.column, args.at(-1).filters.length, q('.chip')?.textContent.trim().slice(0, 9)]; expect(m).toEqual({ F10: true, F17: [13, 13, 13], F19: [true, 'none'], F22: [true, '400', '400'], F28: ['400', 'left', 'left'], F32: ['auto'], F36: ['rgb(134, 144, 160)'], F36dark: '#677080', F38: [[29], ['Rows', 'Search in'], [''], ['●', '', '']], F44: [['NEW ▲', 'NAME ▲'], 'NAME ▲', 'NAME', 1, "NAME = 'a"], F48: ['Cell', 'Column ID'], F62: true, F64: [['grid'], ['grid']] });
});

// 16/12 22h3x (linha 15 da tabela das diferencas entre as 4): a linha "N linhas de entrada · Exato · Todas as tabelas" da
// Pesquisa Avancada quebra so entre os itens, cada item inteiro, com o "·" no fim da linha de cima (nunca no comeco da de
// baixo), em qualquer largura dela (40 a 400 px) e nos 3 idiomas
test('the Advanced Search mode line wraps only between its items, never with a "·" at the start of a line', async () => {
  await page.viewport(704, 761);
  const seen = {};
  for (const lang of ['en', 'pt-BR', 'es']) {
    await openApp(lang);
    press(t('tabs.terms'), document.querySelector('[role="tablist"]'));
    await frame();
    const line = document.querySelector('.terms-lines');
    const items = line.textContent.split(' · ');
    // as linhas como aparecem: as letras agrupadas pela altura de cada uma
    const rows = () => {
      const found = [];
      const walk = document.createTreeWalker(line, NodeFilter.SHOW_TEXT);
      for (let node = walk.nextNode(); node; node = walk.nextNode()) {
        for (let i = 0; i < node.length; i++) {
          const range = document.createRange();
          range.setStart(node, i);
          range.setEnd(node, i + 1);
          const top = range.getClientRects()[0]?.top;
          if (top === undefined) continue;
          if (Math.round(top) !== found.at(-1)?.top) found.push({ top: Math.round(top), text: '' });
          found.at(-1).text += node.data[i];
        }
      }
      return found.map((r) => r.text.trim());
    };
    seen[lang] = [];
    for (let w = 40; w <= 400; w += 2) {
      line.style.flex = `0 0 ${w}px`;
      const shown = rows();
      if (shown.some((r) => r.startsWith('·')) || shown.flatMap((r) => r.replace(/ ·$/, '').split(' · ')).join('|') !== items.join('|')) seen[lang].push(`${w}: ${shown.join(' / ')}`);
    }
    close();
  }
  expect(seen).toEqual({ en: [], 'pt-BR': [], es: [] });
});

// dono 17/12: a caixa do andamento da Pesquisa Avancada fica de um tamanho so enquanto o nome da tabela de cada passo muda
// (nasce no texto mais largo: o nome de tabela mais longo do arquivo), entre 460 e 640 px de texto, como Go e Python
test('the progress box of a search keeps one size through the table names', async () => {
  await page.viewport(1280, 800);
  const longest = 'TABLE_WITH_A_VERY_LONG_NAME_FOR_THE_PROGRESS_BOX';
  await openApp('en', { load_database: ({ dbPath }) => ({ tables: ['ALPHA', 'A', longest], path: dbPath, file: dbPath, source: 'DuckDB', converted: false, beside: null }), search_terms: () => new Promise(() => {}) });
  press(t('tabs.terms'), document.querySelector('[role="tablist"]'));
  const terms = document.getElementById('terms-text');
  terms.value = 'a';
  terms.dispatchEvent(new Event('input', { bubbles: true }));
  await frame();
  press(t('terms.search'), document.querySelector('.terms-bar'));
  await until(() => open('progress'));
  const sizes = new Set();
  for (const item of ['A', longest, 'ALPHA']) {
    await globalThis.__events['terms-progress']({ payload: { done: 0, total: 3, item } });
    await frame();
    const box = open('progress').getBoundingClientRect();
    sizes.add(`${Math.round(box.width)}x${Math.round(box.height)}`);
  }
  const width = open('progress').getBoundingClientRect().width;
  expect([sizes.size, width >= 502 && width <= 682]).toEqual([1, true]);
  expect(widestText(['iiiiiiii', 'MMMM'])).toBe('MMMM'); // em pixels, nao em letras (PR 36)
});
