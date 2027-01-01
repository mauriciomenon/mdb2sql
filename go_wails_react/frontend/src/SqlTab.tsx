// SQL tab: one read-only query at a time, the result in the grid
import './SqlTab.css';
import type { AppCtx, WithSettings } from './App';
import { getWailsBridge, pageRows, rowsArea, SAME_BUTTONS, sqlErrorSummary, sqlTemplates, withTemplate } from './logic';
import { MenuList } from './Menu';
import { Sized } from './Sized';

// 1.5.3, the same in the 4: "3 rows, 3 columns"; at the row limit "100+ rows, 3 columns"; no columns "0 rows, 0 columns"
function sqlCount(r: { rows: unknown[]; columns: unknown[]; more?: boolean }, t: WithSettings['t'], tn: WithSettings['tn']) {
  const rows = r.more ? t('sql.rowsMore', r.rows.length) : tn('sql.rows', r.rows.length, r.rows.length);
  return `${rows}, ${tn('sql.columns', r.columns.length, r.columns.length)}`;
}

export function useSql(app: WithSettings) {
  const { limit, setErrorText, setLogLines, setQuerying, setResult, setResultSql, setSel, sql, sqlReq, t, tn } = app;
  const { addLog, setError, setSqlError } = app;
  async function runSql(rowLimit = limit) {
    // no file open (Close, then Rows changed on the SQL tab): nothing to run, as Run disabled (PR 35)
    if (!sql.trim() || !app.dbName) return;
    setError('');
    setSel(null);
    // Go runs one query at a time: this one cancels the previous, whose answer is dropped here
    const req = ++sqlReq.current;
    setQuerying(true);
    try {
      const bridge = getWailsBridge(t);
      if (!bridge.RunQuery) throw new Error(t('err.bridge'));
      const res = await bridge.RunQuery(sql, pageRows(rowLimit, rowsArea('table'))); // Fit to window: the rows that fit in the SQL grid now
      if (req !== sqlReq.current) return;
      setResult({ ...res, columns: res.columns ?? [], rows: res.rows ?? [] });
      setResultSql(sql);
      // 1.5.3: the count also in the Log, as Python, Rust and Zig; owner 31/12: with the time of the query (Go)
      addLog(t('log.sql', sqlCount({ ...res, columns: res.columns ?? [], rows: res.rows ?? [] }, t, tn), res.ms ?? 0));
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

// the SQL box, Templates... (a menu: the template goes to the box, never runs) and Run (Ctrl+Enter) or Cancel
export function SqlBar({ app }: { app: AppCtx }) {
  const { querying, setSql, sql, sqlError, sqlRef, t, view, runSql, bridge } = app;
  const { openMenu, schema, shownTable, toggleMenu, busy, dbName, result, tn } = app;
  const insert = (tpl: string) => {
    setSql(withTemplate(sql, tpl));
    sqlRef.current?.focus();
  };
  const templates = () => sqlTemplates(shownTable, shownTable ? (schema[0]?.name ?? '') : '', t).map(([label, tpl]) => ({ label, run: () => insert(tpl) }));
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
            <div className="menu-root">
              <button aria-haspopup="menu" aria-expanded={openMenu === 'sqlTpl'} onClick={toggleMenu('sqlTpl')}>
                <Sized text={t('sql.templates')} all={SAME_BUTTONS} />
              </button>
              {openMenu === 'sqlTpl' && <MenuList items={templates()} label={t('sql.templates')} className="dropdown" />}
            </div>
            {querying ? (
              <button onClick={() => bridge?.CancelJob?.()}>
                <Sized text={t('sql.cancel')} all={SAME_BUTTONS} />
              </button>
            ) : (
              <button onClick={() => runSql()} title="Ctrl+Enter" disabled={busy || !dbName || !sql.trim()}>
                <Sized text={t('sql.run')} all={SAME_BUTTONS} />
              </button>
            )}
            {sqlError && (
              <p className="sql-error" title={sqlError}>
                {sqlError}
              </p>
            )}
            {/* 1.5.3: "3 rows, 3 columns" beside Run, as Python, Rust and Zig (it was under the grid) */}
            {!sqlError && result && (
              <p className="sql-info">
                {sqlCount(result, t, tn)}
              </p>
            )}
          </div>
        </div>
      )}
    </>
  );
}
