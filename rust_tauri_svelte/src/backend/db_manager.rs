// NIVEL BASICO: Gerenciador do banco aberto em Rust
// Abre .accdb/.mdb, .sqlite/.sqlite3/.db e .duckdb, lista tabelas, executa queries
//
// NIVEL TECNICO: every format ends up in one in-memory DuckDB connection: a DuckDB file is
// ATTACHed READ_ONLY as "src" (and made current with USE), Access tables are copied into the in-memory database and
// SQLite tables too, each one the first time something needs it (sqlite_io::SqliteFile). The rest of the app only sees
// DuckDB. Nothing the user does changes that copy: the SQL tab runs read commands only (see Probe).

use super::converted::{self, Converted};
use super::sqlite_io::{self, SqliteFile};
use super::access;
use super::export::all_tables;
use duckdb::types::ValueRef;
use duckdb::{Connection, Rows, ffi};
use serde::{Deserialize, Serialize};
use std::collections::HashMap;
use std::path::Path;
use std::sync::atomic::{AtomicU64, Ordering};
use std::sync::{Arc, Mutex, MutexGuard, PoisonError};
use std::time::Instant;

// NIVEL BASICO: Struct que representa schema de uma coluna
// NIVEL TECNICO: Serializable for JSON responses to frontend
#[derive(Debug, Serialize, Deserialize)]
pub struct ColumnSchema {
    pub name: String,
    #[serde(rename = "type")]
    pub col_type: String,
    pub null: String,
    pub key: i32, // a posicao da coluna na chave primaria (1, 2...; no DuckDB sempre 1); 0 = fora dela
}

// NIVEL BASICO: Resultado do SQL livre: colunas, linhas (ate o limite) e se havia mais linhas
#[derive(Debug, Serialize)]
pub struct SqlResult {
    pub columns: Vec<ColumnSchema>,
    pub rows: Vec<serde_json::Value>,
    pub truncated: bool,
    pub ms: u64, // quanto a consulta levou (a linha do Log)
}

// NIVEL BASICO: Tabela achada pela pesquisa em todas as tabelas e quantas linhas dela tem o termo
#[derive(Debug, PartialEq, Serialize)]
pub struct Found {
    pub table: String,
    pub count: i64,
}

// NIVEL BASICO: Formato do arquivo, decidido pela extensao
#[derive(Clone, Copy, Debug, PartialEq)]
pub enum Format {
    DuckDb,
    Sqlite,
    Access,
}

pub(crate) fn format_of(path: &Path) -> Option<Format> {
    let ext = path.extension()?.to_str()?.to_ascii_lowercase();
    match ext.as_str() {
        "duckdb" | "db" => Some(Format::DuckDb),
        "sqlite" | "sqlite3" => Some(Format::Sqlite),
        "mdb" | "accdb" => Some(Format::Access),
        _ => None,
    }
}

// identificador SQL entre aspas duplas, aspas internas dobradas
pub(crate) fn ident(name: &str) -> String {
    format!("\"{}\"", name.replace('"', "\"\""))
}

// NIVEL BASICO: Trava de um estado do app; um comando que entrou em panico com ela nao trava os outros (revisao das
// travas, onda 4): cada estado e trocado inteiro (banco aberto, convertido, resultado da pesquisa, configuracoes), a
// tabela do SQLite copiada pela metade e refeita na proxima copia (DROP IF EXISTS) e a transacao da aba SQL e desfeita
// tambem no panico (rolled_back): nada fica pela metade para quem pega a trava depois
pub(crate) fn lock<T>(mutex: &Mutex<T>) -> MutexGuard<'_, T> {
    mutex.lock().unwrap_or_else(PoisonError::into_inner)
}

// literal de texto SQL entre aspas simples
pub(crate) fn literal(text: &str) -> String {
    format!("'{}'", text.replace('\'', "''"))
}

// NIVEL BASICO: Filtro da grade (clique direito > "Filtrar por este valor"): coluna = valor exato
// `value` e o valor JSON que a grade recebeu (numero, texto, booleano ou null)
// a ordem da aba Dados escolhida no cabecalho (revisao 30/11): a tabela inteira, no motor
#[derive(Debug, Deserialize)]
pub struct Sort {
    pub column: String,
    pub desc: bool,
}

#[derive(Debug, Deserialize)]
pub struct Filter {
    pub column: String,
    pub value: serde_json::Value,
}

// NIVEL BASICO: Monta o WHERE dos filtros (somados com AND) e a lista de parametros
// NIVEL TECNICO: the column name is always quoted by ident() and the value always goes as a bound
// parameter, never into the SQL text; NULL becomes IS NULL. DuckDB casts the parameter to the column
// type, so the text the grid shows for DECIMAL, DATE, TIME and TIMESTAMP compares in the column type. A number with
// decimals goes as text too: as a DOUBLE, 0.1 is not the 0.1 of a FLOAT (the Single of Access).
// shortcut: TIMESTAMP WITH TIME ZONE is shown in UTC but the bound text is read in the session time
// zone; append the offset here when a table with that type needs the filter
pub(crate) fn where_clause(filters: &[Filter]) -> Result<(String, Vec<duckdb::types::Value>), String> {
    use duckdb::types::Value as P;
    use serde_json::Value as J;
    let mut terms = Vec::new();
    let mut params = Vec::new();
    for filter in filters {
        let column = ident(&filter.column);
        let param = match &filter.value {
            J::Null => {
                terms.push(format!("{column} IS NULL"));
                continue;
            }
            J::Bool(b) => P::Boolean(*b),
            J::String(s) => P::Text(s.clone()),
            J::Number(n) => match (n.as_i64(), n.as_u64(), n.as_f64()) {
                (Some(i), _, _) => P::BigInt(i),
                (_, Some(u), _) => P::UBigInt(u),
                (_, _, Some(_)) => P::Text(n.to_string()),
                _ => return Err(format!("Cannot filter {} by {n}", filter.column)),
            },
            other => return Err(format!("Cannot filter {} by {other}", filter.column)),
        };
        terms.push(format!("{column} = ?"));
        params.push(param);
    }
    let sql = if terms.is_empty() { String::new() } else { format!(" WHERE {}", terms.join(" AND ")) };
    Ok((sql, params))
}

// NIVEL BASICO: Pesquisa da aba Data na tabela inteira, no banco: a linha entra quando UMA celula tem todas as
// palavras (qualquer ordem, sem diferenciar maiusculas nem acentos). Devolve a condicao (sem WHERE) e os parametros.
// NIVEL TECNICO: every column is compared as text (CAST AS VARCHAR) after lower(strip_accents()); the words go as
// bound parameters folded the same way, so "tensao" finds "TENSÃO". NULL never matches. Empty search = None.
// columns = (nome, tipo): numbers, dates, times and booleans already print in lowercase without accents, so they skip
// the fold, and a word with a letter their text never has ("tension") skips those columns (same rows; the fold
// and the cast of every cell were most of the time of the all-tables search, tests.rs). No column left: FALSE
pub(crate) fn search_condition(columns: &[(String, String)], search: &str) -> Option<(String, Vec<duckdb::types::Value>)> {
    let words: Vec<&str> = search.split_whitespace().collect();
    if words.is_empty() || columns.is_empty() {
        return None;
    }
    // palavra com caractere ASCII que o texto do tipo nunca tem nao esta na celula; fora do ASCII a palavra ainda passa
    // pelo dobramento (fálse vira false): a coluna fica
    let fits = |chars: &str| words.iter().all(|w| w.chars().all(|c| !c.is_ascii() || chars.contains(c.to_ascii_lowercase())));
    let fold = |sql: &str| format!("lower(strip_accents({sql}))");
    let mut params = Vec::new();
    let cells: Vec<String> = columns
        .iter()
        .filter(|(_, kind)| printed_chars(kind).is_none_or(fits))
        .map(|(col, kind)| {
            let text = format!("CAST({} AS VARCHAR)", ident(col));
            let cell = if printed_chars(kind).is_some() { text } else { fold(&text) };
            let all: Vec<String> = words
                .iter()
                .map(|w| {
                    params.push(duckdb::types::Value::Text(w.to_string()));
                    format!("contains({cell}, {})", fold("?"))
                })
                .collect();
            format!("({})", all.join(" AND "))
        })
        .collect();
    if cells.is_empty() {
        return Some(("FALSE".to_string(), params));
    }
    Some((format!("({})", cells.join(" OR ")), params))
}

