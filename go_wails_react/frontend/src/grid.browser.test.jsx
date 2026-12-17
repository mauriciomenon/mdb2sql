// Measures of the grid in a real browser (Edge, as dialogs.browser.test.jsx): jsdom has no layout
import { cleanup, fireEvent, render, screen, waitFor } from '@testing-library/react';
import { afterEach, expect, it } from 'vitest';
import { page } from 'vitest/browser';
import App from './App.tsx';

const COLS = ['ID', 'NAME', 'NOTE'];
const frames = () => new Promise((resolve) => setTimeout(resolve, 80));
afterEach(cleanup);

// the App with a fake Go and one table (ALPHA: `total` rows, `rows(offset)` a page) in a container styled `css`, opened
// by its path
async function openAlpha(rows, total, css = '', table = 'ALPHA') {
  const schema = COLS.map((name) => ({ name, type: name === 'ID' ? 'INTEGER' : 'TEXT', null: 'YES' }));
  window.go = { main: { App: { LoadDatabase: async () => [table], GetTableData: async (_t, _l, _f, _s, offset) => rows(offset), GetRowCount: async () => total, GetTableSchema: async () => schema, GetBootstrap: async () => ({ language: 'en' }), TableCounts: async () => [total] } } };
  const { container } = render(<App />);
  container.style.cssText = css;
  const path = await screen.findByLabelText('Database file (.accdb, .mdb, .sqlite, .duckdb)');
  fireEvent.change(path, { target: { value: 'C:\\db\\generated.sqlite' } });
  fireEvent.keyDown(path, { key: 'Enter' });
  return container;
}

// owner 10/12: the whole-row rule (C7 of 05/12) is gone: the grid fills its place at any height of the window (the last
// row may show cut); nothing is left under the line under it and nothing moves from one frame to the next
it('fills the place of the grid at any height, with and without the horizontal scroll bar', async () => {
  // nothing may raise the "ResizeObserver loop completed with undelivered notifications" error of the browser
  const errors = [];
  const note = (event) => errors.push(event.message);
  window.addEventListener('error', note);
  const container = await openAlpha(() => Array.from({ length: 80 }, (_, i) => ({ ID: i + 1, NAME: `name ${i}`, NOTE: 'x'.repeat(60) })), 80);
  await screen.findByText('name 0');
  const [box, line, bar] = ['.table-container', 'footer.info', '.statusbar'].map((s) => document.querySelector(s));
  const under = () => Math.round(bar.getBoundingClientRect().top - line.getBoundingClientRect().bottom); // line -> status box
  for (const [width, height] of [[1000, 603], [1000, 571], [1000, 490], [620, 490], [620, 380]]) {
    container.style.cssText = `width:${width}px;height:${height}px`;
    await waitFor(() => { // PR 32: waits for the measure, not a fixed time; 380: less than a row under the header
      const [head, row] = ['thead', 'tbody tr'].map((s) => box.querySelector(s).getBoundingClientRect().height);
      expect([width, height, under(), line.style.marginBottom]).toEqual([width, height, 4, '']); // nothing left under the line
      expect(box.clientHeight).toBeGreaterThan(height > 380 ? head + 3 * row : head - 0.6);
      expect([width, box.scrollWidth > box.clientWidth]).toEqual([width, width === 620]); // the bar only at 620 px
    });
    // every frame, not the 1st and the 9th: a 2-frame swing comes back to the same value (cubic 4906793638)
    const seen = [box.getBoundingClientRect().height]; for (let i = 0; i < 8; i++) { await new Promise(requestAnimationFrame); seen.push(box.getBoundingClientRect().height); }
    expect([width, height, [...new Set(seen)], under()]).toEqual([width, height, [seen[0]], 4]); // owner 09/12: it flickered
  }
  window.removeEventListener('error', note);
  expect(errors).toEqual([]);
});

