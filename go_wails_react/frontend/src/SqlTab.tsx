// SQL tab: one read-only query at a time, the result in the grid
import './SqlTab.css';
import type { AppCtx, WithSettings } from './App';
import { getWailsBridge, sqlErrorSummary } from './logic';

export function useSql(app: WithSettings) {
  const { limit, setErrorText, setLogLines, setQuerying, setResult, setResultSql, setSel, sql, sqlReq, t } = app;
  const { addLog, setError, setSqlError } = app;
  async function runSql(rowLimit = limit) {
    if (!sql.trim()) return;
    setError('');
    setSel(null);
    // Go runs one query at a time: this one cancels the previous, whose answer is dropped here
    const req = ++sqlReq.current;
    setQuerying(true);
    try {
      const bridge = getWailsBridge(t);
      if (!bridge.RunQuery) throw new Error(t('err.bridge'));
      const res = await bridge.RunQuery(sql, rowLimit);
      if (req !== sqlReq.current) return;
      setResult({ columns: res.columns ?? [], rows: res.rows ?? [], more: res.more });
      setResultSql(sql);
      // a query that ran fine takes the earlier SQL error off the status bar and beside Run (the log keeps it)
      setSqlError('');
      setLogLines((old) => (old.some((e) => e.sql && !e.cleared) ? old.map((e) => (e.sql ? { ...e, cleared: true } : e)) : old));
    } catch (err) {
      if (req !== sqlReq.current) return;
      setResult(null); // an error clears the old grid
      setResultSql('');
      // status bar: one translated line; the engine's full text (LINE 1, carets) goes to the log
      const full = err instanceof Error ? err.message : String(err);
      // a refused writing command is shown as is, without "SQL query error:", as Python and Tauri (review 1.4.1)
      const short = full === t('err.sqlReadOnly') ? full : t('sql.error', sqlErrorSummary(full));
      setErrorText(short);
      setSqlError(short); // also beside Run, as the other three (GO-D6)
      addLog(full, 'error', short, true);
    } finally {
      if (req === sqlReq.current) setQuerying(false);
    }
  }
  return { runSql };
}

// the SQL box and Run (Ctrl+Enter) or Cancel
export function SqlBar({ app }: { app: AppCtx }) {
  const { querying, setSql, sql, sqlError, sqlRef, t, view, runSql, bridge } = app;
  return (
    <>
      {view === 'sql' && (
        <div className="sql-bar">
          <textarea
            ref={sqlRef}
            aria-label={t('sql.label')}
            placeholder={t('sql.placeholder')}
            spellCheck={false}
            value={sql}
            onChange={(e) => setSql(e.target.value)}
            onKeyDown={(e) => {
              if ((e.ctrlKey || e.metaKey) && e.key === 'Enter') {
                e.preventDefault();
                runSql();
              }
            }}
          />
          <div className="sql-run">
            {querying ? (
              <button onClick={() => bridge?.CancelJob?.()}>{t('sql.cancel')}</button>
            ) : (
              <button onClick={() => runSql()} title="Ctrl+Enter">
                {t('sql.run')}
              </button>
            )}
            {sqlError && (
              <p className="sql-error" title={sqlError}>
                {sqlError}
              </p>
            )}
          </div>
        </div>
      )}
    </>
  );
}