// NIVEL BASICO: Tipo numerico (inteiro, decimal, double): a pesquisa de termos por valor inteiro compara o valor
pub(crate) fn is_number(kind: &str) -> bool {
    let kind = kind.to_ascii_uppercase();
    let numbers = ["TINYINT", "SMALLINT", "INTEGER", "BIGINT", "HUGEINT", "UTINYINT", "USMALLINT", "UINTEGER", "UBIGINT", "UHUGEINT"];
    kind.starts_with("DECIMAL(") || ["FLOAT", "DOUBLE"].contains(&kind.as_str()) || numbers.contains(&kind.as_str())
}

// NIVEL BASICO: Os caracteres que o texto (CAST AS VARCHAR) de um tipo do DuckDB pode ter: numeros, datas, horas e
// booleanos so escrevem digitos, pontuacao e minusculas sem acento (-12, 1e+20, -inf, nan, 2024-01-02, 0001-01-01 (BC),
// infinity, 23:59:58.5, 10:00:00+00, true, false), entao lower(strip_accents()) nao muda nada neles. None: texto livre
fn printed_chars(kind: &str) -> Option<&'static str> {
    let kind = kind.to_ascii_uppercase();
    Some(match kind.as_str() {
        "TINYINT" | "SMALLINT" | "INTEGER" | "BIGINT" | "HUGEINT" | "UTINYINT" | "USMALLINT" | "UINTEGER" | "UBIGINT"
        | "UHUGEINT" => "0123456789-",
        "FLOAT" | "DOUBLE" => "0123456789-+.einfa",
        "DATE" => "0123456789- ()bcinfty",
        "TIME" => "0123456789:.",
        "BOOLEAN" => "truefals",
        decimal if decimal.starts_with("DECIMAL(") => "0123456789-.",
        timestamp if timestamp.starts_with("TIMESTAMP") => "0123456789-:. +()bcinfty",
        _ => return None,
    })
}

// filtros (AND) e pesquisa juntos num WHERE so
fn where_all(filters: &[Filter], columns: &[(String, String)], search: &str) -> Result<(String, Vec<duckdb::types::Value>), String> {
    let (mut sql, mut params) = where_clause(filters)?;
    if let Some((cond, more)) = search_condition(columns, search) {
        sql = if sql.is_empty() { format!(" WHERE {cond}") } else { format!("{sql} AND {cond}") };
        params.extend(more);
    }
    Ok((sql, params))
}

const MICROS_PER_DAY: i64 = 86_400_000_000;

// NIVEL BASICO: Dias desde 1970-01-01 viram "AAAA-MM-DD"
// NIVEL TECNICO: civil_from_days (Howard Hinnant), proleptic Gregorian, valid for negative days
pub(crate) fn format_date(days: i64) -> String {
    let z = days + 719_468;
    let era = z.div_euclid(146_097);
    let doe = z.rem_euclid(146_097);
    let yoe = (doe - doe / 1_460 + doe / 36_524 - doe / 146_096) / 365;
    let doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    let mp = (5 * doy + 2) / 153;
    let day = doy - (153 * mp + 2) / 5 + 1;
    let month = if mp < 10 { mp + 3 } else { mp - 9 };
    let year = yoe + era * 400 + i64::from(month <= 2);
    format!("{year:04}-{month:02}-{day:02}")
}

// NIVEL BASICO: Microssegundos desde a meia-noite viram "HH:MM:SS" (fracao so quando existe)
pub(crate) fn format_time(micros: i64) -> String {
    let secs = micros / 1_000_000;
    let text = format!("{:02}:{:02}:{:02}", secs / 3600, secs / 60 % 60, secs % 60);
    match micros % 1_000_000 {
        0 => text,
        frac => format!("{text}.{frac:06}").trim_end_matches('0').to_string(),
    }
}

// NIVEL BASICO: Microssegundos desde 1970-01-01 viram "AAAA-MM-DD HH:MM:SS"
pub(crate) fn format_timestamp(micros: i64) -> String {
    format!(
        "{} {}",
        format_date(micros.div_euclid(MICROS_PER_DAY)),
        format_time(micros.rem_euclid(MICROS_PER_DAY))
    )
}

// Number.MAX_SAFE_INTEGER do JavaScript
const JS_MAX_SAFE_INTEGER: u64 = (1 << 53) - 1;

// NIVEL BASICO: Valor do DuckDB vira JSON para a grade (e texto para CSV/SQLite)
// FLOAT (Single do Access): o numero mais curto do mesmo f32 (0.1), nao ele alargado para f64 (0.10000000149011612)
pub(crate) fn short_f64(f: f32) -> f64 {
    f.to_string().parse().unwrap_or(f.into())
}

// infinito e NaN nao existem em JSON (viravam NULL): o texto do DuckDB e do Python (inf, -inf, nan)
fn float_json(f: f64) -> serde_json::Value {
    if f.is_finite() { serde_json::json!(f) } else { f.to_string().to_lowercase().into() }
}

pub(crate) fn value_to_json(value: ValueRef) -> serde_json::Value {
    use serde_json::Value as J;
    match value {
        ValueRef::Null => J::Null,
        ValueRef::Boolean(b) => J::Bool(b),
        ValueRef::TinyInt(i) => i.into(),
        ValueRef::SmallInt(i) => i.into(),
        ValueRef::Int(i) => i.into(),
        // fora de +-(2^53 - 1) o Number do JavaScript perde digitos: vai como texto
        ValueRef::BigInt(i) if i.unsigned_abs() > JS_MAX_SAFE_INTEGER => J::String(i.to_string()),
        ValueRef::BigInt(i) => i.into(),
        ValueRef::UTinyInt(i) => i.into(),
        ValueRef::USmallInt(i) => i.into(),
        ValueRef::UInt(i) => i.into(),
        ValueRef::UBigInt(i) if i > JS_MAX_SAFE_INTEGER => J::String(i.to_string()),
        ValueRef::UBigInt(i) => i.into(),
        ValueRef::UHugeInt(i) => J::String(i.to_string()),
        ValueRef::Float(f) => float_json(short_f64(f)),
        ValueRef::Double(f) => float_json(f),
        ValueRef::Text(s) => J::String(String::from_utf8_lossy(s).to_string()),
        // texto: JavaScript perderia digitos de inteiros de 128 bits e decimais
        ValueRef::HugeInt(i) => J::String(i.to_string()),
        ValueRef::Decimal(d) => J::String(d.to_string()),
        // TIMESTAMP WITH TIME ZONE chega em UTC e e mostrado em UTC
        ValueRef::Timestamp(unit, v) => J::String(format_timestamp(unit.to_micros(v))),
        ValueRef::Date32(days) => J::String(format_date(days.into())),
        ValueRef::Time64(unit, v) => J::String(format_time(unit.to_micros(v))),
        ValueRef::Blob(b) => J::String(bytes_text(b)),
        // ENUM, lista, struct, mapa, union e intervalo
        other => J::String(nested_text(&other.to_owned())),
    }
}

// NIVEL BASICO: Binario como texto (grade, copia e CSV): o que e legivel fica como esta; o resto em hexadecimal, como no Go
fn bytes_text(bytes: &[u8]) -> String {
    match std::str::from_utf8(bytes) {
        Ok(text) if !text.contains(|c: char| c < ' ' && !matches!(c, '\t' | '\n' | '\r')) => text.to_string(),
        _ => bytes.iter().map(|b| format!("{b:02X}")).collect(),
    }
}

fn quoted(text: &str) -> String {
    format!("'{}'", text.replace('\\', "\\\\").replace('\'', "\\'"))
}

// A regra do DuckDB: vazio, NULL, espaco na ponta ou um dos sinais da propria escrita
fn quoted_if_needed(text: String) -> String {
    let edge = |c: Option<char>| c.is_none_or(|c| matches!(c, ' ' | '\t'..='\r'));
    let plain = !edge(text.chars().next())
        && !edge(text.chars().last())
        && !text.eq_ignore_ascii_case("null")
        && !text.contains(['"', '\'', '(', ')', ',', ':', '=', '[', '\\', ']', '{', '}']);
    if plain { text } else { quoted(&text) }
}