// owner 07/12: the widths do not change on the next pages (session: measured on the first page, a longer value is cut)
it('keeps the widths of the opening page on the next pages', async () => {
  const rows = (offset) => Array.from({ length: 100 }, (_, i) => ({ ID: offset + i + 1, NAME: 'n', NOTE: offset === 100 && i === 6 ? 'y'.repeat(50) : 'x' }));
  await openAlpha(rows, 300, 'width:1200px;height:600px');
  await screen.findByText('ALPHA: rows 1 to 100 of 300');
  await frames();
  const w = (col) => document.querySelector(`th[title="${col}"]`).getBoundingClientRect().width;
  const cell = (start) => [...document.querySelectorAll('td')].find((td) => td.textContent.startsWith(start));
  const [name, note] = [w('NAME'), w('NOTE')];
  for (const shown of ['rows 101 to 200', 'rows 201 to 300']) {
    fireEvent.click(screen.getByRole('button', { name: 'Next page' }));
    await screen.findByText(`ALPHA: ${shown} of 300`);
    await frames();
    expect([w('NAME'), w('NOTE')]).toEqual([name, note]);
    if (shown === 'rows 101 to 200') expect(cell('yyy').scrollWidth > cell('yyy').clientWidth).toBe(true); // cut
  }
  fireEvent.click(document.querySelector('th[title="ID"]')); await waitFor(() => { const [th, td, name] = [document.querySelector('th[title="ID"]'), document.querySelector('td.num'), document.createRange()]; name.selectNodeContents(th.firstChild); const [b, a, s] = [th.getBoundingClientRect(), th.querySelector('.sort-mark:not(.off)').getBoundingClientRect(), getComputedStyle(td)]; expect([Math.round(b.right - a.right), a.left - name.getBoundingClientRect().right >= 1.5, getComputedStyle(th).paddingRight, s.paddingLeft, s.paddingRight]).toEqual([3, true, '14px', '5px', '5px']); }); // owner 10/12: 5 px each side; the arrow in the 14 px right padding of the title, 3 px from the line, clear of the name
});

// owner 10/12: the line under the Data grid at its least (the text + 2 px over and under it; the page arrows as tall,
// 34 px wide, in the text color), 4 px under the grid and 4 px over the status box (no remainder), which keeps 16 px
// from the sides and 6 from the bottom, its text muted; the Log arrow is drawn (Python's: 10 x 6 px); the tabs 4 px under the top bar
it('gives the line under the Data grid and the status box the least room and draws the Log arrow', async () => {
  const all = await openAlpha(() => [{ ID: 1, NAME: 'n', NOTE: 'x' }, { ID: 2, NAME: 'n', NOTE: 'x' }], 2, 'width:944px;height:539px');
  await screen.findByText('ALPHA: rows 1 to 2 of 2');
  const [grid, line, arrow, bar, toggle, tabs, top] = ['.table-container', 'footer.info', '.pager button', '.statusbar', '.statusbar .log-toggle', '.view-tabs', '.top'].map((s) => document.querySelector(s));
  const box = (el) => el.getBoundingClientRect();
  await waitFor(() => expect([box(line).top - box(grid).bottom, box(line).height, box(arrow).height, box(arrow).width, box(bar).top - box(line).bottom].map(Math.round)).toEqual([4, 24, 24, 34, 4]));
  expect([box(bar).left - box(all).left, box(all).right - box(bar).right, box(all).bottom - box(bar).bottom, box(bar).height, box(tabs).top - box(top).bottom].map(Math.round)).toEqual([16, 16, 6, 30, 4]);
  const drawn = box(toggle.querySelector('svg') ?? toggle);
  expect([toggle.textContent.trim(), drawn.width, drawn.height, getComputedStyle(bar).color, getComputedStyle(arrow).color]).toEqual(['', 10, 6, 'rgb(93, 103, 120)', getComputedStyle(document.body).color]); // the status text muted #5d6778 (the line under the grid is the text color since 14/12)
});

