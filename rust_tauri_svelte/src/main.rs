// NIVEL BASICO: Entry point do app Tauri
// Rust compila este codigo e cria a janela do app usando webview do sistema
// O frontend (Svelte) sera servido dentro desta janela

// NIVEL TECNICO: Prevent console window on Windows release builds
#![cfg_attr(
    all(not(debug_assertions), target_os = "windows"),
    windows_subsystem = "windows"
)]

mod backend;
mod save_dialog; // da janela: a caixa de salvar com varios tipos

use backend::converted::{self, Converted};
use backend::db_manager::{self, ColumnSchema, DBManager, Filter, Found, SqlResult, Step, TablePage, lock};
use backend::display::DisplayWarning;
use backend::export::{self, Source, Summary};
use backend::sqlite_io::Wide;
use backend::terms::{self, Marks, SearchStep, TermHit, TermRows};
use serde::{Deserialize, Serialize};
use std::io::{Read, Write};
use std::path::Path;
use std::sync::atomic::{AtomicBool, AtomicU64, Ordering};
use std::sync::{Arc, Mutex};
use tauri::{AppHandle, Emitter, Manager, State};

// NIVEL BASICO: Resultado da ultima pesquisa de termos: a conexao com as tabelas temporarias dos acertos e as tabelas
// com acerto, na ordem da lista; marks = as marcas de antes que continuam nele (terms_marks)
// NIVEL TECNICO: a clone shares the connection: who reads the result waits only for the other readers of it, and never
// holds the lock of AppState while a query runs. stop interrupts that query
#[derive(Clone)]
struct TermsRun {
    conn: Arc<Mutex<duckdb::Connection>>,
    stop: Arc<duckdb::InterruptHandle>,
    tables: Vec<String>,
    marks: Marks,
}

// NIVEL BASICO: Estado global: banco aberto, pedido de cancelar a exportacao e o SQLite convertido do Access
// NIVEL TECNICO: every lock guards only its own field, held only while it is read or swapped (onda 4: no lock around
// the whole DBManager, which has its own); `switching` keeps one open or close at a time. `exiting` lets the final
// close through after the user answered the question asked on exit
struct AppState {
    db_manager: DBManager,
    switching: Mutex<()>,
    // as configuracoes gravadas (backend::settings), lidas ao abrir; save_setting muda e grava
    settings: Mutex<backend::settings::Settings>,
    cancel_export: AtomicBool,
    // para a consulta que a exportacao esta rodando (stop_export)
    export_interrupt: Mutex<Option<Arc<duckdb::InterruptHandle>>>,
    exporting: AtomicBool, // exportacao em andamento: fechar a janela pergunta antes
    converted: Mutex<Option<Converted>>,
    exiting: AtomicBool,
    // numero da pesquisa em todas as tabelas mais nova: a anterior ve o numero mudar e para entre uma tabela e outra
    search_run: AtomicU64,
    // numero da pesquisa de termos que vale: outra pesquisa, Cancelar, fechar ou abrir um banco mudam o numero; a que
    // estava rodando para e o resultado dela nao e guardado
    terms_run: AtomicU64,
    terms: Mutex<Option<TermsRun>>,
    // para a consulta da pesquisa de termos em andamento (Cancelar no meio de uma tabela grande): (numero, alca)
    terms_interrupt: Mutex<Option<(u64, Arc<duckdb::InterruptHandle>)>>,
    // Linux sem X11: aviso de que a janela esta no Wayland (reserva); None no resto
    display_warning: Option<DisplayWarning>,
}

impl AppState {
    fn new(settings: backend::settings::Settings, display_warning: Option<DisplayWarning>) -> Self {
        AppState {
            db_manager: DBManager::new(),
            switching: Mutex::new(()),
            settings: Mutex::new(settings),
            cancel_export: AtomicBool::new(false),
            export_interrupt: Mutex::new(None),
            exporting: AtomicBool::new(false),
            converted: Mutex::new(None),
            exiting: AtomicBool::new(false),
            search_run: AtomicU64::new(0),
            terms_run: AtomicU64::new(0),
            terms: Mutex::new(None),
            terms_interrupt: Mutex::new(None),
            display_warning,
        }
    }

    // fechar a janela (X, Alt+F4) so e segurado com exportacao em andamento ou SQLite convertido nao salvo, e nunca
    // depois que a interface resolveu e chamou exit_app
    fn holds_close(&self) -> bool {
        let pending = self.exporting.load(Ordering::SeqCst) || lock(&self.converted).is_some();
        !self.exiting.load(Ordering::SeqCst) && pending
    }

    // Cancelar ou outra pesquisa de termos: a que esta em andamento para e o resultado guardado fica. Devolve o numero da
    // proxima
    fn stop_terms(&self) -> u64 {
        let run = self.terms_run.fetch_add(1, Ordering::SeqCst) + 1;
        if let Some((_, handle)) = lock(&self.terms_interrupt).take() {
            handle.interrupt();
        }
        run
    }

    // outro banco (ou nenhum) ou sair: a pesquisa de termos em andamento para e o resultado guardado some; a grade ou a copia
    // que ainda o le para tambem, e ninguem espera por ela
    fn drop_terms(&self) {
        self.stop_terms();
        if let Some(run) = lock(&self.terms).take() {
            run.stop.interrupt();
        }
    }

    fn terms_result(&self) -> Result<TermsRun, String> {
        lock(&self.terms).clone().ok_or_else(|| "[[err.searchCancelled]]".to_string())
    }

    // Cancelar da exportacao: para a consulta que esta rodando; o progresso seguinte ve o pedido, tambem o ultimo, antes de
    // trocar o arquivo
    // shortcut: an interrupt that lands between two queries is lost and the next one runs to its end (the old file still
    // stays); repeat it, as Python does, if someone waits for it
    fn stop_export(&self) {
        self.cancel_export.store(true, Ordering::SeqCst);
        if let Some(handle) = lock(&self.export_interrupt).as_ref() {
            handle.interrupt();
        }
    }

    // daqui em diante o Cancelar para tambem as consultas desta conexao; o que chegou antes ja vale
    fn exports_on(&self, conn: &duckdb::Connection) -> Result<(), String> {
        *lock(&self.export_interrupt) = Some(conn.interrupt_handle());
        if self.cancel_export.load(Ordering::SeqCst) { Err(EXPORT_CANCELLED.to_string()) } else { Ok(()) }
    }
}

