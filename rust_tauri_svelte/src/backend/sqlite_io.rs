// NIVEL BASICO: SQLite pela biblioteca nativa (rusqlite, SQLite compilado dentro do exe)
// Abrir: lista as tabelas do arquivo SQLite; cada tabela e copiada para o DuckDB em memoria quando alguem precisa dela
// (sob demanda). Exportar: grava um SQLite novo.
//
// NIVEL TECNICO: the DuckDB sqlite extension would do both in SQL (and read on demand), but it is a 47 MB file that
// would have to ship inside the exe; rusqlite adds about 1.5 MB. A copied table is a real DuckDB table, so the types
// (with the text fallback below) and the rowid of the marked rows are the same as when the open copied everything.

use super::db_manager::{ColumnSchema, ident, json_text, short_f64, value_to_json};
use super::export::Source;
use duckdb::types::{ToSqlOutput, Value as DuckValue, ValueRef as DuckRef};
use rusqlite::types::{Value as LiteValue, ValueRef as LiteRef};
use rusqlite::{OpenFlags, params_from_iter};
use std::io::Read;
use std::path::Path;

// NIVEL BASICO: Arquivo comeca com o cabecalho do SQLite?
pub(crate) fn is_sqlite_file(path: &Path) -> bool {
    let mut magic = [0u8; 16];
    std::fs::File::open(path)
        .and_then(|mut f| f.read_exact(&mut magic))
        .is_ok_and(|_| &magic == b"SQLite format 3\0")
}

// NIVEL BASICO: Os tipos inteiros maiores que os 64 bits do SQLite e o nome com que versoes antigas gravavam cada um como
// texto exato (a leitura ainda os devolve ao tipo do DuckDB); hoje o texto vai como TEXT, como nas outras versoes
const EXACT_AS_TEXT: [(&str, &str); 3] = [("TEXT_HUGE128", "HUGEINT"), ("TEXT_UHUGE128", "UHUGEINT"), ("TEXT_UBIG64", "UBIGINT")];

// NIVEL BASICO: O que fazer com a coluna de inteiros que nao cabem no SQLite (dono 28/12, a excecao a secao 19 h): o maior
// valor aceito no lugar de cada um deles, ou a coluna inteira como texto exato. Sem escolha a gravacao para e a tela pergunta
#[derive(Clone, Copy, Debug, PartialEq, serde::Deserialize)]
#[serde(rename_all = "lowercase")]
pub enum Wide {
    Limit,
    Text,
}

// NIVEL BASICO: Tipo declarado no SQLite vira tipo do DuckDB (regras de afinidade do SQLite)
// NIVEL TECNICO: the exporter below declares the names of lite_type, and a round trip keeps the type; but INTEGER, FLOAT and the
// narrower integers of any SQLite file hold 64 bits there: they go by the affinity rules below (BIGINT, DOUBLE), as
// in the other three (audit 1.5.1: a value above 2^31 put the whole table in text, a FLOAT lost digits)
pub(crate) fn duck_type(declared: &str) -> String {
    let d = declared.trim().to_ascii_uppercase();
    const SAME: [&str; 10] = ["BOOLEAN", "BIGINT", "HUGEINT", "UHUGEINT", "UBIGINT", "DOUBLE", "DATE", "TIME", "TIMESTAMP", "BLOB"];
    if SAME.contains(&d.as_str()) {
        return d;
    }
    if let Some(&(_, duck)) = EXACT_AS_TEXT.iter().find(|(lite, _)| *lite == d) {
        return duck.to_string();
    }
    // TEXT_DECIMAL(p,s): exato como texto; REAL_DECIMAL(p,s): numero (REAL); os dois voltam DECIMAL(p,s)
    if let Some(decimal) = d.strip_prefix("TEXT_").or_else(|| d.strip_prefix("REAL_")) {
        return duck_type(decimal);
    }
    if (d.starts_with("DECIMAL(") || d.starts_with("NUMERIC(")) && d.ends_with(')') {
        let args: Vec<Option<u32>> = d[8..d.len() - 1].split(',').map(|a| a.trim().parse().ok()).collect();
        return match args.as_slice() {
            [Some(p)] if *p >= 1 => format!("DECIMAL({},0)", p.min(&38)),
            [Some(p), Some(s)] if *p >= 1 => format!("DECIMAL({},{})", p.min(&38), s.min(p).min(&38)),
            _ => "DOUBLE".to_string(),
        };
    }
    if d.contains("BOOL") {
        "BOOLEAN"
    } else if d.contains("DATETIME") || d.starts_with("TIMESTAMP") {
        "TIMESTAMP"
    } else if d.contains("INT") {
        "BIGINT"
    } else if d.contains("CHAR") || d.contains("CLOB") || d.contains("TEXT") || d.is_empty() {
        "VARCHAR"
    } else if d.contains("BLOB") {
        "BLOB"
    } else if d.contains("REAL") || d.contains("FLOA") || d.contains("DOUB") || d.starts_with("NUMERIC") || d.starts_with("DECIMAL") {
        "DOUBLE"
    } else {
        "VARCHAR"
    }
    .to_string()
}

