// Data tab: the table loaded page by page, its order, value filters, search, marked rows and hidden columns
import { useEffect, useMemo, useRef, useState } from 'react';
import './DataTab.css';
import type { AppCtx, WithSql } from './App';
import type { T } from './i18n';
import type { Filter, Row } from './types';
import { filterLabel, FIT_DELAY_MS, FIT_ROWS, getWailsBridge, markedRows, NO_ROWS, nullableText, pageRows, progressText, ROW_CHOICES, rowKey, rowsArea, SCOPES, withMark } from './logic';
import { Grid } from './Grid';

const NONE = new Set<string>(); // no hidden column (a change always makes a new Set)
const NO_WIDTHS: Record<string, number> = {}; // no width dragged (a change always makes a new object)

export function useTable(app: WithSql) {
  const { filters, hidden, hits, limit, loadedFind, marks, num, onlyMarked, first, result, termsMarks, setTermsMarks } = app;
  const { rowCount, rows, schema, scope, selectedTable, setFilters, setHidden, setLimit, setMarks, setFirst } = app;
  const { setRowCount, setRows, setSchema, setScope, setSel, setSelectedTable, setShownFind, setShownTable } = app;
  const { setSort, setView, setWidths, shownFind, shownRef, shownTable, sortRef, tableReq, tables, tableSearch } = app;
  const { lang, t, termGrid, tn, view, widths, failAs, setError, runSql, setWaiting, shownRows, setShownRows } = app;
  const { logOpen, logHeight, termsShare, setSearch, setTableSearch, backTo, setBackTo, search, searchRef } = app;
  const searchAll = scope === 'all' && view === 'data' && tableSearch !== '' && tables.length > 0;
  // the list of the search typed now only (the effect above clears an older one after this render)
  const shownHits = hits?.search === tableSearch ? hits.tables : null;
  const askedRows = useRef(0); // the rows asked for by the last Data load (Fit to window: measured then)
  // a table of the "All tables" list opens in the Data tab with the same search
  // without value filters; the open table keeps its hidden columns and widths, as Python, Rust and Zig (review 15/12).
  // It fails to open: the scope comes back (the box kept the term), so the list comes again, without the arrow, and a
  // click tries again (spec A46 R4-3, as Rust 22a5718 and Zig); a failed reload after it opened keeps the arrow
  async function openHit(table: string) {
    setScope('table');
    setBackTo({ table, find: tableSearch });
    const keep = table === shownTable && table === selectedTable ? [] : undefined;
    if ((await loadTable(table, limit, keep, tableSearch)) === false) (setScope(scope), setBackTo(null)); // errors handled inside
  }
  // owner 16/12 (request 100): the way back to that list lasts while its table is open in Current table with its term in
  // the box; another term, scope or table takes it away (another file, F5 and Close: clearDatabase). Back: All tables
  // with that term, so the list comes again (searched again in the database)
  useEffect(() => {
    if (backTo && (scope !== 'table' || search.trim() !== backTo.find || selectedTable !== backTo.table)) setBackTo(null);
  }, [scope, search, selectedTable]);
  function backToList() {
    if (!backTo) return;
    setScope('all');
    setSearch(backTo.find);
    setTableSearch(backTo.find);
    setBackTo(null);
    searchRef.current?.focus();
  }
  // keep = filtros a manter (mesma tabela: novo limite ou filtro); sem keep e outra tabela: filtros e colunas ocultas
  // zeram. find = pesquisa da aba Data, feita no banco sobre a tabela inteira. from = a 1a linha da pagina (0 = a
  // primeira: outra tabela, busca, filtro ou limite volta a ela)
  // the Data header sorts the whole table in the engine and goes back to page 1: ascending, descending, then the table
  // order again (as Zig and Python; review 30/11)
  function sortBy(col: string) {
    const cur = sortRef.current;
    const next = cur?.column !== col ? { column: col, desc: false } : !cur.desc ? { column: col, desc: true } : null;
    sortRef.current = next;
    setSort(next);
    if (selectedTable) loadTable(selectedTable, limit, filters, tableSearch, 0);
  }

  async function loadTable(tableName: string, rowLimit: number, keep?: Filter[], find = tableSearch, from = 0) {
    const tableFilters = keep ?? [];
    const rows = (askedRows.current = pageRows(rowLimit, rowsArea('table'))); // Fit to window: the rows that fit now
    const req = ++tableReq.current;
    loadedFind.current = find;
    // the wait shows only after 1 s, as Python and Zig (owner 07/12: it only says the program did not freeze)
    setWaiting((w) => (w ? tableName : w));
    const wait = setTimeout(() => req === tableReq.current && setWaiting(tableName), 1000);
    try {
      setError('');
      setSelectedTable(tableName);
      setSel(null);
      setFilters(tableFilters);
      if (!keep) {
        sortRef.current = null; // another table: its own order
        setSort(null);
      }
      if (view === 'sql') setView('data');
      const bridge = getWailsBridge(t);
      const [data, count, cols] = await Promise.all([
        bridge.GetTableData(tableName, rows, tableFilters, find, from, sortRef.current?.column ?? '', sortRef.current?.desc ?? false),
        bridge.GetRowCount(tableName, tableFilters, find),
        bridge.GetTableSchema ? bridge.GetTableSchema(tableName) : Promise.resolve([]),
      ]);
      if (req !== tableReq.current) return;
      if (tableName !== shownTable) app.setOnlyMarked(false); // another table: Only marked goes off, as Python, Rust and Zig (final review 16/12)
      // another table (or file): measured again on its rows (Grid), not on the old ones; its columns all shown (the
      // old grid keeps its hidden ones until now, as Python). F5 passes `keep` and runs the loadTable of the render
      // before clearDatabase, so `shownTable` here is still the open table and Data and Schema keep their state
      if (!keep || tableName !== shownTable) {
        setWidths({});
        setHidden(new Set());
        setHiddenOf(({ schema: _, ...o }) => o); // the Schema of the other table: all shown, measured again
        setWidthsOf(({ schema: _, ...o }) => o);
      }
      setRows(data ?? []); // Go sends null for an empty table
      setRowCount(count);
      setSchema(cols ?? []);
      setShownFind(find);
      setShownTable(tableName);
      shownRef.current = { table: tableName, filters: tableFilters, sort: sortRef.current, find, limit: rowLimit };
      setFirst(from);
      setShownRows(rows);
    } catch (err) {
      if (req === tableReq.current) {
        failAs('status.tableError', err); // "Error loading table: ...", as Python
        // the list goes back to the table on screen: a click retries, as Zig (review 15/12). The table on screen now
        // (shownRef: this function may come from the render before another file opened) keeps the filters and order
        // that another table cleared (review 16/12); a failed reload of that same table (order, filter, search) also
        // goes back to what its rows have, the search box too (PR 35, the 4)
        const back = shownRef.current;
        // Fit to window compares with the rows on screen again: the next check at this height retries (PR 35)
        askedRows.current = shownRows;
        setSelectedTable(back.table);
        setFilters(back.filters);
        sortRef.current = back.sort;
        setSort(back.sort);
        // Rows goes back to the choice of the rows on screen (Fit to window too; nothing saved): the next page walks their
        // size and skips no row (OC-2, review 16/12)
        if (back.limit !== undefined) setLimit(back.limit);
        // under the All tables list the box holds the term of the list: it stays (review 16/12, as Zig)
        if (back.table && !(scope === 'all' && tableSearch !== '')) {
          loadedFind.current = back.find; // the search effect (App.tsx) does not load it again
          setSearch(back.find);
          setTableSearch(back.find);
        }
        return false; // this load failed (openHit brings the list back)
      }
    } finally {
      clearTimeout(wait);
      if (req === tableReq.current) setWaiting('');
    }
  }

  const applyFilters = (next: Filter[]) => loadTable(selectedTable, limit, next);

  const setColumnHidden = (col: string, hide: boolean) =>
    setViewHidden((old) => {
      const next = new Set(old);
      if (hide) next.add(col);
      else next.delete(col);
      return next;
    });

  function changeLimit(rowLimit: number) {
    setLimit(rowLimit);
    if (view === 'sql') runSql(rowLimit);
    else if (selectedTable) loadTable(selectedTable, rowLimit, filters);
  }
  // Fit to window (owner 15/12, 1.5.4): another height of the grid area (window, Log, filter line, tab, the Advanced
  // Search boxes) gives the page the rows that fit now, from the page that has the first row on screen; the Advanced
  // Search grid follows fitTick too (TermsTab.tsx); the SQL result measures at Run
  const [fitTick, setFitTick] = useState(0);
  // another value in a chip of the same column can wrap the filter line another way: the text, not only the count
  const filterKey = JSON.stringify(filters);
  useEffect(() => {
    if (limit !== FIT_ROWS) return;
    let timer = 0;
    const later = () => (clearTimeout(timer), (timer = window.setTimeout(() => setFitTick((n) => n + 1), FIT_DELAY_MS)));
    window.addEventListener('resize', later);
    return () => (clearTimeout(timer), window.removeEventListener('resize', later));
  }, [limit]);
  useEffect(() => {
    if (limit === FIT_ROWS) setFitTick((n) => n + 1);
    // shownTable: a table that arrives after a resize during its load is measured then (review of the fixes)
  }, [view, logOpen, logHeight, filterKey, termsShare, shownTable]);
  useEffect(() => {
    // another table still loading: its request measured at its start; reloading the table on screen would drop it and
    // its click (PR 35; Rust and Zig check the same)
    if (limit !== FIT_ROWS || view !== 'data' || searchAll || !shownTable || selectedTable !== shownTable) return;
    const fit = pageRows(FIT_ROWS, rowsArea('table'));
    if (fit !== askedRows.current) void loadTable(shownTable, FIT_ROWS, filters, shownFind, Math.floor(first / fit) * fit);
  }, [fitTick]);
  // ◀ ▶ (PR 35 A, as Rust and Zig): ▶ starts right after the last row on screen, ◀ ends right before the first one, in the
  // rows of Rows (Fit to window: the rows that fit now, never below the first row of the table): no row skipped when the
  // grid got another height and its 150 ms check has not run yet
  const turnPage = (step: 1 | -1) =>
    loadTable(shownTable, limit, filters, shownFind, step > 0 ? first + rows.length : Math.max(0, first - pageRows(limit, rowsArea('table'))));
  // marked rows (standard item 31): the marks of the table on screen; Go returns those rows in table order
  const tableMarks = marks[shownTable];
  const markList = useMemo(() => markedRows(marks, shownTable), [tableMarks]);
  const shownMarked = app.markedRows.table === shownTable ? app.markedRows.rows : NO_ROWS;
  const markCount = shownMarked.length;
  const onlyShown = onlyMarked && markCount > 0;
  const unmarkAll = () => setMarks((old) => ({ ...old, [shownTable]: new Map() }));
  // schema order = database column order (Go maps reach JS sorted by key); also gives empty tables a header
  // memoized so the search index below is built once per load, not on every keystroke
  const tableColumns = useMemo(() => (schema.length > 0 ? schema.map((c) => c.name) : Object.keys(rows[0] ?? {})), [schema, rows]);
  // the boxes of the grid on screen and Space: the Data tab and the Advanced Search have their own marks, the same rule
  const [gridMarks, setGridMarks, marksOf, marksColumns] =
    view === 'terms' ? [termsMarks, setTermsMarks, termGrid?.table ?? '', termGrid?.columns ?? []] as const : [marks, setMarks, shownTable, tableColumns] as const;
  const isMarked = (row: Row) => !!gridMarks[marksOf]?.has(rowKey(row, marksColumns));
  const toggleMark = (row: Row) => setGridMarks((old) => withMark(old, marksOf, rowKey(row, marksColumns), row));
  // Data grid: the marked rows always on top, in table order, then the rows of the search that are not marked (only
  // the marked ones with View > Only marked rows)
  const dataRows = useMemo(() => {
    if (onlyShown) return shownMarked;
    if (shownMarked.length === 0) return rows;
    const keys = new Set(shownMarked.map((r) => rowKey(r, tableColumns)));
    return [...shownMarked, ...rows.filter((r) => !keys.has(rowKey(r, tableColumns)))];
  }, [onlyShown, shownMarked, rows, tableColumns]);
  // the Schema tab is a grid as the others (Python, Tauri): its cells are chosen, copied and have the cell menu
  const schemaGrid = useMemo(() => {
    const key = schema.some((c) => c.key) ? [t('schema.key')] : []; // owner 31/12: only of a table with a primary key
    const heads = [t('schema.column'), t('schema.type'), t('schema.nullable'), ...key];
    return { heads, rows: schema.map((c) => ({ [heads[0]]: c.name, [heads[1]]: c.decl ?? c.type, [heads[2]]: nullableText(c.null, t), ...(key.length > 0 && { [key[0]]: c.key || '' }) })) };
  }, [schema, lang]); // t is new at every render: the language is what changes the heads
  const gridColumns = useMemo(
    () => (view === 'sql' ? (result?.columns ?? []) : view === 'terms' ? (termGrid?.columns ?? []) : view === 'schema' ? schemaGrid.heads : tableColumns),
    [view, result, termGrid, tableColumns, schemaGrid],
  );
  const gridRows = useMemo(
    () => (view === 'sql' ? (result?.rows ?? []) : view === 'terms' ? (termGrid?.rows ?? []) : view === 'schema' ? schemaGrid.rows : dataRows),
    [view, result, termGrid, dataRows, schemaGrid],
  );
  // owner 14/12 (the header menu in every grid, the 4 versions): Schema, SQL and Advanced Search hide columns too, each
  // grid while it shows the same table or result (gridOf; Data keeps `hidden`, by name). Hidden columns only leave the
  // grid: search, copy row and exports still use every column
  // (the Schema titles are translated: another language is another grid, as Python)
  const gridOf = view === 'sql' ? result : view === 'terms' ? termGrid?.key : view === 'schema' ? `${shownTable}\n${lang}` : shownTable;
  const [hiddenOf, setHiddenOf] = useState<Record<string, { of: unknown; set: Set<string> }>>({});
  const viewHidden = view === 'data' ? hidden : (hiddenOf[view]?.of ?? NONE) === gridOf ? hiddenOf[view].set : NONE;
  const setViewHidden = (update: (old: Set<string>) => Set<string>) =>
    view === 'data' ? setHidden(update) : setHiddenOf((o) => ({ ...o, [view]: { of: gridOf, set: update(viewHidden) } }));
  const shownColumns = useMemo(() => gridColumns.filter((c) => !viewHidden.has(c)), [gridColumns, viewHidden]);
  // the widths dragged by hand, the same way (Data: `widths`, measured when the table opens, Grid)
  const [widthsOf, setWidthsOf] = useState<Record<string, { of: unknown; w: Record<string, number> }>>({});
  const viewWidths = view === 'data' ? widths : (widthsOf[view]?.of ?? NONE) === gridOf ? widthsOf[view].w : NO_WIDTHS;
  const setViewWidths = (update: (old: Record<string, number>) => Record<string, number>) =>
    view === 'data' ? setWidths(update) : setWidthsOf((o) => ({ ...o, [view]: { of: gridOf, w: update(viewWidths) } }));
  // another language starts the Schema over, as Python and Zig: back to the first language it showed them again (review)
  useEffect(() => {
    setHiddenOf(({ schema: _, ...o }) => o);
    setWidthsOf(({ schema: _, ...o }) => o);
  }, [lang]);
  // numeric columns are right-aligned, header included (cells: by their value type). A DECIMAL comes as text with its
  // scale ("1.50"): its columns by the type (Data) or as Go names them (SQL result, rows found)
  const decimalCols = useMemo(
    () => new Set(view === 'sql' ? result?.decimal : view === 'terms' ? termGrid?.decimal : schema.filter((c) => c.type.startsWith('DECIMAL')).map((c) => c.name)),
    [view, result, termGrid, schema],
  );
  const numericCols = useMemo(() => new Set(gridColumns.filter((c) => decimalCols.has(c) || gridRows.some((r) => typeof r[c] === 'number'))), [gridColumns, gridRows, decimalCols]);
  const hiddenCount = gridColumns.length - shownColumns.length;
  // owner 07/12: another page or order changes no Data width (measured when the table opens, Grid); a column with a
  // width keeps it and cuts its cells (no "..."), as one resized by hand (Grid: the width of the column in its grid)
  const colStyle = (w?: number): React.CSSProperties | undefined => (w ? { width: w, minWidth: w, maxWidth: w, overflow: 'hidden' } : undefined);
  // the search of the rows on screen, not of the one being typed: the counts below belong to those rows
  const narrowed = filters.length > 0 || shownFind !== '';
  // line under the Data grid (standard 13h): "{table}: rows 1 to 100 of 36,804" (with a search or filter "... found"),
  // numbers in the format of the language; nothing to show keeps "showing 0 of 0 rows"
  const pageText = () =>
    rowCount === 0
      ? tn(narrowed ? 'info.found' : 'info.showing', 0, shownTable, 0, 0)
      : tn(narrowed ? 'info.pageFound' : 'info.page', rowCount, shownTable, num(first + 1), num(first + rows.length), num(rowCount));
  // the SQL and Advanced Search grids leave with their result; the Schema leaves with another table (loadTable) and
  // stays on F5, as the Data hidden columns and widths (15/12, the 4)
  function clearGrids() {
    setHiddenOf(({ schema }): typeof hiddenOf => (schema ? { schema } : {}));
    setWidthsOf(({ schema }): typeof widthsOf => (schema ? { schema } : {}));
  }
  return {
    ...{ searchAll, shownHits, openHit, backToList, sortBy, loadTable, turnPage, applyFilters, setColumnHidden, changeLimit, tableMarks, fitTick },
    ...{ markList, shownMarked, markCount, onlyShown, isMarked, toggleMark, unmarkAll, tableColumns, dataRows },
    ...{ gridColumns, gridRows, shownColumns, numericCols, decimalCols, hiddenCount, colStyle, narrowed, pageText },
    ...{ viewHidden, setViewHidden, viewWidths, setViewWidths, clearGrids },
  };
}

