// NIVEL BASICO: Pesquisa de termos (aba Termos): acha, em todas as colunas das tabelas do escopo, as linhas com uma
// celula igual a um termo (valor inteiro) ou que contem um termo. A celula entra como texto (CAST para VARCHAR);
// maiusculas, acentos e espacos nas pontas nao contam ("acao" acha "ação", como a aba Dados; dono 16/12). Serve para
// qualquer banco e qualquer tabela. Em etapas (1.5.11, como o Python): cada etapa pesquisa so nas linhas que passaram
// pelas anteriores.
//
// NIVEL TECNICO: runs in the engine, on a connection of its own (a clone of the session one). The terms and the mode
// of each step go to temporary tables once; each table of the scope gets one query that counts its hits, with no
// table of its own (onda 4: one CREATE + COUNT + DROP per table before). The grid, the copy and the report run the
// same query of one table for its rows (all of them or only the marked ones). Temporary tables belong to the connection:
// the open file never changes.

use super::db_manager::{ColumnSchema, ROW_ID, all_columns, ident, is_number, keyed_rows, marked_in, row_id};
use duckdb::Connection;
use serde::{Deserialize, Serialize};
use serde_json::Value;
use std::collections::{HashMap, HashSet};

const TERMS: &str = "\"mdb2sql terms\""; // (step, ord, term): os termos de cada etapa na ordem colada (add_step)
const KEYS: &str = "\"mdb2sql keys\""; // (step, ord, key): chaves do valor inteiro de cada termo (texto e numero)
const MODE: &str = "\"mdb2sql mode\""; // (step, lines, whole, numbers, empty): as linhas de cada etapa e como ela compara
const RID: &str = "\"mdb2sql rid\"";

// NIVEL BASICO: Leituras de numero do TERMO (secoes 13 a e 20, regra frouxa: ha dados em formato EUA e BR/Europa), as
// mesmas do Python: ponto decimal com virgula de milhar (mdb2sql_n1) e virgula decimal com ponto de milhar (mdb2sql_n2),
// milhar so em grupos de exatamente 3 digitos. 1.234,5 e 1,234.5 = 1234.5; 1.234.567 = 1234567; 1,234 = 1234 ou 1.234;
// 216,0 = 216 (nunca 2160); 0,1 = 0.1 (nunca 1); 12,34,567 nao e numero. A leitura que nao cabe e NULL. mdb2sql_key = a
// chave 'n:' do valor (o numero escrito pelo DuckDB a partir do DOUBLE: 216, 216.0 e 216,0 dao "216.0")
const NUMBER_READINGS: &str = "CREATE OR REPLACE TEMP MACRO mdb2sql_n1(s) AS CASE \
     WHEN regexp_full_match(s, '[+-]?(?:[0-9]+|[0-9]{1,3}(?:,[0-9]{3})+)(?:[.][0-9]+)?') THEN replace(s, ',', '') END; \
   CREATE OR REPLACE TEMP MACRO mdb2sql_n2(s) AS CASE \
     WHEN regexp_full_match(s, '[+-]?(?:[0-9]+|[0-9]{1,3}(?:[.][0-9]{3})+)(?:,[0-9]+)?') \
     THEN replace(replace(s, '.', ''), ',', '.') END; \
   CREATE OR REPLACE TEMP MACRO mdb2sql_key(x) AS 'n:' || CAST(TRY_CAST(x AS DOUBLE) AS VARCHAR);";

// chaves dos termos da etapa: o texto e as leituras de numero (NULL, de termo que nao e numero, fica de fora)
fn term_keys(step: i64) -> String {
    let reading = |n: &str| format!("SELECT step, ord, mdb2sql_key({n}(trim(term))) AS key FROM {TERMS} WHERE step = {step} AND key IS NOT NULL");
    format!(
        "SELECT step, ord, 't:' || strip_accents(lower(trim(term))) AS key FROM {TERMS} WHERE step = {step} UNION ALL {} UNION ALL {}",
        reading("mdb2sql_n1"),
        reading("mdb2sql_n2")
    )
}

