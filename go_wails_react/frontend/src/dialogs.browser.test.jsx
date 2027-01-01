// The layout of the dialogs in a real browser (Edge, the engine of WebView2), on every test run: what
// the dialog check of the release tools (dialog_check.py) does on the exe. jsdom has no layout (App.test.jsx); this runs on
// Windows only (vite.config.js). Rules (REGRA_VISUAL; dialog standard 1.4.1, decisions 2 and 15): nothing outside the
// box, the buttons of a row of one size, everything 20 px from the 4 edges (the x of the title 8 px)
import { act, cleanup, fireEvent, render, screen, waitFor, within } from '@testing-library/react';
import { afterEach, describe, expect, it } from 'vitest';
import { page, userEvent } from 'vitest/browser';
import App from './App.tsx';
import { LANGS, translate } from './i18n';
import { ROWID, widestText } from './logic';

function problems(dialog) {
  const box = dialog.getBoundingClientRect();
  const shown = [...dialog.querySelectorAll('button, h2, p, label, a, input, img, code, progress')].filter(
    (e) => e.getClientRects().length > 0 && getComputedStyle(e).visibility !== 'hidden',
  );
  // the box inside the window: the varredura of 01/12 saw the export question 732 px wide in a 720 px window, Cancel cut
  const found = box.left < -0.5 || box.top < -0.5 || box.right > innerWidth + 0.5 || box.bottom > innerHeight + 0.5 ? ['the box past the window'] : [];
  const rows = [];
  for (const e of shown) {
    // the x: its ✕, not its click area (owner 16/12: the area reaches the strip edges), from the right edge here; its ink
    // also from the top, on the pixels: glyph()
    const x = e.classList.contains('dialog-x');
    const r = x ? textBox(e) : e.getBoundingClientRect();
    const text = e.getAttribute('aria-label') ?? (e.querySelector('.sized > span') ?? e).textContent; // not the hidden sizers
    const name = `${e.tagName.toLowerCase()} '${text.trim().slice(0, 40)}'`;
    // the title in the strip of a window (owner 16/12, request 108): 20 px from the left; the strip itself: strip()
    const gap = e.tagName === 'H2' && e.closest('.dialog-head') ? r.left - box.left : x ? box.right - r.right : Math.min(r.left - box.left, r.top - box.top, box.right - r.right, box.bottom - r.bottom);
    if (gap < -1) found.push(`outside the box: ${name}`);
    else if (gap < (e.classList.contains('dialog-x') ? 8 : 20) - 1) found.push(`${Math.round(gap)} px from the edge: ${name}`);
    // the x in the top right corner, within 20 px (how dialog_check.py tells it from the buttons)
    if (e.classList.contains('dialog-x') && (r.top - box.top > 20 || box.right - r.right > 20)) found.push(`x not in the corner: ${name}`);
    // a row of buttons (the tabs of Preferences are tabs, TabItem for UI Automation, as dialog_check.py sees them)
    if (e.tagName === 'BUTTON' && !e.classList.contains('dialog-x') && e.getAttribute('role') !== 'tab') {
      const row = rows.find((x) => Math.abs(x.top - r.top) <= 3) ?? rows[rows.push({ top: r.top, sizes: new Set() }) - 1];
      row.sizes.add(`${Math.round(r.width)}x${Math.round(r.height)}`);
    }
  }
  return [...found, ...rows.filter((x) => x.sizes.size > 1).map((x) => `buttons of one row in sizes ${[...x.sizes].join(', ')}`)];
}

// owner 16/12 (request 108, option 1 of the questionnaire): the title strip of a window, measured from the outer edge of
// the box (its 1 px border included): 32 px with its line, edge to edge, on the window background, the line in the border
// color, the title 20 px from the left in the middle of the strip in normal weight, the x inside it, the body 16 px under
// the line
const STRIP = [32, [1, 1, 1], true, '1px true', 20, true, '400', true, 16];
function strip(dialog) {
  const head = dialog.querySelector('.dialog-head');
  if (!head) return 'no strip';
  const [box, h, title, x, next] = [dialog, head, head.querySelector('h2'), head.querySelector('.dialog-x'), head.nextElementSibling].map((e) => e.getBoundingClientRect());
  const s = getComputedStyle(head);
  return [
    Math.round(h.height), [h.left - box.left, box.right - h.right, h.top - box.top].map(Math.round), s.backgroundColor === getComputedStyle(document.body).backgroundColor,
    `${s.borderBottomWidth} ${s.borderBottomColor === getComputedStyle(dialog).borderTopColor}`, Math.round(title.left - h.left),
    Math.abs(title.top + title.height / 2 - (h.top + (h.height - 1) / 2)) < 1, getComputedStyle(head.querySelector('h2')).fontWeight,
    x.top >= h.top && x.bottom <= h.bottom - 1 && x.right <= h.right, Math.round(next.top - h.bottom),
  ];
}
// the box of the text of an element (a Range: no padding)
function textBox(e) {
  const range = document.createRange();
  range.selectNodeContents(e);
  return range.getBoundingClientRect();
}

// owner 16/12 (request 108, the X of the sample chosen, questionario_108 .x): the ✕ in the size of the text, muted (the
// text color under the mouse), its ink 11 x 10 px as in the sample, its right edge 10 px from the inner border, its middle
// 16 px under the outer top edge (the middle of the 32 px strip), the click area at least
// 24 x 24. Measured on the pixels of the page (Edge screenshot) from the border as it is drawn: a box centered at a
// fraction of a pixel (lines of 19.6 px) drew the ✕ 1 px lower (17: Display mode at 1280 x 800) until it was raised by
// --dialog-x-baseline, as in Rust
const GLYPH = ['✕', '14px', 11, 10, 10, 16, true, true];
async function glyph(dialog) {
  const x = dialog.querySelector('.dialog-x');
  const [box, area, text] = [dialog.getBoundingClientRect(), x.getBoundingClientRect(), textBox(x)];
  const img = new Image();
  img.src = `data:image/png;base64,${await page.screenshot({ save: false })}`;
  await img.decode();
  const ctx = Object.assign(document.createElement('canvas'), { width: img.width, height: img.height }).getContext('2d');
  ctx.drawImage(img, 0, 0);
  const { data, width } = ctx.getImageData(0, 0, img.width, img.height);
  const at = (px, py) => data.slice(4 * (py * width + px), 4 * (py * width + px) + 3);
  const differ = (a, b) => Math.abs(a[0] - b[0]) + Math.abs(a[1] - b[1]) + Math.abs(a[2] - b[2]) > 40;
  // the ink: the pixels around the ✕ that are not its background (the one left of it)
  const [left, top, bg] = [Math.floor(text.left) - 2, Math.floor(text.top), at(Math.floor(text.left) - 2, Math.floor(text.top))];
  const ink = [];
  for (let py = top; py < top + Math.ceil(text.height); py++) for (let px = left; px < left + Math.ceil(text.width) + 5; px++) if (differ(at(px, py), bg)) ink.push([px, py]);
  const [xs, ys] = [ink.map((p) => p[0]), ink.map((p) => p[1])];
  const [inkLeft, inkRight, inkTop, inkBottom] = [Math.min(...xs), Math.max(...xs) + 1, Math.min(...ys), Math.max(...ys) + 1];
  // the drawn border: from the background of the ✕ outwards, the first pixel of another color (above it; at its right)
  const border = (px, py, dx, dy) => {
    while (!differ(at(px, py), bg)) [px, py] = [px + dx, py + dy];
    return dx ? px : py;
  };
  const [outerTop, innerRight] = [border(inkLeft, inkTop - 2, 0, -1), border(inkRight + 1, inkTop + 4, 1, 0)];
  return [x.textContent, getComputedStyle(x).fontSize, inkRight - inkLeft, inkBottom - inkTop, innerRight - inkRight, (inkTop + inkBottom) / 2 - outerTop, area.width >= 24 && area.height >= 24, img.width === innerWidth];
}

