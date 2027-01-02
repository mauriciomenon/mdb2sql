// Gerenciador de conexao DuckDB (C API) - abre banco, lista tabelas, pagina, conta, schema
// !T: DuckDB connection manager over libduckdb's C API; mirrors python_pyqt6/src/backend/db_manager.py
//
// Uma instancia DuckDB em memoria vive o programa inteiro (a conexao nunca e trocada, entao
// duckdb_interrupt pode ser chamado de outra thread a qualquer momento). O arquivo aberto entra
// como o banco "src" (ATTACH ... READ_ONLY; o Access vira um banco em memoria com esse nome).

const std = @import("std");
const c = @import("duckdb_c");
pub const query = @import("query.zig");
pub const worker = @import("worker.zig");
pub const csv = @import("csv.zig");
pub const about = @import("about.zig");
pub const capture = @import("capture.zig");
pub const gridtools = @import("gridtools.zig");
pub const xlsx = @import("xlsx.zig");
pub const exporter = @import("exporter.zig");
pub const terms = @import("terms.zig");
pub const steps = @import("steps.zig");
pub const marks = @import("marks.zig");
pub const access = @import("access.zig");
pub const settings = @import("settings.zig");
pub const i18n = @import("i18n.zig");
pub const log = @import("log.zig");
pub const display = @import("display.zig");
pub const screen = @import("screen.zig");
pub const crashlog = @import("crashlog.zig");
const Allocator = std.mem.Allocator;

pub const Error = error{ DuckDb, Canceled, SqlReadOnly } || query.BuildError || query.PathError;

// !T: The SQL tab only reads. The kind of a statement is the one DuckDB gives after preparing it (never its text):
// queries (SELECT, WITH, VALUES, SHOW, DESCRIBE, SUMMARIZE and the PRAGMAs that DuckDB rewrites into a query) and
// EXPLAIN are read; everything else (CREATE, INSERT, UPDATE, DELETE, DROP, ALTER, COPY, ATTACH, SET, a PRAGMA that
// sets something, CALL, LOAD, transactions...) is refused before it runs.
// MULTI is a PIVOT without its list of values (DuckDB first creates a type from the values): it runs in a read-only
// transaction that is rolled back, as in the other three (1.5.1).
pub fn readsOnly(ty: c.duckdb_statement_type) bool {
    return ty == c.DUCKDB_STATEMENT_TYPE_SELECT or ty == c.DUCKDB_STATEMENT_TYPE_EXPLAIN or ty == c.DUCKDB_STATEMENT_TYPE_MULTI;
}

// !T: The format written in the file itself (its first bytes), not in its name: SQLite or DuckDB; null = neither
pub fn fileFormat(io: std.Io, path: []const u8) ?Source {
    var hb: [16]u8 = undefined;
    const h = std.Io.Dir.cwd().readFile(io, path, &hb) catch return null;
    if (std.mem.eql(u8, h, "SQLite format 3\x00")) return .sqlite;
    if (h.len >= 12 and std.mem.eql(u8, h[8..12], "DUCK")) return .duckdb;
    return null;
}

test "the format of a saved file comes from its first bytes (a DuckDB is not called SQLite)" {
    var tmp = t.tmpDir(.{});
    defer tmp.cleanup();
    var b1: [256]u8 = undefined;
    var b2: [256]u8 = undefined;
    const duck = tmpPath(&b1, &tmp, "f.duckdb");
    const lite = tmpPath(&b2, &tmp, "f.sqlite");
    var db = testDb();
    defer db.close();
    try db.open(duck, false);
    try db.exec("CREATE TABLE x AS SELECT 1 AS a");
    try db.open(":memory:", false);
    try db.loadSqlite();
    var ab: [400]u8 = undefined;
    try db.exec(try std.fmt.bufPrintSentinel(&ab, "ATTACH '{s}' AS l (TYPE sqlite)", .{lite}, 0));
    try db.exec("CREATE TABLE l.x AS SELECT 1 AS a");
    try db.exec("DETACH l");
    try t.expectEqual(Source.duckdb, fileFormat(t.io, duck).?);
    try t.expectEqual(Source.sqlite, fileFormat(t.io, lite).?);
    try t.expect(fileFormat(t.io, "nao_existe.sqlite") == null);
}

// !T: A call of a table function that attaches another database (sqlite_attach, postgres_attach, ... : a name
// ending in _attach, plain or quoted, followed by "("), outside string literals and comments. The statement type of
// such a SELECT is SELECT, so the type alone would let it run.
pub fn callsAttach(sql: []const u8) bool {
    var i: usize = 0;
    while (i < sql.len) {
        const ch = sql[i];
        if (ch == '\'') { // texto: ate o apostrofo que fecha ('' e um apostrofo dentro; em E'...' a barra escapa)
            const escaped = i > 0 and std.ascii.toUpper(sql[i - 1]) == 'E' and (i < 2 or !(std.ascii.isAlphanumeric(sql[i - 2]) or sql[i - 2] == '_'));
            i += 1;
            while (i < sql.len) : (i += 1) {
                if (escaped and sql[i] == '\\') {
                    i += 1;
                } else if (sql[i] == '\'') {
                    if (i + 1 < sql.len and sql[i + 1] == '\'') i += 1 else break;
                }
            }
            i += 1;
        } else if (ch == '-' and i + 1 < sql.len and sql[i + 1] == '-') {
            i = std.mem.indexOfScalarPos(u8, sql, i, '\n') orelse sql.len;
        } else if (ch == '/' and i + 1 < sql.len and sql[i + 1] == '*') {
            i = query.commentEnd(sql, i);
        } else if (ch == '$' and query.Statements.dollarTag(sql[i..]).len > 0) { // $tag$...$tag$: texto, como em query.Statements
            const tag = query.Statements.dollarTag(sql[i..]);
            i = if (std.mem.indexOfPos(u8, sql, i + tag.len, tag)) |e| e + tag.len else sql.len;
        } else if (ch == '"' or std.ascii.isAlphabetic(ch) or ch == '_') {
            // nome (entre aspas ou nao) e, depois dos espacos, "("
            const quoted = ch == '"';
            const start = if (quoted) i + 1 else i;
            var end = start;
            if (quoted) {
                end = std.mem.indexOfScalarPos(u8, sql, start, '"') orelse sql.len;
            } else while (end < sql.len and (std.ascii.isAlphanumeric(sql[end]) or sql[end] == '_' or sql[end] == '$')) end += 1; // a$$ e um nome
            const name = sql[start..end];
            i = if (quoted) @min(end + 1, sql.len) else end;
            var j = i;
            while (j < sql.len and std.ascii.isWhitespace(sql[j])) j += 1;
            if (j < sql.len and sql[j] == '(' and name.len >= "_attach".len and
                std.ascii.eqlIgnoreCase(name[name.len - "_attach".len ..], "_attach")) return true;
        } else i += 1;
    }
    return false;
}

test "1.5.1: callsAttach follows nested /* */ comments" {
    try t.expect(!callsAttach("SELECT 1 /* a /* b */ sqlite_attach( */"));
    try t.expect(callsAttach("/* a /* b */ */ sqlite_attach('x')"));
}

test "1.5.1: callsAttach skips an E'...' text (the backslash escapes the quote)" {
    try t.expect(callsAttach("SELECT E'\\'' AS a, * FROM sqlite_attach('x')"));
    try t.expect(!callsAttach("SELECT E'\\' sqlite_attach(' AS a"));
}

test "1.5.1: callsAttach skips a $tag$ text" {
    try t.expect(callsAttach("SELECT $$ ' $$, sqlite_attach('x')"));
    try t.expect(!callsAttach("SELECT $$ sqlite_attach('x') $$"));
    try t.expect(callsAttach("SELECT 1 AS a$$, * FROM sqlite_attach('x')")); // a$$ e um nome, nao abre texto
}

test "SQL tab: a SELECT that calls a table function attaching a database is caught; the same words in text are not" {
    try t.expect(callsAttach("SELECT * FROM sqlite_attach('outro.sqlite', overwrite=true)"));
    try t.expect(callsAttach("select * from SQLITE_ATTACH ('x.db')"));
    try t.expect(callsAttach("SELECT * FROM \"sqlite_attach\"('x.db')"));
    try t.expect(callsAttach("WITH a AS (SELECT * FROM postgres_attach('dbname=x')) SELECT * FROM a"));
    try t.expect(!callsAttach("SELECT 'sqlite_attach(' AS s, 1 AS sqlite_attach"));
    try t.expect(!callsAttach("SELECT * FROM t -- sqlite_attach('x')\n"));
    try t.expect(!callsAttach("SELECT * FROM t /* sqlite_attach('x') */"));
    try t.expect(!callsAttach("SELECT 'it''s sqlite_attach(' FROM t"));
    try t.expect(!callsAttach("SELECT * FROM sqlite_scan('x.sqlite', 't')"));
}

// Por onde o arquivo aberto foi lido (mostrado na barra de status)
pub const Source = enum {
    duckdb,
    sqlite,
    access_odbc,
    access_mdbtools,

    pub fn label(s: Source) []const u8 {
        return switch (s) {
            .duckdb => "DuckDB",
            .sqlite => "SQLite",
            .access_odbc => i18n.tr("source_access_odbc"),
            .access_mdbtools => i18n.tr("source_access_mdbtools"),
        };
    }

    pub fn isAccess(s: Source) bool {
        return s == .access_odbc or s == .access_mdbtools;
    }
};

// Resultado materializado como texto; null = NULL do banco
pub const Grid = struct {
    arena: std.heap.ArenaAllocator,
    columns: []const [:0]const u8 = &.{},
    rows: []const []?[]const u8 = &.{},
    truncated: bool = false, // o resultado tinha mais que max_rows linhas (as outras nao foram lidas)
    float_cols: []const bool = &.{}, // colunas DOUBLE/FLOAT: a grade mostra 2.0 como 2 (so na tela, como no Go)
    num_cols: []const bool = &.{}, // colunas numericas: a grade alinha a direita (valor e cabecalho)
    keys: []const []const u8 = &.{}, // identidade de cada linha (consulta com Spec.with_key; linhas marcadas)

    pub fn deinit(self: *Grid) void {
        self.arena.deinit();
    }

    // A 1a coluna (a identidade da linha, Spec.with_key) sai da grade e vira `keys`
    pub fn splitKeys(self: *Grid) Allocator.Error!void {
        if (self.columns.len == 0) return;
        const a = self.arena.allocator();
        const keys = try a.alloc([]const u8, self.rows.len);
        const rows = try a.alloc([]?[]const u8, self.rows.len);
        for (keys, rows, self.rows) |*k, *r, row| {
            k.* = row[0] orelse "";
            r.* = row[1..];
        }
        self.keys = keys;
        self.rows = rows;
        self.columns = self.columns[1..];
        self.float_cols = self.float_cols[1..];
        self.num_cols = self.num_cols[1..];
    }

    // As linhas de `other` (as mesmas colunas) depois das suas, copiadas para a arena desta grade
    pub fn append(self: *Grid, other: *const Grid) Allocator.Error!void {
        const a = self.arena.allocator();
        const rows = try a.alloc([]?[]const u8, self.rows.len + other.rows.len);
        @memcpy(rows[0..self.rows.len], self.rows);
        for (rows[self.rows.len..], other.rows) |*dst, src| {
            const row = try a.alloc(?[]const u8, src.len);
            for (row, src) |*cell, s| cell.* = if (s) |v| try a.dupe(u8, v) else null;
            dst.* = row;
        }
        const keys = try a.alloc([]const u8, self.keys.len + other.keys.len);
        @memcpy(keys[0..self.keys.len], self.keys);
        for (keys[self.keys.len..], other.keys) |*k, s| k.* = try a.dupe(u8, s);
        self.rows = rows;
        self.keys = keys;
        self.truncated = self.truncated or other.truncated;
    }
};

// !T: One-line summary of an engine error for the status bar: the first line, without DuckDB's "<Kind> Error: "
// prefix and without the "LINE 1: ..." pointer. The full text goes to the log.
pub fn errorSummary(msg: []const u8) []const u8 {
    var s = std.mem.trim(u8, msg, " \t\r\n");
    if (std.mem.indexOfScalar(u8, s, '\n')) |nl| s = s[0..nl];
    if (std.mem.indexOf(u8, s, "LINE ")) |l| s = s[0..l];
    if (std.mem.indexOf(u8, s, " Error: ")) |e| {
        const kind = s[0..e]; // so letras e espacos: "Parser", "IO", "Out of Range"
        const words = for (kind) |ch| {
            if (!std.ascii.isAlphabetic(ch) and ch != ' ') break false;
        } else true;
        if (kind.len > 0 and kind.len <= 24 and words) s = s[e + " Error: ".len ..];
    }
    return std.mem.trim(u8, s, " \t\r");
}

test "engine error summary: first line, no DuckDB kind prefix, no LINE pointer" {
    try t.expectEqualStrings("syntax error at or near \"SELEC\"", errorSummary("Parser Error: syntax error at or near \"SELEC\"\n\nLINE 1: SELEC 1\n        ^"));
    try t.expectEqualStrings("syntax error at or near \"SELEC\"", errorSummary("Parser Error: syntax error at or near \"SELEC\"  LINE 1: SELEC 1   ^^^^^"));
    try t.expectEqualStrings("Table with name nope does not exist!", errorSummary("Catalog Error: Table with name nope does not exist!\nDid you mean \"note\"?"));
    try t.expectEqualStrings("File not found", errorSummary("File not found"));
    try t.expectEqualStrings("mdb-export failed on table X", errorSummary("mdb-export failed on table X"));
    // 1.5.2: o tipo com mais de uma palavra tambem sai, como no Tauri
    try t.expectEqualStrings("too big", errorSummary("Out of Range Error: too big"));
    try t.expectEqualStrings("disk full", errorSummary("IO Error: disk full"));
    try t.expectEqualStrings("copy: Some Error: x", errorSummary("copy: Some Error: x"));
}

// Versao da libduckdb carregada (ex.: "v2.0.0")
pub fn libraryVersion() []const u8 {
    return std.mem.span(c.duckdb_library_version());
}

// Teto de linhas materializadas por consulta (o SQL livre pode devolver milhoes)
pub const max_rows = 10_000;

pub const QueryOpts = struct {
    wrap: bool = true, // SELECT CAST(COLUMNS(*) AS VARCHAR) FROM (...): todo tipo chega como texto
    types: bool = false, // le tambem os tipos e os nomes das colunas como o SQL os escreveu (Rows.types, Rows.name)
};

