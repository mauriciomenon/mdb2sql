// Advanced Search: the pasted terms searched in every column of the tables, the result and its copies
import { Fragment, useEffect, useMemo, useRef } from 'react';
import './TermsTab.css';
import type { AppCtx, WithExporting } from './App';
import type { Marks, Row, TermsResult, TermStep } from './types';
import { FIT_ROWS, markedRows, MATCHES, missText, pageRows, parseTerms, REPORT_FORMATS, rowKey, rowsArea, rowToTsv, SAME_BUTTONS, sumRows, TERM_EXAMPLES, termKey, termLines, tsvField } from './logic';
import { OnlyMarked } from './DataTab';
import { Grid } from './Grid';
import { MenuList } from './Menu';
import { Sized } from './Sized';

const MODE_SEP = ' · '; // the separator of the items of terms.mode, in the 3 languages
const BOX_BASE = 10; // the flex base of the 3 boxes (TermsTab.css: their padding and border), as Rust
const STEP_NAMED = 2; // the terms a step names in its line, and at most in its tip, as Python
const STEP_TIP = 30;

// the rows a search left in one table (limit 0 = all); marks: only these of them
type Found = { res: TermsResult; contains: boolean };
const rowsFound = ({ res, contains }: Found, table: string, limit: number, marks: Row[] = []) =>
  res.before?.length || marks.length
    ? window.go?.main?.App?.StepRows?.(res.before ?? [], table, res.terms, contains, limit, marks)
    : window.go?.main?.App?.TermRows?.(table, res.terms, contains, limit);

