// Visualizador de bancos (Access, SQLite, DuckDB): abre um arquivo, lista tabelas, mostra dados, schema e SQL, exporta
// !T: Single-screen viewer talking to Go through the Wails IPC bridge (window.go.main.App). Every visible text comes
// from the catalogs in ../../i18n (see i18n.ts)

import { useEffect, useLayoutEffect, useMemo, useRef, useState } from 'react';
import './App.css';
import './TopBar.css';
import './Sidebar.css';
import './Grid.css';
import { LANGS, translate } from './i18n';
import type { MenuName } from './types';
import { aboutLines, clampLogHeight, clampNavWidth, favoritesFirst, filterLabel, gridText, hasAllWords, normalizeText, nullableText, progressText, REPORT_FORMATS, REPOS, ROW_LIMITS, SAME_BUTTONS, SCOPES, searchWords, sumRows, TYPING_PAUSE, VIEWS } from './logic';
import { useAppState } from './state';
import { useStatus } from './StatusBar';
import { PrefsDialog, useSettings } from './Preferences';
import { useSql } from './SqlTab';
import { useTable } from './DataTab';
import { useExporting } from './exporting';
import { useTerms } from './TermsTab';
import { ColumnsDialog, ExportAskDialog, QuestionDialog, useDialogs } from './dialogs';
import { useDatabase } from './database';
import { useActions } from './actions';
import { keepInWindow, MenuList } from './Menu';
import { Sized } from './Sized';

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
  const { about, busy, colsOpen, converted, counts, dbName, defaultScope, defaultScopeRef, displayWarn } = app;
  const { exportAsk, favorites, filter, filters, hidden, job, lang, langRef, latest, limit, loadedFind } = app;
  const { logHeight, logLines, logOpen, markReq, menu, navWidth, num, openMenu, page, pathText, prefsOpen } = app;
  const { progress, querying, question, result, rowCount, savedPrefs, schema, scope, search, searching } = app;
  const { searchRef, searchReq, sel, selectedTable, setAbout, setColsOpen, setDefaultScope, setDisplayWarn } = app;
  const { setFilter, setHidden, setHits, setLang, setLogHeight, setMarkedRows, setMenu, setNavWidth } = app;
  const { setOnlyMarked, setOpenMenu, setPathText, setPrefsOpen, setProgress, setScope, setSearch } = app;
  const { setSearching, setSel, setShowNull, setSql, setStatusText, setTableFilter, setTableSearch } = app;
  const { setTermGrid, setTermsTable, setTermsText, setThemeState, setView, setWidths, shownFind, shownTable } = app;
  const { showNull, sort, source, sql, sqlRef, started, t, tableFilter, tables, tableSearch, termGrid } = app;
  const { termGridReq, termsRef, termsRes, termsTable, termsText, theme, tn, toggleFavorite, view, viewName } = app;
  const { addLog, copyLog, copyText, fail, shownStatus, toggleLog, applyTermPrefs, chooseDefaultScope } = app;
  const { chooseLang, chooseShowNull, chooseTheme, termPrefs, runSql, applyFilters, changeLimit, colStyle } = app;
  const { gridColumns, gridRows, hiddenCount, isMarked, loadTable, markCount, markList, narrowed, numericCols } = app;
  const { onlyShown, openHit, pageText, searchAll, setColumnHidden, shownColumns, shownHits, sortBy } = app;
  const { toggleMark, bridge, exportItems, exportTerms, formats, save, canSearchTerms, clearTerms, copyHits } = app;
  const { inputLines, notFound, runTerms, termsFound, termsHits, termsKeys, anyModal, dialogOpen } = app;
  const { closeDatabase, loadDatabase, openPath, openTyped, quit, reload, cellItems, focusSearch, goTables } = app;
  const { gridKeys, menus, showView, toggleMenu } = app;
  const [pathFocused, setPathFocused] = useState(false);
  const pathRef = useRef<HTMLInputElement>(null);
  const [pathElided, setPathElided] = useState(false); // path longer than the field: its start is hidden
  useEffect(() => setSel(null), [view]); // Edit > Copy... never copies a cell of another tab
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

  // path field as ImGui ElideLeft (Zig): a path longer than the field shows its end, the file name, with "..." in
  // front; with the focus it scrolls as any field
  useLayoutEffect(() => {
    const el = pathRef.current;
    if (!el) return;
    const fit = () => {
      if (!pathFocused) el.scrollLeft = el.scrollWidth;
      setPathElided(!pathFocused && el.scrollWidth > el.clientWidth);
    };
    fit();
    window.addEventListener('resize', fit);
    return () => window.removeEventListener('resize', fit);
  }, [pathText, pathFocused]);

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

  // dragging the right edge of a Data header sets the column width (header menu > Size column to fit undoes it)
  function startColResize(e: React.MouseEvent<HTMLElement>, col: string) {
    e.preventDefault();
    e.stopPropagation();
    const startX = e.clientX;
    const startW = e.currentTarget.parentElement!.getBoundingClientRect().width;
    const move = (ev: MouseEvent) => setWidths((old) => ({ ...old, [col]: Math.max(24, Math.round(startW + ev.clientX - startX)) }));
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

  const visibleTables = useMemo(() => {
    const words = searchWords(tableFilter);
    return favoritesFirst(words.length ? tables.filter((tb) => hasAllWords(normalizeText(tb), words)) : tables, favorites);
  }, [tables, tableFilter, favorites]);

  const appRef = useRef<HTMLDivElement>(null);
  useEffect(() => {
    for (const el of Array.from(appRef.current?.children ?? [])) el.toggleAttribute('inert', anyModal && !el.classList.contains('backdrop'));
  }, [anyModal]);
  const nullText = showNull ? t('cell.null') : '';

  latest.current = {
    ...{ openPath, loadDatabase, quit, reload, focusSearch, showView },
    save: (saveAs: boolean) => dbName && save(saveAs),
    closeDatabase: () => dbName && closeDatabase(),
    focusTables: goTables,
    toggleFavorite: () => selectedTable && toggleFavorite(selectedTable),
    modal: () => dialogOpen,
    busy: () => busy,
  };

  const menuButton = (name: MenuName, label: string) => (
    <button aria-haspopup="menu" aria-expanded={openMenu === name} onClick={toggleMenu(name)}>
      {label}
    </button>
  );

  const grid = (
    <table>
      <thead>
        <tr>
          {/* Data: the narrow column of the boxes that mark rows, no title (its tip says what it is) */}
          {view === 'data' && <th className="mark" title={t('mark.tip')} />}
          {shownColumns.map((col) => (
            <th
              key={col}
              scope="col"
              className={numericCols.has(col) ? 'num' : undefined}
              style={colStyle(col)}
              title={col}
              aria-sort={view === 'data' && sort?.column === col ? (sort.desc ? 'descending' : 'ascending') : undefined}
              onClick={view === 'data' ? (e) => !(e.target as HTMLElement).classList.contains('col-resize') && sortBy(col) : undefined}
              onContextMenu={
                view === 'data'
                  ? (e) => {
                      e.preventDefault();
                      setOpenMenu(null);
                      setMenu({ x: e.clientX, y: e.clientY, header: col });
                    }
                  : undefined
              }
            >
              {col}
              {view === 'data' && sort?.column === col && <span className="sort-mark" aria-hidden="true">{sort.desc ? ' ▼' : ' ▲'}</span>}
              {view === 'data' && <span className="col-resize" onMouseDown={(e) => startColResize(e, col)} />}
            </th>
          ))}
        </tr>
      </thead>
      <tbody>
        {gridRows.map((row, idx) => (
          <tr key={idx} className={sel?.row === row ? 'selected' : undefined}>
            {view === 'data' && (
              <td className="mark">
                <input type="checkbox" aria-label={t('mark.tip')} checked={isMarked(row)} onChange={() => toggleMark(row)} />
              </td>
            )}
            {shownColumns.map((col) => (
              <td
                key={col}
                className={typeof row[col] === 'number' ? 'num' : undefined}
                style={colStyle(col)}
                aria-selected={sel?.row === row && sel.col === col ? 'true' : undefined}
                tabIndex={-1} // focusable: keyboard and UI Automation can select a cell and open its menu (menu key)
                onFocus={() => setSel({ row, col })}
                onClick={() => setSel({ row, col })}
                onContextMenu={(e) => {
                  e.preventDefault();
                  setOpenMenu(null);
                  setSel({ row, col });
                  // the menu key may report no position: open the menu under the cell
                  const r = e.currentTarget.getBoundingClientRect();
                  setMenu(e.clientX || e.clientY ? { x: e.clientX, y: e.clientY } : { x: r.left + 8, y: r.bottom });
                }}
              >
                {gridText(row[col], nullText)}
              </td>
            ))}
          </tr>
        ))}
      </tbody>
    </table>
  );

  return (
    <div className="app" ref={appRef} style={{ gridTemplateColumns: `${navWidth}px minmax(0, 1fr)` }}>
      <header className="top">
        <nav className="menubar" aria-label={t('menu.main')}>
          {menus.map(([name, label, items]) => (
            <div className="menu-root" key={name}>
              {menuButton(name, label)}
              {openMenu === name && <MenuList items={items} label={label} className="dropdown" />}
            </div>
          ))}
        </nav>
        {/* path bar: the field takes the line (Enter opens it), Open... (the file dialog) and Export... on the right */}
        <div className="pathbar">
          <div className={pathElided ? 'path elided' : 'path'}>
            <input
              ref={pathRef}
              type="text"
              spellCheck={false}
              placeholder={t('top.path')}
              aria-label={t('top.path')}
              value={pathText}
              disabled={busy}
              onChange={(e) => setPathText(e.target.value)}
              onKeyDown={(e) => e.key === 'Enter' && openTyped()}
              onFocus={() => setPathFocused(true)}
              onBlur={() => setPathFocused(false)}
            />
          </div>
          <button disabled={busy} onClick={() => loadDatabase()}>
            <Sized text={t('top.open')} all={SAME_BUTTONS} />
          </button>
          <div className="menu-root">
            <button aria-haspopup="menu" aria-expanded={openMenu === 'exportBar'} disabled={busy || tables.length === 0} onClick={toggleMenu('exportBar')}>
              <Sized text={t('top.export')} all={SAME_BUTTONS} />
            </button>
            {openMenu === 'exportBar' && <MenuList items={exportItems} label={t('menu.export')} className="dropdown right" />}
          </div>
        </div>
      </header>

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
          onKeyDown={(e) => e.key === 'Enter' && setTableFilter(filter)}
          disabled={tables.length === 0}
        />
        {/* as Zig: the table name and its row count */}
        {tables.length > 0 && (
          <div className="table-head">
            <span>{t('sidebar.table')}</span>
            <span>{t('sidebar.rows')}</span>
          </div>
        )}
        <ul>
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
                {counts[table] >= 0 && <span className="count">{num(counts[table])}</span>}
              </button>
            </li>
          ))}
        </ul>
        {tables.length > 0 && visibleTables.length === 0 && <p className="empty">{t('sidebar.noMatch')}</p>}
      </nav>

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
            {/* only the Data tab has this bar (search, scope, Rows, Columns...), as Python: the Terms tab starts its label
                under the tabs (review 1.4.1: the table name pushed it 30 px down), Schema its grid and SQL its box (141b:
                no search of the result there) */}
            {view === 'data' && (
            <div className="content-bar">
              <h2>{selectedTable}</h2>
              <input
                ref={searchRef}
                type="search"
                className="search"
                placeholder={t('search.label')}
                aria-label={t('search.label')}
                title={t('search.tip')}
                value={search}
                onChange={(e) => setSearch(e.target.value)}
                onKeyDown={(e) => e.key === 'Enter' && setTableSearch(search.trim())}
              />
              <div className="tabs" role="radiogroup" aria-label={t('scope.label')}>
                {SCOPES.map((s) => (
                  <button key={s} role="radio" aria-checked={scope === s} onClick={() => setScope(s)}>
                    {t(`scope.${s}`)}
                  </button>
                ))}
              </div>
              <label className="field">
                {t('rows.label')}
                <select value={limit} onChange={(e) => changeLimit(Number(e.target.value))}>
                  {ROW_LIMITS.map((n) => (
                    <option key={n} value={n}>
                      {n}
                    </option>
                  ))}
                </select>
              </label>
              <button onClick={() => setColsOpen(true)} disabled={gridColumns.length === 0} title={t('cols.tip')}>
                {t('cols.button')}
              </button>
            </div>
            )}

            {view === 'data' && filters.length > 0 && (
              <div className="filters" role="group" aria-label={t('filters.group')}>
                {filters.map((f) => (
                  <span key={f.column} className="chip">
                    <span>{t('filters.chip', filterLabel(f))}</span>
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
                {querying ? (
                  <button onClick={() => bridge?.CancelJob?.()}>{t('sql.cancel')}</button>
                ) : (
                  <button onClick={() => runSql()} title="Ctrl+Enter">
                    {t('sql.run')}
                  </button>
                )}
              </div>
            )}

            {/* Advanced Search (standard 22, mockup v8), top to bottom: the label and the terms (Enter searches, Ctrl+Enter
                a new line), then "N input lines" | Clear Search; a faint line; the result (summary, tables and grid,
                "showing"), then Preferences... | Export... Copy Data Save; a faint line; the terms not found with Copy
                under them at the right. Every button the same size; Search, Save and that Copy highlighted. The tab
                scrolls when it does not fit; nothing scrolls by itself */}
            {view === 'terms' && (
              <div className="terms">
                <label className="terms-label" htmlFor="terms-text">
                  {t('terms.label')}
                </label>
                <textarea
                  id="terms-text"
                  ref={termsRef}
                  className="terms-text"
                  rows={8}
                  aria-label={t('tab.terms')}
                  placeholder={t('terms.hint')}
                  spellCheck={false}
                  value={termsText}
                  onChange={(e) => setTermsText(e.target.value)}
                  onKeyDown={termsKeys}
                />
                <div className="terms-bar">
                  <span className="info">{tn('terms.lines', inputLines, num(inputLines))}</span>
                  <button disabled={!termsText && !termsRes} onClick={clearTerms}>
                    <Sized text={t('terms.clear')} all={SAME_BUTTONS} />
                  </button>
                  <button className="primary" disabled={!canSearchTerms} onClick={runTerms} title="Enter">
                    <Sized text={t('terms.search')} all={SAME_BUTTONS} />
                  </button>
                </div>
                <hr className="faint" />
                <section className="terms-result" aria-label={t('terms.result')}>
                  {termsRes && (
                    <>
                      <p className="terms-summary">
                        {t(
                          'terms.summary',
                          tn('terms.found', termsRes.res.terms.length, num(termsRes.res.terms.length - termsRes.res.notFound.length), num(termsRes.res.terms.length)),
                          tn('terms.rows', sumRows(termsRes.res.tables), num(sumRows(termsRes.res.tables))),
                          tn('terms.tables', termsRes.res.tables.length, num(termsRes.res.tables.length)),
                        ) + (termsRes.only ? ` ${t('terms.onlyIn', termsRes.only)}` : '')}
                      </p>
                      <div className="terms-hits">
                        <ul className="hits">
                          {termsRes.res.tables.map((h) => (
                            <li key={h.table}>
                              <button className="table-item" aria-current={h.table === termsTable ? 'true' : undefined} onClick={() => setTermsTable(h.table)}>
                                {t('hits.item', h.table, num(h.rows))}
                              </button>
                            </li>
                          ))}
                        </ul>
                        <div className="table-container" tabIndex={0} role="region" aria-label={t('grid.region', termsTable, viewName(view))} onKeyDown={gridKeys}>
                          {termGrid && grid}
                        </div>
                      </div>
                      <footer className="info">{termGrid && tn('info.showing', termsHits, termsTable, num(termGrid.rows.length), num(termsHits))}</footer>
                    </>
                  )}
                </section>
                <div className="terms-actions">
                  <button onClick={() => setPrefsOpen('terms')}>
                    <Sized text={t('terms.preferences')} all={SAME_BUTTONS} />
                  </button>
                  <div className="menu-root">
                    <button aria-haspopup="menu" aria-expanded={openMenu === 'termsOut'} disabled={!termsFound} onClick={toggleMenu('termsOut')}>
                      <Sized text={t('top.export')} all={SAME_BUTTONS} />
                    </button>
                    {openMenu === 'termsOut' && <MenuList items={formats(REPORT_FORMATS, exportTerms)} label={t('export.terms')} className="dropdown right up" />}
                  </div>
                  <button disabled={!termsFound} onClick={copyHits}>
                    <Sized text={t('terms.copyRows')} all={SAME_BUTTONS} />
                  </button>
                  <button className="primary" disabled={!termsFound} onClick={() => exportTerms('xlsx')}>
                    <Sized text={t('terms.save')} all={SAME_BUTTONS} />
                  </button>
                </div>
                <hr className="faint" />
                <div className="terms-missing">
                  <h3>{t('terms.notFound', num(notFound.length))}</h3>
                  <textarea readOnly rows={5} aria-label={t('terms.notFound', num(notFound.length))} value={notFound.join('\n')} />
                  <button
                    className="primary"
                    disabled={notFound.length === 0}
                    onClick={() => copyText(notFound.join('\r\n'), tn('copied.terms', notFound.length, notFound.length))}
                  >
                    <Sized text={t('status.copy')} all={SAME_BUTTONS} />
                  </button>
                </div>
              </div>
            )}

            {/* tabIndex: the scroll area must be reachable and scrollable by keyboard */}
            {view !== 'terms' && (
            <div
              className="table-container"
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
              ) : view === 'schema' ? (
                <table className="schema">
                  <thead>
                    <tr>
                      <th scope="col">{t('schema.column')}</th>
                      <th scope="col">{t('schema.type')}</th>
                      <th scope="col">{t('schema.nullable')}</th>
                    </tr>
                  </thead>
                  <tbody>
                    {schema.map((col) => (
                      <tr key={col.name}>
                        <td>{col.name}</td>
                        <td>{col.type}</td>
                        <td>{nullableText(col.null, t)}</td>
                      </tr>
                    ))}
                  </tbody>
                </table>
              ) : (
                grid
              )}
              {view === 'data' && !searchAll && gridRows.length === 0 && <p className="empty">{narrowed ? t('empty.noFilterMatch') : t('empty.noRows')}</p>}
              {view === 'data' && !searchAll && gridRows.length > 0 && shownColumns.length === 0 && <p className="empty">{t('empty.noColumns')}</p>}
            </div>
            )}

            {view !== 'terms' && (
              <footer className="info">
                {/* with marked rows: their count, and on the right the discreet "Only marked" (View > Only marked rows) */}
                {view === 'data' && !searchAll && markCount > 0 && (
                  <label className="only-marked">
                    <input type="checkbox" checked={onlyShown} onChange={(e) => setOnlyMarked(e.target.checked)} />
                    {t('mark.only')}
                  </label>
                )}
                {view === 'sql'
                  ? result && tn('info.sql', result.rows.length, result.rows.length) + (result.more ? t('info.sqlLimit', limit) : '')
                  : searchAll
                    ? shownHits
                      ? tn('info.searchAll', shownHits.length, shownHits.length, tableSearch)
                      : searching && progressText(t('job.searching'), progress, t)
                    : pageText() + (markCount > 0 ? tn('mark.count', markCount, markCount) : '')}
                {/* pages of the Data tab (standard 13h): previous and next, disabled at the ends */}
                {view === 'data' && !searchAll && rowCount > 0 && (
                  <span className="pager">
                    <button aria-label={t('page.prev')} title={t('page.prev')} disabled={page === 0} onClick={() => loadTable(shownTable, limit, filters, shownFind, page - 1)}>
                      ◀
                    </button>
                    <button aria-label={t('page.next')} title={t('page.next')} disabled={(page + 1) * limit >= rowCount} onClick={() => loadTable(shownTable, limit, filters, shownFind, page + 1)}>
                      ▶
                    </button>
                  </span>
                )}
              </footer>
            )}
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
