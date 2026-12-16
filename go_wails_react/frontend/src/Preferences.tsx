// Settings saved by Go (theme, language, scopes, Show NULL, Advanced Search defaults) and the Preferences windows
import { useEffect, useState } from 'react';
import { LANGS, translate, type Lang, type T } from './i18n';
import type { WithStatus } from './App';
import type { Match, Scope, TermPrefs, Theme } from './types';
import { FIT_ROWS, MATCHES, ROW_CHOICES, rowsSaved, SCOPES, THEMES } from './logic';
import { Sized } from './Sized';
import { tabKeys } from './Menu';

export function useSettings(app: WithStatus) {
  const { defaultScopeRef, ignore, match, setDefaultMatch, setDefaultRows, setDefaultScope, setIgnore, setLang, setMatch } = app;
  const { setOpenDir, setSavedPrefs, setScope, setShowNull, setTermsScope, setThemeState, termsScope, fail } = app;
  useEffect(() => {
    window.go?.main?.App?.OpenDir?.()?.then(setOpenDir).catch(fail);
  }, []);
  function chooseTheme(th: Theme) {
    setThemeState(th);
    window.go?.main?.App?.SetTheme?.(th)?.catch(fail);
  }

  function chooseLang(l: Lang) {
    setLang(l);
    window.go?.main?.App?.SetLanguage?.(l)?.catch(fail);
  }

  function chooseShowNull(show: boolean) {
    setShowNull(show);
    window.go?.main?.App?.SetShowNull?.(show)?.catch(fail);
  }

  function chooseDefaultDir(dir: string) {
    window.go?.main?.App?.SetDefaultDir?.(dir)?.then(setOpenDir).catch(fail);
  }
  const chooseFolder = (start: string) => window.go?.main?.App?.ChooseFolder?.(start)?.catch(fail);

  // the default also applies now; the selector beside the search changes only the current session
  function chooseDefaultScope(s: Scope) {
    defaultScopeRef.current = s;
    setDefaultScope(s);
    setScope(s);
    window.go?.main?.App?.SetSearchScope?.(s)?.catch(fail);
  }

  // Preferences > General > Default rows (1.5.4): saved; the Rows of now change with it (dialogs.tsx, changeLimit)
  function chooseDefaultRows(rows: number) {
    setDefaultRows(rows);
    window.go?.main?.App?.SetDefaultRows?.(rowsSaved(rows))?.catch(fail);
  }

  // Settings > Term matching: also applies now; Preferences... of the tab changes only the current session
  function chooseDefaultMatch(m: Match) {
    setDefaultMatch(m);
    setSavedPrefs((old) => ({ ...old, match: m }));
    setMatch(m);
    window.go?.main?.App?.SetTermMatch?.(m)?.catch(fail);
  }

  // the Advanced Search preferences: of this search (the tab's Preferences...), or the saved defaults (Settings >
  // Preferences..., which also apply now)
  function applyTermPrefs(p: TermPrefs, saved: boolean) {
    if (MATCHES.includes(p.match)) {
      setMatch(p.match);
      if (saved) setDefaultMatch(p.match);
    }
    if (SCOPES.includes(p.scope)) setTermsScope(p.scope);
    if (saved) setSavedPrefs(p);
    setIgnore({ blank: p.ignoreBlank, dash: p.ignoreDash });
  }
  const termPrefs = (): TermPrefs => ({ match, scope: termsScope, ignoreBlank: ignore.blank, ignoreDash: ignore.dash });
  return { chooseTheme, chooseLang, chooseShowNull, chooseDefaultScope, chooseDefaultRows, chooseDefaultMatch, applyTermPrefs, termPrefs, chooseDefaultDir, chooseFolder };
}

type General = { theme: Theme; lang: Lang; scope: Scope; rows: number; showNull: boolean; defaultDir: string };

// The radios of one group of a Preferences window, one per line under the title of the group
function Radios<V extends string>({ title, values, current, text, set, tip }: { title: string; values: V[]; current: V; text: (v: V) => string; tip?: string; set: (v: V) => void }) {
  return (
    <fieldset className="pref-group">
      <legend>{title}</legend>
      {values.map((v) => (
        <label key={v} title={tip}>
          <input type="radio" name={title} checked={current === v} onChange={() => set(v)} />
          {text(v)}
        </label>
      ))}
    </fieldset>
  );
}