// NIVEL BASICO: Os tipos do DuckDB que nao sao um valor so, com o texto que o proprio DuckDB escreve: [1, 2], {'k': 1}, {1=a}
fn nested_text(value: &duckdb::types::Value) -> String {
    use duckdb::types::Value as V;
    let joined = |parts: Vec<String>| parts.join(", ");
    // um valor simples dentro de outro leva aspas quando se confundiria com a escrita da lista: ['a,b', '', 'NULL', NULL]
    let part = |v: &V| match v {
        V::Null | V::List(_) | V::Array(_) | V::Struct(_) | V::Map(_) | V::Union(_) => nested_text(v),
        single => quoted_if_needed(nested_text(single)),
    };
    match value {
        V::Null => "NULL".to_string(),
        V::Enum(text) => text.clone(),
        V::List(items) | V::Array(items) => format!("[{}]", joined(items.iter().map(part).collect())),
        V::Struct(fields) => format!("{{{}}}", joined(fields.iter().map(|(name, v)| format!("{}: {}", quoted(name), part(v))).collect())),
        V::Map(pairs) => format!("{{{}}}", joined(pairs.iter().map(|(k, v)| format!("{}={}", part(k), part(v))).collect())),
        V::Union(inner) => nested_text(inner),
        V::Geometry(bytes) => bytes_text(bytes),
        V::Interval { months, days, nanos } => {
            let units = [(months / 12, "year"), (months % 12, "month"), (*days, "day")];
            let mut parts: Vec<String> =
                units.iter().filter(|(n, _)| *n != 0).map(|(n, unit)| format!("{n} {unit}{}", if *n == 1 { "" } else { "s" })).collect();
            if *nanos != 0 || parts.is_empty() {
                parts.push(format!("{}{}", if *nanos < 0 { "-" } else { "" }, format_time((nanos / 1000).abs())));
            }
            parts.join(" ")
        }
        single => json_text(&value_to_json(ValueRef::from(single))),
    }
}

// texto de um valor como aparece na grade; NULL vira vazio
pub(crate) fn json_text(value: &serde_json::Value) -> String {
    match value {
        serde_json::Value::Null => String::new(),
        serde_json::Value::String(s) => s.clone(),
        other => other.to_string(),
    }
}

// NIVEL BASICO: Le ate `limit` linhas como objetos JSON; true no fim se ainda havia linhas
pub(crate) fn rows_to_json(
    rows: &mut Rows,
    names: &[String],
    limit: usize,
) -> Result<(Vec<serde_json::Value>, bool), String> {
    let mut results = Vec::new();
    while let Some(row) = rows.next().map_err(|e| format!("Failed to read row: {e}"))? {
        if results.len() == limit {
            return Ok((results, true));
        }
        let mut map = serde_json::Map::new();
        for (i, name) in names.iter().enumerate() {
            let value = row.get_ref(i).map_err(|e| format!("Failed to read value: {e}"))?;
            map.insert(name.clone(), value_to_json(value));
        }
        results.push(serde_json::Value::Object(map));
    }
    Ok((results, false))
}

// NIVEL BASICO: Etapa da abertura do Access, para a barra de status: ler o Access, gravar o SQLite (o SQLite aberto
// nao tem etapa: so lista as tabelas)
#[derive(Clone, Copy, Debug, PartialEq, Serialize)]
#[serde(rename_all = "lowercase")]
pub enum Step {
    Read,
    Convert,
}

// NIVEL BASICO: Resultado da abertura: por onde foi lido e o SQLite convertido (so Access)
pub struct Connected {
    pub source: String,
    pub converted: Option<Converted>,
}

// NIVEL BASICO: Conexao crua do mesmo banco, so para perguntar ao DuckDB o tipo de um comando sem roda-lo (aba SQL)
// NIVEL TECNICO: duckdb-rs keeps the statement type private, so the database is opened through the C API: the
// Connection of Engine does all the work and this one only prepares. Dropped after it, it closes the database handle
// (connections still alive, an export on its own thread, keep the instance until they finish).
struct Probe {
    db: ffi::duckdb_database,
    con: ffi::duckdb_connection,
}

// a conexao crua so e usada com o banco aberto travado (Mutex de DBManager)
unsafe impl Send for Probe {}

impl Drop for Probe {
    fn drop(&mut self) {
        unsafe {
            ffi::duckdb_disconnect(&mut self.con);
            ffi::duckdb_close(&mut self.db);
        }
    }
}

// comandos que a aba SQL roda: consulta (SELECT, WITH, VALUES, FROM, SHOW, DESCRIBE, SUMMARIZE e os PRAGMA de leitura,
// que o DuckDB reescreve como SELECT), EXPLAIN de uma consulta e MULTI (o PIVOT sem a lista de valores, como no Go e no
// Python: um CREATE ... AS PIVOT esbarra na transacao so de leitura, desfeita)
const EXPLAIN: ffi::duckdb_statement_type = ffi::duckdb_statement_type_DUCKDB_STATEMENT_TYPE_EXPLAIN;
const READ_STATEMENTS: [ffi::duckdb_statement_type; 3] =
    [ffi::duckdb_statement_type_DUCKDB_STATEMENT_TYPE_SELECT, EXPLAIN, ffi::duckdb_statement_type_DUCKDB_STATEMENT_TYPE_MULTI];

// o texto depois da palavra-chave (sem diferenciar maiusculas), se ele comeca com ela
fn keyword<'a>(text: &'a str, word: &str) -> Option<&'a str> {
    let rest = text.get(word.len()..)?;
    let whole = !rest.starts_with(|c: char| c.is_alphanumeric() || c == '_');
    (text[..word.len()].eq_ignore_ascii_case(word) && whole).then_some(rest)
}

// NIVEL BASICO: O comando que um EXPLAIN explica: o texto depois de EXPLAIN [ANALYZE | ANALYSE | (opcoes)]. None se o
// texto nao comeca assim ou se as opcoes tem algo alem de palavras e virgulas (a aba SQL recusa)
// NIVEL TECNICO: the C API gives the statement type but not the explained statement; DuckDB still classifies the
// text found here, the text only tells where it starts. Comments are refused by the caller (DuckDB nests /* */, so
// skipping them here could point at another statement than the one DuckDB runs)
fn explained(sql: &str) -> Option<&str> {
    let rest = keyword(sql.trim_start(), "EXPLAIN")?.trim_start();
    let rest = match keyword(rest, "ANALYZE").or_else(|| keyword(rest, "ANALYSE")) {
        Some(after) => after,
        None if rest.starts_with('(') => {
            let end = rest.find(')')?;
            let plain = rest[1..end].chars().all(|c| c.is_ascii_alphanumeric() || c == '_' || c == ',' || c.is_whitespace());
            plain.then(|| &rest[end + 1..])?
        }
        None => rest,
    };
    Some(rest.trim_start())
}

impl Probe {
    // NIVEL BASICO: true se todo comando de `sql` so le. EXPLAIN so de uma consulta, sozinho e sem comentario: EXPLAIN
    // ANALYZE roda o comando que explica, e um COPY ... TO gravaria um arquivo (a transacao so de leitura nao impede)
    fn reads_only(&self, sql: &str) -> Result<bool, String> {
        let kinds = self.statement_types(sql)?;
        if kinds.iter().any(|kind| !READ_STATEMENTS.contains(kind)) {
            return Ok(false);
        }
        if !kinds.contains(&EXPLAIN) {
            return Ok(true);
        }
        if kinds.len() != 1 || sql.contains("/*") || sql.contains("--") {
            return Ok(false);
        }
        match explained(sql) {
            // o de dentro que nao e um comando (EXPLAIN ANALYZE (FORMAT JSON) COPY ...) e recusado, como no Go e no Python
            Some(inner) if matches!(self.statement_types(inner), Ok(kinds) if kinds.len() == 1) => self.reads_only(inner),
            _ => Ok(false),
        }
    }

    fn run(&self, sql: &str) -> Result<(), String> {
        let text = std::ffi::CString::new(sql).map_err(|e| e.to_string())?;
        unsafe {
            let mut out: ffi::duckdb_result = std::mem::zeroed();
            let state = ffi::duckdb_query(self.con, text.as_ptr(), &mut out);
            ffi::duckdb_destroy_result(&mut out);
            if state == ffi::DuckDBSuccess { Ok(()) } else { Err(format!("Failed to run {sql}")) }
        }
    }

    // NIVEL BASICO: Tipo (do DuckDB) de cada comando de `sql`
    fn statement_types(&self, sql: &str) -> Result<Vec<ffi::duckdb_statement_type>, String> {
        self.prepared(sql, |statement| unsafe { ffi::duckdb_prepared_statement_type(statement) })
    }

    // NIVEL BASICO: Os nomes das colunas do resultado de `sql`, como ele os escreve (repetidos inclusive)
    fn column_names(&self, sql: &str) -> Result<Vec<String>, String> {
        let names = self.prepared(sql, |statement| unsafe {
            (0..ffi::duckdb_prepared_statement_column_count(statement))
                .map(|i| {
                    let name = ffi::duckdb_prepared_statement_column_name(statement, i);
                    let text = c_text(name);
                    ffi::duckdb_free(name.cast_mut().cast());
                    text
                })
                .collect()
        })?;
        Ok(names.into_iter().next_back().unwrap_or_default())
    }