// NIVEL BASICO: Chaves de uma celula no valor inteiro: 't:' + o texto; com termo numerico, a coluna NUMERICA do schema
// tambem pelo valor. Coluna de texto e texto: nada de ler numero dentro da celula (secao 20; a leitura frouxa de virgula e
// ponto e so do termo)
// shortcut: the value goes through DOUBLE, so integers above 2^53 that differ only past that precision match the same
// term; compare them as text if such ids ever need it
fn cell_keys(column: &str, kind: &str, numbers: bool) -> String {
    let key = format!("'t:' || strip_accents(lower(trim(CAST({column} AS VARCHAR))))");
    if numbers && is_number(kind) {
        format!("[{key}, 'n:' || CAST(CAST({column} AS DOUBLE) AS VARCHAR)]")
    } else {
        format!("[{key}]")
    }
}

// NIVEL BASICO: Um termo achado numa tabela: posicao do termo na lista, tabela e quantas linhas
#[derive(Debug, PartialEq, Serialize)]
pub struct TermHit {
    pub ord: usize,
    pub table: String,
    pub count: i64,
}

// NIVEL BASICO: Linhas que nao sao termo (Preferencias da Pesquisa Avancada, secao 22): em branco e so com "-" (" - "
// tambem; "TAG-1" fica). Desligada, a linha e termo: o vazio acha celula vazia, "-" e um termo como os outros
#[derive(Clone, Copy, Debug, Default, Deserialize)]
pub struct Ignore {
    pub blank: bool,
    pub dash: bool,
}

// NIVEL BASICO: Uma etapa da pesquisa: as linhas da caixa, as Preferencias e o modo dela
#[derive(Clone, Debug, Deserialize)]
pub struct SearchStep {
    pub terms: Vec<String>,
    pub ignore: Ignore,
    pub whole: bool,
}

// NIVEL BASICO: As linhas marcadas de cada tabela (as identidades que a tela guarda, como na aba Dados: db_manager::row_id)
pub type Marks = HashMap<String, Vec<Value>>;

// NIVEL BASICO: As linhas achadas de uma tabela e a identidade de cada uma, na mesma ordem
#[derive(Debug, Serialize)]
pub struct TermRows {
    pub columns: Vec<ColumnSchema>,
    pub rows: Vec<Value>,
    pub ids: Vec<Value>,
}

// NIVEL BASICO: Os termos das linhas, como o Go (CleanTerms) e o Zig (parse): sem espacos nas pontas, sem as linhas
// de `ignore` e cada termo uma vez (maiusculas e minusculas Unicode iguais: "Tensão" = "TENSÃO"), com a posicao da
// linha na lista recebida (o `ord` dos acertos aponta a linha que a tela mandou)
pub fn clean(lines: &[String], ignore: Ignore) -> Vec<(usize, &str)> {
    let mut seen = HashSet::new();
    lines
        .iter()
        .map(|line| line.trim())
        .enumerate()
        .filter(|&(_, term)| !(ignore.blank && term.is_empty()) && !(ignore.dash && term == "-"))
        .filter(|&(_, term)| seen.insert(term.to_lowercase()))
        .collect()
}

// uma etapa da pesquisa gravada na conexao (MODE)
struct Mode {
    whole: bool,
    numbers: bool,
    empty: bool,
}

// as etapas, na ordem, e o catalogo das tabelas (o relatorio cria views com os mesmos nomes)
fn modes(conn: &Connection) -> Result<(String, Vec<Mode>), String> {
    let catalog = conn.query_row("SELECT current_database(), current_schema()", [], |r| {
        Ok(format!("{}.{}", ident(&r.get::<_, String>(0)?), ident(&r.get::<_, String>(1)?)))
    });
    let steps = conn
        .prepare(&format!("SELECT whole, numbers, empty FROM {MODE} ORDER BY step"))
        .and_then(|mut stmt| stmt.query_map([], |r| Ok(Mode { whole: r.get(0)?, numbers: r.get(1)?, empty: r.get(2)? }))?.collect());
    catalog.and_then(|catalog| Ok((catalog, steps?))).map_err(|e| e.to_string())
}

