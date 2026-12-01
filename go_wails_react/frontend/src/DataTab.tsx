// Data tab: the table loaded page by page, its order, value filters, search, marked rows and hidden columns
import { useMemo } from 'react';
import './DataTab.css';
import type { WithSql } from './App';
import type { Filter, Row } from './types';
import { getWailsBridge, NO_ROWS, rowKey } from './logic';

export function useTable(app: WithSql) {
  const { filters, hidden, hits, limit, loadedFind, markedRows, marks, num, onlyMarked, page, result } = app;
  const { rowCount, rows, schema, scope, selectedTable, setFilters, setHidden, setLimit, setMarks, setPage } = app;
  const { setRowCount, setRows, setSchema, setScope, setSel, setSelectedTable, setShownFind, setShownTable } = app;
  const { setSort, setView, setWidths, shownFind, shownTable, sortRef, tableReq, tables, tableSearch } = app;
  const { termGrid, tn, view, widths, fail, setError, runSql } = app;
  const searchAll = scope === 'all' && view === 'data' && tableSearch !== '' && tables.length > 0;
  // the list of the search typed now only (the effect above clears an older one after this render)
  const shownHits = hits?.search === tableSearch ? hits.tables : null;
  // a table of the "All tables" list opens in the Data tab with the same search
  function openHit(table: string) {
    setScope('table');
    loadTable(table, limit, undefined, tableSearch);
  }
  // keep = filtros a manter (mesma tabela: novo limite ou filtro); sem keep e outra tabela: filtros e colunas ocultas
  // zeram. find = pesquisa da aba Data, feita no banco sobre a tabela inteira. pageNo = pagina de rowLimit linhas
  // (0 = a primeira: outra tabela, busca, filtro ou limite volta a ela)
  // the Data header sorts the whole table in the engine and goes back to page 1: ascending, descending, then the table
  // order again (as Zig and Python; review 30/11)
  function sortBy(col: string) {
    const cur = sortRef.current;
    const next = cur?.column !== col ? { column: col, desc: false } : !cur.desc ? { column: col, desc: true } : null;
    sortRef.current = next;
    setSort(next);
    if (selectedTable) loadTable(selectedTable, limit, filters, tableSearch, 0);
  }

  async function loadTable(tableName: string, rowLimit: number, keep?: Filter[], find = tableSearch, pageNo = 0) {
    const tableFilters = keep ?? [];
    const req = ++tableReq.current;
    loadedFind.current = find;
    try {
      setError('');
      setSelectedTable(tableName);
      setSel(null);
      setFilters(tableFilters);
      if (!keep) {
        setHidden(new Set());
        setWidths({});
        sortRef.current = null; // another table: its own order
        setSort(null);
      }
      if (view === 'sql') setView('data');
      const bridge = getWailsBridge();
      const [data, count, cols] = await Promise.all([
        bridge.GetTableData(tableName, rowLimit, tableFilters, find, pageNo * rowLimit, sortRef.current?.column ?? '', sortRef.current?.desc ?? false),
        bridge.GetRowCount(tableName, tableFilters, find),
        bridge.GetTableSchema ? bridge.GetTableSchema(tableName) : Promise.resolve([]),
      ]);
      if (req !== tableReq.current) return;
      setRows(data ?? []); // Go sends null for an empty table
      setRowCount(count);
      setSchema(cols ?? []);
      setShownFind(find);
      setShownTable(tableName);
      setPage(pageNo);
    } catch (err) {
      if (req === tableReq.current) fail(err);
    }
  }

  const applyFilters = (next: Filter[]) => loadTable(selectedTable, limit, next);

  const setColumnHidden = (col: string, hide: boolean) =>
    setHidden((old) => {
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
  // marked rows (standard item 31): the marks of the table on screen; Go returns those rows in table order
  const tableMarks = marks[shownTable];
  const markList = useMemo(() => [...(tableMarks?.values() ?? [])], [tableMarks]);
  const shownMarked = markedRows.table === shownTable ? markedRows.rows : NO_ROWS;
  const markCount = shownMarked.length;
  const onlyShown = onlyMarked && markCount > 0;
  const isMarked = (row: Row) => !!tableMarks?.has(rowKey(row, tableColumns));
  const toggleMark = (row: Row) =>
    setMarks((old) => {
      const next = new Map(old[shownTable]);
      const key = rowKey(row, tableColumns);
      if (!next.delete(key)) next.set(key, row);
      return { ...old, [shownTable]: next };
    });
  const unmarkAll = () => setMarks((old) => ({ ...old, [shownTable]: new Map() }));
  // schema order = database column order (Go maps reach JS sorted by key); also gives empty tables a header
  // memoized so the search index below is built once per load, not on every keystroke
  const tableColumns = useMemo(() => (schema.length > 0 ? schema.map((c) => c.name) : Object.keys(rows[0] ?? {})), [schema, rows]);
  // Data grid: the marked rows always on top, in table order, then the rows of the search that are not marked (only
  // the marked ones with View > Only marked rows)
  const dataRows = useMemo(() => {
    if (onlyShown) return shownMarked;
    if (shownMarked.length === 0) return rows;
    const keys = new Set(shownMarked.map((r) => rowKey(r, tableColumns)));
    return [...shownMarked, ...rows.filter((r) => !keys.has(rowKey(r, tableColumns)))];
  }, [onlyShown, shownMarked, rows, tableColumns]);
  const gridColumns = useMemo(
    () => (view === 'sql' ? (result?.columns ?? []) : view === 'terms' ? (termGrid?.columns ?? []) : tableColumns),
    [view, result, termGrid, tableColumns],
  );
  const gridRows = useMemo(() => (view === 'sql' ? (result?.rows ?? []) : view === 'terms' ? (termGrid?.rows ?? []) : dataRows), [view, result, termGrid, dataRows]);
  // hidden columns only leave the Data grid: search, copy row and exports still use every column
  const shownColumns = useMemo(() => (view === 'data' ? gridColumns.filter((c) => !hidden.has(c)) : gridColumns), [view, gridColumns, hidden]);
  // numeric columns are right-aligned, header included (cells: by their value type)
  const numericCols = useMemo(() => new Set(gridColumns.filter((c) => gridRows.some((r) => typeof r[c] === 'number'))), [gridColumns, gridRows]);
  const hiddenCount = gridColumns.length - shownColumns.length;
  // a column resized by hand keeps its width and cuts its cells (no "..."); the others fit their content
  const colStyle = (col: string): React.CSSProperties | undefined => {
    const w = view === 'data' ? widths[col] : undefined;
    return w ? { width: w, minWidth: w, maxWidth: w, overflow: 'hidden' } : undefined;
  };
  // the search of the rows on screen, not of the one being typed: the counts below belong to those rows
  const narrowed = filters.length > 0 || shownFind !== '';
  // line under the Data grid (standard 13h): "{table}: rows 1 to 100 of 36,804" (with a search or filter "... found"),
  // numbers in the format of the language; nothing to show keeps "showing 0 of 0 rows"
  const pageText = () =>
    rowCount === 0
      ? tn(narrowed ? 'info.found' : 'info.showing', 0, shownTable, 0, 0)
      : tn(narrowed ? 'info.pageFound' : 'info.page', rowCount, shownTable, num(page * limit + 1), num(page * limit + rows.length), num(rowCount));
  return {
    ...{ searchAll, shownHits, openHit, sortBy, loadTable, applyFilters, setColumnHidden, changeLimit, tableMarks },
    ...{ markList, shownMarked, markCount, onlyShown, isMarked, toggleMark, unmarkAll, tableColumns, dataRows },
    ...{ gridColumns, gridRows, shownColumns, numericCols, hiddenCount, colStyle, narrowed, pageText },
  };
}