// Resultado em fluxo (streaming): um bloco de linhas por vez, memoria limitada mesmo com milhoes de linhas.
// Enquanto existe, nenhuma outra consulta pode rodar na conexao.
pub const Rows = struct {
    db: *Db,
    stmt: c.duckdb_prepared_statement,
    pending: c.duckdb_pending_result,
    res: c.duckdb_result,
    n_cols: usize,
    arena: std.heap.ArenaAllocator, // de types e names
    types: []const c.duckdb_type = &.{}, // so com QueryOpts.types (tipos antes do CAST para texto)
    names: []const [:0]const u8 = &.{},
    chunk: c.duckdb_data_chunk = null,
    size: usize = 0, // linhas do bloco atual

    // Ordem importa: o resultado depende do pending, que depende do statement
    pub fn deinit(r: *Rows) void {
        if (r.chunk != null) c.duckdb_destroy_data_chunk(&r.chunk);
        c.duckdb_destroy_result(&r.res);
        c.duckdb_destroy_pending(&r.pending);
        c.duckdb_destroy_prepare(&r.stmt);
        r.arena.deinit();
    }

    // Com QueryOpts.types, o nome como o SQL o escreveu; sem, o do motor, que no SELECT de fora renomeia o repetido (a_1)
    pub fn name(r: *Rows, col: usize) []const u8 {
        return if (r.names.len == r.n_cols) r.names[col] else std.mem.span(c.duckdb_column_name(&r.res, col));
    }

    // Proximo bloco; false no fim. Erro durante a execucao (ex.: interrupcao) vira error.DuckDb.
    pub fn next(r: *Rows) Error!bool {
        if (r.chunk != null) c.duckdb_destroy_data_chunk(&r.chunk);
        r.chunk = c.duckdb_fetch_chunk(r.res);
        r.size = if (r.chunk != null) @intCast(c.duckdb_data_chunk_get_size(r.chunk)) else 0;
        if (r.chunk != null) return true;
        if (c.duckdb_result_error(&r.res)) |msg| {
            r.db.setError(msg);
            return error.DuckDb;
        }
        return false;
    }

    // Texto da celula (linha `row` do bloco atual). Aponta para a memoria do bloco ou para `buf`:
    // vale ate o proximo next().
    pub fn cell(r: *Rows, col: usize, row: usize, buf: *[64]u8) ?[]const u8 {
        const vec = c.duckdb_data_chunk_get_vector(r.chunk, col);
        const validity = c.duckdb_vector_get_validity(vec); // null = nenhum NULL no bloco
        if (validity != null and !c.duckdb_validity_row_is_valid(validity, row)) return null;
        const data = c.duckdb_vector_get_data(vec);
        const ty = c.duckdb_column_type(&r.res, col);
        return cellText(ty, data, row, buf);
    }
};

// Texto de uma celula. SELECTs chegam sempre como VARCHAR (ver Db.query); os outros tipos so
// aparecem em comandos que nao sao SELECT (PRAGMA, CREATE...).
fn cellText(ty: c.duckdb_type, data: ?*anyopaque, r: usize, buf: *[64]u8) []const u8 {
    return switch (ty) {
        c.DUCKDB_TYPE_VARCHAR => {
            const s = &at(c.duckdb_string_t, data)[r];
            return c.duckdb_string_t_data(s)[0..c.duckdb_string_t_length(s.*)];
        },
        c.DUCKDB_TYPE_BOOLEAN => if (at(bool, data)[r]) "true" else "false",
        c.DUCKDB_TYPE_TINYINT => fmtNum(buf, at(i8, data)[r]),
        c.DUCKDB_TYPE_SMALLINT => fmtNum(buf, at(i16, data)[r]),
        c.DUCKDB_TYPE_INTEGER => fmtNum(buf, at(i32, data)[r]),
        c.DUCKDB_TYPE_BIGINT => fmtNum(buf, at(i64, data)[r]),
        c.DUCKDB_TYPE_UTINYINT => fmtNum(buf, at(u8, data)[r]),
        c.DUCKDB_TYPE_USMALLINT => fmtNum(buf, at(u16, data)[r]),
        c.DUCKDB_TYPE_UINTEGER => fmtNum(buf, at(u32, data)[r]),
        c.DUCKDB_TYPE_UBIGINT => fmtNum(buf, at(u64, data)[r]),
        c.DUCKDB_TYPE_FLOAT => fmtNum(buf, at(f32, data)[r]),
        c.DUCKDB_TYPE_DOUBLE => fmtNum(buf, at(f64, data)[r]),
        // shortcut: other types of non-SELECT statements (that cannot be wrapped in the
        // SELECT that casts to VARCHAR) are not decoded; wrap the statement
        // in a SELECT (e.g. FROM pragma_xxx()) to see the values
        else => "(not text)",
    };
}

fn fmtNum(buf: *[64]u8, v: anytype) []const u8 {
    return std.fmt.bufPrint(buf, "{d}", .{v}) catch "?";
}

fn at(comptime T: type, data: ?*anyopaque) [*]T {
    return @ptrCast(@alignCast(data.?));
}

// Tipos que viram numero numa planilha
pub fn isNumericType(ty: c.duckdb_type) bool {
    return switch (ty) {
        c.DUCKDB_TYPE_TINYINT, c.DUCKDB_TYPE_SMALLINT, c.DUCKDB_TYPE_INTEGER, c.DUCKDB_TYPE_BIGINT, c.DUCKDB_TYPE_UTINYINT, c.DUCKDB_TYPE_USMALLINT, c.DUCKDB_TYPE_UINTEGER, c.DUCKDB_TYPE_UBIGINT, c.DUCKDB_TYPE_FLOAT, c.DUCKDB_TYPE_DOUBLE, c.DUCKDB_TYPE_DECIMAL, c.DUCKDB_TYPE_HUGEINT, c.DUCKDB_TYPE_UHUGEINT => true,
        else => false,
    };
}

pub fn isBoolType(ty: c.duckdb_type) bool {
    return ty == c.DUCKDB_TYPE_BOOLEAN;
}

// Tipos que viram data numa planilha (o texto do DuckDB: "aaaa-mm-dd" ou "aaaa-mm-dd hh:mm:ss")
pub fn isDateType(ty: c.duckdb_type) bool {
    return switch (ty) {
        c.DUCKDB_TYPE_DATE, c.DUCKDB_TYPE_TIMESTAMP, c.DUCKDB_TYPE_TIMESTAMP_S, c.DUCKDB_TYPE_TIMESTAMP_MS, c.DUCKDB_TYPE_TIMESTAMP_NS => true,
        else => false,
    };
}

