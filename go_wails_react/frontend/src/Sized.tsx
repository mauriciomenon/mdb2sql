// Buttons of one size: the text plus every text of its row, invisible, in one grid cell; and the x of the dialogs
import type { T } from './i18n';
import { SAME_BUTTONS } from './logic';

// The x of a dialog, one for all (owner 16/12, request 108: the ✕ of the sample chosen, dialogs.css .dialog-x); it does
// what Esc does
export const DialogX = ({ t, onClick }: { t: T; onClick: () => void }) => (
  <button className="dialog-x" aria-label={t('about.close')} title={t('about.close')} onClick={onClick}>
    ✕
  </button>
);

// The text of a button, as wide and tall as the longest of all = every text of its row in the 3 languages (owner,
// 26/11: the buttons of a dialog have one size); a dialog button is at least as wide as the top bar ones (dialog
// standard 1.4.1, decision 2: the longest text + 32 or the top bar width): the other texts sit invisible in the same
// grid cell
export function Sized({ text, all }: { text: string; all: string[] }) {
  const sizes = all === SAME_BUTTONS ? all : [...new Set([...all, ...SAME_BUTTONS])];
  return (
    <span className="sized">
      <span>{text}</span>
      {sizes.map((s, i) => (
        <span key={i} className="ghost" aria-hidden="true">
          {s}
        </span>
      ))}
    </span>
  );
}
