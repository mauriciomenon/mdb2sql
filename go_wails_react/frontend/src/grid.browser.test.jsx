// Measures of the grid in a real browser (Edge, as dialogs.browser.test.jsx): jsdom has no layout
import { cleanup, fireEvent, render, screen } from '@testing-library/react';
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
  for (const [width, height] of [[1000, 603], [1000, 571], [1000, 490], [620, 490]]) {
    container.style.cssText = `width:${width}px;height:${height}px`;
    await frames();
    const head = box.querySelector('thead').getBoundingClientRect().height;
    const row = box.querySelector('tbody tr').getBoundingClientRect().height;
    const left = (box.clientHeight - head) % row;
    expect([width, height, Math.min(left, row - left) < 0.6]).toEqual([width, height, true]);
    expect(box.clientHeight).toBeGreaterThan(head + 3 * row); // the grid is on the screen, some rows high
  }
  expect(box.scrollWidth).toBeGreaterThan(box.clientWidth); // the last measure had the horizontal bar
  window.removeEventListener('error', note);
  expect(errors).toEqual([]);
});