// NIVEL BASICO: Tipo declarado no SQLite novo para um tipo do DuckDB: os nomes que as outras versoes gravam. A leitura
// (duck_type) devolve cada um ao tipo do DuckDB; o que o SQLite nao tem (UUID, lista, intervalo) e texto
pub(crate) fn lite_type(duck: &str) -> &str {
    match duck {
        "BIGINT" | "HUGEINT" | "UHUGEINT" | "UBIGINT" => "INTEGER",
        "FLOAT" => "REAL",
        "BOOLEAN" | "TINYINT" | "SMALLINT" | "INTEGER" | "UTINYINT" | "USMALLINT" | "UINTEGER" | "DOUBLE" | "DATE" | "TIME" | "BLOB" => duck,
        _ if duck.starts_with("DECIMAL(") => duck,
        _ if duck.starts_with("TIMESTAMP") => "DATETIME",
        _ => "TEXT",
    }
}

// NIVEL BASICO: Celula do SQLite como parametro do Appender do DuckDB, sem copia: texto e blob vao emprestados da linha
// (antes: um Vec<Value> por linha e uma String ou Vec por texto e blob). as_text: numero vai como texto
struct Cell<'a>(LiteRef<'a>, bool);

impl duckdb::ToSql for Cell<'_> {
    fn to_sql(&self) -> duckdb::Result<ToSqlOutput<'_>> {
        Ok(match self.0 {
            LiteRef::Null => ToSqlOutput::Borrowed(DuckRef::Null),
            LiteRef::Integer(i) if self.1 => ToSqlOutput::Owned(DuckValue::Text(i.to_string())),
            LiteRef::Real(f) if self.1 => ToSqlOutput::Owned(DuckValue::Text(f.to_string())),
            LiteRef::Integer(i) => ToSqlOutput::Borrowed(DuckRef::BigInt(i)),
            LiteRef::Real(f) => ToSqlOutput::Borrowed(DuckRef::Double(f)),
            // texto que nao e UTF-8 valido vai com o caractere de substituicao, como antes (o DuckDB recusa o invalido)
            LiteRef::Text(t) if std::str::from_utf8(t).is_err() => {
                ToSqlOutput::Owned(DuckValue::Text(String::from_utf8_lossy(t).into_owned()))
            }
            LiteRef::Text(t) => ToSqlOutput::Borrowed(DuckRef::Text(t)),
            LiteRef::Blob(b) => ToSqlOutput::Borrowed(DuckRef::Blob(b)),
        })
    }
}

// NIVEL BASICO: Abre o arquivo SQLite so para leitura
pub(crate) fn open_read_only(path: &Path) -> Result<rusqlite::Connection, String> {
    // o texto do motor: a interface poe "Nao foi possivel abrir o arquivo:" no idioma da tela (TA-D7)
    rusqlite::Connection::open_with_flags(path, OpenFlags::SQLITE_OPEN_READ_ONLY).map_err(|e| e.to_string())
}

// NIVEL BASICO: Arquivo SQLite aberto: todas as tabelas (a lista da tela) e quais ja foram copiadas para o DuckDB
pub(crate) struct SqliteFile {
    lite: rusqlite::Connection,
    pub(crate) tables: Vec<String>,
    copied: Vec<bool>,
}

