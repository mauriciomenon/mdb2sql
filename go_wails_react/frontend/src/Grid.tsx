// The grid
import { useEffect, useLayoutEffect, useRef } from 'react';
import './Grid.css';
import type { AppCtx } from './App';
import { gridText } from './logic';

// the grid of the Data, Schema, SQL and Advanced Search tabs
export function Grid({ app }: { app: AppCtx }) {
  const { sel, setMenu, setOpenMenu, setSel, setWidths, showNull, sort, t, view, colStyle, gridRows, isMarked, widths } = app;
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
  // owner 05/12 (C7): whole-row grid; remainder goes under Data footer (6 px fixed gap) or under the grid on other tabs
  useEffect(() => {
    const table = tableRef.current, box = table?.parentElement;
    if (!table || !box || typeof ResizeObserver === 'undefined') return;
    const target = (view === 'data' && box.nextElementSibling?.matches('footer.info') ? box.nextElementSibling : box) as HTMLElement;
    const fit = () => {
      const row = table.querySelector('tbody tr')?.getBoundingClientRect().height;
      const head = table.querySelector('thead')!.getBoundingClientRect().height;
      const inner = box.clientHeight + parseFloat(target.style.marginBottom || '0'); // height without the margin set
      const left = row && inner > head ? (inner - head) % row : 0; // PR 32: less than a row: the header only
      // whole px: clientHeight is whole and a row can be fractional (scaled screen); a fractional margin changed the
      // sum on every frame and the line under the grid flickered (owner 09/12)
      target.style.marginBottom = `${row && row - left < 0.5 ? 0 : Math.round(left)}px`;
    };
    let frame = 0; // next frame: changing size inside ResizeObserver raises the browser loop error
    const watch = new ResizeObserver(() => { cancelAnimationFrame(frame); frame = requestAnimationFrame(fit); });
    watch.observe(box);
    watch.observe(table); // other rows, another width (the horizontal bar comes or goes)
    return () => { cancelAnimationFrame(frame); watch.disconnect(); target.style.marginBottom = ''; };
  }, [view]);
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
              style={colStyle(col)}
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