const EXPORT_CANCELLED: &str = "[[err.exportCancelled]]";

// a consulta parada no meio (stop_export, drop_terms): o erro do motor vira a frase do catalogo
fn interrupted(error: String, phrase: &str) -> String {
    if error.contains("INTERRUPT Error") { phrase.to_string() } else { error }
}

// NIVEL BASICO: O trabalho de um comando (DuckDB, arquivos, caixa de salvar) roda numa thread de bloqueio, nunca nas
// threads do Tokio que atendem a janela e os outros comandos; um panic vira erro na tela (antes a resposta nao chegava)
async fn blocking<T: Send + 'static>(app: AppHandle, work: impl FnOnce(&AppState, &AppHandle) -> Result<T, String> + Send + 'static) -> Result<T, String> {
    tauri::async_runtime::spawn_blocking(move || work(&app.state::<AppState>(), &app)).await.map_err(|e| e.to_string())?
}

// NIVEL BASICO: Banco aberto: caminho absoluto, tabelas, por qual caminho foi lido e se ha SQLite convertido (as linhas
// de cada tabela vem depois, de table_rows)
#[derive(Serialize)]
struct Opened {
    path: String,
    // arquivo lido de fato: o mesmo `path`, ou o arquivo salvo quando o Access foi reaberto por ele (Salvar nao sugere
    // gravar por cima dele)
    file: String,
    tables: Vec<String>,
    source: String,
    converted: bool,
    // pasta do temporario quando ele ficou ao lado do original: a interface guarda para a limpeza da proxima abertura
    beside: Option<String>,
}

// evento de progresso da exportacao
#[derive(Clone, Serialize)]
struct Progress<'a> {
    done: usize,
    total: usize,
    item: &'a str,
}

// evento de progresso da abertura do Access: step = read (lendo) ou convert (gravando o SQLite)
#[derive(Clone, Serialize)]
struct OpenProgress<'a> {
    step: Step,
    done: usize,
    total: usize,
    item: &'a str,
    id: u64, // o numero da abertura: a tela ignora o andamento atrasado de outra
}

// NIVEL BASICO: Caminho passado na linha de comando (ou "Abrir com" do Windows), senao MDB2SQL_DB_PATH; relativo vale
// contra a pasta de onde o programa foi chamado (o campo do caminho so abre caminho completo)
#[tauri::command]
fn startup_path() -> String {
    let path = std::env::args().nth(1).or_else(|| std::env::var("MDB2SQL_DB_PATH").ok()).unwrap_or_default();
    if path.is_empty() {
        return path;
    }
    std::path::absolute(&path).map(|p| p.to_string_lossy().into_owned()).unwrap_or(path)
}

// NIVEL BASICO: LoadDatabase abre o banco (.accdb/.mdb, .sqlite/.sqlite3/.db, .duckdb). O SQLite convertido e nao
// salvo do banco anterior e apagado quando o novo banco abre (a interface poe a linha no Log).
// saved: o arquivo salvo deste mesmo Access (SQLite ou DuckDB), sem mudanca nos dois (a interface conferiu as chaves de
// file_key): e ele que abre, sem converter de novo nem perguntar ao sair; titulo e caminho na tela continuam os do Access
// NIVEL TECNICO: a long Access import runs off the window (blocking); progress goes as events. The row counts of the
// table list are not waited for here (table_rows, asked after the first table shows)
#[tauri::command]
async fn load_database(app: AppHandle, db_path: String, saved: Option<String>, id: u64) -> Result<Opened, String> {
    blocking(app, move |state, app| {
        state.db_manager.opening.store(id, Ordering::SeqCst); // o numero desta abertura: so o Cancelar dela a para
        let opened = open_database(state, db_path, saved, &mut |step, done, total, item| {
            // progresso so informa: o emit so falha sem a janela (fechando), e ai nao ha a quem mostrar
            let _ = app.emit("open-progress", OpenProgress { step, done, total, item, id });
        })?;
        // o titulo so muda quando a abertura inteira (com a lista) deu certo: uma falha nao deixa o titulo do arquivo novo
        show_title(app, Some(&opened.path));
        Ok(opened)
    })
    .await
}

// NIVEL BASICO: Cancelar da abertura: a conversao do Access para na proxima tabela ([[err.openCancelled]]); o banco de antes fica
#[tauri::command]
fn cancel_open(state: State<'_, AppState>, id: u64) {
    state.db_manager.cancel_open.store(id, Ordering::SeqCst);
}

// NIVEL BASICO: O que load_database faz, sem a janela: abre, troca o estado (pesquisa de termos, convertido) e lista as
// tabelas. Se falhar, o banco anterior e o resultado dele continuam
fn open_database(state: &AppState, db_path: String, saved: Option<String>, progress: &mut dyn FnMut(Step, usize, usize, &str)) -> Result<Opened, String> {
    let _switching = lock(&state.switching);
    let manager = &state.db_manager;
    let path = db_path; // vazio ou relativo: "Arquivo nao encontrado" (a interface manda o vazio para a caixa de escolher)
    let connected = manager.connect(saved.as_deref().unwrap_or(&path), progress)?;
    // abriu: a pesquisa de termos do banco anterior para e some (se falhar, o anterior e o resultado dele continuam)
    state.drop_terms();
    let has_converted = connected.converted.is_some();
    let beside = connected.converted.as_ref().and_then(Converted::beside).map(|dir| dir.to_string_lossy().into_owned());
    *lock(&state.converted) = connected.converted;
    let opened = match saved {
        Some(_) => manager.validate_database_path(&path).unwrap_or(path),
        None => manager.current_path().unwrap_or(path),
    };
    let tables = manager.list_tables()?;
    Ok(Opened {
        file: manager.current_path().unwrap_or_else(|| opened.clone()),
        path: opened,
        tables,
        source: connected.source,
        converted: has_converted,
        beside,
    })
}

// NIVEL BASICO: Coluna Linhas da lista de tabelas, pedida pela interface depois que a lista e a 1a tabela aparecem: as
// linhas de cada tabela, na ordem da lista. null: outro banco abriu ou este fechou no meio (a contagem parou)
// NIVEL TECNICO: the count runs on its own connection after the lock of the open database is released, so opening a
// table, closing or opening another file never waits for it
#[tauri::command]
async fn table_rows(app: AppHandle) -> Result<Option<Vec<Option<i64>>>, String> {
    blocking(app, |state, _| count_rows(state)).await
}

