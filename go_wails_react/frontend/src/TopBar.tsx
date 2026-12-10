// Top bar: the menus and the path field
import { useLayoutEffect, useRef, useState } from 'react';
import './TopBar.css';
import type { AppCtx } from './App';
import type { MenuName } from './types';
import { SAME_BUTTONS } from './logic';
import { MenuList, openFirst } from './Menu';
import { Sized } from './Sized';

// the menu bar and the path line (Enter opens the typed path; Open... and Export...)
export function TopBar({ app }: { app: AppCtx }) {
  const { busy, dbName, openMenu, pathText, setPathText, t, exportItems, loadDatabase, openTyped, menus } = app;
  const { toggleMenu } = app;
  const [pathFocused, setPathFocused] = useState(false);
  const pathRef = useRef<HTMLInputElement>(null);
  const [pathElided, setPathElided] = useState(false); // path longer than the field: its start is hidden
  // path field as ImGui ElideLeft (Zig): a path longer than the field shows its end, the file name, with "..." in
  // front; with the focus it scrolls as any field
  useLayoutEffect(() => {
    const el = pathRef.current;
    if (!el) return;
    const fit = () => {
      if (!pathFocused) el.scrollLeft = el.scrollWidth;
      setPathElided(!pathFocused && el.scrollWidth > el.clientWidth);
    };
    fit();
    window.addEventListener('resize', fit);
    return () => window.removeEventListener('resize', fit);
  }, [pathText, pathFocused]);
  // the menu bar by keyboard, as a native one: Down opens the menu of the focused name and enters it; Left/Right go to
  // the next name, opening its menu when one is open (also from inside a menu: its items leave these keys to the bar)
  function barKeys(e: React.KeyboardEvent<HTMLElement>) {
    const tops = [...e.currentTarget.querySelectorAll<HTMLButtonElement>(':scope > .menu-root > button')];
    const at = tops.findIndex((b) => b.parentElement!.contains(e.target as Node));
    const go = e.key === 'ArrowRight' ? 1 : e.key === 'ArrowLeft' ? -1 : 0;
    const target = at < 0 ? null : go ? tops[(at + go + tops.length) % tops.length] : e.key === 'ArrowDown' && e.target === tops[at] ? tops[at] : null;
    if (!target) return;
    e.preventDefault();
    ((openMenu || !go ? openFirst(target, '.dropdown') : null) ?? target).focus();
  }
  const menuButton = (name: MenuName, label: string) => (
    <button aria-haspopup="menu" aria-expanded={openMenu === name} onClick={toggleMenu(name)}>
      {label}
    </button>
  );
  return (
    <header className="top">
      <nav className="menubar" aria-label={t('menu.main')} onKeyDown={barKeys}>
        {menus.map(([name, label, items]) => (
          <div className="menu-root" key={name}>
            {menuButton(name, label)}
            {openMenu === name && <MenuList items={items} label={label} className="dropdown" />}
          </div>
        ))}
      </nav>
      {/* path bar: the field takes the line (Enter opens it), Open... (the file dialog) and Export... on the right */}
      <div className="pathbar">
        <div className={pathElided ? 'path elided' : 'path'}>
          <input
            ref={pathRef}
            type="text"
            spellCheck={false}
            placeholder={t('top.path')}
            aria-label={t('top.path')}
            value={pathText}
            disabled={busy}
            onChange={(e) => setPathText(e.target.value)}
            onKeyDown={(e) => e.key === 'Enter' && !e.ctrlKey && !e.metaKey && openTyped()}
            onFocus={() => setPathFocused(true)}
            onBlur={() => setPathFocused(false)}
          />
        </div>
        <button disabled={busy} onClick={() => loadDatabase()}>
          <Sized text={t('top.open')} all={SAME_BUTTONS} />
        </button>
        <div className="menu-root">
          <button aria-haspopup="menu" aria-expanded={openMenu === 'exportBar'} disabled={busy || !dbName} onClick={toggleMenu('exportBar')}>
            <Sized text={t('top.export')} all={SAME_BUTTONS} />
          </button>
          {openMenu === 'exportBar' && <MenuList items={exportItems} label={t('menu.export')} className="dropdown right" />}
        </div>
      </div>
    </header>
  );
}
