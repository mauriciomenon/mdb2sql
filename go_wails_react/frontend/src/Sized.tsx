// Buttons of one size: the text plus every text of its row, invisible, in one grid cell
import { SAME_BUTTONS } from './logic';

// The text of a dialog button, as wide and tall as the longest of all = every text of its row in the 3 languages
// (owner, 26/11: the buttons of a dialog have one size): the other texts sit invisible in the same grid cell
export function Sized({ text, all }: { text: string; all: string[] }) {
  return (
    <span className={all === SAME_BUTTONS ? 'sized same' : 'sized'}>
      <span>{text}</span>
      {all.map((s, i) => (
        <span key={i} className="ghost" aria-hidden="true">
          {s}
        </span>
      ))}
    </span>
  );
}
