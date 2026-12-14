// NIVEL BASICO: Setas do teclado nos menus, na barra de menus e nas abas, como num menu nativo e como no Go
// (`Menu.tsx`, `TopBar.tsx`): ligadas pela acao `use:onKeys={...}` (no markup o Svelte pediria tabindex no menu).
import { flushSync } from 'svelte';

export const onKeys = (node, keys) => node.addEventListener('keydown', keys);

// as outras acoes dos menus (1.5.3: uma de cada, eram copias no App, no Menu e na Grid): o submenu abre para a esquerda
// quando nao cabe a direita; o item recebe o foco ao aparecer; a caixa aberta perto da borda volta para dentro da janela
// (4 px de folga). keepInside: above abre acima do ponto (Copiar da barra de status), shift desce do ponto (lista)
export const beside = (node) => {
  if (node.getBoundingClientRect().right > innerWidth - 4) node.classList.add('left');
};
export const focusNow = (node) => node.focus();
export const keepInside = (node, { above = false, shift = 0 } = {}) => {
  const box = node.getBoundingClientRect();
  node.style.left = `${Math.max(4, Math.min(box.left, innerWidth - box.width - 4))}px`;
  node.style.top = `${Math.max(4, Math.min(above ? box.top - box.height : box.top + shift, innerHeight - box.height - 4))}px`;
};

// abre o menu de `button` agora (desenhado antes de voltar) e devolve o primeiro item ligado dele
function openFirst(button, menu) {
  if (button.getAttribute('aria-expanded') !== 'true') flushSync(() => button.click());
  return button.parentElement?.querySelector(`${menu} [role^="menuitem"]:not(:disabled)`);
}

// num menu aberto: Cima/Baixo (Home/End) andam pelos itens ligados dele, Direita abre o submenu do item e entra nele,
// Esquerda volta do submenu ao item dele; Esquerda/Direita no resto seguem para a barra de menus
export function menuKeys(event) {
  const menu = event.target.closest('[role="menu"]');
  const items = [...menu.querySelectorAll('[role^="menuitem"]')].filter((b) => !b.disabled && b.closest('[role="menu"]') === menu);
  const at = items.indexOf(event.target);
  const step = event.key === 'ArrowDown' ? 1 : event.key === 'ArrowUp' ? -1 : 0;
  const sub = event.key === 'ArrowRight' && items[at]?.getAttribute('aria-haspopup') ? items[at] : null;
  const back = event.key === 'ArrowLeft' && menu.classList.contains('sub');
  if (!step && !sub && !back && event.key !== 'Home' && event.key !== 'End') return;
  event.preventDefault();
  event.stopPropagation();
  const first = step > 0 || event.key === 'Home' ? 0 : items.length - 1;
  (step && at >= 0 ? items[(at + step + items.length) % items.length]
    : sub ? openFirst(sub, '.sub')
    : back ? menu.parentElement.querySelector(':scope > [role="menuitem"]')
    : items[first])?.focus();
}

// barra de menus: Baixo abre o menu do nome com o foco e entra nele; Esquerda/Direita vao ao nome vizinho, com o menu
// dele aberto quando havia um aberto (tambem de dentro de um menu)
export function barKeys(event) {
  const tops = [...event.currentTarget.querySelectorAll(':scope > .menu-root > button')];
  const at = tops.findIndex((b) => b.parentElement.contains(event.target));
  const go = event.key === 'ArrowRight' ? 1 : event.key === 'ArrowLeft' ? -1 : 0;
  const target = at < 0 ? null : go ? tops[(at + go + tops.length) % tops.length] : event.key === 'ArrowDown' && event.target === tops[at] ? tops[at] : null;
  if (!target) return;
  event.preventDefault();
  const open = tops.some((b) => b.getAttribute('aria-expanded') === 'true');
  ((open || !go ? openFirst(target, '.dropdown') : null) ?? target).focus();
}

// abas: Esquerda/Direita (Home/End) escolhem a aba vizinha e o foco vai junto
export function tabKeys(event) {
  const tabs = [...event.currentTarget.querySelectorAll(':scope > [role="tab"]:not(:disabled)')];
  const at = tabs.indexOf(event.target);
  const step = event.key === 'ArrowRight' ? 1 : event.key === 'ArrowLeft' ? -1 : 0;
  const next = at < 0 ? null : step ? tabs[Math.max(0, Math.min(tabs.length - 1, at + step))] : { Home: tabs[0], End: tabs.at(-1) }[event.key];
  if (!next) return;
  event.preventDefault();
  next.click();
  next.focus();
}
