// NIVEL BASICO: Leitura de .mdb/.accdb para um DuckDB (depois gravado em SQLite, ver db_manager.rs)
// Ordem: a) so no Windows: driver ODBC "Microsoft Access Driver (*.mdb, *.accdb)" (64 bits) se instalado;
//        b) mdbtools estatico embutido no exe (Windows e Linux), extraido para a pasta de dados do usuario;
//        c) nenhum dos dois: mensagem dizendo o que falta.
// MDB2SQL_ACCESS_READER=odbc|mdbtools forca um dos caminhos (mdbtools: testar a leitura sem Access nenhum).

use super::db_manager::{ident, list_tables, literal};
#[cfg(windows)]
use duckdb::types::Value as DuckValue;
#[cfg(windows)]
use odbc_api::{
    ConnectionOptions, Cursor, DataType, Nullable, ResultSetMetadata, environment, escape_attribute_value,
};
use std::collections::HashMap;
use std::path::{Path, PathBuf};
use std::process::Command;
use std::sync::atomic::{AtomicBool, AtomicUsize, Ordering};
use std::sync::mpsc;

#[cfg(windows)]
pub const ACCESS_DRIVER: &str = "Microsoft Access Driver (*.mdb, *.accdb)";
pub const MDBTOOLS_VERSION: &str = "1.0.1";

#[derive(Clone, Copy, Debug, PartialEq)]
pub enum Reader {
    Odbc,
    Mdbtools,
}

impl Reader {
    // texto da barra de status
    pub fn label(self) -> &'static str {
        match self {
            Reader::Odbc => "Access ODBC",
            Reader::Mdbtools => "mdbtools",
        }
    }
}

// NIVEL BASICO: Escolhe o leitor do Access
// forced = MDB2SQL_ACCESS_READER; odbc = driver instalado; mdbtools = prepara o mdbtools embutido (Ok se pronto), chamado
// so quando o ODBC nao e o leitor: com o ODBC nada e extraido
pub(crate) fn choose_reader(
    forced: Option<&str>,
    odbc: bool,
    mdbtools: impl FnOnce() -> Result<PathBuf, String>,
) -> Result<Reader, String> {
    // [[chave]]: a frase do catalogo no idioma da tela (TA-D7); o erro do mdbtools na linha de baixo, so no log
    match forced.map(str::trim).unwrap_or("").to_ascii_lowercase().as_str() {
        "" | "odbc" if odbc => Ok(Reader::Odbc),
        "" => mdbtools().map(|_| Reader::Mdbtools).map_err(|e| format!("[[err.noReader]] [[err.installAccess]]\n{e}")),
        "odbc" => Err("MDB2SQL_ACCESS_READER=odbc: [[err.noOdbc]] [[err.installAccess]]".to_string()),
        "mdbtools" => mdbtools()
            .map(|_| Reader::Mdbtools)
            .map_err(|e| format!("MDB2SQL_ACCESS_READER=mdbtools: [[err.noMdbtools]]\n{e}")),
        other => Err(format!("MDB2SQL_ACCESS_READER={other}: [[err.readerVar]]")),
    }
}

// NIVEL BASICO: O driver ODBC do Access (da mesma arquitetura do exe, 64 bits) esta instalado?
#[cfg(windows)]
pub fn odbc_installed() -> bool {
    environment()
        .and_then(|env| env.drivers())
        .is_ok_and(|drivers| drivers.iter().any(|d| d.description == ACCESS_DRIVER))
}

// fora do Windows nao existe driver ODBC do Access
#[cfg(not(windows))]
pub fn odbc_installed() -> bool {
    false
}

// o mdbtools vai dentro do exe deste build? (senao e o do PATH); so o teste do build oficial pergunta
#[cfg(test)]
pub fn mdbtools_embedded() -> bool {
    cfg!(mdbtools_embedded)
}

