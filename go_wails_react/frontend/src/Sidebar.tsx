// Table list
import { useMemo } from 'react';
import './Sidebar.css';
import type { AppCtx } from './App';
import { clampNavWidth, favoritesFirst, hasAllWords, normalizeText, searchWords } from './logic';
import { arrowKeys } from './Menu';

// the table list by keyboard, as Tauri: Up/Down (Home/End) open the next table, the focus goes with it
const listKeys = arrowKeys('.table-item', 'ArrowUp', 'ArrowDown');

// the table list: filter, favorites first, row counts, width dragged at the right edge
export function Sidebar({ app }: { app: AppCtx }) {
  const { counts, favorites, filter, limit, navWidth, num, selectedTable, setFilter, setMenu, setNavWidth } = app;
  const { setOpenMenu, setTableFilter, t, tableFilter, tables, tn, fail, loadTable } = app;
  function startNavResize(e: React.MouseEvent) {
    e.preventDefault();
    const x0 = e.clientX;
    const w0 = navWidth;
    let w = w0;
    const move = (ev: MouseEvent) => setNavWidth((w = clampNavWidth(w0 + ev.clientX - x0)));
    const up = () => {
      window.removeEventListener('mousemove', move);
      window.removeEventListener('mouseup', up);
      window.go?.main?.App?.SetNavWidth?.(w).catch(fail);
    };
    window.addEventListener('mousemove', move);
    window.addEventListener('mouseup', up);
  }
  const visibleTables = useMemo(() => {
    const words = searchWords(tableFilter);
    return favoritesFirst(words.length ? tables.filter((tb) => hasAllWords(normalizeText(tb), words)) : tables, favorites);
  }, [tables, tableFilter, favorites]);
  return (
    <nav className="sidebar" aria-label={t('sidebar.label')}>
      {/* the right edge drags the width (as Python and Zig), saved */}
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
      <ul onKeyDown={listKeys} aria-describedby={tables.length > 0 ? 'table-head' : undefined}>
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
              onClick={() => loadTable(table, limit)}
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
