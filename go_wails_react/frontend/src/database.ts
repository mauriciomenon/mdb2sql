// The open file: open (dialog, typed path, drop, F5), close, and the questions on exit
import { useEffect } from 'react';
import type { WithDialogs } from './App';
import type { Question, WideColumn } from './types';
import { getWailsBridge, samePath, typedPath, WIDE_SHOWN } from './logic';

export function useDatabase(app: WithDialogs) {
  const { countReq, dbName, defaultScopeRef, job, limitRef, openedPath, pathText, question, quitting, searchReq } = app;
  const { setConverted, setCounts, setDbName, setFilter, setFilters, setJob, setMarks, setOnlyMarked } = app;
  const { setOpenedPath, setOpenMenu, setPathText, setProgress, setQuerying, setQuestion, setResult } = app;
  const { setResultSql, setRows, setSchema, setScope, setSearch, setSel, setSelectedTable, setShownTable, setSource, setSqlError } = app;
  const { setStatusText, setTableFilter, setTables, setTableSearch, clearSteps, setTermsText, termsStepsRef, setWaiting, sqlReq, t } = app;
  const { tableReq, tn, fail, setError, setStatus, loadTable, save, jobCancelled, warn, cancelJob } = app;
  const { selectedTable, filters, tableSearch, sortRef, setSort, setHidden, clearGrids, shownRef, setBackTo } = app;
  // nothing of the previous file may survive: pending answers, rows, SQL result and what Export would write
  function clearDatabase() {
    tableReq.current++;
    sqlReq.current++;
    searchReq.current++;
    countReq.current++;
    setWaiting(''); // the load cut above never clears its "Loading" line
    setQuerying(false);
    setTables([]);
    setCounts({});
    setSelectedTable('');
    setShownTable(''); // Templates... writes its SQL with it
    shownRef.current = { table: '', filters: [], sort: null, find: '' };
    setRows([]);
    setSchema([]);
    setFilters([]);
    setSel(null);
    setResult(null);
    setResultSql('');
    setSqlError('');
    setDbName('');
    setOpenedPath('');
    setSource('');
    setConverted(false);
    // the marks and the term search belong to the file (Close, another file and Reopen clear them)
    setMarks({});
    setOnlyMarked(false);
    setTermsText((text) => text || (termsStepsRef.current[0]?.text ?? '')); // In results the pasted list is only in the first step
    clearSteps();
    clearGrids(); // the hidden columns and widths of SQL and Advanced Search (the old result); the Schema: loadTable
    setBackTo(null); // the way back to an All tables list (another file, F5 and Close take it away, owner 16/12)
  }

  // a question over another (the window closed while Go asks whether to replace a file): the one below is answered as
  // its x, so nobody waits for it forever (01/12)
  const ask = (q: Question) =>
    new Promise<string | null>((resolve) => {
      question?.resolve(null);
      setQuestion({
        ...q,
        resolve: (answer) => {
          setQuestion(null);
          resolve(answer);
        },
      });
    });
  // File > Exit, Ctrl+Q and the window close button (standard item 27). An export running asks first: Back or Exit
  // (Exit cancels it, no half-written file); a term or table search just stops. Then, with the SQLite converted from an
  // Access file not saved: Save | Back, Exit; Save opens the save dialog, and cancelled there the question comes back.
  async function quit() {
    setOpenMenu(null);
    if (quitting.current) return;
    quitting.current = true;
    try {
      const b = window.go?.main?.App;
      if (job?.kind === 'export') {
        const back = { key: 'btn.back', value: 'back', cls: 'end' };
        if ((await ask({ title: t('exportRun.title'), text: t('exportRun.text', job.what), exit: true, buttons: [back, { key: 'menu.exit', value: 'exit' }] })) !== 'exit') return;
      }
      if (job) await cancelJob(); // told as a warning if the user then goes Back (01/12)
      for (;;) {
        const name = (await b?.PendingConversion?.()) ?? '';
        if (!name) break;
        const answer = await ask({
          title: t('exit.title'),
          exit: true,
          text: t('exit.text', name.replace(/\.[^.]+$/, '')), // no .accdb/.mdb: what is saved is the converted one
          buttons: [
            { key: 'menu.save', value: 'save' },
            { key: 'btn.back', value: 'back', cls: 'end' },
            { key: 'menu.exit', value: 'exit', focus: true }, // owner 09/12: the default (Enter) is Exit without saving
          ],
        });
        if (answer === 'exit') break;
        if (answer !== 'save') return; // Back, Esc or the x of the question
        await save(false);
      }
      if (b?.Exit) await b.Exit(); // Go closes the window; leaving deletes the converted SQLite
      else window.runtime?.Quit?.();
    } finally {
      quitting.current = false;
    }
  }

  // File > Close: nothing is asked; an unsaved converted SQLite is deleted and the Log says so (Go)
  async function closeDatabase() {
    setOpenMenu(null);
    const name = dbName;
    try {
      clearDatabase(); // first: Go stops the running search or query, and their "cancelled" answers must be dropped
      await window.go?.main?.App?.CloseDatabase?.();
      setStatus(t('status.closed', name));
    } catch (err) {
      fail(err);
    }
  }

  // File > Open..., Open... of the path bar and Ctrl+O: the native file dialog, then the file chosen opens
  async function loadDatabase() {
    setError('');
    try {
      const bridge = getWailsBridge(t);
      if (!bridge.SelectDatabase) throw new Error(t('err.bridge'));
      const path = await bridge.SelectDatabase();
      if (!path) return; // dialog cancelled
      await openPath(path);
    } catch (err) {
      fail(err, t('status.loadError'));
    }
  }

  // the path of the top bar field (Enter, File > Open the typed path); an empty field opens the file dialog (standard 14)
  function openTyped() {
    const typed = typedPath(pathText);
    return typed ? openPath(typed) : loadDatabase();
  }

  // another file (or the same one again, F5): the open one is left without a question (Go deletes its unsaved SQLite),
  // but only when the new one has opened: a wrong path, a failed or a cancelled opening leave it on the screen (1.5.1)
  async function openPath(path: string) {
    // F5 (the same file again): the open table, its search, value filters, hidden columns and the scope stay, as Python
    const before = { path: openedPath, table: selectedTable, filters, find: tableSearch };
    setError('');
    if (path) setPathText(path);
    jobCancelled.current = false;
    setJob({ kind: 'load', text: t('job.loading'), what: path.split(/[\\/]/).pop() }); // "Opening: {name}"
    setProgress(null);
    setStatusText(t('status.loading'));
    try {
      const bridge = getWailsBridge(t);
      const tableList = (await bridge.LoadDatabase(path)) ?? []; // opened beside the open file, which still answers
      // Cancel pressed before Go had the opening to stop: no switch (Go drops the file at the next opening or on exit)
      if (jobCancelled.current) await bridge.DropPending?.();
      if (jobCancelled.current) throw new Error(t('status.openCancelled', path.split(/[\\/]/).pop()));
      clearDatabase(); // first: SwitchDatabase stops the old file's search or query, and their answers must be dropped
      jobCancelled.current = false;
      setJob((j) => j && { ...j, switched: true });
      await bridge.SwitchDatabase?.();
      // Go knows which file an empty path resolved to (MDB2SQL_DB_PATH or the bundled sample)
      const name = (await bridge.DatabaseName?.()) || path.split(/[\\/]/).pop() || 'sample.duckdb';
      const opened = (await bridge.DatabasePath?.()) || path;
      setPathText(opened);
      setOpenedPath(opened);
      setSource((await bridge.SourceKind?.()) || '');
      setConverted(!!(await bridge.PendingConversion?.()));
      setDbName(name);
      setTables(tableList);
      // the row counts come after the list (a file with many tables shows at once); another file drops them
      const req = ++countReq.current;
      Promise.resolve(bridge.TableCounts?.())
        .then((c) => req === countReq.current && c && setCounts(Object.fromEntries(tableList.map((tb, i) => [tb, c[i]]))))
        .catch((err) => req === countReq.current && fail(err));
      // another file starts clean: no table list filter, no Data search, the search scope of Settings
      const same = !!before.path && samePath(opened, before.path);
      if (!same) {
        setFilter('');
        setTableFilter('');
        setSearch('');
        setTableSearch('');
        setScope(defaultScopeRef.current);
      }
      // the Advanced Search scope stays as chosen (saved default or this run's Preferences), as Python and Tauri: it
      // was forced to "All tables" on every open, losing a saved "Current table" (review 1.4.1)
      setStatus(tn('status.loaded', tableList.length, name, tableList.length));
      const kept = same && tableList.includes(before.table);
      // F5: the order, filters and hidden columns of a column gone from the file are dropped (the 4); unread columns: none
      const names = kept ? await Promise.resolve(bridge.GetTableSchema?.(before.table)).then((c) => c?.map((x) => x.name) ?? null, () => null) : [], has = (n: string) => !names || names.includes(n);
      if (sortRef.current && !has(sortRef.current.column)) { sortRef.current = null; setSort(null); }
      if (kept) setHidden((old) => new Set([...old].filter(has)));
      if (tableList.length > 0) await loadTable(kept ? before.table : tableList[0], limitRef.current, kept ? before.filters.filter((f) => has(f.column)) : undefined, same ? before.find : '');
    } catch (err) {
      if (jobCancelled.current) warn(t('status.openCancelled', path.split(/[\\/]/).pop())); // cancelled: a warning (GO-A12)
      else fail(err, t('status.loadError'));
    } finally {
      setJob(null);
    }
  }
  // Esc during a job cancels it, as the Cancel of the progress window (told as a warning when Go answers, GO-A12). A
  // file opening (decision 5) asks first, No by default (Enter, Esc and the x keep opening); Yes cancels, as the Cancel
  // of the status bar does at once
  async function escJob() {
    if (job?.kind !== 'load') return cancelJob();
    if (job.switched) return; // the file is open already: nothing left to cancel
    const yes = { key: 'btn.yes', value: 'yes', cls: 'end' };
    const q = { title: t('dlg.open'), text: t('dlg.openCancel', job.what), forLoad: true, buttons: [yes, { key: 'btn.no', value: 'no', focus: true }] };
    if ((await ask(q)) === 'yes') await cancelJob();
  }
  // the opening ended (or its file is switched in) with its Esc question on the screen: nothing left to cancel, it goes
  useEffect(() => {
    if ((!job || job.switched) && question?.forLoad) question.resolve(null);
  }, [job]);
  // F5 and File > Reopen: the open file again; nothing open: the file dialog (standard 14)
  const reload = () => (openedPath ? openPath(openedPath) : loadDatabase());
  // Go asks before replacing a file (dialog standard 1.4.1, decisions 12-13): the app's question, Yes / No of the
  // catalog on the right, No by default; Esc and the x = No
  async function askReplace(title: string, text: string) {
    const answer = await ask({ title, text, buttons: [{ key: 'btn.yes', value: 'yes', cls: 'end' }, { key: 'btn.no', value: 'no', focus: true }] });
    await window.go?.main?.App?.ReplaceAnswer?.(answer === 'yes');
  }
  // Go stopped a save as SQLite at integers beyond its 64 bits, nothing written (owner 28/12): each column with its value
  // and the one SQLite would hold; the largest value by default, the exact text, or Cancel, Esc and the x (an error)
  async function askWide(columns: WideColumn[]) {
    const count = columns.reduce((n, c) => n + c.count, 0);
    const lines = [tn('wide.ask', count, count), '', ...columns.slice(0, WIDE_SHOWN).map((c) => `${c.table}.${c.column}\n${c.value}\u00a0\u2192\u00a0${c.limit}`)];
    const more = columns.length - WIDE_SHOWN;
    if (more > 0) lines.push(tn('wide.more', more, more));
    const buttons = [{ key: 'wide.limit', value: 'limit', cls: 'end' }, { key: 'wide.text', value: 'text' }, { key: 'job.cancel', value: '' }];
    const answer = await ask({ title: t('wide.title'), text: lines.join('\n'), save: true, buttons });
    if (!answer) jobCancelled.current = 'error';
    await window.go?.main?.App?.WideAnswer?.(answer ?? '');
  }
  return { clearDatabase, ask, quit, closeDatabase, loadDatabase, openTyped, openPath, reload, askReplace, askWide, escJob };
}