// NIVEL BASICO: Copia todas as tabelas do Access para o DuckDB; devolve o leitor usado
// forced: "odbc", "mdbtools" ou None (escolha automatica; ver choose_reader). progress roda a cada tabela e devolve Err
// para cancelar (o Cancelar da abertura)
pub fn import(
    duck: &duckdb::Connection,
    path: &str,
    forced: Option<&str>,
    progress: &mut dyn FnMut(usize, usize, &str) -> Result<(), String>,
) -> Result<String, String> {
    // o mdbtools so e extraido quando e ele o leitor; a pasta preparada pela escolha e a usada na leitura
    let mut tools = None;
    let reader = choose_reader(forced, odbc_installed(), || tools.insert(mdbtools_dir()).clone())?;
    let named = |reader: Reader, e: String| format!("{}: {e}", reader.label());
    if matches!(reader, Reader::Mdbtools) {
        import_mdbtools(duck, &tools.unwrap_or_else(mdbtools_dir)?, path, progress).map_err(|e| named(reader, e))?;
        return Ok(reader.label().to_string());
    }
    let mut cancelled = false;
    let read = import_odbc(duck, path, &mut |d, t, i| progress(d, t, i).inspect_err(|_| cancelled = true));
    let Err(refused) = read.map_err(|e| named(reader, e)) else { return Ok(reader.label().to_string()) };
    // o driver recusa arquivos que o mdbtools le (Access 97): sem leitor forcado, de novo do zero, como nas outras
    let Some(dir) = mdbtools_dir().ok().filter(|_| !cancelled && forced.is_none_or(|f| f.trim().is_empty())) else { return Err(refused) };
    for table in list_tables(duck)? {
        duck.execute_batch(&format!("DROP TABLE {}", ident(&table))).map_err(|e| e.to_string())?;
    }
    import_mdbtools(duck, &dir, path, progress).map_err(|e| format!("{refused}; {}", named(Reader::Mdbtools, e)))?;
    Ok(Reader::Mdbtools.label().to_string())
}

// ---------------------------------------------------------------------------------------------
// a) ODBC (so Windows)

#[cfg(not(windows))]
fn import_odbc(_: &duckdb::Connection, _: &str, _: &mut dyn FnMut(usize, usize, &str) -> Result<(), String>) -> Result<(), String> {
    Err("the Access ODBC driver exists only on Windows".into())
}

#[cfg(windows)]
enum Fetch {
    Int,
    Float,
    Binary,
    Text,
}

// NIVEL BASICO: Tipo ODBC da coluna vira tipo do DuckDB e o jeito de buscar o valor
// NIVEL TECNICO: integers come as i64 and floating point as f64 (native values, secao 20); DECIMAL and dates travel as
// text and DuckDB parses them exactly into the typed column on append
#[cfg(windows)]
fn odbc_column(data_type: DataType) -> (String, Fetch) {
    let text = |t: &str| (t.to_string(), Fetch::Text);
    let int = |t: &str| (t.to_string(), Fetch::Int);
    match data_type {
        DataType::Bit => text("BOOLEAN"),
        // o Byte do Access vai de 0 a 255
        DataType::TinyInt | DataType::SmallInt => int("SMALLINT"),
        DataType::Integer => int("INTEGER"),
        DataType::BigInt => int("BIGINT"),
        DataType::Real => ("FLOAT".into(), Fetch::Float),
        DataType::Float { .. } | DataType::Double => ("DOUBLE".into(), Fetch::Float),
        // Numeric(p,0) do Access e inteiro; acima de 18 digitos fica DECIMAL (exato)
        DataType::Numeric { precision, scale: 0 } | DataType::Decimal { precision, scale: 0 } if (1..=18).contains(&precision) => {
            int("BIGINT")
        }
        DataType::Numeric { precision, scale } | DataType::Decimal { precision, scale }
            if (1..=38).contains(&precision) && (0..=precision as i16).contains(&scale) =>
        {
            text(&format!("DECIMAL({precision},{scale})"))
        }
        DataType::Timestamp { .. } => text("TIMESTAMP"),
        DataType::Date => text("DATE"),
        DataType::Time { .. } => text("TIME"),
        DataType::LongVarbinary { .. } | DataType::Varbinary { .. } | DataType::Binary { .. } => {
            ("BLOB".into(), Fetch::Binary)
        }
        _ => text("VARCHAR"),
    }
}

