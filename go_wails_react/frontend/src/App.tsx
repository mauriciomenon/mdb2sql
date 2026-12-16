// Visualizador de bancos (Access, SQLite, DuckDB): abre um arquivo, lista tabelas, mostra dados, schema e SQL, exporta
// !T: Single-screen viewer talking to Go through the Wails IPC bridge (window.go.main.App). Every visible text comes
// from the catalogs in ../../i18n (see i18n.ts)

import { useEffect, useRef } from 'react';
import './App.css';
import { LANGS, translate } from './i18n';
import { SCOPES, TABLES_SIDE, tablesListWidth, TYPING_PAUSE, VIEWS } from './logic';
import { useAppState } from './state';
import { LogPanel, StatusBar, useStatus } from './StatusBar';
import { useSettings } from './Preferences';
import { SqlBar, useSql } from './SqlTab';
import { DataBar, TableView, useTable } from './DataTab';
import { useExporting } from './exporting';
import { TermsTab, useTerms } from './TermsTab';
import { AppDialogs, useDialogs } from './dialogs';
import { useDatabase } from './database';
import { useActions } from './actions';
import { ContextMenus, tabKeys } from './Menu';
import { TopBar } from './TopBar';
import { Sidebar } from './Sidebar';

// the state and the actions of the screen, built in this order by the hook of each domain; each hook reads only
// what the ones before it built (its type says which), and every part of the screen gets all of it
export type State = ReturnType<typeof useAppState>;
export type WithStatus = State & ReturnType<typeof useStatus>;
export type WithSettings = WithStatus & ReturnType<typeof useSettings>;
export type WithSql = WithSettings & ReturnType<typeof useSql>;
export type WithTable = WithSql & ReturnType<typeof useTable>;
export type WithExporting = WithTable & ReturnType<typeof useExporting>;
export type WithTerms = WithExporting & ReturnType<typeof useTerms>;
export type WithDialogs = WithTerms & ReturnType<typeof useDialogs>;
export type WithDatabase = WithDialogs & ReturnType<typeof useDatabase>;
export type AppCtx = WithDatabase & ReturnType<typeof useActions>;
function useApp(): AppCtx {
  const state = useAppState();
  const status = { ...state, ...useStatus(state) };
  const settings = { ...status, ...useSettings(status) };
  const sql = { ...settings, ...useSql(settings) };
  const table = { ...sql, ...useTable(sql) };
  const exporting = { ...table, ...useExporting(table) };
  const terms = { ...exporting, ...useTerms(exporting) };
  const dialogs = { ...terms, ...useDialogs(terms) };
  const database = { ...dialogs, ...useDatabase(dialogs) };
  return { ...database, ...useActions(database) };
}

