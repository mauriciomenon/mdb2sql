// NIVEL BASICO: Gravacao: banco inteiro (Arquivo > Salvar) para .duckdb, .sqlite ou .xlsx (uma aba por tabela);
// tabela, linhas, esquema ou resultado do SQL para .csv (UTF-8 com BOM) ou .xlsx; tabela, linhas ou resultado do SQL num
// .sqlite ou .duckdb de uma tabela; varias consultas num .xlsx so
// (uma aba cada); todas as tabelas em CSV numa pasta (um arquivo por tabela).
// .mdb/.accdb nao: o formato do Access e proprietario e nao ha biblioteca confiavel para grava-lo.
//
// NIVEL TECNICO: every writer goes to a unique "<file>.<pid>-<n>.partial" renamed at the end, so a cancel or
// an error never leaves a half-written file under the chosen name. progress() returns Err to cancel.

use super::db_manager::{ident, json_text, list_tables, literal, short_f64, value_to_json};
use super::sqlite_io::{self, Wide};
use duckdb::Connection;
use duckdb::types::ValueRef;
use rust_xlsxwriter::{ExcelDateTime, Format, Workbook, Worksheet, XlsxError};
use std::collections::HashSet;
use std::io::Write;
use std::path::{Path, PathBuf};

// limite do Excel: 1.048.576 linhas, uma e o cabecalho
pub const EXCEL_MAX_DATA_ROWS: usize = 1_048_575;
const EXCEL_MAX_TEXT: usize = 32_767;
const EXCEL_MAX_SHEET_NAME: usize = 31;
// a cada tantas linhas a exportacao avisa o progresso (e confere o Cancelar)
const ROWS_PER_TICK: usize = 10_000;

pub type Progress<'a> = &'a mut dyn FnMut(usize, usize, &str) -> Result<(), String>;

// NIVEL BASICO: O que foi gravado: tabelas (banco inteiro) ou linhas (tabela/SQL); a interface monta a frase no idioma
// escolhido
#[derive(Debug, Default, PartialEq, serde::Serialize)]
pub struct Summary {
    pub count: usize,
    pub cut: usize, // textos cortados no limite de uma celula do Excel (EXCEL_MAX_TEXT): a tela avisa
}

// NIVEL BASICO: O que exportar: tabela atual, so as linhas dela que a aba Data achou ou marcou, resultado do SQL, ou
// uma consulta do proprio app com o nome da aba (esquema, relatorio da Pesquisa Avancada)
pub enum Source {
    Table(String),
    // tabela, " WHERE ..." (de DBManager::rows_where ou marked_where) com a ordem da grade (grid_order) e os parametros dele:
    // valores e palavras nunca vao no texto do SQL
    Rows(String, String, Vec<duckdb::types::Value>),
    Sql(String),
    // nome da aba e SELECT
    Query(String, String),
}

impl Source {
    pub(crate) fn select(&self) -> String {
        match self {
            Source::Table(t) => format!("SELECT * FROM {}", ident(t)),
            Source::Rows(t, filter, _) => format!("SELECT * FROM {}{filter}", ident(t)),
            Source::Sql(s) => s.trim().trim_end_matches(';').to_string(),
            Source::Query(_, select) => select.clone(),
        }
    }

    fn params(&self) -> &[duckdb::types::Value] {
        match self {
            Source::Rows(_, _, params) => params,
            _ => &[],
        }
    }

    // o nome dela no arquivo: da aba, da tabela ou do CSV
    pub(crate) fn name(&self) -> &str {
        match self {
            Source::Table(t) | Source::Rows(t, _, _) | Source::Query(t, _) => t,
            Source::Sql(_) => "query",
        }
    }
}

fn utf16_len(text: &str) -> usize {
    text.encode_utf16().count()
}

// corta o texto para caber em `max` unidades UTF-16 (a conta do Excel), sem partir caractere
fn truncate_utf16(text: &str, max: usize) -> &str {
    let mut used = 0;
    for (i, c) in text.char_indices() {
        used += c.len_utf16();
        if used > max {
            return &text[..i];
        }
    }
    text
}