fn count_rows(state: &AppState) -> Result<Option<Vec<Option<i64>>>, String> {
    // a trava do banco aberto so ate preparar a contagem: contar roda sem ela
    Ok(state.db_manager.row_count()?.run())
}

// NIVEL BASICO: Fecha o banco (Arquivo > Fechar); o SQLite convertido que ainda existir e apagado
#[tauri::command]
async fn close_database(app: AppHandle) -> Result<(), String> {
    blocking(app, |state, app| {
        let _switching = lock(&state.switching);
        state.drop_terms();
        lock(&state.converted).take();
        state.db_manager.close();
        show_title(app, None);
        Ok(())
    })
    .await
}

// NIVEL BASICO: Na abertura do app: apaga os SQLite convertidos que uma execucao anterior deixou (o app caiu), nas
// pastas temporarias e nas pastas de originais que a interface guardou; devolve quantos (linha do Log)
#[tauri::command]
async fn clean_stale(app: AppHandle, beside: Vec<String>) -> Result<usize, String> {
    blocking(app, move |_, _| Ok(converted::clean_all(&beside))).await
}

// NIVEL BASICO: Caixa de salvar de Arquivo > Salvar e Salvar como: types = [nome do tipo, extensao] na ordem do app,
// selected = o tipo ja marcado. Devolve [caminho, tipo marcado] ou null (cancelada)
#[tauri::command]
async fn save_dialog(window: tauri::WebviewWindow, title: String, path: String, types: Vec<(String, String)>, selected: usize) -> Result<Option<(String, usize)>, String> {
    blocking(window.app_handle().clone(), move |_, _| {
        let picked = save_dialog::pick(&window, &title, Path::new(&path), &types, selected);
        Ok(picked.map(|(path, index)| (path.to_string_lossy().into_owned(), index)))
    })
    .await
}

// NIVEL BASICO: Apaga o SQLite convertido (banco salvo, ou fechado sem salvar)
#[tauri::command]
async fn discard_converted(app: AppHandle) -> Result<(), String> {
    blocking(app, |state, _| {
        lock(&state.converted).take();
        Ok(())
    })
    .await
}

// NIVEL BASICO: Chave do arquivo (caminho, tamanho e data) para reconhecer o Access ja convertido e salvo; null se o
// arquivo nao existe
#[tauri::command]
async fn file_key(app: AppHandle, path: String) -> Result<Option<String>, String> {
    blocking(app, move |_, _| Ok(converted::file_key(Path::new(&path)))).await
}

// NIVEL BASICO: Sai do app depois que a interface resolveu a exportacao em andamento e o SQLite convertido
#[tauri::command]
fn exit_app(app: AppHandle, state: State<'_, AppState>) {
    state.exiting.store(true, Ordering::SeqCst);
    state.drop_terms(); // pesquisa em andamento: cancela sem perguntar
    state.search_run.fetch_add(1, Ordering::SeqCst);
    lock(&state.converted).take();
    app.exit(0);
}

// NIVEL BASICO: Aviso de X11 indisponivel (Linux), mostrado pela interface ao abrir
#[tauri::command]
fn display_warning(state: State<'_, AppState>) -> Option<DisplayWarning> {
    state.display_warning.clone()
}

// NIVEL BASICO: GetTableData retorna ate `limit` linhas (default 100) a partir da `offset` (paginas) que passam pelos filtros e pela pesquisa e, a
// parte, as linhas marcadas (`marked` = identidades que a tela guarda), com a identidade de cada linha
#[tauri::command]
async fn get_table_data(
    app: AppHandle,
    table_name: String,
    limit: i32,
    offset: i64,
    filters: Vec<Filter>,
    search: String,
    marked: Vec<serde_json::Value>,
    sort: Option<db_manager::Sort>,
) -> Result<TablePage, String> {
    let limit = if limit <= 0 { 100 } else { limit };
    blocking(app, move |state, _| state.db_manager.table_page(&table_name, limit, offset.max(0), &filters, &search, &marked, sort.as_ref())).await
}

// NIVEL BASICO: GetRowCount retorna quantas linhas passam pelos filtros e pela pesquisa (sem nada: o total)
#[tauri::command]
async fn get_row_count(app: AppHandle, table_name: String, filters: Vec<Filter>, search: String) -> Result<i64, String> {
    blocking(app, move |state, _| state.db_manager.get_row_count(&table_name, &filters, &search)).await
}

// NIVEL BASICO: Pesquisa da aba Data em todas as tabelas: cada tabela com linhas achadas e quantas. Uma pesquisa
// nova faz a anterior parar na proxima tabela (digitar t, te, ten nao enfileira tres pesquisas inteiras)
#[tauri::command]
async fn search_all_tables(app: AppHandle, search: String) -> Result<Vec<Found>, String> {
    blocking(app, move |state, _| {
        let run = state.search_run.fetch_add(1, Ordering::SeqCst) + 1;
        state.db_manager.search_tables(&search, &|| state.search_run.load(Ordering::SeqCst) != run)
    })
    .await
}

// NIVEL BASICO: GetTableSchema retorna schema da tabela
#[tauri::command]
async fn get_table_schema(app: AppHandle, table_name: String) -> Result<Vec<ColumnSchema>, String> {
    blocking(app, move |state, _| state.db_manager.shown_schema(&table_name)).await
}

// NIVEL BASICO: SQL da aba SQL (so comandos de leitura), ate `limit` linhas
#[tauri::command]
async fn run_sql(app: AppHandle, sql: String, limit: usize) -> Result<SqlResult, String> {
    blocking(app, move |state, _| state.db_manager.run_sql(&sql, limit.max(1))).await
}

// mesmo arquivo do banco aberto? (exportar por cima dele destruiria a origem)
fn same_file(a: &str, b: &Path) -> bool {
    match (Path::new(a).canonicalize(), b.canonicalize()) {
        (Ok(a), Ok(b)) => a == b,
        _ => false,
    }
}

// NIVEL BASICO: Recusa gravar por cima do arquivo aberto ou do temporario da conversao ([[err.sameFile]])
fn check_target(state: &AppState, target: &Path) -> Result<(), String> {
    let open = state.db_manager.current_path();
    let temp = lock(&state.converted).as_ref().map(|lite| lite.path().to_string_lossy().into_owned());
    if open.into_iter().chain(temp).any(|source| same_file(&source, target)) {
        return Err("[[err.sameFile]]".to_string());
    }
    Ok(())
}