    // NIVEL BASICO: O texto do ultimo comando de `sql` (o que a grade mostra), sem o ";" e os comentarios depois dele, para
    // caber numa subconsulta. O DuckDB diz qual ";" acaba um comando: um ")" no lugar dele e erro, e dentro de um texto, de
    // um nome entre aspas ou de um comentario nao e
    fn last_statement<'a>(&self, sql: &'a str) -> &'a str {
        let count = |text: &str| {
            let Ok(text) = std::ffi::CString::new(text) else { return 0 }; // 0: erro ou so comentario
            let mut extracted: ffi::duckdb_extracted_statements = std::ptr::null_mut();
            unsafe {
                let count = ffi::duckdb_extract_statements(self.con, text.as_ptr(), &mut extracted);
                ffi::duckdb_destroy_extracted(&mut extracted);
                count
            }
        };
        let mut end = sql.len();
        for (at, _) in sql.rmatch_indices(';') {
            if count(&format!("{}){}", &sql[..at], &sql[at + 1..])) > 0 {
                continue;
            }
            if count(&sql[at + 1..end]) > 0 {
                return &sql[at + 1..end];
            }
            end = at;
        }
        &sql[..end]
    }

    // NIVEL BASICO: O que `read` tira de cada comando de `sql`, preparado e nunca rodado. Err = o texto do DuckDB (erro de
    // sintaxe, tabela que nao existe), o mesmo que rodar o comando daria
    fn prepared<T>(&self, sql: &str, read: impl Fn(ffi::duckdb_prepared_statement) -> T) -> Result<Vec<T>, String> {
        let text = std::ffi::CString::new(sql).map_err(|e| e.to_string())?;
        unsafe {
            let mut extracted: ffi::duckdb_extracted_statements = std::ptr::null_mut();
            let count = ffi::duckdb_extract_statements(self.con, text.as_ptr(), &mut extracted);
            let mut found = Ok(Vec::new());
            if count == 0 {
                // so comentario ou vazio: sem erro e sem comando (o DuckDB diz isso ao rodar)
                let error = c_text(ffi::duckdb_extract_statements_error(extracted));
                if !error.is_empty() {
                    found = Err(error);
                }
            }
            for i in 0..count {
                let mut statement: ffi::duckdb_prepared_statement = std::ptr::null_mut();
                let prepared = ffi::duckdb_prepare_extracted_statement(self.con, extracted, i, &mut statement);
                if let Ok(list) = &mut found {
                    if prepared == ffi::DuckDBSuccess {
                        list.push(read(statement));
                    } else {
                        found = Err(c_text(ffi::duckdb_prepare_error(statement)));
                    }
                }
                ffi::duckdb_destroy_prepare(&mut statement);
            }
            ffi::duckdb_destroy_extracted(&mut extracted);
            found
        }
    }
}

// texto da API C do DuckDB; ponteiro nulo: vazio
fn c_text(text: *const std::os::raw::c_char) -> String {
    if text.is_null() { String::new() } else { unsafe { std::ffi::CStr::from_ptr(text) }.to_string_lossy().into_owned() }
}

// NIVEL BASICO: Motor da sessao: a conexao do DuckDB em memoria e a conexao crua que classifica os comandos
pub(crate) struct Engine {
    pub conn: Connection,
    probe: Probe, // depois de conn: fecha o banco por ultimo
}

// DuckDB em memoria sem baixar extensao da internet sozinho (o build bundled vem com autoinstall ligado)
fn new_duckdb() -> Result<Engine, String> {
    let fail = |what: &str| format!("Failed to start DuckDB: {what}");
    let probe = unsafe {
        let mut db: ffi::duckdb_database = std::ptr::null_mut();
        if ffi::duckdb_open(std::ptr::null(), &mut db) != ffi::DuckDBSuccess {
            return Err(fail("open"));
        }
        let mut con: ffi::duckdb_connection = std::ptr::null_mut();
        let connected = ffi::duckdb_connect(db, &mut con) == ffi::DuckDBSuccess;
        let probe = Probe { db, con };
        if !connected {
            return Err(fail("connect"));
        }
        probe
    };
    let conn = unsafe { Connection::open_from_raw(probe.db) }.map_err(|e| fail(&e.to_string()))?;
    conn.execute_batch("SET autoinstall_known_extensions = false; SET autoload_known_extensions = false;")
        .map_err(|e| format!("Failed to configure DuckDB: {e}"))?;
    Ok(Engine { conn, probe })
}

// NIVEL BASICO: Roda `f` numa transacao so de leitura, desfeita no fim: o que a aba SQL (e a exportacao do resultado
// dela) roda nunca muda o banco, a copia nem a memoria
// NIVEL TECNICO: the statement type already refuses every write; EXPLAIN ANALYZE is allowed and runs the statement
// it explains, so a write under it fails in the READ ONLY transaction
pub(crate) fn rolled_back<T>(conn: &Connection, f: impl FnOnce(&Connection) -> Result<T, String>) -> Result<T, String> {
    conn.execute_batch("BEGIN TRANSACTION READ ONLY").map_err(|e| e.to_string())?;
    let result = std::panic::catch_unwind(std::panic::AssertUnwindSafe(|| f(conn)));
    // ROLLBACK que falha deixa a conexao numa transacao (o proximo BEGIN falharia): vira o erro, depois do erro de `f`;
    // um panic em `f` tambem desfaz antes de seguir (a conexao do banco aberto nunca fica presa na transacao)
    let undone = conn.execute_batch("ROLLBACK").map_err(|e| e.to_string());
    result.unwrap_or_else(|panic| std::panic::resume_unwind(panic)).and_then(|value| undone.map(|()| value))
}

// NIVEL BASICO: Access -> SQLite temporario, uma vez: le com tipos (ODBC ou mdbtools) num DuckDB em memoria e
// grava o SQLite com os tipos declarados (mesmo gravador do Exportar > SQLite). Devolve o arquivo, o leitor e o
// proprio DuckDB, que vira o motor da sessao: o SQLite foi gravado dele (mesmos dados e tipos; teste com o .mdb e com
// large Access files) e reler o arquivo so custava tempo (sem conversao dupla). Em erro o temporario some.
// stopped: o Cancelar da abertura (decisao 5); a conversao para entre uma tabela e outra, na leitura e na gravacao, e
// o erro e so OPEN_CANCELLED (sem o prefixo do leitor)
fn convert_access(
    path: &str,
    reader: Option<&str>,
    progress: &mut dyn FnMut(Step, usize, usize, &str),
    stopped: &dyn Fn() -> bool,
) -> Result<(Converted, String, Engine), String> {
    let cancelled = |e: String| if stopped() { OPEN_CANCELLED.to_string() } else { e };
    let mut step = |step, d: usize, t: usize, i: &str| {
        if stopped() {
            return Err(String::new());
        }
        progress(step, d, t, i);
        Ok(())
    };
    let scratch = new_duckdb()?;
    let used = access::import(&scratch.conn, path, reader, &mut |d, t, i| step(Step::Read, d, t, i)).map_err(cancelled)?;
    let tables = all_tables(&scratch.conn)?;
    let name = Path::new(path).file_stem().map_or("access".into(), |s| s.to_string_lossy().into_owned());
    let file = converted::new_temp_path(&format!("{name}.sqlite"), Path::new(path).parent())?;
    // Wide::Text: o Access nao tem inteiro alem de 64 bits, e a abertura nunca para numa pergunta
    let written = sqlite_io::export(&scratch.conn, &tables, &file, Some(sqlite_io::Wide::Text), &mut |d, t, i| step(Step::Convert, d, t, i));
    if let Err(e) = written {
        // o erro da gravacao e o que o usuario precisa ver; um arquivo que nao saiu tem o prefixo deste processo: na
        // pasta temporaria, a saida do app (remove_own) ou a proxima abertura (clean_stale) o apaga
        let _ = std::fs::remove_file(&file);
        return Err(cancelled(format!("SQLite: {e}")));
    }
    Ok((Converted::new(file), used, scratch))
}

// NIVEL BASICO: Banco aberto: motor, caminho, catalogo onde estao as tabelas e, se for SQLite, o arquivo de onde as
// tabelas sao copiadas sob demanda
pub(crate) struct OpenDb {
    engine: Engine,
    path: String,
    catalog: &'static str,
    sqlite: Option<SqliteFile>,
}

// conexao propria do mesmo banco (para outra thread), com o catalogo do banco aberto como o corrente
fn clone_connection(open: &OpenDb) -> Result<Connection, String> {
    let conn = open.engine.conn.try_clone().map_err(|e| format!("Failed to clone connection: {e}"))?;
    conn.execute_batch(&format!("USE {}", ident(open.catalog)))
        .map_err(|e| format!("Failed to select database: {e}"))?;
    Ok(conn)
}