// safeguards 1.5.3, the measures the other three also take, at 1280 and 720 px (a long table name at 720): F02 the page arrows at the
// right end, F10 the last column as wide as its content, F11 the search 27 px inside the 29 px of the Rows box (17/12, as Rust), F22 the Rows label in the text
// color, F27 title 28 and row 27, F28 plain left titles, F31 the scope pair glued, F32 text that can be selected, F33 16 px sides,
// F36 the border of the buttons and boxes, F53 a long name wraps, F62 the tabs keep their colors without focus, F63 Columns on the left
it.each([[1280, 'ALPHA'], [720, 'LONG_'.repeat(14)]])('measures the Data bar, the grid and the line under it (%i px, table %s)', async (width, name) => {
  await page.viewport(width, 800);
  await openAlpha(() => [{ ID: 1, NAME: 'n', NOTE: 'x' }, { ID: 2, NAME: 'n', NOTE: 'x' }], 300, '', name);
  await screen.findByText(`${name}: rows 1 to 2 of 300`); await frames();
  const [$, box] = [(s) => document.querySelector(s), (el) => el.getBoundingClientRect()], css = (el, ...k) => k.map((p) => getComputedStyle(el)[p]);
  const [bar, search, rows, cols, grid, foot, text] = ['.content-bar', '.search', '.field select', '.content-bar > button', '.table-container', 'footer.info', '.info-text'].map($);
  const [scope, ths, tabs] = [[...document.querySelectorAll('.tabs[role=radiogroup] button')], [...document.querySelectorAll('th[scope=col]')], $('.view-tabs')];
  // F11; owner 17/12 ("tudo pelo Rust"): the search 27 px and the two of the pair 27 inside its 29 px box, as Rust
  expect([search, rows, cols, ...scope, scope[0].parentElement].map((e) => Math.round(box(e).height))).toEqual([27, 29, 29, 27, 27, 29]);
  expect([box(cols).top > box(search).top + 5, Math.min(box(rows.parentElement).left, box(cols).left) === box(bar).left || width === 1280]).toEqual([width === 720, true]); // F63
  expect(['.pager button', '.pager button:last-child'].map((q, i) => Math.round(box(foot).right - box($(q))[i ? 'right' : 'left']))).toEqual([72, 0]); // F02
  expect([text.scrollWidth <= text.clientWidth, css(text, 'textOverflow', 'userSelect')[0] !== 'ellipsis', box(text).height > 30]).toEqual([true, true, width === 720]); // F53
  expect([ths.at(-1).getBoundingClientRect().width < 90, box(ths.at(-1)).right < box(grid).right - 20, ths.map((th) => css(th, 'fontWeight', 'textAlign').join())]).toEqual([true, true, Array(3).fill('400,left')]); // F10, F28
  expect([...document.querySelectorAll('.table-head span')].map((s) => css(s, 'fontWeight')[0] + ',' + css(s, 'textAlign')[0].replace('start', 'left'))).toEqual(['400,left', '400,left']);
  expect([Math.round(box(ths[0]).height), Math.round(box($('tbody tr')).height), Math.round(box($('.sidebar ul')).left), Math.round(innerWidth - box(grid).right)]).toEqual([28, 27, 16, 16]); // F27, F33
  // F31; owner 17/12: the two in one box with the round corners, a line of its border between them, as Rust .scope
  expect([Math.round(box(scope[1]).left - box(scope[0]).right), css(scope[0].parentElement, 'borderTopLeftRadius', 'overflow'), css(scope[0], 'borderTopLeftRadius', 'borderLeftWidth'), css(scope[1], 'borderTopRightRadius', 'borderLeftWidth')]).toEqual([0, ['4px', 'hidden'], ['0px', '0px'], ['0px', '1px']]);
  expect([rows.parentElement, rows].map((e) => css(e, 'color', 'fontWeight').join())).toEqual(Array(2).fill(`${css(document.body, 'color')[0]},400`)); // F22
  expect([foot, text, $('.field'), $('.statusbar'), $('.status')].map((e) => css(e, 'userSelect')[0])).not.toContain('none'); // F32
  const border = () => [cols, search, rows, $('.sidebar input')].map((e) => css(e, 'borderTopColor')[0]);
  const colors = () => [css(tabs, 'borderBottomColor'), ...[...tabs.querySelectorAll('button')].map((b) => css(b, 'color', 'borderBottomColor', 'backgroundColor'))];
  const tab = tabs.querySelector('[aria-selected="true"]'); tab.focus(); // cubic 4906793769: o blur da janela nao muda estilo nenhum; o da aba muda
  const [lit, focused] = [border(), colors()]; window.dispatchEvent(new Event('blur')); tab.blur(); // F36, F62
  document.documentElement.dataset.theme = 'dark'; const dark = border(); document.documentElement.dataset.theme = 'light';
  expect([lit, dark, colors()]).toEqual([Array(4).fill('rgb(134, 144, 160)'), Array(4).fill('rgb(103, 112, 128)'), focused]);
  expect([...document.querySelectorAll('td.mark input')].map((i) => `${i.offsetWidth}x${i.offsetHeight}`)).toEqual(['13x13', '13x13']); // F13 / F17 in the grid
});

