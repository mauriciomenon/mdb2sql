package main

import (
	"io/fs"
	"os"
	"path/filepath"
	"strings"
	"testing"
)

// Trava de estrutura (dono 01/12): o total do app (Go + frontend/src), o dos testes, app.go e App.tsx nao crescem sem
// decisao, para o codigo nao voltar para o main nem se duplicar. Sem teto por arquivo; tetos da 1.5.0: so sobem o que um conserto soma.
// 1.5.0: mais as linhas exatas do Modelos... da aba SQL e do modo ativo da Pesquisa Avancada (SPEC_142 itens 1 e 2) e
// da espera ao abrir na barra de baixo, com o Cancelar discreto e a pergunta do Esc (decisao 5); e as das colunas e do
// rowid de cada tabela lidos uma vez por arquivo aberto (db_manager.go).
// 1.5.1: mais as da abertura em dois passos (o banco anterior fica se a nova falha); ela saiu do app.go (open.go). E
// a linha do "All files" no Abrir (app.go), como nas outras 3. A base e a contagem do fecho da 1.5.1 e o teto e ela
// mais 3% (o teto exato quebrava a cada conserto de uma linha); duplicar um modulo ou voltar codigo para o main
// (centenas de linhas) ainda quebra. A base so muda no fecho de cada versao.
func TestStructureCaps(t *testing.T) {
	// 1.5.2 (owner 13/12): the base is the count at the close of 1.5.2; 1.5.3 (closed 15/12, f656dfd): its count, set
	// on 16/12 as the rule above says (it stayed on 1.5.2 and App.tsx passed its cap in 1.5.4)
	base := map[string]int{"source": 10143, "tests": 8762, "app.go": 996, "frontend/src/App.tsx": 311}
	// 1.5.4, the lines a request added past the 3% (as MORE in rust_tauri_svelte/ui/src/ui.test.js): spec A46 (owner 16/12,
	// requests 98b and 102: the Advanced Search label line, the rules of the empty box, How the search compares; then
	// request 100: the way back to the All tables list); tests +20: the test of a failed reload after another Rows (OC-2);
	// A46 v2 (owner 16/12 14h: the label box, the classic ?, encontra, the blocks side by side): source +25, tests +26;
	// spec A46 R4-3 (as Rust 22a5718 and Zig): tests +40, the test of a table of the list that fails to open, this line in;
	// request 108 (owner 16/12, the title strip of the dialogs): tests +90, the Edge test of every dialog, this line in;
	// the empty Advanced Search box in the spacing of the theme (owner 16/12 ~14h58): tests +15, the measured spacing, this line in;
	// the X of the sample and Preferences in the 1280 x 800 window (owner 16/12): tests +78, the ✕ measured on the pixels of
	// every dialog in both themes, the Preferences of the 3 languages in 1264 x 761, these 2 lines in; the exit questions in
	// the strip with the new texts (owner 16/12 16h30): tests +9, the 3 languages with a long name, this line in; the shade
	// behind the dialogs as Rust (owner 16/12 16h55): tests +26, measured on the pixels in both themes, this line in;
	// About the size of the Rust one (owner 16/12 16h55): tests +16, its size and the step of its lines, this line in;
	// final review 16/12: tests +67, the examples of the empty box run in the engine, Only marked with the pages and
	// another table and the focus of Columns on Close, these 2 lines in; PR 35 (16/12 20h): tests +21, Rows after
	// Close runs no SQL, the spy restored in finally, the 18 x 18 px back arrow, these 2 lines in
	// the review of those fixes (16/12 21h): tests +24, a resize while another table loads, this line in
	// padronizar (owner 16/12 22h3x, ALVOS rows 11, 12, 20, 21 and PR 35 A, B, C): source +3 past the 3% (the pages from the
	// first row on screen, the wait timer, the default border); tests +144, their red tests and Edge measures, the About without the date, these 2 lines in
	// "tudo pelo Rust" (owner 17/12, rows 5, 13, 15, 16, 21, 22, 24): source +80 (the pair in one box, How the search compares
	// over the grid rules, the mode line in whole items); tests +48, the numbers of Rust in Edge, these 2 lines in
	// owner 17/12 (Advanced Search): source +6, the label only the border, the faint --hint of both themes; tests +1, this line
	// owner 17/12 10h30: source +31, the progress box at one size (the invisible widest text, its min and max); tests +25;
	// 11h: source +1, the wait of the status bar in the mark color; tests +1, this line
	// 11h30: source +11, the found list and grid in one frame and the title Found (N); tests +3, the frame in Edge, this line
	// 12h30: source +2, a third example a mode (U9A, U9); tests +3, its check in the engine and this line
	// 13h40 (PR 36): source +12, widestText (the widest name in pixels for the progress box); tests +3, its check, this line
	// 14h (owner 17/12 "if they fit"): source +24, the third example only when it fits whole; tests +10, the 80/140 px check, this line
	// 14h40 (PR 36): source +1, widestText reads every width after one layout; tests +1, this line
	// 15h1x (owner 17/12, Columns as Go with a 160 px floor): source +2, COLUMN_CELL_MIN; tests +1, this line
	// 15h3x (PR 36): source +1, the hint fit runs again when the table list width changes; tests +1, this line
	// 15h5x (open item A4): tests +8, the marked row on top of page 2 in App.test.jsx (7) and this line
	// 21h (item 412): source +76, a SQLite view over a dropped table no longer stops the file; tests +32, its test and this line
	// 23h2x (Sonar S2077 on PR 36): source +1, the SQLite text of sqlite_query as a bound value; tests +1, this line
	// 23h5x (PR 36): source +6, the searches in all tables pass the broken view; tests +7, its asserts and this line
	// 02h (PR 36): tests +8, the export of the whole file stops at the broken view (7) and this line
	// 1.5.8 (PR 38): tests +4, skipShort in TestRealDB_* (3) and this line
	// 1.5.10: source +103 (ODBC exact decimal parseScaledDecimal/scaleBigInt/*big.Int, ] escape, numeric text keys in terms.go); tests +174 (odbc_windows_test.go + this line)
	// 28/12: source +20, whole decimals past 15 digits read as text (odbcSelect); tests +43, a real Access file with them and this line
	// 28/12: source +132 (app.go +33), the question about integers beyond 64 bits in SQLite (beyondInt64, saveWide, askWide);
	// tests +227, the engine, the app, the question in jsdom and in Edge, these 2 lines
	// 29/12: source +61, the Schema with the types of the SQLite file (fileSchema) and smaller functions; tests +32, its test, the types of each file and this line
	// 1.5.11: source +280, the Advanced Search in steps (New search | In results, Back, the lines of the steps: terms.go, TermsTab.tsx
	// and .css); tests +221, the engine, the steps in jsdom (cancel, F5, Clear, language) and their measures in Edge, these 2 lines
	// 1.5.11 (owner 31/12): source +237 (app.go +14), the marks of the Advanced Search, Export > Whole database, SQLite and DuckDB
	// for one table, the rows, tables and cut texts counted (Written); tests +369, the engine, the app, jsdom and Edge, these 2 lines
	// 1.5.11 (review): source +62 (app.go +16), Cancel in the copies and at the end of an export, tables WITHOUT ROWID, the last
	// statement of a SQL, the cells of a CSV; tests +106, the engine, the app and jsdom, these 2 lines
	// 1.5.11 (owner 31/12, the 5 versions equal): source +81, the export in the order of the grid, Clear and the time of a SQL in the Log, the
	// primary key in the Schema, Unmark all, a row of a view told apart by its text; tests +219, the engine, jsdom and Edge, these 2 lines
	// 01/01/2027: tests +22, a picture of more than 1 MB in the CSV of mdb-export, this line
	more := map[string]int{"source": 199 + 65 + 25 + 3 + 80 + 6 + 31 + 1 + 11 + 2 + 12 + 24 + 1 + 2 + 1 + 76 + 1 + 6 + 103 + 20 + 132 + 61 + 280 + 237 + 62 + 81, "app.go": 33 + 14 + 16, "tests": 116 + 50 + 20 + 26 + 40 + 90 + 15 + 78 + 9 + 26 + 16 + 67 + 21 + 24 + 144 + 48 + 1 + 25 + 1 + 3 + 3 + 3 + 10 + 1 + 1 + 1 + 8 + 32 + 1 + 7 + 8 + 4 + 174 + 43 + 227 + 32 + 221 + 369 + 106 + 219 + 22}
	caps := map[string]int{}
	for key, n := range base {
		caps[key] = n*103/100 + more[key]
	}
	lines := func(path string) int {
		b, err := os.ReadFile(path)
		if err != nil {
			t.Fatal(err)
		}
		return strings.Count(string(b), "\n")
	}
	found := map[string]int{"app.go": lines("app.go"), "frontend/src/App.tsx": lines("frontend/src/App.tsx")}
	walk := func(root string, skip map[string]bool, exts ...string) {
		err := filepath.WalkDir(root, func(path string, d fs.DirEntry, err error) error {
			if err != nil {
				return err
			}
			if d.IsDir() {
				if skip[d.Name()] {
					return filepath.SkipDir
				}
				return nil
			}
			for _, ext := range exts {
				if strings.HasSuffix(path, ext) {
					name := d.Name()
					if strings.HasSuffix(name, "_test.go") || strings.Contains(name, ".test.") || strings.HasPrefix(name, "setupTests") {
						found["tests"] += lines(path)
					} else {
						found["source"] += lines(path)
					}
				}
			}
			return nil
		})
		if err != nil {
			t.Fatal(err)
		}
	}
	walk(".", map[string]bool{".tools": true, "frontend": true, "build": true, "node_modules": true}, ".go")
	walk("frontend/src", nil, ".ts", ".tsx", ".js", ".jsx", ".css")
	for key, cap := range caps {
		if found[key] > cap {
			t.Errorf("%s: %d linhas, teto %d", key, found[key], cap)
		}
	}
}
