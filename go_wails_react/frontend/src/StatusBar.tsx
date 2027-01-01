// Status bar and Log panel: every status and error goes to the log; the bar shows the last one
import { useEffect, useLayoutEffect, useRef, useState } from 'react';
import './StatusBar.css';
import type { AppCtx, State } from './App';
import type { LogLevel } from './types';
import { clampLogHeight, clipText, dragFrom, firstLine, logLine, statusLine, statusSummary } from './logic';

export function useStatus(app: State) {
  const { error, logLines, logOpen, readMark, setErrorText, setLogLines, setLogOpen, setReadMark } = app;
  const { jobCancelled, setStatusText, status, t } = app;
  // the log keeps the full text; short = the one line the status bar shows for it
  const addLog = (text: string, level: LogLevel = 'info', short = firstLine(text), sql = false, tip?: string) =>
    setLogLines((old) => [...old, { line: logLine(text), text: short, level, sql, ...(tip && { tip }) }]);
  // every status and error also goes to the Log panel
  const setStatus = (text: string) => {
    setStatusText(text);
    addLog(text);
  };
  // the line without the engine's error kind, as Python; then the whole text is the tip of the bar (an own short line,
  // as the SQL error's, keeps the line as tip: the text beside Run has the whole one)
  const setError = (text: string, short?: string) => {
    const line = short ?? statusSummary(text);
    setErrorText(line);
    if (text) addLog(text, 'error', line, false, short === undefined && line !== text ? text : undefined);
  };
  // collapse/expand (log header arrow, status bar, View > Log); the app always opens with it collapsed
  // (standard 18d). What was in the log when it is opened or closed counts as read.
  const logCount = useRef(0);
  logCount.current = logLines.length;
  const toggleLog = (open?: boolean) =>
    setLogOpen((old) => {
      setReadMark(logCount.current);
      return open ?? !old;
    });
  async function copyText(text: string, done: string) {
    try {
      // the Wails clipboard goes through Go/Win32, so it does not depend on webview clipboard permissions
      if (window.runtime?.ClipboardSetText) await window.runtime.ClipboardSetText(clipText(text));
      else await navigator.clipboard.writeText(clipText(text));
      setStatus(done); // in the status bar (and the log), not under the grid (standard item 24)
    } catch (err) {
      fail(err);
    }
  }
  const errText = (err: unknown) => (err instanceof Error ? err.message : String(err));
  function fail(err: unknown, newStatus?: string) {
    setError(errText(err));
    if (newStatus) setStatusText(newStatus);
  }
  // an error with the translated prefix of what failed, as Python: "Export failed: ...", "Error loading table: ...",
  // "Error: ..." (dialog standard 1.4.1, GO-D5)
  const failAs = (key: string, err: unknown) => setError(t(key, errText(err)));
  // a warning, not an error: a job the user cancelled (dialog standard 1.4.1, GO-A12, decision 9), as Python
  const warn = (text: string) => {
    setErrorText('');
    setStatusText(text);
    addLog(text, 'warn');
  };
  // Cancel (or Esc) of the progress window and Exit during a job: the answer the job then gets from Go is told as a
  // warning
  const cancelJob = () => {
    jobCancelled.current = true;
    return window.go?.main?.App?.CancelJob?.();
  };
  const copyLog = () => copyText(logLines.map((e) => e.line).join('\r\n'), t('copied.log'));
  const clearLog = () => setLogLines([]); // the Log is open: nothing in it is unread
  // log collapsed: the most important unread line (error, then warning) takes the status bar
  const shownStatus = statusLine(logLines, logOpen ? logLines.length : readMark, status, error);
  return { addLog, setStatus, setError, logCount, toggleLog, copyText, fail, failAs, warn, cancelJob, copyLog, clearLog, shownStatus };
}

// the Log arrow, drawn as the one of the Python version (owner 10/12): 10 x 6 px, a ~1 px line in the color of its button
const Chevron = ({ up }: { up?: boolean }) => <svg width="10" height="6" viewBox="0 0 10 6" aria-hidden="true" style={{ display: 'block' }}><path d={up ? 'M.6 5.4 5 1l4.4 4.4' : 'M.6 .6 5 5l4.4-4.4'} fill="none" stroke="currentColor" strokeWidth="1.25" /></svg>;