// NIVEL BASICO: Nomes de aba validos e sem repeticao
// Excel: ate 31 caracteres, sem [ ] : * ? / \, sem apostrofo no inicio/fim, "History" reservado,
// e duas abas nao podem ter o mesmo nome sem diferenciar maiusculas.
// part > 1 vira o sufixo " (part)" das tabelas que passam do limite de linhas; nome cortado que colide
// com outro ganha "~2", "~3"...
#[derive(Default)]
pub struct SheetNamer {
    used: HashSet<String>,
}

impl SheetNamer {
    pub fn name(&mut self, base: &str, part: usize) -> String {
        let clean: String = base
            .chars()
            .map(|c| if "[]:*?/\\".contains(c) || c.is_control() { '_' } else { c })
            .collect();
        let clean = match clean.trim_matches('\'') {
            "" => "Sheet",
            text => text,
        };
        let suffix = if part > 1 { format!(" ({part})") } else { String::new() };
        for n in 1.. {
            let tag = if n == 1 { String::new() } else { format!("~{n}") };
            let room = EXCEL_MAX_SHEET_NAME - utf16_len(&tag) - utf16_len(&suffix);
            let head = truncate_utf16(clean, room).trim_end_matches('\'');
            let name = format!("{head}{tag}{suffix}");
            if !name.eq_ignore_ascii_case("history") && self.used.insert(name.to_lowercase()) {
                return name;
            }
        }
        unreachable!("the loop above always returns")
    }
}

fn xlsx_err(e: XlsxError) -> String {
    format!("Excel: {e}")
}

// NIVEL BASICO: Escreve um valor do DuckDB numa celula com o tipo mais proximo: todo numero e celula numerica (secao
// 19 c e h; o Excel guarda ~15 digitos), datas viram data do Excel (antes de 1900 o Excel nao tem data: vai texto),
// NULL fica vazio e o texto e cortado em 32.767 (cut conta os cortados).
fn write_cell(ws: &mut Worksheet, row: u32, col: u16, value: ValueRef, date: &Format, datetime: &Format, cut: &mut usize) -> Result<(), XlsxError> {
    let text = |v: ValueRef| json_text(&value_to_json(v));
    match value {
        ValueRef::Null => return Ok(()),
        ValueRef::Boolean(b) => ws.write_boolean(row, col, b),
        ValueRef::TinyInt(i) => ws.write_number(row, col, i),
        ValueRef::SmallInt(i) => ws.write_number(row, col, i),
        ValueRef::Int(i) => ws.write_number(row, col, i),
        ValueRef::UTinyInt(i) => ws.write_number(row, col, i),
        ValueRef::USmallInt(i) => ws.write_number(row, col, i),
        ValueRef::UInt(i) => ws.write_number(row, col, i),
        ValueRef::BigInt(i) => ws.write_number(row, col, i as f64),
        ValueRef::UBigInt(i) => ws.write_number(row, col, i as f64),
        ValueRef::HugeInt(i) => ws.write_number(row, col, i as f64),
        ValueRef::UHugeInt(i) => ws.write_number(row, col, i as f64),
        ValueRef::Float(f) if f.is_finite() => ws.write_number(row, col, short_f64(f)),
        ValueRef::Double(f) if f.is_finite() => ws.write_number(row, col, f),
        ValueRef::Decimal(d) => match d.to_string().parse::<f64>() {
            Ok(f) => ws.write_number(row, col, f),
            Err(_) => ws.write_string(row, col, d.to_string()),
        },
        ValueRef::Timestamp(..) | ValueRef::Date32(_) => {
            let s = text(value);
            let format = if matches!(value, ValueRef::Date32(_)) { date } else { datetime };
            match ExcelDateTime::parse_from_str(&s) {
                Ok(dt) => ws.write_datetime_with_format(row, col, &dt, format),
                Err(_) => ws.write_string(row, col, s),
            }
        }
        other => {
            let whole = match other {
                ValueRef::Text(t) => String::from_utf8_lossy(t),
                _ => text(other).into(),
            };
            let shown = truncate_utf16(&whole, EXCEL_MAX_TEXT);
            *cut += usize::from(shown.len() < whole.len());
            ws.write_string(row, col, shown)
        }
    }
    .map(|_| ())
}