#[cfg(windows)]
fn decode_odbc_ansi(bytes: &[u8]) -> String {
    if bytes.is_ascii() {
        return String::from_utf8_lossy(bytes).into_owned();
    }
    extern "system" {
        fn MultiByteToWideChar(
            code_page: u32,
            flags: u32,
            multi_byte_str: *const u8,
            cb_multi_byte: i32,
            wide_char_str: *mut u16,
            cch_wide_char: i32,
        ) -> i32;
    }
    const CP_ACP: u32 = 0;
    let Ok(len) = i32::try_from(bytes.len()) else {
        return String::from_utf8_lossy(bytes).into_owned();
    };
    if len == 0 {
        return String::new();
    }
    // SAFETY: MultiByteToWideChar reads `len` bytes from `bytes` and writes at most `needed` UTF-16 units into `wide`.
    let needed = unsafe { MultiByteToWideChar(CP_ACP, 0, bytes.as_ptr(), len, std::ptr::null_mut(), 0) };
    if needed <= 0 {
        return String::from_utf8_lossy(bytes).into_owned();
    }
    let mut wide = vec![0u16; needed as usize];
    let written = unsafe { MultiByteToWideChar(CP_ACP, 0, bytes.as_ptr(), len, wide.as_mut_ptr(), needed) };
    if written <= 0 {
        return String::from_utf8_lossy(bytes).into_owned();
    }
    String::from_utf16_lossy(&wide[..written as usize])
}

#[cfg(windows)]
fn import_odbc(duck: &duckdb::Connection, path: &str, progress: &mut dyn FnMut(usize, usize, &str) -> Result<(), String>) -> Result<(), String> {
    let err = |e: odbc_api::Error| e.to_string();
    let env = environment().map_err(err)?;
    let conn_str = format!(
        "Driver={{{ACCESS_DRIVER}}};Dbq={};ReadOnly=1;Exclusive=0;",
        escape_attribute_value(path)
    );
    let conn = env.connect_with_connection_string(&conn_str, ConnectionOptions::default()).map_err(err)?;

    let mut tables = Vec::new();
    for row in conn.tables("", "", "", "TABLE").map_err(err)? {
        let row = row.map_err(err)?;
        if let Some(name) = row.table.as_bytes() {
            tables.push(decode_odbc_ansi(name));
        }
    }
    tables.sort();

    for (i, table) in tables.iter().enumerate() {
        progress(i, tables.len(), table)?;
        let escaped_table = table.replace(']', "]]");
        let mut cursor = conn
            .execute(&format!("SELECT * FROM [{escaped_table}]"), (), None)
            .map_err(|e| format!("{table}: {e}"))?
            .ok_or_else(|| format!("{table}: no result set"))?;
        let ncols = cursor.num_result_cols().map_err(err)? as u16;
        let mut defs = Vec::new();
        let mut fetch = Vec::new();
        for col in 1..=ncols {
            let name = cursor.col_name(col).map_err(err)?;
            let (duck_type, how) = odbc_column(cursor.col_data_type(col).map_err(err)?);
            defs.push(format!("{} {duck_type}", ident(&name)));
            fetch.push(how);
        }
        duck.execute_batch(&format!("CREATE TABLE {} ({})", ident(table), defs.join(", ")))
            .map_err(|e| format!("{table}: {e}"))?;

        let mut appender = duck.appender(table).map_err(|e| e.to_string())?;
        let (mut text, mut bytes) = (Vec::<u16>::new(), Vec::<u8>::new());
        while let Some(mut row) = cursor.next_row().map_err(err)? {
            let mut values = Vec::with_capacity(fetch.len());
            for (c, how) in fetch.iter().enumerate() {
                let col = c as u16 + 1;
                values.push(match how {
                    Fetch::Int => {
                        let mut v = Nullable::<i64>::null();
                        row.get_data(col, &mut v).map_err(err)?;
                        v.into_opt().map_or(DuckValue::Null, DuckValue::BigInt)
                    }
                    Fetch::Float => {
                        let mut v = Nullable::<f64>::null();
                        row.get_data(col, &mut v).map_err(err)?;
                        v.into_opt().map_or(DuckValue::Null, DuckValue::Double)
                    }
                    Fetch::Binary if row.get_binary(col, &mut bytes).map_err(err)? => DuckValue::Blob(bytes.clone()),
                    // UTF-16: o texto "estreito" do driver viria na pagina de codigo do Windows
                    Fetch::Text if row.get_wide_text(col, &mut text).map_err(err)? => {
                        DuckValue::Text(String::from_utf16_lossy(&text))
                    }
                    _ => DuckValue::Null,
                });
            }
            appender
                .append_row(duckdb::appender_params_from_iter(values))
                .map_err(|e| format!("{table}: {e}"))?;
        }
        appender.flush().map_err(|e| format!("{table}: {e}"))?;
    }
    Ok(())
}