export function useTerms(app: WithExporting) {
  const { busy, ignore, match, selectedTable, setJob, setProgress, setTermsRes, setTermsTable, setTermsText } = app;
  const { t, tables, termsReq, termsRes, termsScope, termsTable, termsText, tn, copyText, fail, failAs, setError } = app;
  const { jobCancelled, warn, inResults, setInResults, setMatch, termsRef, termsSteps, setTermsSteps } = app;
  const { askMarked, termsMarks, setTermsMarks } = app;
  // Terms tab (standard item 32): Go searches every column of the tables in the engine, as a job with progress and
  // Cancel; the answer of an older search never shows
  const termsInfo = useMemo(() => parseTerms(termsText, ignore), [termsText, ignore]);
  const inputLines = useMemo(() => termLines(termsText).length, [termsText]); // the lines of the box (BRIEF 22)
  // "Current table" with no table open: nothing to search (review 29/11: it searched every table)
  const canSearchTerms = termsInfo.terms.length > 0 && (termsScope === 'all' || !!selectedTable);
  function runTerms() {
    if (!window.go?.main?.App?.SearchTerms || !canSearchTerms || tables.length === 0 || busy) return;
    const before = inResults ? termsSteps : [];
    const only = before[0]?.only ?? (termsScope === 'table' ? selectedTable : '');
    void search([...before, { text: termsText, terms: termsInfo.terms, contains: match === 'contains', ignore, only }], before.length > 0 ? 'add' : 'new');
  }
  // one path for a new search, one more step ('add': the text of the box becomes it) and the steps left by Back, × or an
  // edit ('again'). A new search drops the marks, the others keep the ones of the rows still found (as Python). Cancelled
  // or failed, the result before it comes back with its marks, but not 'again': that one is of the steps before
  async function search(steps: TermStep[], how: 'new' | 'add' | 'again') {
    const shown = how === 'again' ? { res: null, table: '' } : { res: termsRes, table: termsTable };
    const marks = how === 'new' ? {} : termsMarks;
    const b = window.go?.main?.App;
    const { text, contains, ignore: skip, only } = steps[steps.length - 1];
    const before = steps.slice(0, -1).map((s) => ({ terms: s.terms, contains: s.contains }));
    const req = ++termsReq.current;
    setTermsRes(null);
    setTermsMarks(marks);
    setError('');
    jobCancelled.current = false;
    setJob({ kind: 'terms', text: t('job.searching') });
    setProgress(null);
    try {
      const args = [termLines(text), contains, only, skip.blank, skip.dash] as const;
      const res = await (before.length ? b?.SearchSteps?.(before, ...args) : b?.SearchTerms?.(...args));
      const left = res && (await marksLeft(marks, { res, contains }));
      if (req !== termsReq.current || !res) return;
      setTermsSteps(steps);
      if (how === 'add') setTermsText('');
      setTermsMarks(left!);
      setTermsRes({ res, contains, only });
      setTermsTable(res.tables?.[0]?.table ?? '');
    } catch (err) {
      if (req !== termsReq.current) return;
      setTermsRes(shown.res);
      setTermsTable(shown.table);
      setTermsMarks(termsMarks);
      if (jobCancelled.current) warn(t('terms.cancelled')); // "Search cancelled", a warning (decision 9)
      else failAs('status.error', err);
    } finally {
      setJob(null);
    }
  }
  // the marks of the rows a result still has: the engine finds the marked rows of each table again
  async function marksLeft(marks: Marks, found: Found) {
    const left: Marks = {};
    for (const { table } of found.res.tables) {
      const rows = markedRows(marks, table);
      if (!rows.length) continue;
      const kept = await rowsFound(found, table, 0, rows);
      if (jobCancelled.current) throw new Error(t('terms.cancelled'));
      left[table] = new Map((kept?.rows ?? []).map((row) => [rowKey(row, kept!.columns), row]));
    }
    return left;
  }
  // New search | In results: the list of the only step leaves the box for its line over it, and comes back
  function chooseTarget(results: boolean) {
    if (termsSteps.length === 1) {
      const { text } = termsSteps[0];
      if (results && termsText === text) setTermsText('');
      else if (!results && !termsText) setTermsText(text);
    }
    setInResults(results);
    termsRef.current?.focus();
  }
  // the steps left are searched again; they change at once, not when Go answers: cancelled, the step being edited would
  // be there twice (as Python); the result goes too, because it is the one of the steps before. None left: the result
  // goes, the box stays
  function keepSteps(steps: TermStep[], results = true) {
    if (!steps.length) return clearSteps();
    setTermsSteps(steps);
    setInResults(results);
    void search(steps, 'again');
  }
  const toBox = (step: TermStep) => {
    setTermsText(step.text);
    setMatch(step.contains ? 'contains' : 'whole');
  };
  // Back: the last step goes to the box; with one step left, that one, as a new search
  function backTerms() {
    const [left, last] = [termsSteps.slice(0, -1), termsSteps[termsSteps.length - 1]];
    toBox(left.length === 1 ? left[0] : last);
    if (left.length) keepSteps(left, left.length > 1);
    else setInResults(false); // its result is the one on the screen
  }
  const removeStep = (i: number) => keepSteps(termsSteps.filter((_, n) => n !== i));
  const editStep = (i: number) => {
    toBox(termsSteps[i]);
    termsRef.current?.focus();
    removeStep(i);
  };
  // the rows found and the marked ones in the table of the grid on screen (another one chosen keeps it until its rows
  // arrive)
  const gridTable = app.termGrid?.table ?? termsTable;
  const termsHits = termsRes?.res.tables?.find((h) => h.table === gridTable)?.rows ?? 0;
  const termsMarked = termsMarks[gridTable]?.size ?? 0;
  const unmarkTerms = () => setTermsMarks((old) => ({ ...old, [gridTable]: new Map() }));
  // "Copy the rows found in this table": every row found, not only the ones on screen, or only the marked ones (it asks),
  // with the header (the columns of the table, standard 19d), so a paste in Excel gives exactly those rows
  async function copyHits() {
    const marks = markedRows(termsMarks, termsTable);
    const only = await askMarked('status.copy', 'terms.askCopy', marks.length);
    if (only === null) return;
    try {
      const found = termsRes && (await rowsFound(termsRes, termsTable, 0, only ? marks : []));
      if (!found) return;
      const cols = found.columns ?? [];
      const list = found.rows ?? [];
      await copyText([cols.map(tsvField).join('\t'), ...list.map((r) => rowToTsv(cols, r, false))].join('\r\n'), tn('copied.hits', list.length, list.length));
    } catch (err) {
      fail(err);
    }
  }
  const termsFound = !!termsRes?.res.tables.length; // Export..., Copy Data and Save need rows found
  const notFound = termsRes?.res.notFound ?? [];

  // the box of the terms (standard 21): Enter searches; Ctrl+Enter starts a new line where the cursor is (Shift+Enter
  // too, as in any box)
  const termsKeys = (e: React.KeyboardEvent<HTMLTextAreaElement>) => {
    if (e.key !== 'Enter' || e.shiftKey || e.altKey) return;
    e.preventDefault();
    if (!e.ctrlKey && !e.metaKey) {
      runTerms();
      return;
    }
    const box = e.currentTarget;
    const at = box.selectionStart;
    setTermsText(box.value.slice(0, at) + '\n' + box.value.slice(box.selectionEnd));
    requestAnimationFrame(() => box.setSelectionRange(at + 1, at + 1));
  };

  // Clear (standard 21): the terms, the steps, the result and its marks go; a search still running is left without an answer.
  // Another file, F5 and Close keep the terms (clearDatabase)
  function clearSteps() {
    termsReq.current++;
    setTermsRes(null);
    setTermsTable('');
    setTermsSteps([]);
    setTermsMarks({});
    setInResults(false);
  }
  const clearTerms = () => {
    setTermsText('');
    clearSteps();
  };
  return {
    ...{ termsInfo, inputLines, canSearchTerms, runTerms, termsHits, copyHits, termsFound, notFound, termsKeys },
    ...{ clearTerms, clearSteps, chooseTarget, backTerms, removeStep, editStep, termsMarked, unmarkTerms },
  };
}

