// NIVEL BASICO: Vite e o bundler que compila o codigo Svelte
// Transforma .svelte files em JavaScript que roda no browser

// NIVEL TECNICO: Vite dev server with HMR, build optimization
import { defineConfig } from 'vite';
import { svelte } from '@sveltejs/vite-plugin-svelte';
import { svelteTesting } from '@testing-library/svelte/vite';
import { VERSION as svelteVersion } from 'svelte/compiler';

const outDir = process.env.OUT_DIR || 'dist';

export default defineConfig({
  // svelteTesting: so no vitest (a tela montada no jsdom, src/*.spec.js); funcoes, catalogos e CSS seguem no node --test
  plugins: [svelte(), ...(process.env.VITEST ? [svelteTesting()] : [])],

  // versao exata do Svelte empacotado, mostrada no dialogo About
  define: { __SVELTE_VERSION__: JSON.stringify(svelteVersion) },

  // NIVEL BASICO: clearScreen false evita limpar terminal no hot reload
  clearScreen: false,

  // NIVEL BASICO: server config para dev mode
  server: {
    port: 1420,
    strictPort: true,
  },

  // NIVEL TECNICO: Tauri expects specific env var patterns
  envPrefix: ['VITE_', 'TAURI_ENV_*'],

  build: {
    // NIVEL TECNICO: Target latest Tauri webview without legacy transforms
    target: 'esnext',
    minify: !process.env.TAURI_ENV_DEBUG ? 'esbuild' : false,
    sourcemap: !!process.env.TAURI_ENV_DEBUG,
    outDir,
  },

  // a tela montada de verdade (revisao do agy 30/11): os *.spec.js no jsdom (os *.test.js sao do node --test); o layout
  // das caixas (*.browser.spec.js) no Edge do sistema, sem janela e sem baixar navegador (so de desenvolvimento, 01/12)
  test: {
    projects: [
      // a limpeza da tela entre os testes (o svelteTesting() so a poe na raiz, que o projeto nao herda)
      {
        extends: true,
        test: { name: 'jsdom', environment: 'jsdom', include: ['src/**/*.spec.js'], exclude: ['src/**/*.browser.spec.js'], setupFiles: ['@testing-library/svelte/vitest'] },
      },
      // Edge do sistema so existe no Windows: no build Debian roda apenas jsdom + node --test (como go_wails_react)
      ...(process.platform === 'win32'
        ? [
            {
              extends: true,
              // o svelteTesting() deixa as condicoes vazias: sem 'browser' o Svelte do servidor vinha para o navegador
              resolve: { conditions: ['browser'] },
              test: {
                name: 'edge',
                include: ['src/**/*.browser.spec.js'],
                api: { port: 23325 }, // a porta padrao (23315) e a do teste do Go no Edge: os dois podem rodar juntos
                browser: {
                  enabled: true,
                  headless: true,
                  screenshotFailures: false,
                  // as barras de rolagem ligadas, como no exe (sem janela o Edge as esconde): ocupam lugar e os testes medem
                  provider: process.env.VITEST && (await import('@vitest/browser-playwright')).playwright({ launchOptions: { channel: 'msedge', ignoreDefaultArgs: ['--hide-scrollbars'] } }),
                  instances: [{ browser: 'chromium' }],
                  viewport: { width: 1280, height: 800 },
                },
              },
            },
          ]
        : []),
    ],
  },
});