// caracteres que a celula mostra no Excel (largura da coluna, secao 19 g)
fn shown_len(value: ValueRef) -> usize {
    match value {
        ValueRef::Null => 0,
        ValueRef::Date32(_) => 10,
        ValueRef::Timestamp(..) => 19,
        ValueRef::Text(t) => String::from_utf8_lossy(t).chars().count(),
        // o formato Geral do Excel mostra ate 11 caracteres de um numero com casas
        ValueRef::Float(_) | ValueRef::Double(_) => json_text(&value_to_json(value)).len().min(11),
        other => json_text(&value_to_json(other)).chars().count(),
    }
}

// largura de cada coluna da ultima aba pelo conteudo (o maior texto, cabecalho incluso, ate 80 caracteres). O arquivo nao
// tem "ajustar ao conteudo" e o autofit do rust_xlsxwriter nao ve as linhas ja gravadas (constant memory): a medida e
// feita enquanto as linhas passam e as larguras entram no arquivo ao salvar
fn fit_columns(wb: &mut Workbook, widths: &[usize]) -> Result<(), String> {
    let ws = wb.worksheets_mut().last_mut().expect("sheet just added");
    for (c, width) in widths.iter().enumerate() {
        ws.set_column_width(c as u16, (*width).min(80) as f64 + 2.0).map_err(xlsx_err)?;
    }
    Ok(())
}

// NIVEL BASICO: Resultado de um SELECT em abas: cabecalho na 1a linha, nova aba "<nome> (2)" a cada
// max_rows linhas de dados. Devolve (nome da aba, linhas de dados) de cada aba criada e quantos textos foram cortados.
#[allow(clippy::too_many_arguments)] // os parametros do SELECT vao junto com ele
pub(crate) fn write_sheets(
    wb: &mut Workbook,
    namer: &mut SheetNamer,
    conn: &Connection,
    base: &str,
    select: &str,
    params: &[duckdb::types::Value],
    max_rows: usize,
    tick: &mut dyn FnMut() -> Result<(), String>,
) -> Result<(Vec<(String, usize)>, usize), String> {
    let bold = Format::new().set_bold();
    let date = Format::new().set_num_format("yyyy-mm-dd");
    let datetime = Format::new().set_num_format("yyyy-mm-dd hh:mm:ss");
    let mut stmt = conn.prepare(select).map_err(|e| format!("{base}: {e}"))?;
    let mut rows = stmt.query(duckdb::params_from_iter(params)).map_err(|e| format!("{base}: {e}"))?;
    let names = rows.as_ref().map(|s| s.column_names()).unwrap_or_default();

    let mut sheets: Vec<(String, usize)> = Vec::new();
    let mut start = |wb: &mut Workbook, sheets: &mut Vec<(String, usize)>| -> Result<(), String> {
        let name = namer.name(base, sheets.len() + 1);
        let ws = wb.add_worksheet_with_constant_memory().map_err(xlsx_err)?;
        ws.set_name(&name).map_err(xlsx_err)?;
        ws.write_row_with_format(0, 0, &names, &bold).map_err(xlsx_err)?;
        ws.set_freeze_panes(1, 0).map_err(xlsx_err)?;
        sheets.push((name, 0));
        Ok(())
    };
    start(wb, &mut sheets)?;
    // cabecalho em negrito: um caractere a mais
    let header: Vec<usize> = names.iter().map(|name| name.chars().count() + 1).collect();
    let mut widths = header.clone();
    let (mut total, mut cut) = (0usize, 0usize);
    while let Some(row) = rows.next().map_err(|e| format!("{base}: {e}"))? {
        if sheets.last().is_some_and(|s| s.1 == max_rows) {
            fit_columns(wb, &widths)?;
            widths = header.clone();
            start(wb, &mut sheets)?;
        }
        let r = sheets.last().map_or(0, |s| s.1) as u32 + 1;
        // constant memory: a aba em uso e sempre a ultima criada
        let ws = wb.worksheets_mut().last_mut().expect("sheet just added");
        for (c, width) in widths.iter_mut().enumerate() {
            let value = row.get_ref(c).map_err(|e| e.to_string())?;
            *width = (*width).max(shown_len(value));
            write_cell(ws, r, c as u16, value, &date, &datetime, &mut cut).map_err(xlsx_err)?;
        }
        sheets.last_mut().expect("sheet just added").1 += 1;
        total += 1;
        if total.is_multiple_of(ROWS_PER_TICK) {
            tick()?;
        }
    }
    fit_columns(wb, &widths)?;
    Ok((sheets, cut))
}