// ---------------------------------------------------------------------------------------------
// b) mdbtools

// nome do executavel no sistema do build
#[cfg(windows)]
#[allow(unused_macros)] // so usado com o mdbtools embutido
macro_rules! exe {
    ($name:literal) => {
        concat!($name, ".exe")
    };
}
#[cfg(not(windows))]
#[allow(unused_macros)] // so usado com o mdbtools embutido
macro_rules! exe {
    ($name:literal) => {
        $name
    };
}

// NIVEL BASICO: mdbtools estatico dentro do exe (Windows: release win-static-1.0.1, sha256 conferido pelo
// scripts\setup_tools.ps1; Linux: compilado do fonte 1.0.1, sha256 conferido, pelo scripts/build_debian.sh).
// COPYING (GPL, os exes) e COPYING.LIB (LGPL, a libmdb ligada neles) vao junto, como a licenca pede
#[cfg(mdbtools_embedded)]
const MDBTOOLS_FILES: [(&str, &[u8]); 6] = [
    (exe!("mdb-tables"), include_bytes!(concat!(env!("MDBTOOLS_DIR"), "/", exe!("mdb-tables")))),
    (exe!("mdb-schema"), include_bytes!(concat!(env!("MDBTOOLS_DIR"), "/", exe!("mdb-schema")))),
    (exe!("mdb-export"), include_bytes!(concat!(env!("MDBTOOLS_DIR"), "/", exe!("mdb-export")))),
    ("COPYING", include_bytes!(concat!(env!("MDBTOOLS_DIR"), "/COPYING"))),
    ("COPYING.LIB", include_bytes!(concat!(env!("MDBTOOLS_DIR"), "/COPYING.LIB"))),
    ("VERSION.txt", include_bytes!(concat!(env!("MDBTOOLS_DIR"), "/VERSION.txt"))),
];

// pasta de dados do usuario: %LOCALAPPDATA% no Windows, $XDG_DATA_HOME ou ~/.local/share nos outros
#[cfg(mdbtools_embedded)]
fn user_data_dir() -> Result<PathBuf, String> {
    let var = |name: &str| std::env::var_os(name).filter(|v| !v.is_empty()).map(PathBuf::from);
    if cfg!(windows) {
        var("LOCALAPPDATA").ok_or_else(|| "LOCALAPPDATA is not set".to_string())
    } else {
        var("XDG_DATA_HOME")
            .or_else(|| var("HOME").map(|home| home.join(".local").join("share")))
            .ok_or_else(|| "HOME is not set".to_string())
    }
}

// NIVEL BASICO: Extrai o mdbtools para <dados do usuario>/mdb2sql/rust-tauri-svelte-<versao>/mdbtools (uma pasta
// por versao do app) e apaga as pastas de versoes antigas deste stack; os outros stacks usam outro prefixo
#[cfg(mdbtools_embedded)]
fn mdbtools_dir() -> Result<PathBuf, String> {
    let base = user_data_dir()?.join("mdb2sql");
    let prefix = "rust-tauri-svelte-";
    let current = format!("{prefix}{}", env!("CARGO_PKG_VERSION"));
    let dir = base.join(&current).join("mdbtools");
    let io = |e: std::io::Error| format!("{}: {e}", dir.display());
    std::fs::create_dir_all(&dir).map_err(io)?;
    for (name, bytes) in MDBTOOLS_FILES {
        let file = dir.join(name);
        if std::fs::metadata(&file).map(|m| m.len()).ok() != Some(bytes.len() as u64) {
            // grava ao lado (um nome por processo) e renomeia: um exe pela metade nunca fica com o nome final
            let partial = dir.join(format!("{name}.{}.partial", std::process::id()));
            std::fs::write(&partial, bytes).map_err(io)?;
            #[cfg(unix)]
            {
                use std::os::unix::fs::PermissionsExt;
                std::fs::set_permissions(&partial, std::fs::Permissions::from_mode(0o755)).map_err(io)?;
            }
            place(&partial, &file, bytes.len() as u64).map_err(io)?;
        }
    }
    for entry in std::fs::read_dir(&base).map_err(io)?.flatten() {
        let name = entry.file_name().to_string_lossy().into_owned();
        if name.starts_with(prefix) && name != current {
            // shortcut: a folder still in use by another running version stays until the next start
            let _ = std::fs::remove_dir_all(entry.path());
        }
    }
    Ok(dir)
}