impl SqliteFile {
    // NIVEL BASICO: Abre o arquivo e lista as tabelas e as views (a view e copiada como tabela, como Python, Go e Zig a
    // listam), sem copiar nenhuma. A ordem (bytes do nome) e a do SHOW TABLES do DuckDB depois da copia (teste sqlite_tables_load_on_demand)
    pub(crate) fn open(path: &Path) -> Result<Self, String> {
        let lite = open_read_only(path)?;
        let tables: Vec<String> = lite
            .prepare("SELECT name FROM sqlite_master WHERE type IN ('table', 'view') AND name NOT LIKE 'sqlite\\_%' ESCAPE '\\' ORDER BY name")
            .and_then(|mut s| s.query_map([], |r| r.get(0))?.collect())
            .map_err(|e| e.to_string())?;
        let copied = vec![false; tables.len()];
        Ok(SqliteFile { lite, tables, copied })
    }

    // NIVEL BASICO: Colunas de uma tabela como estao no arquivo: o tipo declarado, o NOT NULL e a chave primaria (no DuckDB
    // ficam os tipos dele)
    pub(crate) fn schema(&self, table: &str) -> Result<Vec<ColumnSchema>, String> {
        let column = |r: &rusqlite::Row| {
            let null = if r.get(3)? { "NO" } else { "YES" }.to_string();
            Ok(ColumnSchema { name: r.get(1)?, col_type: r.get(2)?, null, key: r.get(5)? })
        };
        self.lite
            .prepare(&format!("PRAGMA table_info({})", ident(table)))
            .and_then(|mut s| s.query_map([], column)?.collect())
            .map_err(|e| e.to_string())
    }

    // NIVEL BASICO: Copia para o DuckDB a tabela `only` (com None, todas) que ainda nao foi copiada; progress(feitas,
    // faltando, tabela) roda antes de cada uma e devolve Err para cancelar entre uma tabela e outra. skip_unreadable:
    // a view sobre tabela apagada (as colunas dela nao se leem, 412) fica de fora, como Python, Go e Zig na pesquisa
    // e no SQL; a exportacao segue com o erro dela
    pub(crate) fn load(
        &mut self,
        duck: &duckdb::Connection,
        only: Option<&str>,
        skip_unreadable: bool,
        progress: &mut dyn FnMut(usize, usize, &str) -> Result<(), String>,
    ) -> Result<(), String> {
        let pending = (0..self.tables.len()).filter(|&i| !self.copied[i] && only.is_none_or(|name| name == self.tables[i])).count();
        let mut done = 0;
        for (table, copied) in self.tables.iter().zip(self.copied.iter_mut()) {
            if *copied || only.is_some_and(|name| name != table) {
                continue;
            }
            progress(done, pending, table)?;
            // um valor que nao cabe no tipo declarado (SQLite aceita qualquer coisa) derruba a copia tipada;
            // nesse caso a tabela entra com todas as colunas como texto, sem perder linha
            done += 1;
            if import_table(duck, &self.lite, table, false).is_err() {
                let copy = import_table(duck, &self.lite, table, true);
                if copy.is_err() && skip_unreadable && table_columns(&self.lite, table).is_err() {
                    continue;
                }
                copy.map_err(|e| format!("{table}: {e}"))?;
            }
            *copied = true;
        }
        Ok(())
    }
}

// (nome, tipo declarado) das colunas; erro na view sobre tabela apagada
fn table_columns(lite: &rusqlite::Connection, table: &str) -> Result<Vec<(String, String)>, String> {
    lite.prepare(&format!("PRAGMA table_info({})", ident(table)))
        .and_then(|mut s| s.query_map([], |r| Ok((r.get(1)?, r.get(2)?)))?.collect())
        .map_err(|e| e.to_string())
}