fn csv_field(text: &str) -> String {
    if text.contains([',', '"', '\r', '\n']) {
        format!("\"{}\"", text.replace('"', "\"\""))
    } else {
        text.to_string()
    }
}

// NIVEL BASICO: CSV em UTF-8 com BOM (o Excel reconhece acentos), separador virgula, linhas CRLF
fn write_csv(
    conn: &Connection,
    select: &str,
    params: &[duckdb::types::Value],
    path: &Path,
    tick: &mut dyn FnMut() -> Result<(), String>,
) -> Result<usize, String> {
    let file = std::fs::File::create(path).map_err(|e| e.to_string())?;
    let mut out = std::io::BufWriter::new(file);
    let io = |e: std::io::Error| e.to_string();
    let mut stmt = conn.prepare(select).map_err(|e| e.to_string())?;
    let mut rows = stmt.query(duckdb::params_from_iter(params)).map_err(|e| e.to_string())?;
    let names = rows.as_ref().map(|s| s.column_names()).unwrap_or_default();
    let header: Vec<String> = names.iter().map(|n| csv_field(n)).collect();
    write!(out, "\u{FEFF}{}\r\n", header.join(",")).map_err(io)?;
    let mut count = 0usize;
    while let Some(row) = rows.next().map_err(|e| e.to_string())? {
        let fields: Vec<String> = (0..names.len())
            .map(|c| row.get_ref(c).map(|v| csv_field(&json_text(&value_to_json(v)))))
            .collect::<Result<_, _>>()
            .map_err(|e| e.to_string())?;
        // uma coluna so e vazia: "", porque quem le um CSV pula a linha em branco
        write!(out, "{}\r\n", if fields == [""] { "\"\"".to_string() } else { fields.join(",") }).map_err(io)?;
        count += 1;
        if count.is_multiple_of(ROWS_PER_TICK) {
            tick()?;
        }
    }
    out.flush().map_err(io)?;
    Ok(count)
}

// NIVEL BASICO: Grava numa pasta temporaria propria ".<arquivo>.<pid>-<n>.partial\" ao lado do destino e so no fim
// move o arquivo para o nome escolhido; o destino anterior so e substituido se tudo deu certo. O Cancelar que chega nas
// ultimas linhas (ou com o arquivo ja a fechar) ainda vale: o destino fica como estava
// NIVEL TECNICO: create_dir is atomic and fails if the folder exists, so the folder is ours alone (no
// check-then-create race) and cleaning it up never touches a file of the user; the DuckDB .wal lands inside it
// too. Same folder as the target, so the final rename stays on one disk and replaces the target in one step.
pub(crate) fn via_partial<T>(path: &Path, progress: Progress, write: impl FnOnce(&Path, Progress) -> Result<T, String>) -> Result<T, String> {
    let (dir, file_name) = partial_dir(path)?;
    let partial = dir.join(&file_name);
    let result = write(&partial, &mut *progress).and_then(|summary| {
        progress(1, 1, "")?;
        std::fs::rename(&partial, path).map_err(|e| write_error(path, e))?;
        Ok(summary)
    });
    // so tem o que este processo criou: o resultado (arquivo no lugar, ou o erro da gravacao) e o que vale; uma pasta
    // oculta que nao sair (arquivo preso pelo antivirus) nao tem dado do usuario
    let _ = std::fs::remove_dir_all(&dir);
    result
}