// SQLite: conta no proprio arquivo (nada e copiado para o DuckDB so para contar); os outros, no DuckDB da sessao
enum Counter {
    Sqlite(rusqlite::Connection),
    Duck(Connection),
}

// NIVEL BASICO: Contagem das linhas de cada tabela (coluna Linhas), pedida depois que a lista e a 1a tabela aparecem.
// Roda fora do lock do banco aberto, numa conexao propria; abrir outro banco ou fechar este a para
pub struct RowCount {
    tables: Vec<String>,
    counter: Counter,
    run: u64,
    current: Arc<AtomicU64>,
}

impl RowCount {
    // NIVEL BASICO: Linhas de cada tabela, na ordem da lista. Tabela que nao da para contar (ex.: view de um .duckdb que
    // le um arquivo que sumiu) fica sem numero (None): o arquivo abre do mesmo jeito e o erro aparece so ao abrir essa
    // tabela. None no lugar da lista: outro banco abriu ou este fechou no meio, e a contagem parou
    // shortcut: a COUNT(*) already running finishes its table before the stop is seen; interrupt it if one table ever
    // takes seconds
    pub fn run(&self) -> Option<Vec<Option<i64>>> {
        let mut rows = Vec::with_capacity(self.tables.len());
        for table in &self.tables {
            if self.current.load(Ordering::SeqCst) != self.run {
                return None;
            }
            let sql = format!("SELECT COUNT(*) FROM {}", ident(table));
            rows.push(match &self.counter {
                Counter::Sqlite(lite) => lite.query_row(&sql, [], |row| row.get(0)).ok(),
                Counter::Duck(conn) => conn.query_row(&sql, [], |row| row.get(0)).ok(),
            });
        }
        Some(rows)
    }
}

// coluna da identidade da linha nas consultas das grades com marcas (sai das linhas antes de irem para a tela)
pub(crate) const ROW_ID: &str = "mdb2sql id";

// NIVEL BASICO: Pagina da aba Dados: as linhas da pesquisa (ate o limite) e as linhas marcadas (todas, na ordem da
// tabela), cada lista com a identidade de cada linha na mesma ordem (`ids`, `marked_ids`)
#[derive(Debug, Serialize)]
pub struct TablePage {
    pub rows: Vec<serde_json::Value>,
    pub ids: Vec<serde_json::Value>,
    pub marked: Vec<serde_json::Value>,
    pub marked_ids: Vec<serde_json::Value>,
}

// NIVEL BASICO: Tem rowid do DuckDB? View nao tem; tabela com coluna propria chamada rowid tambem nao serve (o nome
// passa a ser o da coluna, que pode repetir). from = a tabela no SQL, ja entre aspas
fn has_rowid(conn: &Connection, from: &str, columns: &[String]) -> bool {
    !columns.iter().any(|c| c.eq_ignore_ascii_case("rowid")) && conn.prepare(&format!("SELECT rowid FROM {from} LIMIT 0")).is_ok()
}

// NIVEL BASICO: Identidade de uma linha (linhas marcadas, na aba Dados e na Pesquisa Avancada): o rowid do DuckDB, que nao
// muda enquanto o arquivo esta aberto; sem rowid, todos os valores da linha (linhas identicas contam como uma so)
pub(crate) fn row_id(conn: &Connection, from: &str, columns: &[String]) -> String {
    if has_rowid(conn, from, columns) {
        "rowid".to_string()
    } else {
        let all: Vec<String> = columns.iter().map(|c| ident(c)).collect();
        format!("md5(CAST(ROW({}) AS VARCHAR))", all.join(", "))
    }
}

// a condicao das linhas com estas identidades (ao menos uma), no proprio texto do SQL (uma view nao aceita parametro): o
// rowid e numero e o resumo dos valores vai como literal
pub(crate) fn marked_in(id: &str, marked: &[serde_json::Value]) -> String {
    let ids: Vec<String> = marked.iter().map(|v| v.as_i64().map_or_else(|| literal(&json_text(v)), |rowid| rowid.to_string())).collect();
    format!("{id} IN ({})", ids.join(", "))
}

// " WHERE ..." das marcadas na ordem da tabela: ORDER BY rowid, que uma tabela grande lida em paralelo nao garante sem
// ele; sem rowid (view), a ordem de leitura
fn marked_condition(id: &str, marked: &[serde_json::Value]) -> String {
    format!(" WHERE {}{}", marked_in(id, marked), if id == "rowid" { " ORDER BY rowid" } else { "" })
}

// " ORDER BY ..." da ordem do cabecalho da aba Dados, na grade e na exportacao dela: a tabela inteira por aquela coluna, NULL
// no fim e os empates na ordem da tabela (sem rowid, pela identidade `id`): as paginas nao repetem nem pulam linha
fn sorted_by(sort: &Sort, id: &str, names: &[String]) -> Result<String, String> {
    if !names.contains(&sort.column) {
        return Err(format!("column not found: {}", sort.column));
    }
    Ok(format!(" ORDER BY {} {} NULLS LAST, {id}", ident(&sort.column), if sort.desc { "DESC" } else { "ASC" }))
}

// NIVEL BASICO: Le ate `limit` linhas de uma consulta com a coluna ROW_ID na frente: as linhas sem ela e, na mesma ordem, a
// identidade de cada uma
pub(crate) fn keyed_rows(
    conn: &Connection,
    query: &str,
    params: &[duckdb::types::Value],
    limit: usize,
) -> Result<(Vec<serde_json::Value>, Vec<serde_json::Value>), String> {
    // o texto do motor: a interface poe "Erro ao carregar a tabela:" no idioma da tela (TA-D7)
    let mut stmt = conn.prepare(query).map_err(|e| e.to_string())?;
    // NIVEL TECNICO: duckdb-rs panics if column metadata is read before the
    // statement runs, so execute first and take the names from the result
    let mut rows = stmt.query(duckdb::params_from_iter(params)).map_err(|e| e.to_string())?;
    let mut names = rows.as_ref().map(|s| s.column_names()).unwrap_or_default();
    // a identidade e a 1a coluna: aqui com um nome que nenhuma coluna do arquivo pode ter, para uma "mdb2sql id" dele ficar
    let id = "\0id";
    if let Some(first) = names.first_mut() {
        *first = id.to_string();
    }
    let mut rows = rows_to_json(&mut rows, &names, limit)?.0;
    let ids = rows.iter_mut().map(|row| row.as_object_mut().and_then(|r| r.remove(id)).unwrap_or_default()).collect();
    Ok((rows, ids))
}

// NIVEL BASICO: Nomes de coluna sem repeticao, sem diferenciar maiusculas (as linhas da grade sao por nome, e o arquivo
// SQLite ou DuckDB recusa o repetido): a, a, A viram a, a_2, A_3
pub(crate) fn unique_names(names: Vec<String>) -> Vec<String> {
    let mut used = std::collections::HashSet::new();
    let unique = |name: String| {
        let mut candidates = std::iter::once(name.clone()).chain((2..).map(|n| format!("{name}_{n}")));
        candidates.find(|candidate| used.insert(candidate.to_lowercase())).unwrap_or_default() // a lista nao acaba
    };
    names.into_iter().map(unique).collect()
}

// NIVEL BASICO: Colunas (nome, tipo) de cada tabela do banco corrente, na ordem da tabela (uma consulta so, sem PRAGMA
// por tabela)
pub(crate) fn all_columns(conn: &Connection) -> Result<HashMap<String, Vec<(String, String)>>, String> {
    let failed = |e: duckdb::Error| format!("Failed to list columns: {e}");
    let mut columns: HashMap<String, Vec<(String, String)>> = HashMap::new();
    let mut stmt = conn
        .prepare(
            "SELECT table_name, column_name, data_type FROM information_schema.columns WHERE table_catalog = current_database() \
             AND table_schema = current_schema() ORDER BY ordinal_position",
        )
        .map_err(failed)?;
    let mut rows = stmt.query([]).map_err(failed)?;
    while let Some(row) = rows.next().map_err(failed)? {
        let column = (row.get(1).map_err(failed)?, row.get(2).map_err(failed)?);
        columns.entry(row.get(0).map_err(failed)?).or_default().push(column);
    }
    Ok(columns)
}

// as colunas do banco aberto no DuckDB, para o schema_select
const DUCK_COLUMNS: &str = "(SELECT table_name, column_name, data_type, is_nullable, column_index FROM duckdb_columns() \
     WHERE database_name = current_database() AND schema_name = current_schema())";