// NIVEL BASICO: WITH das linhas de `table` achadas pela pesquisa da conexao: base (as linhas com a identidade RID) e, de
// cada etapa, cell e hit (ord, rid), cada termo x linha achada uma vez. A etapa so le as linhas que a anterior achou; a
// ultima e `hit`, as de antes hit0, hit1... Vem com a identidade de uma linha de base para as marcas (a da aba Dados)
// NIVEL TECNICO: whole value unnests the cells of each row and hash-joins them with the terms (the time does not grow
// with the number of terms); contains joins the row text (cells joined by a line break, which a term never has) with
// every term
fn hit_cte(conn: &Connection, (catalog, steps): &(String, Vec<Mode>), table: &str, cols: &[(String, String)]) -> (String, String) {
    let source = format!("{catalog}.{}", ident(table));
    let names: Vec<String> = cols.iter().map(|(name, _)| name.clone()).collect();
    let id = row_id(conn, &source, &names);
    // identidade da linha so dentro deste comando: o rowid; sem ele (view, ou coluna propria chamada rowid), a ordem de
    // leitura, guardada (MATERIALIZED) para as duas leituras verem a mesma
    let (rid, kept, id) = if id == "rowid" { ("rowid", "", RID.to_string()) } else { ("row_number() OVER ()", "MATERIALIZED ", id) };
    let mut cte = format!("WITH base AS {kept}(SELECT {rid} AS {RID}, * FROM {source})");
    for (i, mode) in steps.iter().enumerate() {
        let (cell, on) = step_match(mode, cols);
        let (list, once) = if mode.whole { (KEYS, "DISTINCT ") } else { (TERMS, "") };
        let from = if i == 0 { String::new() } else { format!(" WHERE {RID} IN (SELECT rid FROM hit{})", i - 1) };
        let hit = if i + 1 == steps.len() { "hit".to_string() } else { format!("hit{i}") };
        cte += &format!(
            ", cell{i} AS (SELECT {RID} AS rid, {cell} FROM base{from}), \
             {hit} AS (SELECT {once}k.ord, c.rid FROM cell{i} c JOIN (SELECT * FROM {list} WHERE step = {i}) k ON {on})"
        );
    }
    (cte, id)
}

// o que uma etapa le de cada linha (cell) e quando um termo k a acha
fn step_match(mode: &Mode, cols: &[(String, String)]) -> (String, String) {
    if mode.whole {
        // sem termo numerico, so o texto (o custo de antes); com ele, as celulas numericas pelo valor e as de texto
        // tambem pelas leituras de numero delas
        let cells: Vec<String> = cols.iter().map(|(c, kind)| cell_keys(&ident(c), kind, mode.numbers)).collect();
        return (format!("unnest(flatten([{}])) AS cell", cells.join(", ")), "c.cell = k.key".to_string());
    }
    let text: Vec<String> = cols.iter().map(|(c, _)| format!("CAST({} AS VARCHAR)", ident(c))).collect();
    let joined = format!("strip_accents(lower(concat_ws(chr(10), {}))) AS cell", text.join(", "));
    let found = "strip_accents(lower(trim(k.term))) <> '' AND contains(c.cell, strip_accents(lower(trim(k.term))))";
    if !mode.empty {
        return (joined, found.to_string());
    }
    // o termo vazio acha as celulas vazias (como no valor inteiro), nunca todas as linhas
    let trimmed: Vec<String> = text.iter().map(|c| format!("trim({c})")).collect();
    (format!("{joined}, [{}] AS cells", trimmed.join(", ")), format!("CASE WHEN trim(k.term) = '' THEN list_contains(c.cells, '') ELSE {found} END"))
}