// The Advanced Search preferences (standard 22): the tab's Preferences... (general = null: this run only) or Settings >
// Preferences... (General = what the Settings menu has, and the Advanced Search defaults, saved); one item per line,
// a faint line between the groups; OK / Cancel (Esc)
export function PrefsDialog({ terms, general, termsFirst, t, onOk, onClose, chooseFolder }: { terms: TermPrefs; general: General | null; termsFirst: boolean; t: T; onOk: (p: TermPrefs, g: General | null) => void; onClose: () => void; chooseFolder: (start: string) => Promise<string | void> | undefined }) {
  const [p, setP] = useState(terms);
  const [g, setG] = useState(general);
  const [tab, setTab] = useState<'general' | 'terms'>(general && !termsFirst ? 'general' : 'terms');
  const sizes = LANGS.flatMap((l) => [translate(l, 'display.ok'), translate(l, 'job.cancel')]);
  useEffect(() => {
    const onKey = (e: KeyboardEvent) => e.key === 'Escape' && onClose();
    window.addEventListener('keydown', onKey);
    return () => window.removeEventListener('keydown', onKey);
  }, []);
  const termsPage = (
    <>
      <Radios title={t('menu.termMatch')} values={MATCHES} current={p.match} text={(m) => t(`terms.${m}`)} tip={t('terms.matchTip')} set={(match) => setP({ ...p, match })} />
      <hr className="faint" />
      <Radios title={t('scope.label')} values={SCOPES} current={p.scope} text={(s) => t(`scope.${s}`)} set={(scope) => setP({ ...p, scope })} />
      <hr className="faint" />
      <fieldset className="pref-group">
        <legend>{t('terms.inputLines')}</legend>
        <label>
          <input type="checkbox" checked={p.ignoreBlank} onChange={(e) => setP({ ...p, ignoreBlank: e.target.checked })} />
          {t('terms.ignoreBlank')}
        </label>
        <label>
          <input type="checkbox" checked={p.ignoreDash} onChange={(e) => setP({ ...p, ignoreDash: e.target.checked })} />
          {t('terms.ignoreDash')}
        </label>
      </fieldset>
    </>
  );
  // Enter = OK, as the default button of the other three: only an action button with the focus (OK, Cancel) does
  // its own action; on an option, a box or a tab Enter is OK (review 30/11)
  const onEnter = (e: React.KeyboardEvent) => {
    const b = (e.target as HTMLElement).closest('button');
    if (e.key !== 'Enter' || (b && b.getAttribute('role') !== 'tab')) return;
    e.preventDefault();
    onOk(p, g);
  };
  // Settings > Preferences...: both pages in one grid cell, the other one hidden, so the window keeps the size of the
  // larger page when the tab changes (dialog standard 1.4.1, decision 14)
  const page = (k: 'general' | 'terms', content: React.ReactNode) => (
    <div className="pref-page" style={tab === k ? undefined : { visibility: 'hidden' }} aria-hidden={tab === k ? undefined : true}>
      {content}
    </div>
  );
  return (
    <div className="backdrop">
      <div className={g ? 'about prefs settings' : 'about prefs'} role="dialog" aria-modal="true" aria-labelledby="prefs-title" onKeyDown={onEnter}>
        <div className="dialog-head">
          <h2 id="prefs-title">{g ? t('prefs.title') : t('terms.prefsTitle')}</h2>
          <button className="dialog-x" aria-label={t('about.close')} title={t('about.close')} onClick={onClose}>
            ×
          </button>
        </div>
        {g && (
          <div className="view-tabs" role="tablist" onKeyDown={tabKeys}>
            {(['general', 'terms'] as const).map((k) => (
              <button key={k} role="tab" aria-selected={tab === k} onClick={() => setTab(k)}>
                {k === 'general' ? t('prefs.general') : t('tab.terms')}
              </button>
            ))}
          </div>
        )}
        {g ? (
          <div className="pref-pages">
            {page(
              'general',
              <>
                <Radios title={t('menu.theme')} values={THEMES} current={g.theme} text={(th) => t(`theme.${th}`)} set={(theme) => setG({ ...g, theme })} />
                <hr className="faint" />
                <Radios title={t('menu.language')} values={LANGS} current={g.lang} text={(l) => t(`lang.${l}`)} set={(lang) => setG({ ...g, lang })} />
                <hr className="faint" />
                <Radios title={t('menu.searchScope')} values={SCOPES} current={g.scope} text={(s) => t(`scope.${s}`)} set={(scope) => setG({ ...g, scope })} />
                <hr className="faint" />
                <Radios title={t('prefs.rows')} values={ROW_CHOICES.map(String)} current={String(g.rows)} text={(v) => (Number(v) === FIT_ROWS ? t('rows.fit') : v)} set={(v) => setG({ ...g, rows: Number(v) })} />
                <hr className="faint" />
                <label>
                  <input type="checkbox" checked={g.showNull} onChange={(e) => setG({ ...g, showNull: e.target.checked })} />
                  {t('menu.showNull')}
                </label>
                <hr className="faint" />
                <fieldset className="pref-group">
                  <legend>{t('prefs.defaultDir')}</legend>
                  <div className="pref-dir">
                    <input type="text" aria-label={t('prefs.defaultDir')} value={g.defaultDir} onChange={(e) => setG({ ...g, defaultDir: e.target.value })} />
                    <button
                      onClick={async () => {
                        const dir = await chooseFolder(g.defaultDir);
                        if (dir) setG({ ...g, defaultDir: dir });
                      }}
                    >
                      <Sized text={t('prefs.choose')} all={LANGS.map((l) => translate(l, 'prefs.choose'))} />
                    </button>
                  </div>
                </fieldset>
              </>,
            )}
            {page('terms', termsPage)}
          </div>
        ) : (
          <div className="pref-page">{termsPage}</div>
        )}
        <div className="col-actions">
          <button className="end" autoFocus onClick={() => onOk(p, g)}>
            <Sized text={t('display.ok')} all={sizes} />
          </button>
          <button onClick={onClose}>
            <Sized text={t('job.cancel')} all={sizes} />
          </button>
        </div>
      </div>
    </div>
  );
}
