// Dialogs: questions, whole table or rows found, Columns..., and the dialogs of the screen
import { useEffect, useMemo, useState } from 'react';
import './dialogs.css';
import { LANGS, translate, translateN, type T, type TN } from './i18n';
import type { WithTerms } from './App';
import type { Question } from './types';
import { getWailsBridge, hasAllWords, normalizeText, searchWords } from './logic';
import { Sized } from './Sized';

export function useDialogs(app: WithTerms) {
  const { about, colsOpen, displayWarn, exportAsk, job, prefsOpen, question, setAbout, t, fail } = app;
  async function openAbout() {
    try {
      const bridge = getWailsBridge();
      if (!bridge.GetAppInfo) throw new Error(t('err.bridge'));
      setAbout(await bridge.GetAppInfo());
    } catch (err) {
      fail(err);
    }
  }
  // a modal window holds the focus: the rest of the screen is inert, so Tab never leaves it (review 30/11)
  const dialogOpen = !!(about || colsOpen || question || exportAsk || displayWarn || prefsOpen); // shortcuts stop
  const anyModal = dialogOpen || !!job;
  return { openAbout, dialogOpen, anyModal };
}

// A question on exit (standard item 27): title, text and the buttons in screen order, the first one focused (Enter);
// Esc and the x answer null, as Back
export function QuestionDialog({ title, text, buttons, resolve, t }: Question & { resolve: (answer: string | null) => void; t: T }) {
  const all = LANGS.flatMap((l) => buttons.map((b) => translate(l, b.key)));
  useEffect(() => {
    const onKey = (e: KeyboardEvent) => e.key === 'Escape' && resolve(null);
    window.addEventListener('keydown', onKey);
    return () => window.removeEventListener('keydown', onKey);
  }, []);
  return (
    <div className="backdrop">
      <div className="about conversion" role="dialog" aria-modal="true" aria-labelledby="question-title">
        <div className="dialog-head">
          <h2 id="question-title">{title}</h2>
          <button className="dialog-x" aria-label={t('about.close')} title={t('about.close')} onClick={() => resolve(null)}>
            ×
          </button>
        </div>
        <p>{text}</p>
        <div className="col-actions">
          {buttons.map((b, i) => (
            <button key={b.value} className={b.cls} autoFocus={i === 0} onClick={() => resolve(b.value)}>
              <Sized text={t(b.key)} all={all} />
            </button>
          ))}
        </div>
      </div>
    </div>
  );
}

// Table export with the search active: the whole table, only the rows found, or Cancel (Esc)
type ExportAskProps = { table: string; found: number; t: T; tn: TN; onAnswer: (onlyFound: boolean | null) => void };
export function ExportAskDialog({ table, found, t, tn, onAnswer }: ExportAskProps) {
  const all = LANGS.flatMap((l) => [translate(l, 'exportAsk.all'), translateN(l, 'exportAsk.found', found, found), translate(l, 'job.cancel')]);
  useEffect(() => {
    const onKey = (e: KeyboardEvent) => e.key === 'Escape' && onAnswer(null);
    window.addEventListener('keydown', onKey);
    return () => window.removeEventListener('keydown', onKey);
  }, []);
  return (
    <div className="backdrop">
      <div className="about conversion" role="dialog" aria-modal="true" aria-labelledby="export-ask-title">
        <h2 id="export-ask-title">{t('exportAsk.title', table)}</h2>
        <div className="col-actions">
          <button autoFocus onClick={() => onAnswer(false)}>
            <Sized text={t('exportAsk.all')} all={all} />
          </button>
          <button onClick={() => onAnswer(true)}>
            <Sized text={tn('exportAsk.found', found, found)} all={all} />
          </button>
          <button className="end" onClick={() => onAnswer(null)}>
            <Sized text={t('job.cancel')} all={all} />
          </button>
        </div>
      </div>
    </div>
  );
}

// Minimum width of one checkbox cell of "Columns...": longest name (~8 px per character at the 14 px base font)
// plus box and gaps, at least 150 px; the CSS grid fits as many as the dialog allows, 1 to 6 (about 4 at 1280x800)
export const columnCellWidth = (columns: string[]) => Math.max(150, Math.max(0, ...columns.map((c) => c.length)) * 8 + 44);

type ColumnsDialogProps = {
  table: string;
  columns: string[];
  hidden: Set<string>;
  setHidden: (update: (old: Set<string>) => Set<string>) => void;
  onClose: () => void;
  t: T;
};

// "Columns...": search on top, responsive checkbox grid (vertical scroll only), buttons in one row
export function ColumnsDialog({ table, columns, hidden, setHidden, onClose, t }: ColumnsDialogProps) {
  const sizes = LANGS.flatMap((l) => ['cols.showAll', 'cols.hideAll', 'cols.close'].map((k) => translate(l, k)));
  const [query, setQuery] = useState('');
  const listed = useMemo(() => {
    const words = searchWords(query);
    return words.length ? columns.filter((c) => hasAllWords(normalizeText(c), words)) : columns;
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
  const toggle = (col: string, show: boolean) =>
    setHidden((old) => {
      const next = new Set(old);
      if (show) next.delete(col);
      else next.add(col);
      return next;
    });
  return (
    <div className="backdrop" onClick={(e) => e.target === e.currentTarget && onClose()}>
      <div className="about columns" role="dialog" aria-modal="true" aria-labelledby="cols-title">
        <h2 id="cols-title">{t('cols.title', table)}</h2>
        <div className="col-top">
          <input
            type="search"
            placeholder={t('cols.filter')}
            aria-label={t('cols.filter')}
            value={query}
            onChange={(e) => setQuery(e.target.value)}
            onKeyDown={(e) => e.key === 'Enter' && onClose()} // Enter = the default button (Close)
            autoFocus
          />
          <span className="col-count">{t('cols.count', visible, columns.length)}</span>
        </div>
        <div className="col-list" style={{ '--col-w': `${columnCellWidth(columns)}px` } as React.CSSProperties}>
          {listed.map((col) => (
            <label key={col} title={col}>
              <input
                type="checkbox"
                checked={!hidden.has(col)}
                disabled={visible === 1 && !hidden.has(col)}
                onChange={(e) => toggle(col, e.target.checked)}
              />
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
          <button className="primary end" onClick={onClose}>
            <Sized text={t('cols.close')} all={sizes} />
          </button>
        </div>
      </div>
    </div>
  );
}