// a pasta temporaria de via_partial, criada, e o nome do arquivo de path
fn partial_dir(path: &Path) -> Result<(PathBuf, String), String> {
    let file_name = path.file_name().ok_or("Invalid file name")?.to_string_lossy().into_owned();
    let mut n = 0u32;
    loop {
        let dir = path.with_file_name(format!(".{file_name}.{}-{n}.partial", std::process::id()));
        match std::fs::create_dir(&dir) {
            Ok(()) => return Ok((dir, file_name)),
            Err(e) if e.kind() == std::io::ErrorKind::AlreadyExists => n += 1,
            Err(e) => return Err(write_error(&dir, e)),
        }
    }
}

// NIVEL BASICO: Arquivo preso por outro programa (o Excel com ele aberto) ou pasta sem permissao: a frase do catalogo
// na barra, o caminho e o texto do sistema na linha de baixo, so no log (padrao dos dialogos, decisao 8). 32 e 33:
// ERROR_SHARING_VIOLATION e ERROR_LOCK_VIOLATION do Windows
fn write_error(path: &Path, e: std::io::Error) -> String {
    let locked = e.kind() == std::io::ErrorKind::PermissionDenied || matches!(e.raw_os_error(), Some(32 | 33));
    format!("{}{}: {e}", if locked { "[[err.cannotWrite]]\n" } else { "" }, path.display())
}

// as tabelas (e views) da conexao, uma fonte cada
pub fn all_tables(conn: &Connection) -> Result<Vec<Source>, String> {
    Ok(list_tables(conn)?.into_iter().map(Source::Table).collect())
}

// NIVEL BASICO: Banco inteiro (Arquivo > Salvar): format = "duckdb", "sqlite" ou "xlsx"
pub fn export_database(conn: &Connection, format: &str, wide: Option<Wide>, path: &Path, progress: Progress) -> Result<Summary, String> {
    write_tables(conn, &all_tables(conn)?, format, wide, path, progress)
}

// NIVEL BASICO: Estas fontes num arquivo, cada uma uma tabela (ou aba) com o nome dela: format = "duckdb", "sqlite" ou "xlsx";
// wide so vale no sqlite. Table ou Query: a fonte com parametros (Rows) passa por export_one_table
pub fn write_tables(conn: &Connection, sources: &[Source], format: &str, wide: Option<Wide>, path: &Path, progress: Progress) -> Result<Summary, String> {
    let n = sources.len();
    if format == "xlsx" {
        return export_workbook(conn, sources, path, progress);
    }
    via_partial(path, progress, |partial, progress| match format {
        "duckdb" => {
            conn.execute_batch(&format!("ATTACH {} AS mdb2sql_out", literal(&partial.to_string_lossy())))
                .map_err(|e| e.to_string())?;
            let copied = sources.iter().enumerate().try_for_each(|(i, source)| {
                let name = source.name();
                progress(i, n, name)?;
                conn.execute_batch(&format!("CREATE TABLE mdb2sql_out.main.{} AS {}", ident(name), source.select()))
                    .map_err(|e| format!("{name}: {e}"))
            });
            // DETACH sempre: sem ele o arquivo fica preso e nao da para renomear nem apagar
            let detached = conn.execute_batch("DETACH mdb2sql_out").map_err(|e| e.to_string());
            copied.and(detached).map(|_| Summary { count: n, ..Default::default() })
        }
        "sqlite" => sqlite_io::export(conn, sources, partial, wide, progress).map(|_| Summary { count: n, ..Default::default() }),
        other => Err(format!("Unknown export format: {other}")),
    })
}

