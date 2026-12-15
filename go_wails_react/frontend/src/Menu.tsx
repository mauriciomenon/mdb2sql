// Menus drawn from data (MenuList) and the context menus of the screen
import { useState } from 'react';
import { flushSync } from 'react-dom';
import './Menu.css';
import type { AppCtx } from './App';
import type { MenuItem } from './types';

// the context menus: status bar, column header, table list and grid cell
export function ContextMenus({ app }: { app: AppCtx }) {
  const { favorites, menu, setColsOpen, t, toggleFavorite, copyText, viewHidden, setViewHidden, setViewWidths } = app;
  const { shownStatus, gridColumns, hiddenCount, setColumnHidden, shownColumns, cellItems } = app;
  return (
    <>
      {menu?.status && (
        <div key={`${menu.x},${menu.y}`} ref={keepAbove} className="menu context" role="menu" aria-label={t('status.copy')} onKeyDown={menuKeys} style={{ left: menu.x, top: menu.y }}>
          <button role="menuitem" autoFocus onClick={() => copyText(shownStatus.text, t('copied.status'))}>
            {t('status.copy')}
          </button>
        </div>
      )}

      {/* header menu in the order of Rust (Grid.svelte): fit, fit all, hide, Columns, show all, then the columns with a
          check mark; the last visible column cannot be hidden here (its header is what opens this menu) */}
      {menu?.header !== undefined && (
        <div
          key={`${menu.x},${menu.y}`}
          ref={keepInWindow}
          className="menu"
          role="menu"
          aria-label={t('colmenu.label')}
          onKeyDown={menuKeys}
          style={{ left: menu.x, top: menu.y }}
        >
          <button
            role="menuitem"
            autoFocus
            onClick={() =>
              setViewWidths((old) => {
                const { [menu.header!]: _, ...rest } = old; // Data: measured again on the rows on screen (Grid)
                return rest;
              })
            }
          >
            {t('colmenu.fit')}
          </button>
          <button role="menuitem" onClick={() => setViewWidths(() => ({}))}>
            {t('colmenu.fitAll')}
          </button>
          <hr />
          <button role="menuitem" disabled={shownColumns.length < 2} onClick={() => setColumnHidden(menu.header!, true)}>
            {t('colmenu.hide')}
          </button>
          <button role="menuitem" onClick={() => setColsOpen(true)}>
            {t('colmenu.columns')}
          </button>
          <button role="menuitem" disabled={hiddenCount === 0} onClick={() => setViewHidden(() => new Set())}>
            {t('colmenu.showAll')}
          </button>
          <hr />
          {gridColumns.map((col) => {
            const shown = !viewHidden.has(col);
            return (
              <button key={col} role="menuitemcheckbox" aria-checked={shown} disabled={shown && shownColumns.length < 2} onClick={() => setColumnHidden(col, shown)}>
                <span className="check">{shown ? '✓' : ''}</span>
                {col}
              </button>
            );
          })}
        </div>
      )}

      {/* table list: add to or remove from the favorites */}
      {menu?.table !== undefined && (
        <MenuList
          key={`${menu.x},${menu.y}`}
          place={keepInWindow}
          items={[{ label: favorites.has(menu.table) ? t('fav.remove') : t('fav.add'), focus: true, run: () => toggleFavorite(menu.table!) }]}
          label={t('sidebar.label')}
          className="menu context"
          style={{ left: menu.x, top: menu.y }}
        />
      )}

      {menu && menu.header === undefined && !menu.status && menu.table === undefined && (
        <MenuList
          key={`${menu.x},${menu.y}`}
          place={keepInWindow}
          items={cellItems}
          label={t('cellmenu.label')}
          // in the right half of the window its submenus open to the left
          className={menu.x > window.innerWidth / 2 ? 'menu cell-menu right' : 'menu cell-menu'}
          style={{ left: menu.x, top: menu.y }}
        />
      )}
    </>
  );
}