// as colunas de uma tabela como a tela as mostra, no mesmo formato e com a chave primaria
fn schema_rows(table: &str, columns: &[ColumnSchema]) -> Vec<String> {
    let row = |(i, c): (usize, &ColumnSchema)| {
        format!("({}, {}, {}, {}, {i}, {})", literal(table), literal(&c.name), literal(&c.col_type), c.null == "YES", c.key)
    };
    columns.iter().enumerate().map(row).collect()
}

// as do arquivo SQLite (SqliteFile::schema), tabela por tabela
fn file_rows(file: &SqliteFile) -> Vec<String> {
    // a view que nao se le (412) fica fora do esquema do banco, como no Python
    let readable = file.tables.iter().filter_map(|table| Some((table, file.schema(table).ok()?)));
    readable.flat_map(|(table, columns)| schema_rows(table, &columns)).collect()
}

// NIVEL BASICO: Esquema para exportar: da tabela (Coluna, Tipo, Aceita nulo) ou, sem tabela, do banco inteiro (com a
// coluna Tabela na frente). labels = titulos Tabela, Coluna, Tipo, Aceita nulo, os valores Sim e Nao no idioma da tela e, so
// quando a tela mostra a coluna, o titulo Chave primaria
fn schema_select(from: &str, table: Option<&str>, labels: &[String]) -> Result<String, String> {
    let [in_table, column, kind, nullable, yes, no, key @ ..] = labels else {
        return Err("Schema export needs 6 labels".to_string());
    };
    let first = if table.is_none() { format!("table_name AS {}, ", ident(in_table)) } else { String::new() };
    let last = key.first().map_or(String::new(), |title| format!(", nullif(pk, 0) AS {}", ident(title)));
    Ok(format!(
        "SELECT {first}column_name AS {}, data_type AS {}, CASE WHEN is_nullable THEN {} ELSE {} END AS {}{last} FROM {from} \
         ORDER BY table_name, column_index",
        ident(column),
        ident(kind),
        literal(yes),
        literal(no),
        ident(nullable)
    ))
}

// NIVEL BASICO: Manager de banco DuckDB com conexao thread-safe
// NIVEL TECNICO: Mutex ensures safe concurrent access from Tauri commands
pub struct DBManager {
    pub(crate) open: Mutex<Option<OpenDb>>,
    // sobe a cada abertura que deu certo e ao fechar: a contagem de linhas do banco anterior ve o numero mudar e para
    opened: Arc<AtomicU64>,
    // o Cancelar da abertura (barra de baixo): a conversao do Access em andamento para na proxima tabela. A tela numera
    // cada abertura (opening) e o Cancelar leva o numero da que ele cancela (cancel_open): o que chega antes de a
    // abertura comecar nao se perde, e o que chega depois de ela acabar nao cancela a seguinte
    pub cancel_open: AtomicU64,
    pub opening: AtomicU64,
}

// o erro da abertura cancelada: a interface mostra o aviso "Abertura cancelada: <arquivo>"
pub const OPEN_CANCELLED: &str = "[[err.openCancelled]]";

impl DBManager {
    // NIVEL BASICO: Cria novo DBManager sem conectar
    pub fn new() -> Self {
        DBManager {
            open: Mutex::new(None),
            opened: Arc::new(AtomicU64::new(0)),
            cancel_open: AtomicU64::new(0),
            opening: AtomicU64::new(1),
        }
    }