// the Log panel (View > Log): the full lines, selectable; its top border drags the height
export function LogPanel({ app }: { app: AppCtx }) {
  const { logHeight, logLines, logOpen, setLogHeight, t, copyLog, clearLog, toggleLog } = app;
  // opens and stays at the newest line, as the other 3; a render without a new line leaves the scroll where the user
  // put it (an inline ref ran on every render and pulled the log down while reading; 14/12)
  const logArea = useRef<HTMLTextAreaElement>(null);
  useLayoutEffect(() => {
    if (logArea.current) logArea.current.scrollTop = logArea.current.scrollHeight;
  }, [logLines, logOpen]);
  // dragging the top border of the Log panel resizes it (10% of the window by default, 3 lines to 25%)
  function startLogResize(e: React.MouseEvent) {
    const startH = logHeight;
    dragFrom(e, (_dx, dy) => setLogHeight(clampLogHeight(startH - dy, window.innerHeight)));
  }
  return (
    <>
      {logOpen && (
        <section className="log" aria-label={t('log.title')}>
          <div className="log-resize" role="separator" aria-orientation="horizontal" title={t('log.resize')} onMouseDown={startLogResize} />
          <div className="log-bar">
            <button className="log-toggle" aria-expanded aria-label={t('log.collapse')} title={t('log.collapse')} onClick={() => toggleLog(false)}><Chevron /></button>
            <h2>{t('log.title')}</h2>
            <div className="log-actions">
              <button onClick={copyLog} disabled={logLines.length === 0}>
                {t('log.copyAll')}
              </button>
              <button onClick={clearLog} disabled={logLines.length === 0}>
                {t('terms.clear')}
              </button>
            </div>
          </div>
          {/* read-only text: select with the mouse or Ctrl+A, copy with Ctrl+C */}
          <textarea
            readOnly
            spellCheck={false}
            aria-label={t('log.title')}
            style={{ height: logHeight }}
            value={logLines.map((e) => e.line).join('\n')}
            ref={logArea}
          />
        </section>
      )}
    </>
  );
}

// the status bar: the status or the unread error, the hidden columns and the reader of the file
export function StatusBar({ app }: { app: AppCtx }) {
  const { converted, job, logOpen, progress: p, setMenu, setOpenMenu, source, t, tn, toggleLog, hiddenCount, cancelJob } = app;
  const waiting = app.waiting || app.termsWaiting; // a table of the Data or the Advanced Search tab past 1 s
  // owner 09/12: the SQL and the All tables search show the bar after 1 s too, as the other three
  const working = app.querying || app.searching;
  const [late, setLate] = useState(false);
  useEffect(() => {
    setLate(false);
    if (!working) return;
    const timer = setTimeout(() => setLate(true), 1000);
    return () => clearTimeout(timer);
  }, [working]);
  // a file opening (decision 5): its text and progress here, the screen free, and a text-like Cancel that cancels at
  // once (Esc asks first). Go sends the index (from 0) of the table it converts: the text counts 1..N, as the others
  const load = job?.kind === 'load' && job.what ? job : null;
  const loadText = load && (p?.label ? t('job.converting', load.what, p.done + 1, p.total, p.label) : t('job.opening', load.what));
  const shownStatus = loadText ? { text: loadText, tip: undefined, level: 'info', unread: app.shownStatus.unread } : app.shownStatus;
  return (
    <footer
      className="statusbar"
      onContextMenu={(e) => {
        e.preventDefault();
        setOpenMenu(null);
        setMenu({ x: e.clientX, y: e.clientY, status: true });
      }}
    >
      {/* 1.5.3: the arrow stays in the bar with the Log open too, turned down, as Python, Rust and Zig */}
      <button className="log-toggle" aria-expanded={logOpen} aria-label={t(logOpen ? 'log.collapse' : 'log.expand')} title={t(logOpen ? 'log.collapse' : 'log.expand')} onClick={() => toggleLog(!logOpen)}>
        <Chevron up={!logOpen} />
      </button>
      <p
        className={shownStatus.level === 'error' ? 'status error' : shownStatus.level === 'warn' ? 'status warn' : 'status'}
        role="status"
        aria-live="polite"
        title={shownStatus.tip ?? shownStatus.text} // the whole text when the bar cuts it with "…" or shows a shorter line
        onClick={() => !logOpen && !window.getSelection()?.toString() && toggleLog(true)}
      >
        {shownStatus.text}
      </p>
      {job?.kind === 'load' && <progress className="open-progress" aria-label={shownStatus.text} max={p?.total || undefined} value={p?.total ? p.done : undefined} />}
      {!job && (waiting || late) && <progress className="open-progress" aria-label={waiting ? t('status.loadingTable', waiting) : t(app.searching ? 'job.searching' : 'job.loading')} />}
      {job?.kind === 'load' && !job.switched && (
        <button className="open-cancel" onClick={cancelJob}>
          {t('job.cancel')}
        </button>
      )}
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
  );
}