// NIVEL BASICO: Pedido de exportacao da interface. scope: "database" (Arquivo > Salvar e Exportar > Banco inteiro: sqlite,
// duckdb ou xlsx), "converted" (Arquivo > Salvar do Access convertido em SQLite: a copia do temporario),
// "table" (tabela atual; com filtros ou pesquisa, so as linhas que a grade achou; sort = a ordem dela), "marked" (marcadas: ids),
// "schema" (da tabela, ou do banco sem tabela; labels = titulos), "sql" (resultado do SQL), "found" (resultado da
// busca em todas as tabelas, xlsx), "tables" (todas as tabelas em CSV; path = pasta) e "terms" (relatorio da pesquisa de
// termos: xlsx, sqlite, duckdb ou csv numa pasta; marks = so as marcadas). Tabela, marcadas e SQL: csv, xlsx, sqlite, duckdb
#[derive(Default, Deserialize)]
pub(crate) struct ExportRequest {
    pub(crate) scope: String,
    pub(crate) format: String,
    pub(crate) path: String,
    pub(crate) table: Option<String>,
    pub(crate) sql: Option<String>,
    #[serde(default)]
    pub(crate) filters: Vec<Filter>,
    #[serde(default)]
    pub(crate) search: String,
    pub(crate) sort: Option<db_manager::Sort>,
    #[serde(default)]
    pub(crate) ids: Vec<serde_json::Value>,
    #[serde(default)]
    pub(crate) labels: Vec<String>,
    #[serde(default)]
    pub(crate) marks: Marks,
    // a resposta da pergunta dos inteiros que nao cabem no SQLite ("limit" ou "text"); sem ela a gravacao para e a tela pergunta
    pub(crate) wide: Option<Wide>,
}

// marca "exportando" enquanto vive (fechar a janela pergunta antes de sair)
struct Exporting<'a>(&'a AtomicBool);

impl Drop for Exporting<'_> {
    fn drop(&mut self) {
        self.0.store(false, Ordering::SeqCst);
    }
}

// NIVEL BASICO: Exporta (ou salva o banco) conforme o pedido
// NIVEL TECNICO: runs on its own DuckDB connection, so the grid keeps working; progress goes as
// "export-progress" events and cancel_export stops it: the query that is running, or the next table or 10.000 rows
#[tauri::command]
async fn export(app: AppHandle, request: ExportRequest) -> Result<Summary, String> {
    blocking(app, move |state, app| export_request(state, app, &request)).await
}

fn arm_export(state: &AppState) -> Exporting<'_> {
    lock(&state.export_interrupt).take(); // a da exportacao de antes
    state.cancel_export.store(false, Ordering::SeqCst);
    state.exporting.store(true, Ordering::SeqCst);
    Exporting(&state.exporting)
}

// "exportando" e o Cancelar zerado ANTES da copia do SQLite que export_connection faz (segundos): o progresso e o
// Cancelar valem ja nela (`only` copia so a tabela pedida; None copia todas as que faltam; skip_unreadable: passa pela view
// que nao se le)
fn start_export<'a>(
    state: &'a AppState,
    only: Option<&str>,
    skip_unreadable: bool,
    progress: &mut dyn FnMut(usize, usize, &str) -> Result<(), String>,
) -> Result<(duckdb::Connection, Exporting<'a>), String> {
    let exporting = arm_export(state);
    let conn = state.db_manager.export_connection_only(only, skip_unreadable, progress)?;
    state.exports_on(&conn)?;
    Ok((conn, exporting))
}

fn export_request(state: &AppState, app: &AppHandle, request: &ExportRequest) -> Result<Summary, String> {
    let cancelled = || state.cancel_export.load(Ordering::SeqCst);
    let mut progress = |done: usize, total: usize, item: &str| -> Result<(), String> {
        if cancelled() {
            return Err(EXPORT_CANCELLED.to_string());
        }
        // progresso so informa: o emit so falha sem a janela (fechando), e ai nao ha a quem mostrar
        let _ = app.emit("export-progress", Progress { done, total, item });
        Ok(())
    };
    export_work(state, request, &mut progress)
}

fn export_work(
    state: &AppState,
    request: &ExportRequest,
    progress: &mut dyn FnMut(usize, usize, &str) -> Result<(), String>,
) -> Result<Summary, String> {
    write_export(state, request, progress).map_err(|e| interrupted(e, EXPORT_CANCELLED))
}

