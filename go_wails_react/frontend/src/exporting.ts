// Exports and File > Save: Go asks for the file and writes it, with progress and Cancel
import type { WithTable } from './App';
import type { MenuItem } from './types';
import { REPORT_FORMATS, TABLE_FORMATS } from './logic';

export function useExporting(app: WithTable) {
  const { dbName, filters, resultSql, rowCount, selectedTable, setExportAsk, setJob, setOpenMenu, setProgress } = app;
  const { shownFind, shownTable, t, tables, tableSearch, termsRes, failAs, setError, setStatus, markList } = app;
  const { jobCancelled, warn } = app;
  const { shownHits, busy } = app;
  // every export and File > Save ask for the file in Go (native dialog) and run there, with progress events and
  // Cancel; what = the name the status bar and the exit question give it. Returns the file written ("" = none).
  async function runExport(what: string, call: () => Promise<string> | undefined, save = false) {
    setOpenMenu(null);
    setError('');
    jobCancelled.current = false;
    setJob({ kind: 'export', text: t('job.exporting'), what, save });
    setProgress(null);
    try {
      const saved = (await call()) ?? '';
      if (saved) setStatus(t('status.exported', what, saved));
      return saved;
    } catch (err) {
      // "Export cancelled: ... not written" (a warning) or "Export failed: ...", as Python
      if (jobCancelled.current) (jobCancelled.current === 'error' ? setError : warn)(t('export.cancelled', what));
      else failAs('export.failed', err);
      return '';
    } finally {
      setJob(null);
    }
  }

  // the current table to CSV/Excel; with the Data search or value filters on, first asks: the whole table or only the
  // n rows found (standard item 17)
  async function exportTable(format: string) {
    setOpenMenu(null);
    const table = selectedTable;
    const keep = shownTable === table && (filters.length > 0 || shownFind !== '') ? { filters, find: shownFind } : null;
    let onlyFound = false;
    if (keep) {
      const answer = await new Promise<boolean | null>((resolve) => setExportAsk({ table, found: rowCount, resolve }));
      setExportAsk(null);
      if (answer === null) return; // Cancel or Esc
      onlyFound = answer;
    }
    await runExport(table, () => bridge?.ExportTable?.(table, format, onlyFound ? keep!.filters : [], onlyFound ? keep!.find : ''));
  }

  const bridge = window.go?.main?.App;
  const sqlResultName = t('sql.result');

  // File > Save and Save as... (standard item 28): Go asks for the file (SQLite, DuckDB or Excel) and writes it
  const save = (saveAs: boolean) => runExport(dbName, () => bridge?.SaveDatabase?.(saveAs), true);
  const exportMarked = (format: string) => runExport(shownTable, () => bridge?.ExportMarked?.(shownTable, format, markList));
  const exportTerms = (format: string) => termsRes && runExport(dbName, () => bridge?.ExportTerms?.(termsRes.res, termsRes.contains, format));
  // the formats of one export: CSV... / Excel (.xlsx)... (and SQLite, DuckDB for the term search report)
  const formats = (list: string[], run: (format: string) => unknown): MenuItem[] => list.map((f) => ({ label: t(`export.${f}`), on: !busy, run: () => run(f) }));
  // the export list (standard item 28), the same under File > Export and the Export... button: a fixed list, what
  // does not apply now is disabled
  const exportItems: MenuItem[] = [
    { label: t('export.table'), on: !!selectedTable, items: formats(TABLE_FORMATS, exportTable) },
    { label: t('export.marked'), on: markList.length > 0, items: formats(TABLE_FORMATS, exportMarked) },
    { label: t('export.tableSchema'), on: !!selectedTable, items: formats(TABLE_FORMATS, (f) => runExport(selectedTable, () => bridge?.ExportSchema?.(selectedTable, f))) },
    { label: t('export.dbSchema'), on: tables.length > 0, items: formats(TABLE_FORMATS, (f) => runExport(dbName, () => bridge?.ExportSchema?.('', f))) },
    { label: t('export.allCsv'), on: tables.length > 0, run: () => runExport(dbName, () => bridge?.ExportAllCSV?.()) },
    { label: t('export.sql'), on: !!resultSql, items: formats(TABLE_FORMATS, (f) => runExport(sqlResultName, () => bridge?.ExportQuery?.(resultSql, f))) },
    { label: t('export.searchAll'), on: !!shownHits?.length, run: () => runExport(dbName, () => bridge?.ExportSearch?.(tableSearch, (shownHits ?? []).map((h) => h.table))) },
    { label: t('export.terms'), on: !!termsRes?.res.tables.length, items: formats(REPORT_FORMATS, exportTerms) },
  ];
  return { runExport, exportTable, bridge, sqlResultName, save, exportMarked, exportTerms, formats, exportItems };
}
