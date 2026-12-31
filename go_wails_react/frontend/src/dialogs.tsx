// Dialogs: questions, whole table or rows found, Columns, and the dialogs of the screen
import { useEffect, useMemo, useState } from 'react';
import './dialogs.css';
import appIcon from '../../build/appicon.png'; // the icon of the exe, as Python's About
import { LANGS, translate, translateN, type T, type TN } from './i18n';
import type { AppCtx, WithTerms } from './App';
import type { Job, Question } from './types';
import { aboutLines, filterNames, getWailsBridge, MATCHES, missText, REPOS, TERM_EXAMPLES, widestText } from './logic';
import { PrefsDialog } from './Preferences';
import { DialogX, Sized } from './Sized';

export function useDialogs(app: WithTerms) {
  const { about, colsOpen, displayWarn, exportAsk, howOpen, job, prefsOpen, question, setAbout, t, fail } = app;
  async function openAbout() {
    try {
      const bridge = getWailsBridge(t);
      if (!bridge.GetAppInfo) throw new Error(t('err.bridge'));
      setAbout(await bridge.GetAppInfo());
    } catch (err) {
      fail(err);
    }
  }
  // a modal window holds the focus: the rest of the screen is inert, so Tab never leaves it (review 30/11)
  const dialogOpen = !!(about || colsOpen || question || exportAsk || displayWarn || prefsOpen || howOpen); // shortcuts stop
  const anyModal = dialogOpen || (!!job && job.kind !== 'load'); // a file opening leaves the screen free (decision 5)
  return { openAbout, dialogOpen, anyModal };
}