pub const Db = struct {
    gpa: Allocator,
    db: c.duckdb_database = null,
    conn: c.duckdb_connection = null,
    tables: Grid, // 1 coluna: nomes (cache, como o tableSet do Go)
    table_names: []const []const u8 = &.{},
    source: ?Source = null, // arquivo aberto como "src"; null = nenhum
    sqlite_ext: []const u8 = "", // caminho do sqlite_scanner.duckdb_extension (pasta do programa)
    sqlite_loaded: bool = false,
    err_buf: [1024]u8 = undefined,
    err_len: usize = 0,
    // arquivo SQLite lido pelas views tipadas: tabela -> a SELECT dela com o rowid na coluna mdb2sql_id (marcadas e
    // pesquisa de termos; tabela WITHOUT ROWID e view do SQLite nao tem). Memoria em keyed_arena, solta com o arquivo
    keyed: std.StringHashMapUnmanaged([]const u8) = .empty,
    keyed_arena: std.heap.ArenaAllocator,
    // pendencia 412 (o arquivo nao abria; o Rust abre): view do SQLite que nao se le (a tabela dela foi apagada) -> o
    // erro dela; fica na lista (typed_names, sem contagem) e so ela falha ao abrir. Memoria em keyed_arena
    broken: std.StringHashMapUnmanaged([]const u8) = .empty,
    typed_names: []const []const u8 = &.{},
    // arquivo SQLite: "tabela\0coluna" -> a posicao da coluna na chave primaria (1, 2...), lida junto com as colunas. Memoria
    // em keyed_arena
    key_pos: std.StringHashMapUnmanaged([]const u8) = .empty,
    // arquivo SQLite com valores que nao combinam com o tipo declarado da coluna (fitStored): tabela -> por coluna, o tipo em que
    // todos cabem; null = lida como texto. Memoria em keyed_arena
    loose: std.StringHashMapUnmanaged([]const ?[]const u8) = .empty,
    fitted: bool = false, // fitStored ja leu este arquivo
    // o arquivo de antes voltando depois do Cancelar (worker.exec), ou as views refeitas por fitStored: o Cancelar nao para isso
    returning: std.atomic.Value(bool) = .init(false),

    pub fn init(gpa: Allocator) Db {
        return .{ .gpa = gpa, .tables = .{ .arena = .init(gpa) }, .keyed_arena = .init(gpa) };
    }

    pub fn isOpen(self: *const Db) bool {
        return self.source != null;
    }

    // O caminho do arquivo aberto (src), copiado em buf; null sem arquivo (worker .open o anexa de novo se a abertura
    // seguinte falhar depois de solta-lo)
    pub fn sourcePath(self: *Db, buf: []u8) ?[]const u8 {
        if (!self.isOpen()) return null;
        var g = self.run("SELECT path FROM duckdb_databases() WHERE database_name = 'src'", &.{}) catch return null;
        defer g.deinit();
        if (g.rows.len == 0) return null;
        const p = g.rows[0][0] orelse return null;
        if (p.len > buf.len) return null;
        @memcpy(buf[0..p.len], p);
        return buf[0..p.len];
    }

    // Mensagem do ultimo erro.DuckDb
    pub fn lastError(self: *const Db) []const u8 {
        return self.err_buf[0..self.err_len];
    }

    pub fn setError(self: *Db, msg: ?[*:0]const u8) void {
        const text: []const u8 = if (msg) |m| std.mem.span(m) else "unknown DuckDB error";
        self.setErrorText(text);
    }

    pub fn setErrorText(self: *Db, text: []const u8) void {
        self.err_len = @min(text.len, self.err_buf.len);
        @memcpy(self.err_buf[0..self.err_len], text[0..self.err_len]);
    }

    // Abre uma instancia DuckDB (fechando a anterior). O app usa so start(); os testes usam open
    // para criar bancos de exemplo.
    pub fn open(self: *Db, path: [:0]const u8, read_only: bool) Error!void {
        self.close();
        var config: c.duckdb_config = null;
        if (c.duckdb_create_config(&config) != c.DuckDBSuccess) return error.OutOfMemory;
        defer c.duckdb_destroy_config(&config);
        if (read_only) _ = c.duckdb_set_config(config, "access_mode", "READ_ONLY");
        // offline: nada de baixar nem carregar extensoes sozinho (a do SQLite e carregada do disco)
        _ = c.duckdb_set_config(config, "autoinstall_known_extensions", "false");
        _ = c.duckdb_set_config(config, "autoload_known_extensions", "false");

        var msg: [*c]u8 = null;
        if (c.duckdb_open_ext(path, &self.db, config, &msg) != c.DuckDBSuccess) {
            self.setError(msg);
            c.duckdb_free(msg);
            return error.DuckDb;
        }
        if (c.duckdb_connect(self.db, &self.conn) != c.DuckDBSuccess) {
            self.setError("failed to connect");
            c.duckdb_close(&self.db);
            return error.DuckDb;
        }
    }

    // A instancia em memoria do programa (uma vez, na thread da UI, antes de qualquer trabalho)
    pub fn start(self: *Db) Error!void {
        if (self.conn == null) try self.open(":memory:", false);
    }

    pub fn close(self: *Db) void {
        if (self.conn != null) c.duckdb_disconnect(&self.conn);
        if (self.db != null) c.duckdb_close(&self.db);
        self.forgetTables();
        self.source = null;
        self.sqlite_loaded = false;
    }

    fn forgetTables(self: *Db) void {
        _ = self.tables.arena.reset(.free_all);
        self.tables.rows = &.{};
        self.table_names = &.{};
        self.keyed = .empty;
        self.broken = .empty;
        self.typed_names = &.{};
        self.key_pos = .empty;
        self.loose = .empty;
        self.fitted = false;
        _ = self.keyed_arena.reset(.free_all);
    }

    // Solta o arquivo aberto (o lock do arquivo sai junto)
    pub fn closeSource(self: *Db) void {
        self.forgetTables();
        self.source = null;
        if (self.conn == null) return;
        terms.dropTables(self);
        self.exec("USE memory") catch {};
        self.exec("DETACH DATABASE IF EXISTS typed") catch {};
        self.exec("DETACH DATABASE IF EXISTS src") catch {};
    }

    // !T: Viewer path: extension whitelist + read-only ATTACH; a missing file is a DuckDB error.
    // Access files go through access.zig (converted into a SQLite file, then opened here).
    pub fn openReadOnly(self: *Db, path: []const u8) Error!void {
        const kind = try query.sourceKind(path);
        if (kind == .access) return error.UnsupportedExtension;
        try self.start();
        // .db e de SQLite ou de DuckDB: tenta DuckDB e, se ele recusar o arquivo, SQLite
        if (std.ascii.eqlIgnoreCase(std.fs.path.extension(path), ".db")) {
            self.attachAs(path, .duckdb) catch return self.attachAs(path, .sqlite);
            return;
        }
        return self.attachAs(path, kind);
    }

    fn attachAs(self: *Db, path: []const u8, kind: query.SourceKind) Error!void {
        if (kind == .sqlite) try self.loadSqlite();
        try self.probe(path, kind);
        self.closeSource();
        try self.attachFile(path, kind, "src");
        errdefer self.closeSource();
        try self.exec(if (kind == .sqlite and try self.typedViews()) "USE typed" else "USE src");
        try self.refreshTables();
        self.source = if (kind == .sqlite) .sqlite else .duckdb;
    }

    // ATTACH so de leitura com o nome `alias`. TYPE duckdb explicito: com a extensao sqlite instalada no PC
    // (~\.duckdb\extensions), um ATTACH sem TYPE abria um .db de SQLite como DuckDB (revisao 1.4.1); assim o DuckDB
    // recusa e openReadOnly anexa como SQLite
    fn attachFile(self: *Db, path: []const u8, kind: query.SourceKind, comptime alias: []const u8) Error!void {
        var sql: std.ArrayList(u8) = .empty;
        defer sql.deinit(self.gpa);
        try sql.appendSlice(self.gpa, "ATTACH ");
        try query.writeLiteral(&sql, self.gpa, path);
        try sql.appendSlice(self.gpa, if (kind == .sqlite) " AS " ++ alias ++ " (TYPE sqlite, READ_ONLY)" else " AS " ++ alias ++ " (TYPE duckdb, READ_ONLY)");
        try sql.append(self.gpa, 0);
        try self.exec(sql.items[0 .. sql.items.len - 1 :0]);
    }

    // !T: Open beside (owner, 1.5.2: the previous file stays): a file the engine refuses (damaged, another format) fails
    // in this trial ATTACH while the previous one is still open and whole (worker.keptPrevious), as in the other 3. The
    // table count reads the catalog (SQLite reads the file only on the first query). The path already open is not
    // attached twice (DuckDB refuses one path under two names): that one is closed and opened, as before.
    fn probe(self: *Db, path: []const u8, kind: query.SourceKind) Error!void {
        if (self.isOpen()) {
            var same = try self.run("SELECT 1 FROM duckdb_databases() WHERE database_name = 'src' AND path = ?", &.{path});
            defer same.deinit();
            if (same.rows.len > 0) return;
        }
        try self.attachFile(path, kind, "probe");
        defer self.exec("DETACH DATABASE IF EXISTS probe") catch {};
        var tables = try self.run("SELECT count(*) FROM duckdb_tables() WHERE database_name = 'probe'", &.{});
        tables.deinit();
    }

    // !T: SQLite source (as Python, in one query as Go): when a column is declared DECIMAL/NUMERIC(p,s) or BOOL/BOOLEAN
    // (the DuckDB reader gives DOUBLE/BIGINT), every table and view of the file is read through a view of the in-memory
    // database "typed" with a plain CAST to that type. A view has no rowid, so each SQLite table with a rowid also keeps
    // its keyed SELECT (`keyed`, as Python's MARK_KEY): the rowid as mdb2sql_id and the same columns, read only by the
    // paths that use the row identity. A column keeps its declared type only when every stored value fits (decided in
    // SQLite, one query per table or view with such a column); one that does not fit is read as without this feature.
    // The views are made when a column keeps its type or the file has a SQLite view (DuckDB does not list its columns,
    // as Go and Python) or a table WITHOUT ROWID (each FTS5 index has two: DuckDB takes its rowid and only fails when the rows
    // are read; a view refuses it, and rowKey sees that; its COUNT(*) reads the rowid too, so that view has a condition on a
    // column, always true). False: none of them, the tables are read directly, as before.
    fn typedViews(self: *Db) Error!bool {
        // uma view sobre tabela apagada derruba a consulta inteira (412): acha as que nao se leem e le o resto sem elas
        var cols = self.sqliteColumns() catch |e| blk: {
            try self.findBroken();
            if (self.broken.count() == 0) return e;
            break :blk try self.sqliteColumns();
        };
        defer cols.deinit();
        for (cols.rows) |r| if (!std.mem.eql(u8, r[4] orelse "0", "0")) {
            const ka = self.keyed_arena.allocator();
            try self.key_pos.put(ka, try std.fmt.allocPrint(ka, "{s}\x00{s}", .{ r[0] orelse "", r[1] orelse "" }), try ka.dupe(u8, r[4].?));
        };
        const cands = try self.gpa.alloc(?Cand, cols.rows.len);
        defer self.gpa.free(cands);
        for (cols.rows, cands) |r, *cand| cand.* = candidate(r[2] orelse "");
        var needed = self.broken.count() > 0 or self.loose.count() > 0;
        var sql: std.ArrayList(u8) = .empty;
        defer sql.deinit(self.gpa);
        var i: usize = 0;
        while (i < cols.rows.len) {
            const table = cols.rows[i][0] orelse "";
            const first = i;
            while (i < cols.rows.len and std.mem.eql(u8, cols.rows[i][0] orelse "", table)) i += 1;
            needed = needed or !hasRowid(cols.rows[first]);
            if (try self.dropUnfit(&sql, table, cols.rows[first..i], cands[first..i])) needed = true;
        }
        if (!needed) return false;
        var tb: [40]u8 = undefined;
        try self.exec("ATTACH ':memory:' AS typed");
        // uma transacao so, como o Go: 287 CREATE VIEW soltos levavam 1,5 s no DB3, juntos 0,3 s
        try self.exec("BEGIN TRANSACTION");
        errdefer self.exec("ROLLBACK") catch {};
        i = 0;
        while (i < cols.rows.len) {
            const table = cols.rows[i][0] orelse "";
            sql.clearRetainingCapacity();
            try sql.appendSlice(self.gpa, "CREATE VIEW typed.main.");
            try query.writeIdent(&sql, self.gpa, table);
            try sql.appendSlice(self.gpa, " AS SELECT ");
            const body = sql.items.len;
            const first = i;
            const fits = self.loose.get(table);
            const whole = hasColumn(cols.rows[first..], table, "");
            if (whole) try sql.append(self.gpa, '*');
            while (i < cols.rows.len and std.mem.eql(u8, cols.rows[i][0] orelse "", table)) : (i += 1) {
                if (whole) continue;
                if (i > first) try sql.appendSlice(self.gpa, ", ");
                const name = cols.rows[i][1] orelse "";
                if (cands[i] != null) try sql.appendSlice(self.gpa, "CAST(");
                if (fits) |types| try writeStored(&sql, self.gpa, name, types[i - first]) else try query.writeIdent(&sql, self.gpa, name);
                if (cands[i]) |cand| try sql.print(self.gpa, " AS {s})", .{castType(&tb, cand)});
                try sql.appendSlice(self.gpa, " AS ");
                try query.writeIdent(&sql, self.gpa, name);
            }
            try sql.appendSlice(self.gpa, " FROM ");
            if (fits) |types| {
                try self.writeStoredSource(&sql, table, cols.rows[first..i], types);
            } else {
                try sql.appendSlice(self.gpa, "src.");
                try query.writeIdent(&sql, self.gpa, table);
            }
            // uma coluna com o nome da chave (mdb2sql_id): sem SELECT com chave, lida como uma view
            if (!hasColumn(cols.rows[first..i], table, query.keyed_id) and hasRowid(cols.rows[first])) {
                const ka = self.keyed_arena.allocator();
                const id = if (fits != null) "CAST(" ++ query.keyed_id ++ " AS BIGINT)" else "rowid";
                try self.keyed.put(ka, try ka.dupe(u8, table), try std.fmt.allocPrint(ka, "SELECT {s} AS " ++ query.keyed_id ++ ", {s}", .{ id, sql.items[body..] }));
            }
            if (!hasRowid(cols.rows[first]) and !whole) {
                try sql.appendSlice(self.gpa, " WHERE (");
                try query.writeIdent(&sql, self.gpa, cols.rows[first][1] orelse "");
                try sql.appendSlice(self.gpa, " IS NULL) IS NOT NULL");
            }
            try sql.append(self.gpa, 0);
            try self.exec(sql.items[0 .. sql.items.len - 1 :0]);
        }
        try self.exec("COMMIT");
        if (self.broken.count() > 0) try self.namesWithBroken(cols.rows);
        return true;
    }

    // !T: SQLite stores any value in any column: '' or 1.5 in an INTEGER, a free text in a DATE. The DuckDB reader stops at the
    // first one that is not of the declared type, and the table did not open (nor the searches and exports that read it). After
    // such an error, once per file: each table is read whole, and one that fails goes through sqlite_query, where each value
    // comes as SQLite writes it; a column whose values all fit its type is cast back to it, the others stay as text, as Rust and
    // C++ show them. Only then: a file without such values pays nothing. True: run the query again.
    pub fn fitStored(self: *Db, cancel: *const std.atomic.Value(bool)) Error!bool {
        const src = self.source orelse return false;
        if (src != .sqlite or self.fitted) return false;
        if (std.mem.indexOf(u8, self.lastError(), "Mismatch Type Error") == null and std.mem.indexOf(u8, self.lastError(), "Conversion Error") == null) return false;
        self.fitted = true;
        const err_buf = self.err_buf; // sem coluna assim o erro continua o de antes
        const err_len = self.err_len;
        defer if (self.loose.count() == 0) {
            self.err_buf = err_buf;
            self.err_len = err_len;
        };
        var cols = try self.sqliteColumns();
        defer cols.deinit();
        var sql: std.ArrayList(u8) = .empty;
        defer sql.deinit(self.gpa);
        var i: usize = 0;
        while (i < cols.rows.len) {
            const table = cols.rows[i][0] orelse "";
            const first = i;
            while (i < cols.rows.len and std.mem.eql(u8, cols.rows[i][0] orelse "", table)) i += 1;
            const rows = cols.rows[first..i];
            // sem nome, ou com o da chave (a consulta dos valores trocaria a coluna pelo rowid): fica como o leitor a le
            if (hasColumn(rows, table, "") or hasColumn(rows, table, query.keyed_id)) continue;
            sql.clearRetainingCapacity();
            for (rows, 0..) |r, c_i| {
                try sql.appendSlice(self.gpa, if (c_i == 0) "SELECT count(" else ", count(");
                try query.writeIdent(&sql, self.gpa, r[1] orelse "");
                try sql.append(self.gpa, ')');
            }
            try sql.appendSlice(self.gpa, " FROM src.");
            try query.writeIdent(&sql, self.gpa, table);
            if (try self.reads(&sql, cancel)) continue;
            // os tipos que o DuckDB da as colunas; os que os valores guardados nao seguem saem
            sql.clearRetainingCapacity();
            try sql.appendSlice(self.gpa, "DESCRIBE SELECT * FROM src.");
            try query.writeIdent(&sql, self.gpa, table);
            try sql.append(self.gpa, 0);
            var given = self.run(sql.items[0 .. sql.items.len - 1 :0], &.{}) catch continue; // a view que nao se le (412)
            defer given.deinit();
            if (given.rows.len != rows.len) continue;
            const ka = self.keyed_arena.allocator();
            const types = try ka.alloc(?[]const u8, rows.len);
            sql.clearRetainingCapacity();
            for (types, given.rows, rows, 0..) |*ty, g, r, c_i| {
                ty.* = try ka.dupe(u8, g[1] orelse "");
                try sql.appendSlice(self.gpa, if (c_i == 0) "SELECT " else ", ");
                try writeFits(&sql, self.gpa, r[1] orelse "", ty.*.?);
            }
            try sql.appendSlice(self.gpa, " FROM ");
            try self.writeStoredSource(&sql, table, rows, types);
            try sql.append(self.gpa, 0);
            if (cancel.load(.monotonic)) return self.stopFitting();
            var fit: ?Grid = self.run(sql.items[0 .. sql.items.len - 1 :0], &.{}) catch |e| blk: {
                if (cancel.load(.monotonic)) return self.stopFitting();
                if (e != error.DuckDb) return e;
                break :blk null; // todas como texto
            };
            defer if (fit) |*f| f.deinit();
            for (types, 0..) |*ty, c_i| {
                if (fit == null or !std.mem.eql(u8, fit.?.rows[0][c_i] orelse "", "true")) ty.* = null;
            }
            try self.loose.put(ka, try ka.dupe(u8, table), types);
        }
        if (self.loose.count() == 0) return false;
        self.returning.store(true, .release);
        defer self.returning.store(false, .release);
        errdefer self.exec("USE src") catch {};
        try self.exec("USE memory");
        try self.exec("DETACH DATABASE IF EXISTS typed");
        _ = try self.typedViews();
        try self.exec("USE typed");
        return true;
    }

    // A consulta le tudo sem erro; o Cancelar no meio dela e error.Canceled
    fn reads(self: *Db, sql: *std.ArrayList(u8), cancel: *const std.atomic.Value(bool)) Error!bool {
        if (cancel.load(.monotonic)) return self.stopFitting();
        try sql.append(self.gpa, 0);
        var g = self.run(sql.items[0 .. sql.items.len - 1 :0], &.{}) catch |e| {
            if (cancel.load(.monotonic)) return self.stopFitting();
            return if (e == error.DuckDb) false else e;
        };
        g.deinit();
        return true;
    }

    // Cancelado no meio: nada mudou, e a tabela que nao abre recomeca a leitura na proxima vez
    fn stopFitting(self: *Db) Error {
        self.fitted = false;
        self.loose = .empty;
        return error.Canceled;
    }

    // A tabela pelo proprio SQLite (sqlite_query devolve tudo como texto): cada valor como ele o escreve, o REAL com todos os
    // digitos, o binario em hexadecimal; com a identidade da linha quando ela tem rowid. `rows`: as colunas (sqliteColumns)
    fn writeStoredSource(self: *Db, out: *std.ArrayList(u8), table: []const u8, rows: []const []?[]const u8, types: []const ?[]const u8) Error!void {
        var inner: std.ArrayList(u8) = .empty;
        defer inner.deinit(self.gpa);
        try inner.appendSlice(self.gpa, if (hasRowid(rows[0])) "SELECT rowid AS " ++ query.keyed_id else "SELECT 0 AS " ++ query.keyed_id);
        for (rows, types) |r, ty| {
            var name: std.ArrayList(u8) = .empty;
            defer name.deinit(self.gpa);
            try query.writeIdent(&name, self.gpa, r[1] orelse "");
            if (isBlob(ty)) try inner.print(self.gpa, ", CASE WHEN {0s} IS NOT NULL THEN hex({0s}) END AS {0s}", .{name.items}) else try inner.print(self.gpa, ", CASE typeof({0s}) WHEN 'real' THEN CASE WHEN CAST(CAST({0s} AS TEXT) AS REAL) = {0s} THEN CAST({0s} AS TEXT) " ++
                "ELSE printf('%!.17g', {0s}) END WHEN 'blob' THEN hex({0s}) ELSE CAST({0s} AS TEXT) END AS {0s}", .{name.items});
        }
        try inner.appendSlice(self.gpa, " FROM ");
        try query.writeIdent(&inner, self.gpa, table);
        try out.appendSlice(self.gpa, "sqlite_query('src', ");
        try query.writeLiteral(out, self.gpa, inner.items);
        try out.append(self.gpa, ')');
    }

    // A coluna de `table` esta entre as que fitStored le como texto
    pub fn readsAsText(self: *const Db, table: []const u8, index: usize) bool {
        const types = self.loose.get(table) orelse return false;
        return index < types.len and types[index] == null;
    }

    // A tabela (as primeiras linhas de `rows`, de sqliteColumns) tem uma coluna `name`. "": o SQLite aceita uma coluna sem nome,
    // e o DuckDB so a le num SELECT *, com os tipos do leitor
    fn hasColumn(rows: []const []?[]const u8, table: []const u8, name: []const u8) bool {
        for (rows) |r| {
            if (!std.mem.eql(u8, r[0] orelse "", table)) return false;
            if (std.ascii.eqlIgnoreCase(r[1] orelse "", name)) return true;
        }
        return false;
    }

    // Uma linha de sqliteColumns: a tabela tem rowid (a view e a WITHOUT ROWID nao)
    fn hasRowid(r: []const ?[]const u8) bool {
        return std.mem.eql(u8, r[3] orelse "", "1");
    }

    // A consulta das colunas de cada tabela e view do SQLite anexado, sem as views de `broken`
    fn sqliteColumns(self: *Db) Error!Grid {
        var inner: std.ArrayList(u8) = .empty;
        defer inner.deinit(self.gpa);
        // '%WITHOUT%ROWID%': as duas palavras podem ter uma quebra de linha ou um comentario entre elas
        try inner.appendSlice(self.gpa, "SELECT m.name t, p.name c, p.type d, m.type = 'table' AND upper(m.sql) NOT LIKE " ++
            "'%WITHOUT%ROWID%' r, p.pk k FROM sqlite_master m, pragma_table_info(m.name) p WHERE m.type IN ('table', 'view') " ++
            "AND m.name NOT LIKE 'sqlite~_%' ESCAPE '~'");
        var it = self.broken.keyIterator();
        while (it.next()) |name| {
            try inner.appendSlice(self.gpa, " AND m.name <> ");
            try query.writeLiteral(&inner, self.gpa, name.*);
        }
        try inner.appendSlice(self.gpa, " ORDER BY m.name, p.cid");
        var sql: std.ArrayList(u8) = .empty;
        defer sql.deinit(self.gpa);
        try sql.appendSlice(self.gpa, "SELECT * FROM sqlite_query('src', ");
        try query.writeLiteral(&sql, self.gpa, inner.items);
        try sql.appendSlice(self.gpa, ")");
        try sql.append(self.gpa, 0);
        return self.runMax(sql.items[0 .. sql.items.len - 1 :0], &.{}, std.math.maxInt(usize));
    }

    // As views do SQLite anexado cujas colunas nao se leem (a tabela delas foi apagada), com o erro de cada uma
    fn findBroken(self: *Db) Error!void {
        var views = try self.run("SELECT name FROM sqlite_query('src', 'SELECT name FROM sqlite_master WHERE type = ''view''')", &.{});
        defer views.deinit();
        const ka = self.keyed_arena.allocator();
        var inner: std.ArrayList(u8) = .empty;
        defer inner.deinit(self.gpa);
        var sql: std.ArrayList(u8) = .empty;
        defer sql.deinit(self.gpa);
        for (views.rows) |row| {
            const name = row[0] orelse continue;
            inner.clearRetainingCapacity();
            try inner.appendSlice(self.gpa, "SELECT count(*) FROM pragma_table_info(");
            try query.writeLiteral(&inner, self.gpa, name);
            try inner.appendSlice(self.gpa, ")");
            sql.clearRetainingCapacity();
            try sql.appendSlice(self.gpa, "SELECT * FROM sqlite_query('src', ");
            try query.writeLiteral(&sql, self.gpa, inner.items);
            try sql.appendSlice(self.gpa, ")");
            try sql.append(self.gpa, 0);
            var cols = self.run(sql.items[0 .. sql.items.len - 1 :0], &.{}) catch {
                try self.broken.put(ka, try ka.dupe(u8, name), try ka.dupe(u8, self.lastError()));
                continue;
            };
            cols.deinit();
        }
    }

    // Os nomes da lista com as views que nao se leem (o SHOW TABLES le o anexo e cai nelas): os de `rows` (a consulta
    // das colunas, por nome) e os de broken, na ordem do SHOW TABLES
    fn namesWithBroken(self: *Db, rows: []const []?[]const u8) Error!void {
        const ka = self.keyed_arena.allocator();
        var names: std.ArrayList([]const u8) = .empty;
        for (rows, 0..) |r, i| {
            const name = r[0] orelse continue;
            if (i > 0 and std.mem.eql(u8, rows[i - 1][0] orelse "", name)) continue;
            try names.append(ka, try ka.dupe(u8, name));
        }
        var it = self.broken.keyIterator();
        while (it.next()) |name| try names.append(ka, name.*);
        std.mem.sort([]const u8, names.items, {}, struct {
            fn less(_: void, a: []const u8, b: []const u8) bool {
                return std.mem.order(u8, a, b) == .lt;
            }
        }.less);
        self.typed_names = names.items;
    }

    // !T: The candidate columns of one table or view whose stored values do not all fit the declared type lose it
    // (cands[i] = null): one query in SQLite with a flag per candidate, 1 = a value does not fit, NULL (empty) = fits;
    // if the query fails, every candidate of that table or view loses it. Then the decimal places of the DECIMAL
    // candidates left, in one DuckDB query on the file as DuckDB reads it (the SQLite inside the extension gives float
    // results that change from run to run); if it fails, those DECIMAL candidates lose it. True: a candidate keeps its type.
    fn dropUnfit(self: *Db, sql: *std.ArrayList(u8), table: []const u8, rows: []const []?[]const u8, cands: []?Cand) Error!bool {
        var inner: std.ArrayList(u8) = .empty;
        defer inner.deinit(self.gpa);
        var n: usize = 0;
        for (rows, cands) |r, maybe| if (maybe) |cand| {
            try inner.appendSlice(self.gpa, if (n == 0) "SELECT " else ", ");
            try writeFitFlag(&inner, self.gpa, r[1] orelse "", cand);
            n += 1;
        };
        if (n == 0) return false;
        try inner.appendSlice(self.gpa, " FROM ");
        try query.writeIdent(&inner, self.gpa, table);
        sql.clearRetainingCapacity();
        try sql.appendSlice(self.gpa, "SELECT * FROM sqlite_query('src', ");
        try query.writeLiteral(sql, self.gpa, inner.items);
        try sql.appendSlice(self.gpa, ")");
        try sql.append(self.gpa, 0);
        // a consulta roda a tabela ou view inteira: uma view que quebra ao rodar (ou outro erro) deixa as candidatas
        // dela sem o tipo e a abertura segue (REVISAO3 V)
        var g = self.runMax(sql.items[0 .. sql.items.len - 1 :0], &.{}, 1) catch {
            @memset(cands, null);
            return false;
        };
        defer g.deinit();
        var j: usize = 0;
        for (cands) |*cand| if (cand.* != null) {
            if (g.rows.len > 0 and std.mem.eql(u8, g.rows[0][j] orelse "0", "1")) cand.* = null;
            j += 1;
        };
        // 2a etapa, no DuckDB (REVISAO4 R1): as casas decimais das DECIMAL que sobraram
        inner.clearRetainingCapacity();
        n = 0;
        for (rows, cands) |r, maybe| if (maybe) |cand| if (cand == .decimal) {
            try inner.appendSlice(self.gpa, if (n == 0) "SELECT " else ", ");
            try writePlacesFlag(&inner, self.gpa, r[1] orelse "", cand.decimal.p, cand.decimal.s);
            n += 1;
        };
        if (n > 0) {
            try inner.appendSlice(self.gpa, " FROM src.");
            try query.writeIdent(&inner, self.gpa, table);
            try inner.append(self.gpa, 0);
            var places = self.runMax(inner.items[0 .. inner.items.len - 1 :0], &.{}, 1) catch {
                for (cands) |*cand| if (cand.* != null and cand.*.? == .decimal) {
                    cand.* = null;
                };
                return anyCand(cands);
            };
            defer places.deinit();
            j = 0;
            for (cands) |*cand| if (cand.* != null and cand.*.? == .decimal) {
                if (places.rows.len > 0 and std.mem.eql(u8, places.rows[0][j] orelse "0", "1")) cand.* = null;
                j += 1;
            };
        }
        return anyCand(cands);
    }

    // Extensao sqlite do DuckDB, lida do arquivo ao lado do programa (sem internet)
    pub fn loadSqlite(self: *Db) Error!void {
        if (self.sqlite_loaded) return;
        if (self.sqlite_ext.len == 0) {
            self.setErrorText(i18n.tr("err_sqlite_missing"));
            return error.DuckDb;
        }
        var sql: std.ArrayList(u8) = .empty;
        defer sql.deinit(self.gpa);
        try sql.appendSlice(self.gpa, "LOAD ");
        try query.writeLiteral(&sql, self.gpa, self.sqlite_ext);
        try sql.append(self.gpa, 0);
        try self.exec(sql.items[0 .. sql.items.len - 1 :0]);
        self.sqlite_loaded = true;
    }

    // Interrompe a consulta em andamento; pode ser chamada de outra thread
    pub fn interrupt(self: *Db) void {
        if (self.conn != null and !self.returning.load(.acquire)) c.duckdb_interrupt(self.conn);
    }

    // Executa SQL com parametros '?' em fluxo (ver Rows)
    fn asText(self: *Db, sql: []const u8) Error![:0]u8 {
        return self.gpa.printSentinel("SELECT CAST(COLUMNS(*) AS VARCHAR) FROM (\n{s}\n)", .{std.mem.trimEnd(u8, sql, " \t\r\n;")}, 0);
    }

    pub fn stream(self: *Db, sql: [:0]const u8, params: []const []const u8, opts: QueryOpts) Error!Rows {
        if (self.conn == null) {
            self.setError("no database connected");
            return error.DuckDb;
        }
        var stmt: c.duckdb_prepared_statement = null;
        errdefer c.duckdb_destroy_prepare(&stmt);
        var wrapped_ok = false;
        if (opts.wrap) {
            // !T: DuckDB itself casts every column to VARCHAR (any type, same text as the CLI), so the
            // reader only needs VARCHAR vectors. The row API (duckdb_value_varchar) is deprecated
            // and crashed in libduckdb 2.0.0 on the real NMR5 database.
            const wrapped = try self.asText(sql);
            defer self.gpa.free(wrapped);
            wrapped_ok = c.duckdb_prepare(self.conn, wrapped, &stmt) == c.DuckDBSuccess;
            // Nao e um SELECT (PRAGMA, SET, CREATE...) ou o SQL esta errado: roda como veio
            if (!wrapped_ok) c.duckdb_destroy_prepare(&stmt);
        }
        if (!wrapped_ok and c.duckdb_prepare(self.conn, sql, &stmt) != c.DuckDBSuccess) {
            self.setError(c.duckdb_prepare_error(stmt));
            return error.DuckDb;
        }
        for (params, 1..) |p, i| {
            if (c.duckdb_bind_varchar_length(stmt, i, p.ptr, p.len) != c.DuckDBSuccess) {
                self.setError("failed to bind parameter");
                return error.DuckDb;
            }
        }
        var arena: std.heap.ArenaAllocator = .init(self.gpa);
        errdefer arena.deinit();
        const cols: Described = if (!opts.types) .{} else if (wrapped_ok) try self.describe(arena.allocator(), sql) else try describeStmt(arena.allocator(), stmt);

        var pending: c.duckdb_pending_result = null;
        errdefer c.duckdb_destroy_pending(&pending);
        // streaming: so os blocos pedidos sao calculados (duckdb_pending_prepared materializa tudo)
        if (c.duckdb_pending_prepared_streaming(stmt, &pending) != c.DuckDBSuccess) {
            self.setError(c.duckdb_pending_error(pending));
            return error.DuckDb;
        }
        var res: c.duckdb_result = std.mem.zeroes(c.duckdb_result);
        if (c.duckdb_execute_pending(pending, &res) != c.DuckDBSuccess) {
            self.setError(c.duckdb_result_error(&res));
            c.duckdb_destroy_result(&res);
            return error.DuckDb;
        }
        return .{ .db = self, .stmt = stmt, .pending = pending, .res = res, .n_cols = @intCast(c.duckdb_column_count(&res)), .arena = arena, .types = cols.types, .names = cols.names };
    }

    // As colunas de um comando como ele as escreveu, antes do SELECT de fora (que passa tudo a texto e renomeia os repetidos)
    pub const Described = struct { types: []const c.duckdb_type = &.{}, names: []const [:0]const u8 = &.{} };

    // So prepara; o PIVOT sem a lista de valores (MULTI) roda, sem linha nenhuma: o preparo dele so da uma coluna, "unknown".
    // Tudo em `a` (um arena)
    pub fn describe(self: *Db, a: Allocator, sql: [:0]const u8) Error!Described {
        var stmt: c.duckdb_prepared_statement = null;
        defer c.duckdb_destroy_prepare(&stmt);
        if (c.duckdb_prepare(self.conn, sql, &stmt) != c.DuckDBSuccess) {
            self.setError(c.duckdb_prepare_error(stmt));
            return error.DuckDb;
        }
        if (c.duckdb_prepared_statement_type(stmt) != c.DUCKDB_STATEMENT_TYPE_MULTI) return describeStmt(a, stmt);
        const empty = try self.gpa.printSentinel("SELECT * FROM (\n{s}\n) LIMIT 0", .{std.mem.trimEnd(u8, sql, " \t\r\n;")}, 0);
        defer self.gpa.free(empty);
        var rows = try self.stream(empty, &.{}, .{ .wrap = false });
        defer rows.deinit();
        const types = try a.alloc(c.duckdb_type, rows.n_cols);
        const names = try a.alloc([:0]const u8, rows.n_cols);
        for (types, names, 0..) |*ty, *name, i| {
            ty.* = c.duckdb_column_type(&rows.res, i);
            name.* = try a.dupeSentinel(u8, rows.name(i), 0);
        }
        return .{ .types = types, .names = names };
    }

    fn describeStmt(a: Allocator, stmt: c.duckdb_prepared_statement) Allocator.Error!Described {
        const n: usize = @intCast(c.duckdb_prepared_statement_column_count(stmt));
        const types = try a.alloc(c.duckdb_type, n);
        const names = try a.alloc([:0]const u8, n);
        for (types, names, 0..) |*ty, *name, i| {
            ty.* = c.duckdb_prepared_statement_column_type(stmt, i);
            const text = c.duckdb_prepared_statement_column_name(stmt, i);
            defer c.duckdb_free(@ptrCast(@constCast(text)));
            name.* = try a.dupeSentinel(u8, if (text != null) std.mem.span(text) else "", 0);
        }
        return .{ .types = types, .names = names };
    }

    // Tipo do comando, como o DuckDB o classifica ao preparar (SQL errado: error.DuckDb com a mensagem dele)
    pub fn statementType(self: *Db, sql: [:0]const u8) Error!c.duckdb_statement_type {
        if (self.conn == null) {
            self.setError("no database connected");
            return error.DuckDb;
        }
        var stmt: c.duckdb_prepared_statement = null;
        defer c.duckdb_destroy_prepare(&stmt);
        if (c.duckdb_prepare(self.conn, sql, &stmt) != c.DuckDBSuccess) {
            self.setError(c.duckdb_prepare_error(stmt));
            return error.DuckDb;
        }
        return c.duckdb_prepared_statement_type(stmt);
    }

    // !T: SQL of the SQL tab: refused with error.SqlReadOnly unless the statement only reads (readsOnly). EXPLAIN
    // ANALYZE runs the statement it explains, so an EXPLAIN goes inside a transaction that is rolled back: the
    // open file, the converted copy and the memory database never change. At most `limit` rows: the Rows of the screen,
    // as the other 3 (owner 15/12, 1.5.4; it was max_rows)
    pub fn runReadOnly(self: *Db, sql: [:0]const u8, limit: usize) Error!Grid {
        // um SELECT pode chamar uma funcao de tabela que anexa outro banco (sqlite_attach cria views e abre o arquivo):
        // recusado antes de preparar
        if (callsAttach(sql)) return error.SqlReadOnly;
        // varios comandos (um modelo inserido depois do SQL que ja estava na caixa): cada um e preparado e classificado
        // sozinho pelo DuckDB, todos antes de qualquer um rodar; o resultado e o do ultimo, como nas outras 3
        var total: usize = 0;
        var it: query.Statements = .{ .rest = sql };
        while (it.next()) |_| total += 1;
        if (total == 0) return self.runOne(sql, limit); // vazio ou so comentario: o erro do motor
        if (total == 1) {
            // o comando sem o ";" e o que vem depois (um comentario): assim ele vai dentro do SELECT que converte cada
            // valor em texto (antes "SELECT d; -- nota" mostrava "(not text)" nas datas e decimais)
            it = .{ .rest = sql };
            const one = try self.gpa.dupeSentinel(u8, it.next().?, 0);
            defer self.gpa.free(one);
            if (try self.statementType(one) == c.DUCKDB_STATEMENT_TYPE_EXPLAIN) try self.explainReads(sql, one);
            return self.runOne(one, limit);
        }
        for ([_]bool{ false, true }) |running| {
            it = .{ .rest = sql };
            var left = total;
            while (it.next()) |text| : (left -= 1) {
                const one = try self.gpa.dupeSentinel(u8, text, 0);
                defer self.gpa.free(one);
                if (!running) {
                    // EXPLAIN so sozinho (explainReads)
                    const ty = try self.statementType(one);
                    if (!readsOnly(ty) or ty == c.DUCKDB_STATEMENT_TYPE_EXPLAIN) return error.SqlReadOnly;
                    continue;
                }
                var grid = try self.runOne(one, limit);
                if (left == 1) return grid;
                grid.deinit();
            }
        }
        unreachable;
    }

    // EXPLAIN so de uma consulta, sozinho e sem comentario, como nas outras 3: EXPLAIN ANALYZE roda o comando que
    // explica, e um COPY ... TO gravava um arquivo (auditoria 1.5.1: o ROLLBACK nao desfaz o arquivo)
    fn explainReads(self: *Db, sql: []const u8, one: []const u8) Error!void {
        if (std.mem.indexOf(u8, sql, "--") != null or std.mem.indexOf(u8, sql, "/*") != null) return error.SqlReadOnly;
        const inner = query.explained(one) orelse return error.SqlReadOnly;
        var n: usize = 0;
        var it: query.Statements = .{ .rest = inner };
        while (it.next()) |_| n += 1;
        if (n != 1) return error.SqlReadOnly;
        const z = try self.gpa.dupeSentinel(u8, inner, 0);
        defer self.gpa.free(z);
        // o de dentro que nao e um comando (EXPLAIN ANALYZE (FORMAT JSON) COPY ...) e recusado, como no Go e no Python
        const ty = self.statementType(z) catch return error.SqlReadOnly;
        if (!readsOnly(ty)) return error.SqlReadOnly;
        if (ty == c.DUCKDB_STATEMENT_TYPE_EXPLAIN) try self.explainReads(z, z);
    }

    // A exportacao do resultado SQL roda o SQL de novo: o PIVOT (MULTI) tambem na transacao so de leitura, como na aba
    // (sem ela um CREATE TEMP ... AS PIVOT ficava na conexao). true = transacao aberta: quem chamou faz o ROLLBACK
    pub fn beginIfMulti(self: *Db, sql: [:0]const u8) Error!bool {
        const multi = (self.statementType(sql) catch return false) == c.DUCKDB_STATEMENT_TYPE_MULTI;
        if (multi) try self.exec("BEGIN TRANSACTION READ ONLY");
        return multi;
    }

    fn runOne(self: *Db, sql: [:0]const u8, limit: usize) Error!Grid {
        const ty = try self.statementType(sql);
        if (!readsOnly(ty)) return error.SqlReadOnly;
        // os valores em texto so se o comando cabe dentro de um SELECT (o EXPLAIN nao): decidido antes da transacao,
        // porque um preparo que falha dentro dela a deixa abortada
        const wrapped = try self.asText(sql);
        defer self.gpa.free(wrapped);
        const wrap = if (self.statementType(wrapped)) |_| true else |_| false;
        // tudo na transacao so de leitura desfeita, como nas outras 3: o SELECT (1.5.2: um nextval mudava a sequencia
        // do banco em memoria), o EXPLAIN e o PIVOT (MULTI: cria um tipo antes de ler; um CREATE ... AS PIVOT nao fica)
        try self.exec("BEGIN TRANSACTION READ ONLY");
        defer self.exec("ROLLBACK") catch {};
        var grid = try self.collect(sql, &.{}, limit, .{ .wrap = wrap, .types = true });
        errdefer grid.deinit();
        // so aqui um nome se repete (SELECT a, a); numa grade de tabela o nome da coluna da identidade nao mexe no dela
        grid.columns = try query.uniqueNames(grid.arena.allocator(), grid.columns);
        return grid;
    }

    // Executa SQL com parametros '?' e devolve tudo como texto (no maximo max_rows linhas)
    pub fn run(self: *Db, sql: [:0]const u8, params: []const []const u8) Error!Grid {
        return self.runMax(sql, params, max_rows);
    }

    // run com outro teto: consultas do programa que precisam de todas as linhas (o catalogo de colunas da busca em
    // todas as tabelas; o DB4 passa de 10.000 colunas)
    pub fn runMax(self: *Db, sql: [:0]const u8, params: []const []const u8, limit: usize) Error!Grid {
        return self.collect(sql, params, limit, .{ .types = true });
    }

    fn collect(self: *Db, sql: [:0]const u8, params: []const []const u8, limit: usize, opts: QueryOpts) Error!Grid {
        var rows = try self.stream(sql, params, opts);
        defer rows.deinit();

        var grid: Grid = .{ .arena = .init(self.gpa) };
        errdefer grid.deinit();
        const a = grid.arena.allocator();
        const columns = try a.alloc([:0]const u8, rows.n_cols);
        for (columns, 0..) |*col, i| col.* = try a.dupeSentinel(u8, rows.name(i), 0);
        grid.columns = columns;
        const floats = try a.alloc(bool, rows.n_cols);
        for (floats, 0..) |*f, i| f.* = i < rows.types.len and (rows.types[i] == c.DUCKDB_TYPE_DOUBLE or rows.types[i] == c.DUCKDB_TYPE_FLOAT);
        grid.float_cols = floats;
        const nums = try a.alloc(bool, rows.n_cols);
        for (nums, 0..) |*n, i| n.* = i < rows.types.len and isNumericType(rows.types[i]);
        grid.num_cols = nums;

        var list: std.ArrayList([]?[]const u8) = .empty;
        var buf: [64]u8 = undefined;
        while (try rows.next()) {
            const take = @min(rows.size, limit - list.items.len);
            for (0..take) |r| {
                const row = try a.alloc(?[]const u8, rows.n_cols);
                for (row, 0..) |*cell, col| cell.* = if (rows.cell(col, r, &buf)) |s| try a.dupe(u8, s) else null;
                try list.append(a, row);
            }
            // Para no teto: o resto nem e calculado (resultado em fluxo)
            if (list.items.len == limit) {
                grid.truncated = take < rows.size or try rows.next();
                break;
            }
        }
        grid.rows = list.items;
        return grid;
    }

    pub fn exec(self: *Db, sql: [:0]const u8) Error!void {
        return self.execWith(sql, &.{});
    }

    pub fn execWith(self: *Db, sql: [:0]const u8, params: []const []const u8) Error!void {
        var rows = try self.stream(sql, params, .{ .wrap = false });
        defer rows.deinit();
        while (try rows.next()) {}
    }

    // !T: SHOW TABLES, cached; the cache is the whitelist for every table name used in SQL
    pub fn refreshTables(self: *Db) Error!void {
        // 412: com uma view do SQLite que nao se le o SHOW TABLES cai nela; a lista vem dos nomes lidos (typedViews)
        if (self.broken.count() > 0) {
            self.table_names = self.typed_names;
            return;
        }
        var g = try self.run("SHOW TABLES", &.{});
        self.tables.deinit();
        self.tables = g;
        const names = try g.arena.allocator().alloc([]const u8, g.rows.len);
        for (names, g.rows) |*n, row| n.* = row[0] orelse "";
        self.tables.arena = g.arena; // o alloc acima mudou o estado da arena
        self.table_names = names;
    }

    // Colunas: Column, Type, Null (YES/NO) - mesmo formato de get_table_schema - e, so na tabela com chave primaria, Key: a
    // posicao da coluna na chave (key_pos no SQLite; em DuckDB o PRI do DESCRIBE, sempre 1) e vazio nas outras
    pub fn schema(self: *Db, table: []const u8) Error!Grid {
        try self.checkBroken(table);
        const sql = try query.buildSchema(self.gpa, self.table_names, table);
        defer self.gpa.free(sql);
        var grid = try self.run(sql, &.{}); // column_name, column_type, null, key, default, extra
        errdefer grid.deinit();
        const a = grid.arena.allocator();
        const rows = try a.dupe([]?[]const u8, grid.rows);
        var n: usize = 3;
        for (rows) |row| {
            const pos = self.key_pos.get(try std.fmt.allocPrint(a, "{s}\x00{s}", .{ table, row[0] orelse "" }));
            row[3] = if (pos) |p| try a.dupe(u8, p) else if (std.mem.eql(u8, row[3] orelse "", "PRI")) "1" else "";
            if (row[3].?.len > 0) n = 4;
        }
        for (rows) |*row| row.* = row.*[0..n];
        const titles = [_][:0]const u8{ "Column", "Type", "Null", "Key" };
        const nums = [_]bool{ false, false, false, true };
        grid.columns = try a.dupe([:0]const u8, titles[0..n]);
        grid.num_cols = try a.dupe(bool, nums[0..n]);
        grid.rows = rows;
        return grid;
    }

    // The spec with the keyed SELECT of its table (a SQLite table read through its typed view): the paths with the
    // rowid read the table from it (query.Spec.from)
    pub fn keyedSpec(self: *const Db, spec: query.Spec) query.Spec {
        var s = spec;
        s.from = self.keyed.get(spec.table);
        return s;
    }

    // A view do SQLite que nao se le (412): as buscas em todas as tabelas passam por ela, como o Rust (sem colunas)
    pub fn isBroken(self: *const Db, table: []const u8) bool {
        return self.broken.contains(table);
    }

    // A view do SQLite que nao se le (412): o erro dela ao abrir, como o Rust; o arquivo segue aberto
    fn checkBroken(self: *Db, table: []const u8) Error!void {
        if (self.broken.get(table)) |msg| {
            self.setErrorText(msg);
            return error.DuckDb;
        }
    }

    pub fn page(self: *Db, spec: query.Spec) Error!Grid {
        try self.checkBroken(spec.table);
        const built = try query.buildSelect(self.gpa, self.keyedSpec(spec));
        defer built.deinit(self.gpa);
        var g = try self.run(built.sql, built.params);
        errdefer g.deinit();
        if (spec.with_key) try g.splitKeys();
        return g;
    }

    // !T: Row identity of a table for the marked rows: the engine's rowid when the table has one (DuckDB tables, and
    // SQLite tables through the sqlite extension, also read through their typed view by the keyed SELECT, so also the
    // converted Access file); a view, or a table with a column of its own called rowid, has none and uses the md5 of
    // the whole row (identical rows are one row).
    pub fn rowKey(self: *Db, table: []const u8, columns: []const []const u8) Error!query.RowKey {
        if (query.hasRowidColumn(columns)) return .hash;
        if (!query.contains(self.table_names, table)) return error.TableNotFound;
        if (self.keyed.contains(table)) return .rowid;
        var sql: std.ArrayList(u8) = .empty;
        defer sql.deinit(self.gpa);
        try sql.appendSlice(self.gpa, "SELECT " ++ query.row_alias ++ ".rowid FROM ");
        try query.writeIdent(&sql, self.gpa, table);
        try sql.appendSlice(self.gpa, " AS " ++ query.row_alias ++ " LIMIT 0");
        try sql.append(self.gpa, 0);
        // so prepara (nao roda): sem rowid o DuckDB recusa a coluna
        _ = self.statementType(sql.items[0 .. sql.items.len - 1 :0]) catch return .hash;
        return .rowid;
    }

    pub fn count(self: *Db, spec: query.Spec) Error!u64 {
        const built = try query.buildCount(self.gpa, self.keyedSpec(spec));
        defer built.deinit(self.gpa);
        var g = try self.run(built.sql, built.params);
        defer g.deinit();
        return std.fmt.parseInt(u64, g.rows[0][0] orelse "0", 10) catch 0;
    }

    // Linhas de varias tabelas numa consulta so (UNION ALL): bem mais rapido que uma por tabela,
    // principalmente no SQLite. Se falhar, conta uma por uma (tabela com erro fica 0).
    // !T: A table of an attached SQLite file (`attached`) created by SQLite itself (sqlite_query runs its own DDL), each
    // column with its SQLite declared type (query.sqliteType or the declared type of a SQLite source). The schema keeps
    // the nature of every column (DECIMAL(p,s), TIMESTAMP, BOOLEAN); the DuckDB writer would declare them VARCHAR.
    pub fn createSqliteTable(self: *Db, attached: []const u8, table: []const u8, names: []const []const u8, types: []const []const u8) Error!void {
        var ddl: std.ArrayList(u8) = .empty;
        defer ddl.deinit(self.gpa);
        try ddl.appendSlice(self.gpa, "CREATE TABLE ");
        try query.writeIdent(&ddl, self.gpa, table);
        try ddl.appendSlice(self.gpa, " (");
        for (names, types, 0..) |name, ty, i| {
            if (i > 0) try ddl.appendSlice(self.gpa, ", ");
            try query.writeIdent(&ddl, self.gpa, name);
            if (ty.len > 0) try ddl.print(self.gpa, " {s}", .{ty});
        }
        if (names.len == 0) try ddl.appendSlice(self.gpa, "empty_table_without_columns TEXT");
        try ddl.appendSlice(self.gpa, ")");
        var sql: std.ArrayList(u8) = .empty;
        defer sql.deinit(self.gpa);
        try sql.appendSlice(self.gpa, "SELECT * FROM sqlite_query(");
        try query.writeLiteral(&sql, self.gpa, attached);
        try sql.appendSlice(self.gpa, ", ");
        try query.writeLiteral(&sql, self.gpa, ddl.items);
        try sql.appendSlice(self.gpa, ")");
        try sql.append(self.gpa, 0);
        try self.exec(sql.items[0 .. sql.items.len - 1 :0]);
    }

    pub fn countMany(self: *Db, names: []const []const u8, out: []u64) Error!void {
        // em blocos de 32 tabelas por consulta: as 287 sqlite_query do DB3 numa consulta so derrubaram a extensao
        // sqlite (segfault no teste do DB3.accdb, 26/11); a abertura ja contava assim, o Excel de todas as tabelas nao
        var first: usize = 0;
        while (first < names.len) : (first += 32) {
            const end = @min(first + 32, names.len);
            try self.countBatch(names[first..end], out[first..end]);
        }
    }

    // A contagem de uma tabela que nao se conta (a view sobre tabela apagada, 412): a coluna Linhas fica vazia, como nas
    // outras 3 (era 0, que parece uma tabela vazia)
    pub const uncounted: u64 = std.math.maxInt(u64);

    // O total das tabelas contadas, sem as de uncounted (somada, ela passava do u64 e o export de todas as tabelas caia:
    // PR 36)
    pub fn countedRows(counts: []const u64) u64 {
        var sum: u64 = 0;
        for (counts) |n| {
            if (n != uncounted) sum += n;
        }
        return sum;
    }

    fn countBatch(self: *Db, names: []const []const u8, out: []u64) Error!void {
        var sql: std.ArrayList(u8) = .empty;
        defer sql.deinit(self.gpa);
        // SQLite (e o Access convertido): o COUNT(*) roda no proprio SQLite (sqlite_query), que conta pela arvore
        // do indice sem ler as colunas; pelo leitor do DuckDB o DB4 levava ~8 s
        const native = if (self.source) |s| s != .duckdb else false;
        var inner: std.ArrayList(u8) = .empty;
        defer inner.deinit(self.gpa);
        for (names, 0..) |name, i| {
            if (!query.contains(self.table_names, name)) return error.TableNotFound;
            if (i > 0) try sql.appendSlice(self.gpa, " UNION ALL ");
            if (native) {
                inner.clearRetainingCapacity();
                try inner.appendSlice(self.gpa, "SELECT COUNT(*) FROM ");
                try query.writeIdent(&inner, self.gpa, name);
                try sql.print(self.gpa, "SELECT {d}, * FROM sqlite_query('src', ", .{i});
                try query.writeLiteral(&sql, self.gpa, inner.items);
                try sql.append(self.gpa, ')');
            } else {
                try sql.print(self.gpa, "SELECT {d}, COUNT(*) FROM ", .{i});
                try query.writeIdent(&sql, self.gpa, name);
            }
        }
        try sql.append(self.gpa, 0);
        @memset(out, 0);
        var g = self.run(sql.items[0 .. sql.items.len - 1 :0], &.{}) catch |e| {
            if (e == error.DuckDb and std.mem.indexOf(u8, self.lastError(), "nterrupt") != null) return e;
            for (names, out) |name, *n| n.* = self.count(.{ .table = name, .tables = self.table_names, .columns = &.{} }) catch uncounted;
            return;
        };
        defer g.deinit();
        for (g.rows) |row| {
            const i = std.fmt.parseInt(usize, row[0] orelse continue, 10) catch continue;
            if (i < out.len) out[i] = std.fmt.parseInt(u64, row[1] orelse "0", 10) catch 0;
        }
    }
};