// NIVEL BASICO: Grava na conexao mais uma etapa da pesquisa, depois das que ja estao nela: as linhas da caixa, limpas por
// `clean` com `ignore`. whole: valor inteiro (a celula e o termo); senao contem. O ord dos termos segue o da etapa
// anterior, como numa lista so
pub fn add_step(conn: &Connection, lines: &[String], ignore: Ignore, whole: bool) -> Result<(), String> {
    let terms = clean(lines, ignore);
    let run = |sql: &str| conn.execute_batch(sql).map_err(|e| e.to_string());
    run(&format!(
        "{NUMBER_READINGS} CREATE TEMP TABLE IF NOT EXISTS {TERMS} (step INTEGER, ord INTEGER, term VARCHAR); \
         CREATE TEMP TABLE IF NOT EXISTS {KEYS} (step INTEGER, ord INTEGER, key VARCHAR); \
         CREATE TEMP TABLE IF NOT EXISTS {MODE} (step INTEGER, lines INTEGER, whole BOOLEAN, numbers BOOLEAN, empty BOOLEAN)"
    ))?;
    let (step, first): (i64, i64) = conn
        .query_row(&format!("SELECT count(*), coalesce(sum(lines), 0)::BIGINT FROM {MODE}"), [], |r| Ok((r.get(0)?, r.get(1)?)))
        .map_err(|e| e.to_string())?;
    run("BEGIN TRANSACTION")?;
    {
        let mut insert = conn.prepare(&format!("INSERT INTO {TERMS} VALUES (?, ?, ?)")).map_err(|e| e.to_string())?;
        // a linha em branco so chega aqui quando as Preferencias a mantem (secao 22): o termo vazio acha celula vazia
        for &(ord, term) in &terms {
            insert.execute(duckdb::params![step, first + ord as i64, term]).map_err(|e| e.to_string())?;
        }
    }
    run("COMMIT")?;
    // termo que so difere de um anterior pelos acentos e repetido ("AÇÃO" depois de "acao", como a tela conta): o motor
    // dobra os acentos com a mesma regra da comparacao (sem biblioteca de Unicode a mais no Rust). A chave dobrada vazia
    // (so marcas de acento) fica o proprio termo: nao e a linha em branco (PR 35, como o parseTerms da tela)
    let key = |t: &str| format!("coalesce(nullif(strip_accents(lower({t}.term)), ''), {t}.term)");
    run(&format!(
        "DELETE FROM {TERMS} t WHERE t.step = {step} AND EXISTS (SELECT 1 FROM {TERMS} o WHERE o.step = t.step AND o.ord < t.ord AND {} = {})",
        key("o"),
        key("t")
    ))?;
    // valor inteiro: chaves 't:' + o texto e, de termo ou celula que se le como numero, 'n:' + cada leitura dele
    let empty = terms.iter().any(|(_, term)| term.is_empty());
    run(&format!(
        "INSERT INTO {KEYS} {}; INSERT INTO {MODE} SELECT {step}, {}, {whole}, \
         {whole} AND (SELECT count(*) > 0 FROM {KEYS} WHERE step = {step} AND starts_with(key, 'n:')), {empty}",
        term_keys(step),
        lines.len()
    ))
}

// NIVEL BASICO: Pesquisa `terms` (a ultima etapa: add_step) nas tabelas `tables`, na ordem delas. Devolve cada termo x
// tabela com acerto; o que nao aparece nao foi encontrado. Termo de uma etapa anterior vem com 0 linhas: a contagem e da
// ultima. progress(feitas, total, tabela) roda antes de cada tabela e devolve Err para cancelar
pub fn search(
    conn: &Connection,
    terms: &[String],
    ignore: Ignore,
    whole: bool,
    tables: &[String],
    progress: &mut dyn FnMut(usize, usize, &str) -> Result<(), String>,
) -> Result<Vec<TermHit>, String> {
    add_step(conn, terms, ignore, whole)?;
    let steps = modes(conn)?;
    let earlier: String = (1..steps.1.len()).map(|i| format!(" UNION ALL SELECT DISTINCT ord, 0 FROM hit{}", i - 1)).collect();
    let columns = all_columns(conn)?;
    let mut hits = Vec::new();
    for (i, table) in tables.iter().enumerate() {
        progress(i, tables.len(), table)?;
        let Some(cols) = columns.get(table).filter(|cols| !cols.is_empty()) else {
            continue;
        };
        // cada linha conta uma vez, no primeiro termo que a achou (a tela e o relatorio mostram cada linha uma vez);
        // termo que so achou linhas ja contadas vem com 0 (foi encontrado)
        let sql = format!(
            "{} SELECT ord, count(*) FILTER (WHERE n = 1) FROM (SELECT ord, row_number() OVER (PARTITION BY rid ORDER BY ord) AS n \
             FROM hit) GROUP BY 1{earlier} ORDER BY 1",
            hit_cte(conn, &steps, table, cols).0
        );
        let found: Vec<(i64, i64)> = conn
            .prepare(&sql)
            .and_then(|mut stmt| stmt.query_map([], |row| Ok((row.get(0)?, row.get(1)?)))?.collect())
            .map_err(|e| format!("{table}: {e}"))?;
        hits.extend(found.into_iter().map(|(ord, count)| TermHit { ord: ord as usize, table: table.clone(), count }));
    }
    Ok(hits)
}