// NIVEL BASICO: Varias fontes num .xlsx so, uma aba por fonte (banco inteiro, resultado da busca em todas as tabelas)
pub fn export_workbook(conn: &Connection, sources: &[Source], path: &Path, progress: Progress) -> Result<Summary, String> {
    let n = sources.len();
    via_partial(path, progress, |partial, progress| {
        let mut wb = Workbook::new();
        let mut namer = SheetNamer::default();
        let mut cut = 0;
        for (i, source) in sources.iter().enumerate() {
            let base = source.name();
            progress(i, n, base)?;
            let mut tick = || progress(i, n, base);
            cut += write_sheets(&mut wb, &mut namer, conn, base, &source.select(), source.params(), EXCEL_MAX_DATA_ROWS, &mut tick)?.1;
        }
        progress(n, n, "[[progress.saving]]")?;
        wb.save(partial).map_err(xlsx_err)?;
        Ok(Summary { count: n, cut })
    })
}

// caracteres que o Windows nao aceita em nome de arquivo viram "_", sem espaco nem ponto no fim; vazio ou nome reservado
// do Windows (CON, PRN, AUX, NUL, COM1-9, LPT1-9) ganha "_" na frente (a regra de CSVNames do Go)
fn safe_file_name(name: &str) -> String {
    let clean: String = name.chars().map(|c| if "<>:\"/\\|?*".contains(c) || c < ' ' { '_' } else { c }).collect();
    let clean = clean.trim_end_matches([' ', '.']);
    let lower = clean.to_ascii_lowercase();
    let device = lower.strip_prefix("com").or_else(|| lower.strip_prefix("lpt")).is_some_and(|n| n.len() == 1 && n != "0" && n.as_bytes()[0].is_ascii_digit());
    if clean.is_empty() || device || ["con", "prn", "aux", "nul"].contains(&lower.as_str()) { format!("_{clean}") } else { clean.to_string() }
}

// NIVEL BASICO: O CSV de cada tabela dentro da pasta: "<tabela>.csv"; um nome ja usado, sem diferenciar maiusculas
// (como os nomes de arquivo), ganha " (2)", " (3)"... (CSVNames e uniqueFold do Go): uma tabela nunca grava o arquivo
// de outra
pub fn csv_files(dir: &Path, tables: &[String]) -> Vec<PathBuf> {
    let mut used = HashSet::new();
    let mut unique = |base: String| {
        let (mut name, mut k) = (base.clone(), 1);
        while !used.insert(name.to_lowercase()) {
            k += 1;
            name = format!("{base} ({k})");
        }
        name
    };
    tables.iter().map(|table| dir.join(format!("{}.csv", unique(safe_file_name(table))))).collect()
}

