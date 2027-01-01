// Actions: copies, focus moves, the menu trees (one tree in the 4 apps) and the grid keys
import { LANGS } from './i18n';
import type { WithDatabase } from './App';
import type { MenuItem, MenuName, View } from './types';
import { cellText, FIT_ROWS, MATCHES, REPORT_FORMATS, ROW_CHOICES, rowToTsv, SCOPES, TABLE_FORMATS, THEMES, typedPath, VIEWS, withFilter } from './logic';

export function useActions(app: WithDatabase) {
  const { busy, dbName, defaultMatch, defaultScope, filters, lang, limit, logLines, logOpen, openMenu, querying } = app;
  const { pathText } = app;
  const { scope, searchRef, sel, selectedTable, setColsOpen, setMenu, setOnlyMarked, setOpenMenu } = app;
  const { setPrefsOpen, setScope, setView, showNull, sql, sqlRef, t, tables, termsRef, theme, toggleFavorite } = app;
  const { view, viewName, copyLog, copyText, toggleLog, chooseDefaultMatch, chooseDefaultScope, chooseLang } = app;
  const { chooseShowNull, chooseTheme, runSql, applyFilters, changeLimit, gridColumns, markCount, markList } = app;
  const { onlyShown, toggleMark, unmarkAll, exportItems, exportMarked, exportTerms, formats, save } = app;
  const { canSearchTerms, copyHits, runTerms, openAbout, closeDatabase, loadDatabase, openTyped, quit, reload } = app;
  const { termsMarked, unmarkTerms } = app;
  const copyCell = () => sel && copyText(cellText(sel.row[sel.col]), t('copied.value'));
  const copyRow = (withHeader: boolean) =>
    sel && copyText(rowToTsv(gridColumns, sel.row, withHeader), t(withHeader ? 'copied.rowHeader' : 'copied.row'));
  const filterBySel = () => sel && applyFilters(withFilter(filters, { column: sel.col, value: sel.row[sel.col] ?? null }));
  const focusSearch = () => {
    const focus = () => {
      searchRef.current?.focus();
      searchRef.current?.select();
    };
    if (view === 'data') return focus();
    setView('data'); // only the Data tab has the search field (Schema, SQL and Terms have none, as Python)
    setTimeout(focus); // the field exists after this render
  };
  const showView = (v: View) => {
    if (!dbName) return;
    setView(v);
    if (v === 'sql') setTimeout(() => sqlRef.current?.focus()); // the field exists after this render
    if (v === 'terms') setTimeout(() => termsRef.current?.focus());
  };
  // View > Go to the table list: the focus on the open table of the list, or on its first table
  const goTables = () => ((document.querySelector('.sidebar [aria-current]') ?? document.querySelector('.sidebar .table-item')) as HTMLElement | null)?.focus();
  // menus drawn from data (standard item 28: every button has a menu item, the same tree in the 4 apps); items are
  // disabled as their button
  const radios = <V,>(values: V[], current: V, label: (v: V) => string, choose: (v: V) => void): MenuItem[] =>
    values.map((v) => ({ label: label(v), checked: v === current, radio: true, run: () => choose(v) }));
  const fileItems: MenuItem[] = [
    // off while a file opens, as the Open... button and the shortcuts (the opening leaves the menus free, decision 5)
    { label: t('menu.open'), kbd: 'Ctrl+O', on: !busy, run: () => loadDatabase() },
    { label: t('menu.openTyped'), on: !busy && !!typedPath(pathText), run: openTyped }, // needs a path, as Python and Tauri
    { label: t('menu.reopen'), kbd: 'F5', on: !busy, run: reload },
    { sep: true },
    // off too while another file opens: their job would take the place, and the Cancel, of the opening
    { label: t('menu.save'), kbd: 'Ctrl+S', on: !!dbName && !busy, run: () => save(false) },
    { label: t('menu.saveAs'), kbd: 'Ctrl+Shift+S', on: !!dbName && !busy, run: () => save(true) },
    { label: t('menu.export'), on: !!dbName && !busy, items: exportItems },
    { sep: true },
    { label: t('menu.close'), kbd: 'Ctrl+W', on: !!dbName && !busy, run: () => closeDatabase() },
    { sep: true },
    { label: t('menu.exit'), kbd: 'Ctrl+Q', run: () => quit() },
  ];
  const markItem = { label: t('menu.mark'), kbd: t('kbd.space'), run: () => sel && toggleMark(sel.row) };
  const editItems: MenuItem[] = [
    { label: t('cellmenu.copy'), kbd: 'Ctrl+C', on: !!sel, run: copyCell },
    { label: t('cellmenu.copyRow'), on: !!sel, run: () => copyRow(false) },
    { label: t('cellmenu.copyRowHeader'), on: !!sel, run: () => copyRow(true) },
    { label: t('menu.copyLog'), on: logLines.length > 0, run: copyLog },
    { sep: true },
    { label: t('menu.search'), kbd: 'Ctrl+F', on: tables.length > 0, run: focusSearch },
    { label: t('cellmenu.filter'), on: view === 'data' && !!sel, run: filterBySel },
    { label: t('cellmenu.clear'), on: view === 'data' && filters.length > 0, run: () => applyFilters([]) },
    { sep: true },
    { ...markItem, on: view === 'data' && !!sel },
    { label: t('menu.unmarkAll'), on: markList.length > 0, run: unmarkAll },
  ];
  // View > Run SQL, as the Run button (its Ctrl+Enter is the SQL box's): a file open, no job (an opening ran it on the
  // old file) and SQL in the box; from the other tabs, in the SQL tab; off in the Advanced Search tab, as Python
  const canRunSql = !!dbName && !busy && !!sql.trim() && !querying && view !== 'terms';
  const runSqlTab = () => (showView('sql'), runSql());
  const viewItems: MenuItem[] = [
    ...VIEWS.map((v): MenuItem => ({ label: viewName(v), on: !!dbName, run: () => showView(v) })), // no mark on the open tab (owner 10/12)
    { sep: true },
    { label: t('rows.label'), items: radios(ROW_CHOICES, limit, (n) => (n === FIT_ROWS ? t('rows.fit') : String(n)), changeLimit) },
    { label: t('cols.button'), on: view === 'data' && gridColumns.length > 0, run: () => setColsOpen(true) },
    { label: t('scope.label'), on: view === 'data' && tables.length > 0, items: radios(SCOPES, scope, (s) => t(`scope.${s}`), setScope) },
    { label: t('menu.onlyMarked'), on: markCount > 0, checked: onlyShown, run: () => setOnlyMarked(!onlyShown) },
    { label: t('menu.goTables'), on: tables.length > 0, run: goTables },
    { label: t('fav.toggle'), kbd: 'Ctrl+D', on: !!selectedTable, run: () => toggleFavorite(selectedTable) },
    { sep: true },
    { label: t('menu.runSql'), kbd: 'Ctrl+Enter', on: canRunSql, run: runSqlTab },
    // the Templates... list of the SQL tab; after this click's own handlers, which close every menu
    { label: t('sql.templates'), on: !!dbName, run: () => (showView('sql'), setTimeout(() => setOpenMenu('sqlTpl'))) },
    { label: t('terms.run'), kbd: 'Enter', on: view === 'terms' && canSearchTerms, run: runTerms },
    { sep: true },
    { label: t('menu.log'), checked: logOpen, run: () => toggleLog() },
  ];
  const settingsItems: MenuItem[] = [
    { label: t('menu.theme'), items: radios(THEMES, theme, (th) => t(`theme.${th}`), chooseTheme) },
    { label: t('menu.language'), items: LANGS.map((l) => ({ label: t(`lang.${l}`), lang: l, checked: lang === l, radio: true, run: () => chooseLang(l) })) },
    { label: t('menu.searchScope'), items: radios(SCOPES, defaultScope, (s) => t(`scope.${s}`), chooseDefaultScope) },
    { label: t('menu.termMatch'), items: radios(MATCHES, defaultMatch, (m) => t(`terms.${m}`), chooseDefaultMatch) },
    { label: t('menu.showNull'), checked: showNull, run: () => chooseShowNull(!showNull) },
    { sep: true },
    { label: t('menu.preferences'), run: () => setPrefsOpen('settings') },
  ];
  const menus: [MenuName, string, MenuItem[]][] = [
    ['file', t('menu.file'), fileItems],
    ['edit', t('menu.edit'), editItems],
    ['view', t('menu.view'), viewItems],
    ['settings', t('menu.settings'), settingsItems],
    ['help', t('menu.help'), [{ label: t('about.title'), run: openAbout }]],
  ];
  const copyItems: MenuItem[] = [
    { label: t('cellmenu.copy'), kbd: 'Ctrl+C', focus: true, run: copyCell },
    { label: t('cellmenu.copyRow'), run: () => copyRow(false) },
    { label: t('cellmenu.copyRowHeader'), run: () => copyRow(true) },
  ];
  // menu of a grid cell (standard item 14: the value filters, then the copies); Data adds the marks, Terms the copy of
  // every row found, its own marks and the report, in the order of Python
  const cellItems: MenuItem[] =
    view === 'data'
      ? [
          { label: t('cellmenu.filter'), run: filterBySel },
          { label: t('cellmenu.clear'), on: filters.length > 0, run: () => applyFilters([]) },
          { sep: true },
          ...copyItems,
          { sep: true },
          { ...markItem },
          { label: t('mark.export'), on: markList.length > 0, items: formats(TABLE_FORMATS, exportMarked) },
          { label: t('menu.unmarkAll'), on: markList.length > 0, run: unmarkAll },
        ]
      : view === 'terms'
        ? [
            ...copyItems,
            { label: t('terms.copyHits'), run: copyHits },
            { sep: true },
            { ...markItem },
            { label: t('menu.unmarkAll'), on: termsMarked > 0, run: unmarkTerms },
            { sep: true },
            { label: t('export.terms'), items: formats(REPORT_FORMATS, exportTerms) },
          ]
        : copyItems;

  const toggleMenu = (name: MenuName) => (e: React.MouseEvent) => {
    e.stopPropagation(); // the window click handler would close it again
    setMenu(null);
    setOpenMenu(openMenu === name ? null : name);
  };
  // keys of a grid: Ctrl+C copies the selected cell (unless the user marked text with the mouse: native copy),
  // Space marks or unmarks its row (Data tab, Advanced Search; on the box itself the box does it)
  const gridKeys = (e: React.KeyboardEvent) => {
    const k = e.key.toLowerCase();
    const ctrl = e.ctrlKey || e.metaKey;
    // arrows between the cells, as the other three: the focus goes to the next cell, which is then the chosen one and
    // shows; from the grid itself (Tab) they enter its chosen cell or the first one
    if (e.key.startsWith('Arrow') && !ctrl && !e.altKey && !(e.target instanceof HTMLInputElement)) {
      const grid = e.currentTarget;
      const td = (e.target as HTMLElement).closest('td');
      const tr = td?.parentElement;
      const next = e.target === grid ? (grid.querySelector('td[aria-selected]') ?? grid.querySelector('td[tabindex]'))
        : !td ? null : e.key === 'ArrowLeft' ? td.previousElementSibling : e.key === 'ArrowRight' ? td.nextElementSibling
        : (e.key === 'ArrowUp' ? tr?.previousElementSibling : tr?.nextElementSibling)?.children[td.cellIndex];
      if (next instanceof HTMLElement && next.hasAttribute('tabindex')) (e.preventDefault(), next.focus());
      return;
    }
    const action =
      !sel ? null
      : ctrl && k === 'c' && e.shiftKey ? null // no Ctrl+Shift+C (owner 10/12): Edit > Copy row
      : ctrl && k === 'c' && !window.getSelection()?.toString() ? copyCell
      : e.key === ' ' && (view === 'data' || view === 'terms') && !(e.target instanceof HTMLInputElement) ? () => toggleMark(sel.row)
      : null;
    if (!action) return;
    e.preventDefault();
    action();
  };
  return {
    ...{ copyCell, copyRow, filterBySel, focusSearch, showView, goTables, radios, fileItems, editItems, viewItems },
    ...{ settingsItems, menus, copyItems, cellItems, toggleMenu, gridKeys, canRunSql, runSqlTab },
  };
}
