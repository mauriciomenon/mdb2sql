// Advanced Search: the pasted terms searched in every column of the tables, the result and its copies
import { useMemo } from 'react';
import './TermsTab.css';
import type { WithExporting } from './App';
import { parseTerms, rowToTsv, termLines, tsvField } from './logic';

export function useTerms(app: WithExporting) {
  const { busy, ignore, match, selectedTable, setJob, setProgress, setTermsRes, setTermsTable, setTermsText } = app;
  const { t, tables, termsReq, termsRes, termsScope, termsTable, termsText, tn, copyText, fail, setError } = app;
  // Terms tab (standard item 32): Go searches every column of the tables in the engine, as a job with progress and
  // Cancel; the answer of an older search never shows
  const termsInfo = useMemo(() => parseTerms(termsText, ignore), [termsText, ignore]);
  const inputLines = useMemo(() => termLines(termsText).length, [termsText]); // the lines of the box (BRIEF 22)
  // "This table" with no table open: nothing to search (review 29/11: it searched every table)
  const canSearchTerms = termsInfo.terms.length > 0 && (termsScope === 'all' || !!selectedTable);
  async function runTerms() {
    const b = window.go?.main?.App;
    if (!b?.SearchTerms || !canSearchTerms || tables.length === 0 || busy) return;
    const contains = match === 'contains';
    const req = ++termsReq.current;
    setTermsRes(null);
    setError('');
    setJob({ kind: 'terms', text: t('job.searching') });
    setProgress(null);
    try {
      const only = termsScope === 'table' ? selectedTable : '';
      const res = await b.SearchTerms(termLines(termsText), contains, only, ignore.blank, ignore.dash);
      if (req !== termsReq.current) return;
      setTermsRes({ res, contains, only });
      setTermsTable(res.tables?.[0]?.table ?? '');
    } catch (err) {
      if (req === termsReq.current) fail(err);
    } finally {
      setJob(null);
    }
  }
  const termsHits = termsRes?.res.tables?.find((h) => h.table === termsTable)?.rows ?? 0;
  // "Copy the rows found in this table": every row found, not only the ones on screen, with the header (the columns of
  // the table, standard 19d), so a paste in Excel gives exactly those rows
  async function copyHits() {
    try {
      const found = termsRes && (await window.go?.main?.App?.TermRows?.(termsTable, termsRes.res.terms, termsRes.contains, 0));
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

  // Clear (standard 21): the terms and the result go; a search still running is left without an answer
  const clearTerms = () => {
    termsReq.current++;
    setTermsText('');
    setTermsRes(null);
    setTermsTable('');
  };
  return {
    ...{ termsInfo, inputLines, canSearchTerms, runTerms, termsHits, copyHits, termsFound, notFound, termsKeys },
    ...{ clearTerms },
  };
}
