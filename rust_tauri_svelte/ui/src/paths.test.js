// Roda com: pnpm --filter mdb2sql-ui test  (node --test, sem dependencias). Funcoes puras de paths.js; o Salvar e o
// Access salvo reaberto na tela estao em app.spec.js; a copia do convertido em src/backend/tests.rs
import assert from 'node:assert/strict';
import { test } from 'node:test';
import { CATALOGS, translator } from './i18n.js';
import { SAVE_FORMATS, baseName, defaultSaveDir, dirOf, extOf, joinPath, samePath, savedEntry, savedFormat, stem, suggestedName, withSaved } from './paths.js';

// padrao item 22: Access ja convertido e salvo, lembrado entre execucoes pela chave caminho|tamanho|data (a do backend);
// o mesmo arquivo sem mudanca acha o arquivo salvo (SQLite ou DuckDB); mudou (outra chave), converte de novo; a versao
// velha sai da lista
test('a saved conversion is found by the Access key and replaced when the Access changes', () => {
  const v1 = 'd:\\dados\\db4.accdb|100|1';
  const v2 = 'd:\\dados\\db4.accdb|120|2';
  let list = withSaved({}, v1, 'D:\\dados\\DB4.sqlite', 'd:\\dados\\db4.sqlite|50|3', 50);
  assert.deepEqual(savedEntry(list, v1), { dest: 'D:\\dados\\DB4.sqlite', destKey: 'd:\\dados\\db4.sqlite|50|3' });
  assert.equal(savedEntry(list, v2), null, 'changed Access: convert again');
  assert.equal(savedEntry(list, null), null);
  list = withSaved(list, 'e:\\x.mdb|1|1', 'E:\\x.sqlite', 'e:\\x.sqlite|1|1', 50);
  list = withSaved(list, v2, 'D:\\dados\\DB4.sqlite', 'd:\\dados\\db4.sqlite|60|4', 50);
  assert.deepEqual(Object.keys(list), ['e:\\x.mdb|1|1', v2], 'old version of the same Access removed');
  assert.deepEqual(Object.keys(withSaved(list, 'f:\\y.mdb|1|1', 'F:\\y.sqlite', 'k', 2)), [v2, 'f:\\y.mdb|1|1']);
  assert.equal(savedEntry({ [v1]: { dest: 'x' } }, v1), null, 'entry without its own key is ignored');
  // destino .duckdb tambem fica lembrado
  list = withSaved(list, v2, 'D:\\dados\\DB4.duckdb', 'd:\\dados\\db4.duckdb|70|5', 50);
  assert.equal(savedEntry(list, v2).dest, 'D:\\dados\\DB4.duckdb');
  // a tela (abre pelo salvo, lembra SQLite/DuckDB e nao Excel, a linha do Log com o formato lido): app.spec.js "a saved
  // Access conversion is remembered..."
});

// item 28: Salvar e Salvar como: SQLite, DuckDB e Excel nesta ordem, ja marcado o tipo do aberto; o tipo gravado e o da
// extensao digitada, senao o marcado na caixa (e o caminho ganha a extensao)
test('Save: types in app order, the format comes from the typed extension or the selected type', () => {
  assert.deepEqual(SAVE_FORMATS, ['sqlite', 'duckdb', 'xlsx']);
  assert.deepEqual(savedFormat('D:\\x\\DB3.sqlite', 0), { path: 'D:\\x\\DB3.sqlite', format: 'sqlite' });
  assert.deepEqual(savedFormat('D:\\x\\DB3.DUCKDB', 0), { path: 'D:\\x\\DB3.DUCKDB', format: 'duckdb' }, 'typed extension wins');
  assert.deepEqual(savedFormat('D:\\x\\copia', 2), { path: 'D:\\x\\copia.xlsx', format: 'xlsx' });
  assert.deepEqual(savedFormat('D:\\x\\v1.2', 1), { path: 'D:\\x\\v1.2.duckdb', format: 'duckdb' }, 'unknown extension: the selected type');
  assert.equal(extOf('C:\\a.b\\noext'), '');
  assert.equal(extOf('/tmp/x.SQLite'), 'sqlite');
  // a caixa de salvar na tela (pasta, nome, tipo marcado, formato, a copia do convertido com progresso, a frase final):
  // app.spec.js "Save: the folder..." e "a saved Access conversion..."; a copia segura: src/backend/tests.rs
  assert.equal(CATALOGS['pt-BR']['save.title'], 'Salvar como SQLite, DuckDB ou Excel (arquivos .mdb e .accdb não podem ser gravados)');
});