    // NIVEL BASICO: Valida caminho do banco de dados
    // NIVEL TECNICO: Prevents path traversal and validates file extension
    pub(crate) fn validate_database_path(&self, db_path: &str) -> Result<String, String> {
        // [[chave]]: a interface troca pela frase do catalogo do idioma escolhido. Arquivo que nao existe (ou pasta, ou
        // caminho relativo: nunca resolvido contra a pasta do exe): so "Arquivo nao encontrado: {caminho}", sem o texto
        // do sistema (BRIEF secao 14)
        let not_found = || format!("[[err.badPath]] {db_path}");
        if !Path::new(db_path).is_absolute() {
            return Err(not_found());
        }
        let abs_path = Path::new(db_path).canonicalize().map_err(|_| not_found())?;
        if !abs_path.is_file() {
            return Err(not_found());
        }
        if format_of(&abs_path).is_none() {
            let ext = abs_path.extension().and_then(|s| s.to_str()).unwrap_or("");
            return Err(format!("[[err.unsupported]] .{ext}"));
        }

        // canonicalize no Windows devolve \\?\C:\...; o driver ODBC e o mdbtools nao entendem esse prefixo
        let text = abs_path.to_string_lossy().to_string();
        Ok(text.strip_prefix(r"\\?\").map(str::to_string).unwrap_or(text))
    }

    // NIVEL BASICO: Abre o banco; devolve por qual caminho ele foi lido e, para Access, o SQLite convertido
    // Leitor do Access: MDB2SQL_ACCESS_READER (odbc|mdbtools) ou automatico. Se falhar, o banco aberto antes
    // continua aberto.
    pub fn connect(&self, db_path: &str, progress: &mut dyn FnMut(Step, usize, usize, &str)) -> Result<Connected, String> {
        let forced = std::env::var("MDB2SQL_ACCESS_READER").ok();
        self.connect_with(db_path, forced.as_deref(), progress)
    }

    // NIVEL BASICO: connect com o leitor do Access escolhido (testes forcam o mdbtools sem mexer no ambiente)
    // NIVEL TECNICO: Access is read once into a scratch DuckDB (typed) and written once to a SQLite file; the session
    // keeps reading that DuckDB. A SQLite file only lists its tables here. progress(step, done, total, table) runs per
    // table of the Access.
    pub fn connect_with(
        &self,
        db_path: &str,
        reader: Option<&str>,
        progress: &mut dyn FnMut(Step, usize, usize, &str),
    ) -> Result<Connected, String> {
        let path = self.validate_database_path(db_path)?;
        // o Cancelar vale para esta abertura inteira, em qualquer formato; o pedido de uma abertura anterior nao
        let cancelled = || self.cancel_open.load(Ordering::SeqCst) == self.opening.load(Ordering::SeqCst);

        let mut format = format_of(Path::new(&path)).expect("validated extension");
        // .db tambem e extensao comum de SQLite: decide pelo cabecalho do arquivo
        if format == Format::DuckDb && sqlite_io::is_sqlite_file(Path::new(&path)) {
            format = Format::Sqlite;
        }
        let mut converted = None;
        // um motor DuckDB por abertura: o do Access e o da conversao (convert_access), nenhum criado a toa
        let (engine, source, catalog, sqlite) = match format {
            Format::DuckDb => {
                let engine = new_duckdb()?;
                // DuckDB nao entende "?access_mode=..." no caminho (isso e DSN do go-duckdb); read-only vai no ATTACH
                engine
                    .conn
                    .execute_batch(&format!("ATTACH {} AS src (READ_ONLY); USE src;", literal(&path)))
                    .map_err(|e| e.to_string())?;
                engine.probe.run("USE src")?; // USE vale por conexao: a que classifica ve as mesmas tabelas
                (engine, "DuckDB".to_string(), "src", None)
            }
            // so a lista: cada tabela vai para o DuckDB quando alguem precisa dela (load)
            Format::Sqlite => (new_duckdb()?, "SQLite".to_string(), "memory", Some(SqliteFile::open(Path::new(&path))?)),
            Format::Access => {
                let (lite, used, engine) = convert_access(&path, reader, progress, &cancelled)?;
                converted = Some(lite);
                // so o leitor: a tela diz "Aberto via {leitor}, convertido para SQLite", como nas outras 3 (dono 05/12)
                (engine, used.to_string(), "memory", None)
            }
        };
        // Cancelar que chegou depois da ultima tabela, ou abrindo SQLite/DuckDB: nada troca, o banco de antes fica (o
        // SQLite convertido desta abertura some com o Drop)
        if cancelled() {
            return Err(OPEN_CANCELLED.to_string());
        }
        let mut open = lock(&self.open);
        *open = Some(OpenDb { engine, path, catalog, sqlite });
        self.opened.fetch_add(1, Ordering::SeqCst);
        Ok(Connected { source, converted })
    }

    // NIVEL BASICO: Fecha o banco aberto (o SQLite convertido e cuidado por quem chamou)
    pub fn close(&self) {
        let mut open = lock(&self.open);
        *open = None;
        self.opened.fetch_add(1, Ordering::SeqCst);
    }

    // NIVEL BASICO: Copia do SQLite aberto para o DuckDB a tabela `only` (com None, todas) que ainda falta; nos outros
    // formatos nao ha nada a copiar
    fn load(&self, only: Option<&str>, skip_unreadable: bool, progress: &mut dyn FnMut(usize, usize, &str) -> Result<(), String>) -> Result<(), String> {
        match lock(&self.open).as_mut() {
            Some(OpenDb { engine, sqlite: Some(file), .. }) => file.load(&engine.conn, only, skip_unreadable, progress),
            _ => Ok(()),
        }
    }

    fn with_open<T>(&self, f: impl FnOnce(&OpenDb) -> Result<T, String>) -> Result<T, String> {
        match lock(&self.open).as_ref() {
            None => Err("[[err.noDatabase]]".to_string()),
            Some(open) => f(open),
        }
    }

    fn with_conn<T>(&self, f: impl FnOnce(&Connection) -> Result<T, String>) -> Result<T, String> {
        self.with_open(|open| f(&open.engine.conn))
    }

    // NIVEL BASICO: Caminho do banco aberto (pasta padrao dos dialogos de salvar)
    pub fn current_path(&self) -> Option<String> {
        lock(&self.open).as_ref().map(|open| open.path.clone())
    }

    // a conexao da exportacao com o banco inteiro, para os testes
    #[cfg(test)]
    pub fn export_connection(&self, progress: &mut dyn FnMut(usize, usize, &str) -> Result<(), String>) -> Result<Connection, String> {
        self.export_connection_only(None, false, progress)
    }

    // NIVEL BASICO: Conexao propria para a exportacao (e a pesquisa de termos) rodar em outra thread sem travar a grade; o
    // SQLite aberto copia antes a tabela `only` (com None, todas as que faltam). A Pesquisa Avancada e a exportacao do SQL, da
    // busca e do esquema passam pela view que nao se le (skip_unreadable). progress(feitas, faltando, tabela) roda durante
    // essa copia e devolve Err para cancelar
    // NIVEL TECNICO: same database instance; USE makes the source tables resolve unqualified
    pub fn export_connection_only(
        &self,
        only: Option<&str>,
        skip_unreadable: bool,
        progress: &mut dyn FnMut(usize, usize, &str) -> Result<(), String>,
    ) -> Result<Connection, String> {
        self.load(only, skip_unreadable, progress)?;
        self.with_open(clone_connection)
    }

    // NIVEL BASICO: Retorna lista de nomes de tabelas no banco atual (do SQLite: todas, copiadas ou nao)
    pub fn list_tables(&self) -> Result<Vec<String>, String> {
        self.with_open(|open| match &open.sqlite {
            Some(file) => Ok(file.tables.clone()),
            None => list_tables(&open.engine.conn),
        })
    }

    // NIVEL BASICO: Contagem das linhas de cada tabela da lista (coluna Linhas, como no Zig), para rodar depois e fora
    // deste lock (RowCount::run)
    pub fn row_count(&self) -> Result<RowCount, String> {
        let guard = lock(&self.open);
        let open = guard.as_ref().ok_or("[[err.noDatabase]]")?;
        let (tables, counter) = match &open.sqlite {
            Some(file) => (file.tables.clone(), Counter::Sqlite(sqlite_io::open_read_only(Path::new(&open.path))?)),
            None => (list_tables(&open.engine.conn)?, Counter::Duck(clone_connection(open)?)),
        };
        Ok(RowCount { tables, counter, run: self.opened.load(Ordering::SeqCst), current: Arc::clone(&self.opened) })
    }

    #[cfg(test)] // as linhas de `tables`, na hora (o app usa row_count)
    pub fn table_rows(&self, tables: &[String]) -> Result<Vec<Option<i64>>, String> {
        let mut count = self.row_count()?;
        count.tables = tables.to_vec();
        count.run().ok_or_else(|| "stopped".to_string())
    }

    // NIVEL BASICO: Valida se tableName existe no banco
    // NIVEL TECNICO: Prevents SQL injection by checking against known tables
    fn validate_table_name(&self, table_name: &str) -> Result<(), String> {
        let tables = self.list_tables()?;
        if tables.iter().any(|t| t == table_name) {
            Ok(())
        } else {
            Err(format!("Table not found: {}", table_name))
        }
    }

    // nomes e tipos das colunas na ordem da tabela (a pesquisa olha todas)
    fn columns(&self, table_name: &str) -> Result<Vec<(String, String)>, String> {
        Ok(self.get_table_schema(table_name)?.into_iter().map(|c| (c.name, c.col_type)).collect())
    }

    // NIVEL BASICO: Retorna schema (colunas e tipos) de uma tabela. Toda consulta de uma tabela passa por aqui antes
    // (columns): a tabela do SQLite e copiada para o DuckDB na primeira vez
    pub fn get_table_schema(&self, table_name: &str) -> Result<Vec<ColumnSchema>, String> {
        self.validate_table_name(table_name)?;
        self.load(Some(table_name), false, &mut |_, _, _| Ok(()))?;
        self.with_conn(|conn| table_info(conn, table_name))
    }

    // NIVEL BASICO: Schema que a tela mostra: do SQLite (e do Access convertido), o tipo e o NOT NULL do arquivo, como no C++
    pub fn shown_schema(&self, table_name: &str) -> Result<Vec<ColumnSchema>, String> {
        self.validate_table_name(table_name)?;
        match self.with_open(|open| open.sqlite.as_ref().map(|file| file.schema(table_name)).transpose())? {
            Some(schema) => Ok(schema),
            None => self.get_table_schema(table_name),
        }
    }

    // NIVEL BASICO: O mesmo schema para exportar (schema_select), de uma tabela ou do banco
    pub fn schema_select(&self, table: Option<&str>, labels: &[String]) -> Result<String, String> {
        let rows = match table {
            Some(table) => schema_rows(table, &self.shown_schema(table)?),
            None => self.with_open(|open| Ok(open.sqlite.as_ref().map_or(Vec::new(), file_rows)))?,
        };
        let from = if rows.is_empty() {
            DUCK_COLUMNS.to_string()
        } else {
            format!("(VALUES {}) AS f(table_name, column_name, data_type, is_nullable, column_index, pk)", rows.join(", "))
        };
        schema_select(&from, table, labels)
    }

    // NIVEL BASICO: Pagina da aba Dados: ate `limit` linhas a partir da `offset` (paginas ◀ ▶) que passam pelos filtros e
    // pela pesquisa (no WHERE da
    // consulta: acham linhas na tabela inteira, alem das carregadas) e, a parte, todas as linhas marcadas (`marked` =
    // identidades que a tela guarda), na ordem da tabela, qualquer que seja a pesquisa
    pub fn table_page(
        &self,
        table_name: &str,
        limit: i32,
        offset: i64,
        filters: &[Filter],
        search: &str,
        marked: &[serde_json::Value],
        sort: Option<&Sort>,
    ) -> Result<TablePage, String> {
        self.validate_table_name(table_name)?;
        let columns = self.columns(table_name)?;
        let (filter_sql, params) = where_all(filters, &columns, search)?;
        let names: Vec<String> = columns.into_iter().map(|(name, _)| name).collect();
        self.with_conn(|conn| {
            let id = row_id(conn, &ident(table_name), &names);
            let select = format!("SELECT {id} AS {}, * FROM {}", ident(ROW_ID), ident(table_name));
            // a ordem da tabela em toda pagina (ORDER BY rowid; sem rowid, a ordem de leitura) ou a do cabecalho
            let order = match sort {
                Some(s) => sorted_by(s, &id, &names)?,
                None if id == "rowid" => " ORDER BY rowid".to_string(),
                None => String::new(),
            };
            let page = format!("{select}{filter_sql}{order} LIMIT {limit} OFFSET {offset}");
            let (rows, ids) = keyed_rows(conn, &page, &params, usize::MAX)?;
            let (marked, marked_ids) = if marked.is_empty() {
                (Vec::new(), Vec::new())
            } else {
                keyed_rows(conn, &format!("{select}{}", marked_condition(&id, marked)), &[], usize::MAX)?
            };
            Ok(TablePage { rows, ids, marked, marked_ids })
        })
    }

    #[cfg(test)] // so as linhas da pagina
    pub fn query_table(&self, table_name: &str, limit: i32, filters: &[Filter], search: &str) -> Result<Vec<serde_json::Value>, String> {
        Ok(self.table_page(table_name, limit, 0, filters, search, &[], None)?.rows)
    }

    // NIVEL BASICO: SQL da aba SQL (e da exportacao do resultado dele): algum comando que nao e de leitura recusa tudo
    // antes de rodar ([[err.sqlReadOnly]])
    // NIVEL TECNICO: DuckDB itself says what each statement is (Probe::statement_types), never the text
    pub fn check_read_only(&self, sql: &str) -> Result<(), String> {
        self.load(None, true, &mut |_, _, _| Ok(()))?; // o SQL pode citar qualquer tabela: todas copiadas antes de classificar e rodar
        self.with_open(|open| match open.engine.probe.reads_only(sql)? {
            true => Ok(()),
            false => Err("[[err.sqlReadOnly]]".to_string()),
        })
    }

    // NIVEL BASICO: O resultado do SQL (ja conferido: check_read_only) como consulta de uma tabela nova, com os nomes de
    // coluna da grade
    // NIVEL TECNICO: inside the parentheses only a query parses, so nothing here can write (EXPLAIN and PRAGMA give the
    // parser error); the line break ends a last "--" comment
    pub fn sql_select(&self, sql: &str) -> Result<String, String> {
        self.with_open(|open| {
            let last = open.engine.probe.last_statement(sql);
            let names = open.engine.probe.column_names(last)?;
            let unique = unique_names(names.clone());
            // sem repetida, os nomes do proprio SQL
            let list = if unique == names { String::new() } else { format!("({})", unique.iter().map(|name| ident(name)).collect::<Vec<_>>().join(", ")) };
            Ok(format!("SELECT * FROM ({last}\n) AS mdb2sql_q{list}"))
        })
    }

    // NIVEL BASICO: SQL da aba SQL: so comandos de leitura, ate `limit` linhas; numa conexao propria, sem segurar a trava do
    // banco aberto: abrir uma tabela nao espera um SQL demorado
    pub fn run_sql(&self, sql: &str, limit: usize) -> Result<SqlResult, String> {
        self.check_read_only(sql)?;
        rolled_back(&self.with_open(clone_connection)?, |conn| {
            let start = Instant::now(); // so a consulta: a copia das tabelas do SQLite, na primeira vez, ja passou
            let mut stmt = conn.prepare(sql).map_err(|e| e.to_string())?;
            let mut rows = stmt.query([]).map_err(|e| e.to_string())?;
            let (names, columns) = match rows.as_ref() {
                Some(s) => {
                    let names = unique_names(s.column_names());
                    let columns = (0..names.len())
                        .map(|i| ColumnSchema {
                            name: names[i].clone(),
                            col_type: format!("{:?}", s.column_type(i)),
                            null: "YES".to_string(),
                            key: 0,
                        })
                        .collect();
                    (names, columns)
                }
                None => (Vec::new(), Vec::new()),
            };
            let (rows, truncated) = rows_to_json(&mut rows, &names, limit)?;
            Ok(SqlResult { columns, rows, truncated, ms: start.elapsed().as_millis() as u64 })
        })
    }

    // NIVEL BASICO: Pesquisa da aba Data em "Todas as tabelas": as tabelas (na ordem da lista) com linhas que tem o termo
    // e quantas. A mesma regra da pesquisa de uma tabela (search_condition), em todas as colunas: abrir a tabela achada
    // com a mesma pesquisa mostra o mesmo numero.
    // NIVEL TECNICO: the columns of every table come from one information_schema query (no PRAGMA per table), then
    // one COUNT per table. The time is the CAST and lower(strip_accents()) of every cell (measured in tests.rs)
    // stop() true (outra pesquisa comecou) ou outro banco aberto: para antes da proxima tabela com [[err.searchCancelled]]
    // (onda 4) a trava do banco aberto so ate a conexao propria: abrir uma tabela nao espera a varredura
    pub fn search_tables(&self, search: &str, stop: &dyn Fn() -> bool) -> Result<Vec<Found>, String> {
        // a copia das tabelas que faltam tambem para no Cancelar (entre uma tabela e outra)
        self.load(None, true, &mut |_, _, _| if stop() { Err("[[err.searchCancelled]]".to_string()) } else { Ok(()) })?;
        let run = self.opened.load(Ordering::SeqCst);
        let conn = self.with_open(clone_connection)?;
        let columns = all_columns(&conn)?;
        let mut found = Vec::new();
        for table in list_tables(&conn)? {
            if stop() || self.opened.load(Ordering::SeqCst) != run {
                return Err("[[err.searchCancelled]]".to_string());
            }
            let Some((cond, params)) = columns.get(&table).and_then(|cols| search_condition(cols, search)) else {
                continue;
            };
            let query = format!("SELECT COUNT(*) FROM {} WHERE {cond}", ident(&table));
            let count: i64 = conn
                .query_row(&query, duckdb::params_from_iter(params), |row| row.get(0))
                .map_err(|e| format!("[[err.countRows]] {table}: {e}"))?;
            if count > 0 {
                found.push(Found { table, count });
            }
        }
        Ok(found)
    }

    // NIVEL BASICO: WHERE das linhas da tabela que a grade achou (filtros e pesquisa, a mesma regra da grade e da
    // contagem), para exportar so elas
    pub fn rows_where(&self, table_name: &str, filters: &[Filter], search: &str) -> Result<(String, Vec<duckdb::types::Value>), String> {
        self.validate_table_name(table_name)?;
        where_all(filters, &self.columns(table_name)?, search)
    }

    // NIVEL BASICO: A ordem do cabecalho da aba Dados, para exportar a tabela (ou as linhas de rows_where) como a grade a mostra
    pub fn grid_order(&self, table_name: &str, sort: &Sort) -> Result<String, String> {
        let names: Vec<String> = self.columns(table_name)?.into_iter().map(|(name, _)| name).collect();
        self.with_conn(|conn| sorted_by(sort, &row_id(conn, &ident(table_name), &names), &names))
    }

    // NIVEL BASICO: WHERE das linhas marcadas da tabela (as identidades que a tela guarda), para exportar so elas
    pub fn marked_where(&self, table_name: &str, marked: &[serde_json::Value]) -> Result<(String, Vec<duckdb::types::Value>), String> {
        self.validate_table_name(table_name)?;
        let names: Vec<String> = self.columns(table_name)?.into_iter().map(|(name, _)| name).collect();
        if marked.is_empty() {
            return Err("No marked rows".to_string());
        }
        self.with_conn(|conn| Ok((marked_condition(&row_id(conn, &ident(table_name), &names), marked), Vec::new())))
    }

    // NIVEL BASICO: Retorna numero de linhas da tabela que passam pelos filtros e pela pesquisa (sem nada: todas)
    pub fn get_row_count(&self, table_name: &str, filters: &[Filter], search: &str) -> Result<i64, String> {
        self.validate_table_name(table_name)?;
        let (filter_sql, params) = where_all(filters, &self.columns(table_name)?, search)?;
        self.with_conn(|conn| {
            let query = format!("SELECT COUNT(*) FROM {}{}", ident(table_name), filter_sql);
            conn.query_row(&query, duckdb::params_from_iter(params), |row| row.get(0))
                .map_err(|e| format!("Failed to count rows: {}", e))
        })
    }
}

// NIVEL BASICO: Colunas (nome, tipo, aceita nulo, chave primaria) de uma tabela ou view da conexao
pub(crate) fn table_info(conn: &Connection, table: &str) -> Result<Vec<ColumnSchema>, String> {
    // NIVEL TECNICO: PRAGMA returns: cid, name, type, notnull, dflt_value, pk
    let mut stmt = conn
        // o nome entre aspas dentro do texto: com um ponto ou uma aspa o PRAGMA lia esquema.tabela e falhava (1.5.0)
        .prepare(&format!("PRAGMA table_info({})", literal(&ident(table))))
        .map_err(|e| format!("Failed to get table info: {}", e))?;
    let schema = stmt
        .query_map([], |row| {
            let not_null: bool = row.get(3)?;
            let key: bool = row.get(5)?;
            Ok(ColumnSchema {
                name: row.get(1)?,
                col_type: row.get(2)?,
                null: if not_null { "NO" } else { "YES" }.to_string(),
                key: key.into(),
            })
        })
        .map_err(|e| format!("Failed to query schema: {}", e))?
        .collect::<Result<Vec<_>, _>>()
        .map_err(|e| format!("Failed to read column: {}", e))?;
    Ok(schema)
}

// NIVEL BASICO: Tabelas do banco corrente da conexao (SHOW TABLES), em ordem alfabetica
pub(crate) fn list_tables(conn: &Connection) -> Result<Vec<String>, String> {
    let mut stmt = conn
        .prepare("SHOW TABLES")
        .map_err(|e| format!("Failed to prepare query: {}", e))?;
    let tables = stmt
        .query_map([], |row| row.get(0))
        .map_err(|e| format!("Failed to query tables: {}", e))?
        .collect::<Result<Vec<String>, _>>()
        .map_err(|e| format!("Failed to read table name: {}", e))?;
    Ok(tables)
}

// NIVEL TECNICO: Implement Default trait for convenience
impl Default for DBManager {
    fn default() -> Self {
        Self::new()
    }
}
