// Status bar and Log panel: every status and error goes to the log; the bar shows the last one
import { useRef } from 'react';
import './StatusBar.css';
import type { State } from './App';
import type { LogLevel } from './types';
import { clipText, firstLine, logLine, statusLine } from './logic';

export function useStatus(app: State) {
  const { error, logLines, logOpen, readMark, setErrorText, setLogLines, setLogOpen, setReadMark } = app;
  const { setStatusText, status, t } = app;
  // the log keeps the full text; short = the one line the status bar shows for it
  const addLog = (text: string, level: LogLevel = 'info', short = firstLine(text), sql = false) =>
    setLogLines((old) => [...old, { line: logLine(text), text: short, level, sql }]);
  // every status and error also goes to the Log panel
  const setStatus = (text: string) => {
    setStatusText(text);
    addLog(text);
  };
  const setError = (text: string, short = firstLine(text)) => {
    setErrorText(short);
    if (text) addLog(text, 'error', short);
  };
  // collapse/expand (log header arrow, status bar, View > Log, Ctrl+L); the app always opens with it collapsed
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
  function fail(err: unknown, newStatus?: string) {
    setError(err instanceof Error ? err.message : String(err));
    if (newStatus) setStatusText(newStatus);
  }
  const copyLog = () => copyText(logLines.map((e) => e.line).join('\r\n'), t('copied.log'));
  // log collapsed: the most important unread line (error, then warning) takes the status bar
  const shownStatus = logOpen ? { text: error || status, level: error ? 'error' : 'info', unread: 0 } : statusLine(logLines, readMark, status, error);
  return { addLog, setStatus, setError, logCount, toggleLog, copyText, fail, copyLog, shownStatus };
}