// the dialogs of the screen: progress, questions, display warning, About, Columns, Preferences
export function AppDialogs({ app }: { app: AppCtx }) {
  const { about, colsOpen, defaultScope, displayWarn, exportAsk, viewHidden, job, lang, prefsOpen, progress, termGrid } = app;
  const { question, savedPrefs, selectedTable, setAbout, setColsOpen, setDisplayWarn, setViewHidden, setPrefsOpen } = app;
  const { showNull, t, theme, tn, view, copyText, fail, applyTermPrefs, chooseDefaultScope, chooseLang } = app;
  const { chooseShowNull, chooseTheme, termPrefs, gridColumns, cancelJob, openDir, chooseDefaultDir, chooseFolder } = app;
  const { defaultRows, chooseDefaultRows, changeLimit, howOpen, setHowOpen, tables } = app;
  const displaySizes = LANGS.flatMap((l) => [translate(l, 'display.copy'), translate(l, 'display.ok')]); // Copy = OK
  // the progress window as Python's (dialog standard 1.4.1, GO-A4, GO-A5, decision 10): its title, then what it does,
  // with the file Go writes (job-file) and the item of the last progress event. A file opening has no window: its
  // text, progress and Cancel are in the status bar (decision 5)
  const jobTitle = (j: Job) => t(j.kind === 'terms' ? 'terms.run' : j.save ? 'menu.save' : 'exportAsk.title');
  // owner 17/12: the box keeps one size for the whole job: the widest text it can show (the longest table name of the
  // file, the total in place of the count) sits invisible in the same cell (.progress-text)
  // the widest name in pixels (widestText), measured once per file
  const longest = useMemo(() => widestText(tables), [tables]);
  // the total of the file, never the one of the job: the box does not change when the first progress event arrives (PR 36)
  const widest = (j: Job) => jobText(j, { done: tables.length, total: tables.length, label: longest });
  function jobText(j: Job, p = progress) {
    if (j.kind === 'terms') return p?.label ? t('terms.progress', p.done, p.total, p.label) : j.text;
    if (!j.file) return j.text;
    if (j.save) return t('job.savingTo', j.file);
    return p?.label ? t('job.exportingItem', j.file, p.label) : t('job.exportingTo', j.file);
  }
  return (
    <>
      {job && job.kind !== 'load' && !question?.save && (
        <div className="backdrop">
          <div className="about progress" role="dialog" aria-modal="true" aria-labelledby="progress-title">
            <div className="dialog-head">
              <h2 id="progress-title">{jobTitle(job)}</h2>
              <DialogX t={t} onClick={cancelJob} />
            </div>
            <div className="progress-text">
              <p>{jobText(job)}</p>
              <p className="ghost" aria-hidden="true">
                {widest(job)}
              </p>
            </div>
            <progress max={progress?.total || undefined} value={progress?.total ? progress.done : undefined} />
            <button autoFocus data-default onClick={cancelJob}>
              <Sized text={t('job.cancel')} all={LANGS.map((l) => translate(l, 'job.cancel'))} />
            </button>
          </div>
        </div>
      )}

      {question && <QuestionDialog {...question} t={t} />}

      {exportAsk && <ExportAskDialog found={exportAsk.found} t={t} tn={tn} onAnswer={exportAsk.resolve} />}

      {displayWarn && (
        <div className="backdrop">
          <div className="about conversion" role="alertdialog" aria-modal="true" aria-labelledby="display-title">
            <div className="dialog-head">
              <h2 id="display-title">{t('display.title')}</h2>
              <DialogX t={t} onClick={() => setDisplayWarn(null)} />
            </div>
            <p>
              {displayWarn.text}
              <br />
              {displayWarn.missing}
            </p>
            {displayWarn.command && (
              <p className="display-cmd">
                <span>{displayWarn.distro}: </span>
                <code>{displayWarn.command}</code>
                <button onClick={() => copyText(displayWarn.command, t('copied.value'))}>
                  <Sized text={t('display.copy')} all={displaySizes} />
                </button>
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
              <button className="end" autoFocus data-default onClick={() => setDisplayWarn(null)}>
                <Sized text={t('display.ok')} all={displaySizes} />
              </button>
            </div>
          </div>
        </div>
      )}

      {about && (
        <div className="backdrop">
          <div className="about info" role="dialog" aria-modal="true" aria-labelledby="about-title">
            <div className="dialog-head">
              <h2 id="about-title">{t('about.title')}</h2>
              <DialogX t={t} onClick={() => setAbout(null)} />
            </div>
            {/* as Python: the app icon at the left of the text, aligned to the top */}
            <div className="about-top">
              <img src={appIcon} alt="" width={72} height={72} />
              <div>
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
              </div>
            </div>
            <button autoFocus data-default onClick={() => setAbout(null)}>
              <Sized text={t('about.close')} all={LANGS.map((l) => translate(l, 'about.close'))} />
            </button>
          </div>
        </div>
      )}

      {colsOpen && (
        // the grid on screen (owner 14/12: the header menu in every grid opens it): "Columns of" its table or "SQL result"
        <ColumnsDialog table={view === 'sql' ? t('sql.result') : view === 'terms' ? (termGrid?.table ?? '') : selectedTable} columns={gridColumns} hidden={viewHidden} setHidden={setViewHidden} onClose={() => setColsOpen(false)} t={t} />
      )}

      {prefsOpen && (
        <PrefsDialog
          terms={prefsOpen === 'settings' ? savedPrefs : termPrefs()}
          general={prefsOpen === 'settings' ? { theme, lang, scope: defaultScope, rows: defaultRows, showNull, defaultDir: openDir } : null}
          termsFirst={view === 'terms'}
          t={t}
          chooseFolder={chooseFolder}
          onClose={() => setPrefsOpen(null)}
          onOk={(p, g) => {
            setPrefsOpen(null);
            applyTermPrefs(p, !!g);
            if (!g) return; // Preferences... of the tab: this run only
            window.go?.main?.App?.SetTermPrefs?.(p)?.catch(fail);
            if (g.theme !== theme) chooseTheme(g.theme);
            if (g.scope !== defaultScope) chooseDefaultScope(g.scope);
            if (g.rows !== defaultRows) {
              chooseDefaultRows(g.rows); // saved, and the Rows of now change with it
              changeLimit(g.rows);
            }
            if (g.showNull !== showNull) chooseShowNull(g.showNull);
            if (g.defaultDir.trim() !== openDir) chooseDefaultDir(g.defaultDir);
            if (g.lang !== lang) chooseLang(g.lang);
          }}
        />
      )}

      {howOpen && <HowDialog t={t} onClose={() => setHowOpen(false)} />}
    </>
  );
}

// "How the search compares" (owner 16/12, request 102), the ? of the Advanced Search label line: the tip of the modes,
// the 6 examples of the empty box in a table and the rules; Close (the focus: Enter), the x and Esc close it
function HowDialog({ t, onClose }: { t: T; onClose: () => void }) {
  useEffect(() => {
    const onKey = (e: KeyboardEvent) => e.key === 'Escape' && onClose();
    window.addEventListener('keydown', onKey);
    return () => window.removeEventListener('keydown', onKey);
  }, []);
  return (
    <div className="backdrop">
      <div className="about how" role="dialog" aria-modal="true" aria-labelledby="how-title">
        <div className="dialog-head">
          <h2 id="how-title">{t('terms.how')}</h2>
          <DialogX t={t} onClick={onClose} />
        </div>
        <p>{t('terms.matchTip')}</p>
        <div className="how-table">
          <table>
            <thead>
              <tr>
                <th>{t('terms.colMode')}</th>
                <th>{t('terms.colTerm')}</th>
                <th>{t('terms.colFinds')}</th>
                <th>{t('terms.colMisses')}</th>
              </tr>
            </thead>
            <tbody>
              {MATCHES.flatMap((m) =>
                TERM_EXAMPLES[m].map(([term, finds, miss, text]) => (
                  <tr key={m + term}>
                    <td>{t(`terms.${m}`)}</td>
                    <td>{term}</td>
                    <td>{finds}</td>
                    <td>{missText(miss, text, t)}</td>
                  </tr>
                )),
              )}
            </tbody>
          </table>
        </div>
        <ul>
          <li>{t('terms.howLines')}</li>
          <li>{t('terms.howIgnored')}</li>
          <li>{t('terms.howNumbers')}</li>
          <li>{t('terms.howWhere')}</li>
        </ul>
        <button autoFocus data-default onClick={onClose}>
          <Sized text={t('about.close')} all={LANGS.map((l) => translate(l, 'about.close'))} />
        </button>
      </div>
    </div>
  );
}

// A question (on exit, standard item 27; replace a file; cancel an opening): title, text and the buttons in screen
// order, the first one focused (Enter); Esc and the x answer null, as Back. The two on exit 580 px wide; owner 16/12 16h30:
// in the title strip as every dialog ("e evidente que tem que ser com a barra"; it had none since 46d9941)
function QuestionDialog({ title, text, exit, save, buttons, resolve, t }: Question & { resolve: (answer: string | null) => void; t: T }) {
  const all = LANGS.flatMap((l) => buttons.map((b) => translate(l, b.key)));
  const first = Math.max(0, buttons.findIndex((b) => b.focus)); // the default button (Enter)
  const shape = save ? ' ask' : '';
  useEffect(() => {
    const onKey = (e: KeyboardEvent) => e.key === 'Escape' && resolve(null);
    window.addEventListener('keydown', onKey);
    return () => window.removeEventListener('keydown', onKey);
  }, [resolve]); // Esc answers the question on screen, also when another took its place (01/12)
  return (
    <div className="backdrop">
      <div className={`about conversion${exit ? ' exit' : shape}`} role="dialog" aria-modal="true" aria-labelledby="question-title">
        <div className="dialog-head">
          <h2 id="question-title">{title}</h2>
          <DialogX t={t} onClick={() => resolve(null)} />
        </div>
        <p>{text}</p>
        <div className="col-actions">
          {buttons.map((b, i) => (
            <button key={b.value} className={b.cls} autoFocus={i === first} data-default={i === first || undefined} onClick={() => resolve(b.value)}>
              <Sized text={t(b.key)} all={all} />
            </button>
          ))}
        </div>
      </div>
    </div>
  );
}

// Table export with the search active: the whole table, only the rows found, or Cancel (Esc)
type ExportAskProps = { found: number; t: T; tn: TN; onAnswer: (onlyFound: boolean | null) => void };
function ExportAskDialog({ found, t, tn, onAnswer }: ExportAskProps) {
  const all = LANGS.flatMap((l) => [translate(l, 'exportAsk.all'), translateN(l, 'exportAsk.found', found, found), translate(l, 'job.cancel')]);
  useEffect(() => {
    const onKey = (e: KeyboardEvent) => e.key === 'Escape' && onAnswer(null);
    window.addEventListener('keydown', onKey);
    return () => window.removeEventListener('keydown', onKey);
  }, []);
  // as Python (dialog standard 1.4.1, GO-A1..A3): titled Export, its question, the x (= Cancel), the 3 buttons on the right
  return (
    <div className="backdrop">
      <div className="about conversion ask" role="dialog" aria-modal="true" aria-labelledby="export-ask-title">
        <div className="dialog-head">
          <h2 id="export-ask-title">{t('exportAsk.title')}</h2>
          <DialogX t={t} onClick={() => onAnswer(null)} />
        </div>
        <p>{tn('exportAsk.text', found, found)}</p>
        <div className="col-actions">
          <button className="end" autoFocus data-default onClick={() => onAnswer(false)}>
            <Sized text={t('exportAsk.all')} all={all} />
          </button>
          <button onClick={() => onAnswer(true)}>
            <Sized text={tn('exportAsk.found', found, found)} all={all} />
          </button>
          <button onClick={() => onAnswer(null)}>
            <Sized text={t('job.cancel')} all={all} />
          </button>
        </div>
      </div>
    </div>
  );
}

// Minimum width of one checkbox cell of "Columns": longest name (~8 px per character at the 14 px base font)
// plus box and gaps, at least COLUMN_CELL_MIN; the CSS grid fits as many as the dialog allows, 1 to 6 (about 4 at
// 1280x800). Owner 17/12: the floor is a middle ground (no cut names, no wide blanks), the same in the four
export const COLUMN_CELL_MIN = 160;
export const columnCellWidth = (columns: string[]) => Math.max(COLUMN_CELL_MIN, Math.max(0, ...columns.map((c) => c.length)) * 8 + 44);

type ColumnsDialogProps = {
  table: string;
  columns: string[];
  hidden: Set<string>;
  setHidden: (update: (old: Set<string>) => Set<string>) => void;
  onClose: () => void;
  t: T;
};

// "Columns": search on top, responsive checkbox grid (vertical scroll only), buttons in one row
function ColumnsDialog({ table, columns, hidden, setHidden, onClose, t }: ColumnsDialogProps) {
  const sizes = LANGS.flatMap((l) => ['cols.showAll', 'cols.hideAll', 'cols.close'].map((k) => translate(l, k)));
  const [query, setQuery] = useState('');
  const listed = useMemo(() => {
    return filterNames(columns, query);
  }, [columns, query]);
  const visible = columns.filter((c) => !hidden.has(c)).length;
  // Show/Hide all act on the listed columns only (all of them when the search is empty); one column always stays
  // visible: hiding every one keeps the first listed
  const showListed = (show: boolean) =>
    setHidden((old) => {
      if (show) return new Set([...old].filter((c) => !listed.includes(c)));
      const next = new Set([...old, ...listed]);
      if (columns.every((c) => next.has(c))) next.delete(listed[0]);
      return next;
    });
  // unchecking the last visible column checks it again, as Python (dialog standard 1.4.1, GO-A10: it was disabled)
  const toggle = (col: string, show: boolean) =>
    setHidden((old) => {
      const next = new Set(old);
      if (show) next.delete(col);
      else next.add(col);
      return columns.every((c) => next.has(c)) ? old : next;
    });
  // Enter = Close (the default button) from the search or a box; a button does its own action (GO-D3, as Preferences)
  const onEnter = (e: React.KeyboardEvent) => e.key === 'Enter' && !(e.target as HTMLElement).closest('button') && onClose();
  // closes by its buttons, the x, Enter and Esc; a click outside does nothing, as Python (GO-A9)
  return (
    <div className="backdrop">
      <div className="about columns" role="dialog" aria-modal="true" aria-labelledby="cols-title" onKeyDown={onEnter}>
        <div className="dialog-head">
          <h2 id="cols-title">{t('cols.title', table)}</h2>
          <DialogX t={t} onClick={onClose} />
        </div>
        <div className="col-top">
          <input
            type="search"
            placeholder={t('cols.filter')}
            aria-label={t('cols.filter')}
            value={query}
            onChange={(e) => setQuery(e.target.value)}
          />
          <span className="col-count">{t('cols.count', visible, columns.length)}</span>
        </div>
        <div className="col-list" style={{ '--col-w': `${columnCellWidth(columns)}px` } as React.CSSProperties}>
          {listed.map((col) => (
            <label key={col} title={col}>
              <input type="checkbox" checked={!hidden.has(col)} onChange={(e) => toggle(col, e.target.checked)} />
              <span>{col}</span>
            </label>
          ))}
          {listed.length === 0 && <p className="empty">{t('cols.none')}</p>}
        </div>
        <div className="col-actions">
          <button onClick={() => showListed(true)}>
            <Sized text={t('cols.showAll')} all={sizes} />
          </button>
          <button onClick={() => showListed(false)}>
            <Sized text={t('cols.hideAll')} all={sizes} />
          </button>
          {/* the focus starts on Close, the default, as Python, Rust and Zig (final review 16/12) */}
          <button className="end" autoFocus data-default onClick={onClose}>
            <Sized text={t('cols.close')} all={sizes} />
          </button>
        </div>
      </div>
    </div>
  );
}