fn import_table(duck: &duckdb::Connection, lite: &rusqlite::Connection, table: &str, as_text: bool) -> Result<(), String> {
    let columns = table_columns(lite, table)?;
    let mut types: Vec<String> = columns.iter().map(|(_, decl)| if as_text { "VARCHAR".into() } else { duck_type(decl) }).collect();
    if !as_text {
        fit_declared(lite, table, &columns, &mut types)?;
    }
    let defs: Vec<String> = columns.iter().zip(&types).map(|((name, _), duck)| format!("{} {duck}", ident(name))).collect();
    duck.execute_batch(&format!("DROP TABLE IF EXISTS {0}; CREATE TABLE {0} ({1})", ident(table), defs.join(", ")))
        .map_err(|e| e.to_string())?;

    // as colunas pelo nome: SELECT * traz tambem as colunas geradas, que o PRAGMA table_info nao lista (os valores
    // iriam para a coluna errada)
    let names: Vec<String> = columns.iter().map(|(name, _)| ident(name)).collect();
    let mut stmt = lite.prepare(&format!("SELECT {} FROM {}", names.join(", "), ident(table))).map_err(|e| e.to_string())?;
    let mut rows = stmt.query([]).map_err(|e| e.to_string())?;
    let mut appender = duck.appender(table).map_err(|e| e.to_string())?;
    // o Appender arredonda a fracao numa coluna de inteiros (o SQLite guarda 1.5 numa INTEGER): nao cabe no tipo declarado
    let whole: Vec<usize> = (0..columns.len()).filter(|&i| types[i].ends_with("INT")).collect();
    while let Some(row) = rows.next().map_err(|e| e.to_string())? {
        if whole.iter().any(|&i| matches!(row.get_ref_unwrap(i), LiteRef::Real(f) if f.fract() != 0.0)) {
            return Err("fraction in an integer column".to_string());
        }
        // a consulta tem exatamente columns.len() colunas: o indice nunca sai do resultado
        let cells = (0..columns.len()).map(|i| Cell(row.get_ref_unwrap(i), as_text));
        appender.append_row(duckdb::appender_params_from_iter(cells)).map_err(|e| e.to_string())?;
    }
    appender.flush().map_err(|e| e.to_string())
}

// NIVEL BASICO: (1.5.1) DECIMAL/BOOLEAN do SQLite so com o tipo declarado se todo valor cabe nele (o SQLite nao confere:
// a copia faria 1.239 virar 1.24 e 2 virar true); senao DOUBLE (ou BIGINT: BOOLEAN de inteiros). TEXT_/REAL_ sao exatos
fn fit_declared(lite: &rusqlite::Connection, table: &str, columns: &[(String, String)], types: &mut [String]) -> Result<(), String> {
    let own = |decl: &str| ["TEXT_", "REAL_"].iter().any(|prefix| decl.trim().to_ascii_uppercase().starts_with(prefix));
    let candidates: Vec<usize> =
        (0..columns.len()).filter(|&i| (types[i] == "BOOLEAN" || types[i].starts_with("DECIMAL(")) && !own(&columns[i].1)).collect();
    if candidates.is_empty() {
        return Ok(());
    }
    let flags: Vec<String> = candidates.iter().map(|&i| misfit(&ident(&columns[i].0), &types[i])).collect();
    let sql = format!("SELECT {} FROM {}", flags.join(", "), ident(table));
    let misfits: Vec<Option<i64>> =
        lite.query_row(&sql, [], |r| (0..candidates.len()).map(|k| r.get(k)).collect()).map_err(|e| e.to_string())?;
    for (&i, flag) in candidates.iter().zip(misfits) {
        match flag {
            Some(1) if types[i] == "BOOLEAN" => types[i] = "BIGINT".to_string(),
            Some(1 | 2) => types[i] = "DOUBLE".to_string(),
            _ => {}
        }
    }
    Ok(())
}

// 1 quando algum valor nao cabe (tabela vazia: NULL); BOOLEAN: 1 so inteiros (BIGINT), 2 com fracao (DOUBLE: em BIGINT o
// DuckDB arredondaria 0.5 para 0). O DECIMAL(p,s) de duck_type ja vem com p <= 38 e s <= p
fn misfit(column: &str, duck: &str) -> String {
    if duck == "BOOLEAN" {
        return format!("max(CASE WHEN {column} IS NULL OR {column} IN (0, 1) THEN 0 WHEN typeof({column}) = 'integer' THEN 1 ELSE 2 END)");
    }
    let (p, s) = duck[8..duck.len() - 1].split_once(',').map_or((0, 0), |(p, s)| (p.parse().unwrap_or(0), s.parse().unwrap_or(0)));
    let limit = if p - s <= 18 { 10u64.pow(p - s).to_string() } else { format!("1e{}", p - s) };
    // M = 2^50 / 10^s: acima dele o DuckDB muda o REAL (multiplica por 10^s em double); um INTEGER dentro de L vai exato
    let most = if s == 0 { "1125899906842624".to_string() } else { format!("1125899906842624e-{s}") };
    // sem abs: abs(-9223372036854775808) e "integer overflow" no SQLite
    format!(
        "max(CASE WHEN {column} IS NULL THEN 0 WHEN typeof({column}) NOT IN ('integer', 'real') THEN 1 \
         WHEN ({column} >= {limit} OR {column} <= -{limit}) THEN 1 WHEN typeof({column}) = 'integer' THEN 0 \
         WHEN ({column} >= {most} OR {column} <= -{most}) THEN 1 WHEN round({column}, {s}) <> {column} THEN 1 ELSE 0 END)"
    )
}