// colunas da tabela achada e o SELECT das linhas dela: so as colunas da tabela, com os titulos e os tipos dela; cada
// linha uma vez, na ordem do primeiro termo que a achou e depois na da tabela (secao 19 d). marked: so as linhas com estas
// identidades (nenhuma: todas as achadas); keyed: com a identidade de cada linha na coluna ROW_ID
fn hit_select(conn: &Connection, table: &str, marked: &[Value], keyed: bool) -> Result<(Vec<ColumnSchema>, String), String> {
    let steps = modes(conn)?;
    let cols = all_columns(conn)?.remove(table).ok_or_else(|| format!("Table not found: {table}"))?;
    let (cte, id) = hit_cte(conn, &steps, table, &cols);
    let key = if keyed { format!("{id} AS {}, ", ident(ROW_ID)) } else { String::new() };
    let only = if marked.is_empty() { String::new() } else { format!(" WHERE {}", marked_in(&id, marked)) };
    // nomes proprios nas colunas dos acertos: a identidade de uma view cita as colunas da tabela, que podem ser rid ou ord
    let select = format!(
        "{cte} SELECT {key}base.* EXCLUDE ({RID}) FROM (SELECT rid AS \"mdb2sql hit\", min(ord) AS \"mdb2sql ord\" FROM hit GROUP BY rid) \
         JOIN base ON base.{RID} = \"mdb2sql hit\"{only} ORDER BY \"mdb2sql ord\", \"mdb2sql hit\""
    );
    Ok((cols.into_iter().map(|(name, col_type)| ColumnSchema { name, col_type, null: "YES".to_string() }).collect(), select))
}

// NIVEL BASICO: Linhas achadas de uma tabela (grade da Pesquisa Avancada e Copiar as linhas encontradas): ate `limit`;
// com marcas em `marked`, so as marcadas
pub fn rows(conn: &Connection, table: &str, limit: usize, marked: &[Value]) -> Result<TermRows, String> {
    let (columns, select) = hit_select(conn, table, marked, true)?;
    let (rows, ids) = keyed_rows(conn, &select, &[], limit)?;
    Ok(TermRows { columns, rows, ids })
}

// NIVEL BASICO: As marcas que continuam depois de No resultado, Voltar, editar ou tirar uma etapa: as das linhas que ainda
// estao no resultado; a tabela que ficou sem nenhuma sai
pub fn kept_marks(conn: &Connection, tables: &[String], marks: &Marks) -> Result<Marks, String> {
    let mut kept = Marks::new();
    for table in tables {
        let Some(ids) = marks.get(table).filter(|ids| !ids.is_empty()) else { continue };
        let found: std::collections::HashSet<Value> = rows(conn, table, usize::MAX, ids)?.ids.into_iter().collect();
        let left: Vec<Value> = ids.iter().filter(|id| found.contains(id)).cloned().collect();
        if !left.is_empty() {
            kept.insert(table.clone(), left);
        }
    }
    Ok(kept)
}

// NIVEL BASICO: As tabelas do relatorio: todas as com acerto ou, com marcas em `marks`, so as que tem linha marcada
pub fn report_tables(tables: &[String], marks: &Marks) -> Vec<String> {
    tables.iter().filter(|table| marks.is_empty() || marks.contains_key(*table)).cloned().collect()
}

