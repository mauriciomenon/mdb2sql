import { defineConfig } from 'vite'
import react from '@vitejs/plugin-react'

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
    environment: 'jsdom',
    setupFiles: './src/setupTests.js',
    globals: true,
    // the App flows (menus in two languages, pages of 1000 rows, the terms search) take 5-9 s in jsdom on a busy machine;
    // the 5 s default failed them while a build ran (review 1.4.1)
    testTimeout: 20000
  }
})
