// Table list
import { useLayoutEffect, useMemo, useRef } from 'react';
import './Sidebar.css';
import type { AppCtx } from './App';
import { dragFrom, favoritesFirst, filterNames, TABLES_ROWS_SAMPLE, tablesDragWidth, tablesListWidth } from './logic';

// the list around its two columns: 10 px on each side of each cell (Sidebar.css), the 1 px line between them, the 2 px
// frame and the 12 px lane of the thin scroll bar (App.css), always kept, as Python and Zig
const TABLES_LIST_PAD = 4 * 10 + 1 + 2 + 12;
import { arrowKeys } from './Menu';

// the table list by keyboard, as Tauri: Up/Down (Home/End) open the next table, the focus goes with it
const listKeys = arrowKeys('.table-item', 'ArrowUp', 'ArrowDown');

// the table list: filter, favorites first, row counts, width dragged at the right edge
export function Sidebar({ app }: { app: AppCtx }) {
  const { counts, favorites, filter, limit, navWidth, num, selectedTable, setFilter, setMenu, setNavWidth } = app;
  const { setOpenMenu, setTableFilter, t, tableFilter, tables, tn, loadTable } = app;
  function startNavResize(e: React.MouseEvent) {
    const w0 = navWidth;
    dragFrom(e, (dx) => setNavWidth(tablesDragWidth(w0 + dx, window.innerWidth)));
  }
  // on opening a file: the width of the longest name (with the favorite star) and of the Rows column, measured in the
  // font of the list; a file without tables too (it kept the dragged width, cubic 14/12), not File > Close (as Rust)
  const listRef = useRef<HTMLUListElement>(null);
  useLayoutEffect(() => {
    if (!listRef.current || !app.openedPath) return;
    const ctx = document.createElement('canvas').getContext?.('2d');
    if (ctx) ctx.font = getComputedStyle(listRef.current).font;
    const text = (s: string) => ctx?.measureText(s).width ?? 0;
    const longest = Math.max(0, ...tables.map((n) => text(favorites.has(n) ? `★ ${n}` : n)));
    const rows = Math.max(text(TABLES_ROWS_SAMPLE), text(t('sidebar.rows')));
    setNavWidth(tablesListWidth(Math.ceil(longest + rows) + TABLES_LIST_PAD, window.innerWidth));
  }, [tables]); // eslint-disable-line react-hooks/exhaustive-deps -- only a newly opened file sets the width
  const visibleTables = useMemo(() => {
    return favoritesFirst(filterNames(tables, tableFilter), favorites);
  }, [tables, tableFilter, favorites]);
  return (
    <nav className="sidebar" aria-label={t('sidebar.label')}>
      {/* the right edge drags the width until another file opens (as the other 3; nothing saved) */}
      <div className="nav-resize" role="separator" aria-orientation="vertical" aria-label={t('sidebar.label')} onMouseDown={startNavResize} />
      <input
        type="search"
        placeholder={tn('sidebar.filter', tables.length, tables.length)}
        aria-label={tn('sidebar.filter', tables.length, tables.length)}
        title={t('search.tip')}
        value={filter}
        onChange={(e) => setFilter(e.target.value)}
        onKeyDown={(e) => e.key === 'Enter' && !e.ctrlKey && !e.metaKey && setTableFilter(filter)}
        disabled={tables.length === 0}
      />
      <ul ref={listRef} onKeyDown={listKeys} aria-describedby={tables.length > 0 ? 'table-head' : undefined}>
        {/* as Zig: the table name and its row count; the titles inside the list, lined up with its two columns (a screen
            reader hears them as the description of the list, as Tauri, not as an item) */}
        {tables.length > 0 && (
          <li className="table-head" id="table-head" aria-hidden="true">
            <span>{t('sidebar.table')}</span>
            <span>{t('sidebar.rows')}</span>
          </li>
        )}
        {visibleTables.map((table) => (
          <li key={table}>
            <button
              className="table-item"
              title={table}
              aria-label={table}
              aria-current={table === selectedTable ? 'true' : undefined}
              onClick={() => table !== selectedTable && loadTable(table, limit)} // the open table: nothing (owner 15/12)
              onContextMenu={(e) => {
                e.preventDefault();
                setOpenMenu(null);
                // the menu key may report no position: open the menu under the table
                const r = e.currentTarget.getBoundingClientRect();
                setMenu(e.clientX || e.clientY ? { x: e.clientX, y: e.clientY, table } : { x: r.left + 8, y: r.bottom, table });
              }}
            >
              {/* a favorite: a discreet star before the name, in the text color */}
              <span className="name">{favorites.has(table) ? `★ ${table}` : table}</span>
              {/* the Rows cell is always there (its line and stripe); the number only when the table was counted */}
              <span className="rows">{counts[table] >= 0 && <span className="count">{num(counts[table])}</span>}</span>
            </button>
          </li>
        ))}
      </ul>
      {tables.length > 0 && visibleTables.length === 0 && <p className="empty">{t('sidebar.noMatch')}</p>}
    </nav>
  );
}
