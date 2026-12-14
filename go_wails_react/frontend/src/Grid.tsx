// The grid
import { useLayoutEffect, useRef, useState } from 'react';
import './Grid.css';
import type { AppCtx } from './App';
import { dragFrom, gridText } from './logic';

// the widths dragged in each grid but Data (by tab) while its columns stay the same, as Python, Rust and Zig keep one per
// grid; outside the component, which the SQL tab with no result unmounts
const dragged = new Map<string, { of: string[]; w: Record<string, number> }>();

// the grid of the Data, Schema, SQL and Advanced Search tabs
export function Grid({ app }: { app: AppCtx }) {
  const { sel, setMenu, setOpenMenu, setSel, setWidths, showNull, sort, t, view, colStyle, gridRows, isMarked, widths } = app;
  const { numericCols, decimalCols, shownColumns, sortBy, toggleMark, limit, onlyMarked, page } = app;
  // the number of the first row: the Data page starts at page * limit + 1 (101, 102... on page 2); the others at 1
  const first = view === 'data' && !onlyMarked ? page * limit + 1 : 1;
  // dragging the right edge of a header sets the column width in every grid, as Python, Rust and Zig (1.5.3: only in
  // Data). The Data widths live in the app (header menu > Size column to fit undoes them); the other grids keep theirs
  // until their columns change (another table, SQL result or found table)
  const [, redraw] = useState(0);
  const kept = dragged.get(view);
  const own = view === 'data' ? widths : kept?.of === shownColumns ? kept.w : {};
  function startColResize(e: React.MouseEvent<HTMLElement>, col: string) {
    e.stopPropagation();
    const startW = e.currentTarget.parentElement!.getBoundingClientRect().width;
    const [of, grid] = [shownColumns, view];
    const set = (w: number) => {
      if (grid === 'data') return setWidths((old) => ({ ...old, [col]: w }));
      const k = dragged.get(grid);
      dragged.set(grid, { of, w: { ...(k?.of === of ? k.w : {}), [col]: w } });
      redraw((n) => n + 1);
    };
    dragFrom(e, (dx) => set(Math.max(24, Math.round(startW + dx))));
  }
  const nullText = showNull ? t('cell.null') : '';
  const tableRef = useRef<HTMLTableElement>(null);
  // owner 07/12 (no width change on another page or order): a Data column with no width yet (the table just opened, Size
  // column to fit, a column shown again) takes the width the browser gives it for the rows on screen, before the paint
  useLayoutEffect(() => {
    if (view !== 'data') return;
    const measured: Record<string, number> = {};
    tableRef.current?.querySelectorAll<HTMLElement>('th[scope="col"]').forEach((th) => {
      // up: a rounded down width would cut the widest value (border-box, App.css: the width style is the whole cell)
      const w = widths[th.title] ? 0 : Math.ceil(th.getBoundingClientRect().width);
      if (w > 0) measured[th.title] = w; // 0: nothing laid out (jsdom), nothing to keep
    });
    if (Object.keys(measured).length) setWidths((old) => ({ ...old, ...measured }));
  }, [view, gridRows, shownColumns, widths, setWidths]);
  return (
    <table ref={tableRef} className={view === 'schema' ? 'schema' : undefined}>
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
              style={colStyle(own[col])}
              title={col}
              aria-sort={view === 'data' && sort?.column === col ? (sort.desc ? 'descending' : 'ascending') : undefined}
              onClick={view === 'data' ? (e) => !(e.target as HTMLElement).classList.contains('col-resize') && sortBy(col) : undefined}
              // the keyboard sorts too, as the title button of Tauri: Tab reaches the title, Enter or Space sorts
              tabIndex={view === 'data' ? 0 : undefined}
              onKeyDown={view === 'data' ? (e) => (e.key === 'Enter' || e.key === ' ') && (e.preventDefault(), e.stopPropagation(), sortBy(col)) : undefined}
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
              {/* the place of the arrow in every column, shown only on the sorted one: sorting changes no width (owner 07/12) */}
              {view === 'data' && (
                <span className={sort?.column === col ? 'sort-mark' : 'sort-mark off'} aria-hidden="true">
                  {sort?.column === col && sort.desc ? ' ▼' : ' ▲'}
                </span>
              )}
              <span className="col-resize" onMouseDown={(e) => startColResize(e, col)} />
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
                style={colStyle(own[col])}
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