fn write_export(
    state: &AppState,
    request: &ExportRequest,
    progress: &mut dyn FnMut(usize, usize, &str) -> Result<(), String>,
) -> Result<Summary, String> {
    let target = Path::new(&request.path);
    check_target(state, target)?;
    let cancelled = || state.cancel_export.load(Ordering::SeqCst);
    let format = request.format.as_str();
    match request.scope.as_str() {
        // Arquivo > Salvar do Access convertido em SQLite: copia o temporario (a caixa de salvar ja perguntou se
        // substitui); ele continua ate a interface dizer que o banco esta salvo (discard_converted)
        "converted" => {
            let _exporting = arm_export(state);
            return save_converted(state, target, progress);
        }
        "terms" => {
            let _exporting = arm_export(state);
            let run = state.terms_result()?;
            let conn = lock(&run.conn);
            state.exports_on(&conn)?;
            let sources = terms::report(&conn, &run.tables, &request.marks)?;
            return match format {
                "csv" => export::export_folder(&conn, &sources, target, progress),
                _ => export::write_tables(&conn, &sources, format, request.wide, target, progress),
            };
        }
        _ => {}
    }
    let table = || request.table.clone().ok_or("No table selected");
    let only = match request.scope.as_str() {
        "table" | "marked" => Some(table()?),
        "schema" => request.table.clone(),
        "database" | "sql" | "found" | "tables" => None,
        other => return Err(format!("Unknown export scope: {other}")),
    };
    // a view que nao se le (412) so para a exportacao que a le: a do SQL, a da busca e a do esquema passam por ela
    let skip_unreadable = matches!(request.scope.as_str(), "sql" | "found" | "schema");
    let (conn, _exporting) = start_export(state, only.as_deref(), skip_unreadable, progress)?;
    // SQLite e DuckDB: um arquivo com uma tabela so
    let one_table = matches!(format, "sqlite" | "duckdb");
    let write = |source: &Source, progress: export::Progress| match one_table {
        true => export::export_one_table(&conn, source, format, request.wide, target, progress),
        false => export::export_source(&conn, source, format, target, progress),
    };
    match request.scope.as_str() {
        "database" => export::export_database(&conn, format, request.wide, target, progress),
        "table" => {
            let table = table()?;
            let source = if request.filters.is_empty() && request.search.trim().is_empty() && request.sort.is_none() {
                Source::Table(table)
            } else {
                let (mut filter, params) = state.db_manager.rows_where(&table, &request.filters, &request.search)?;
                if let Some(sort) = &request.sort {
                    filter += &state.db_manager.grid_order(&table, sort)?;
                }
                Source::Rows(table, filter, params)
            };
            write(&source, progress)
        }
        "marked" => {
            let table = table()?;
            let (filter, params) = state.db_manager.marked_where(&table, &request.ids)?;
            write(&Source::Rows(table, filter, params), progress)
        }
        "schema" => {
            let name = target.file_stem().map_or("schema".into(), |stem| stem.to_string_lossy().into_owned());
            let select = state.db_manager.schema_select(request.table.as_deref(), &request.labels)?;
            export::export_source(&conn, &Source::Query(name, select), format, target, progress)
        }
        "sql" => {
            let sql = request.sql.clone().ok_or("No SQL to export")?;
            state.db_manager.check_read_only(&sql)?;
            if one_table {
                return write(&Source::Query("query".to_string(), state.db_manager.sql_select(&sql)?), progress);
            }
            // como na aba SQL: o que o resultado rodar e desfeito no fim
            db_manager::rolled_back(&conn, |_| write(&Source::Sql(sql), progress))
        }
        "found" => {
            // as tabelas que a busca acha e, de cada uma, as linhas achadas (a mesma regra da grade)
            let sources = {
                let manager = &state.db_manager;
                let found = manager.search_tables(&request.search, &cancelled);
                let found = found.map_err(|e| if cancelled() { EXPORT_CANCELLED.to_string() } else { e })?;
                let rows = |f: Found| manager.rows_where(&f.table, &[], &request.search).map(|(filter, params)| Source::Rows(f.table, filter, params));
                found.into_iter().map(rows).collect::<Result<Vec<_>, _>>()?
            };
            export::export_workbook(&conn, &sources, target, progress)
        }
        "tables" => export::export_folder(&conn, &export::all_tables(&conn)?, target, progress),
        other => Err(format!("Unknown export scope: {other}")),
    }
}

// NIVEL BASICO: Arquivo > Salvar do Access convertido em SQLite: copia o temporario pela gravacao segura (via_partial:
// nada pela metade no destino). So os bytes: fs::copy levava para o arquivo do usuario a permissao do temporario no Linux
// (0600: mais ninguem lia o arquivo salvo)
fn save_converted(state: &AppState, target: &Path, progress: &mut dyn FnMut(usize, usize, &str) -> Result<(), String>) -> Result<Summary, String> {
    // o caminho sai do lock antes de copiar: o X da janela (on_window_event) le o mesmo lock na thread da interface
    let source = lock(&state.converted).as_ref().ok_or("[[err.noConverted]]")?.path().to_path_buf();
    progress(0, 1, "")?; // "Salvando em <arquivo>" ja diz qual; a chamada so confere o Cancelar
    let text = |e: std::io::Error| e.to_string();
    export::via_partial(target, progress, |partial, progress| {
        let (mut from, mut to) = (std::fs::File::open(&source).map_err(text)?, std::fs::File::create(partial).map_err(text)?);
        let mut block = vec![0; 1 << 20];
        loop {
            let n = from.read(&mut block).map_err(text)?;
            if n == 0 {
                return Ok(Summary { count: 1, ..Default::default() });
            }
            to.write_all(&block[..n]).map_err(text)?;
            progress(0, 1, "")?; // o Cancelar vale a cada 1 MiB
        }
    })
}

// NIVEL BASICO: Exportacao para pasta ("tables" e o relatorio de termos em CSV): quantos dos arquivos que ela grava ja
// existem ali (a interface pergunta uma vez so se substitui)
#[tauri::command]
async fn export_existing(app: AppHandle, request: ExportRequest) -> Result<usize, String> {
    blocking(app, move |state, _| {
        let names = match request.scope.as_str() {
            // relatorio: um arquivo por tabela com acerto (ou com marca), com o nome dela
            "terms" => terms::report_tables(&state.terms_result()?.tables, &request.marks),
            _ => state.db_manager.list_tables()?,
        };
        Ok(export::csv_files(Path::new(&request.path), &names).iter().filter(|file| file.exists()).count())
    })
    .await
}

#[tauri::command]
fn cancel_export(state: State<'_, AppState>) {
    state.stop_export();
}

// NIVEL BASICO: Pesquisa de termos (aba Termos): cada termo x tabela com acerto e quantas linhas. table = so esta
// tabela; sem ela, todas. before = as etapas anteriores (No resultado): so as linhas que passaram por elas. marks = as linhas
// marcadas, para guardar as que continuam no resultado (terms_marks). O progresso vai como eventos "terms-progress";
// cancel_terms (ou outra pesquisa) para
// NIVEL TECNICO: runs on a connection of its own, which stays in the state with the terms for the grid, the copy and
// the report; an older result is dropped only when the new one arrives, so a cancelled search changes nothing
#[tauri::command]
async fn search_terms(app: AppHandle, before: Option<Vec<SearchStep>>, terms: Vec<String>, ignore: terms::Ignore, whole: bool, table: Option<String>, marks: Option<Marks>) -> Result<Vec<TermHit>, String> {
    blocking(app, move |state, app| {
        let steps = [before.unwrap_or_default(), vec![SearchStep { terms, ignore, whole }]].concat();
        // progresso so informa: o emit so falha sem a janela (fechando), e ai nao ha a quem mostrar
        terms_request(state, &steps, table, &marks.unwrap_or_default(), &mut |done, total, item| drop(app.emit("terms-progress", Progress { done, total, item })))
    })
    .await
}

