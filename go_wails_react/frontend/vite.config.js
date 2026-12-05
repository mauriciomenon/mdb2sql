import { defineConfig } from 'vite'
import react from '@vitejs/plugin-react'
import { playwright } from '@vitest/browser-playwright'

const platformOut = process.env.OUT_DIR || `dist/${process.platform}-${process.arch}`

// https://vitejs.dev/config/
export default defineConfig({
  plugins: [react({ fastRefresh: false })],
  server: {
    port: 34115
  },
  build: {
    outDir: platformOut,
    emptyOutDir: true,
    rollupOptions: {
      output: {
        entryFileNames: 'assets/[name].js',
        chunkFileNames: 'assets/[name].js',
        assetFileNames: 'assets/[name].[ext]'
      }
    }
  },
  test: {
    projects: [
      {
        extends: true,
        test: {
          name: 'jsdom',
          environment: 'jsdom',
          setupFiles: './src/setupTests.js',
          globals: true,
          exclude: ['**/node_modules/**', 'src/**/*.browser.test.jsx'],
          // the App flows (menus in two languages, pages of 1000 rows, the terms search) take 5-9 s in jsdom on a busy
          // machine; the 5 s default failed them while a build ran (review 1.4.1)
          testTimeout: 20000
        }
      },
      // the layout of the dialogs in the Edge installed on Windows (channel msedge: no browser downloaded); the engine
      // of WebView2, so the boxes are the app's. Windows only: the Debian build has no Edge
      ...(process.platform === 'win32'
        ? [
            {
              extends: true,
              test: {
                name: 'edge',
                include: ['src/**/*.browser.test.jsx'],
                testTimeout: 20000,
                browser: {
                  enabled: true,
                  headless: true,
                  // the scroll bars on, as in the exe (headless hides them): they take room and the tests measure it
                  provider: playwright({ launchOptions: { channel: 'msedge', ignoreDefaultArgs: ['--hide-scrollbars'] } }),
                  instances: [{ browser: 'chromium' }],
                  viewport: { width: 1280, height: 800 },
                  api: { port: 23335 }, // its own port: the Tauri test in Edge uses 23325 and both may run at once
                  screenshotFailures: false // no files in the tree; the failure says which item and how far
                }
              }
            }
          ]
        : [])
    ]
  }
})