// the Advanced Search tab
// the rows of the table chosen in the Terms list (its own columns, each row once), limited as in the Data tab (Rows);
// the grid on screen stays until they arrive and the wait shows only after 1 s, as the Data tab, Python and Zig
// key: the grid of this search and table. Another Rows keeps it (its hidden columns and widths stay, audit 15/12);
// another table asked for, even A again before B arrives, gets a new one, as Zig (review 15/12). shown: the table of
// the grid on screen with its key; a table that fails puts the list back on it (no reload) and a click on the failed
// one tries it again, as the Data tab and Zig (review 16/12; moved out of App.tsx)
export function useTermGrid(app: AppCtx) {
  const { fail, fitTick, limit, setTermGrid, setTermsTable, setTermsWaiting, termGridReq, termsRes, termsTable, view } = app;
  const { termsMarks, termsOnlyMarked, setTermsOnlyMarked } = app;
  // "Only marked": the query brings only them, so one past the Rows limit shows too; one unmarked stays until the next
  // load, and with none left in the table the box goes off
  const marks = markedRows(termsMarks, termsTable);
  const noMark = marks.length === 0;
  const only = termsOnlyMarked && !noMark;
  useEffect(() => {
    if (noMark) setTermsOnlyMarked(false);
  }, [noMark]);
  const termKey = useRef<{ res: unknown; table: string; key: object }>({ res: null, table: '', key: {} });
  const shown = useRef<{ res: unknown; table: string; key: object }>({ res: null, table: '', key: {} });
  const putBack = useRef(false);
  // Rows asked for with this search and table: Fit to window reloads only when the grid fits other rows (1.5.4); off
  // screen the area has no height, and the rows asked for before stay
  const asked = useRef({ res: null as unknown, table: '', limit: -1, rows: 0, only: false });
  // the 1 s wait of the load on screen: a check of Fit to window that keeps the same rows leaves that load and its wait
  // running (the cleanup of the effect cleared it, PR 35 B); a new load replaces it
  const wait = useRef(0);
  useEffect(() => () => clearTimeout(wait.current), []);
  useEffect(() => {
    const area = rowsArea('terms');
    const rows = limit === FIT_ROWS && !area?.clientHeight && asked.current.rows ? asked.current.rows : pageRows(limit, area);
    const a = asked.current;
    if (a.res === termsRes && a.table === termsTable && a.limit === limit && a.rows === rows && a.only === only) return; // the same grid fits
    asked.current = { res: termsRes, table: termsTable, limit, rows, only };
    const req = ++termGridReq.current;
    clearTimeout(wait.current);
    if (putBack.current) return void (putBack.current = false);
    setTermsWaiting((w) => (w && termsRes ? termsTable : '')); // a wait on screen takes the new name; no search, none
    if (!termsRes || !termsTable) return setTermGrid(null);
    if (termKey.current.res !== termsRes || termKey.current.table !== termsTable) termKey.current = { res: termsRes, table: termsTable, key: {} };
    const { key } = termKey.current;
    wait.current = window.setTimeout(() => req === termGridReq.current && setTermsWaiting(termsTable), 1000);
    Promise.resolve(rowsFound(termsRes, termsTable, rows, only ? marks : []))
      .then((r) => {
        if (req !== termGridReq.current || !r) return;
        shown.current = { res: termsRes, table: termsTable, key };
        setTermGrid({ ...r, table: termsTable, columns: r.columns ?? [], rows: r.rows ?? [], res: termsRes, key });
      })
      .catch((err) => {
        if (req !== termGridReq.current) return;
        fail(err);
        const back = shown.current.res === termsRes ? shown.current : { res: termsRes, table: '', key: {} };
        // the same table failed: back to the rows of the grid on screen, so Fit to window at this height asks again
        // (PR 35)
        if (back.table === termsTable) {
          asked.current = a;
          return;
        }
        termKey.current = back; // another Rows on the table put back keeps its grid
        putBack.current = back.table !== ''; // none on screen yet: the effect empties the grid, as before
        setTermsTable(back.table);
      })
      .finally(() => req === termGridReq.current && (clearTimeout(wait.current), setTermsWaiting('')));
  }, [termsRes, termsTable, limit, only, view === 'terms' && limit === FIT_ROWS ? fitTick : 0]);
}