// a pesquisa sem a janela (os testes a executam), a da ultima etapa de `steps`: `shown` recebe o progresso, da copia do
// SQLite e de cada tabela
fn terms_request(state: &AppState, steps: &[SearchStep], table: Option<String>, marks: &Marks, shown: &mut dyn FnMut(usize, usize, &str)) -> Result<Vec<TermHit>, String> {
    let (last, before) = steps.split_last().ok_or("No search step")?;
    let run = state.stop_terms();
    let stopped = || state.terms_run.load(Ordering::SeqCst) != run;
    let cancelled = || "[[err.searchCancelled]]".to_string();
    let tables = match &table {
        Some(table) => vec![table.clone()],
        None => state.db_manager.list_tables()?,
    };
    let mut progress = |done: usize, total: usize, item: &str| -> Result<(), String> {
        if stopped() {
            return Err(cancelled());
        }
        shown(done, total, item);
        Ok(())
    };
    let conn = state.db_manager.export_connection_only(table.as_deref(), true, &mut progress)?;
    *lock(&state.terms_interrupt) = Some((run, conn.interrupt_handle()));
    let earlier = before.iter().try_for_each(|step| terms::add_step(&conn, &step.terms, step.ignore, step.whole));
    let hits = earlier.and_then(|()| terms::search(&conn, &last.terms, last.ignore, last.whole, &tables, &mut progress));
    let found = hits.and_then(|hits| {
        // os acertos vem agrupados por tabela, na ordem da lista; a tabela que so passou pelas etapas anteriores (0) fica de fora
        let mut with_hits: Vec<String> = hits.iter().filter(|hit| hit.count > 0).map(|hit| hit.table.clone()).collect();
        with_hits.dedup();
        let marks = terms::kept_marks(&conn, &with_hits, marks)?;
        Ok((hits, with_hits, marks))
    });
    lock(&state.terms_interrupt).take_if(|(owner, _)| *owner == run);
    // consulta interrompida no meio: o erro do motor vira "Pesquisa cancelada"
    let (hits, tables, marks) = found.map_err(|e| if stopped() { cancelled() } else { e })?;
    let mut slot = lock(&state.terms);
    if stopped() {
        return Err(cancelled());
    }
    let stop = conn.interrupt_handle();
    *slot = Some(TermsRun { conn: Arc::new(Mutex::new(conn)), stop, tables, marks });
    Ok(hits)
}

// NIVEL BASICO: As linhas marcadas que a ultima pesquisa de termos guardou: das que search_terms recebeu, as que continuam
// no resultado
#[tauri::command]
async fn terms_marks(app: AppHandle) -> Result<Marks, String> {
    blocking(app, |state, _| Ok(lock(&state.terms).as_ref().map(|run| run.marks.clone()).unwrap_or_default())).await
}

#[tauri::command]
fn cancel_terms(state: State<'_, AppState>) {
    state.stop_terms();
}

// NIVEL BASICO: Linhas achadas de uma tabela na ultima pesquisa de termos: so as colunas da tabela, cada linha uma vez;
// ate `limit` linhas (0 = todas, para copiar); marked = so as marcadas
#[tauri::command]
async fn terms_rows(app: AppHandle, table: String, limit: usize, marked: Option<Vec<serde_json::Value>>) -> Result<TermRows, String> {
    blocking(app, move |state, _| found_rows(state, &table, limit, &marked.unwrap_or_default())).await
}

// as linhas sem a janela (os testes a executam); sair, fechar ou abrir outro banco (drop_terms) para no meio
fn found_rows(state: &AppState, table: &str, limit: usize, marked: &[serde_json::Value]) -> Result<TermRows, String> {
    let run = state.terms_result()?;
    let conn = lock(&run.conn);
    terms::rows(&conn, table, if limit == 0 { usize::MAX } else { limit }, marked).map_err(|e| interrupted(e, "[[err.searchCancelled]]"))
}

// Barra de titulo da janela; a versao vem do Cargo.toml (fonte unica). tauri.conf.json repete o texto para a janela
// ja nascer com ele (cargo test confere)
const WINDOW_TITLE: &str = concat!("mdb2sql ", env!("CARGO_PKG_VERSION"), " - Rust");

// NIVEL BASICO: Titulo das 4 versoes: "{arquivo} - mdb2sql 1.5.5 - Rust" com banco aberto, "mdb2sql 1.5.5 - Rust" sem
fn window_title(path: Option<&str>) -> String {
    match path.and_then(|p| Path::new(p).file_name()) {
        Some(name) => format!("{} - {WINDOW_TITLE}", name.to_string_lossy()),
        None => WINDOW_TITLE.to_string(),
    }
}

fn show_title(app: &AppHandle, path: Option<&str>) {
    if let Some(window) = app.get_webview_window("main") {
        // so o texto da barra de titulo: falha so sem a janela (fechando)
        let _ = window.set_title(&window_title(path));
    }
}

// Os dois unicos enderecos que o app abre no navegador; capabilities/default.json libera so estes
// para o plugin opener (cargo test confere que as duas listas sao iguais)
const LINKS: [(&str, &str); 2] = [
    ("GitHub", "https://github.com/mauriciomenon/mdb2sql"),
    ("GitLab", "https://gitlab.com/mauricio.menon/mdb2sql"),
];

// motor da janela de cada sistema (o Tauri usa o webview do sistema)
const WEBVIEW: &str = if cfg!(windows) { "WebView2" } else if cfg!(target_os = "macos") { "WKWebView" } else { "WebKitGTK" };

// NIVEL BASICO: Dados do dialogo Sobre (secao 18 b, igual nas 4): versao, commit e data do build, a linha de runtime e
// as ferramentas com as versoes reais. As frases ficam nos catalogos de idioma da interface
#[derive(Serialize)]
struct About {
    version: &'static str,
    // "commit <hash de 40 digitos>" no build oficial, "dev" fora dele
    build: &'static str,
    // "AAAA-MM-DDTHH:MM" do build oficial, ao lado do nome no Sobre (dono 15/12); "" fora dele
    built: &'static str,
    runtime: String,
    tools: String,
    author: &'static str,
    links: [(&'static str, &'static str); 2],
}

