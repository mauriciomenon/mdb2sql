// Measures of the grid in a real browser (Edge, as dialogs.browser.test.jsx): jsdom has no layout
import { cleanup, fireEvent, render, screen, waitFor } from '@testing-library/react';
import { afterEach, expect, it } from 'vitest';
import App from './App.tsx';

const COLS = ['ID', 'NAME', 'NOTE'];
const frames = () => new Promise((resolve) => setTimeout(resolve, 80));
afterEach(cleanup);

// owner 05/12 (C7): the grid ends on a whole row at any height of the window; what is left stays out of it
it('ends the grid on a whole row at any height, with and without the horizontal scroll bar', async () => {
  window.go = {
    main: {
      App: {
        LoadDatabase: async () => ['ALPHA'],
        GetTableData: async () => Array.from({ length: 80 }, (_, i) => ({ ID: i + 1, NAME: `name ${i}`, NOTE: 'x'.repeat(60) })),
        GetRowCount: async () => 80,
        GetTableSchema: async () => COLS.map((name) => ({ name, type: name === 'ID' ? 'INTEGER' : 'TEXT', null: 'YES' })),
        GetBootstrap: async () => ({ language: 'en' }),
        TableCounts: async () => [80],
      },
    },
  };
  // the fit must not raise the "ResizeObserver loop completed with undelivered notifications" error of the browser
  const errors = [];
  const note = (event) => errors.push(event.message);
  window.addEventListener('error', note);
  const { container } = render(<App />);
  const path = await screen.findByLabelText('Database file (.accdb, .mdb, .sqlite, .duckdb)');
  fireEvent.change(path, { target: { value: 'C:\\db\\generated.sqlite' } });
  fireEvent.keyDown(path, { key: 'Enter' });
  await screen.findByText('name 0');
  const box = document.querySelector('.table-container');
  for (const [width, height] of [[1000, 603], [1000, 571], [1000, 490], [620, 490], [620, 380]]) {
    container.style.cssText = `width:${width}px;height:${height}px`;
    await waitFor(() => { // PR 32: waits for the measure, not a fixed time; 380: less than a row under the header
      const [head, row] = ['thead', 'tbody tr'].map((s) => box.querySelector(s).getBoundingClientRect().height);
      const left = (box.clientHeight - head) % row;
      expect([width, height, Math.min(left, row - left) < 0.6]).toEqual([width, height, true]);
      expect(box.clientHeight).toBeGreaterThan(height > 380 ? head + 3 * row : head - 0.6);
      expect([width, box.scrollWidth > box.clientWidth]).toEqual([width, width === 620]); // the bar only at 620 px
    });
  }
  window.removeEventListener('error', note);
  expect(errors).toEqual([]);
});

// owner 07/12: the widths do not change on the next pages (session: measured on the first page, a longer value is cut)
it('keeps the widths of the opening page on the next pages', async () => {
  const rows = (offset) => Array.from({ length: 100 }, (_, i) => ({ ID: offset + i + 1, NAME: 'n', NOTE: offset === 100 && i === 6 ? 'y'.repeat(50) : 'x' }));
  window.go = {
    main: {
      App: {
        LoadDatabase: async () => ['ALPHA'],
        GetTableData: async (_t, _l, _f, _s, offset) => rows(offset),
        GetRowCount: async () => 300,
        GetTableSchema: async () => COLS.map((name) => ({ name, type: name === 'ID' ? 'INTEGER' : 'TEXT', null: 'YES' })),
        GetBootstrap: async () => ({ language: 'en' }),
        TableCounts: async () => [300],
      },
    },
  };
  const { container } = render(<App />);
  container.style.cssText = 'width:1200px;height:600px';
  const path = await screen.findByLabelText('Database file (.accdb, .mdb, .sqlite, .duckdb)');
  fireEvent.change(path, { target: { value: 'C:\\db\\generated.sqlite' } });
  fireEvent.keyDown(path, { key: 'Enter' });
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
});