// the App with a fake Go: one table, 1,234,567 rows found by any search
function mount(lang, more = {}) {
  window.go = {
    main: {
      App: {
        LoadDatabase: async () => ['RANGER_SOACCU'],
        GetTableData: async () => [{ ID: 1, NAME: 'Alpha' }],
        GetRowCount: async (_t, _f, search) => (search ? 1234567 : 2000000),
        GetTableSchema: async () => [{ name: 'ID', type: 'INTEGER', null: 'NO' }, { name: 'NAME', type: 'TEXT', null: 'YES' }],
        GetBootstrap: async () => ({ language: lang, searchScope: 'table' }),
        GetAppInfo: async () => ({ version: '1.2.3', commit: '0123456789abcdef0123456789abcdef01234567', go: '1.26.11', wails: '2.13.0', duckdb: 'v2.0.0' }),
        ...more,
      },
    },
  };
  render(<App />);
}

async function open(t) {
  const path = await screen.findByLabelText(t('top.path'));
  fireEvent.change(path, { target: { value: 'C:\\db\\DB3.sqlite' } });
  fireEvent.keyDown(path, { key: 'Enter' });
  await screen.findByText('Alpha');
}

// a menubar menu or the Export... button, then each submenu of the path and its last item
function pick(button, ...path) {
  fireEvent.click(screen.getByRole('button', { name: button }));
  const item = (text) => screen.getAllByRole('menuitem').find((e) => e.textContent.replace(/^[✓●]/, '').startsWith(text));
  for (const name of path.slice(0, -1)) fireEvent.mouseEnter(item(name));
  fireEvent.click(item(path.at(-1)));
}

const dialog = (name) => screen.findByRole('dialog', { name });

const WIDE_COLUMNS = Array(7).fill({ table: 'medidores', column: 'acumulado', count: 2, value: '-170141183460469231731687303715884105728', limit: '-9223372036854775808' });