// NIVEL BASICO: Valor do DuckDB para gravar no SQLite: numero como numero (INTEGER ou REAL; o SQLite nao tem decimal:
// o DECIMAL inteiro vai como INTEGER exato, o resto como REAL, e a coluna continua DECIMAL(p,s)), nunca texto; datas ISO
// (o inteiro alem de i64 so chega aqui com Wide::Limit: vira o maior valor aceito)
fn duck_to_lite(value: DuckRef) -> LiteValue {
    match value {
        DuckRef::Null => LiteValue::Null,
        DuckRef::Boolean(b) => LiteValue::Integer(b.into()),
        DuckRef::TinyInt(i) => LiteValue::Integer(i.into()),
        DuckRef::SmallInt(i) => LiteValue::Integer(i.into()),
        DuckRef::Int(i) => LiteValue::Integer(i.into()),
        DuckRef::BigInt(i) => LiteValue::Integer(i),
        DuckRef::UTinyInt(i) => LiteValue::Integer(i.into()),
        DuckRef::USmallInt(i) => LiteValue::Integer(i.into()),
        DuckRef::UInt(i) => LiteValue::Integer(i.into()),
        DuckRef::UBigInt(i) => LiteValue::Integer(i64::try_from(i).unwrap_or(i64::MAX)),
        DuckRef::HugeInt(i) => LiteValue::Integer(i64::try_from(i).unwrap_or(if i < 0 { i64::MIN } else { i64::MAX })),
        DuckRef::UHugeInt(i) => LiteValue::Integer(i64::try_from(i).unwrap_or(i64::MAX)),
        DuckRef::Float(f) => LiteValue::Real(short_f64(f)),
        DuckRef::Double(f) => LiteValue::Real(f),
        DuckRef::Blob(b) => LiteValue::Blob(b.to_vec()),
        DuckRef::Decimal(d) => {
            let t = d.to_string();
            t.parse().map(LiteValue::Integer).or_else(|_| t.parse().map(LiteValue::Real)).unwrap_or(LiteValue::Text(t))
        }
        // data, hora e outros nao numericos: o texto mostrado
        other => LiteValue::Text(json_text(&value_to_json(other))),
    }
}


// NIVEL BASICO: Os inteiros da coluna que nao cabem nos 64 bits do SQLite, para a pergunta da tela: quantos, o mais longe
// do limite e o que seria gravado (como texto: o Number do JavaScript perderia digitos); None quando todos cabem
fn beyond_i64(duck: &duckdb::Connection, source: &Source, column: &str) -> Result<Option<serde_json::Value>, String> {
    let (c, table) = (ident(column), source.name());
    let sql = format!(
        "SELECT count({c}) FILTER (WHERE TRY_CAST({c} AS BIGINT) IS NULL), min({c})::VARCHAR, max({c})::VARCHAR FROM ({})",
        source.select()
    );
    let (count, low, high): (i64, Option<String>, Option<String>) =
        duck.query_row(&sql, [], |r| Ok((r.get(0)?, r.get(1)?, r.get(2)?))).map_err(|e| format!("{table}: {e}"))?;
    if count == 0 {
        return Ok(None);
    }
    // u128: o maior UHUGEINT nao cabe em i128; o negativo nao se le como u128
    let above = high.as_deref().is_some_and(|v| v.parse::<u128>().is_ok_and(|v| v > i64::MAX as u128));
    let (value, limit) = if above { (high, i64::MAX) } else { (low, i64::MIN) };
    Ok(Some(serde_json::json!({ "column": format!("{table}.{column}"), "count": count, "value": value, "limit": limit.to_string() })))
}