// NIVEL TECNICO: poe o arquivo extraido no lugar. Outra instancia chegou antes (o Windows recusa o rename sobre um exe
// em uso; duas no primeiro uso gravavam o mesmo ".partial"): vale o arquivo dela, como no Go (placeAsset)
#[cfg(any(mdbtools_embedded, test))]
pub(crate) fn place(partial: &Path, file: &Path, len: u64) -> std::io::Result<()> {
    match std::fs::rename(partial, file) {
        Err(_) if std::fs::metadata(file).map(|m| m.len()).ok() == Some(len) => std::fs::remove_file(partial),
        other => other,
    }
}

// build sem o mdbtools embutido (desenvolvimento, CI de lint): usa o mdbtools do sistema, pelo PATH
#[cfg(not(mdbtools_embedded))]
fn mdbtools_dir() -> Result<PathBuf, String> {
    Ok(PathBuf::new())
}

fn mdb_tool(dir: &Path, name: &str) -> Command {
    #[cfg_attr(not(windows), allow(unused_mut))] // so o Windows mexe no comando (CREATE_NO_WINDOW)
    let mut cmd = Command::new(dir.join(format!("{name}{}", std::env::consts::EXE_SUFFIX)));
    #[cfg(windows)]
    {
        // CREATE_NO_WINDOW: o app e grafico, sem isto cada chamada pisca uma janela de console
        use std::os::windows::process::CommandExt;
        cmd.creation_flags(0x0800_0000);
    }
    cmd
}

fn run(mut cmd: Command) -> Result<String, String> {
    let out = cmd.output().map_err(|e| format!("{:?}: {e}", cmd.get_program()))?;
    if !out.status.success() {
        return Err(format!("{:?} failed: {}", cmd.get_program(), String::from_utf8_lossy(&out.stderr).trim()));
    }
    Ok(String::from_utf8_lossy(&out.stdout).into_owned())
}

// NIVEL BASICO: Tipo do "mdb-schema ... postgres" vira tipo do DuckDB
pub(crate) fn pg_to_duck(pg: &str) -> String {
    let t = pg.trim().to_ascii_uppercase();
    // Moeda (Currency) do Access: o mdbtools 1.0.1 escreve "NUMERIC(15,2)" (sem espacos; o Numeric de verdade sai
    // "NUMERIC (p, s)") mas exporta 4 casas; com DECIMAL(15,2) 1234567.8912 viraria 1234567.89
    if t == "NUMERIC(15,2)" {
        return "DECIMAL(19,4)".into();
    }
    if let Some(args) = t.strip_prefix("NUMERIC").map(|a| a.trim().trim_start_matches('(').trim_end_matches(')')) {
        let nums: Vec<u32> = args.split(',').filter_map(|a| a.trim().parse().ok()).collect();
        return match nums.as_slice() {
            // Numeric(p,0) e inteiro (secao 19 a); acima de 18 digitos fica DECIMAL (exato)
            [p, 0] if (1..=18).contains(p) => "BIGINT".into(),
            [p, s] if (1..=38).contains(p) && s <= p => format!("DECIMAL({p},{s})"),
            _ => "DOUBLE".into(),
        };
    }
    match t.as_str() {
        "DOUBLE PRECISION" => "DOUBLE",
        "REAL" => "FLOAT",
        "INTEGER" | "SERIAL" => "INTEGER",
        "SMALLINT" => "SMALLINT",
        "BIGINT" => "BIGINT",
        "BOOLEAN" => "BOOLEAN",
        "DATE" => "DATE",
        "BYTEA" => "BLOB",
        "MONEY" => "DECIMAL(19,4)",
        _ if t.starts_with("TIMESTAMP") => "TIMESTAMP",
        _ => "VARCHAR",
    }
    .into()
}