fn isBlob(ty: ?[]const u8) bool {
    return ty != null and std.mem.eql(u8, ty.?, "BLOB");
}

// Se todo valor da coluna cabe em `ty` sem mudar: a conversao do DuckDB arredonda 1.5 num inteiro e tira a hora de uma data, sem
// erro. O binario vem em hexadecimal: cabe sempre
fn writeFits(out: *std.ArrayList(u8), gpa: Allocator, name: []const u8, ty: []const u8) Allocator.Error!void {
    if (isBlob(ty)) return out.appendSlice(gpa, "true");
    var id: std.ArrayList(u8) = .empty;
    defer id.deinit(gpa);
    try query.writeIdent(&id, gpa, name);
    const a = .{ id.items, ty };
    if (std.mem.eql(u8, ty, "BIGINT") or std.mem.eql(u8, ty, "DATE")) {
        try out.print(gpa, "bool_and(CAST(TRY_CAST({0s} AS {1s}) AS VARCHAR) IS NOT DISTINCT FROM {0s})", a);
    } else if (std.mem.eql(u8, ty, "TIMESTAMP")) { // "2026-12-01 10:30" volta com os segundos
        try out.print(gpa, "bool_and({0s} IS NULL OR coalesce(starts_with(CAST(TRY_CAST({0s} AS {1s}) AS VARCHAR), {0s}), false))", a);
    } else try out.print(gpa, "bool_and({0s} IS NULL OR TRY_CAST({0s} AS {1s}) IS NOT NULL)", a);
}