// NIVEL BASICO: Prepara o relatorio da ultima pesquisa: uma view temporaria por tabela com acerto, com o nome da tabela
// (aba do Excel, tabela do SQLite/DuckDB ou arquivo CSV), com as linhas achadas (com marcas em `marks`, so as marcadas) e
// so as colunas originais. Sem aba de resumo (secao 19 d). Devolve os nomes, na ordem das abas
// NIVEL TECNICO: temporary views come first in name lookup, so the writers of export.rs read them by plain name (the
// views read the tables by the catalog name)
pub fn report(conn: &Connection, tables: &[String], marks: &Marks) -> Result<Vec<String>, String> {
    let names = report_tables(tables, marks);
    let mut sql = String::new();
    for table in &names {
        let marked = marks.get(table).map_or(&[][..], Vec::as_slice);
        sql += &format!("CREATE OR REPLACE TEMP VIEW {} AS {};", ident(table), hit_select(conn, table, marked, false)?.1);
    }
    conn.execute_batch(&sql).map_err(|e| e.to_string())?;
    Ok(names)
}

// dono 16/12 ~14h58 (a caixa vazia no espacamento padrao): os 4 exemplos da caixa vazia e do "Como a pesquisa compara"
// (ui/src/grid.js TERM_EXAMPLES, os mesmos nas 4) no motor: cada termo acha as 2 celulas de "encontra" e nenhuma das
// 2 de "nao encontra"
#[cfg(test)]
mod tests {
    #[test]
    fn the_hint_examples_hold_in_the_engine() {
        let examples = [
            (true, "ABC-123", ["ABC-123", "abc-123"], ["ABC-1234", "AB"]),
            (true, "ação", ["Ação", "ACAO"], ["reação", "ações"]),
            (false, "ABC", ["ABC-123", "xabcx"], ["AB-C", "A BC"]),
            (false, "ação", ["Reação", "ACAO 1"], ["aça", "ações"]),
            (true, "U9A", ["U9A", "u9a"], ["U19A", "U9A1"]), // dono 17/12: 3 por modo
            (false, "U9", ["U9A", "XU9"], ["U19A", "U 9"]),
        ];
        for (whole, term, finds, misses) in examples {
            let conn = duckdb::Connection::open_in_memory().unwrap(); // uma pesquisa por conexao, como a tela
            // f: as celulas de "encontra", m: as de "nao encontra" (como o TestHintExamplesInTheEngine do Go): so f acha
            for (table, cells) in [("f", finds), ("m", misses)] {
                let rows: Vec<String> = cells.iter().map(|c| format!("('{c}')")).collect();
                conn.execute_batch(&format!("CREATE TABLE {table} (txt VARCHAR); INSERT INTO {table} VALUES {}", rows.join(", "))).unwrap();
            }
            let hits = super::search(&conn, &[term.to_string()], super::Ignore { blank: true, dash: true }, whole, &["f".to_string(), "m".to_string()], &mut |_, _, _| Ok(())).unwrap();
            assert_eq!(hits, [super::TermHit { ord: 0, table: "f".to_string(), count: 2 }], "{term} whole {whole}");
        }
    }

    // PR 35 (item C de 16/12 22h3x): uma linha so com uma marca de acento solta (U+0301) antes da linha em branco mantida:
    // as duas davam a mesma chave sem acentos ("") e o DELETE dos repetidos tirava a em branco; o termo vazio acha as 2
    // celulas vazias (Contem), o de acento nada
    #[test]
    fn a_lone_accent_line_keeps_the_blank_term() {
        let conn = duckdb::Connection::open_in_memory().unwrap();
        conn.execute_batch("CREATE TABLE t (txt VARCHAR); INSERT INTO t VALUES ('a'), (''), ('  ')").unwrap();
        let terms = ["\u{301}".to_string(), String::new()];
        let hits = super::search(&conn, &terms, super::Ignore { blank: false, dash: true }, false, &["t".to_string()], &mut |_, _, _| Ok(())).unwrap();
        assert_eq!(hits, [super::TermHit { ord: 1, table: "t".to_string(), count: 2 }]);
    }
}