// NIVEL BASICO: Todas estas fontes em CSV na pasta, um arquivo por tabela. Ficam prontos numa pasta
// temporaria dentro da escolhida e so no fim vao para os seus nomes: cancelada ou com erro no meio, a exportacao nao
// deixa parte dos arquivos nem troca os que ja estavam la (como no Go; 1.5.1)
pub fn export_folder(conn: &Connection, sources: &[Source], dir: &Path, progress: Progress) -> Result<Summary, String> {
    let n = sources.len();
    let files = csv_files(dir, &sources.iter().map(|source| source.name().to_string()).collect::<Vec<_>>());
    let (tmp, _) = partial_dir(&dir.join("csv"))?;
    let staged = |file: &Path| tmp.join(file.file_name().unwrap_or_default());
    let mut kept = false; // o desfazer falhou: a pasta temporaria guarda os arquivos antigos e o erro diz onde ela esta
    let result = (|| {
        for (i, (source, file)) in sources.iter().zip(&files).enumerate() {
            progress(i, n, source.name())?;
            write_csv(conn, &source.select(), source.params(), &staged(file), &mut || progress(i, n, source.name()))?;
        }
        progress(n, n, "")?; // o Cancelar das ultimas linhas, antes de trocar qualquer arquivo
        // arquivo preso por outro programa falha aqui, antes de qualquer troca; so arquivo (uma pasta sumiria com tmp)
        let old = |file: &Path| tmp.join(format!("{}.old", file.file_name().unwrap_or_default().to_string_lossy()));
        let (mut saved, mut placed) = (Vec::new(), Vec::new());
        let moved = files.iter().filter(|file| file.is_file()).try_for_each(|file| {
            std::fs::rename(file, old(file)).map(|_| saved.push(file)).map_err(|e| write_error(file, e))
        });
        let moved = moved.and_then(|_| {
            files.iter().try_for_each(|file| std::fs::rename(staged(file), file).map(|_| placed.push(file)).map_err(|e| write_error(file, e)))
        });
        if moved.is_err() {
            // tenta todos os arquivos, sem parar no primeiro que falhar
            let undone = placed.iter().map(std::fs::remove_file).chain(saved.iter().map(|file| std::fs::rename(old(file), file)));
            kept = undone.fold(false, |failed, step| failed | step.is_err());
        }
        // na linha de baixo da frase do erro: onde ficaram os arquivos antigos
        let kept_in = |e: String| match e.split_once('\n') {
            Some((first, rest)) => format!("{first}\n[[err.oldFilesKept]] {}\n{rest}", tmp.display()),
            None => format!("{e}\n[[err.oldFilesKept]] {}", tmp.display()),
        };
        moved.map_err(|e| if kept { kept_in(e) } else { e })?;
        Ok(Summary { count: n, ..Default::default() })
    })();
    if !kept {
        let _ = std::fs::remove_dir_all(&tmp);
    }
    result
}

// NIVEL BASICO: Tabela atual ou resultado do SQL: format = "csv" ou "xlsx"
pub fn export_source(conn: &Connection, source: &Source, format: &str, path: &Path, progress: Progress) -> Result<Summary, String> {
    let base = source.name().to_string();
    let select = source.select();
    progress(0, 1, &base)?;
    via_partial(path, progress, |partial, progress| match format {
        "csv" => write_csv(conn, &select, source.params(), partial, &mut || progress(0, 1, &base))
            .map(|rows| Summary { count: rows, ..Default::default() }),
        "xlsx" => {
            let mut wb = Workbook::new();
            let mut tick = || progress(0, 1, &base);
            let (sheets, cut) =
                write_sheets(&mut wb, &mut SheetNamer::default(), conn, &base, &select, source.params(), EXCEL_MAX_DATA_ROWS, &mut tick)?;
            progress(1, 1, "[[progress.saving]]")?;
            wb.save(partial).map_err(xlsx_err)?;
            let rows: usize = sheets.iter().map(|s| s.1).sum();
            Ok(Summary { count: rows, cut })
        }
        other => Err(format!("Unknown export format: {other}")),
    })
}

// NIVEL BASICO: Tabela atual, linhas marcadas ou resultado do SQL num arquivo novo de SQLite ou DuckDB com uma tabela so, do
// nome da fonte, pelo gravador do banco inteiro (write_tables). O total e de linhas
// shortcut: marked, found or sorted rows and the SQL result go to a temporary table first (the result runs once), so they
// must fit the DuckDB memory limit; write them straight to the file if one ever does not
pub fn export_one_table(conn: &Connection, source: &Source, format: &str, wide: Option<Wide>, path: &Path, progress: Progress) -> Result<Summary, String> {
    let name = source.name();
    progress(0, 1, name)?;
    if !matches!(source, Source::Table(_)) {
        // a temporaria vem antes na procura do nome e some com a conexao
        let create = format!("CREATE OR REPLACE TEMP TABLE {} AS {}", ident(name), source.select());
        conn.execute(&create, duckdb::params_from_iter(source.params())).map_err(|e| e.to_string())?;
    }
    let rows: i64 = conn.query_row(&format!("SELECT count(*) FROM {}", ident(name)), [], |row| row.get(0)).map_err(|e| e.to_string())?;
    let written = write_tables(conn, &[Source::Table(name.to_string())], format, wide, path, progress)?;
    Ok(Summary { count: rows as usize, ..written })
}