// Rows: its label and the list 50 / 100 / 500 / 1000 / Fit to window in one line; the Data tab and Preferences > General
// (owner 16/12: the same control, so the General tab fits the 1280 x 800 window, the 4)
export function RowsField({ label, rows, t, onChange }: { label: string; rows: number; t: T; onChange: (rows: number) => void }) {
  return (
    <label className="field">
      {label}
      <select value={rows} onChange={(e) => onChange(Number(e.target.value))}>
        {ROW_CHOICES.map((n) => (
          <option key={n} value={n}>
            {n === FIT_ROWS ? t('rows.fit') : n}
          </option>
        ))}
      </select>
    </label>
  );
}

// the discreet "Only marked" of the line under a grid with marked rows (Data tab, Advanced Search)
export function OnlyMarked({ on, set, t }: { on: boolean; set: (on: boolean) => void; t: T }) {
  return (
    <label className="only-marked">
      <input type="checkbox" checked={on} onChange={(e) => set(e.target.checked)} />
      {t('mark.only')}
    </label>
  );
}

// the bar over the Data grid (table name, search, scope, Rows, Columns) and the value filters
export function DataBar({ app }: { app: AppCtx }) {
  const { filters, limit, scope, search, searchRef, selectedTable, setColsOpen, setScope, setSearch } = app;
  const { setTableSearch, t, view, applyFilters, changeLimit, gridColumns, decimalCols, backTo, backToList } = app;
  return (
    <>
      {/* only the Data tab has this bar (search, scope, Rows, Columns), as Python: the Terms tab starts its label
          under the tabs (review 1.4.1: the table name pushed it 30 px down), Schema its grid and SQL its box (141b:
          no search of the result there) */}
      {view === 'data' && selectedTable && (
      <div className="content-bar">
        <span className="search-box">
          <input
            ref={searchRef}
            type="search"
            className={backTo ? 'search back' : 'search'}
            placeholder={/* owner 16/12 (request 101): where the search looks */ scope === 'all' ? t('search.placeholderAll') : t('search.placeholderTable', selectedTable).trim()}
            aria-label={t('search.label')}
            title={t('search.tip')}
            value={search}
            onChange={(e) => setSearch(e.target.value)}
            onKeyDown={(e) => e.key === 'Enter' && !e.ctrlKey && !e.metaKey && setTableSearch(search.trim())}
          />
          {/* owner 16/12 (request 100): the curved undo arrow, at the right inside the box, left of its clear x */}
          {backTo && (
            <button className="search-back" aria-label={t('search.back')} title={t('search.back')} onClick={backToList}>
              <svg viewBox="0 0 16 16" aria-hidden="true">
                <path d="M5 3 1.5 6.5 5 10M2 6.5h7.5a4 4 0 0 1 0 8H7" />
              </svg>
            </button>
          )}
        </span>
        <div className="tabs" role="radiogroup" aria-label={t('scope.label')}>
          {SCOPES.map((s) => (
            <button key={s} role="radio" aria-checked={scope === s} onClick={() => setScope(s)}>
              {t(`scope.${s}`)}
            </button>
          ))}
        </div>
        <RowsField label={t('rows.label')} rows={limit} t={t} onChange={changeLimit} />
        <button onClick={() => setColsOpen(true)} disabled={gridColumns.length === 0} title={t('cols.tip')}>
          {t('cols.button')}
        </button>
      </div>
      )}

      {view === 'data' && filters.length > 0 && (
        <div className="filters" role="group" aria-label={t('filters.group')}>
          {filters.map((f) => (
            <span key={f.column} className="chip">
              <span>{t('filters.chip', filterLabel(f, decimalCols.has(f.column)))}</span>
              <button
                aria-label={t('filters.remove', f.column)}
                title={t('filters.removeTip')}
                onClick={() => applyFilters(filters.filter((x) => x !== f))}
              >
                ×
              </button>
            </span>
          ))}
          <button onClick={() => applyFilters([])}>{t('filters.clear')}</button>
        </div>
      )}
    </>
  );
}