// NIVEL TECNICO: The version comes from Cargo.toml (single source), commit and date from the official build
// (build.rs). Runtime versions are read when the dialog opens; Svelte reports its own version from the webview,
// the Rust compiler version is captured by build.rs
#[tauri::command]
fn about(svelte_version: String) -> About {
    let duckdb = duckdb::Connection::open_in_memory()
        .and_then(|conn| conn.query_row("SELECT version()", [], |row| row.get::<_, String>(0)))
        .map(|v| v.trim_start_matches('v').to_string())
        .unwrap_or_else(|e| format!("? ({e})"));
    let webview = tauri::webview_version().unwrap_or_else(|_| "?".to_string());
    About {
        version: env!("CARGO_PKG_VERSION"),
        build: env!("BUILD_LABEL"),
        built: env!("BUILD_TIME"),
        runtime: format!("Rust {}, Tauri {}, Svelte {svelte_version}, {WEBVIEW} {webview}", env!("RUSTC_VERSION"), tauri::VERSION),
        // ordem do app: SQLite antes de DuckDB
        tools: format!("SQLite {}, DuckDB {duckdb}, mdbtools {}", rusqlite::version(), backend::access::MDBTOOLS_VERSION),
        author: "Mauricio Menon",
        links: LINKS,
    }
}

// NIVEL BASICO: Grava uma configuracao (value None ou vazio: volta ao padrao) no arquivo de backend::settings
// (blocking: grava o arquivo fora da thread da janela, como os outros comandos; revisao 1.4.1)
#[tauri::command]
async fn save_setting(app: AppHandle, key: String, value: Option<String>) -> Result<(), String> {
    blocking(app, move |state, _| {
        let Some(path) = backend::settings::path() else { return Ok(()) };
        let mut all = lock(&state.settings);
        match value.filter(|v| !v.is_empty()) {
            Some(v) => all.insert(key, v),
            None => all.remove(&key),
        };
        backend::settings::save(&path, &all)
    })
    .await
}

// NIVEL BASICO: Pasta em que Arquivo > Abrir comeca: a das Preferencias, senao Downloads, senao a do usuario
#[tauri::command]
async fn open_dir(app: AppHandle) -> Result<String, String> {
    blocking(app, |state, app| {
        let chosen = lock(&state.settings).get("mdb2sql.defaultDir").cloned().unwrap_or_default();
        Ok(backend::settings::default_open_dir(&chosen, app.path().download_dir().ok(), app.path().home_dir().ok()).to_string_lossy().into_owned())
    })
    .await
}

