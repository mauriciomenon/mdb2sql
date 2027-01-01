// NIVEL BASICO: Caixas: pergunta com botoes da mesma largura, Colunas, Sobre e os links (antes no App.svelte).
// attach(s) poe as funcoes no estado s (AppState); o corpo de cada uma e o de antes, com "s." no que e do estado
import { invoke } from '@tauri-apps/api/core';
import { tick } from 'svelte';
import { LANGS, translator } from './i18n.js';

export function attachDialogs(s) {
  // NIVEL BASICO: Caixa com mais de um botao: todos com a mesma largura e altura, a do maior texto nos 3 idiomas (a caixa
  // fica igual em qualquer idioma). labels = [chave, valores] de cada botao, na ordem da tela
  // NIVEL TECNICO: each text is measured in a hidden copy of its own button (same class and font), never in the buttons
  // Svelte renders; the height is the same because every button is one line (nowrap) with the same padding
  // extra: [botao, [chave, valores]] de fora da linha que tambem fica com a mesma largura (o Copiar do aviso de tela)
  function sameSize(actions, labels, extra = []) {
    const buttons = [...actions.querySelectorAll(':scope > button'), ...extra.map(([button]) => button)];
    labels = [...labels, ...extra.map(([, label]) => label)];
    let width = 0;
    buttons.forEach((button, i) => {
      const probe = button.cloneNode(false);
      probe.style.cssText = 'position: absolute; visibility: hidden; width: auto';
      actions.append(probe);
      for (const [code] of LANGS) {
        probe.textContent = translator(code)(...labels[i]);
        width = Math.max(width, probe.getBoundingClientRect().width);
      }
      probe.remove();
    });
    // padrao dos dialogos (decisao 2): o maior texto nos 3 idiomas + 32 (o clone ja tem 24 de padding e 2 de borda),
    // nunca menos que a largura comum dos botoes da barra de cima
    const common = parseFloat(s.sameWidth) || 0;
    for (const button of buttons) button.style.width = `${Math.ceil(Math.max(width + 6, common))}px`;
  }

  // NIVEL BASICO: Pergunta com botoes (sair com banco nao salvo, exportacao em andamento, tabela inteira ou so as linhas
  // encontradas). Devolve o id do botao escolhido; Esc e o X da caixa devolvem null
  async function ask(asked) {
    const answer = new Promise((resolve) => (s.question = { ...asked, resolve }));
    s.askDialog.showModal();
    await tick();
    s.sameSize(s.askDialog.querySelector('.actions'), s.question.buttons.map(({ key, values }) => [key, values]));
    s.askDialog.querySelector('button.default')?.focus();
    return answer;
  }

  // NIVEL BASICO: "Tudo ou so as N?" (a tabela inteira ou as linhas encontradas; as encontradas ou as marcadas), padrao dos
  // dialogos (01/12): os 3 botoes a direita, o padrao e tudo, X = Cancelar (como o Python). title, text, all e part: chaves
  // do catalogo. Devolve true (so a parte), false (tudo) ou null (Cancelar ou Esc)
  async function askPart(title, text, all, part, count) {
    const values = { count: s.fmt(count) };
    const choice = await s.ask({
      title: s.t(title),
      text: s.t(text, values),
      x: 'common.cancel',
      buttons: [
        { id: 'all', key: all, primary: true, right: true },
        { id: 'part', key: part, values, right: true },
        { id: 'cancel', key: 'common.cancel', right: true },
      ],
    });
    return { all: false, part: true }[choice] ?? null;
  }

  // dialogo Colunas de uma grade (data, schema, sql, terms; dono 14/12: o menu do cabecalho em toda grade): os 3 botoes
  // com a mesma largura (sameSize); o foco no Fechar, o padrao, como o Zig (o showModal o punha no X, com o anel)
  function openColumns(grid = 'data') {
    s.colsGrid = grid;
    s.columnsDialog.showModal();
    s.sameSize(s.columnsDialog.querySelector('.actions'), [['columns.showAll'], ['columns.hideAll'], ['common.close']]);
    s.columnsDialog.querySelector('button.default').focus();
  }

  function reply(id) {
    s.askDialog.close();
    s.question?.resolve(id);
    s.question = null;
  }

  // NIVEL TECNICO: __SVELTE_VERSION__ is the bundled Svelte version, injected by vite.config.js
  async function showAbout() {
    s.openMenu = null;
    try {
      s.aboutInfo = await invoke('about', { svelteVersion: __SVELTE_VERSION__ });
      s.aboutDialog.showModal();
      s.sameSize(s.aboutDialog.querySelector('.actions'), [['common.close']]);
      s.aboutDialog.querySelector('button.default').focus(); // Enter = Fechar (o showModal focaria o 1o link)
    } catch (err) {
      s.showError(err);
    }
  }

  // dono 16/12 (pedido 102): "Como a pesquisa compara", o ? da linha do Exato | Contem da Pesquisa Avancada; Enter = Fechar
  function showHow() {
    s.howDialog.showModal();
    s.sameSize(s.howDialog.querySelector('.actions'), [['common.close']]);
    s.howDialog.querySelector('button.default').focus();
  }

  // NIVEL BASICO: Abre um link do Sobre no navegador padrao
  // NIVEL TECNICO: the opener plugin only accepts the two About URLs (capabilities/default.json);
  // preventDefault keeps the webview itself from leaving the app
  function openLink(event, url) {
    event.preventDefault();
    invoke('plugin:opener|open_url', { url }).catch((err) => s.showError(err));
  }

  Object.assign(s, { sameSize, ask, askPart, openColumns, reply, showAbout, showHow, openLink });
}
