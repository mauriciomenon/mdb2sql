// Medidas da grade num navegador de verdade (o Edge do sistema, como o dialogs.browser.spec.js): o jsdom nao mede
import { mount, unmount } from 'svelte';
import { afterEach, expect, test, vi } from 'vitest';
import Grid from './Grid.svelte';
import './app.css';

let grid = null;
let host = null;
afterEach(() => {
  if (grid) unmount(grid);
  host?.remove();
  grid = host = null;
});

// dono 10/12: a regra da linha inteira (C7 de 05/12) saiu: a grade ocupa o lugar todo em qualquer altura da janela (a
// ultima linha pode ficar cortada), nada sobra embaixo dela e ela nao se mexe de um quadro para o outro
test('the grid fills its place at any height, with and without the horizontal scroll bar', async () => {
  // nada na grade pode gerar o erro "ResizeObserver loop completed with undelivered notifications" do navegador
  const errors = [];
  const note = (event) => errors.push(event.message);
  window.addEventListener('error', note);
  host = document.createElement('div');
  host.style.cssText = "display:flex;flex-direction:column;width:600px;height:403px;font:14px/1.4 'Segoe UI'"; // do App
  document.body.append(host);
  const rows = Array.from({ length: 80 }, (_, i) => ({ ID: i + 1, NAME: `name ${i}`, NOTE: 'x'.repeat(40) }));
  const columns = ['ID', 'NAME', 'NOTE'].map((name) => ({ name, type: name === 'ID' ? 'INTEGER' : 'VARCHAR' }));
  grid = mount(Grid, { target: host, props: { columns, rows, label: 'rows', emptyText: '', t: (key) => key, onstatus() {}, onerror() {} } });
  const box = host.querySelector('.grid');
  for (const [width, height] of [[600, 403], [600, 371], [600, 290], [240, 290], [240, 55]]) {
    host.style.width = `${width}px`;
    host.style.height = `${height}px`;
    await vi.waitFor(() => { // PR 32: espera a medida, nao um tempo fixo; 55: menos de 1 linha sob o cabecalho
      const head = box.querySelector('thead').getBoundingClientRect().height;
      expect([width, height, box.clientHeight > head - 0.6]).toEqual([width, height, true]); // o cabecalho inteiro
      expect([width, height, host.getBoundingClientRect().bottom - box.getBoundingClientRect().bottom]).toEqual([width, height, 0]); // nada sobra
      expect([width, box.scrollWidth > box.clientWidth]).toEqual([width, width === 240]); // a barra so com 240 px
    });
    // todo quadro, nao o 1o e o 9o: uma oscilacao de 2 quadros volta ao mesmo valor (cubic 4906793638)
    const seen = [box.getBoundingClientRect().height]; for (let i = 0; i < 8; i++) { await new Promise(requestAnimationFrame); seen.push(box.getBoundingClientRect().height); }
    expect([width, height, [...new Set(seen)], box.style.marginBottom]).toEqual([width, height, [seen[0]], '']); // dono 09/12: oscilava
  }
  window.removeEventListener('error', note);
  expect(errors).toEqual([]);
});

// dono 10/12: 5 px de cada lado; a seta no respiro da direita do titulo (14 px), a 3 px da linha, sem cobrir o nome
test('the sort arrow sits in the right padding of the title, clear of the name', () => {
  host = Object.assign(document.createElement('div'), { style: "display:flex;flex-direction:column;width:600px;height:300px;font:14px/1.4 'Segoe UI'" });
  document.body.append(host), (grid = mount(Grid, { target: host, props: { columns: [{ name: 'ID', type: 'INTEGER' }], rows: [{ ID: 100 }], label: 'rows', emptyText: '', t: (key) => key, onstatus() {}, onerror() {}, onsort() {}, sort: { column: 'ID', desc: false } } }));
  const [th, name] = [host.querySelector('th[data-c]'), document.createRange()], cell = getComputedStyle(host.querySelector('td[data-c]'));
  name.selectNodeContents(th.querySelector('.sort-head').firstChild);
  const [b, a] = [th.getBoundingClientRect(), th.querySelector('.arrow-place').getBoundingClientRect()];
  expect([Math.round(b.right - a.right), a.left - name.getBoundingClientRect().right >= 1.5, getComputedStyle(th).paddingRight, cell.paddingLeft, cell.paddingRight]).toEqual([3, true, '14px', '5px', '5px']);
});