// Uma coluna de writeStoredSource de volta ao tipo `ty`; null = como texto
fn writeStored(out: *std.ArrayList(u8), gpa: Allocator, name: []const u8, ty: ?[]const u8) Allocator.Error!void {
    try out.appendSlice(gpa, if (isBlob(ty)) "from_hex(" else "CAST(");
    try query.writeIdent(out, gpa, name);
    if (!isBlob(ty)) try out.print(gpa, " AS {s}", .{ty orelse "VARCHAR"});
    try out.append(gpa, ')');
}

// Coluna do SQLite que a view le com o tipo declarado (como o Python): DECIMAL/NUMERIC(p,s) com p' = min(p,38) e
// s' = min(s,p,38), ou BOOL/BOOLEAN; null = o tipo que o leitor do DuckDB da
const Cand = union(enum) { boolean, decimal: struct { p: u32, s: u32 } };

fn candidate(declared: []const u8) ?Cand {
    const ws = &std.ascii.whitespace;
    const ty = std.mem.trim(u8, declared, ws);
    if (std.ascii.eqlIgnoreCase(ty, "BOOL") or std.ascii.eqlIgnoreCase(ty, "BOOLEAN")) return .boolean;
    const open = std.mem.indexOfScalar(u8, ty, '(') orelse return null;
    const word = std.mem.trimEnd(u8, ty[0..open], ws);
    if (!(std.ascii.eqlIgnoreCase(word, "DECIMAL") or std.ascii.eqlIgnoreCase(word, "NUMERIC")) or ty[ty.len - 1] != ')') return null;
    var it = std.mem.splitScalar(u8, ty[open + 1 .. ty.len - 1], ',');
    const p = std.fmt.parseInt(u32, std.mem.trim(u8, it.next().?, ws), 10) catch return null;
    // DECIMAL(p) com um numero so e DECIMAL(p,0), como no Tauri (REVISAO6 D)
    const s = if (it.next()) |text| std.fmt.parseInt(u32, std.mem.trim(u8, text, ws), 10) catch return null else 0;
    // p 0 daria DECIMAL(0,0), que o DuckDB recusa (REVISAO3 Z)
    if (it.next() != null or p == 0) return null;
    return .{ .decimal = .{ .p = @min(p, 38), .s = @min(s, p, 38) } };
}