fn main() {
    // NIVEL BASICO: Builder pattern cria app Tauri
    // invoke_handler registra comandos disponiveis para frontend
    // run() inicia event loop (janela fica aberta ate fechar)

    // Linux: X11 primeiro, Wayland de reserva (antes do GTK iniciar); sem nenhum dos dois o processo sai aqui
    let x11_warning = backend::display::apply();

    // os SQLite convertidos que uma execucao anterior deixou (o app caiu) somem quando a interface abre: clean_stale

    // as configuracoes vao para a pagina antes dela rodar (window.__MDB2SQL_SETTINGS__)
    let settings = backend::settings::path().map(|p| backend::settings::load(&p)).unwrap_or_default();
    let settings_script = backend::settings::init_script(&settings);

    tauri::Builder::default()
        .plugin(tauri::plugin::Builder::<tauri::Wry, ()>::new("mdb2sql-settings").js_init_script(settings_script).build())
        .plugin(tauri_plugin_dialog::init())
        .plugin(tauri_plugin_opener::init())
        .manage(AppState::new(settings, x11_warning))
        .invoke_handler(tauri::generate_handler![
            startup_path,
            load_database,
            table_rows,
            close_database,
            clean_stale,
            save_dialog,
            discard_converted,
            file_key,
            exit_app,
            display_warning,
            get_table_data,
            get_row_count,
            search_all_tables,
            get_table_schema,
            run_sql,
            export,
            export_existing,
            cancel_export,
            cancel_open,
            search_terms,
            cancel_terms,
            terms_marks,
            terms_rows,
            save_setting,
            open_dir,
            about
        ])
        // fechar a janela (X, Alt+F4) com exportacao em andamento ou SQLite convertido nao salvo: a interface pergunta
        // (Voltar / Sair; Salvar / Voltar / Sair) e chama exit_app
        .on_window_event(|window, event| {
            if let tauri::WindowEvent::CloseRequested { api, .. } = event {
                if window.state::<AppState>().holds_close() {
                    api.prevent_close();
                    // sem o evento a interface nao pergunta e a janela nunca fecharia: sai (a saida apaga o temporario)
                    if window.emit("close-requested", ()).is_err() {
                        window.app_handle().exit(0);
                    }
                }
            }
        })
        .setup(|app| {
            // NIVEL TECNICO: Setup hook, executa antes de mostrar janela
            let window = app.get_webview_window("main").expect("main window");
            window.set_title(WINDOW_TITLE)?;
            #[cfg(debug_assertions)]
            window.open_devtools();
            Ok(())
        })
        .build(tauri::generate_context!())
        .expect("error while building tauri application")
        .run(|app, event| {
            // saida por qualquer caminho: nada de temporario orfao deste processo
            if let tauri::RunEvent::Exit = event {
                lock(&app.state::<AppState>().converted).take();
                for dir in converted::temp_dirs(None) {
                    converted::remove_own(&dir);
                }
            }
        });
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn about_has_version_build_stack_engines_and_links() {
        let about = about("5.0.0".to_string());
        assert_eq!(about.version, "1.5.11");
        // secao 18 b: "commit <40 digitos hex>" no build oficial (dono 16/12: sem a data, que fica ao lado do nome), "dev" fora
        // dele (nada de "Build 552")
        let official = about.build.strip_prefix("commit ").is_some_and(|hash| hash.len() == 40 && hash.chars().all(|c| c.is_ascii_hexdigit()));
        assert!(about.build == "dev" || official, "{}", about.build);
        // 1.5.4: a hora do build ("AAAA-MM-DDTHH:MM") so no build oficial
        let built = about.built.as_bytes();
        assert!(built.is_empty() || (built.len() == 16 && built[10] == b'T' && built[13] == b':'), "{}", about.built);
        // uma linha de runtime so; ferramentas com as versoes reais, sem o "v" do DuckDB
        let runtime = format!("Rust {}, Tauri {}, Svelte 5.0.0, {WEBVIEW} ", env!("RUSTC_VERSION"), tauri::VERSION);
        assert!(about.runtime.starts_with(&runtime) && !about.runtime.contains("unknown"), "{}", about.runtime);
        assert!(about.runtime.starts_with("Rust 1.") && about.runtime.contains(", Tauri 2."), "{}", about.runtime);
        let tools = about.tools.split(", ").map(|t| t.split_once(' ').unwrap()).collect::<Vec<_>>();
        assert_eq!(tools.iter().map(|t| t.0).collect::<Vec<_>>(), ["SQLite", "DuckDB", "mdbtools"], "{}", about.tools);
        assert!(tools.iter().all(|t| t.1.split('.').count() == 3 && t.1.chars().next().unwrap().is_ascii_digit()), "{}", about.tools);
        assert_eq!(tools[2].1, "1.0.1");
        assert_eq!(about.author, "Mauricio Menon");
        assert_eq!(
            about.links,
            [
                ("GitHub", "https://github.com/mauriciomenon/mdb2sql"),
                ("GitLab", "https://gitlab.com/mauricio.menon/mdb2sql")
            ]
        );
    }

    // o build oficial (MDB2SQL_REQUIRE_MDBTOOLS=1, scripts de build) sempre leva o mdbtools dentro do exe
    #[test]
    fn official_build_embeds_mdbtools() {
        if option_env!("MDB2SQL_REQUIRE_MDBTOOLS") == Some("1") {
            assert!(backend::access::mdbtools_embedded());
        }
    }

    // o plugin opener so pode abrir os links do Sobre e a ajuda de X11: nada de abrir URL ou arquivo qualquer
    #[test]
    fn opener_is_allowed_only_for_the_about_links() {
        let text = std::fs::read_to_string("capabilities/default.json").unwrap();
        let conf: serde_json::Value = serde_json::from_str(&text).unwrap();
        let opener: Vec<&serde_json::Value> = conf["permissions"]
            .as_array()
            .unwrap()
            .iter()
            .filter(|p| p.to_string().contains("opener") || p.to_string().contains("shell"))
            .collect();
        // os dois links do Sobre e a ajuda do aviso de X11 (Linux)
        let mut urls: Vec<&str> = LINKS.iter().map(|(_, url)| *url).collect();
        urls.push(backend::display::HELP_LINK);
        let expected = serde_json::json!({
            "identifier": "opener:allow-open-url",
            "allow": urls.iter().map(|url| serde_json::json!({ "url": url })).collect::<Vec<_>>(),
        });
        assert_eq!(opener, [&expected]);
        assert!(urls.iter().all(|url| url.starts_with("https://") && !url.contains('*')));
    }

    // padrao item 3: "{arquivo} - mdb2sql 1.5.11 - Rust" com arquivo aberto, "mdb2sql 1.5.11 - Rust" sem; a janela ja nasce
    // com o titulo sem arquivo (tauri.conf.json), nunca com outro texto antes do setup
    #[test]
    fn window_title_is_short_and_shows_the_version() {
        assert_eq!(WINDOW_TITLE, "mdb2sql 1.5.11 - Rust");
        assert_eq!(WINDOW_TITLE, format!("mdb2sql {} - Rust", env!("CARGO_PKG_VERSION")));
        assert_eq!(window_title(None), "mdb2sql 1.5.11 - Rust");
        if cfg!(windows) {
            assert_eq!(window_title(Some(r"C:\dados\sample.accdb")), "sample.accdb - mdb2sql 1.5.11 - Rust");
        }
        assert_eq!(window_title(Some("/home/u/x y.sqlite")), "x y.sqlite - mdb2sql 1.5.11 - Rust");
        let conf: serde_json::Value = serde_json::from_str(&std::fs::read_to_string("tauri.conf.json").unwrap()).unwrap();
        assert_eq!(conf["app"]["windows"][0]["title"], WINDOW_TITLE);
    }

    // padrao item 5: o mesmo mdb2sql.ico nas 4 versoes (exe, janela e instaladores); os PNG saem do mesmo desenho
    // (cargo tauri icon com o mdb2sql.png de 1024 px). Fora do repositorio inteiro (so esta pasta) o teste so confere o ico
    #[test]
    fn icon_is_the_shared_mdb2sql_ico() {
        let ico = std::fs::read("icons/icon.ico").unwrap();
        assert_eq!(u16::from_le_bytes([ico[4], ico[5]]), 7, "16, 24, 32, 48, 64, 128 e 256 px");
        for other in [
            "../python_pyqt6/src/resources/mdb2sql.ico",
            "../zig_imgui/assets/mdb2sql.ico",
            "../go_wails_react/build/windows/icon.ico",
            "../cpp_qt6/resources/mdb2sql.ico",
        ] {
            if let Ok(shared) = std::fs::read(other) {
                assert!(shared == ico, "icons/icon.ico differs from {other}");
            }
        }
    }

    // Cargo.toml e a fonte unica: tauri.conf.json herda dele quando nao tem "version"
    #[test]
    fn versions_agree_with_cargo_toml() {
        let json = |path: &str| -> serde_json::Value {
            let text = std::fs::read_to_string(path).unwrap_or_else(|e| panic!("{path}: {e}"));
            serde_json::from_str(&text).unwrap_or_else(|e| panic!("{path}: {e}"))
        };
        let version = env!("CARGO_PKG_VERSION");
        if let Some(conf) = json("tauri.conf.json").get("version") {
            assert_eq!(conf, version, "tauri.conf.json");
        }
        assert_eq!(json("ui/package.json")["version"], version, "ui/package.json");
    }

    // GPL v2 ou posterior: texto integral no LICENSE (vai no zip e nos instaladores) e metadados; a linha do
    // Sobre esta nos catalogos de idioma (ui/src/i18n.test.js)
    #[test]
    fn license_is_gpl2_or_later_everywhere() {
        let text = std::fs::read_to_string("LICENSE").unwrap();
        let mut lines = text.lines().map(str::trim);
        assert_eq!(lines.next(), Some("GNU GENERAL PUBLIC LICENSE"));
        assert!(lines.next().unwrap().starts_with("Version 2, June 1991"));
        assert_eq!(env!("CARGO_PKG_LICENSE"), "GPL-2.0-or-later");
        let json = |path: &str| -> serde_json::Value {
            serde_json::from_str(&std::fs::read_to_string(path).unwrap()).unwrap()
        };
        assert_eq!(json("ui/package.json")["license"], "GPL-2.0-or-later");
        let bundle = &json("tauri.conf.json")["bundle"];
        assert_eq!(bundle["license"], "GPL-2.0-or-later");
        assert_eq!(bundle["resources"], serde_json::json!(["LICENSE"]));
    }
}