// NIVEL BASICO: Le os tipos das colunas de cada tabela no SQL gerado pelo mdb-schema (backend postgres)
// Chave: nome da tabela em minusculas (o backend postgres poe tudo em minusculas); valor: tipos na ordem das colunas
pub(crate) fn parse_pg_schema(sql: &str) -> HashMap<String, Vec<String>> {
    let mut tables = HashMap::new();
    let mut current: Option<String> = None;
    for line in sql.lines() {
        if let Some(rest) = line.strip_prefix("CREATE TABLE") {
            let name = rest.trim().trim_start_matches("IF NOT EXISTS").trim().trim_matches('"').replace("\"\"", "\"");
            tables.insert(name.to_lowercase(), Vec::new());
            current = Some(name.to_lowercase());
        } else if line.starts_with(");") {
            current = None;
        } else if let (Some(table), Some(end)) = (&current, line.rfind('"')) {
            // coluna: <tab>"nome"<tabs>TIPO,  (o tipo nunca tem aspas)
            if line.trim_start().starts_with('"') {
                let pg = line[end + 1..].trim().trim_end_matches(',').trim();
                if let Some(cols) = tables.get_mut(table) {
                    cols.push(pg_to_duck(pg));
                }
            }
        }
    }
    tables
}

fn import_mdbtools(
    duck: &duckdb::Connection,
    dir: &Path,
    path: &str,
    progress: &mut dyn FnMut(usize, usize, &str) -> Result<(), String>,
) -> Result<(), String> {
    let mut tables_cmd = mdb_tool(dir, "mdb-tables");
    tables_cmd.args(["-1", path]);
    let mut tables: Vec<String> = run(tables_cmd)?.lines().filter(|l| !l.is_empty()).map(str::to_string).collect();
    tables.sort();

    let mut schema_cmd = mdb_tool(dir, "mdb-schema");
    // sem restricoes: a linha de cada coluna fica so "nome tipo," (o parser abaixo conta com isso)
    schema_cmd.args([
        path, "postgres", "--no-indexes", "--no-relations", "--no-comments", "--no-drop-table", "--no-not-null",
        "--no-default-values", "--no-not_empty",
    ]);
    let schema = parse_pg_schema(&run(schema_cmd)?);

    // NIVEL TECNICO: one mdb-export process per table, up to min(cores - 1, 6) at a time (each one reads the file on its own);
    // the DuckDB connection loads the CSVs one by one in this thread, in the order they finish. On an error (Cancel
    // included) the stop flag is set: workers take no other table, delete the CSV they finish and every CSV is deleted.
    // min(nucleos - 1, 6): um nucleo fica para a interface e para a carga no DuckDB
    let workers = std::thread::available_parallelism().map_or(2, |n| n.get()).saturating_sub(1).clamp(1, 6);
    let (next, stop) = (AtomicUsize::new(0), AtomicBool::new(false));
    let (sender, finished) = mpsc::channel::<(usize, Result<PathBuf, String>)>();
    let tables = &tables;
    std::thread::scope(|scope| {
        for _ in 0..workers {
            let (sender, next, stop) = (sender.clone(), &next, &stop);
            scope.spawn(move || {
                loop {
                    let i = next.fetch_add(1, Ordering::Relaxed);
                    if i >= tables.len() || stop.load(Ordering::SeqCst) {
                        break;
                    }
                    let csv = export_csv(dir, path, &tables[i]);
                    if stop.load(Ordering::SeqCst) {
                        // a carga parou enquanto esta tabela saia: o CSV dela nao entra na fila (ninguem mais a le)
                        let _ = csv.map(std::fs::remove_file);
                        break;
                    }
                    if let Err(mpsc::SendError((_, Ok(csv)))) = sender.send((i, csv)) {
                        // a carga ja parou por erro (e ele que o usuario ve); o CSV que nao sair tem o prefixo deste
                        // processo e a saida do app (remove_own) ou a proxima abertura (clean_stale) o apaga
                        let _ = std::fs::remove_file(csv);
                        break;
                    }
                }
            });
        }
        drop(sender);
        // o receptor vive dentro deste bloco: um erro o fecha antes do scope esperar os workers
        let finished = finished;
        let result = finished.iter().enumerate().try_for_each(|(done, (i, csv))| {
            if let Err(cancelled) = progress(done, tables.len(), &tables[i]) {
                let _ = csv.map(std::fs::remove_file); // cancelado: o CSV desta tabela nao fica para tras
                return Err(cancelled);
            }
            let csv = csv?;
            let loaded = load_csv(duck, &csv, &tables[i], schema.get(&tables[i].to_lowercase()));
            // o CSV ja foi lido; um que nao sair (preso pelo antivirus) a saida do app (remove_own) ou a proxima
            // abertura (clean_stale) apaga: nao para a leitura do Access
            let _ = std::fs::remove_file(&csv);
            loaded
        });
        // parou no meio (erro ou Cancelar): os workers param e os CSVs prontos que esperavam na fila saem ja (1.5.1)
        if result.is_err() {
            stop.store(true, Ordering::SeqCst);
            // iter, nao try_iter: espera os workers que ainda enviam (o scope ja os espera) e apaga todo CSV que eles mandam
            finished.iter().for_each(|(_, csv)| drop(csv.map(std::fs::remove_file)));
        }
        result
    })
}

