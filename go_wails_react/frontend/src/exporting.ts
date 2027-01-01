// Exports and File > Save: Go asks for the file and writes it, with progress and Cancel
import type { WithTable } from './App';
import type { AskSome, MenuItem, Written } from './types';
import { DATABASE_FORMATS, markedRows, REPORT_FORMATS, SCHEMA_FORMATS, TABLE_FORMATS } from './logic';

export function useExporting(app: WithTable) {
  const { dbName, filters, resultSql, rowCount, selectedTable, setExportAsk, setJob, setOpenMenu, setProgress } = app;
  const { shownFind, shownTable, t, tables, tableSearch, termsRes, failAs, setError, setStatus, markList } = app;
  const { jobCancelled, warn, sort, termsMarks, tn } = app;
  const { shownHits, busy } = app;
  // every export and File > Save ask for the file in Go (native dialog) and run there, with progress events and
  // Cancel; what = the name the status bar and the exit question give it. At the end, as Python: "Exported n rows (or
  // tables) to {path}", a warning when texts were cut to fit an Excel cell; no path: the box was cancelled
  async function runExport(what: string, call: () => Promise<Written> | undefined, save = false) {
    setOpenMenu(null);
    setError('');
    jobCancelled.current = false;
    setJob({ kind: 'export', text: t('job.exporting'), what, save });
    setProgress(null);
    try {
      const { path, count, rows, cut } = (await call()) ?? { path: '', count: 0, rows: false, cut: 0 };
      if (!path) return;
      const done = tn(rows ? 'export.doneRows' : 'export.doneTables', count, count, path);
      if (cut) warn(`${done} (${tn('export.xlsxCut', cut, cut)})`);
      else setStatus(done);
    } catch (err) {
      // "Export cancelled: ... not written" (a warning) or "Export failed: ...", as Python
      if (jobCancelled.current) (jobCancelled.current === 'error' ? setError : warn)(t('export.cancelled', what));
      else failAs('export.failed', err);
    } finally {
      setJob(null);
    }
  }

  // "all, or only the n ...?": false = all, true = only them, null = Cancel, Esc or the x
  async function askSome(ask: Omit<AskSome, 'resolve'>) {
    setOpenMenu(null);
    const answer = await new Promise<boolean | null>((resolve) => setExportAsk({ ...ask, resolve }));
    setExportAsk(null);
    return answer;
  }
  // the same before a copy or an export of the rows the Advanced Search found, with count of them marked
  const askMarked = (title: string, text: string, count: number) =>
    count ? askSome({ title, text, all: 'terms.allFound', some: 'terms.markedRows', count }) : Promise.resolve(false);

  // the current table, in the order of its grid; with the Data search or value filters on, first asks: the whole table
  // or only the n rows found (standard item 17)
  async function exportTable(format: string) {
    const table = selectedTable;
    const keep = shownTable === table && (filters.length > 0 || shownFind !== '') ? { filters, find: shownFind } : null;
    const onlyFound = keep && (await askSome({ title: 'exportAsk.title', text: 'exportAsk.text', all: 'exportAsk.all', some: 'exportAsk.found', count: rowCount }));
    if (keep && onlyFound === null) return; // Cancel or Esc
    await runExport(table, () => bridge?.ExportTable?.(table, format, onlyFound ? keep!.filters : [], onlyFound ? keep!.find : '', sort?.column ?? '', sort?.desc ?? false));
  }

  const bridge = window.go?.main?.App;
  const sqlResultName = t('sql.result');

  // File > Save and Save as... (standard item 28): Go asks for the file (SQLite, DuckDB or Excel) and writes it
  const save = (saveAs: boolean) => runExport(dbName, () => bridge?.SaveDatabase?.(saveAs), true);
  const exportMarked = (format: string) => runExport(shownTable, () => bridge?.ExportMarked?.(shownTable, format, markList));
  const exportDatabase = (format: string) => runExport(dbName, () => bridge?.ExportDatabase?.(format));
  // the Advanced Search report: with marked rows in its tables, first asks: every row found or only them
  async function exportTerms(format: string) {
    if (!termsRes) return;
    const { res, contains } = termsRes;
    const marks = Object.fromEntries(res.tables.map((h) => [h.table, markedRows(termsMarks, h.table)]).filter(([, rows]) => rows.length));
    const only = await askMarked('exportAsk.title', 'terms.askExport', Object.values(marks).flat().length);
    if (only === null) return;
    await runExport(dbName, () => bridge?.ExportTerms?.(only ? { ...res, marks } : res, contains, format));
  }
  // the formats of one export: CSV... / Excel (.xlsx)... (and SQLite, DuckDB for the term search report)
  const formats = (list: string[], run: (format: string) => unknown): MenuItem[] => list.map((f) => ({ label: t(`export.${f}`), on: !busy, run: () => run(f) }));
  // the export list (standard item 28), the same under File > Export and the Export... button: a fixed list, what
  // does not apply now is disabled
  const exportItems: MenuItem[] = [
    { label: t('export.table'), on: !!selectedTable, items: formats(TABLE_FORMATS, exportTable) },
    { label: t('export.marked'), on: markList.length > 0, items: formats(TABLE_FORMATS, exportMarked) },
    { label: t('export.tableSchema'), on: !!selectedTable, items: formats(SCHEMA_FORMATS, (f) => runExport(selectedTable, () => bridge?.ExportSchema?.(selectedTable, f))) },
    { label: t('export.dbSchema'), on: tables.length > 0, items: formats(SCHEMA_FORMATS, (f) => runExport(dbName, () => bridge?.ExportSchema?.('', f))) },
    { label: t('export.allCsv'), on: tables.length > 0, run: () => runExport(dbName, () => bridge?.ExportAllCSV?.()) },
    { label: t('export.sql'), on: !!resultSql, items: formats(TABLE_FORMATS, (f) => runExport(sqlResultName, () => bridge?.ExportQuery?.(resultSql, f))) },
    { label: t('export.searchAll'), on: !!shownHits?.length, run: () => runExport(dbName, () => bridge?.ExportSearch?.(tableSearch, (shownHits ?? []).map((h) => h.table))) },
    { label: t('export.terms'), on: !!termsRes?.res.tables.length, items: formats(REPORT_FORMATS, exportTerms) },
    { sep: true },
    { label: t('export.database'), on: !!dbName && !busy, items: formats(DATABASE_FORMATS, exportDatabase) },
  ];
  return { runExport, exportTable, bridge, sqlResultName, save, exportMarked, exportTerms, askMarked, formats, exportItems };
}