// O literal de M = 2^50 / 10^s da flag DECIMAL: 1125899906842624e-<s> (s 0: 1125899906842624)
fn mlit(buf: *[24]u8, s: u32) []const u8 {
    return (if (s == 0) std.fmt.bufPrint(buf, "1125899906842624", .{}) else std.fmt.bufPrint(buf, "1125899906842624e-{d}", .{s})) catch unreachable;
}

// O tipo que a view da a candidata
fn castType(buf: []u8, cand: Cand) []const u8 {
    return switch (cand) {
        .boolean => "BOOLEAN",
        .decimal => |d| std.fmt.bufPrint(buf, "DECIMAL({d},{d})", .{ d.p, d.s }) catch unreachable,
    };
}

// A flag de encaixe de uma candidata, em SQL do SQLite: 1 = um valor guardado nao cabe no tipo (texto ou numero grande
// demais; booleano fora de 0/1). As casas decimais sao a 2a etapa, no DuckDB (writePlacesFlag)
fn writeFitFlag(out: *std.ArrayList(u8), gpa: Allocator, name: []const u8, cand: Cand) Allocator.Error!void {
    switch (cand) {
        .boolean => {
            try out.appendSlice(gpa, "max(CASE WHEN ");
            try query.writeIdent(out, gpa, name);
            try out.appendSlice(gpa, " IS NULL OR ");
            try query.writeIdent(out, gpa, name);
            try out.appendSlice(gpa, " IN (0, 1) THEN 0 ELSE 1 END)");
        },
        .decimal => |d| {
            try out.appendSlice(gpa, "max(CASE WHEN ");
            try query.writeIdent(out, gpa, name);
            try out.appendSlice(gpa, " IS NULL THEN 0 WHEN typeof(");
            try query.writeIdent(out, gpa, name);
            // sem abs(): o abs do SQLite estoura no inteiro -9223372036854775808 (REVISAO2 L2)
            var lb: [24]u8 = undefined;
            var mb: [24]u8 = undefined;
            const e = d.p - d.s;
            const lim = (if (e <= 18) std.fmt.bufPrint(&lb, "{d}", .{std.math.pow(u64, 10, e)}) else std.fmt.bufPrint(&lb, "1e{d}", .{e})) catch unreachable;
            try out.appendSlice(gpa, ") NOT IN ('integer', 'real') THEN 1 WHEN (");
            try query.writeIdent(out, gpa, name);
            try out.print(gpa, " >= {s} OR ", .{lim});
            try query.writeIdent(out, gpa, name);
            // um INTEGER ate F = (2^53 - 1) div 5^s' converte exato no DuckDB (c * 10^s em double), mesmo acima de M
            // (REVISAO5 I); s' acima de 22: F 0
            const f: u64 = if (d.s <= 22) 9007199254740991 / std.math.pow(u64, 5, d.s) else 0;
            try out.print(gpa, " <= -{s}) THEN 1 WHEN typeof(", .{lim});
            try query.writeIdent(out, gpa, name);
            try out.appendSlice(gpa, ") = 'integer' AND ");
            try query.writeIdent(out, gpa, name);
            try out.print(gpa, " <= {d} AND ", .{f});
            try query.writeIdent(out, gpa, name);
            try out.print(gpa, " >= -{d} THEN 0 WHEN (", .{f});
            // M = 2^50 / 10^s': acima dele o DuckDB, que multiplica por 10^s em double, nao converte exato (REVISAO3 M)
            try query.writeIdent(out, gpa, name);
            try out.print(gpa, " >= {s} OR ", .{mlit(&mb, d.s)});
            try query.writeIdent(out, gpa, name);
            // as casas decimais ficam para o DuckDB (writePlacesFlag; REVISAO4 R1)
            try out.print(gpa, " <= -{s}) THEN 1 ELSE 0 END)", .{mlit(&mb, d.s)});
        },
    }
}

// !T: The decimal-places flag of a DECIMAL(p,s) candidate, in DuckDB SQL on the file as DuckDB reads it: 1 = a value
// is not the double of a decimal with s places (its TRY_CAST to DECIMAL(p,s) and back is not the same double, or NULL)
fn writePlacesFlag(out: *std.ArrayList(u8), gpa: Allocator, name: []const u8, p: u32, s: u32) Allocator.Error!void {
    try out.appendSlice(gpa, "max(CASE WHEN ");
    try query.writeIdent(out, gpa, name);
    // TRY_CAST: um valor que arredonda alem do tipo da NULL (so a coluna dele nao cabe), em vez de derrubar a consulta
    // da tabela toda (REVISAO5 T)
    try out.appendSlice(gpa, " IS NULL THEN 0 WHEN CAST(TRY_CAST(");
    try query.writeIdent(out, gpa, name);
    try out.print(gpa, " AS DECIMAL({d},{d})) AS DOUBLE) = ", .{ p, s });
    try query.writeIdent(out, gpa, name);
    try out.appendSlice(gpa, " THEN 0 ELSE 1 END)");
}

fn anyCand(cands: []const ?Cand) bool {
    for (cands) |cand| if (cand != null) return true;
    return false;
}

// -------------------------------------------------------------------- tests

const t = std.testing;

test {
    // roda tambem os testes dos outros arquivos
    _ = query;
    _ = worker;
    _ = csv;
    _ = about;
    _ = capture;
    _ = gridtools;
    _ = xlsx;
    _ = exporter;
    _ = terms;
    _ = steps;
    _ = marks;
    _ = access;
    _ = settings;
    _ = i18n;
    _ = log;
    _ = display;
    _ = screen;
    _ = crashlog;
}

// Cria um banco de teste gravavel e fecha
pub fn makeSample(path: [:0]const u8) !void {
    var db = Db.init(t.allocator);
    defer db.close();
    try db.open(path, false);
    try db.exec("CREATE OR REPLACE TABLE people AS SELECT * FROM (VALUES " ++
        "(1, 'Ação', 10.5), (2, 'Bruno', NULL), (3, 'acao', 3.0), (4, 'Zé', 20.0)) v(id, name, score)");
    try db.exec("CREATE OR REPLACE TABLE big AS SELECT range AS n FROM range(250)");
    try db.exec("CREATE OR REPLACE TABLE strict (id INTEGER NOT NULL, note VARCHAR)");
}

pub fn tmpPath(buf: []u8, tmp: *const std.testing.TmpDir, name: []const u8) [:0]const u8 {
    return std.mem.printSentinel(buf, ".zig-cache/tmp/{s}/{s}", .{ tmp.sub_path, name }, 0) catch unreachable;
}

// Db de teste com a extensao sqlite: o teste roda numa pasta com a duckdb.dll e a extensao (build.zig)
pub fn testDb() Db {
    var db = Db.init(t.allocator);
    db.sqlite_ext = "sqlite_scanner.duckdb_extension";
    return db;
}

// O banco de exemplo (makeSample) num arquivo da pasta do teste e um Db de teste ja iniciado, sem nada aberto; quem chama
// fecha o db (1.5.3: um so para os testes de screen e worker, eram 4 copias)
pub fn startedSample(tmp: *const std.testing.TmpDir, buf: []u8) !struct { db: Db, path: [:0]const u8 } {
    const path = tmpPath(buf, tmp, "sample.duckdb");
    try makeSample(path);
    var db = testDb();
    errdefer db.close();
    try db.start();
    return .{ .db = db, .path = path };
}

// Um arquivo SQLite de teste feito pelo DuckDB (db de testDb, sem banco aberto): `sqls` rodam no SQLite pelo sqlite_query
// (o tipo declarado e o texto exato; aspas ja dobradas), `rows` no DuckDB com o arquivo anexado como w (os REAL entram
// como DOUBLE exato: o SQLite da extensao le literais de float de um jeito diferente a cada vez, REVISAO4 R2). 1.5.3: um
// so para os testes de db, exporter e worker (eram 9 copias das mesmas linhas)
pub fn sqliteFile(db: *Db, path: []const u8, comptime sqls: []const []const u8, comptime rows: []const [:0]const u8) !void {
    try db.start();
    try db.loadSqlite();
    var sb: [400]u8 = undefined;
    try db.exec(try std.fmt.bufPrintSentinel(&sb, "ATTACH '{s}' AS w (TYPE sqlite)", .{path}, 0));
    inline for (sqls) |s| try db.exec("SELECT * FROM sqlite_query('w', '" ++ s ++ "')");
    inline for (rows) |s| try db.exec(s);
    try db.exec("DETACH w");
}

test "412: a SQLite view over a dropped table stays in the list, only opening it fails, the file opens (as Tauri)" {
    var tmp = t.tmpDir(.{});
    defer tmp.cleanup();
    var buf: [256]u8 = undefined;
    const path = tmpPath(&buf, &tmp, "view.sqlite");
    var db = testDb();
    defer db.close();
    try sqliteFile(&db, path, &.{ "CREATE TABLE boa (id INTEGER)", "INSERT INTO boa VALUES (1)", "CREATE TABLE apagada (id INTEGER)", "CREATE VIEW quebrada AS SELECT * FROM apagada", "DROP TABLE apagada" }, &.{});
    try db.openReadOnly(path);
    try t.expectEqual(2, db.table_names.len);
    try t.expectEqualStrings("boa", db.table_names[0]);
    try t.expectEqualStrings("quebrada", db.table_names[1]);
    const cols = [_][]const u8{"id"};
    var boa = try db.page(.{ .table = "boa", .tables = db.table_names, .columns = &cols, .limit = 10 });
    defer boa.deinit();
    try t.expectEqual(1, boa.rows.len);
    try t.expectError(error.DuckDb, db.page(.{ .table = "quebrada", .tables = db.table_names, .columns = &cols, .limit = 10 }));
    try t.expect(std.mem.indexOf(u8, db.lastError(), "apagada") != null);
    // a contagem dela fica vazia na lista (era 0 na foto do exe de a43237c), a outra conta
    var counts: [2]u64 = undefined;
    try db.countMany(db.table_names, &counts);
    try t.expectEqual(1, counts[0]);
    try t.expectEqual(Db.uncounted, counts[1]);
    try t.expectEqual(1, Db.countedRows(&counts)); // o total do export de todas as tabelas, sem estourar
}

