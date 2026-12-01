// Visualizador de bancos (Access, SQLite, DuckDB): abre um arquivo, lista tabelas, mostra dados, schema e SQL, exporta
// !T: Single-screen viewer talking to Go through the Wails IPC bridge (window.go.main.App). Every visible text comes
// from the catalogs in ../../i18n (see i18n.ts)

import { useEffect, useRef } from 'react';
import './App.css';
import { LANGS, translate } from './i18n';
import { aboutLines, clampLogHeight, clampNavWidth, progressText, REPOS, SCOPES, TYPING_PAUSE, VIEWS } from './logic';
import { useAppState } from './state';
import { useStatus } from './StatusBar';
import { PrefsDialog, useSettings } from './Preferences';
import { SqlBar, useSql } from './SqlTab';
import { DataBar, TableView, useTable } from './DataTab';
import { useExporting } from './exporting';
import { TermsTab, useTerms } from './TermsTab';
import { ColumnsDialog, ExportAskDialog, QuestionDialog, useDialogs } from './dialogs';
import { useDatabase } from './database';
import { useActions } from './actions';
import { keepInWindow, MenuList } from './Menu';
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
  const { about, busy, colsOpen, converted, dbName, defaultScope, defaultScopeRef, displayWarn, exportAsk } = app;
  const { favorites, filter, filters, hidden, job, lang, langRef, latest, limit, loadedFind, logHeight } = app;
  const { logLines, logOpen, markReq, menu, navWidth, openMenu, prefsOpen, progress, question, savedPrefs } = app;
  const { search, searchReq, selectedTable, setAbout, setColsOpen, setDefaultScope, setDisplayWarn, setHidden } = app;
  const { setHits, setLang, setLogHeight, setMarkedRows, setMenu, setNavWidth, setOnlyMarked, setOpenMenu } = app;
  const { setPrefsOpen, setProgress, setScope, setSearching, setSel, setShowNull, setStatusText } = app;
  const { setTableFilter, setTableSearch, setTermGrid, setThemeState, setView, setWidths, shownTable } = app;
  const { showNull, source, started, t, tables, tableSearch, termGridReq, termsRes, termsTable, theme, tn } = app;
  const { toggleFavorite, view, viewName, addLog, copyLog, copyText, fail, shownStatus, toggleLog } = app;
  const { applyTermPrefs, chooseDefaultScope, chooseLang, chooseShowNull, chooseTheme, termPrefs, gridColumns } = app;
  const { hiddenCount, loadTable, markCount, markList, searchAll, setColumnHidden, shownColumns, bridge, save } = app;
  const { anyModal, dialogOpen, closeDatabase, loadDatabase, openPath, quit, reload, cellItems, focusSearch } = app;
  const { goTables, showView } = app;
  useEffect(() => setSel(null), [view]); // Edit > Copy... never copies a cell of another tab

  useEffect(() => {
    if (!menu && !openMenu) return;
    const close = () => {
      setMenu(null);
      setOpenMenu(null);
    };
    const onKey = (e: KeyboardEvent) => e.key === 'Escape' && close();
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
  useEffect(() => window.runtime?.EventsOn?.('log', (text: string) => addLog(text)), []);

  // shortcuts of the menus (standard items 20, 28 and 34): Ctrl+O, Ctrl+S, Ctrl+Shift+S, Ctrl+W, Ctrl+Q, F5, Ctrl+F,
  // Ctrl+T, Ctrl+D, Ctrl+1/2/3/4, Ctrl+L here; Ctrl+Enter in the SQL field, Enter in the Advanced Search box (Ctrl+Enter
  // there: a new line), Ctrl+C, Ctrl+Shift+C and Space in the grid. The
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
        : k === 't' ? () => L.focusTables()
        : k === 'd' ? () => L.toggleFavorite()
        : k === 'q' ? () => L.quit()
        : k === 'l' ? () => toggleLog()
        : ['1', '2', '3', '4'].includes(e.key) ? () => L.showView(VIEWS[Number(e.key) - 1])
        : null;
      if (!action) return;
      e.preventDefault();
      if (!L.modal() && (k === 'q' || !L.busy())) action();
    };
    window.addEventListener('keydown', onKey);
    return () => window.removeEventListener('keydown', onKey);
  }, []);

  // a file dragged onto the window opens, as the path field + Open (Go resolves the dropped file's full path)
  useEffect(() => {
    window.runtime?.OnFileDrop?.((_x, _y, paths) => paths?.[0] && latest.current.openPath(paths[0]), false);
    return () => window.runtime?.OnFileDropOff?.();
  }, []);

  // dragging the top border of the Log panel resizes it (10% of the window by default, 3 lines to 25%)
  function startLogResize(e: React.MouseEvent) {
    e.preventDefault();
    const startY = e.clientY;
    const startH = logHeight;
    const move = (ev: MouseEvent) => setLogHeight(clampLogHeight(startH + startY - ev.clientY, window.innerHeight));
    const up = () => {
      window.removeEventListener('mousemove', move);
      window.removeEventListener('mouseup', up);
    };
    window.addEventListener('mousemove', move);
    window.addEventListener('mouseup', up);
  }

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
        if (b.navWidth > 0) setNavWidth(clampNavWidth(b.navWidth));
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
    // Esc closes every dialog (the progress window: Cancel); each one also has its own OK/Close/Cancel button
    const onKey = (e: KeyboardEvent) => {
      if (e.key !== 'Escape') return;
      setAbout(null);
      setColsOpen(false);
      setDisplayWarn(null);
      if (job) window.go?.main?.App?.CancelJob?.();
    };
    window.addEventListener('keydown', onKey);
    return () => window.removeEventListener('keydown', onKey);
  }, [about, colsOpen, displayWarn, job, question]);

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
      .catch((err) => req === searchReq.current && fail(err))
      .finally(() => req === searchReq.current && setSearching(false));
  }, [searchAll, tableSearch, tables]);

  // (a search applied after leaving the Data tab reaches the table when the Data or Schema tab comes back)
  useEffect(() => {
    if (selectedTable && view !== 'sql' && !searchAll && loadedFind.current !== tableSearch) loadTable(selectedTable, limit, filters, tableSearch);
  }, [tableSearch, view, searchAll]);

  // window close button and Alt+F4: Go keeps the window open and asks the UI (export running or converted SQLite not saved)
  useEffect(() => window.runtime?.EventsOn?.('exit-asked', () => latest.current.quit()), []);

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

  // the rows of the table chosen in the Terms list (its own columns, each row once), limited as in the Data tab (Rows)
  useEffect(() => {
    const req = ++termGridReq.current;
    setTermGrid(null);
    if (!termsRes || !termsTable) return;
    Promise.resolve(window.go?.main?.App?.TermRows?.(termsTable, termsRes.res.terms, termsRes.contains, limit))
      .then((r) => req === termGridReq.current && r && setTermGrid({ columns: r.columns ?? [], rows: r.rows ?? [], more: r.more }))
      .catch((err) => req === termGridReq.current && fail(err));
  }, [termsRes, termsTable, limit]);

  const appRef = useRef<HTMLDivElement>(null);
  useEffect(() => {
    for (const el of Array.from(appRef.current?.children ?? [])) el.toggleAttribute('inert', anyModal && !el.classList.contains('backdrop'));
  }, [anyModal]);

  latest.current = {
    ...{ openPath, loadDatabase, quit, reload, focusSearch, showView },
    save: (saveAs: boolean) => dbName && save(saveAs),
    closeDatabase: () => dbName && closeDatabase(),
    focusTables: goTables,
    toggleFavorite: () => selectedTable && toggleFavorite(selectedTable),
    modal: () => dialogOpen,
    busy: () => busy,
  };

  return (
    <div className="app" ref={appRef} style={{ gridTemplateColumns: `${navWidth}px minmax(0, 1fr)` }}>
      <TopBar app={app} />

      <Sidebar app={app} />

      <main className="content">
        {tables.length === 0 ? (
          <p className="empty">{t('empty.formats')}</p>
        ) : (
          <>
            {/* the tabs in their own line, the chosen one underlined (v8 mockup, as the other three) */}
            <div className="view-tabs" role="tablist" aria-label={t('tab.label')}>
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

      {logOpen && (
        <section className="log" aria-label={t('log.title')}>
          <div className="log-resize" role="separator" aria-orientation="horizontal" title={t('log.resize')} onMouseDown={startLogResize} />
          <div className="log-bar">
            <button className="log-toggle" aria-label={t('log.collapse')} title={`${t('log.collapse')} (Ctrl+L)`} onClick={() => toggleLog(false)}>
              ▾
            </button>
            <h2>{t('log.title')}</h2>
            <button onClick={copyLog} disabled={logLines.length === 0}>
              {t('log.copyAll')}
            </button>
          </div>
          {/* read-only text: select with the mouse or Ctrl+A, copy with Ctrl+C */}
          <textarea
            readOnly
            spellCheck={false}
            aria-label={t('log.title')}
            style={{ height: logHeight }}
            value={logLines.map((e) => e.line).join('\n')}
          />
        </section>
      )}

      <footer
        className="statusbar"
        onContextMenu={(e) => {
          e.preventDefault();
          setOpenMenu(null);
          setMenu({ x: e.clientX, y: e.clientY, status: true });
        }}
      >
        {!logOpen && (
          <button className="log-toggle" aria-label={t('log.expand')} title={`${t('log.expand')} (Ctrl+L)`} onClick={() => toggleLog(true)}>
            ▴
          </button>
        )}
        <p
          className={shownStatus.level === 'error' ? 'status error' : shownStatus.level === 'warn' ? 'status warn' : 'status'}
          role="status"
          aria-live="polite"
          onClick={() => !logOpen && !window.getSelection()?.toString() && toggleLog(true)}
        >
          {shownStatus.text}
        </p>
        {shownStatus.unread > 0 && (
          <span className="badge" title={tn('log.unread', shownStatus.unread, shownStatus.unread)}>
            {shownStatus.unread}
          </span>
        )}
        {hiddenCount > 0 && <span className="source">{tn('hidden', hiddenCount, hiddenCount)}</span>}
        {source && (
          <span className="source" title={t('status.sourceTip')}>
            {converted ? t('status.sourceConverted', source) : t('status.source', source)}
          </span>
        )}
      </footer>

      {menu?.status && (
        <div className="menu" role="menu" aria-label={t('status.copy')} style={{ left: Math.min(menu.x, window.innerWidth - 220), top: Math.min(menu.y, window.innerHeight - 50) }}>
          <button role="menuitem" autoFocus onClick={() => copyText(shownStatus.text, t('copied.status'))}>
            {t('status.copy')}
          </button>
        </div>
      )}

      {/* header menu in the order of Rust (Grid.svelte): fit, fit all, hide, Columns..., show all, then the columns with a
          check mark; the last visible column cannot be hidden here (its header is what opens this menu) */}
      {menu?.header !== undefined && (
        <div
          key={`${menu.x},${menu.y}`}
          ref={keepInWindow}
          className="menu"
          role="menu"
          aria-label={t('colmenu.label')}
          style={{ left: Math.min(menu.x, window.innerWidth - 220), top: menu.y }}
        >
          <button
            role="menuitem"
            autoFocus
            onClick={() =>
              setWidths((old) => {
                const { [menu.header!]: _, ...rest } = old;
                return rest;
              })
            }
          >
            {t('colmenu.fit')}
          </button>
          <button role="menuitem" onClick={() => setWidths({})}>
            {t('colmenu.fitAll')}
          </button>
          <hr />
          <button role="menuitem" disabled={shownColumns.length < 2} onClick={() => setColumnHidden(menu.header!, true)}>
            {t('colmenu.hide')}
          </button>
          <button role="menuitem" onClick={() => setColsOpen(true)}>
            {t('colmenu.columns')}
          </button>
          <button role="menuitem" disabled={hiddenCount === 0} onClick={() => setHidden(new Set())}>
            {t('colmenu.showAll')}
          </button>
          <hr />
          {gridColumns.map((col) => {
            const shown = !hidden.has(col);
            return (
              <button key={col} role="menuitemcheckbox" aria-checked={shown} disabled={shown && shownColumns.length < 2} onClick={() => setColumnHidden(col, shown)}>
                <span className="check">{shown ? '✓' : ''}</span>
                {col}
              </button>
            );
          })}
        </div>
      )}

      {/* table list: add to or remove from the favorites */}
      {menu?.table !== undefined && (
        <MenuList
          key={`${menu.x},${menu.y}`}
          place={keepInWindow}
          items={[{ label: favorites.has(menu.table) ? t('fav.remove') : t('fav.add'), focus: true, run: () => toggleFavorite(menu.table!) }]}
          label={t('sidebar.label')}
          className="menu"
          style={{ left: menu.x, top: menu.y }}
        />
      )}

      {menu && menu.header === undefined && !menu.status && menu.table === undefined && (
        <MenuList
          key={`${menu.x},${menu.y}`}
          place={keepInWindow}
          items={cellItems}
          label={t('cellmenu.label')}
          // in the right half of the window its submenus open to the left
          className={menu.x > window.innerWidth / 2 ? 'menu cell-menu right' : 'menu cell-menu'}
          style={{ left: menu.x, top: menu.y }}
        />
      )}

      {job && (
        <div className="backdrop">
          <div className="about progress" role="dialog" aria-modal="true" aria-label={job.text}>
            <p>{job.kind === 'terms' && progress?.label ? t('terms.progress', progress.done, progress.total, progress.label) : progressText(job.text, progress, t)}</p>
            <progress max={progress?.total || undefined} value={progress?.total ? progress.done : undefined} />
            <button autoFocus onClick={() => bridge?.CancelJob?.()}>
              {t('job.cancel')}
            </button>
          </div>
        </div>
      )}

      {question && <QuestionDialog {...question} t={t} />}

      {exportAsk && <ExportAskDialog table={exportAsk.table} found={exportAsk.found} t={t} tn={tn} onAnswer={exportAsk.resolve} />}

      {displayWarn && (
        <div className="backdrop">
          <div className="about conversion" role="alertdialog" aria-modal="true" aria-labelledby="display-title">
            <h2 id="display-title">{t('display.title')}</h2>
            <p>
              {displayWarn.text}
              <br />
              {displayWarn.missing}
            </p>
            {displayWarn.command && (
              <p className="display-cmd">
                <span>{displayWarn.distro}: </span>
                <code>{displayWarn.command}</code>
                <button onClick={() => copyText(displayWarn.command, t('copied.value'))}>{t('display.copy')}</button>
              </p>
            )}
            <div className="col-actions">
              <a
                className="help-link"
                href={displayWarn.help}
                onClick={(e) => {
                  e.preventDefault(); // the default browser, never the app's own webview
                  window.runtime?.BrowserOpenURL?.(displayWarn.help);
                }}
              >
                {t('display.help')}
              </a>
              <button className="primary end" autoFocus onClick={() => setDisplayWarn(null)}>
                {t('display.ok')}
              </button>
            </div>
          </div>
        </div>
      )}

      {about && (
        <div className="backdrop" onClick={(e) => e.target === e.currentTarget && setAbout(null)}>
          <div className="about" role="dialog" aria-modal="true" aria-labelledby="about-title">
            <h2 id="about-title">{t('about.title')}</h2>
            {aboutLines(about, t).map((line) => (
              <p key={line}>{line}</p>
            ))}
            <p>
              {REPOS.map(([name, url], i) => (
                <span key={name}>
                  {i > 0 && ' / '}
                  <a
                    href={url}
                    title={`${t('about.openLink')}: ${url}`}
                    onClick={(e) => {
                      e.preventDefault(); // never navigate the app's own webview away
                      window.runtime?.BrowserOpenURL?.(url);
                    }}
                  >
                    {name}
                  </a>
                </span>
              ))}
            </p>
            <button className="primary" autoFocus onClick={() => setAbout(null)}>
              {t('about.close')}
            </button>
          </div>
        </div>
      )}

      {colsOpen && (
        <ColumnsDialog table={selectedTable} columns={gridColumns} hidden={hidden} setHidden={setHidden} onClose={() => setColsOpen(false)} t={t} />
      )}

      {prefsOpen && (
        <PrefsDialog
          terms={prefsOpen === 'settings' ? savedPrefs : termPrefs()}
          general={prefsOpen === 'settings' ? { theme, lang, scope: defaultScope, showNull } : null}
          termsFirst={view === 'terms'}
          t={t}
          onClose={() => setPrefsOpen(null)}
          onOk={(p, g) => {
            setPrefsOpen(null);
            applyTermPrefs(p, !!g);
            if (!g) return; // Preferences... of the tab: this run only
            window.go?.main?.App?.SetTermPrefs?.(p)?.catch(fail);
            if (g.theme !== theme) chooseTheme(g.theme);
            if (g.scope !== defaultScope) chooseDefaultScope(g.scope);
            if (g.showNull !== showNull) chooseShowNull(g.showNull);
            if (g.lang !== lang) chooseLang(g.lang);
          }}
        />
      )}
    </div>
  );
}

export default App;