// Keeps a context menu inside the window: a long column list moves it up (taller than the window, it scrolls), a
// menu opened near the right edge moves left
function keepInWindow(el: HTMLElement | null) {
  if (!el) return;
  const r = el.getBoundingClientRect();
  el.style.top = `${Math.max(4, Math.min(r.top, window.innerHeight - el.offsetHeight - 4))}px`;
  el.style.left = `${Math.max(4, Math.min(r.left, window.innerWidth - el.offsetWidth - 4))}px`;
}

// the status line menu opens above the click, as in Rust (keepInside above) and Zig: the status line is the last line
function keepAbove(el: HTMLElement | null) {
  if (el) el.style.top = `${el.getBoundingClientRect().top - el.offsetHeight}px`;
  keepInWindow(el);
}

// opens the menu of `button` now (drawn before this returns) and gives its first enabled item
export function openFirst(button: HTMLElement, menu: string) {
  if (button.getAttribute('aria-expanded') !== 'true') flushSync(() => button.click());
  return button.parentElement?.querySelector<HTMLElement>(`${menu} [role^="menuitem"]:not(:disabled)`);
}

// arrows in an open menu, as a native one (keyboard item 6): Up/Down (Home/End) move between its enabled items, Right
// opens the submenu of the item and enters it, Left goes back from a submenu to its item
export function menuKeys(e: React.KeyboardEvent<HTMLElement>) {
  const menu = e.currentTarget;
  const items = [...menu.querySelectorAll<HTMLButtonElement>(':scope > [role^="menuitem"], :scope > .menu-root > [role^="menuitem"]')].filter((b) => !b.disabled);
  const at = items.indexOf(e.target as HTMLButtonElement);
  const step = e.key === 'ArrowDown' ? 1 : e.key === 'ArrowUp' ? -1 : 0;
  const sub = e.key === 'ArrowRight' && items[at]?.getAttribute('aria-haspopup') ? items[at] : null;
  const back = e.key === 'ArrowLeft' && menu.classList.contains('sub');
  if (!step && !sub && !back && e.key !== 'Home' && e.key !== 'End') return; // Left/Right go on to the menu bar
  e.preventDefault();
  e.stopPropagation(); // a submenu inside a menu: only the inner one moves
  const first = step > 0 || e.key === 'Home' ? 0 : items.length - 1;
  (step && at >= 0 ? items[(at + step + items.length) % items.length]
    : sub ? openFirst(sub, '.sub')
    : back ? menu.parentElement?.querySelector<HTMLElement>(':scope > [role="menuitem"]')
    : items[first])?.focus();
}

// the arrows of a row of buttons (tabs, the table list), as a native one: `back`/`ahead` (and Home/End) choose the
// next button (no wrap) and the focus goes with it
export function arrowKeys(selector: string, back: string, ahead: string) {
  return (e: React.KeyboardEvent<HTMLElement>) => {
    const all = [...e.currentTarget.querySelectorAll<HTMLButtonElement>(selector)].filter((b) => !b.disabled);
    const at = all.indexOf(e.target as HTMLButtonElement);
    const step = e.key === ahead ? 1 : e.key === back ? -1 : 0;
    const next = at < 0 ? null : step ? all[Math.max(0, Math.min(all.length - 1, at + step))] : { Home: all[0], End: all[all.length - 1] }[e.key];
    if (!next) return;
    e.preventDefault();
    next.click();
    next.focus();
  };
}
export const tabKeys = arrowKeys(':scope > [role="tab"]', 'ArrowLeft', 'ArrowRight');

// a menu drawn from data: commands, check/radio items, separators and submenus (opened by hover or click)
type MenuListProps = { items: MenuItem[]; label: string; className: string; style?: React.CSSProperties; place?: (el: HTMLElement | null) => void };
export function MenuList({ items, label, className, style, place }: MenuListProps) {
  const [sub, setSub] = useState(-1);
  // as a native menu: with any check or radio item, every item keeps the column of the check mark
  const checks = items.some((it) => !('sep' in it) && it.checked !== undefined);
  return (
    <div ref={place} className={className} style={style} role="menu" aria-label={label} onKeyDown={menuKeys}>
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
            {checks && <span className="check">{it.checked ? (it.radio ? '●' : '✓') : ''}</span>}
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
