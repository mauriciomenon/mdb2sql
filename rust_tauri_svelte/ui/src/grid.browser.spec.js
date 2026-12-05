// Medidas da grade num navegador de verdade (o Edge do sistema, como o dialogs.browser.spec.js): o jsdom nao mede
import { mount, unmount } from 'svelte';
import { afterEach, expect, test } from 'vitest';
import Grid from './Grid.svelte';
import './app.css';

let grid = null;
let host = null;
afterEach(() => {
  if (grid) unmount(grid);
  host?.remove();
  grid = host = null;
});
const frames = () => new Promise((resolve) => setTimeout(resolve, 80));

// dono 05/12 (C7): a grade termina numa linha inteira em qualquer altura da janela; a sobra fica fora dela
test('the grid ends on a whole row at any height, with and without the horizontal scroll bar', async () => {
  // o ajuste nao pode gerar o erro "ResizeObserver loop completed with undelivered notifications" do navegador
  const errors = [];
  const note = (event) => errors.push(event.message);
  window.addEventListener('error', note);
  host = document.createElement('div');
  host.style.cssText = 'display:flex;flex-direction:column;width:600px;height:403px';
  document.body.append(host);
  const rows = Array.from({ length: 80 }, (_, i) => ({ ID: i + 1, NAME: `name ${i}`, NOTE: 'x'.repeat(40) }));
  const columns = ['ID', 'NAME', 'NOTE'].map((name) => ({ name, type: name === 'ID' ? 'INTEGER' : 'VARCHAR' }));
  grid = mount(Grid, { target: host, props: { columns, rows, label: 'rows', emptyText: '', t: (key) => key, onstatus() {}, onerror() {} } });
  const box = host.querySelector('.grid');
  for (const [width, height] of [[600, 403], [600, 371], [600, 290], [240, 290]]) {
    host.style.width = `${width}px`;
    host.style.height = `${height}px`;
    await frames();
    const head = box.querySelector('thead').getBoundingClientRect().height;
    const row = box.querySelector('tbody tr').getBoundingClientRect().height;
    const left = (box.clientHeight - head) % row;
    expect([width, height, Math.min(left, row - left) < 0.6]).toEqual([width, height, true]);
    expect(box.getBoundingClientRect().bottom).toBeLessThanOrEqual(host.getBoundingClientRect().bottom);
    expect(host.getBoundingClientRect().bottom - box.getBoundingClientRect().bottom).toBeLessThan(row);
  }
  expect(box.scrollWidth).toBeGreaterThan(box.clientWidth); // a ultima medida foi com a barra horizontal
  window.removeEventListener('error', note);
  expect(errors).toEqual([]);
});