test "1.5.11: a SQLite table with a column named \"\" does not stop the file read through the typed views" {
    var tmp = t.tmpDir(.{});
    defer tmp.cleanup();
    var buf: [256]u8 = undefined;
    const path = tmpPath(&buf, &tmp, "unnamed.sqlite");
    var db = testDb();
    defer db.close();
    try sqliteFile(&db, path, &.{ "CREATE TABLE a (x TEXT, \"\" TEXT)", "INSERT INTO a VALUES (''one'', ''two'')", "CREATE TABLE b (ok BOOLEAN)", "CREATE TABLE k (id TEXT PRIMARY KEY, v)\nWITHOUT\n  ROWID", "INSERT INTO k VALUES (''q'', 7)" }, &.{});
    try db.openReadOnly(path);
    const cols = [_][]const u8{ "x", "" };
    const key = try db.rowKey("a", &cols);
    try t.expectEqual(query.RowKey.rowid, key);
    var g = try db.page(.{ .table = "a", .tables = db.table_names, .columns = &cols, .search = "one", .key = key, .with_key = true });
    defer g.deinit();
    try t.expectEqual(1, g.rows.len);
    try t.expectEqualStrings("two", g.rows[0][1].?);
    try t.expectEqual(query.RowKey.hash, try db.rowKey("k", &.{ "id", "v" })); // WITHOUT e ROWID em linhas separadas
    var k = try db.page(.{ .table = "k", .tables = db.table_names, .columns = &.{ "id", "v" } });
    defer k.deinit();
    try t.expectEqualStrings("7", k.rows[0][1].?);
}

test "Schema export: the tab titles and the nullable values in the screen language" {
    var tmp = t.tmpDir(.{});
    defer tmp.cleanup();
    var buf: [256]u8 = undefined;
    const path = tmpPath(&buf, &tmp, "schema.duckdb");
    try makeSample(path);
    var db = testDb();
    defer db.close();
    try db.openReadOnly(path);
    const sql = try query.buildSchemaExport(t.allocator, "strict", &.{ "Coluna", "Tipo", "Aceita \"nulo\"" }, &.{}, "Sim", "Não");
    defer t.allocator.free(sql);
    var g = try db.run(sql, &.{});
    defer g.deinit();
    try t.expectEqualStrings("Aceita \"nulo\"", g.columns[2]);
    try t.expectEqual(2, g.rows.len);
    try t.expectEqualStrings("id", g.rows[0][0].?);
    try t.expectEqualStrings("Não", g.rows[0][2].?); // id INTEGER NOT NULL
    try t.expectEqualStrings("Sim", g.rows[1][2].?);
}

test "Schema: the primary key is the fourth column only in a table that has one, with its position, and the export has it" {
    var tmp = t.tmpDir(.{});
    defer tmp.cleanup();
    var b: [2][256]u8 = undefined;
    const lite = tmpPath(&b[0], &tmp, "key.sqlite");
    const duck = tmpPath(&b[1], &tmp, "key.duckdb");
    var db = testDb();
    defer db.close();
    // a coluna DECIMAL faz o arquivo ser lido pelas views tipadas, que nao tem chave: a posicao vem do proprio SQLite
    try sqliteFile(&db, lite, &.{ "CREATE TABLE k (a INTEGER, \"o''b\" TEXT, c DECIMAL(5,2), PRIMARY KEY (\"o''b\", a))", "CREATE TABLE sem (a INTEGER)" }, &.{});
    try db.open(duck, false);
    try db.exec("CREATE TABLE k (a INTEGER, \"o'b\" VARCHAR, c DECIMAL(5,2) UNIQUE, PRIMARY KEY (\"o'b\", a))");
    try db.exec("CREATE TABLE sem (a INTEGER NOT NULL)");
    try db.open(":memory:", false);
    for ([_][]const u8{ lite, duck }, [_][3][]const u8{ .{ "2", "1", "" }, .{ "1", "1", "" } }) |path, want| { // em DuckDB sempre 1
        try db.openReadOnly(path);
        var sem = try db.schema("sem");
        defer sem.deinit();
        try t.expectEqual(3, sem.columns.len);
        var g = try db.schema("k");
        defer g.deinit();
        try t.expectEqualSlices(bool, &.{ false, false, false, true }, g.num_cols);
        const sql = try query.buildSchemaExport(t.allocator, "k", &.{ "Coluna", "Tipo", "Aceita nulo", "Chave primária" }, g.rows, "Sim", "Não");
        defer t.allocator.free(sql);
        var out = try db.run(sql, &.{});
        defer out.deinit();
        try t.expectEqualStrings("Chave primária", out.columns[3]);
        try t.expect(out.num_cols[3]); // numero tambem no Excel
        for (want, g.rows, out.rows) |pos, shown, exported| {
            try t.expectEqualStrings(pos, shown[3].?);
            try t.expectEqualStrings(pos, exported[3] orelse "");
        }
    }
}

test "SQL tab is read-only: reads run, every other statement is refused by its DuckDB statement type, nothing changes" {
    var tmp = t.tmpDir(.{});
    defer tmp.cleanup();
    var buf: [256]u8 = undefined;
    const path = tmpPath(&buf, &tmp, "ro.duckdb");
    try makeSample(path);
    var db = Db.init(t.allocator);
    defer db.close();
    try db.openReadOnly(path);
    const reads = [_][:0]const u8{
        "SELECT * FROM people",         "WITH x AS (SELECT 1 AS a) SELECT a FROM x",
        "FROM people",                  "VALUES (1), (2)",
        "TABLE people",                 "SHOW TABLES",
        "DESCRIBE people",              "SUMMARIZE people",
        "EXPLAIN SELECT * FROM people", "PRAGMA version",
        "PRAGMA table_info('people')",  "PRAGMA database_list",
        "select count(*) from big ;",   "/* c */ SELECT 1 -- fim",
    };
    for (reads) |sql| {
        var g = db.runReadOnly(sql, max_rows) catch |e| {
            std.debug.print("refused or failed: {s} ({t}: {s})\n", .{ sql, e, db.lastError() });
            return e;
        };
        g.deinit();
    }
    {
        // auditoria 1.5.1: o PIVOT sem a lista de valores (tipo MULTI) roda, como nas outras 3, com os valores em texto;
        // um CREATE TEMP ... AS PIVOT nao fica (transacao so de leitura, desfeita)
        var pv = try db.runReadOnly("PIVOT (SELECT name, id FROM people) ON name USING sum(id)", max_rows);
        defer pv.deinit();
        try t.expectEqual(1, pv.rows.len);
        try t.expectEqual(4, pv.columns.len);
        const bruno = for (pv.columns, 0..) |col, i| {
            if (std.mem.eql(u8, col, "Bruno")) break i;
        } else return error.TestUnexpectedResult;
        try t.expectEqualStrings("2", pv.rows[0][bruno].?);
    }
    if (db.runReadOnly("CREATE TEMP TABLE pv AS PIVOT people ON name USING count(*)", max_rows)) |g| {
        var grid = g;
        grid.deinit();
    } else |_| {}
    try t.expectError(error.DuckDb, db.exec("SELECT * FROM temp.main.pv"));
    {
        // 1.5.2: o SELECT tambem roda na transacao so de leitura, como nas outras 3 (sem ela o nextval mudava a
        // sequencia do banco em memoria)
        try db.exec("CREATE SEQUENCE memory.main.s");
        try t.expectError(error.DuckDb, db.runReadOnly("SELECT nextval('memory.main.s')", max_rows));
        var seq = try db.run("SELECT nextval('memory.main.s')", &.{});
        defer seq.deinit();
        try t.expectEqualStrings("1", seq.rows[0][0].?);
    }
    // escrita na memoria (o arquivo esta anexado so para leitura), configuracao, arquivos, outros bancos: recusados
    const writes = [_][:0]const u8{
        "CREATE TABLE memory.main.x (a INTEGER)",                         "CREATE TEMP TABLE x AS SELECT 1 AS a",
        "CREATE VIEW memory.main.v AS SELECT 1",                          "CREATE MACRO memory.main.f(a) AS a + 1",
        "INSERT INTO people VALUES (9, 'x', 1.0)",                        "UPDATE people SET name = 'x'",
        "DELETE FROM people",                                             "DROP TABLE people",
        "ALTER TABLE people ADD COLUMN z INTEGER",                        "WITH x AS (SELECT 1) INSERT INTO big SELECT * FROM x",
        "ATTACH ':memory:' AS other",                                     "DETACH src",
        "USE memory",                                                     "SET threads = 2",
        "RESET threads",                                                  "PRAGMA threads = 2",
        "PRAGMA enable_profiling",                                        "COPY people TO 'people_copy.csv'",
        "COPY (SELECT 1) TO 'one.csv'",                                   "EXPORT DATABASE 'exported'",
        "CALL pragma_version()",                                          "CHECKPOINT",
        "VACUUM",                                                         "BEGIN TRANSACTION",
        "PREPARE p AS SELECT 1",                                          "LOAD sqlite",
        "SELECT * FROM sqlite_attach('ro_other.sqlite', overwrite=true)",
    };
    // auditoria 1.5.1: EXPLAIN ANALYZE roda o comando e um COPY ... TO gravava o arquivo (o ROLLBACK nao o desfaz):
    // EXPLAIN so de uma consulta, sozinho e sem comentario, como nas outras 3
    const explains = [_][:0]const u8{
        "EXPLAIN ANALYZE COPY people TO 'explained.csv'",
        "explain analyse copy (select 1) to 'explained.csv'",
        "EXPLAIN (ANALYZE) COPY people TO 'explained.csv'",
        "EXPLAIN ANALYZE /* x */ COPY people TO 'explained.csv'",
        "EXPLAIN ANALYZE SELECT 1; SELECT 2",
        "EXPLAIN (FORMAT 'json') SELECT 1",
        "EXPLAIN ANALYZE (FORMAT JSON) COPY people TO 'explained.csv'", // 1.5.1: o de dentro nao e comando
    };
    for (writes ++ explains) |sql| {
        if (db.runReadOnly(sql, max_rows)) |g| {
            var grid = g;
            grid.deinit();
            std.debug.print("ran, should be refused: {s}\n", .{sql});
            return error.TestUnexpectedResult;
        } else |e| if (e != error.SqlReadOnly) {
            std.debug.print("{s}: {t} ({s})\n", .{ sql, e, db.lastError() });
            return error.TestUnexpectedResult;
        }
    }
    // EXPLAIN ANALYZE roda o comando explicado: a transacao desfeita nao deixa a tabela na memoria
    if (db.runReadOnly("EXPLAIN ANALYZE CREATE TABLE memory.main.sneaky AS SELECT 1 AS a", max_rows)) |g| {
        var grid = g;
        grid.deinit();
    } else |_| {}
    try t.expectError(error.DuckDb, db.exec("SELECT * FROM memory.main.sneaky"));
    // varios comandos (um modelo inserido depois do SQL que ja estava na caixa, 1.5.1): cada um passa pelo filtro antes
    // de qualquer um rodar; so de leitura, rodam e o resultado e o do ultimo, como nas outras 3
    try t.expectError(error.SqlReadOnly, db.runReadOnly("SELECT 1; DROP TABLE people", max_rows));
    try t.expectError(error.SqlReadOnly, db.runReadOnly("EXPLAIN ANALYZE CREATE TABLE memory.main.sneaky AS SELECT 1 AS a; DROP TABLE people", max_rows));
    try t.expectError(error.DuckDb, db.exec("SELECT * FROM memory.main.sneaky")); // nenhum rodou
    {
        var last = try db.runReadOnly("SELECT ';' AS one; -- nota; com ponto e virgula\n\nSELECT count(*) AS n FROM people;\n", max_rows);
        defer last.deinit();
        try t.expectEqualStrings("n", last.columns[0]);
        try t.expectEqualStrings("4", last.rows[0][0].?);
    }
    {
        // um comando so com texto depois do ";": a data aparece como texto, nao "(not text)" (auditoria 1.5.1)
        var one = try db.runReadOnly("SELECT DATE '2024-01-02' AS d; -- nota", max_rows);
        defer one.deinit();
        try t.expectEqualStrings("2024-01-02", one.rows[0][0].?);
    }
    // SQL errado: o erro do DuckDB, como antes
    try t.expectError(error.DuckDb, db.runReadOnly("SELEC 1", max_rows));
    try t.expect(std.mem.indexOf(u8, db.lastError(), "syntax error") != null);
    // nada mudou, e o que foi recusado nao criou arquivo
    try t.expectEqual(3, db.table_names.len);
    try t.expectEqual(4, try db.count(.{ .table = "people", .tables = db.table_names, .columns = &.{} }));
    try t.expectError(error.FileNotFound, std.Io.Dir.cwd().access(t.io, "one.csv", .{}));
    try t.expectError(error.FileNotFound, std.Io.Dir.cwd().access(t.io, "explained.csv", .{}));
    try t.expectError(error.FileNotFound, std.Io.Dir.cwd().access(t.io, "people_copy.csv", .{}));
    try t.expectError(error.FileNotFound, std.Io.Dir.cwd().access(t.io, "ro_other.sqlite", .{}));
    // MULTI e o PIVOT sem a lista de valores (1.5.1: roda, como nas outras 3)
    try t.expect(readsOnly(c.DUCKDB_STATEMENT_TYPE_SELECT) and readsOnly(c.DUCKDB_STATEMENT_TYPE_EXPLAIN) and readsOnly(c.DUCKDB_STATEMENT_TYPE_MULTI));
    for ([_]c.duckdb_statement_type{ c.DUCKDB_STATEMENT_TYPE_INSERT, c.DUCKDB_STATEMENT_TYPE_UPDATE, c.DUCKDB_STATEMENT_TYPE_DELETE, c.DUCKDB_STATEMENT_TYPE_CREATE, c.DUCKDB_STATEMENT_TYPE_DROP, c.DUCKDB_STATEMENT_TYPE_ALTER, c.DUCKDB_STATEMENT_TYPE_COPY, c.DUCKDB_STATEMENT_TYPE_ATTACH, c.DUCKDB_STATEMENT_TYPE_DETACH, c.DUCKDB_STATEMENT_TYPE_SET, c.DUCKDB_STATEMENT_TYPE_PRAGMA, c.DUCKDB_STATEMENT_TYPE_CALL, c.DUCKDB_STATEMENT_TYPE_LOAD, c.DUCKDB_STATEMENT_TYPE_TRANSACTION, c.DUCKDB_STATEMENT_TYPE_EXPORT, c.DUCKDB_STATEMENT_TYPE_INVALID }) |ty|
        try t.expect(!readsOnly(ty));
}

test "rejects bad extension and missing file" {
    var db = Db.init(t.allocator);
    defer db.close();
    try t.expectError(error.UnsupportedExtension, db.openReadOnly("invalid.txt"));
    try t.expectError(error.DuckDb, db.openReadOnly("definitely/not_exists.duckdb"));
    try t.expect(db.lastError().len > 0);
    try t.expect(!db.isOpen());
    // sem a extensao ao lado do programa: mensagem clara, sem tentar baixar
    try t.expectError(error.DuckDb, db.openReadOnly("x.sqlite"));
    try t.expect(std.mem.indexOf(u8, db.lastError(), "sqlite_scanner") != null);
}