describe('dialog layout in Edge', () => {
  afterEach(cleanup);

  it.each(LANGS.flatMap((l) => [[l, 1280], [l, 720]]))('the export question with 1,234,567 rows found (%s, %i px)', async (lang, width) => {
    const t = (key, ...args) => translate(lang, key, ...args);
    await page.viewport(width, 800);
    mount(lang, { ExportTable: async () => '' });
    await open(t);
    fireEvent.change(screen.getByLabelText(t('search.label')), { target: { value: '1' } });
    fireEvent.keyDown(screen.getByLabelText(t('search.label')), { key: 'Enter' });
    await screen.findByText(/1[.,]234[.,]567/); // the count of the search, under the grid
    pick(t('top.export'), t('export.table'), t('export.csv'));
    const found = problems(await dialog(t('exportAsk.title')));
    await page.viewport(1280, 800);
    expect(found).toEqual([]);
  });

  // owner 28/12: the question about integers beyond SQLite's 64 bits, 7 columns (5 listed), each "value → limit" on one line
  it.each(LANGS.flatMap((l) => [[l, 1280], [l, 720]]))('the question about integers beyond the SQLite limit (%s, %i px)', async (lang, width) => {
    const t = (key, ...args) => translate(lang, key, ...args);
    await page.viewport(width, 800);
    let wide;
    window.runtime = { EventsOn: (name, cb) => (name === 'wide-ask' && (wide = cb), () => {}) };
    mount(lang);
    await open(t);
    act(() => {
      wide(WIDE_COLUMNS);
    });
    const box = await dialog(t('wide.title'));
    const p = box.querySelector('p');
    const seen = [problems(box), Math.round(p.getBoundingClientRect().height / parseFloat(getComputedStyle(p).lineHeight)), document.activeElement.querySelector('.sized > span').textContent];
    delete window.runtime;
    await page.viewport(1280, 800);
    expect(seen).toEqual([[], 13, t('wide.limit')]); // the sentence, the blank line, 5 x 2 lines and "2 more"
  });

  it('About, Columns, the two Preferences, the progress window and the questions on exit', async () => {
    const t = (key, ...args) => translate('en', key, ...args);
    let finish;
    mount('en', {
      ExportTable: () => new Promise((resolve) => (finish = resolve)),
      CancelJob: async () => finish(''),
      PendingConversion: async () => 'DB3 with a long name of the Access file converted.accdb',
    });
    await open(t);
    pick(t('menu.help'), t('about.title'));
    expect(problems(await dialog(t('about.title')))).toEqual([]);
    expect(getComputedStyle((await dialog(t('about.title'))).querySelector('h2')).fontWeight).toBe('400'); // title in normal weight, as Python and Zig (owner 10/12)
    fireEvent.keyDown(window, { key: 'Escape' });
    fireEvent.click(screen.getByRole('button', { name: t('cols.button') }));
    expect(problems(await dialog(t('cols.title', 'RANGER_SOACCU')))).toEqual([]);
    fireEvent.keyDown(window, { key: 'Escape' });
    fireEvent.click(screen.getByRole('tab', { name: t('tab.terms') }));
    fireEvent.click(screen.getByRole('button', { name: t('terms.preferences') }));
    expect(problems(await dialog(t('terms.prefsTitle')))).toEqual([]);
    fireEvent.keyDown(window, { key: 'Escape' });
    pick(t('menu.settings'), t('menu.preferences'));
    const prefs = await dialog(t('prefs.title'));
    expect(problems(prefs)).toEqual([]);
    fireEvent.click(screen.getByRole('tab', { name: t('prefs.general') }));
    expect(problems(prefs)).toEqual([]);
    fireEvent.keyDown(window, { key: 'Escape' });
    fireEvent.click(screen.getByRole('tab', { name: t('tab.data') })); // one Export... (the Advanced Search has one)
    pick(t('top.export'), t('export.table'), t('export.csv'));
    expect(problems(await dialog(t('exportAsk.title')))).toEqual([]); // the progress window
    fireEvent.keyDown(window, { key: 'q', ctrlKey: true });
    expect(problems(await dialog(t('exportRun.title')))).toEqual([]);
    fireEvent.click(screen.getByRole('button', { name: t('menu.exit') })); // owner 13/12: exit box 580 px in the 4; owner 14/12: the default has no ring, only its own border in the muted #5d6778
    const exit = await dialog(t('exit.title')); expect([problems(exit), exit.getBoundingClientRect().width, ...['outlineStyle', 'borderTopColor', 'borderTopWidth'].map((k) => getComputedStyle(document.activeElement)[k])]).toEqual([[], 580, 'none', 'rgb(93, 103, 120)', '1px']);
  });

  // owner 16/12 (request 108, option 1, the same in Go, Rust and Zig): every own dialog as a window in both themes (STRIP);
  // 16h30 the two questions on exit too (they were without the strip and the title); the dialog rules of problems() hold
  it.each(['light', 'dark'])('draws every dialog with the title strip of a window, the exit questions too (%s)', async (theme) => {
    const t = (key, ...args) => translate('en', key, ...args);
    let finish, replace, wide;
    window.runtime = { EventsOn: (name, cb) => (name === 'replace-ask' ? (replace = cb) : name === 'wide-ask' && (wide = cb), () => {}) };
    const display = { text: 'X11 unavailable; using Wayland.', missing: 'X server not set (DISPLAY)', distro: 'Debian', command: 'sudo apt install xwayland', help: 'https://x' };
    mount('en', {
      GetBootstrap: async () => ({ language: 'en', searchScope: 'table', theme, display }),
      ExportTable: () => new Promise((resolve) => (finish = resolve)),
      CancelJob: async () => finish(''),
      ReplaceAnswer: async () => {},
      PendingConversion: async () => 'DB3.accdb',
    });
    const [seen, want] = [[], []];
    const check = async (d, name) => (seen.push([name, strip(d), problems(d), await glyph(d)]), want.push([name, STRIP, [], GLYPH]));
    await check(await screen.findByRole('alertdialog', { name: t('display.title') }), 'display');
    fireEvent.keyDown(window, { key: 'Escape' });
    await open(t);
    expect(document.documentElement.dataset.theme).toBe(theme);
    pick(t('menu.help'), t('about.title'));
    await check(await dialog(t('about.title')), 'about');
    const x = (await dialog(t('about.title'))).querySelector('.dialog-x');
    const muted = getComputedStyle(x).color; // the x muted, in the text color under the mouse (owner 16/12, as Rust)
    await userEvent.hover(x);
    seen.push(['x muted, under the mouse', [muted, getComputedStyle(x).color]]);
    want.push(['x muted, under the mouse', theme === 'dark' ? ['rgb(154, 163, 173)', 'rgb(230, 233, 237)'] : ['rgb(93, 103, 120)', 'rgb(28, 35, 48)']]);
    await userEvent.unhover(x);
    fireEvent.keyDown(window, { key: 'Escape' });
    fireEvent.click(screen.getByRole('button', { name: t('cols.button') }));
    await check(await dialog(t('cols.title', 'RANGER_SOACCU')), 'columns');
    fireEvent.keyDown(window, { key: 'Escape' });
    fireEvent.click(screen.getByRole('tab', { name: t('tab.terms') }));
    fireEvent.click(screen.getByRole('button', { name: t('terms.preferences') }));
    await check(await dialog(t('terms.prefsTitle')), 'terms preferences');
    fireEvent.keyDown(window, { key: 'Escape' });
    fireEvent.click(screen.getByRole('button', { name: t('terms.how') }));
    await check(await dialog(t('terms.how')), 'how');
    fireEvent.keyDown(window, { key: 'Escape' });
    pick(t('menu.settings'), t('menu.preferences'));
    await check(await dialog(t('prefs.title')), 'preferences');
    fireEvent.keyDown(window, { key: 'Escape' });
    fireEvent.click(screen.getByRole('tab', { name: t('tab.data') }));
    act(() => {
      replace(t('exportAsk.title'), 'query.csv already exists. Replace it?'); // Go waits for the answer: no promise to act
    });
    await check(await dialog(t('exportAsk.title')), 'replace question');
    fireEvent.keyDown(window, { key: 'Escape' });
    act(() => {
      wide(WIDE_COLUMNS);
    });
    await check(await dialog(t('wide.title')), 'integers beyond the SQLite limit');
    fireEvent.keyDown(window, { key: 'Escape' });
    await waitFor(() => expect(screen.queryByRole('dialog')).toBeNull());
    fireEvent.change(screen.getByLabelText(t('search.label')), { target: { value: '1' } });
    fireEvent.keyDown(screen.getByLabelText(t('search.label')), { key: 'Enter' });
    await screen.findByText(/1,234,567/);
    pick(t('top.export'), t('export.table'), t('export.csv'));
    await check(await dialog(t('exportAsk.title')), 'whole table or rows found');
    fireEvent.click(screen.getByRole('button', { name: t('exportAsk.all') }));
    await check(await waitFor(() => document.querySelector('.about.progress') ?? Promise.reject(new Error('no progress'))), 'progress');
    fireEvent.keyDown(window, { key: 'q', ctrlKey: true });
    await check(await dialog(t('exportRun.title')), 'exit during an export');
    fireEvent.click(screen.getByRole('button', { name: t('menu.exit') }));
    await check(await dialog(t('exit.title')), 'exit with the converted file not saved');
    fireEvent.click(screen.getByRole('button', { name: t('btn.back') }));
    delete window.runtime;
    expect(seen).toEqual(want);
  });

  // owner 16/12 16h55 (asked many times): the shade behind a dialog the same in Go, Rust and Zig, black at 0.45 in both
  // themes, and no shadow around the box (Rust has none): next to the box and far from it each pixel is the window under
  // it times 0.55 (±1), measured on the pixels before and after About opens
  it.each(['light', 'dark'])('shades the window behind a dialog with black at 0.45 and no shadow (%s)', async (theme) => {
    const t = (key, ...args) => translate('en', key, ...args);
    await page.viewport(1280, 800);
    mount('en', { GetBootstrap: async () => ({ language: 'en', searchScope: 'table', theme }) });
    await open(t);
    const shot = async () => {
      const img = new Image();
      img.src = `data:image/png;base64,${await page.screenshot({ save: false })}`;
      await img.decode();
      const ctx = Object.assign(document.createElement('canvas'), { width: img.width, height: img.height }).getContext('2d');
      ctx.drawImage(img, 0, 0);
      return (px, py) => [...ctx.getImageData(px, py, 1, 1).data.slice(0, 3)];
    };
    const before = await shot();
    pick(t('menu.help'), t('about.title'));
    const box = (await dialog(t('about.title'))).getBoundingClientRect();
    const after = await shot();
    const [middle, under] = [Math.round(box.left + box.width / 2), Math.ceil(box.bottom)];
    const points = [[middle, under + 2], [middle, under + 12], [Math.floor(box.left) - 3, Math.round(box.top + box.height / 2)], [10, innerHeight - 10]];
    const shaded = points.map(([px, py]) => after(px, py).every((c, i) => Math.abs(c - Math.round(before(px, py)[i] * 0.55)) <= 1));
    expect([getComputedStyle(document.querySelector('.about')).boxShadow, shaded]).toEqual(['none', [true, true, true, true]]);
  });

  // owner 16/12 16h55: About the size of the Rust one after the strip (648 x 307 px ± 2 at 1280 x 800 in pt-BR), its lines
  // 23.6 px apart (19.6 px lines 4 px apart, as Rust; Go had 25.6 and 18 px to Close)
  it('draws About the size of the Rust one, its lines 4 px apart', async () => {
    const t = (key, ...args) => translate('pt-BR', key, ...args);
    await page.viewport(1280, 800);
    mount('pt-BR');
    await open(t);
    pick(t('menu.help'), t('about.title'));
    const about = await dialog(t('about.title'));
    const box = about.getBoundingClientRect();
    const tops = [...about.querySelectorAll('.about-top p')].map((p) => p.getBoundingClientRect().top);
    const steps = tops.slice(1).map((top, i) => Math.round((top - tops[i]) * 10) / 10);
    // owner 16/12 23h: no date after the commit, so the box (max-content, as Rust) narrows to its longest line: 563 px
    expect([Math.abs(box.width - 563) <= 2, Math.abs(box.height - 307) <= 2, [...new Set(steps)], tops.length]).toEqual([true, true, [23.6], 8]);
  });

  // owner 01/12: in a joined group (the scope segments, the table lists) the focus ring was cut at the seam by the
  // neighbour and lost on the chosen item: now it is inside the item with a line of the surface color inside it (the
  // form of Tauri); a menu item shows its focus by its background, without a ring (as Tauri)
  it('rings the focused item of a joined group whole, the chosen one too', async () => {
    const t = (key, ...args) => translate('en', key, ...args);
    mount('en', { LoadDatabase: async () => ['RANGER_SOACCU', 'RANGER_SOGEN'] });
    await open(t);
    await userEvent.keyboard('{Shift}'); // keyboard use: a focus given by code then shows its ring
    fireEvent.click(screen.getByRole('button', { name: t('menu.file') }));
    for (const el of [...screen.getByRole('radiogroup').querySelectorAll('button'), ...document.querySelectorAll('.sidebar .table-item')]) {
      el.focus();
      const s = getComputedStyle(el);
      const inside = parseFloat(s.outlineOffset) + parseFloat(s.outlineWidth) <= 0;
      expect([el.matches(':focus-visible'), inside, s.boxShadow.includes('inset')], el.textContent).toEqual([true, true, true]);
    }
    const item = screen.getAllByRole('menuitem')[0];
    item.focus();
    expect([getComputedStyle(item).outlineStyle, getComputedStyle(item).backgroundColor !== 'rgba(0, 0, 0, 0)']).toEqual(['none', true]);
  });

  // owner 10/12, the menus of Tauri (measured there): items of 29 px, no mark on the open tab, the dot in the mark color
  // on the choice, the muted arrow 13 px from the right end of a submenu item
  it('draws the menus as Tauri: 29 px items, the dot of a choice, the muted arrow, no mark on the open tab', async () => {
    mount('en');
    await open((key) => translate('en', key));
    fireEvent.click(screen.getByRole('button', { name: 'View' }));
    const items = [...document.querySelectorAll('.dropdown [role^="menuitem"]')];
    const arrow = document.querySelector('.dropdown .sub-arrow');
    fireEvent.mouseEnter(arrow.parentElement);
    const dot = document.querySelector('.dropdown.sub [aria-checked="true"] .check');
    const [ends, color] = [arrow.parentElement.getBoundingClientRect().right - arrow.getBoundingClientRect().right, (el) => getComputedStyle(el).color];
    expect([[...new Set(items.map((b) => b.getBoundingClientRect().height))], items[0].querySelector('.check').textContent, dot.textContent, color(dot), arrow.textContent, color(arrow), ends])
      .toEqual([[29], '', '●', 'rgb(26, 95, 180)', '▸', 'rgb(93, 103, 120)', 13]);
  });

  // as Tauri db48ca4: at 1280 x 800 (a 1264 x 761 page) and 720 wide the Advanced Search tab fits, the not-found box and
  // its Copy in view (a 200 px minimum of the result made the tab scroll them away)
  it.each([1264, 720])('fits the Advanced Search tab %i px wide', async (width) => {
    const t = (key, ...args) => translate('en', key, ...args);
    await page.viewport(width, 761);
    mount('en', {
      SearchTerms: async () => ({ terms: ['a', 'b'], repeated: 0, hits: [{ term: 'a', table: 'RANGER_SOACCU', rows: 1 }], tables: [{ table: 'RANGER_SOACCU', rows: 1 }], notFound: ['b'] }),
      TermRows: async () => ({ columns: ['ID', 'NAME'], rows: [{ ID: 1, NAME: 'Alpha' }], more: false }),
    });
    await open(t);
    fireEvent.click(screen.getByRole('tab', { name: t('tab.terms') }));
    fireEvent.change(screen.getByLabelText(t('tab.terms')), { target: { value: 'a\nb' } });
    fireEvent.click(screen.getByRole('button', { name: t('terms.search') }));
    await screen.findAllByText('Alpha', { selector: '.terms-hits td' });
    const terms = document.querySelector('.terms');
    const view = Math.min(innerHeight, terms.getBoundingClientRect().bottom);
    const below = ['.terms-missing textarea', '.terms-missing button'].map((s) => document.querySelector(s).getBoundingClientRect().bottom - view);
    // the varredura of 01/12: at 720 the Save of the result actions went past the right edge and the tab scrolled sideways
    const right = Math.max(...[...document.querySelectorAll('.terms-actions button')].map((b) => b.getBoundingClientRect().right));
    const sideways = terms.scrollWidth > terms.clientWidth || right > terms.getBoundingClientRect().right + 0.5;
    // the pair of the line over the box (owner 29/12: no label before it) is 29 px high and above the box
    const label = document.querySelector('.terms-head .tabs').getBoundingClientRect();
    const labelBad = label.bottom > document.querySelector('.terms-text').getBoundingClientRect().top + 0.5 || (width === 1264 && label.height > 29.5);
    await page.viewport(1280, 800);
    expect([below.filter((d) => d > 0.5), sideways, labelBad]).toEqual([[], false, false]);
  });

  // owner 16/12 (the 4): with the 5 Rows choices of 1.5.4 as a list the General tab passed the 1280 x 800 window (758 px);
  // Rows is the control of the Data tab (label and list in one line, the same list, width, height and gap) and Settings >
  // Preferences fits the 1264 x 761 page 20 px inside, on both tabs, the page not scrolling; the spacing never shrinks
  it.each(LANGS)('fits Settings > Preferences in the 1280 x 800 window, Rows as the Data tab control (%s)', async (lang) => {
    const t = (key, ...args) => translate(lang, key, ...args);
    await page.viewport(1264, 761);
    mount(lang);
    await open(t);
    const rows = (root) => {
      const select = root.querySelector('.field select');
      if (!select) return 'no Rows list';
      const [label, list] = [textBox(select.parentElement.firstChild), select.getBoundingClientRect()];
      return [Math.round(list.width), Math.round(list.height), Math.round(list.left - label.right), Math.abs(label.top + label.height / 2 - (list.top + list.height / 2)) < 1, [...select.options].map((o) => o.text)];
    };
    const data = rows(document.querySelector('.content-bar'));
    pick(t('menu.settings'), t('menu.preferences'));
    const prefs = await dialog(t('prefs.title'));
    const fit = [];
    for (const tab of ['tab.terms', 'prefs.general']) {
      fireEvent.click(within(prefs).getByRole('tab', { name: t(tab) }));
      const box = prefs.getBoundingClientRect();
      fit.push([box.left, box.top, innerWidth - box.right, innerHeight - box.bottom].map((d) => d >= 19.5).concat(document.documentElement.scrollHeight <= innerHeight));
    }
    const shown = rows(prefs);
    await page.viewport(1280, 800);
    expect([fit, shown]).toEqual([[Array(5).fill(true), Array(5).fill(true)], data]);
  });

  // owner 16/12 (request 102): the label line of the Advanced Search is one line at 1264 px, the help and the ? at its right
  // end, in the hint tone; at 720 px they go whole to the next line; the rules of the empty box sit inside it and a click
  // there reaches the box; "How the search compares" keeps the dialog rules, in the 3 languages
  it.each(LANGS.flatMap((l) => [[l, 1264], [l, 720]]))('lays out the label line, the empty box and How the search compares (%s, %i px)', async (lang, width) => {
    const t = (key, ...args) => translate(lang, key, ...args);
    await page.viewport(width, 761);
    mount(lang);
    await open(t);
    fireEvent.click(screen.getByRole('tab', { name: t('tab.terms') }));
    const [head, pair, help, how, box, rules] = ['.terms-head', '.terms-head .tabs', '.terms-help', '.terms-how', '.terms-box', '.terms-rule'].map((s) => document.querySelector(s).getBoundingClientRect());
    const muted = ['.terms-help', '.terms-rules'].map((s) => getComputedStyle(document.querySelector(s)).color);
    const hit = document.elementFromPoint(rules.left + 10, rules.top + 10) === document.querySelector('.terms-text');
    const shape = [Math.abs(help.top - pair.top) < 10, Math.round(head.right - how.right), help.right <= head.right, box.top >= head.bottom, rules.left > box.left && rules.top > box.top, hit, muted];
    // owner 29/12: the pair starts the line, at the left edge of the box (14 px text); owner 16/12 14h: the ?
    // a 19 px circle (1lh), muted, in the thin mark color under the mouse; 14h10: the two blocks side by side, one width
    const [circle, first, second] = ['.terms-how svg', '.terms-rule', '.terms-mode + .terms-mode > .terms-rule'].map((s) => document.querySelector(s).getBoundingClientRect());
    const look = [Math.round(pair.height), Math.round(pair.left - box.left), getComputedStyle(document.querySelector('.terms-head .tabs button')).fontSize, getComputedStyle(document.querySelector('.terms-rules')).fontWeight, Math.round(circle.width), Math.round(circle.height), getComputedStyle(document.querySelector('.terms-rule')).borderTopColor]; // owner 17/12: the label only the border, no background; no frame around a mode
    // owner 16/12 ~14h58, the spacing of the theme: the padding of the fields (4 and 12 px) inside each frame and from the box
    // to the frames, 12 px between the example columns, 8 px between the frames, 3 examples a mode (owner 17/12, 10 parts); nothing cut at
    // 1264 in the 3 languages (inside the border and the 12 px padding); at 720 only the frame of the chosen mode, whole in
    // the box (the other one out of view), its text cut inside the padding
    const parts = [...document.querySelector('.terms-rule').children].map((e) => e.getBoundingClientRect());
    const spacing = [first.left - box.left, parts[0].top - first.top - 1, parts[1].left - first.left - 1, parts[2].left - Math.max(parts[1].right, parts[4].right)].map(Math.round);
    const cut = [...document.querySelectorAll('.terms-rule > *')].some((e) => e.getBoundingClientRect().right > e.parentElement.getBoundingClientRect().right - 13 + 0.5);
    const view = document.querySelector('.terms-rules').getBoundingClientRect();
    // both modes side by side at 1264 in the 3 languages (the Spanish Exact needed 466 px with "ABC-1234, ABC" and half of
    // the box is 460: the text became "ABC-1234, AB", the spacing never shrinks); at 720 only the chosen mode shows
    const alone = width === 720;
    const sides = !alone ? [Math.round(first.top) === Math.round(second.top), Math.abs(first.width - second.width) < 1, Math.round(second.left - first.right), cut]
      : [second.top >= view.bottom, first.right <= box.right - 13 + 0.5, cut];
    sides.push(spacing, parts.length);
    // owner 17/12 ("if they fit"): the third example only when it fits whole: hidden in an 80 px box, shown in a 140 px one
    const tbox = document.querySelector('.terms-box');
    for (const h of [80, 140]) {
      tbox.style.cssText = `flex: none; height: ${h}px`;
      window.dispatchEvent(new Event('resize')); // the box changes height with the window (TermsTab.tsx measures again on it)
      await new Promise((r) => requestAnimationFrame(() => requestAnimationFrame(r)));
      sides.push(getComputedStyle(document.querySelector('.terms-rule > :nth-child(8)')).display === 'none');
    }
    tbox.style.cssText = '';
    await userEvent.hover(document.querySelector('.terms-how'));
    const hovered = getComputedStyle(document.querySelector('.terms-how')).color;
    await userEvent.unhover(document.querySelector('.terms-how'));
    fireEvent.click(screen.getByRole('button', { name: t('terms.how') }));
    const found = problems(await dialog(t('terms.how')));
    await page.viewport(1280, 800);
    const fit = !alone ? [true, true, 8, false] : [true, true, width === 720];
    expect([shape, found, look, sides, hovered]).toEqual([[width > 720 || lang === 'en', 0, true, true, true, true, ['rgb(180, 185, 193)', 'rgb(180, 185, 193)']], [], [29, 0, '14px', '400', 19, 19, 'rgba(0, 0, 0, 0)'], [...fit, [13, 4, 12, 12], 10, true, false], 'rgb(26, 95, 180)']);
  });

  // owner 16/12 (request 100): the way back to the All tables list sits inside the search box at the right, left of its
  // clear x (8 px padding + the 10 px x + 4 px), as large as the x, centered, in the hint tone; a click brings the list back
  it('draws the way back to the All tables list inside the search box, left of its clear x', async () => {
    const t = (key, ...args) => translate('en', key, ...args);
    await page.viewport(1280, 800);
    mount('en', { SearchAllTables: async () => [{ table: 'RANGER_SOACCU', rows: 1 }] });
    await open(t);
    const search = screen.getByLabelText(t('search.label'));
    fireEvent.click(screen.getByRole('radio', { name: t('scope.all') }));
    fireEvent.change(search, { target: { value: 'alp' } }); fireEvent.keyDown(search, { key: 'Enter' });
    fireEvent.click(await screen.findByRole('button', { name: t('hits.item', 'RANGER_SOACCU', 1) }));
    const back = await screen.findByRole('button', { name: t('search.back') });
    const [b, s, icon] = [back, search, back.querySelector('svg')].map((e) => e.getBoundingClientRect());
    // the arrow (the svg) on the same pixel; the click area 18 x 18 px (PR 35: it was the 10 px arrow)
    expect([Math.round(s.right - icon.right), Math.round(b.top + b.height / 2 - (s.top + s.height / 2)), Math.round(icon.width), [Math.round(b.width), Math.round(b.height)], getComputedStyle(back).color]).toEqual([22, 0, 10, [18, 18], 'rgb(93, 103, 120)']);
    fireEvent.click(back);
    expect(await screen.findByRole('button', { name: t('hits.item', 'RANGER_SOACCU', 1) })).toBeTruthy();
  });

  // safeguards 1.5.3 (F17): the boxes and options of Columns and of both Preferences are 13 px; the exit question (es, the longest
  // text, with mdb2sql_test) is 580 px wide with its text in ONE line (owner 13/12)
  // owner 13/12: search, found and not found share the Advanced Search tab in equal parts, 80 px each at least
  it('gives the 3 boxes of the Advanced Search the same height, 80 px at least', async () => {
    const t = (key, ...args) => translate('en', key, ...args);
    await page.viewport(1280, 1100); // tall enough for the 3 to pass the 80 px minimum
    mount('en');
    await open(t);
    fireEvent.click(screen.getByRole('tab', { name: 'Advanced Search' }));
    const h = ['.terms-text', '.terms-hits', '.terms-missing textarea'].map((s) => Math.round(document.querySelector(s).getBoundingClientRect().height));
    expect([Math.max(...h) - Math.min(...h) <= 1, Math.min(...h) >= 80]).toEqual([true, true]); // shortcut: this mount does not grow with the viewport (all 3 at 80), the share is checked on the exe photo
    // owner 13/12: before a search the list and the grid show empty; owner 17/12: both in one frame, the border of the
    // terms box and the not-found box (#8690a0, 4 px corners), and the faint line (--border) between them, as Rust
    const frames = ['.terms-hits .hits', '.terms-hits .table-container'].map((s) => document.querySelector(s));
    const border = (s) => ((st) => [st.borderTopWidth, st.borderTopColor, st.borderTopLeftRadius])(getComputedStyle(document.querySelector(s)));
    expect([['.terms-hits', '.terms-text', '.terms-missing textarea'].map(border), frames.map((f) => f && [getComputedStyle(f).borderTopWidth, Math.round(f.getBoundingClientRect().height) === h[1] - 2]), [getComputedStyle(frames[0]).borderRightWidth, getComputedStyle(frames[0]).borderRightColor]]).toEqual([Array(3).fill(['1px', 'rgb(134, 144, 160)', '4px']), [['0px', true], ['0px', true]], ['1px', 'rgb(213, 217, 224)']]);
    const [list, grid] = frames.map((f) => f.getBoundingClientRect()); // the list 220 px (with the line), the grid right after it
    expect([Math.round(list.width), Math.round(grid.left - list.right), document.querySelector('.terms-summary').textContent]).toEqual([220, 0, 'Found (0)']);
    // the table list 262 px wide, 16 px from the edge, the content 16 px after it, the 4 (1.5.3)
    const [nav, text] = ['.sidebar ul', '.terms-text'].map((s) => document.querySelector(s).getBoundingClientRect());
    expect([nav.left, nav.width, text.left - nav.right].map(Math.round)).toEqual([16, 262, 16]);
    const nf = document.querySelector('.terms-missing textarea'); // empty: not an input, as the found box (owner 13/12)
    expect([getComputedStyle(nf).pointerEvents, nf.tabIndex]).toEqual(['none', -1]);
    expect(getComputedStyle(document.querySelector('.terms-bar .info')).color).toBe(getComputedStyle(document.body).color); // mode line: text color, as the other 3
    expect(getComputedStyle(document.querySelector('.terms-result footer.info')).color).toBe(getComputedStyle(document.body).color); // owner 14/12: and the line under the grid
    // the summary and showing lines already take their line (the found box does not move with the result), as Python and Zig
    expect(['.terms-summary', '.terms-result footer.info'].map((s) => Math.round(document.querySelector(s)?.getBoundingClientRect().height ?? 0) > 10)).toEqual([true, true]);
  });

  // 1.5.3: the found list keeps 220 px with tables found, with none and in a 720 px window, as Python, Rust and Zig (it was
  // the width of the names up to 35%: 144 px at 720, collapsed with no table found)
  it('keeps the found list of the Advanced Search 220 px wide with and without tables found', async () => {
    const t = (key, ...args) => translate('en', key, ...args);
    const found = { terms: ['A'], repeated: 0, hits: [{ term: 'A', table: 'RANGER_SOACCU', rows: 1 }], tables: [{ table: 'RANGER_SOACCU', rows: 1 }], notFound: [] };
    let res = found;
    mount('en', { SearchTerms: async () => res, TermRows: async () => ({ columns: ['ID', 'NAME'], rows: [[1, 'Alpha']], more: false }) });
    await open(t);
    fireEvent.click(screen.getByRole('tab', { name: 'Advanced Search' }));
    fireEvent.change(document.querySelector('.terms-text'), { target: { value: 'A' } });
    const width = async (text) => {
      fireEvent.click(screen.getByRole('button', { name: 'Search' }));
      await waitFor(() => expect(document.querySelector('.terms-summary').textContent).toMatch(text));
      return Math.round(document.querySelector('.terms-hits .hits').getBoundingClientRect().width);
    };
    await page.viewport(1280, 800);
    const seen = [await width(/1 table/)];
    res = { ...found, hits: [], tables: [], notFound: ['A'] };
    seen.push(await width(/0 tables/));
    await page.viewport(720, 800);
    res = found;
    seen.push(await width(/1 table/));
    expect(seen).toEqual([220, 220, 220]);
  });

  // 1.5.11, the numbers of Python (terms_tab.py: 24 px a line and the line under them, half of the box at most, the × 18 px at
  // the padding of the fields, 6 px after the text; the bar 8 px between the items, 4 between its lines): the steps inside
  // the frame of the terms box, which keeps its height; a long step ends in "…"; New search | In results, Clear, Back and
  // Search in one line at 1264 px, the 3 buttons under it at 720; the rules of the empty box whole or not at all
  it.each([[1264, true], [720, false]])('lays out the steps over the terms and the line under them as Python (%i px)', async (width, oneLine) => {
    const t = (key, ...args) => translate('en', key, ...args);
    await page.viewport(width, 761);
    const answer = (terms, before) => ({ terms, repeated: 0, hits: [], tables: [{ table: 'RANGER_SOACCU', rows: 1 }], notFound: [], before });
    const rowsOf = async () => ({ columns: ['ID', 'NAME'], rows: [{ ID: 1, NAME: 'Alpha' }], more: false });
    mount('en', { SearchTerms: async (lines) => answer(lines), SearchSteps: async (before, lines) => answer(lines, before), TermRows: rowsOf, StepRows: rowsOf });
    document.querySelector('body > div').id = 'root'; // as the exe: the App 100% high
    await open(t);
    fireEvent.click(screen.getByRole('tab', { name: t('tab.terms') }));
    const at = (s) => document.querySelector(s).getBoundingClientRect();
    const round = (...values) => values.map((v) => Math.round(v) + 0); // + 0: never -0
    const [before, style] = [at('.terms-box').height, (s, k) => getComputedStyle(document.querySelector(s))[k]];
    const find = async (text) => {
      fireEvent.change(document.querySelector('.terms-text'), { target: { value: text } });
      fireEvent.click(screen.getByRole('button', { name: t('terms.search') }));
      await waitFor(() => expect(document.querySelector('.progress')).toBeNull());
    };
    await find('a '.repeat(150));
    fireEvent.click(screen.getByRole('radio', { name: t('terms.inResults') }));
    await new Promise((r) => requestAnimationFrame(() => requestAnimationFrame(r)));
    const [box, bar, line, name, x, text] = ['.terms-box', '.terms-steps', '.terms-steps li', '.terms-step', '.terms-step-x', '.terms-text'].map(at);
    const one = [round(box.height - before, bar.top - box.top, bar.height, line.height, text.top - bar.bottom, x.width, x.height, box.right - x.right, x.left - name.right, box.height - at('.terms-hits').height),
      style('.terms-step', 'paddingLeft'), document.querySelector('.terms-step').scrollWidth > Math.round(name.width), style('.terms-box', 'border'), style('.terms-text', 'borderWidth'), style('.terms-rules', 'visibility')];
    const [info, pair, ...buttons] = [...document.querySelector('.terms-bar').children].map((e) => e.getBoundingClientRect());
    const middle = (b) => b.top + b.height / 2;
    const row = [...round(pair.height, pair.left - info.right, buttons[1].left - buttons[0].right, buttons[2].left - buttons[1].right, box.right - buttons[2].right), Math.abs(middle(info) - middle(pair)) < 1,
      oneLine ? Math.round(buttons[0].left - pair.right) : Math.round(buttons[0].top - Math.max(info.bottom, pair.bottom)), new Set(buttons.map((b) => `${b.width}x${b.height}x${b.top}`)).size];
    await find('b');
    await find('c');
    const three = [Math.abs(at('.terms-steps').height - (at('.terms-box').height - 2) / 2) < 1, document.querySelector('.terms-steps').scrollHeight, Math.round(at('.terms-box').right - at('.terms-step-x').right)];
    await page.viewport(1280, 800);
    expect([one, row, three]).toEqual([
      [[0, 1, 25, 24, 0, 18, 18, 13, 6, 0], '12px', true, '1px solid rgb(134, 144, 160)', '0px', oneLine ? 'visible' : 'hidden'],
      [29, 8, 8, 8, 0, true, oneLine ? 8 : 4, 1],
      [true, 72, 13],
    ]);
  });

  // owner 31/12: the grid of the Advanced Search with the mark column of the Data tab (the box 13 px, the column as wide),
  // Only marked and Unmark all (as tall as the page buttons of the Data tab) at the right end of the line under it, in a second line
  // at 720 px, the first mark moves nothing at 1280; and the two questions about the marked rows whole in the box
  it.each(LANGS.flatMap((l) => [[l, 1280], [l, 720]]))('marks the rows of the Advanced Search as the Data tab and asks whole (%s, %i px)', async (lang, width) => {
    const t = (key, ...args) => translate(lang, key, ...args);
    await page.viewport(width, 800);
    mount(lang, {
      SearchTerms: async (terms) => ({ terms, repeated: 0, hits: [], tables: [{ table: 'RANGER_SOACCU', rows: 1234567 }], notFound: [] }),
      TermRows: async () => ({ columns: ['ID', 'NAME'], rows: [{ [ROWID]: 1, ID: 1, NAME: 'Alpha' }], more: true }),
    });
    await open(t);
    const mark = (grid) => [' td.mark', ' td.mark input'].map((s) => document.querySelector(grid + s)).map((e) => [e.offsetWidth, e.offsetHeight]);
    const data = mark('.table-container');
    fireEvent.click(screen.getByRole('tab', { name: t('tab.terms') }));
    fireEvent.change(document.querySelector('.terms-text'), { target: { value: 'Alpha' } });
    fireEvent.click(screen.getByRole('button', { name: t('terms.search') }));
    await waitFor(() => expect(document.querySelector('.terms-hits td.mark')).not.toBeNull());
    const lineHeight = () => document.querySelector('.terms-result footer').getBoundingClientRect().height;
    const before = lineHeight();
    fireEvent.click(document.querySelector('.terms-hits td.mark input'));
    const [line, only, off] = ['.terms-result footer', '.terms-result .only-marked', '.marks button'].map((s) => document.querySelector(s).getBoundingClientRect());
    const seen = [mark('.terms-hits'), Math.round(line.right - only.right - off.width), only.bottom <= line.bottom + 0.5, Math.round(line.right - off.right), off.height, width < 1280 || lineHeight() === before];
    for (const [button, title] of [['terms.copyRows', 'status.copy'], ['terms.save', 'exportAsk.title']]) {
      fireEvent.click(screen.getByRole('button', { name: t(button) }));
      seen.push(problems(await dialog(t(title))));
      fireEvent.keyDown(window, { key: 'Escape' });
      await waitFor(() => expect(screen.queryByRole('dialog')).toBeNull());
    }
    await page.viewport(1280, 800);
    expect(seen).toEqual([data, 12, true, 0, 24, true, [], []]);
  });

  // 1.5.3: before a run the SQL result is the empty frame, as wide as the SQL box, as Python and Rust (it had an empty
  // title strip; Zig only a line)
  it('shows the SQL result as an empty frame before a run, as wide as the SQL box', async () => {
    const t = (key, ...args) => translate('en', key, ...args);
    await page.viewport(1280, 800);
    mount('en');
    await open(t);
    fireEvent.click(screen.getByRole('tab', { name: 'SQL' }));
    const [box, frame] = ['.sql-bar textarea', '.table-container'].map((s) => document.querySelector(s));
    const [b, f] = [box, frame].map((e) => e.getBoundingClientRect());
    expect([frame.querySelector('table'), Math.round(f.left), Math.round(f.right), f.top > b.bottom, getComputedStyle(frame).borderTopWidth]).toEqual([null, Math.round(b.left), Math.round(b.right), true, '1px']);
  });

  // 1.5.3 (review 14/12): the count beside Run is the same in the 4 ("100+ rows, 3 columns" at the
  // limit, it was "(limit 100)"), in the text color and inside a 720 px window (the row did not wrap)
  it('keeps the SQL count beside Run inside a 720 px window, in the text color', async () => {
    const t = (key, ...args) => translate('en', key, ...args);
    await page.viewport(704, 761);
    const columns = ['ALPHA_LONG_NAME', 'BETA_LONG_NAME', 'GAMMA_LONG_NAME'];
    mount('en', { RunQuery: async () => ({ columns, rows: Array.from({ length: 100 }, (_, i) => [i, i, i]), more: true }) });
    await open(t);
    fireEvent.click(screen.getByRole('tab', { name: 'SQL' }));
    fireEvent.change(screen.getByLabelText('SQL'), { target: { value: 'select 1' } });
    fireEvent.click(screen.getByRole('button', { name: 'Run' }));
    const count = await waitFor(() => document.querySelector('.sql-info') ?? Promise.reject(new Error('no count')));
    expect([count.textContent, getComputedStyle(count).color === getComputedStyle(document.body).color, count.getBoundingClientRect().right <= innerWidth - 16]).toEqual(['100+ rows, 3 columns', true, true]);
  });

  it('draws the boxes of the dialogs at 13 px and the exit question at 580 px with one line of text', async () => {
    const t = (key, ...args) => translate('es', key, ...args);
    mount('es', { PendingConversion: async () => 'mdb2sql_test.accdb' });
    await open(t);
    const boxes = (d) => [...new Set([...d.querySelectorAll('input[type=checkbox], input[type=radio]')].map((i) => `${i.offsetWidth}x${i.offsetHeight}`))];
    fireEvent.click(screen.getByRole('button', { name: t('cols.button') })); const cols = boxes(await dialog(t('cols.title', 'RANGER_SOACCU'))); fireEvent.keyDown(window, { key: 'Escape' });
    pick(t('menu.settings'), t('menu.preferences')); const pd = await dialog(t('prefs.title')); const prefs = boxes(pd);
    // 1.5.3: the owner's 10/12 box (surface fill, control border, 2 px corner), not the native one (gray filled in dark)
    const check = getComputedStyle(pd.querySelector('input[type=checkbox]'));
    const radio = getComputedStyle(pd.querySelector('input[type=radio]'));
    const look = [check.appearance, check.backgroundColor, check.borderTopColor, check.borderTopLeftRadius, radio.appearance, radio.borderTopColor, radio.borderTopLeftRadius];
    fireEvent.keyDown(window, { key: 'Escape' });
    fireEvent.keyDown(window, { key: 'q', ctrlKey: true });
    const exit = await dialog(t('exit.title'));
    // owner 16/12 (request 108): the exit question had no title line, 105 px high (was 130); 16h30: in the 32 px strip again
    expect([cols, prefs, Math.round(exit.getBoundingClientRect().width), Math.round(exit.querySelector('p').getBoundingClientRect().height), Math.round(exit.getBoundingClientRect().height)]).toEqual([['13x13'], ['13x13'], 580, 20, 133]);
    expect(look).toEqual(['none', 'rgb(255, 255, 255)', 'rgb(134, 144, 160)', '2px', 'none', 'rgb(134, 144, 160)', '50%']);
  });

  // owner 16/12 16h30 (option 3): leaving with the converted Access file not saved asks in the strip "Database not saved",
  // "Save the converted SQLite of {name} before exiting?" (the name without .accdb), one line in its 580 px box with a long
  // name in the 3 languages; Save | Back, Exit as before
  it.each(LANGS)('asks Database not saved in the strip and one line with a long name (%s)', async (lang) => {
    const t = (key, ...args) => translate(lang, key, ...args);
    mount(lang, { PendingConversion: async () => '2026-11-13 DB3 com nome longo.accdb' });
    await open(t);
    fireEvent.keyDown(window, { key: 'q', ctrlKey: true });
    const exit = await dialog(t('exit.title'));
    const p = exit.querySelector('p');
    expect([exit.querySelector('.dialog-head h2')?.textContent, p.textContent, Math.round(p.getBoundingClientRect().height), Math.round(exit.getBoundingClientRect().width), problems(exit)]).toEqual([t('exit.title'), t('exit.text', '2026-11-13 DB3 com nome longo'), 20, 580, []]);
  });

  // 1.5.3 (owner 14/12): one table list rule in the 4 versions: the longest name and the Rows column, from 262 px up to
  // 35% of the window; a resized window brings the list back inside those limits
  it('fits the table list to the longest name, 262 px to 35% of the window, also after a resize', async () => {
    const t = (key, ...args) => translate('en', key, ...args);
    await page.viewport(1200, 800);
    mount('en', { LoadDatabase: async () => ['RANGER_SOACCU', `RANGER_${'X'.repeat(90)}`] });
    await open(t);
    const list = () => Math.round(document.querySelector('.sidebar ul').getBoundingClientRect().width);
    await waitFor(() => expect(list()).toBe(420));
    await page.viewport(900, 800);
    await waitFor(() => expect(list()).toBe(315));
    cleanup();
    mount('en'); // one short name: the minimum
    await open(t);
    await waitFor(() => expect(list()).toBe(262));
    await page.viewport(1280, 800);
  });

  // 1.5.3 (PR 34): the status bar menu measured inside the window like the other context menus (it kept a fixed
  // 220 px margin, wider than its 150 px box, and opened far from a click near the right edge)
  it('opens the status bar menu above a click near the right edge, 4 px from that edge', async () => {
    const t = (key, ...args) => translate('en', key, ...args);
    mount('en');
    await open(t);
    // in the app the status bar is the last line of the window (the test page is taller): a click 5 px above its bottom;
    // the menu ends at the click, as in Rust and Zig
    fireEvent.contextMenu(document.querySelector('.statusbar'), { clientX: innerWidth - 10, clientY: innerHeight - 5 });
    const menu = await waitFor(() => document.querySelector('.menu.context') ?? Promise.reject(new Error('no menu')));
    const box = menu.getBoundingClientRect();
    expect([Math.round(innerWidth - box.right), box.width >= 150, Math.round(box.bottom)]).toEqual([4, true, innerHeight - 5]);
  });

  // safeguards 1.5.3 (F50): Tab reaches the scope pair, Rows, Columns, the page arrows and the Log arrow, one focus ring at a time
  it('reaches the scope, Rows, Columns, the page arrows and the Log arrow with Tab, with one focus ring at a time', async () => {
    const t = (key, ...args) => translate('en', key, ...args);
    mount('en'); await open(t); await userEvent.keyboard('{Shift}');
    const [seen, rings] = [[], new Set()];
    for (let i = 0; i < 40; i++) { await userEvent.keyboard('{Tab}'); const a = document.activeElement; seen.push(a.getAttribute('aria-label') ?? (a.tagName === 'SELECT' ? 'Rows' : a.textContent.trim())); if (a !== document.body) rings.add(document.querySelectorAll(":focus-visible").length); }
    expect([['Current table', 'All tables', 'Rows', 'Columns', 'Next page', 'Show the log'].filter((n) => !seen.includes(n)), rings]).toEqual([[], new Set([1])]);
  });

  // PR 32, Tauri: the window has no minimum size; the 580 px exit question stays inside a 560 px one
  it('keeps the exit question inside a narrow window', async () => {
    const t = (key, ...args) => translate('en', key, ...args);
    await page.viewport(560, 800);
    mount('en', { PendingConversion: async () => 'mdb2sql_test.accdb' });
    await open(t);
    fireEvent.keyDown(window, { key: 'q', ctrlKey: true });
    expect(problems(await dialog(t('exit.title')))).toEqual([]);
  });

  // owner 16/12 22h3x (padronizar, ALVOS rows 20 and 21; decision 13 of 05/12): the places of Rust, measured on its exe at
  // 1280 x 800 (this 1264 x 761 page, pt-BR): the Data bar 8 px under the line of the tabs, the grid 8 px under the bar
  // (Rust 124 and 161; Go was 126 and 165), the Rows list 129 px wide as Rust's (6 px at its sides; Go was 133)
  it('puts the Data bar and the grid where Rust has them, the Rows list as wide', async () => {
    const t = (key, ...args) => translate('pt-BR', key, ...args);
    await page.viewport(1264, 761);
    mount('pt-BR');
    await open(t);
    const [line, bar, search, select, grid] = ['.view-tabs', '.content-bar', '.search', '.content-bar .field select', '.table-container'].map((s) => document.querySelector(s).getBoundingClientRect());
    const seen = [line.bottom, bar.top, search.top, grid.top, select.width].map(Math.round);
    // owner 17/12 ("tudo pelo Rust", measured on Rust in Edge, this page): the tabs 4 px apart (2 before), the search 27 px
    // high in the middle of the bar (125), the pair 216 and Columns 71 px wide (the 10 px sides of the bar buttons; 224 and 75)
    const tabs = [...document.querySelectorAll('.view-tabs > button')].map((b) => b.getBoundingClientRect());
    const rust = [tabs[1].left - tabs[0].right, search.height, ...['.content-bar .tabs', '.content-bar > button'].map((s) => document.querySelector(s).getBoundingClientRect().width)].map(Math.round);
    await page.viewport(1280, 800);
    expect([seen, rust]).toEqual([[116, 124, 125, 161, 129], [4, 27, 216, 71]]);
  });

  // owner 17/12: the progress box of the Advanced Search keeps one size while the table name of each step changes (it
  // starts at the widest text: the longest table name of the file), between 502 and 682 px as Rust and Python
  it('keeps the progress box of a search at one size through the table names', async () => {
    const t = (key, ...args) => translate('en', key, ...args);
    const longest = 'TABLE_WITH_A_VERY_LONG_NAME_FOR_THE_PROGRESS_BOX';
    let progress;
    window.runtime = { EventsOn: (name, cb) => (name === 'progress' && (progress = cb), () => {}) };
    mount('en', { LoadDatabase: async () => ['RANGER_SOACCU', 'A', longest], SearchTerms: () => new Promise(() => {}) });
    await open(t);
    fireEvent.click(screen.getByRole('tab', { name: t('tab.terms') }));
    fireEvent.change(document.querySelector('.terms-text'), { target: { value: 'a' } });
    fireEvent.click(screen.getByRole('button', { name: t('terms.search') }));
    const box = await waitFor(() => document.querySelector('.about.progress') ?? Promise.reject(new Error('no progress')));
    const sizes = new Set();
    for (const label of ['A', longest, 'RANGER_SOACCU']) {
      act(() => progress({ done: 1, total: 3, label }));
      await new Promise((r) => requestAnimationFrame(r));
      sizes.add(`${Math.round(box.getBoundingClientRect().width)}x${Math.round(box.getBoundingClientRect().height)}`);
    }
    delete window.runtime;
    const width = Math.round(box.getBoundingClientRect().width);
    expect([sizes.size, width >= 502 && width <= 682]).toEqual([1, true]);
    expect(widestText(['iiiiiiii', 'MMMM'])).toBe('MMMM'); // in pixels, not letters (PR 36)
  });

  // owner 17/12 ("tudo pelo Rust"; rows 5, 13, 15, 16 and 24 of the differences), the numbers of Rust in Edge on these pages
  // (1280 x 800 and 720 x 800 windows): the label and Exact | Contains with the 10 px sides; the text boxes (SQL too) with the padding of
  // the fields; the mode line breaks only between its items; at 704 px no scroll bar; How the search compares 640 px inside
  // its edges, the table cells 3 x 10, 8 px around the table and the list, 16 to Close; the Preferences tabs 30 px
  it.each([['pt-BR', 1264, 126, 682], ['es', 704, 139, 672]])('lays out the Advanced Search, How the search compares and the Preferences tabs as Rust (%s, %i px)', async (lang, width, head, howWidth) => {
    const t = (key, ...args) => translate(lang, key, ...args);
    await page.viewport(width, 761);
    mount(lang);
    document.querySelector('body > div').id = 'root'; // as the exe: the App 100% high (App.css), so the tab has its real height
    await open(t);
    fireEvent.click(screen.getByRole('tab', { name: t('tab.sql') }));
    const sqlPad = getComputedStyle(document.querySelector('.sql-bar textarea')).padding;
    fireEvent.click(screen.getByRole('tab', { name: t('tab.terms') }));
    const [tab, box, pair] = ['.terms', '.terms-box', '.terms-head .tabs'].map((s) => document.querySelector(s));
    const items = [...document.querySelectorAll('.terms-bar .info > span')];
    // 1.5.11: at 704 px New search | In results, Clear, Back and Search break into more lines (as Python), so there the tab
    // may scroll: only down, only because the 3 boxes are at their 80 px, and with the last Copy whole at the end
    const mayScroll = () => {
      const least = ['.terms-box', '.terms-hits', '.terms-missing textarea'].every((s) => Math.round(document.querySelector(s).getBoundingClientRect().height) === 80);
      tab.scrollTop = tab.scrollHeight;
      const whole = document.querySelector('.terms-missing button').getBoundingClientRect().bottom <= tab.getBoundingClientRect().bottom + 0.5;
      tab.scrollTop = 0;
      return width === 704 && least && whole && tab.scrollWidth <= tab.clientWidth;
    };
    const terms = [
      Math.round(pair.getBoundingClientRect().width),
      [...['.terms-text', '.terms-missing textarea'].map((s) => getComputedStyle(document.querySelector(s)).padding), sqlPad],
      items.map((s, i) => s.getClientRects().length === 1 && s.textContent.endsWith('·') === i < items.length - 1),
      [tab.scrollHeight <= tab.clientHeight || mayScroll(), tab.clientWidth === Math.round(box.getBoundingClientRect().width)],
    ];
    fireEvent.click(screen.getByRole('button', { name: t('terms.how') }));
    const how = await dialog(t('terms.how'));
    const [d, table, ul, close] = [how, how.querySelector('.how-table'), how.querySelector('ul'), how.querySelector(':scope > button')].map((e) => e.getBoundingClientRect());
    const cell = getComputedStyle(how.querySelector('td'));
    const howSeen = [Math.round(d.width), Math.round(d.height), cell.padding, cell.borderLeftWidth, Math.round(ul.top - table.bottom), Math.round(close.top - ul.bottom)];
    fireEvent.keyDown(window, { key: 'Escape' });
    pick(t('menu.settings'), t('menu.preferences'));
    const prefs = await dialog(t('prefs.title'));
    const prefsSeen = [prefs.querySelector('.view-tabs'), prefs.querySelector('[role=tab]'), prefs].map((e) => Math.round(e.getBoundingClientRect().height));
    await page.viewport(1280, 800);
    expect([terms, howSeen, prefsSeen]).toEqual([
      [head, Array(3).fill('4px 12px'), Array(3).fill(true), [true, true]],
      [howWidth, 455, '3px 10px', '0px', 8, 16], // 455: the 6 examples (3 a mode, owner 17/12), Rust measured 682 x 455.3 too
      [30, 29, 637],
    ]);
  });

  // ALVOS rows 12 and 11 (owner 16/12 22h3x, as Rust and Python): the Preferences of the tab 28 px from the last line to OK
  // (as Settings > Preferences; it was 14); the default button keeps the muted border while nothing in the box has the focus
  // (the exe captured in the background had no focus), the Tab takes it to a button and away to an option (owner 14/12)
  it('puts OK 28 px under the last line of the tab Preferences and keeps the default border with no focus', async () => {
    const t = (key, ...args) => translate('pt-BR', key, ...args);
    await page.viewport(1264, 761);
    mount('pt-BR');
    await open(t);
    fireEvent.click(screen.getByRole('tab', { name: t('tab.terms') }));
    fireEvent.click(screen.getByRole('button', { name: t('terms.preferences') }));
    const own = await dialog(t('terms.prefsTitle'));
    const last = [...own.querySelectorAll('label')].at(-1).getBoundingClientRect();
    const [ok, cancel] = own.querySelectorAll('.col-actions button');
    const border = (e) => getComputedStyle(e).borderTopColor;
    const seen = [Math.round(ok.getBoundingClientRect().top - last.bottom), border(ok)];
    document.activeElement.blur();
    seen.push(border(ok));
    cancel.focus();
    seen.push(border(ok), border(cancel));
    own.querySelector('input[type=radio]').focus();
    seen.push(border(ok));
    await page.viewport(1280, 800);
    const [muted, plain] = ['rgb(93, 103, 120)', 'rgb(134, 144, 160)'];
    expect(seen).toEqual([28, muted, muted, plain, muted, plain]);
  });
});