test('save dialog starts in the folder of the open file, else in the last folder used', () => {
  assert.equal(defaultSaveDir('D:\\dados\\DB4.accdb', 'E:\\outra'), 'D:\\dados');
  assert.equal(defaultSaveDir('/srv/db/x.sqlite', '/tmp'), '/srv/db');
  assert.equal(defaultSaveDir('', 'E:\\outra'), 'E:\\outra');
  assert.equal(defaultSaveDir(null, null), '');
});

// revisao 16/12: o mesmo arquivo (F5) pelo texto do caminho, como Python, Go e Zig
// PR 35: vale o sistema (Windows: sem caixa e / igual a \), nao o formato do caminho
test('the same file: a Windows path without case and with / as \\, any other path exact', () => {
  assert.deepEqual(
    [samePath('C:\\Dados\\A.db', 'c:/dados/a.db', true), samePath('\\\\srv\\x\\a.db', '//SRV/x/a.db', true), samePath('/d/A.db', '/d/a.db', true), samePath('C:\\d\\a.db', 'C:\\d\\b.db', true)],
    [true, true, true, false],
  );
  assert.deepEqual([samePath('C:\\Dados\\A.db', 'c:/dados/a.db', false), samePath('//SRV/x/a.db', '//srv/x/a.db', false), samePath('/d/a.db', '/d/a.db', false)], [false, false, true]);
});

test('paths split and join on Windows and Unix separators', () => {
  assert.equal(dirOf('C:\\a\\b\\c.duckdb'), 'C:\\a\\b');
  assert.equal(dirOf('c.duckdb'), '');
  assert.equal(baseName('C:\\a\\b\\c.duckdb'), 'c.duckdb');
  assert.equal(stem('C:\\a\\2026-07-14 DB4.accdb'), '2026-07-14 DB4');
  assert.equal(stem('noext'), 'noext');
  assert.equal(joinPath('C:\\a', 'x.csv'), 'C:\\a\\x.csv');
  assert.equal(joinPath('C:\\', 'x.csv'), 'C:\\x.csv');
  assert.equal(joinPath('/tmp', 'x.csv'), '/tmp/x.csv');
  assert.equal(joinPath('', 'x.csv'), 'x.csv');
});

test('suggested name never points at the open file and has no invalid characters', () => {
  assert.equal(suggestedName('2026-07-14 DB4', 'duckdb', 'D:\\d\\2026-07-14 DB4.accdb'), '2026-07-14 DB4.duckdb');
  // o nome sugerido e o proprio arquivo aberto: "<nome> (copia)" no idioma da tela
  const copy = (lang) => (name) => translator(lang)('save.copyName', { name });
  assert.equal(suggestedName('DB4', 'duckdb', 'D:\\d\\db4.DUCKDB', copy('pt-BR')), 'DB4 (cópia).duckdb');
  assert.equal(suggestedName('DB4', 'sqlite', 'D:\\d\\DB4.sqlite', copy('en')), 'DB4 (copy).sqlite');
  assert.equal(suggestedName('DB4', 'sqlite', 'D:\\d\\DB4.sqlite', copy('es')), 'DB4 (copia).sqlite');
  assert.equal(suggestedName('DB4', 'sqlite', 'D:\\d\\DB4.accdb', copy('pt-BR')), 'DB4.sqlite');
  assert.equal(suggestedName('a/b:c', 'csv', ''), 'a_b_c.csv');
  assert.equal(suggestedName('', 'xlsx', ''), 'export.xlsx');
});
