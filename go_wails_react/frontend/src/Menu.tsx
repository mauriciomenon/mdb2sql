// Menus drawn from data (MenuList) and the context menus of the screen
import { useState } from 'react';
import './Menu.css';
import type { MenuItem } from './types';

// Keeps a context menu inside the window: a long column list moves it up (taller than the window, it scrolls), a
// menu opened near the right edge moves left
export function keepInWindow(el: HTMLElement | null) {
  if (!el) return;
  const r = el.getBoundingClientRect();
  el.style.top = `${Math.max(4, Math.min(r.top, window.innerHeight - el.offsetHeight - 4))}px`;
  el.style.left = `${Math.max(4, Math.min(r.left, window.innerWidth - el.offsetWidth - 4))}px`;
}

// a menu drawn from data: commands, check/radio items, separators and submenus (opened by hover or click)
type MenuListProps = { items: MenuItem[]; label: string; className: string; style?: React.CSSProperties; place?: (el: HTMLElement | null) => void };
export function MenuList({ items, label, className, style, place }: MenuListProps) {
  const [sub, setSub] = useState(-1);
  // as a native menu: with any check or radio item, every item keeps the column of the check mark
  const checks = items.some((it) => !('sep' in it) && it.checked !== undefined);
  return (
    <div ref={place} className={className} style={style} role="menu" aria-label={label}>
      {items.map((it, i) =>
        'sep' in it ? (
          <hr key={i} />
        ) : it.items ? (
          <div className="menu-root" key={i}>
            <button
              role="menuitem"
              aria-haspopup="menu"
              aria-expanded={sub === i}
              disabled={it.on === false}
              onMouseEnter={() => setSub(i)}
              onClick={(e) => {
                e.stopPropagation(); // the window click handler would close the menu
                setSub(i); // as a native submenu: the click after the hover keeps it open
              }}
            >
              {checks && <span className="check" />}
              {it.label} <span className="sub-arrow">▸</span>
            </button>
            {sub === i && <MenuList items={it.items} label={it.label} className="dropdown sub" />}
          </div>
        ) : (
          <button
            key={i}
            role={it.checked === undefined ? 'menuitem' : it.radio ? 'menuitemradio' : 'menuitemcheckbox'}
            aria-checked={it.checked}
            disabled={it.on === false}
            lang={it.lang}
            autoFocus={it.focus}
            onMouseEnter={() => setSub(-1)}
            onClick={it.run}
          >
            {checks && <span className="check">{it.checked ? '✓' : ''}</span>}
            {it.label}
            {it.kbd && (
              <>
                {' '}
                <kbd>{it.kbd}</kbd>
              </>
            )}
          </button>
        ),
      )}
    </div>
  );
}