// NIVEL BASICO: Grava as fontes num arquivo SQLite novo (path ainda nao existe), uma tabela cada. Inteiro que nao cabe no SQLite e sem
// escolha (wide): erro "[[wide.title]]" com a lista das colunas (beyond_i64) em JSON na linha de baixo
// NIVEL TECNICO: the declared type is lite_type of the DuckDB type; SQLite derives the affinity from it
pub fn export(
    duck: &duckdb::Connection,
    sources: &[Source],
    path: &Path,
    wide: Option<Wide>,
    progress: &mut dyn FnMut(usize, usize, &str) -> Result<(), String>,
) -> Result<(), String> {
    let mut lite = rusqlite::Connection::open(path).map_err(|e| format!("Failed to create SQLite: {e}"))?;
    // uma transacao para o arquivo inteiro: um so commit (cada commit por tabela custava um fsync; 287 tabelas num banco grande)
    let tx = lite.transaction().map_err(|e| e.to_string())?;
    let mut found = Vec::new();
    for (i, source) in sources.iter().enumerate() {
        let (table, query) = (source.name(), source.select());
        progress(i, sources.len(), table)?;
        let mut stmt = duck.prepare(&format!("DESCRIBE {query}")).map_err(|e| e.to_string())?;
        let columns: Vec<(String, String)> = stmt
            .query_map([], |r| Ok((r.get(0)?, r.get(1)?)))
            .and_then(|rows| rows.collect())
            .map_err(|e| e.to_string())?;
        // tipo declarado e expressao lida do DuckDB, por coluna
        let mut defs = Vec::new();
        let mut reads = Vec::new();
        // secao 20: o tipo e da coluna (o schema): o SQLite declara o tipo do DuckDB (DECIMAL(19,4), DOUBLE, BIGINT...)
        // e cada valor vai com a sua natureza (numero como numero), sem CAST; os nomes sao os das outras versoes (lite_type)
        for (name, duck_type) in &columns {
            let wide_integer = EXACT_AS_TEXT.iter().any(|(_, duck)| duck == duck_type);
            let beyond = if wide_integer { beyond_i64(duck, source, name)? } else { None };
            let (declared, read) = match (beyond, wide) {
                (Some(beyond), None) => {
                    found.push(beyond);
                    continue;
                }
                (Some(_), Some(Wide::Text)) => ("TEXT", format!("CAST({} AS VARCHAR)", ident(name))),
                _ => (lite_type(duck_type), ident(name)),
            };
            defs.push(format!("{} {declared}", ident(name)));
            reads.push(read);
        }
        if !found.is_empty() {
            continue; // nada mais a gravar: so junta as colunas das outras tabelas, para uma pergunta so
        }
        let marks = vec!["?"; columns.len()].join(", ");

        tx.execute(&format!("CREATE TABLE {} ({})", ident(table), defs.join(", ")), [])
            .map_err(|e| format!("{table}: {e}"))?;
        {
            let mut insert = tx
                .prepare(&format!("INSERT INTO {} VALUES ({marks})", ident(table)))
                .map_err(|e| e.to_string())?;
            let mut select = duck
                .prepare(&format!("SELECT {} FROM ({query})", reads.join(", ")))
                .map_err(|e| e.to_string())?;
            let mut rows = select.query([]).map_err(|e| e.to_string())?;
            let mut n = 0usize;
            while let Some(row) = rows.next().map_err(|e| e.to_string())? {
                let values: Vec<LiteValue> = (0..columns.len())
                    .map(|c| row.get_ref(c).map(duck_to_lite))
                    .collect::<Result<_, _>>()
                    .map_err(|e| e.to_string())?;
                insert.execute(params_from_iter(values)).map_err(|e| format!("{table}: {e}"))?;
                n += 1;
                if n.is_multiple_of(10_000) {
                    progress(i, sources.len(), table)?;
                }
            }
        }
    }
    if !found.is_empty() {
        progress(sources.len(), sources.len(), "")?; // cancelado durante a contagem: cancela, sem perguntar
        return Err(format!("[[wide.title]]\n{}", serde_json::Value::from(found)));
    }
    tx.commit().map_err(|e| e.to_string())?;
    Ok(())
}