test "list tables, schema, paging, search, filter, sort, read-only" {
    var tmp = t.tmpDir(.{});
    defer tmp.cleanup();
    var buf: [256]u8 = undefined;
    const path = tmpPath(&buf, &tmp, "sample.duckdb");
    try makeSample(path);

    var db = Db.init(t.allocator);
    defer db.close();
    try db.openReadOnly(path);
    try t.expectEqual(.duckdb, db.source.?);
    try t.expectEqual(3, db.table_names.len);
    try t.expect(query.contains(db.table_names, "people"));

    // somente leitura, como read_only=True do python_pyqt6
    try t.expectError(error.DuckDb, db.exec("CREATE TABLE nope (x INTEGER)"));
    try t.expectError(error.TableNotFound, db.schema("nope"));

    var sch = try db.schema("strict");
    defer sch.deinit();
    try t.expectEqualStrings("id", sch.rows[0][0].?);
    try t.expectEqualStrings("INTEGER", sch.rows[0][1].?);
    try t.expectEqualStrings("NO", sch.rows[0][2].?);
    try t.expectEqualStrings("YES", sch.rows[1][2].?);
    // a mesma consulta que main.zig usa para exportar o esquema (aba Schema -> CSV/xlsx)
    var sch_export = try db.run("SELECT column_name AS \"Column\", column_type AS \"Type\", \"null\" AS \"Null\" FROM (DESCRIBE \"strict\")", &.{});
    defer sch_export.deinit();
    try t.expectEqualStrings("Column", sch_export.columns[0]);
    try t.expectEqualStrings("NO", sch_export.rows[0][2].?);

    // paginacao: 250 linhas, pagina 3 de 100 tem 50
    const big_cols = [_][]const u8{"n"};
    var spec: query.Spec = .{ .table = "big", .tables = db.table_names, .columns = &big_cols, .sort_column = "n", .offset = 200 };
    try t.expectEqual(250, try db.count(spec));
    var p3 = try db.page(spec);
    defer p3.deinit();
    try t.expectEqual(50, p3.rows.len);
    try t.expectEqualStrings("200", p3.rows[0][0].?);

    // busca sem diferenciar caixa/acentos
    const cols = [_][]const u8{ "id", "name", "score" };
    spec = .{ .table = "people", .tables = db.table_names, .columns = &cols, .search = "ACAO", .sort_column = "id" };
    try t.expectEqual(2, try db.count(spec));
    var found = try db.page(spec);
    defer found.deinit();
    try t.expectEqualStrings("Ação", found.rows[0][1].?);
    try t.expectEqualStrings("name", found.columns[1]);
    // varias palavras: todas na mesma coluna, qualquer ordem ("Ação" e "acao"); em colunas diferentes nao casa
    spec.search = "ÃO  ac";
    try t.expectEqual(2, try db.count(spec));
    spec.search = "acao 10";
    try t.expectEqual(0, try db.count(spec));

    // criterios AND / OR, numerico e NULL
    spec = .{ .table = "people", .tables = db.table_names, .columns = &cols, .criteria = &.{
        .{ .column = "score", .op = .greater, .value = "5" },
        .{ .column = "name", .op = .starts_with, .value = "z" },
    } };
    try t.expectEqual(1, try db.count(spec));
    spec.match_any = true;
    try t.expectEqual(2, try db.count(spec));
    spec.criteria = &.{.{ .column = "score", .op = .is_null }};
    var nulls = try db.page(spec);
    defer nulls.deinit();
    try t.expectEqual(1, nulls.rows.len);
    try t.expect(nulls.rows[0][2] == null);
}

// Filtro do clique direito (coluna = valor exato), o mesmo em DuckDB, SQLite e Access (banco em memoria)
const filter_table = "o'k \"t\"";
const filter_ddl = " AS SELECT * FROM (VALUES ('U9A', 1, DATE '2026-07-14'), ('it''s \"q\"', 2, NULL), (NULL, NULL, NULL), " ++
    "('u9a', 10, DATE '2026-07-15'), ('', 3, NULL), ('U9A', 11, DATE '2026-07-14')) v(\"si\"\"gla\", n, d)";

fn expectExactFilters(db: *Db) !void {
    const cols = [_][]const u8{ "si\"gla", "n", "d" };
    const cases = [_]struct { query.Criterion, u64 }{
        .{ .{ .column = "si\"gla", .op = .exact, .value = "U9A" }, 2 }, // caixa conta: nao pega 'u9a'
        .{ .{ .column = "si\"gla", .op = .exact, .value = "it's \"q\"" }, 1 }, // aspas no valor
        .{ .{ .column = "si\"gla", .op = .exact, .value = "' OR '1'='1" }, 0 }, // injecao e so um texto que nao existe
        .{ .{ .column = "si\"gla", .op = .exact, .value = "" }, 1 }, // texto vazio nao e NULL
        .{ .{ .column = "si\"gla", .op = .is_null }, 1 },
        .{ .{ .column = "n", .op = .exact, .value = "1" }, 1 }, // inteiro: 1 nao pega 10 nem 11
        .{ .{ .column = "n", .op = .is_null }, 1 },
        .{ .{ .column = "d", .op = .exact, .value = "2026-07-14" }, 2 }, // data, pelo texto exibido
    };
    var spec: query.Spec = .{ .table = filter_table, .tables = db.table_names, .columns = &cols };
    for (cases) |case| {
        spec.criteria = &.{case[0]};
        try t.expectEqual(case[1], try db.count(spec));
    }
    // varios filtros somam (AND), combinam com a busca e respeitam o limite de linhas
    spec.criteria = &.{ cases[0][0], .{ .column = "d", .op = .exact, .value = "2026-07-14" }, .{ .column = "n", .op = .exact, .value = "11" } };
    spec.search = "u9";
    try t.expectEqual(1, try db.count(spec));
    spec.criteria = spec.criteria[0..1];
    spec.limit = 1;
    var g = try db.page(spec);
    defer g.deinit();
    try t.expectEqual(1, g.rows.len);
    try t.expectEqualStrings("U9A", g.rows[0][0].?);
}

test "exact value filter on DuckDB and SQLite (the converted Access file)" {
    var tmp = t.tmpDir(.{});
    defer tmp.cleanup();
    var b1: [256]u8 = undefined;
    var b2: [256]u8 = undefined;
    const duck = tmpPath(&b1, &tmp, "f.duckdb");
    const lite = tmpPath(&b2, &tmp, "f.sqlite");
    var ident: std.ArrayList(u8) = .empty;
    defer ident.deinit(t.allocator);
    try query.writeIdent(&ident, t.allocator, filter_table);
    var sql_buf: [1024]u8 = undefined;

    var db = testDb();
    defer db.close();
    try db.open(duck, false);
    try db.exec(try std.fmt.bufPrintSentinel(&sql_buf, "CREATE TABLE {s}" ++ filter_ddl, .{ident.items}, 0));
    try db.open(":memory:", false);
    try db.loadSqlite();
    try db.exec(try std.fmt.bufPrintSentinel(&sql_buf, "ATTACH '{s}' AS w (TYPE sqlite)", .{lite}, 0));
    try db.exec(try std.fmt.bufPrintSentinel(&sql_buf, "CREATE TABLE w.{s}" ++ filter_ddl, .{ident.items}, 0));
    try db.exec("DETACH w");

    try db.openReadOnly(duck);
    try expectExactFilters(&db);
    // o Access convertido e lido deste mesmo jeito (access.zig grava um SQLite)
    try db.openReadOnly(lite);
    try t.expectEqual(.sqlite, db.source.?);
    try expectExactFilters(&db);
}

test "grid marks DOUBLE/FLOAT columns and keeps their original text" {
    var db = Db.init(t.allocator);
    defer db.close();
    try db.start();
    var g = try db.run("SELECT 2316.0::DOUBLE AS d, 2.5::DOUBLE AS e, '2.0' AS s, 2::FLOAT AS f, 2 AS i, 2.0::DECIMAL(4,1) AS m", &.{});
    defer g.deinit();
    try t.expectEqualSlices(bool, &.{ true, true, false, true, false, false }, g.float_cols);
    try t.expectEqualSlices(bool, &.{ true, true, false, true, true, true }, g.num_cols); // numeros a direita
    // a celula guarda o texto do banco: copia e "Filter by this value" (CAST AS VARCHAR = ?) continuam iguais
    try t.expectEqualStrings("2316.0", g.rows[0][0].?);
    try t.expectEqualStrings("2.0", g.rows[0][2].?);
    try t.expectEqualStrings("2.0", g.rows[0][3].?);
}

test "free SQL result is capped at max_rows and streamed" {
    var db = Db.init(t.allocator);
    defer db.close();
    try db.start();
    var g = try db.run("SELECT * FROM range(10050)", &.{});
    defer g.deinit();
    try t.expectEqual(max_rows, g.rows.len);
    try t.expect(g.truncated);
    var exact = try db.run("SELECT * FROM range(10000)", &.{});
    defer exact.deinit();
    try t.expect(!exact.truncated and exact.rows.len == max_rows);
    // um resultado enorme nao e materializado: so os primeiros blocos sao calculados
    var huge = try db.run("SELECT a.range * 1000000 + b.range AS n FROM range(1000000) a, range(1000000) b", &.{});
    defer huge.deinit();
    try t.expect(huge.truncated and huge.rows.len == max_rows);

    // qualquer tipo chega como texto; ponto e virgula no fim nao quebra
    var v = try db.run("SELECT DATE '2026-07-14' AS d, 1.50::DECIMAL(5,2) AS m, TIMESTAMP '2026-07-14 10:00:00' AS ts, NULL AS n, [1, 2] AS l ;\n", &.{});
    defer v.deinit();
    try t.expectEqualStrings("ts", v.columns[2]);
    try t.expectEqualStrings("2026-07-14", v.rows[0][0].?);
    try t.expectEqualStrings("1.50", v.rows[0][1].?);
    try t.expectEqualStrings("2026-07-14 10:00:00", v.rows[0][2].?);
    try t.expect(v.rows[0][3] == null);
    try t.expectEqualStrings("[1, 2]", v.rows[0][4].?);
    try t.expectError(error.DuckDb, db.exec("SELEC nonsense"));
    try t.expect(std.mem.indexOf(u8, db.lastError(), "syntax error") != null);

    // tipos originais, para a planilha saber o que e numero
    var typed = try db.stream("SELECT 1::INTEGER AS i, 'x' AS s, 2.5::DECIMAL(4,1) AS d, true AS b", &.{}, .{ .types = true });
    defer typed.deinit();
    try t.expect(isNumericType(typed.types[0]) and !isNumericType(typed.types[1]) and isNumericType(typed.types[2]));
    try t.expect(isBoolType(typed.types[3]));

    // um parametro a mais falha no bind sem derrubar o programa
    try t.expectError(error.DuckDb, db.run("SELECT 1", &.{"extra"}));
}

test "reopen closes the previous file" {
    var tmp = t.tmpDir(.{});
    defer tmp.cleanup();
    var b1: [256]u8 = undefined;
    var b2: [256]u8 = undefined;
    const first = tmpPath(&b1, &tmp, "first.duckdb");
    const second = tmpPath(&b2, &tmp, "second.db");
    try makeSample(first);
    try makeSample(second);
    // .db de SQLite tambem abre (a extensao serve aos dois formatos)
    {
        var b3: [256]u8 = undefined;
        const lite_db = tmpPath(&b3, &tmp, "lite.db");
        var w = testDb();
        defer w.close();
        try w.open(":memory:", false);
        try w.loadSqlite();
        var sb: [400]u8 = undefined;
        try w.exec(try std.fmt.bufPrintSentinel(&sb, "ATTACH '{s}' AS l (TYPE sqlite)", .{lite_db}, 0));
        try w.exec("CREATE TABLE l.t AS SELECT 1 AS x");
        try w.exec("DETACH l");
        var r = testDb();
        defer r.close();
        try r.openReadOnly(lite_db);
        try t.expectEqual(.sqlite, r.source.?);
        try r.openReadOnly(second);
        try t.expectEqual(.duckdb, r.source.?);
    }

    var db = Db.init(t.allocator);
    defer db.close();
    try db.openReadOnly(first);
    try db.openReadOnly(second);
    // o primeiro arquivo ficou livre: da para abrir gravavel
    var other = Db.init(t.allocator);
    defer other.close();
    try other.open(first, false);
}

test "a file the engine refuses keeps the open one (owner 1.5.2: the previous file stays)" {
    var tmp = t.tmpDir(.{});
    defer tmp.cleanup();
    var b1: [256]u8 = undefined;
    const good = tmpPath(&b1, &tmp, "good.duckdb");
    try makeSample(good);
    const bad = [_][]const u8{ "bad.duckdb", "bad.sqlite", "bad.db" };
    const junk: [6000]u8 = @splat('x'); // texto, nenhum cabecalho de banco
    for (bad) |n| try tmp.dir.writeFile(t.io, .{ .sub_path = n, .data = &junk });
    var db = testDb();
    defer db.close();
    try db.openReadOnly(good);
    const names = db.table_names.len;
    for (bad) |n| {
        var b2: [256]u8 = undefined;
        if (db.openReadOnly(tmpPath(&b2, &tmp, n))) |_| return error.TestUnexpectedResult else |_| {}
        try t.expectEqual(.duckdb, db.source.?);
        try t.expectEqual(names, db.table_names.len);
        var g = try db.run("SELECT count(*) FROM people", &.{});
        g.deinit();
    }
    // o mesmo arquivo de novo: sem anexo de prova (o DuckDB recusa um caminho com dois nomes), fecha e abre
    try db.openReadOnly(good);
    try t.expectEqual(.duckdb, db.source.?);
}

test "sqlite file through the embedded DuckDB sqlite extension" {
    var tmp = t.tmpDir(.{});
    defer tmp.cleanup();
    var buf: [256]u8 = undefined;
    const path = tmpPath(&buf, &tmp, "sample.sqlite");
    var db = testDb();
    defer db.close();
    try sqliteFile(&db, path, &.{}, &.{"CREATE TABLE w.people AS SELECT * FROM (VALUES (1, 'Ação', 10.5), (2, NULL, NULL)) v(id, name, score)"});

    try db.openReadOnly(path);
    try t.expectEqual(.sqlite, db.source.?);
    try t.expectEqual(1, db.table_names.len);
    var g = try db.run("SELECT * FROM people ORDER BY id", &.{});
    defer g.deinit();
    try t.expectEqualStrings("Ação", g.rows[0][1].?);
    try t.expect(g.rows[1][1] == null);
    try t.expectError(error.DuckDb, db.exec("CREATE TABLE nope (x INTEGER)")); // somente leitura
}

test "counting many SQLite tables goes 32 per query, every count right (the 287 of DB3 at once crashed)" {
    var tmp = t.tmpDir(.{});
    defer tmp.cleanup();
    var buf: [256]u8 = undefined;
    const path = tmpPath(&buf, &tmp, "many.sqlite");
    var db = testDb();
    defer db.close();
    try db.start();
    try db.loadSqlite();
    var sql_buf: [400]u8 = undefined;
    try db.exec(try std.fmt.bufPrintSentinel(&sql_buf, "ATTACH '{s}' AS w (TYPE sqlite)", .{path}, 0));
    for (0..70) |i| try db.exec(try std.fmt.bufPrintSentinel(&sql_buf, "CREATE TABLE w.t{d:0>2} AS SELECT range AS n FROM range({d})", .{ i, i }, 0));
    try db.exec("DETACH w");
    try db.openReadOnly(path);
    try t.expectEqual(70, db.table_names.len);
    var counts: [70]u64 = undefined;
    try db.countMany(db.table_names, &counts);
    for (counts, 0..) |n, i| try t.expectEqual(i, n);
}