// the grid area of the Data, Schema and SQL tabs (or the All tables list) and the line under it
export function TableView({ app }: { app: AppCtx }) {
  const { num, first, progress, result, rowCount, rows, searching, selectedTable, setOnlyMarked } = app;
  const { t, tableSearch, tn, view, viewName, gridRows, markCount, narrowed, waiting, turnPage } = app;
  const { onlyShown, openHit, pageText, searchAll, shownColumns, shownHits, gridKeys } = app;
  if (view !== 'sql' && view !== 'terms' && !selectedTable) return <p className="empty center">{t('empty.noTable')}</p>;
  const infoText = searchAll
    ? shownHits ? tn('info.searchAll', shownHits.length, shownHits.length, tableSearch) : searching ? progressText(t('job.searching'), progress, t) : ''
    : waiting && view === 'data'
      ? t('status.loadingTable', waiting)
      : pageText() + (markCount > 0 ? tn('mark.count', markCount, markCount) : '');
  const pages = view === 'data' && !searchAll && rowCount > 0;
  return (
    <>
      {/* tabIndex: the scroll area must be reachable and scrollable by keyboard */}
      {view !== 'terms' && (
      <div
        className="table-container"
        data-rows-area="table" // Fit to window measures it (logic.ts pageRows)
        style={searchAll ? { overflowX: 'auto' } : undefined} // the All tables list: no empty bar under it (09/12)
        tabIndex={0}
        role="region"
        aria-label={t('grid.region', view === 'sql' ? t('sql.result') : selectedTable, viewName(view))}
        onKeyDown={gridKeys}
      >
        {searchAll ? (
          shownHits &&
          (shownHits.length > 0 ? (
            // as Python and Rust: "table (n)"; a click opens the table with the same search
            <ul className="hits">
              {shownHits.map((h) => (
                <li key={h.table}>
                  <button className="table-item" onClick={() => openHit(h.table)}>
                    {t('hits.item', h.table, num(h.rows))}
                  </button>
                </li>
              ))}
            </ul>
          ) : (
            <p className="empty">{t('sidebar.noMatch')}</p>
          ))
        ) : view === 'sql' && !result ? null : (
          // 1.5.3: before a run the SQL result is the empty frame, as Python and Rust (it had an empty title strip)
          <Grid app={app} />
        )}
        {view === 'data' && !searchAll && gridRows.length === 0 && <p className="empty">{narrowed ? t('empty.noFilterMatch') : t('empty.noRows')}</p>}
        {view === 'data' && !searchAll && gridRows.length > 0 && shownColumns.length === 0 && <p className="empty">{t('empty.noColumns')}</p>}
      </div>
      )}

      {view === 'data' && ( // 1.5.3: the SQL result count is beside Run, as Python, Rust and Zig (no line under its grid)
        // owner 09/12: the line keeps its height (the grid never changes height): the text on the left, never cut with
        // "..."; "Only marked" and the pages fixed on the right, disabled when there is no page to turn (as Python, Zig)
        <footer className="info">
          <span className="info-text">{infoText}</span>
          {/* with marked rows: their count, and "Only marked" (View > Only marked rows) */}
          {view === 'data' && !searchAll && markCount > 0 && <OnlyMarked on={onlyShown} set={setOnlyMarked} t={t} />}
          {/* pages of the Data tab (standard 13h): previous and next, disabled at the ends */}
          {view === 'data' && (
            <span className="pager">
              <button aria-label={t('page.prev')} title={t('page.prev')} disabled={!pages || onlyShown || first === 0} onClick={() => turnPage(-1)}>
                ◀
              </button>
              <button aria-label={t('page.next')} title={t('page.next')} disabled={!pages || onlyShown || first + rows.length >= rowCount} onClick={() => turnPage(1)}>
                ▶
              </button>
            </span>
          )}
        </footer>
      )}
    </>
  );
}
