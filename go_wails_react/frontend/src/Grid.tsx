// The grid
import { useEffect, useRef } from 'react';
import './Grid.css';
import type { AppCtx } from './App';
import { gridText } from './logic';

// the grid of the Data, SQL and Advanced Search tabs
export function Grid({ app }: { app: AppCtx }) {
  const { sel, setMenu, setOpenMenu, setSel, setWidths, showNull, sort, t, view, colStyle, gridRows, isMarked } = app;
  const { numericCols, decimalCols, shownColumns, sortBy, toggleMark, limit, onlyMarked, page } = app;
  // the number of the first row: the Data page starts at page * limit + 1 (101, 102... on page 2); the others at 1
  const first = view === 'data' && !onlyMarked ? page * limit + 1 : 1;
  // dragging the right edge of a Data header sets the column width (header menu > Size column to fit undoes it)
  function startColResize(e: React.MouseEvent<HTMLElement>, col: string) {
    e.preventDefault();
    e.stopPropagation();
    const startX = e.clientX;
    const startW = e.currentTarget.parentElement!.getBoundingClientRect().width;
    const move = (ev: MouseEvent) => setWidths((old) => ({ ...old, [col]: Math.max(24, Math.round(startW + ev.clientX - startX)) }));
    const up = () => {
      window.removeEventListener('mousemove', move);
      window.removeEventListener('mouseup', up);
    };
    window.addEventListener('mousemove', move);
    window.addEventListener('mouseup', up);
  }
  const nullText = showNull ? t('cell.null') : '';
  // owner 05/12 (C7): the grid ends on a whole row; what is left of the height (less than a row) becomes a margin
  // under it. Measured on the screen (header, row, horizontal bar), at every change of size of the area
  const tableRef = useRef<HTMLTableElement>(null);
  useEffect(() => {
    const table = tableRef.current;
    const box = table?.parentElement;
    if (!table || !box || typeof ResizeObserver === 'undefined') return;
    const fit = () => {
      const row = table.querySelector('tbody tr')?.getBoundingClientRect().height;
      const head = table.querySelector('thead')!.getBoundingClientRect().height;
      const inner = box.clientHeight + parseFloat(box.style.marginBottom || '0'); // the height without the margin set
      const left = row && inner > head + row ? (inner - head) % row : 0;
      box.style.marginBottom = `${row && row - left < 0.5 ? 0 : left}px`;
    };
    // in the next frame: changing the size inside the observer is the "ResizeObserver loop" error of the browser
    let frame = 0;
    const watch = new ResizeObserver(() => {
      cancelAnimationFrame(frame);
      frame = requestAnimationFrame(fit);
    });
    watch.observe(box);
    watch.observe(table); // other rows, another width (the horizontal bar comes or goes)
    return () => {
      cancelAnimationFrame(frame);
      watch.disconnect();
    };
  }, []);
  return (
    <table ref={tableRef}>
      <thead>
        <tr>
          {/* the row number (as the Python version), no title; not read as a data cell */}
          <th className="n" aria-hidden="true" />
          {/* Data: the narrow column of the boxes that mark rows, no title (its tip says what it is) */}
          {view === 'data' && <th className="mark" title={t('mark.tip')} />}
          {shownColumns.map((col) => (
            <th
              key={col}
              scope="col"
              className={numericCols.has(col) ? 'num' : undefined}
              style={colStyle(col)}
              title={col}
              aria-sort={view === 'data' && sort?.column === col ? (sort.desc ? 'descending' : 'ascending') : undefined}
              onClick={view === 'data' ? (e) => !(e.target as HTMLElement).classList.contains('col-resize') && sortBy(col) : undefined}
              onContextMenu={
                view === 'data'
                  ? (e) => {
                      e.preventDefault();
                      setOpenMenu(null);
                      setMenu({ x: e.clientX, y: e.clientY, header: col });
                    }
                  : undefined
              }
            >
              {col}
              {view === 'data' && sort?.column === col && <span className="sort-mark" aria-hidden="true">{sort.desc ? ' ▼' : ' ▲'}</span>}
              {view === 'data' && <span className="col-resize" onMouseDown={(e) => startColResize(e, col)} />}
            </th>
          ))}
        </tr>
      </thead>
      <tbody>
        {gridRows.map((row, idx) => (
          <tr key={idx} className={sel?.row === row ? 'selected' : undefined}>
            <td className="n" aria-hidden="true">{first + idx}</td>
            {view === 'data' && (
              <td className="mark">
                <input type="checkbox" aria-label={t('mark.tip')} checked={isMarked(row)} onChange={() => toggleMark(row)} />
              </td>
            )}
            {shownColumns.map((col) => (
              <td
                key={col}
                className={typeof row[col] === 'number' || (decimalCols.has(col) && row[col] != null) ? 'num' : undefined}
                style={colStyle(col)}
                aria-selected={sel?.row === row && sel.col === col ? 'true' : undefined}
                tabIndex={-1} // focusable: keyboard and UI Automation can select a cell and open its menu (menu key)
                onFocus={() => setSel({ row, col })}
                onClick={() => setSel({ row, col })}
                onContextMenu={(e) => {
                  e.preventDefault();
                  setOpenMenu(null);
                  setSel({ row, col });
                  // the menu key may report no position: open the menu under the cell
                  const r = e.currentTarget.getBoundingClientRect();
                  setMenu(e.clientX || e.clientY ? { x: e.clientX, y: e.clientY } : { x: r.left + 8, y: r.bottom });
                }}
              >
                {gridText(row[col], nullText)}
              </td>
            ))}
          </tr>
        ))}
      </tbody>
    </table>
  );
}