// NIVEL BASICO: mdb-export de uma tabela para um CSV temporario novo (pasta dos temporarios do app: se o app cair,
// a proxima abertura apaga)
fn export_csv(dir: &Path, path: &str, table: &str) -> Result<PathBuf, String> {
    let csv = super::converted::new_temp_path("mdbtools.csv", Path::new(path).parent())?;
    let written = (|| {
        let file = std::fs::File::create(&csv).map_err(|e| e.to_string())?;
        let mut export = mdb_tool(dir, "mdb-export");
        let iso = "%Y-%m-%d %H:%M:%S";
        export.args(["-D", iso, "-T", iso, "-b", "hex", path, table]).stdout(file);
        let out = export.output().map_err(|e| e.to_string())?;
        if out.status.success() {
            Ok(())
        } else {
            Err(format!("mdb-export {table}: {}", String::from_utf8_lossy(&out.stderr).trim()))
        }
    })();
    match written {
        Ok(()) => Ok(csv),
        Err(e) => {
            // o erro do mdb-export e o que importa; o CSV pela metade que nao sair a saida do app (remove_own) ou a
            // proxima abertura (clean_stale) apaga
            let _ = std::fs::remove_file(&csv);
            Err(e)
        }
    }
}

// NIVEL BASICO: CSV do mdb-export vira tabela do DuckDB com os tipos do mdb-schema (por posicao); BLOB chega em hex
// e e convertido depois. Sem os tipos da tabela no esquema: erro (nunca tudo como texto, secao 19 a)
pub(crate) fn load_csv(duck: &duckdb::Connection, csv: &Path, table: &str, types: Option<&Vec<String>>) -> Result<(), String> {
    let types = types.ok_or_else(|| format!("{table}: mdb-schema did not list the columns of this table"))?;
    let list: Vec<String> = types.iter().map(|t| literal(if t == "BLOB" { "VARCHAR" } else { t })).collect();
    let typing = format!("types = [{}]", list.join(", "));
    // allow_quoted_nulls = false: "" e texto vazio; so o campo sem nada e NULL. max_line_size: uma foto num campo OLE passa
    // dos 2 MB por linha do padrao (em hexadecimal, o dobro do tamanho dela) e o arquivo inteiro nao abria
    duck.execute_batch(&format!(
        "CREATE TABLE {} AS SELECT * FROM read_csv({}, header = true, delim = ',', quote = '\"', escape = '\"', \
         allow_quoted_nulls = false, max_line_size = 1073741824, {typing})",
        ident(table),
        literal(&csv.to_string_lossy())
    ))
    .map_err(|e| format!("{table}: {e}"))?;

    for (c, t) in types.iter().enumerate() {
        if t == "BLOB" {
            let name: String = duck
                .query_row(&format!("SELECT name FROM pragma_table_info({}) WHERE cid = {c}", literal(&ident(table))), [], |r| r.get(0))
                .map_err(|e| e.to_string())?;
            duck.execute_batch(&format!("ALTER TABLE {0} ALTER COLUMN {1} TYPE BLOB USING unhex({1})", ident(table), ident(&name)))
                .map_err(|e| format!("{table}: {e}"))?;
        }
    }
    Ok(())
}