function App() {
  const app = useApp();
  const { about, busy, colsOpen, dbName, defaultScopeRef, displayWarn, filter, filters, job, lang, langRef } = app;
  const { latest, limit, loadedFind, markReq, menu, navWidth, openMenu, question, search, searchReq } = app;
  const { selectedTable, setAbout, setColsOpen, setDefaultScope, setDisplayWarn, setHits, setLang } = app;
  const { setJob, setMarkedRows, setMenu, setNavWidth, setOnlyMarked, setOpenMenu, setProgress, setScope } = app;
  const { setSearching, setSel, setShowNull, setStatusText, setTableFilter, setTableSearch, setTermGrid, setTermsWaiting } = app;
  const { setThemeState, setView, shownTable, started, t, tables, tableSearch, termGridReq, termsRes } = app;
  const { termsTable, theme, toggleFavorite, view, viewName, addLog, fail, failAs, applyTermPrefs } = app;
  const { loadTable, markCount, markList, searchAll, save, anyModal, dialogOpen, closeDatabase, loadDatabase } = app;
  const { openPath, quit, reload, focusSearch, askReplace, escJob } = app;
  useEffect(() => setSel(null), [view]); // Edit > Copy... never copies a cell of another tab

  const opener = useRef<HTMLElement | null>(null); // the focus before a menu took it: Esc gives it back (the 4)
  useEffect(() => {
    const keep = (e: FocusEvent) => e.target instanceof HTMLElement && !e.target.closest('[role="menu"]') && (opener.current = e.target);
    window.addEventListener('focusin', keep);
    return () => window.removeEventListener('focusin', keep);
  }, []);
  useEffect(() => {
    if (!menu && !openMenu) return;
    const close = () => {
      setMenu(null);
      setOpenMenu(null);
    };
    const onKey = (e: KeyboardEvent) => e.key === 'Escape' && (close(), opener.current?.focus());
    window.addEventListener('click', close);
    window.addEventListener('keydown', onKey);
    return () => {
      window.removeEventListener('click', close);
      window.removeEventListener('keydown', onKey);
    };
  }, [menu, openMenu]);

  useEffect(() => {
    document.documentElement.dataset.theme = theme;
  }, [theme]);

  useEffect(() => {
    document.documentElement.lang = lang;
  }, [lang]);

  useEffect(() => window.runtime?.EventsOn?.('progress', setProgress), []);
  // the file an export or File > Save writes, once chosen in the save box: the progress window names it
  useEffect(() => window.runtime?.EventsOn?.('job-file', (file: string) => setJob((j) => j && { ...j, file })), []);
  useEffect(() => window.runtime?.EventsOn?.('log', (text: string) => addLog(text)), []);

  // shortcuts of the menus (standard items 20, 28 and 34): Ctrl+O, Ctrl+S, Ctrl+Shift+S, Ctrl+W, Ctrl+Q, F5, Ctrl+F,
  // Ctrl+D here; Ctrl+Enter only in the SQL box (owner 10/12), Enter in the Advanced Search box (Ctrl+Enter there: a new
  // line), Ctrl+C and Space in the grid. The
  // keys are always taken from the webview (F5 would reload the page); with a dialog open they do nothing, and while a
  // job runs only Ctrl+Q works (it asks before leaving)
  useEffect(() => {
    const onKey = (e: KeyboardEvent) => {
      const ctrl = (e.ctrlKey || e.metaKey) && !e.altKey;
      const k = e.key.toLowerCase();
      const L = latest.current;
      const action =
        e.key === 'F5' && !e.ctrlKey && !e.altKey && !e.shiftKey ? () => L.reload()
        : !ctrl ? null
        : e.shiftKey ? (k === 's' ? () => L.save(true) : null)
        : k === 'o' ? () => L.loadDatabase()
        : k === 's' ? () => L.save(false)
        : k === 'w' ? () => L.closeDatabase()
        : k === 'f' ? () => L.focusSearch()
        : k === 'd' ? () => L.toggleFavorite()
        : k === 'q' ? () => L.quit()
        : null;
      if (!action) return;
      e.preventDefault();
      if (!L.modal() && (k === 'q' || !L.busy())) action();
    };
    window.addEventListener('keydown', onKey);
    return () => window.removeEventListener('keydown', onKey);
  }, []);

  // a file dragged onto the window opens, as the path field + Open (Go resolves the dropped file's full path); with a
  // dialog open or a job running the drop is ignored, as Tauri (external review 01/12)
  useEffect(() => {
    const drop = (path: string, L = latest.current) => !L.modal() && !L.busy() && L.openPath(path);
    window.runtime?.OnFileDrop?.((_x, _y, paths) => paths?.[0] && drop(paths[0]), false);
    return () => window.runtime?.OnFileDropOff?.();
  }, []);

  // a resized window brings the table list back inside its limits (TABLES_LIST_MIN..TABLES_LIST_MAX), as the other 3
  useEffect(() => {
    const fit = () => setNavWidth((w) => tablesListWidth(w, window.innerWidth));
    window.addEventListener('resize', fit);
    return () => window.removeEventListener('resize', fit);
  }, [setNavWidth]);

  // startup, one call to Go (GetBootstrap): saved settings, theme and language, then the file from the command line or
  // MDB2SQL_DB_PATH
  useEffect(() => {
    if (started.current) return; // StrictMode runs effects twice in development
    started.current = true;
    Promise.resolve(window.go?.main?.App?.GetBootstrap?.())
      .then((b) => {
        if (!b) return;
        if (b.theme) setThemeState(b.theme);
        setShowNull(b.showNull === true);
        if (SCOPES.includes(b.searchScope)) {
          defaultScopeRef.current = b.searchScope;
          setDefaultScope(b.searchScope);
          setScope(b.searchScope);
        }
        if (b.termPrefs) applyTermPrefs(b.termPrefs, true);
        // what Go did before the UI listened (converted files of a crash removed)
        b.log?.forEach((line) => addLog(line));
        if (LANGS.includes(b.language)) {
          langRef.current = b.language; // before the re-render: the startup file below already speaks it
          setLang(b.language);
          setStatusText(translate(b.language, 'status.none'));
        }
        // Linux without X11: the warning of display.go, shown once per start and kept in the log
        const w = b.display;
        if (w?.text) {
          setDisplayWarn(w);
          addLog([w.text, w.missing, w.command ? `${w.distro}: ${w.command}` : ''].filter(Boolean).join(' '), 'warn');
        }
        if (b.startupPath) return openPath(b.startupPath);
      })
      .catch(fail);
  }, []);

  useEffect(() => {
    // a question (on exit) takes Esc itself: it must not also cancel the export running under it
    if ((!about && !colsOpen && !displayWarn && !job) || question) return;
    // Esc closes every dialog; with no dialog or menu open, the job: an opening asks first, the others cancel (escJob)
    const onKey = (e: KeyboardEvent) => {
      if (e.key !== 'Escape') return;
      setAbout(null);
      setColsOpen(false);
      setDisplayWarn(null);
      if (job && !menu && !openMenu && !latest.current.modal()) void escJob();
    };
    window.addEventListener('keydown', onKey);
    return () => window.removeEventListener('keydown', onKey);
  }, [about, colsOpen, displayWarn, job, question, menu, openMenu]);

  // the Data tab searches the whole table in the database: wait for a pause in typing, then query
  useEffect(() => {
    const id = setTimeout(() => setTableSearch(search.trim()), TYPING_PAUSE);
    return () => clearTimeout(id);
  }, [search]);

  useEffect(() => {
    const id = setTimeout(() => setTableFilter(filter), TYPING_PAUSE);
    return () => clearTimeout(id);
  }, [filter]);

  // "All tables": Go counts the matching rows of every table; the list replaces the grid. Another term, scope or
  // file drops the running search's answer; a failure shows its error and ends "Searching"
  useEffect(() => {
    const req = ++searchReq.current;
    setHits(null);
    setSearching(searchAll);
    if (!searchAll) return;
    setProgress(null); // Go sends one progress event per table counted
    Promise.resolve(window.go?.main?.App?.SearchAllTables?.(tableSearch))
      .then((found) => req === searchReq.current && setHits({ search: tableSearch, tables: found ?? [] }))
      .catch((err) => req === searchReq.current && failAs('status.error', err))
      .finally(() => req === searchReq.current && setSearching(false));
  }, [searchAll, tableSearch, tables]);

  // (a search applied after leaving the Data tab reaches the table when the Data or Schema tab comes back)
  useEffect(() => {
    if (selectedTable && view !== 'sql' && !searchAll && loadedFind.current !== tableSearch) loadTable(selectedTable, limit, filters, tableSearch);
  }, [tableSearch, view, searchAll]);

  // window close button and Alt+F4: Go keeps the window open and asks the UI (export running or converted SQLite not saved)
  useEffect(() => window.runtime?.EventsOn?.('exit-asked', () => latest.current.quit()), []);
  // an export or File > Save over an existing file: Go waits for the answer of the app's question (ReplaceAnswer)
  useEffect(() => window.runtime?.EventsOn?.('replace-ask', (title: string, text: string) => latest.current.askReplace(title, text)), []);

  useEffect(() => {
    const req = ++markReq.current;
    const table = shownTable;
    if (markList.length === 0) {
      setMarkedRows({ table, rows: [] });
      return;
    }
    Promise.resolve(window.go?.main?.App?.MarkedRows?.(table, markList))
      .then((found) => req === markReq.current && setMarkedRows({ table, rows: found ?? [] }))
      .catch((err) => req === markReq.current && fail(err));
  }, [markList, shownTable]);
  useEffect(() => {
    if (markCount === 0) setOnlyMarked(false); // with no mark left the box goes away; the next mark shows every row
  }, [markCount]);

  // the rows of the table chosen in the Terms list (its own columns, each row once), limited as in the Data tab (Rows);
  // the grid on screen stays until they arrive and the wait shows only after 1 s, as the Data tab, Python and Zig
  // key: the grid of this search and table. Another Rows keeps it (its hidden columns and widths stay, audit 15/12);
  // another table asked for, even A again before B arrives, gets a new one, as Zig (review 15/12)
  const termKey = useRef<{ res: unknown; table: string; key: object }>({ res: null, table: '', key: {} });
  useEffect(() => {
    const req = ++termGridReq.current;
    setTermsWaiting((w) => (w && termsRes ? termsTable : '')); // a wait on screen takes the new name; no search, none
    if (!termsRes || !termsTable) return setTermGrid(null);
    if (termKey.current.res !== termsRes || termKey.current.table !== termsTable) termKey.current = { res: termsRes, table: termsTable, key: {} };
    const { key } = termKey.current;
    const wait = setTimeout(() => setTermsWaiting(termsTable), 1000);
    Promise.resolve(window.go?.main?.App?.TermRows?.(termsTable, termsRes.res.terms, termsRes.contains, limit))
      .then((r) => req === termGridReq.current && r && setTermGrid({ ...r, table: termsTable, columns: r.columns ?? [], rows: r.rows ?? [], res: termsRes, key }))
      .catch((err) => req === termGridReq.current && fail(err))
      .finally(() => req === termGridReq.current && (clearTimeout(wait), setTermsWaiting('')));
    return () => clearTimeout(wait);
  }, [termsRes, termsTable, limit]);

  const appRef = useRef<HTMLDivElement>(null);
  // only the dialog on top takes focus: a question over the progress window leaves that one inert too (external review
  // 01/12); after every render, as a dialog opens over another without anyModal changing
  useEffect(() => {
    const all = Array.from(appRef.current?.children ?? []);
    const top = all.filter((el) => el.classList.contains('backdrop')).pop();
    for (const el of all) el.toggleAttribute('inert', anyModal && el !== top);
  });

  latest.current = {
    ...{ openPath, loadDatabase, quit, reload, focusSearch, askReplace },
    save: (saveAs: boolean) => dbName && save(saveAs),
    closeDatabase: () => dbName && closeDatabase(),
    toggleFavorite: () => selectedTable && toggleFavorite(selectedTable),
    modal: () => dialogOpen || !!menu || !!openMenu, // a menu open takes the keys as a dialog does
    busy: () => busy,
  };

  return (
    <div className="app" ref={appRef} style={{ gridTemplateColumns: `${navWidth + TABLES_SIDE}px minmax(0, 1fr)` }}>
      <TopBar app={app} />

      <Sidebar app={app} />

      <main className="content">
        {!dbName ? (
          <p className="empty center">{t('status.none')}</p>
        ) : (
          <>
            {/* the tabs in their own line, the chosen one underlined (v8 mockup, as the other three) */}
            <div className="view-tabs" role="tablist" aria-label={t('tab.label')} onKeyDown={tabKeys}>
              {VIEWS.map((v) => (
                <button key={v} role="tab" aria-selected={view === v} onClick={() => setView(v)}>
                  {viewName(v)}
                </button>
              ))}
            </div>
            <DataBar app={app} />

            <SqlBar app={app} />

            <TermsTab app={app} />

            <TableView app={app} />
          </>
        )}
      </main>

      <LogPanel app={app} />

      <StatusBar app={app} />

      <ContextMenus app={app} />

      <AppDialogs app={app} />
    </div>
  );
}

export default App;