export function TermsTab({ app }: { app: AppCtx }) {
  const { num, openMenu, setPrefsOpen, setTermsTable, setTermsText, t, termGrid, termsRef, termsRes } = app;
  const { termsTable, termsText, tn, view, viewName, copyText, exportTerms, formats, canSearchTerms } = app;
  const { clearTerms, copyHits, inputLines, notFound, runTerms, termsFound, termsHits, termsKeys, gridKeys } = app;
  const { toggleMenu, match, setMatch, setHowOpen, termsScope, busy, termsShare, setTermsShare } = app;
  const { termsSteps, inResults, chooseTarget, backTerms, removeStep, editStep, termsMarked, termsOnlyMarked, setTermsOnlyMarked, unmarkTerms } = app;
  // "table: showing n of N rows, m marked"; with Only marked, N is never less than the rows on screen (one just unmarked)
  const showing = (table: string, rows: number) => {
    const total = termsOnlyMarked && termsMarked ? Math.max(termsMarked, rows) : termsHits;
    return tn('info.showing', total, table, num(rows), num(total)) + (termsMarked ? tn('mark.count', termsMarked, termsMarked) : '');
  };
  // the steps before the one in the box, one line each on top of it: "1. a, b (+3 terms) · Exact", all the terms in the
  // tip (30 at most); a new search over one step has its text in the box, so no line
  const steps = inResults || termsSteps.length > 1 ? termsSteps : [];
  const modeOf = (contains: boolean) => t(contains ? 'terms.contains' : 'terms.whole');
  const named = (terms: string[], most: number, sep: string, last: string) =>
    terms.slice(0, most).join(sep) + (terms.length > most ? last + tn('terms.more', terms.length - most, terms.length - most) : '');
  // the summary: the terms of every step, each once, and the modes in order
  const searched = termsRes ? [...(termsRes.res.before ?? []), { terms: termsRes.res.terms, contains: termsRes.contains }] : [];
  const termCount = new Set(searched.flatMap((s) => s.terms.map(termKey))).size;
  const modes = match === 'whole' ? MATCHES : [...MATCHES].reverse(); // the rules of the empty box, the chosen mode first
  // "N input lines · Exact · Current table" (terms.mode) in whole items, the "·" kept at the end of each: a narrow window
  // breaks the line only between them, never with the "·" at the start of the line under (row 15 of the differences,
  // as Rust modeParts)
  const modeParts = t('terms.mode', tn('terms.lines', inputLines, num(inputLines)), t(`terms.${match}`), t(`scope.${termsScope}`))
    .split(MODE_SEP)
    .map((part, i, all) => (i < all.length - 1 ? `${part}${MODE_SEP.trimEnd()}` : part));
  const hitsRef = useRef<HTMLDivElement>(null);
  const missingRef = useRef<HTMLTextAreaElement>(null);
  // owner 17/12 ("more examples, if they fit"): the third example of a mode only when it fits whole in the box (at 720 px
  // it showed cut): .short hides it while the chosen frame passes the bottom of the box (as Rust fitRules); jsdom measures 0.
  // Measured again when the box can change height, as the Rows fit of DataTab.tsx: the window, the Log, the dividers, the
  // table list width (a narrow tab wraps the Exact | Contains line and the mode line, so the box gets shorter; PR 36)
  const rulesRef = useRef<HTMLDivElement>(null);
  const emptyBox = !termsText;
  const { logOpen, logHeight, navWidth } = app;
  useEffect(() => {
    const node = rulesRef.current;
    if (!node) return; // the tab mounts the box only when it is shown (view)
    const fit = () => {
      node.classList.remove('short');
      const frame = node.querySelector('.terms-rule'), box = getComputedStyle(node);
      const bottom = node.getBoundingClientRect().bottom - Number.parseFloat(box.paddingBottom) - Number.parseFloat(box.borderBottomWidth);
      const cut = () => !!frame && frame.getBoundingClientRect().bottom > bottom + 0.5;
      node.classList.toggle('short', cut());
      node.style.visibility = steps.length && cut() ? 'hidden' : ''; // under the steps: whole or not at all
    };
    fit();
    window.addEventListener('resize', fit);
    return () => window.removeEventListener('resize', fit);
  }, [emptyBox, match, view, logOpen, logHeight, termsShare, navWidth, steps.length, t]);
  // a divider between two of the 3 boxes (owner 13/12): the drag moves height from one to the other, 80 px each at
  // least; the weight of a box is its height, so the window then grows and shrinks the 3 together
  const drag = (e: React.PointerEvent<HTMLHRElement>, a: number) => {
    const line = e.currentTarget;
    let y = e.clientY;
    line.setPointerCapture(e.pointerId);
    line.onpointermove = (m) => {
      const h = [termsRef.current?.parentElement, hitsRef.current, missingRef.current].map((el) => el?.getBoundingClientRect().height ?? 0);
      const dy = Math.max(80 - h[a], Math.min(m.clientY - y, h[a + 1] - 80));
      [h[a], h[a + 1], y] = [h[a] + dy, h[a + 1] - dy, y + dy];
      setTermsShare(h.map((v) => v - BOX_BASE)); // the weight is the height above the base
    };
    line.onlostpointercapture = () => (line.onpointermove = null);
  };
  return (
    <>
      {/* Advanced Search (standard 22, mockup v8), top to bottom: the Exact | Contains line and the terms (Enter searches,
          Ctrl+Enter a new line), then "N input lines" | Clear Search; a faint line; the result (summary, tables and grid,
          "showing"), then Preferences... | Export... Copy Data Save; a faint line; the terms not found with Copy
          under them at the right. Every button the same size; Search, Save and that Copy highlighted. The tab
          scrolls when it does not fit; nothing scrolls by itself */}
      {view === 'terms' && (
        <div className="terms">
          {/* owner 16/12 (request 102): Exact | Contains (the scope pair of the Data tab; the mode of this search, the state
              Preferences... shows), and at the right the help and the ? of "How the search compares", the classic help
              circle (the SVG of Rust); owner 29/12: no "Search terms" label before the pair */}
          <div className="terms-head">
            <div className="tabs" role="radiogroup" aria-label={t('menu.termMatch')} title={t('terms.matchTip')}>
              {MATCHES.map((m) => (
                <button key={m} role="radio" aria-checked={match === m} onClick={() => setMatch(m)}>
                  {t(`terms.${m}`)}
                </button>
              ))}
            </div>
            <span className="terms-help">
              {t('terms.help')}
              <button className="terms-how" aria-label={t('terms.how')} title={t('terms.how')} onClick={() => setHowOpen(true)}>
                <svg viewBox="0 0 16 16" aria-hidden="true">
                  <circle cx="8" cy="8" r="7" />
                  <path d="M6 6.2a2 2 0 1 1 2.8 1.8c-.5.3-.8.7-.8 1.3v.6M8 11.8v.01" />
                </svg>
              </button>
            </span>
          </div>
          {/* the empty box shows the rule and the 3 examples of each mode (2 until 17/12), side by side (owner 16/12 14h10), the
              chosen one at the left, as a placeholder: in the hint tone, gone with text, no click (the box takes it); ~14h58:
              the spacing of the theme, and only the chosen one when both do not fit whole (TermsTab.css) */}
          <div className="terms-box" style={{ flexGrow: termsShare[0] }}>
            {/* 1.5.11 (as Python): a click on the line edits the step, on its × takes it out */}
            {steps.length > 0 && (
              <ul className="terms-steps">
                {steps.map((s, i) => (
                  <li key={i}>
                    <button className="terms-step" disabled={busy} title={`${t('terms.stepTip', i + 1, modeOf(s.contains))}\n${named(s.terms, STEP_TIP, '\n', '\n')}`} onClick={() => editStep(i)}>
                      {`${i + 1}. ${named(s.terms, STEP_NAMED, ', ', ' ')}${MODE_SEP}${modeOf(s.contains)}`}
                    </button>
                    <button className="terms-step-x" disabled={busy} aria-label={t('terms.stepRemove', i + 1)} title={t('terms.stepRemove', i + 1)} onClick={() => removeStep(i)}>
                      <svg viewBox="0 0 16 16" aria-hidden="true">
                        <path d="m4.5 4.5 7 7m0-7-7 7" />
                      </svg>
                    </button>
                  </li>
                ))}
              </ul>
            )}
            <textarea
              id="terms-text"
              ref={termsRef}
              className="terms-text"
              rows={8}
              aria-label={t('tab.terms')}
              aria-describedby={termsText ? undefined : 'terms-rules'}
              spellCheck={false}
              value={termsText}
              onChange={(e) => setTermsText(e.target.value)}
              onKeyDown={termsKeys}
            />
            {!termsText && (
              <div id="terms-rules" ref={rulesRef} className="terms-rules" aria-hidden="true" style={{ '--hint-lines': 1 + Math.max(...modes.map((m) => TERM_EXAMPLES[m].length)) } as React.CSSProperties}>
                {modes.map((m) => (
                  <div key={m} className="terms-mode">
                    <div className="terms-rule">
                      <p>{t(m === 'whole' ? 'terms.ruleWhole' : 'terms.ruleContains')}</p>
                      {TERM_EXAMPLES[m].map(([term, finds, miss, text]) => (
                        <Fragment key={term}>
                          <span>{term}</span>
                          <span>{`${t('terms.finds')} ${finds}`}</span>
                          <span>{`${t('terms.misses')} ${missText(miss, text, t)}`}</span>
                        </Fragment>
                      ))}
                    </div>
                  </div>
                ))}
              </div>
            )}
          </div>
          <div className="terms-bar">
            <span className="info">
              {modeParts.map((part, i) => (
                <Fragment key={i}>
                  {i > 0 && ' '}
                  <span>{part}</span>
                </Fragment>
              ))}
            </span>
            {/* 1.5.11 (as Python): where the next search looks; In results waits for a first search */}
            <div className="tabs" role="radiogroup" aria-label={t('terms.targetName')}>
              {[false, true].map((results) => (
                <button key={String(results)} role="radio" aria-checked={inResults === results} disabled={results && !termsSteps.length} onClick={() => chooseTarget(results)}>
                  {t(results ? 'terms.inResults' : 'terms.newSearch')}
                </button>
              ))}
            </div>
            <button disabled={!termsText && !termsRes && !termsSteps.length} onClick={clearTerms}>
              <Sized text={t('terms.clear')} all={SAME_BUTTONS} />
            </button>
            <button disabled={busy || termsSteps.length < (inResults ? 1 : 2)} onClick={backTerms}>
              <Sized text={t('btn.back')} all={SAME_BUTTONS} />
            </button>
            <button className="primary" disabled={!canSearchTerms} onClick={runTerms}>
              <Sized text={t('terms.search')} all={SAME_BUTTONS} />
            </button>
          </div>
          <hr className="faint divider" onPointerDown={(e) => drag(e, 0)} />
          <section className="terms-result" aria-label={t('terms.result')}>
            {/* the summary and the showing lines keep their place before a search too (empty), as Python and Zig: the
                found box does not move when the result comes; it ends with the mode of the search that gave it, not the
                one chosen now (owner 16/12, request 98b) */}
                <p className="terms-summary">
                  {termsRes ? t(
                    'terms.summary',
                    tn('terms.found', termCount, num(termCount - termsRes.res.notFound.length), num(termCount)),
                    tn('terms.rows', sumRows(termsRes.res.tables), num(sumRows(termsRes.res.tables))),
                    tn('terms.tables', termsRes.res.tables.length, num(termsRes.res.tables.length)),
                  ) + (termsRes.only ? ` ${t('terms.onlyIn', termsRes.only)}` : '') + ` (${searched.map((s) => modeOf(s.contains)).join(' → ')})` :t('terms.foundTitle', num(0))}
                </p>
            {/* the found box is always drawn: one of the 3 boxes of equal weight (owner 13/12); owner 17/12: "Found (0)"
                before a search, as "Not found (0)", then the summary on the same line; the list and the grid in one frame */}
            <div className="terms-hits" ref={hitsRef} style={{ flexGrow: termsShare[1] }}>
              {termsRes && (
              <>
                  <ul className="hits">
                    {termsRes.res.tables.map((h) => (
                      <li key={h.table}>
                        <button className="table-item" aria-current={h.table === termsTable ? 'true' : undefined} onClick={() => setTermsTable(h.table)}>
                          {t('hits.item', h.table, num(h.rows))}
                        </button>
                      </li>
                    ))}
                  </ul>
                  <div className="table-container" data-rows-area="terms" tabIndex={0} role="region" aria-label={t('grid.region', termsTable, viewName(view))} onKeyDown={gridKeys}>
                    {termGrid && <Grid app={app} />}
                  </div>
              </>
              )}
              {!termsRes && ( // before a search: the list and the grid drawn empty, as the search and not-found boxes (and Python)
              <>
                  <ul className="hits empty" aria-hidden="true" />
                  <div className="table-container empty" aria-hidden="true" />
              </>
              )}
            </div>
                <footer className="info">
                  {(termsRes && (app.termsWaiting ? t('status.loadingTable', app.termsWaiting) : termGrid && showing(termGrid.table, termGrid.rows.length))) || '\u00a0'}
                  {termsRes && termGrid && termsMarked > 0 && (
                    <span className="marks">
                      <OnlyMarked on={termsOnlyMarked} set={setTermsOnlyMarked} t={t} />
                      <button onClick={unmarkTerms}>{t('terms.unmark')}</button>
                    </span>
                  )}
                </footer>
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
            <button className="primary" disabled={!termsFound || busy} onClick={() => exportTerms('xlsx')}>
              <Sized text={t('terms.save')} all={SAME_BUTTONS} />
            </button>
          </div>
          <hr className="faint divider" onPointerDown={(e) => drag(e, 1)} />
          <div className="terms-missing">
            <h3>{t('terms.notFound', num(notFound.length))}</h3>
            <textarea readOnly rows={5} ref={missingRef} className={notFound.length ? undefined : 'empty'} tabIndex={notFound.length ? undefined : -1} style={{ flexGrow: termsShare[2] }} aria-label={t('terms.notFound', num(notFound.length))} value={notFound.join('\n')} />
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
    </>
  );
}
