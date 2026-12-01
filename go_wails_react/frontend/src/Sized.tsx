// Buttons of one size: the text plus every text of its row, invisible, in one grid cell
import { SAME_BUTTONS } from './logic';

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