// safeguards 1.5.3 (F57, F64): the Schema grid has 6 px more at each side of its titles and cells than the others; the Schema, SQL
// and Advanced Search tabs have no second scroll bar around the grid (nothing between it and the page scrolls, nothing sideways)
it('keeps 6 px more in the Schema grid and no extra scroll bar beside the grid of the Schema, SQL and Advanced Search tabs', async () => {
  await page.viewport(1280, 800);
  await openAlpha(() => [{ ID: 1, NAME: 'n', NOTE: 'x' }], 1);
  await screen.findByText('ALPHA: row 1 of 1'); await frames();
  const pads = () => [...document.querySelectorAll('th[scope=col], td:not(.n):not(.mark)')].map((c) => getComputedStyle(c).paddingLeft + getComputedStyle(c).paddingRight);
  const data = pads(); const main = document.querySelector('main'); const extra = [];
  for (const tab of ['Schema', 'SQL', 'Advanced Search']) {
    fireEvent.click(screen.getByRole('tab', { name: tab })); await frames();
    if (tab === 'Schema') expect([new Set(data).size, data[0], new Set(pads())]).toEqual([2, '5px14px', new Set(['11px11px'])]);
    for (let e = document.querySelector('.table-container, .terms')?.parentElement; e && e !== main.parentElement; e = e.parentElement) if (e.scrollHeight > e.clientHeight + 1 || e.scrollWidth > e.clientWidth + 1) extra.push(`${tab} ${e.className}`);
  }
  expect([extra, document.documentElement.scrollWidth <= innerWidth, document.documentElement.scrollHeight <= innerHeight]).toEqual([[], true, true]);
});

// owner 14/12: the table ends at its last column, in the place of the grid as before: the empty cell after it has the
// plain list background with no title, stripe or row line (the stripe stays on the row up to the last column); only
// the line that closes the last column, in both themes
it('ends the grid at its last column: after it only the list background and the closing line', async () => {
  await page.viewport(1280, 800);
  await openAlpha(() => [{ ID: 1, NAME: 'n', NOTE: 'x' }, { ID: 2, NAME: 'n', NOTE: 'x' }], 2);
  await screen.findByText('ALPHA: rows 1 to 2 of 2'); await frames();
  const [last, grid] = [document.querySelector('th[scope=col]:last-of-type'), document.querySelector('.table-container')];
  expect(last.getBoundingClientRect().right < grid.getBoundingClientRect().right - 20).toBe(true);
  const after = () => ['thead tr', 'tbody tr:nth-child(1)', 'tbody tr:nth-child(2)'].map((s) => ['backgroundColor', 'borderBottomWidth', 'borderLeftColor'].map((k) => getComputedStyle(document.querySelector(s), '::after')[k]).join());
  const look = () => [after(), getComputedStyle(document.querySelector('tbody tr:nth-child(2)')).backgroundColor];
  const light = look(); document.documentElement.dataset.theme = 'dark'; const dark = look(); document.documentElement.dataset.theme = 'light';
  expect([light, dark]).toEqual([[Array(3).fill('rgb(255, 255, 255),0px,rgb(216, 220, 226)'), 'rgb(242, 244, 247)'], [Array(3).fill('rgb(27, 31, 36),0px,rgb(44, 50, 58)'), 'rgb(38, 43, 50)']]);
});
