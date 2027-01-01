// Exportacoes: banco inteiro para .duckdb/.sqlite/.xlsx, tabela ou resultado para .csv/.xlsx.
// !T: Exports run on the worker thread, stream the rows (constant memory), report progress, can be
// canceled, and write to "<dest>.part" first: the destination is replaced only when everything worked.

const std = @import("std");
const builtin = @import("builtin");
const dbm = @import("db.zig");
const query = dbm.query;
const xlsx = @import("xlsx.zig");
const csv = @import("csv.zig");
const access = @import("access.zig");
const Io = std.Io;
const Db = dbm.Db;

// Os inteiros que nao cabem nos 64 bits do SQLite (dono 28/12): a gravacao para com error.WideIntegers, a tela pergunta
// (Progress.wide) e ela recomeca com a resposta: o maior valor aceito ou a coluna inteira como texto exato
pub const WideChoice = enum { limit, text };
pub const int64_max = "9223372036854775807";
pub const int64_min = "-9223372036854775808";
const wide_name_max = 255; // bytes do nome da tabela e do da coluna na pergunta

pub const WideColumn = struct {
    name: [2 * wide_name_max + 1:0]u8 = @splat(0), // tabela.coluna
    value: [40:0]u8 = @splat(0), // o mais longe do limite (HUGEINT: ate 40 caracteres)
};

pub const Wide = struct {
    columns: u64 = 0,
    values: u64 = 0, // que nao cabem, somando todas as colunas
    first: [5]WideColumn = @splat(.{}), // as que a pergunta mostra

    pub fn add(w: *Wide, table: []const u8, column: []const u8, values: u64, value: []const u8) void {
        if (w.columns < w.first.len) {
            const c = &w.first[@intCast(w.columns)];
            _ = std.fmt.bufPrint(&c.name, "{s}.{s}", .{ dbm.gridtools.cutUtf8(table, wide_name_max), dbm.gridtools.cutUtf8(column, wide_name_max) }) catch unreachable;
            @memcpy(c.value[0..value.len], value);
        }
        w.columns += 1;
        w.values += values;
    }
};

// Progresso de um trabalho longo, lido pela thread da UI
pub const Progress = struct {
    done: std.atomic.Value(u64) = .init(0),
    total: std.atomic.Value(u64) = .init(0),
    cancel: std.atomic.Value(bool) = .init(false),
    wide_choice: ?WideChoice = null, // .sqlite: a resposta da pergunta dos inteiros; null: a gravacao para e pergunta
    wide: Wide = .{}, // .sqlite: as colunas da pergunta; a UI le depois de error.WideIntegers
    tables: u64 = 0, // quantas tabelas foram gravadas (a frase do fim: screen.exportedText)
    // .xlsx: o que o Excel nao comporta e ficou de fora; a UI le depois que o trabalho termina
    cut_cells: u64 = 0, // textos cortados em 32.767 caracteres
    cut_cols: u64 = 0, // colunas alem da 16.384a (somadas por tabela)
    // exportacao em pasta: a pasta temporaria que o desfazer guardou (nela ficaram arquivos antigos que nao voltaram)
    kept_buf: [path_max]u8 = undefined,
    kept_len: usize = 0,

    pub fn begin(p: *Progress, total: u64) void {
        p.done.store(0, .monotonic);
        p.total.store(total, .monotonic);
        p.tables = 0;
        p.cut_cells = 0;
        p.cut_cols = 0;
        p.kept_len = 0;
        p.wide = .{};
    }

    pub fn kept(p: *const Progress) []const u8 {
        return p.kept_buf[0..p.kept_len];
    }

    pub fn add(p: *Progress, n: u64) void {
        _ = p.done.fetchAdd(n, .monotonic);
    }

    pub fn check(p: *Progress) error{Canceled}!void {
        if (p.cancel.load(.monotonic)) return error.Canceled;
    }
};

pub const DbFormat = enum { duckdb, sqlite };
pub const FileFormat = enum { csv, xlsx, sqlite, duckdb };

// O que exportar de uma tabela ou do SQL livre
pub const Select = struct {
    sql: [:0]const u8,
    params: []const []const u8 = &.{},
    sheet: []const u8, // nome da aba (tabela ou "query")
    typed: bool = true, // banco: as colunas sao as da tabela de nome `sheet`, com os tipos do schema dela
};

// nome so desta exportacao: "<destino>.part" podia ser um arquivo do usuario (download do Firefox) e era apagado
fn partPath(io: Io, buf: []u8, dest: []const u8) error{NameTooLong}![]const u8 {
    return std.fmt.bufPrint(buf, "{s}.{d}-{x}.part", .{ dest, access.pid(), access.randomU64(io) }) catch error.NameTooLong;
}

fn oldPath(buf: []u8, dest: []const u8) error{NameTooLong}![]const u8 {
    return std.fmt.bufPrint(buf, "{s}.old", .{dest}) catch error.NameTooLong;
}

const deleteQuiet = access.deleteQuiet; // 1.5.3: uma funcao so (era uma copia da do access.zig)
const path_max = @import("settings.zig").path_max;
const out_alias = "mdb2sql_out"; // o arquivo de banco de saida, anexado (ATTACH) durante a exportacao

// Troca o destino pelo arquivo pronto (substitui o que existia, ja confirmado no dialogo)
fn commit(io: Io, part: []const u8, dest: []const u8) !void {
    try Io.Dir.cwd().rename(part, Io.Dir.cwd(), dest, io);
}

// O fim de uma gravacao: o Cancelar que chega ate aqui ainda vale, e o destino fica como estava
fn replace(io: Io, part: []const u8, dest: []const u8, progress: *Progress) !void {
    try progress.check();
    try commit(io, part, dest);
}

// Banco inteiro para um arquivo novo .duckdb ou .sqlite (todas as tabelas, com os tipos do DuckDB): um SELECT * por
// tabela no bundle, que grava tudo numa transacao so (1.5.3: era uma copia do ramo .sqlite/.duckdb do bundle)
pub fn database(db: *Db, io: Io, format: DbFormat, dest: []const u8, progress: *Progress) !void {
    var arena: std.heap.ArenaAllocator = .init(db.gpa);
    defer arena.deinit();
    const items = try arena.allocator().alloc(Select, db.table_names.len);
    for (db.table_names, items) |name, *item| {
        var src: std.ArrayList(u8) = .empty;
        try src.appendSlice(arena.allocator(), "SELECT * FROM ");
        try query.writeIdent(&src, arena.allocator(), name);
        item.* = .{ .sql = try src.toOwnedSliceSentinel(arena.allocator(), 0), .sheet = name };
    }
    _ = try bundle(db, io, switch (format) {
        .sqlite => .sqlite,
        .duckdb => .duckdb,
    }, items, dest, progress, 0);
}

// Fonte SQLite (o Access convertido tambem): o schema esta no tipo declarado de cada coluna, que o leitor do DuckDB
// simplifica (DECIMAL(p,s) e REAL viram DOUBLE, BOOLEAN vira BIGINT)
fn sqliteSource(db: *const Db) bool {
    return if (db.source) |s| s != .duckdb else false;
}

// !T: Column names and types of an output table, by the schema (item 20): from a SQLite source, the declared type of
// each column of `table` (PRAGMA table_info), which keeps DECIMAL(p,s), REAL and BOOLEAN; otherwise the DuckDB type
// of the query (DESCRIBE). Rows: [name, type].
fn outputColumns(db: *Db, gpa: std.mem.Allocator, table: ?[]const u8, item: Select) !dbm.Grid {
    var sql: std.ArrayList(u8) = .empty;
    defer sql.deinit(gpa);
    const declared = sqliteSource(db) and table != null;
    if (declared) {
        var inner: std.ArrayList(u8) = .empty;
        defer inner.deinit(gpa);
        try inner.appendSlice(gpa, "SELECT name, type FROM pragma_table_info(");
        try query.writeLiteral(&inner, gpa, table.?);
        try inner.appendSlice(gpa, ") ORDER BY cid");
        try sql.appendSlice(gpa, "SELECT * FROM sqlite_query('src', ");
        try query.writeLiteral(&sql, gpa, inner.items);
        try sql.appendSlice(gpa, ")");
    } else try sql.print(gpa, "DESCRIBE {s}", .{item.sql});
    return db.run(try zsql(&sql, gpa), if (declared) &.{} else item.params);
}

fn isWideInteger(duck: []const u8) bool {
    for ([_][]const u8{ "HUGEINT", "UHUGEINT", "UBIGINT" }) |w| if (std.mem.eql(u8, duck, w)) return true;
    return false;
}

// Das colunas HUGEINT, UHUGEINT e UBIGINT de `cols` ([nome, tipo]), na ordem delas e numa leitura so: quantos valores
// nao cabem em 64 bits e o mais longe do limite; null sem coluna dessas (nada se le)
fn beyondInt64(db: *Db, gpa: std.mem.Allocator, cols: dbm.Grid, item: Select) !?dbm.Grid {
    var sql: std.ArrayList(u8) = .empty;
    defer sql.deinit(gpa);
    var name: std.ArrayList(u8) = .empty;
    defer name.deinit(gpa);
    for (cols.rows) |r| if (isWideInteger(r[1] orelse "")) {
        name.clearRetainingCapacity();
        try query.writeIdent(&name, gpa, r[0] orelse "");
        try sql.appendSlice(gpa, if (sql.items.len == 0) "SELECT " else ", ");
        try sql.print(gpa, "count({0s}) FILTER (WHERE TRY_CAST({0s} AS BIGINT) IS NULL), " ++
            "CASE WHEN max({0s}) > " ++ int64_max ++ " THEN max({0s}) ELSE min({0s}) END", .{name.items});
    };
    if (sql.items.len == 0) return null;
    try sql.print(gpa, " FROM ({s})", .{item.sql});
    return try db.run(try zsql(&sql, gpa), item.params);
}

// !T: One table of a SQLite output (item 20): created by SQLite itself with the declared type of each column (the
// source's declared type, or query.sqliteType of the DuckDB type), then filled with the native values. DECIMAL stays
// DECIMAL in the schema and its values are stored as numbers; nothing numeric becomes text, except the integer columns
// past 64 bits when the user chose the exact text. Without a choice such a column goes to progress.wide and nothing
// more is written: the tables left are only checked, so that one question lists every column.
fn copyToSqlite(db: *Db, gpa: std.mem.Allocator, item: Select, schema_table: ?[]const u8, progress: *Progress) !void {
    const out_table = item.sheet;
    var cols = try outputColumns(db, gpa, schema_table, item);
    defer cols.deinit();
    const declared = sqliteSource(db) and schema_table != null;
    var beyond: ?dbm.Grid = if (declared) null else try beyondInt64(db, gpa, cols, item);
    defer if (beyond) |*g| g.deinit();
    var at: usize = 0; // a contagem da proxima coluna dessas em `beyond`, seguida do valor
    var limited: std.ArrayList(u8) = .empty; // as que vao no maior valor aceito
    defer limited.deinit(gpa);
    const names = try gpa.alloc([]const u8, cols.rows.len);
    defer gpa.free(names);
    const types = try gpa.alloc([]const u8, cols.rows.len);
    defer gpa.free(types);
    for (cols.rows, names, types, 0..) |r, *n, *ty, i| {
        n.* = r[0] orelse "";
        const raw = r[1] orelse "";
        // a coluna com valores que nao combinam com o tipo declarado vem como texto (Db.fitStored)
        ty.* = if (!declared) query.sqliteType(raw) else if (db.readsAsText(schema_table.?, i)) "TEXT" else raw;
        if (declared or !isWideInteger(raw)) continue;
        ty.* = "INTEGER"; // em DECIMAL(38,0) o SQLite arredondava acima de 2^53
        const values = try std.fmt.parseInt(u64, beyond.?.rows[0][at] orelse "0", 10);
        const value = beyond.?.rows[0][at + 1] orelse "";
        at += 2;
        if (values == 0) continue;
        const choice = progress.wide_choice orelse {
            progress.wide.add(out_table, n.*, values, value);
            continue;
        };
        if (choice == .text) {
            ty.* = "TEXT";
            continue;
        }
        var name: std.ArrayList(u8) = .empty;
        defer name.deinit(gpa);
        try query.writeIdent(&name, gpa, n.*);
        if (limited.items.len > 0) try limited.appendSlice(gpa, ", ");
        try limited.print(gpa, "coalesce(TRY_CAST({0s} AS BIGINT), CASE WHEN {0s} > 0 THEN " ++ int64_max ++ " WHEN {0s} < 0 THEN " ++ int64_min ++ " END) AS {0s}", .{name.items});
    }
    if (progress.wide.columns > 0) return;
    try db.createSqliteTable(out_alias, out_table, names, types);
    var sql: std.ArrayList(u8) = .empty;
    defer sql.deinit(gpa);
    try sql.appendSlice(gpa, "INSERT INTO " ++ out_alias ++ ".main.");
    try query.writeIdent(&sql, gpa, out_table);
    if (limited.items.len > 0) try sql.print(gpa, " SELECT * REPLACE ({s}) FROM ({s})", .{ limited.items, item.sql }) else try sql.print(gpa, " {s}", .{item.sql});
    try db.execWith(try zsql(&sql, gpa), item.params);
}

// !T: The SELECT of a DuckDB output (item 20): from a converted Access file, a column declared REAL (an Access Single,
// exact in 32 bits) takes back FLOAT, which the DuckDB reader simplified to DOUBLE; from any other SQLite file REAL is a
// 64-bit double and stays DOUBLE. DECIMAL(p,s) and BOOLEAN keep the type the source gives (the typed view's, only when
// every stored value fits, db.zig typedViews); the rest as read.
fn duckSelect(db: *Db, gpa: std.mem.Allocator, sql: *std.ArrayList(u8), schema_table: ?[]const u8, item: Select) !void {
    if (!sqliteSource(db) or schema_table == null) return sql.appendSlice(gpa, item.sql);
    var cols = try outputColumns(db, gpa, schema_table, item);
    defer cols.deinit();
    try sql.appendSlice(gpa, "SELECT ");
    for (cols.rows, 0..) |r, i| {
        if (i > 0) try sql.appendSlice(gpa, ", ");
        const name = r[0] orelse "";
        const ty = r[1] orelse "";
        const cast: ?[]const u8 = if (db.source.?.isAccess() and std.ascii.eqlIgnoreCase(ty, "REAL")) "FLOAT" else null;
        if (cast != null) try sql.appendSlice(gpa, "CAST(");
        try sql.appendSlice(gpa, "q.");
        try query.writeIdent(sql, gpa, name);
        if (cast) |cty| try sql.print(gpa, " AS {s})", .{cty});
        try sql.appendSlice(gpa, " AS ");
        try query.writeIdent(sql, gpa, name);
    }
    try sql.print(gpa, " FROM ({s}) q", .{item.sql});
}

// As linhas da tabela `table` do arquivo de saida, ainda na transacao
fn rowsWritten(db: *Db, gpa: std.mem.Allocator, table: []const u8) !u64 {
    var sql: std.ArrayList(u8) = .empty;
    defer sql.deinit(gpa);
    try sql.appendSlice(gpa, "SELECT COUNT(*) FROM " ++ out_alias ++ ".main.");
    try query.writeIdent(&sql, gpa, table);
    var g = try db.run(try zsql(&sql, gpa), &.{});
    defer g.deinit();
    return std.fmt.parseInt(u64, g.rows[0][0] orelse "0", 10) catch 0;
}

fn zsql(sql: *std.ArrayList(u8), gpa: std.mem.Allocator) ![:0]const u8 {
    try sql.append(gpa, 0);
    defer sql.items.len -= 1;
    return sql.items[0 .. sql.items.len - 1 :0];
}

// Todas as tabelas numa pasta do Excel, uma aba por tabela (tabela grande continua em "<nome> (2)"...)
pub fn workbookAll(db: *Db, io: Io, dest: []const u8, progress: *Progress, rows_per_sheet: usize) !void {
    const counts = try db.gpa.alloc(u64, db.table_names.len);
    defer db.gpa.free(counts);
    try db.countMany(db.table_names, counts);
    progress.begin(Db.countedRows(counts));

    var part_buf: [path_max]u8 = undefined;
    const part = try partPath(io, &part_buf, dest);
    var wb = try xlsx.Workbook.create(db.gpa, io, part);
    {
        errdefer deleteQuiet(io, part);
        defer wb.deinit();
        for (db.table_names) |name| {
            const built = try query.buildSelect(db.gpa, .{ .table = name, .tables = db.table_names, .columns = &.{}, .limit = 0 });
            defer built.deinit(db.gpa);
            try writeSheets(&wb, db, .{ .sql = built.sql, .sheet = name }, progress, rows_per_sheet);
        }
        try wb.finish();
    }
    replace(io, part, dest, progress) catch |e| {
        deleteQuiet(io, part);
        return e;
    };
    progress.tables = db.table_names.len;
}

// Uma consulta (tabela atual, linhas marcadas ou resultado) para .csv ou .xlsx, ou para um banco novo com uma tabela so, de
// nome `sheet`, pelo gravador do relatorio (bundle); devolve as linhas gravadas
pub fn selection(db: *Db, io: Io, format: FileFormat, sel: Select, dest: []const u8, progress: *Progress, total_hint: u64) !u64 {
    if (format == .sqlite or format == .duckdb) return writeDatabase(db, io, if (format == .sqlite) .sqlite else .duckdb, &.{sel}, dest, progress);
    progress.begin(total_hint);
    var part_buf: [path_max]u8 = undefined;
    const part = try partPath(io, &part_buf, dest);
    errdefer deleteQuiet(io, part);
    const before = progress.done.load(.monotonic);
    switch (format) {
        .xlsx => {
            var wb = try xlsx.Workbook.create(db.gpa, io, part);
            defer wb.deinit();
            try writeSheets(&wb, db, sel, progress, xlsx.max_data_rows);
            try wb.finish();
        },
        .csv => try writeCsv(db, io, sel, part, progress),
        .sqlite, .duckdb => unreachable, // acima
    }
    try replace(io, part, dest, progress);
    return progress.done.load(.monotonic) - before;
}

// Varias consultas num destino so
pub const BundleFormat = enum { xlsx, csv_dir, sqlite, duckdb };

// !T: Several queries into one destination: the sheets of one Excel workbook, one CSV file per query in the folder
// `dest` (<name>.csv; each file is written in a temporary folder inside `dest` and renamed, so a cancel leaves no half
// file), or the tables of a new SQLite/DuckDB file. Returns the rows written (workbook, CSV) or the tables created (database).
pub fn bundle(db: *Db, io: Io, format: BundleFormat, items: []const Select, dest: []const u8, progress: *Progress, total_hint: u64) !u64 {
    var part_buf: [path_max]u8 = undefined;
    switch (format) {
        .xlsx => {
            progress.begin(total_hint);
            const part = try partPath(io, &part_buf, dest);
            errdefer deleteQuiet(io, part);
            {
                var wb = try xlsx.Workbook.create(db.gpa, io, part);
                defer wb.deinit();
                for (items) |item| try writeSheets(&wb, db, item, progress, xlsx.max_data_rows);
                try wb.finish();
            }
            try replace(io, part, dest, progress);
            progress.tables = items.len;
            return progress.done.load(.monotonic);
        },
        .csv_dir => {
            // os .csv novos e as copias .old numa pasta temporaria propria dentro do destino (como as outras 3): nada ao
            // lado dos arquivos do usuario, e so no fim cada um vira o seu .csv. Cancelada ou com erro no meio, a
            // exportacao nao deixa parte dos arquivos nem troca os que ja estavam la (como no Go; 1.5.1)
            progress.begin(total_hint);
            var arena: std.heap.ArenaAllocator = .init(db.gpa);
            defer arena.deinit();
            const sheets = try arena.allocator().alloc([]const u8, items.len);
            for (items, sheets) |item, *s| s.* = item.sheet;
            const files = try csvNames(arena.allocator(), sheets);
            const work = try std.fmt.allocPrint(arena.allocator(), "{s}{s}.mdb2sql-export-{d}-{x}", .{ dest, std.fs.path.sep_str, access.pid(), access.randomU64(io) });
            try Io.Dir.cwd().createDir(io, work, .default_dir);
            var keep = false; // o desfazer nao devolveu um arquivo antigo: a pasta fica com ele
            defer if (!keep) Io.Dir.cwd().deleteTree(io, work) catch {};
            var file_buf: [path_max]u8 = undefined;
            for (items, files) |item, f| {
                try progress.check();
                try writeCsv(db, io, item, try csvPath(&part_buf, work, f), progress);
            }
            try progress.check(); // o Cancelar no ultimo arquivo: nenhum foi trocado ainda
            var old_buf: [path_max + 4]u8 = undefined; // + ".old"
            const had = try arena.allocator().alloc(bool, files.len);
            @memset(had, false);
            var placed: usize = 0;
            // roda antes do deleteTree acima: as copias .old voltam antes de a pasta temporaria sumir. Uma volta (ou a
            // remocao de um novo ja posto) que falha nao para as outras e guarda a pasta; o erro na tela diz qual (1.5.1)
            errdefer {
                for (files, had, 0..) |f, h, i| {
                    const file = csvPath(&file_buf, dest, f) catch continue;
                    if (i < placed) unplace(io, f, file) catch {
                        keep = true;
                    };
                    if (h) restore(io, f, oldPath(&old_buf, csvPath(&part_buf, work, f) catch unreachable) catch unreachable, file) catch {
                        keep = true;
                    };
                }
                if (keep) {
                    progress.kept_len = @min(work.len, progress.kept_buf.len);
                    @memcpy(progress.kept_buf[0..progress.kept_len], work[0..progress.kept_len]);
                }
            }
            // a file held by another program fails here, before anything is replaced
            for (files, had) |f, *h| {
                const file = try csvPath(&file_buf, dest, f);
                const st = Io.Dir.cwd().statFile(io, file, .{}) catch continue;
                if (st.kind != .file) continue;
                try commit(io, file, try oldPath(&old_buf, try csvPath(&part_buf, work, f)));
                h.* = true;
            }
            for (files) |f| {
                try commit(io, try csvPath(&part_buf, work, f), try csvPath(&file_buf, dest, f));
                placed += 1;
            }
            progress.tables = items.len;
            return progress.done.load(.monotonic);
        },
        .sqlite, .duckdb => {
            _ = try writeDatabase(db, io, if (format == .sqlite) .sqlite else .duckdb, items, dest, progress);
            return items.len;
        },
    }
}

// Cada item numa tabela de um arquivo SQLite ou DuckDB novo; devolve as linhas da unica tabela (0 com varias: a tela diz
// quantas tabelas)
fn writeDatabase(db: *Db, io: Io, format: DbFormat, items: []const Select, dest: []const u8, progress: *Progress) !u64 {
    var part_buf: [path_max]u8 = undefined;
    const gpa = db.gpa;
    if (format == .sqlite) try db.loadSqlite();
    const part = try partPath(io, &part_buf, dest);
    var wal_buf: [path_max + 4]u8 = undefined; // + ".wal"
    const wal = std.fmt.bufPrint(&wal_buf, "{s}.wal", .{part}) catch unreachable;
    deleteQuiet(io, part);
    deleteQuiet(io, wal);
    var sql: std.ArrayList(u8) = .empty;
    defer sql.deinit(gpa);
    try sql.appendSlice(gpa, "ATTACH ");
    try query.writeLiteral(&sql, gpa, part);
    try sql.appendSlice(gpa, if (format == .sqlite) " AS " ++ out_alias ++ " (TYPE sqlite)" else " AS " ++ out_alias);
    try db.exec(try zsql(&sql, gpa));
    errdefer {
        db.exec("ROLLBACK") catch {};
        db.exec("DETACH DATABASE IF EXISTS " ++ out_alias) catch {};
        deleteQuiet(io, part);
        deleteQuiet(io, wal);
    }
    // todas as tabelas numa transacao so: o arquivo e gravado uma vez no fim (SQLite: sem um commit por tabela)
    try db.exec("BEGIN TRANSACTION");
    progress.begin(if (items.len > 1) items.len else 0); // uma tabela so: sem total (nada de "0 de 1")
    for (items) |item| {
        try progress.check();
        // os itens do relatorio da Pesquisa Avançada sao as tabelas (as colunas delas, item 19 d): o schema vem
        // da tabela de mesmo nome
        const schema_table: ?[]const u8 = if (item.typed and query.contains(db.table_names, item.sheet)) item.sheet else null;
        if (format == .sqlite) {
            try copyToSqlite(db, gpa, item, schema_table, progress);
        } else {
            sql.clearRetainingCapacity();
            try sql.appendSlice(gpa, "CREATE TABLE " ++ out_alias ++ ".main.");
            try query.writeIdent(&sql, gpa, item.sheet);
            try sql.appendSlice(gpa, " AS ");
            try duckSelect(db, gpa, &sql, schema_table, item);
            try db.execWith(try zsql(&sql, gpa), item.params);
        }
        progress.add(1);
    }
    if (progress.wide.columns > 0) {
        try progress.check(); // o Cancelar no fim da ultima tabela: cancelada, sem perguntar
        return error.WideIntegers;
    }
    const rows = if (items.len == 1) try rowsWritten(db, gpa, items[0].sheet) else 0;
    try db.exec("COMMIT");
    try db.exec("DETACH DATABASE " ++ out_alias);
    try replace(io, part, dest, progress);
    progress.tables = items.len;
    return rows;
}

// Os testes fazem falhar a volta deste arquivo (nome dado por csvNames) no desfazer da exportacao em pasta
var test_fail_restore: []const u8 = "";
// Os testes fazem falhar a remocao deste arquivo novo ja posto, no mesmo desfazer
var test_fail_unplace: []const u8 = "";

// Devolve o arquivo antigo `f` da pasta temporaria ao seu lugar (o desfazer da exportacao em pasta)
fn restore(io: Io, f: []const u8, old: []const u8, file: []const u8) !void {
    if (builtin.is_test and std.mem.eql(u8, f, test_fail_restore)) return error.AccessDenied;
    try commit(io, old, file);
}

// Tira do destino o arquivo novo `f` ja posto (o desfazer da exportacao em pasta; uma falha guarda a pasta temporaria,
// como nas outras 3)
fn unplace(io: Io, f: []const u8, file: []const u8) !void {
    if (builtin.is_test and std.mem.eql(u8, f, test_fail_unplace)) return error.AccessDenied;
    try Io.Dir.cwd().deleteFile(io, file);
}

// <pasta>/<arquivo>, o arquivo dado por csvNames
pub fn csvPath(buf: []u8, dir: []const u8, file: []const u8) error{NameTooLong}![]const u8 {
    return std.fmt.bufPrint(buf, "{s}{s}{s}", .{ dir, std.fs.path.sep_str, file }) catch error.NameTooLong;
}

// !T: The file of each table or sheet in a folder export, as Go CSVNames: the characters a file name cannot have (and
// the control characters U+0000-U+001F) become "_", spaces and dots at the end go, an empty name or a device name (CON,
// LPT1...) gets "_" in front and a name already taken (case ignored) gets " (2)", " (3)"...
pub fn csvNames(a: std.mem.Allocator, names: []const []const u8) ![][]const u8 {
    const out = try a.alloc([]const u8, names.len);
    for (names, 0..) |n, i| {
        const clean = try a.dupe(u8, n);
        for (clean) |*ch| if (@import("settings.zig").badFileChar(ch.*)) {
            ch.* = '_';
        };
        var base = std.mem.trimEnd(u8, clean, " .");
        if (base.len == 0 or deviceName(base)) base = try std.fmt.allocPrint(a, "_{s}", .{base});
        var name = base;
        var k: usize = 2;
        while (for (out[0..i]) |o| {
            if (foldEql(o, name)) break true;
        } else false) : (k += 1) name = try std.fmt.allocPrint(a, "{s} ({d})", .{ base, k });
        out[i] = name;
    }
    for (out) |*o| o.* = try std.fmt.allocPrint(a, "{s}.csv", .{o.*});
    return out;
}

// Mesmo nome sem diferenciar caixa, letra a letra (UTF-8; texto invalido: so ASCII)
// shortcut: folds ASCII, Latin-1 and Latin Extended-A only, other scripts (Greek, Cyrillic...) are not folded; two names the file system sees as equal make the folder export fail, nothing is overwritten (the Greek-case guard test); fold those blocks too if such tables appear
fn foldEql(x: []const u8, y: []const u8) bool {
    var ix = (std.unicode.Utf8View.init(x) catch return std.ascii.eqlIgnoreCase(x, y)).iterator();
    var iy = (std.unicode.Utf8View.init(y) catch return std.ascii.eqlIgnoreCase(x, y)).iterator();
    while (true) {
        const cx = ix.nextCodepoint();
        const cy = iy.nextCodepoint();
        if (cx == null or cy == null) return cx == null and cy == null;
        if (foldCp(cx.?) != foldCp(cy.?)) return false;
    }
}

// Minuscula de uma letra ASCII, Latin-1 (U+00C0-U+00DE menos U+00D7) ou dos pares maiuscula/minuscula do Latin
// Extended-A (U+0100-U+017F; I com ponto, i sem ponto, kra, n apostrofado, Y com trema e s longo nao tem par no bloco)
fn foldCp(c: u21) u21 {
    return switch (c) {
        'A'...'Z', 0xC0...0xD6, 0xD8...0xDE => c + 0x20,
        0x100...0x12F, 0x132...0x137, 0x14A...0x177 => c | 1,
        0x139...0x148, 0x179...0x17E => if (c % 2 == 1) c + 1 else c,
        else => c,
    };
}

// CON, PRN, AUX, NUL, COM1-9, LPT1-9 (os nomes de aparelho do Windows), sem diferenciar caixa
fn deviceName(name: []const u8) bool {
    for ([_][]const u8{ "con", "prn", "aux", "nul" }) |d| if (std.ascii.eqlIgnoreCase(name, d)) return true;
    return name.len == 4 and (std.ascii.startsWithIgnoreCase(name, "com") or std.ascii.startsWithIgnoreCase(name, "lpt")) and name[3] >= '1' and name[3] <= '9';
}

fn writeCsv(db: *Db, io: Io, sel: Select, path: []const u8, progress: *Progress) !void {
    var rows = try db.stream(sel.sql, sel.params, .{ .types = true }); // os nomes como vieram no SQL, como no Excel
    defer rows.deinit();
    const file = try Io.Dir.cwd().createFile(io, path, .{});
    defer file.close(io);
    var buf: [64 * 1024]u8 = undefined;
    var fw = file.writer(io, &buf);
    const w = &fw.interface;
    try w.writeAll("\xEF\xBB\xBF"); // BOM: sem ele o Excel le UTF-8 como ANSI e estraga os acentos
    for (0..rows.n_cols) |i| {
        if (i > 0) try w.writeByte(',');
        try csv.writeField(w, rows.name(i));
    }
    try w.writeAll("\r\n");
    var cell_buf: [64]u8 = undefined;
    while (try rows.next()) {
        try progress.check();
        for (0..rows.size) |r| {
            for (0..rows.n_cols) |col| {
                if (col > 0) try w.writeByte(',');
                // uma coluna so e NULL: "" como o texto vazio, porque quem le um CSV pula a linha em branco
                const empty: ?[]const u8 = if (rows.n_cols == 1) "" else null;
                try csv.writeField(w, rows.cell(col, r, &cell_buf) orelse empty);
            }
            try w.writeAll("\r\n");
        }
        progress.add(rows.size);
    }
    try fw.end();
}

// Linhas de uma consulta em abas: cabecalho em cada aba, nova aba a cada `rows_per_sheet` linhas de dados
fn writeSheets(wb: *xlsx.Workbook, db: *Db, sel: Select, progress: *Progress, rows_per_sheet: usize) !void {
    var rows = try db.stream(sel.sql, sel.params, .{ .types = true });
    defer rows.deinit();
    const n = @min(rows.n_cols, xlsx.max_cols);
    progress.cut_cols += rows.n_cols - n;
    defer progress.cut_cells = wb.cut_cells;
    const cells = try db.gpa.alloc(xlsx.Cell, n);
    defer db.gpa.free(cells);
    const header = try db.gpa.alloc(xlsx.Cell, n);
    defer db.gpa.free(header);
    for (header, 0..) |*h, i| h.* = .{ .text = rows.name(i) };

    // Largura de cada coluna ajustada ao conteudo (item 19 g): o titulo e o primeiro bloco de linhas (ate 2.048),
    // lido antes de abrir a aba (as larguras vem antes dos dados no XML).
    // shortcut: only the first chunk is measured; a longer value further down is wider than its column
    var more = try rows.next();
    const widths = try db.gpa.alloc(u16, n);
    defer db.gpa.free(widths);
    var cell_buf: [64]u8 = undefined;
    for (widths, 0..) |*w, col| {
        w.* = textWidth(rows.name(col)) + 1; // o titulo em negrito e um pouco mais largo
        if (more) for (0..rows.size) |r| {
            w.* = @max(w.*, textWidth(rows.cell(col, r, &cell_buf) orelse ""));
        };
        w.* = std.math.clamp(w.* + 2, 6, 80);
    }

    var part: usize = 1;
    _ = try wb.beginSheet(sel.sheet, part, widths);
    try wb.writeRow(header);
    var in_sheet: usize = 0;
    while (more) : (more = try rows.next()) {
        try progress.check();
        for (0..rows.size) |r| {
            if (in_sheet == rows_per_sheet) {
                try wb.endSheet();
                part += 1;
                _ = try wb.beginSheet(sel.sheet, part, widths);
                try wb.writeRow(header);
                in_sheet = 0;
            }
            for (cells, 0..) |*cell, col| {
                const ty = if (col < rows.types.len) rows.types[col] else 0;
                cell.* = toCell(rows.cell(col, r, &cell_buf), ty);
            }
            try wb.writeRow(cells);
            in_sheet += 1;
        }
        progress.add(rows.size);
    }
    try wb.endSheet();
}

// Caracteres de um texto (UTF-8), ate 200: a medida da largura de uma coluna do Excel
fn textWidth(s: []const u8) u16 {
    const n = std.unicode.utf8CountCodepoints(s) catch s.len;
    return @intCast(@min(n, 200));
}

// Texto da celula -> celula da planilha, conforme o tipo original da coluna: numero e celula numerica, data e
// celula de data (item 19 c), NULL e celula vazia
fn toCell(text: ?[]const u8, ty: anytype) xlsx.Cell {
    const s = text orelse return .empty;
    if (dbm.isBoolType(ty)) return .{ .boolean = std.mem.eql(u8, s, "true") };
    if (dbm.isNumericType(ty) and xlsx.isExcelNumber(s)) return .{ .number = s };
    if (dbm.isDateType(ty)) if (xlsx.dateSerial(s)) |d| return .{ .date = d };
    return .{ .text = s };
}

// -------------------------------------------------------------------- tests

const t = std.testing;

fn sampleDb(tmp: *const std.testing.TmpDir, buf: []u8) !Db {
    const path = dbm.tmpPath(buf, tmp, "sample.duckdb");
    try dbm.makeSample(path);
    var db = dbm.testDb();
    errdefer db.close();
    try db.openReadOnly(path);
    return db;
}

test "whole database to .duckdb and .sqlite keeps every table, row and type" {
    var tmp = t.tmpDir(.{});
    defer tmp.cleanup();
    var b0: [256]u8 = undefined;
    var db = try sampleDb(&tmp, &b0);
    defer db.close();
    var p: Progress = .{};

    var b1: [256]u8 = undefined;
    const out_duck = dbm.tmpPath(&b1, &tmp, "out.duckdb");
    try database(&db, t.io, .duckdb, out_duck, &p);
    try t.expectEqual(3, p.done.load(.monotonic));
    var b2: [256]u8 = undefined;
    const out_lite = dbm.tmpPath(&b2, &tmp, "out.sqlite");
    try database(&db, t.io, .sqlite, out_lite, &p);
    var b3: [256]u8 = undefined;
    try t.expectError(error.FileNotFound, Io.Dir.cwd().access(t.io, dbm.tmpPath(&b3, &tmp, "out.sqlite.part"), .{}));
    // um "out.sqlite.part" do usuario (download em andamento) nao e tocado
    try tmp.dir.writeFile(t.io, .{ .sub_path = "out.sqlite.part", .data = "mine" });
    // de novo por cima: o destino existente e substituido
    try database(&db, t.io, .sqlite, out_lite, &p);

    var check = dbm.testDb();
    defer check.close();
    try check.openReadOnly(out_duck);
    try t.expectEqual(3, check.table_names.len);
    try t.expectEqual(250, try check.count(.{ .table = "big", .tables = check.table_names, .columns = &.{} }));
    var sch = try check.schema("strict");
    defer sch.deinit();
    try t.expectEqualStrings("INTEGER", sch.rows[0][1].?);

    try check.openReadOnly(out_lite);
    try t.expectEqual(3, check.table_names.len);
    var g = try check.run("SELECT name FROM people WHERE id = 1", &.{});
    defer g.deinit();
    try t.expectEqualStrings("Ação", g.rows[0][0].?);
    var part_buf: [8]u8 = undefined;
    try t.expectEqualStrings("mine", try tmp.dir.readFile(t.io, "out.sqlite.part", &part_buf));
}

test "items 19 h and 20: the schema keeps the nature of the numbers: SQLite saved with DECIMAL/REAL/INTEGER and numeric values, DuckDB saved back with DECIMAL, Excel numeric cells" {
    var tmp = t.tmpDir(.{});
    defer tmp.cleanup();
    var b: [4][256]u8 = undefined;
    const src = dbm.tmpPath(&b[0], &tmp, "money.duckdb");
    const lite = dbm.tmpPath(&b[1], &tmp, "money.sqlite");
    const back = dbm.tmpPath(&b[2], &tmp, "money_back.duckdb");
    const book = dbm.tmpPath(&b[3], &tmp, "money.xlsx");
    var db = dbm.testDb();
    defer db.close();
    try db.open(src, false);
    try db.exec("CREATE TABLE money AS SELECT * FROM (VALUES (1, 19.99::DECIMAL(19,4), 1234.56::DECIMAL(10,2), 0.5::FLOAT, 2316.25::DOUBLE, true, TIMESTAMP '2026-07-14 10:30:00', 'x')) " ++
        "v(id, preco, valor, razao, d, ativo, quando, nome)");
    try db.open(":memory:", false);
    try db.openReadOnly(src);
    var p: Progress = .{};
    try database(&db, t.io, .sqlite, lite, &p);
    // o SQLite salvo: o schema com o tipo de cada coluna e os numeros guardados como numero (nunca texto)
    try db.open(":memory:", false);
    try db.openReadOnly(lite);
    var decl = try db.run("SELECT string_agg(name || ' ' || type, ', ' ORDER BY cid) FROM sqlite_query('src', 'SELECT cid, name, type FROM pragma_table_info(''money'')')", &.{});
    defer decl.deinit();
    try t.expectEqualStrings("id INTEGER, preco DECIMAL(19,4), valor DECIMAL(10,2), razao REAL, d DOUBLE, ativo BOOLEAN, quando TIMESTAMP, nome TEXT", decl.rows[0][0].?);
    var kinds = try db.run("SELECT * FROM sqlite_query('src', 'SELECT typeof(id) || typeof(preco) || typeof(valor) || typeof(razao) || typeof(d) || typeof(ativo) FROM money')", &.{});
    defer kinds.deinit();
    try t.expectEqualStrings("integerrealrealrealrealinteger", kinds.rows[0][0].?);
    // do SQLite para o DuckDB: DECIMAL volta DECIMAL, BOOLEAN volta BOOLEAN; REAL de um SQLite comum fica DOUBLE (so o
    // Access convertido, com o Single de 32 bits, volta FLOAT; REVISAO2 Z-R)
    try database(&db, t.io, .duckdb, back, &p);
    // e para o Excel: os numeros sao celulas numericas, a data e data
    try workbookAll(&db, t.io, book, &p, xlsx.max_data_rows);
    var check = dbm.testDb();
    defer check.close();
    try check.openReadOnly(back);
    var types = try check.run("SELECT string_agg(column_name || ' ' || data_type, ', ' ORDER BY column_index) FROM duckdb_columns() WHERE table_name = 'money'", &.{});
    defer types.deinit();
    try t.expectEqualStrings("id BIGINT, preco DECIMAL(19,4), valor DECIMAL(10,2), razao DOUBLE, d DOUBLE, ativo BOOLEAN, quando TIMESTAMP, nome VARCHAR", types.rows[0][0].?);
    var vals = try check.run("SELECT preco::VARCHAR || '|' || valor::VARCHAR FROM money", &.{});
    defer vals.deinit();
    try t.expectEqualStrings("19.9900|1234.56", vals.rows[0][0].?);
    var razao = try check.run("SELECT razao = 0.5::DOUBLE FROM money", &.{});
    defer razao.deinit();
    try t.expectEqualStrings("true", razao.rows[0][0].?);
    const sheet = try xlsx.readPart(t.allocator, t.io, book, "xl/worksheets/sheet1.xml");
    defer t.allocator.free(sheet);
    try t.expect(std.mem.indexOf(u8, sheet, "<c r=\"B2\"><v>19.9900</v></c><c r=\"C2\"><v>1234.56</v></c><c r=\"D2\"><v>0.5</v></c>") != null);
    try t.expect(std.mem.indexOf(u8, sheet, "<c r=\"G2\" s=\"2\"><v>46217.4375</v></c>") != null);
}

test "an integer column goes to SQLite as INTEGER, or as exact text when a value does not fit in 64 bits" {
    var tmp = t.tmpDir(.{});
    defer tmp.cleanup();
    var b: [2][256]u8 = undefined;
    const src = dbm.tmpPath(&b[0], &tmp, "wide.duckdb");
    const out = dbm.tmpPath(&b[1], &tmp, "wide.sqlite");
    var db = dbm.testDb();
    defer db.close();
    try db.open(src, false);
    try db.exec("CREATE TABLE w AS SELECT * FROM (VALUES (100::HUGEINT, 9007199254740993::HUGEINT, 18446744073709551615::UBIGINT), (20, 1, 7), (3, NULL, NULL)) v(h, i, u)");
    try db.open(":memory:", false);
    try db.openReadOnly(src);
    var p: Progress = .{ .wide_choice = .text };
    try database(&db, t.io, .sqlite, out, &p);
    try db.open(":memory:", false);
    try db.openReadOnly(out);
    var decl = try db.run("SELECT string_agg(name || ' ' || type, ', ' ORDER BY cid) FROM sqlite_query('src', 'SELECT cid, name, type FROM pragma_table_info(''w'')')", &.{});
    defer decl.deinit();
    try t.expectEqualStrings("h INTEGER, i INTEGER, u TEXT", decl.rows[0][0].?);
    var vals = try db.run("SELECT * FROM sqlite_query('src', 'SELECT group_concat(h || ''|'' || coalesce(i, '''') || ''|'' || coalesce(u, ''''), '';'') FROM (SELECT * FROM w ORDER BY h)')", &.{});
    defer vals.deinit();
    try t.expectEqualStrings("3||;20|1|7;100|9007199254740993|18446744073709551615", vals.rows[0][0].?);
}

test "integers past 64 bits: without a choice SQLite writes nothing and lists every column; the largest value keeps INTEGER" {
    var tmp = t.tmpDir(.{});
    defer tmp.cleanup();
    var b: [2][256]u8 = undefined;
    const src = dbm.tmpPath(&b[0], &tmp, "wide.duckdb");
    const out = dbm.tmpPath(&b[1], &tmp, "wide.sqlite");
    try tmp.dir.writeFile(t.io, .{ .sub_path = "wide.sqlite", .data = "old" });
    var db = dbm.testDb();
    defer db.close();
    try db.open(src, false);
    try db.exec("CREATE TABLE a AS SELECT * FROM (VALUES (1, 100::HUGEINT, 9007199254740993::HUGEINT, 18446744073709551615::UBIGINT), (2, 20, -5, 7::UBIGINT), (3, 3, NULL, NULL)) v(id, h, i, u)");
    try db.exec("CREATE TABLE b AS SELECT * FROM (VALUES (1, '-170141183460469231731687303715884105728'::HUGEINT, '340282366920938463463374607431768211455'::UHUGEINT), " ++
        "(2, -9223372036854775809, 0::UHUGEINT), (3, 9223372036854775807, NULL)) v(id, \"min \"\"x\"\"\", big)");
    try db.open(":memory:", false);
    try db.openReadOnly(src);
    // sem resposta: uma pergunta com as colunas das 2 tabelas; o destino fica o de antes e nada sobra na pasta
    var p: Progress = .{};
    try t.expectError(error.WideIntegers, database(&db, t.io, .sqlite, out, &p));
    try t.expectEqual(3, p.wide.columns);
    try t.expectEqual(4, p.wide.values);
    for (p.wide.first[0..3], [_][2][]const u8{ .{ "a.u", "18446744073709551615" }, .{ "b.min \"x\"", "-170141183460469231731687303715884105728" }, .{ "b.big", "340282366920938463463374607431768211455" } }) |*c, want| {
        try t.expectEqualStrings(want[0], std.mem.sliceTo(&c.name, 0));
        try t.expectEqualStrings(want[1], std.mem.sliceTo(&c.value, 0));
    }
    var old: [8]u8 = undefined;
    try t.expectEqualStrings("old", try tmp.dir.readFile(t.io, "wide.sqlite", &old));
    var folder = try tmp.dir.openDir(t.io, ".", .{ .iterate = true });
    defer folder.close(t.io);
    var it = folder.iterate();
    while (try it.next(t.io)) |e| try t.expect(std.mem.indexOf(u8, e.name, ".part") == null);
    // com a resposta: so os valores que nao cabem mudam, e a coluna continua de numeros
    var got: std.ArrayList(u8) = .empty;
    defer got.deinit(t.allocator);
    for ([_]WideChoice{ .limit, .text }) |choice| {
        try db.openReadOnly(src);
        p.wide_choice = choice;
        try database(&db, t.io, .sqlite, out, &p);
        try t.expectEqual(0, p.wide.columns);
        try db.openReadOnly(out);
        try appendRows(&db, &got, "SELECT * FROM sqlite_query('src', 'SELECT (SELECT group_concat(type) FROM pragma_table_info(''a'')), (SELECT group_concat(type) FROM pragma_table_info(''b''))')");
        try appendRows(&db, &got, "SELECT * FROM sqlite_query('src', 'SELECT quote(h), quote(i), quote(u) FROM a ORDER BY id')");
        try appendRows(&db, &got, "SELECT * FROM sqlite_query('src', 'SELECT quote(\"min \"\"x\"\"\"), quote(big) FROM b ORDER BY id')");
    }
    try t.expectEqualStrings("INTEGER,INTEGER,INTEGER,INTEGER|INTEGER,INTEGER,INTEGER\n" ++
        "100|9007199254740993|9223372036854775807; 20|-5|7; 3|NULL|NULL\n" ++
        "-9223372036854775808|9223372036854775807; -9223372036854775808|0; 9223372036854775807|NULL\n" ++
        "INTEGER,INTEGER,INTEGER,TEXT|INTEGER,TEXT,TEXT\n" ++
        "100|9007199254740993|'18446744073709551615'; 20|-5|'7'; 3|NULL|NULL\n" ++
        "'-170141183460469231731687303715884105728'|'340282366920938463463374607431768211455'; '-9223372036854775809'|'0'; '9223372036854775807'|NULL\n", got.items);
}

test "cancel leaves no file behind" {
    var tmp = t.tmpDir(.{});
    defer tmp.cleanup();
    var b0: [256]u8 = undefined;
    var db = try sampleDb(&tmp, &b0);
    defer db.close();
    var p: Progress = .{};
    p.cancel.store(true, .monotonic);
    var b1: [256]u8 = undefined;
    const out = dbm.tmpPath(&b1, &tmp, "never.duckdb");
    try t.expectError(error.Canceled, database(&db, t.io, .duckdb, out, &p));
    try t.expectError(error.FileNotFound, Io.Dir.cwd().access(t.io, out, .{}));
    var b2: [256]u8 = undefined;
    try t.expectError(error.FileNotFound, Io.Dir.cwd().access(t.io, dbm.tmpPath(&b2, &tmp, "never.duckdb.part"), .{}));
    try t.expectError(error.Canceled, workbookAll(&db, t.io, dbm.tmpPath(&b1, &tmp, "never.xlsx"), &p, 100));
    try t.expectError(error.FileNotFound, Io.Dir.cwd().access(t.io, dbm.tmpPath(&b1, &tmp, "never.xlsx.part"), .{}));
    // 1.5.1: a pasta de CSV que para na 2a tabela (aqui um erro; o Cancelar para no mesmo ponto) nao fica com a 1a
    p.cancel.store(false, .monotonic);
    const items = [_]Select{ .{ .sql = "SELECT 1 AS a", .sheet = "one" }, .{ .sql = "SELECT * FROM nope", .sheet = "two" } };
    const dir = std.fs.path.dirname(out).?;
    if (bundle(&db, t.io, .csv_dir, &items, dir, &p, 0)) |_| return error.TestUnexpectedResult else |_| {}
    for ([_][]const u8{ "one.csv", "one.csv.part", "two.csv.part" }) |name|
        try t.expectError(error.FileNotFound, Io.Dir.cwd().access(t.io, dbm.tmpPath(&b2, &tmp, name), .{}));
}

// O Cancelar que chega depois da ultima linha ou tabela: nenhum bloco nem tabela a mais o confere, so a troca do destino
test "Cancel after the last row or table still counts: every format leaves the old file as it was and nothing beside it" {
    var tmp = t.tmpDir(.{});
    defer tmp.cleanup();
    var b: [2][256]u8 = undefined;
    const src = dbm.tmpPath(&b[0], &tmp, "src.duckdb");
    var db = dbm.testDb();
    defer db.close();
    try db.open(src, false);
    try db.exec("CREATE TABLE vazia (id INTEGER)");
    try db.open(":memory:", false);
    try db.openReadOnly(src);
    var p: Progress = .{};
    p.cancel.store(true, .monotonic);
    const none: Select = .{ .sql = "SELECT 1 AS n WHERE false", .sheet = "query" };
    for (0..6) |i| {
        errdefer std.debug.print("case {d}\n", .{i});
        try tmp.dir.writeFile(t.io, .{ .sub_path = "out.bin", .data = "old" });
        const out = dbm.tmpPath(&b[1], &tmp, "out.bin");
        try t.expectError(error.Canceled, switch (i) {
            0 => selection(&db, t.io, .csv, none, out, &p, 0),
            1 => selection(&db, t.io, .xlsx, none, out, &p, 0),
            2 => bundle(&db, t.io, .sqlite, &.{}, out, &p, 0),
            3 => bundle(&db, t.io, .duckdb, &.{}, out, &p, 0),
            4 => bundle(&db, t.io, .xlsx, &.{}, out, &p, 0),
            else => bundle(&db, t.io, .csv_dir, &.{}, std.fs.path.dirname(out).?, &p, 0), // antes de trocar o primeiro arquivo
        });
        var old: [8]u8 = undefined;
        try t.expectEqualStrings("old", try tmp.dir.readFile(t.io, "out.bin", &old));
    }
    try t.expectError(error.Canceled, workbookAll(&db, t.io, dbm.tmpPath(&b[1], &tmp, "out.bin"), &p, 100));
    var folder = try tmp.dir.openDir(t.io, ".", .{ .iterate = true });
    defer folder.close(t.io);
    var it = folder.iterate();
    while (try it.next(t.io)) |e| try t.expect(std.mem.eql(u8, e.name, "src.duckdb") or std.mem.eql(u8, e.name, "out.bin"));
}

// Excel: o erro do DuckDB (a view nao esta no catalogo dele), como no Python; .duckdb: o do SQLite, como no Rust
test "412: the export of the whole file stops with an error at the SQLite view over a dropped table (the README says so)" {
    var tmp = t.tmpDir(.{});
    defer tmp.cleanup();
    var buf: [256]u8 = undefined;
    const path = dbm.tmpPath(&buf, &tmp, "view.sqlite");
    var db = dbm.testDb();
    defer db.close();
    try dbm.sqliteFile(&db, path, &.{ "CREATE TABLE boa (id INTEGER)", "INSERT INTO boa VALUES (1)", "CREATE TABLE apagada (id INTEGER)", "CREATE VIEW quebrada AS SELECT * FROM apagada", "DROP TABLE apagada" }, &.{});
    try db.openReadOnly(path);
    var p: Progress = .{};
    var b1: [256]u8 = undefined;
    try t.expectError(error.DuckDb, workbookAll(&db, t.io, dbm.tmpPath(&b1, &tmp, "todas.xlsx"), &p, 100));
    try t.expect(std.mem.indexOf(u8, db.lastError(), "quebrada does not exist") != null);
    try t.expectError(error.DuckDb, database(&db, t.io, .duckdb, dbm.tmpPath(&b1, &tmp, "todas.duckdb"), &p));
    try t.expect(std.mem.indexOf(u8, db.lastError(), "no such table: main.apagada") != null); // aqui o do SQLite
}

test "1.5.1: tables whose file names clash each get their own CSV of the folder, named as Go CSVNames" {
    var tmp = t.tmpDir(.{});
    defer tmp.cleanup();
    var b0: [256]u8 = undefined;
    var db = try sampleDb(&tmp, &b0);
    defer db.close();
    var p: Progress = .{};
    try tmp.dir.createDirPath(t.io, "pasta");
    var b1: [256]u8 = undefined;
    const dir = dbm.tmpPath(&b1, &tmp, "pasta");
    const items = [_]Select{
        .{ .sql = "SELECT 1 AS n", .sheet = "a/b" }, .{ .sql = "SELECT 2 AS n", .sheet = "a:b" },
        .{ .sql = "SELECT 3 AS n", .sheet = "X" },   .{ .sql = "SELECT 4 AS n", .sheet = "x" },
    };
    try t.expectEqual(4, try bundle(&db, t.io, .csv_dir, &items, dir, &p, 0));
    var b2: [300]u8 = undefined;
    var cbuf: [64]u8 = undefined;
    inline for (.{ .{ "a_b.csv", "1" }, .{ "a_b (2).csv", "2" }, .{ "X.csv", "3" }, .{ "x (2).csv", "4" } }) |f| {
        const path = try std.fmt.bufPrint(&b2, "{s}/{s}", .{ dir, f[0] });
        try t.expectEqualStrings("\xEF\xBB\xBFn\r\n" ++ f[1] ++ "\r\n", try Io.Dir.cwd().readFile(t.io, path, &cbuf));
    }
    // os nomes esperados do teste do Go (features_test.go, CSVNames)
    var arena: std.heap.ArenaAllocator = .init(t.allocator);
    defer arena.deinit();
    const go = try csvNames(arena.allocator(), &.{ "a/b", "A_B", "CON", "x.", "q:\"*?<>|\\" });
    for ([_][]const u8{ "a_b.csv", "A_B (2).csv", "_CON.csv", "x.csv", "q________.csv" }, go) |want, got| try t.expectEqualStrings(want, got);
}

test "1.5.1: a control character (U+0000-U+001F) in a CSV file name becomes _" {
    var arena: std.heap.ArenaAllocator = .init(t.allocator);
    defer arena.deinit();
    try t.expectEqualStrings("a_b.csv", (try csvNames(arena.allocator(), &.{"a\tb"}))[0]);
}

test "1.5.1: CSV file names that differ only in the case of a Latin letter get (2)" {
    var arena: std.heap.ArenaAllocator = .init(t.allocator);
    defer arena.deinit();
    const names = try csvNames(arena.allocator(), &.{ "Medições", "MEDIÇÕES" });
    try t.expectEqualStrings("Medições.csv", names[0]);
    try t.expectEqualStrings("MEDIÇÕES (2).csv", names[1]);
}

test "1.5.1: the folder export replaces its files all or nothing (a target it cannot replace leaves every old file)" {
    var tmp = t.tmpDir(.{});
    defer tmp.cleanup();
    var b0: [256]u8 = undefined;
    var db = try sampleDb(&tmp, &b0);
    defer db.close();
    var p: Progress = .{};
    // b.csv e uma pasta com um arquivo: nenhuma troca a substitui
    try tmp.dir.createDirPath(t.io, "pasta/b.csv");
    try tmp.dir.writeFile(t.io, .{ .sub_path = "pasta/a.csv", .data = "old" });
    try tmp.dir.writeFile(t.io, .{ .sub_path = "pasta/b.csv/keep.txt", .data = "keep" });
    var b1: [256]u8 = undefined;
    const items = [_]Select{ .{ .sql = "SELECT 1 AS n", .sheet = "a" }, .{ .sql = "SELECT 2 AS n", .sheet = "b" } };
    if (bundle(&db, t.io, .csv_dir, &items, dbm.tmpPath(&b1, &tmp, "pasta"), &p, 0)) |_| return error.TestUnexpectedResult else |_| {}
    var cbuf: [16]u8 = undefined;
    try t.expectEqualStrings("old", try tmp.dir.readFile(t.io, "pasta/a.csv", &cbuf));
    try t.expectEqualStrings("keep", try tmp.dir.readFile(t.io, "pasta/b.csv/keep.txt", &cbuf));
    // nada a mais na pasta (nem .part nem .old)
    var folder = try tmp.dir.openDir(t.io, "pasta", .{ .iterate = true });
    defer folder.close(t.io);
    var it = folder.iterate();
    var n: usize = 0;
    while (try it.next(t.io)) |e| : (n += 1) try t.expect(std.mem.eql(u8, e.name, "a.csv") or std.mem.eql(u8, e.name, "b.csv"));
    try t.expectEqual(2, n);
}

test "1.5.1: the folder export works in its own temporary folder: the user's a.csv.old and b.csv.part stay, none is left" {
    var tmp = t.tmpDir(.{});
    defer tmp.cleanup();
    var b0: [256]u8 = undefined;
    var db = try sampleDb(&tmp, &b0);
    defer db.close();
    var p: Progress = .{};
    try tmp.dir.createDirPath(t.io, "pasta");
    try tmp.dir.writeFile(t.io, .{ .sub_path = "pasta/a.csv", .data = "old" });
    try tmp.dir.writeFile(t.io, .{ .sub_path = "pasta/a.csv.old", .data = "mine" });
    try tmp.dir.writeFile(t.io, .{ .sub_path = "pasta/b.csv.part", .data = "mine" });
    var b1: [256]u8 = undefined;
    const items = [_]Select{ .{ .sql = "SELECT 1 AS n", .sheet = "a" }, .{ .sql = "SELECT NULL AS n", .sheet = "b" } };
    try t.expectEqual(2, try bundle(&db, t.io, .csv_dir, &items, dbm.tmpPath(&b1, &tmp, "pasta"), &p, 0));
    var cbuf: [16]u8 = undefined;
    try t.expectEqualStrings("\xEF\xBB\xBFn\r\n1\r\n", try tmp.dir.readFile(t.io, "pasta/a.csv", &cbuf));
    try t.expectEqualStrings("\xEF\xBB\xBFn\r\n\"\"\r\n", try tmp.dir.readFile(t.io, "pasta/b.csv", &cbuf)); // nao uma linha em branco
    try t.expectEqualStrings("mine", try tmp.dir.readFile(t.io, "pasta/a.csv.old", &cbuf));
    try t.expectEqualStrings("mine", try tmp.dir.readFile(t.io, "pasta/b.csv.part", &cbuf));
    var folder = try tmp.dir.openDir(t.io, "pasta", .{ .iterate = true });
    defer folder.close(t.io);
    var it = folder.iterate();
    while (try it.next(t.io)) |e| try t.expect(!std.mem.startsWith(u8, e.name, ".mdb2sql-export-"));
}

test "1.5.1: two tables whose CSV names are one file for Windows (Greek case) make the folder export fail; nothing is overwritten" {
    if (builtin.os.tag != .windows) return error.SkipZigTest;
    var tmp = t.tmpDir(.{});
    defer tmp.cleanup();
    var b0: [256]u8 = undefined;
    var db = try sampleDb(&tmp, &b0);
    defer db.close();
    var p: Progress = .{};
    try tmp.dir.createDirPath(t.io, "pasta");
    try tmp.dir.writeFile(t.io, .{ .sub_path = "pasta/old.csv", .data = "old" });
    var b1: [256]u8 = undefined;
    // "Α" (U+0391) e "α" (U+03B1): Α.csv e α.csv sao o mesmo arquivo no Windows
    const items = [_]Select{ .{ .sql = "SELECT 1 AS n", .sheet = "\u{391}" }, .{ .sql = "SELECT 2 AS n", .sheet = "\u{3B1}" } };
    if (bundle(&db, t.io, .csv_dir, &items, dbm.tmpPath(&b1, &tmp, "pasta"), &p, 0)) |_| return error.TestUnexpectedResult else |_| {}
    var cbuf: [16]u8 = undefined;
    try t.expectEqualStrings("old", try tmp.dir.readFile(t.io, "pasta/old.csv", &cbuf));
    // so o old.csv na pasta (nem CSV novo nem a pasta temporaria)
    var folder = try tmp.dir.openDir(t.io, "pasta", .{ .iterate = true });
    defer folder.close(t.io);
    var it = folder.iterate();
    var n: usize = 0;
    while (try it.next(t.io)) |e| : (n += 1) try t.expectEqualStrings("old.csv", e.name);
    try t.expectEqual(1, n);
}

test "1.5.1: a placed CSV that the folder export undo cannot delete keeps the temporary folder, named in the error" {
    var tmp = t.tmpDir(.{});
    defer tmp.cleanup();
    var b0: [256]u8 = undefined;
    var db = try sampleDb(&tmp, &b0);
    defer db.close();
    var p: Progress = .{};
    // b.csv e uma pasta: a troca dele falha com a.csv (novo, sem antigo) ja posto; tirar o a.csv falha (forcado)
    try tmp.dir.createDirPath(t.io, "pasta/b.csv");
    var b1: [256]u8 = undefined;
    const items = [_]Select{ .{ .sql = "SELECT 1 AS n", .sheet = "a" }, .{ .sql = "SELECT 2 AS n", .sheet = "b" } };
    test_fail_unplace = "a.csv";
    defer test_fail_unplace = "";
    if (bundle(&db, t.io, .csv_dir, &items, dbm.tmpPath(&b1, &tmp, "pasta"), &p, 0)) |_| return error.TestUnexpectedResult else |_| {}
    try t.expect(p.kept().len > 0);
    var kept = try Io.Dir.cwd().openDir(t.io, p.kept(), .{});
    kept.close(t.io);
}

test "1.5.1: the folder export undo tries every file; an old file that cannot go back keeps the temporary folder, named in the error" {
    var tmp = t.tmpDir(.{});
    defer tmp.cleanup();
    var b0: [256]u8 = undefined;
    var db = try sampleDb(&tmp, &b0);
    defer db.close();
    var p: Progress = .{};
    // b.csv e uma pasta: a troca dele falha com a.csv ja posto, e o desfazer roda; a volta de a.csv falha (forcada)
    try tmp.dir.createDirPath(t.io, "pasta/b.csv");
    try tmp.dir.writeFile(t.io, .{ .sub_path = "pasta/a.csv", .data = "old a" });
    try tmp.dir.writeFile(t.io, .{ .sub_path = "pasta/c.csv", .data = "old c" });
    var b1: [256]u8 = undefined;
    const items = [_]Select{ .{ .sql = "SELECT 1 AS n", .sheet = "a" }, .{ .sql = "SELECT 2 AS n", .sheet = "b" }, .{ .sql = "SELECT 3 AS n", .sheet = "c" } };
    test_fail_restore = "a.csv";
    defer test_fail_restore = "";
    if (bundle(&db, t.io, .csv_dir, &items, dbm.tmpPath(&b1, &tmp, "pasta"), &p, 0)) |_| return error.TestUnexpectedResult else |_| {}
    var cbuf: [16]u8 = undefined;
    // o desfazer seguiu depois da falha: c.csv voltou
    try t.expectEqualStrings("old c", try tmp.dir.readFile(t.io, "pasta/c.csv", &cbuf));
    // a pasta temporaria ficou, com a copia de a.csv
    var folder = try tmp.dir.openDir(t.io, "pasta", .{ .iterate = true });
    defer folder.close(t.io);
    var it = folder.iterate();
    var nb: [128]u8 = undefined;
    var old_a: []const u8 = "(no temporary folder)";
    while (try it.next(t.io)) |e| if (std.mem.startsWith(u8, e.name, ".mdb2sql-export-")) {
        old_a = try std.fmt.bufPrint(&nb, "pasta/{s}/a.csv.old", .{e.name});
    };
    try t.expectEqualStrings("old a", tmp.dir.readFile(t.io, old_a, &cbuf) catch old_a);
    // o erro diz qual pasta (a linha embaixo do erro na tela)
    try t.expect(std.mem.endsWith(u8, p.kept(), std.fs.path.dirname(old_a).?["pasta/".len..]));
    var mb: [600]u8 = undefined;
    var eb: [600]u8 = undefined;
    try t.expectEqualStrings(try std.fmt.bufPrint(&eb, "The old files are kept in {s}", .{p.kept()}), dbm.i18n.fmtIn(.en, &mb, "err_old_kept", .{p.kept()}));
}

// As linhas de um SQL num texto: celulas com |, linhas com "; ", NULL escrito NULL
fn appendRows(db: *Db, out: *std.ArrayList(u8), sql: [:0]const u8) !void {
    var g = try db.run(sql, &.{});
    defer g.deinit();
    for (g.rows, 0..) |row, r| {
        if (r > 0) try out.appendSlice(t.allocator, "; ");
        for (row, 0..) |cell, c| {
            if (c > 0) try out.append(t.allocator, '|');
            try out.appendSlice(t.allocator, cell orelse "NULL");
        }
    }
    try out.append(t.allocator, '\n');
}

// O banco salvo em SQLite e em DuckDB, lido de volta: as consultas `lite` no primeiro; as colunas, os tipos e as linhas da
// tabela t no segundo
fn appendSaved(db: *Db, tmp: *const std.testing.TmpDir, got: *std.ArrayList(u8), lite: []const [:0]const u8) !void {
    var b: [256]u8 = undefined;
    var p: Progress = .{};
    var check = dbm.testDb();
    defer check.close();
    const lite_out = dbm.tmpPath(&b, tmp, "out.sqlite");
    try database(db, t.io, .sqlite, lite_out, &p);
    try check.openReadOnly(lite_out);
    try got.appendSlice(t.allocator, "sqlite: ");
    for (lite) |sql| try appendRows(&check, got, sql);
    const duck_out = dbm.tmpPath(&b, tmp, "out.duckdb");
    try database(db, t.io, .duckdb, duck_out, &p);
    try check.openReadOnly(duck_out);
    try got.appendSlice(t.allocator, "duckdb: ");
    try appendRows(&check, got, "SELECT string_agg(column_name || ' ' || data_type, ', ' ORDER BY column_index) FROM duckdb_columns() WHERE database_name = 'src' AND table_name = 't'");
    try appendRows(&check, got, "SELECT * FROM t ORDER BY id");
}

test "1.5.1: SQLite columns declared DECIMAL(p,s) and BOOLEAN read with that type: grid, CSV, SQLite and DuckDB exports" {
    var tmp = t.tmpDir(.{});
    defer tmp.cleanup();
    var b: [2][256]u8 = undefined;
    const lite = dbm.tmpPath(&b[0], &tmp, "typed.sqlite");
    var db = dbm.testDb();
    defer db.close();
    try sqliteFile(&db, lite, &.{ "CREATE TABLE t (id INTEGER, price DECIMAL(10,2), ok BOOLEAN)", "INSERT INTO t VALUES (1, 1.5, 1), (2, -1, 0), (3, NULL, NULL)" }, &.{});
    try db.openReadOnly(lite);
    var got: std.ArrayList(u8) = .empty;
    defer got.deinit(t.allocator);
    // a grade: o tipo de cada coluna e o texto de cada celula
    try got.appendSlice(t.allocator, "grid: ");
    try appendRows(&db, &got, "SELECT string_agg(column_name || ' ' || column_type, ', ') FROM (DESCRIBE t)");
    try appendRows(&db, &got, "SELECT * FROM t ORDER BY id");
    var p: Progress = .{};
    const csv_out = dbm.tmpPath(&b[1], &tmp, "t.csv");
    _ = try selection(&db, t.io, .csv, .{ .sql = "SELECT * FROM t ORDER BY id", .sheet = "t" }, csv_out, &p, 3);
    var cbuf: [256]u8 = undefined;
    try got.print(t.allocator, "csv: {s}\n", .{try Io.Dir.cwd().readFile(t.io, csv_out, &cbuf)});
    // os salvos lidos de volta: SQLite (tipo declarado; tipo guardado e valor de cada celula) e DuckDB
    try appendSaved(&db, &tmp, &got, &.{
        "SELECT * FROM sqlite_query('src', 'SELECT group_concat(name || '' '' || type, '', '') FROM pragma_table_info(''t'')')",
        "SELECT * FROM sqlite_query('src', 'SELECT typeof(id) || '':'' || quote(id), typeof(price) || '':'' || quote(price), typeof(ok) || '':'' || quote(ok) FROM t ORDER BY id')",
    });
    try t.expectEqualStrings("grid: id BIGINT, price DECIMAL(10,2), ok BOOLEAN\n1|1.50|true; 2|-1.00|false; 3|NULL|NULL\n" ++
        "csv: \xEF\xBB\xBFid,price,ok\r\n1,1.50,true\r\n2,-1.00,false\r\n3,,\r\n\n" ++
        "sqlite: id INTEGER, price DECIMAL(10,2), ok BOOLEAN\ninteger:1|real:1.5|integer:1; integer:2|integer:-1|integer:0; integer:3|null:NULL|null:NULL\n" ++
        "duckdb: id BIGINT, price DECIMAL(10,2), ok BOOLEAN\n1|1.50|true; 2|-1.00|false; 3|NULL|NULL\n", got.items);
}

test "1.5.1: a declared DECIMAL or BOOLEAN column keeps its type only when every stored value fits; the others read as before" {
    var tmp = t.tmpDir(.{});
    defer tmp.cleanup();
    var b: [2][256]u8 = undefined;
    const lite = dbm.tmpPath(&b[0], &tmp, "fit.sqlite");
    var db = dbm.testDb();
    defer db.close();
    try sqliteFile(&db, lite, &.{"CREATE TABLE t (id INTEGER, a DECIMAL(10,2), b DECIMAL(10,2), c DECIMAL(5,2), f BOOLEAN, g BOOLEAN)"}, &.{
        "INSERT INTO w.t VALUES (1, 1.5::DOUBLE, 1.239::DOUBLE, 1e6::DOUBLE, 1, 2), (2, NULL, 2, 3, 0, -1)",
    });
    try db.openReadOnly(lite);
    var got: std.ArrayList(u8) = .empty;
    defer got.deinit(t.allocator);
    try got.appendSlice(t.allocator, "grid: ");
    try appendRows(&db, &got, "SELECT string_agg(column_name || ' ' || column_type, ', ') FROM (DESCRIBE t)");
    // a tabela le sem erro (1e6 em DECIMAL(5,2) era um Conversion Error)
    appendRows(&db, &got, "SELECT * FROM t ORDER BY id") catch |e| {
        std.debug.print("{s}\n", .{db.lastError()});
        return e;
    };
    var p: Progress = .{};
    const csv_out = dbm.tmpPath(&b[1], &tmp, "t.csv");
    _ = try selection(&db, t.io, .csv, .{ .sql = "SELECT * FROM t ORDER BY id", .sheet = "t" }, csv_out, &p, 2);
    var cbuf: [256]u8 = undefined;
    try got.print(t.allocator, "csv: {s}\n", .{try Io.Dir.cwd().readFile(t.io, csv_out, &cbuf)});
    // Salvar como SQLite: cada celula guardada (classe e valor) igual a do arquivo de origem
    const cells = "SELECT * FROM sqlite_query('src', 'SELECT typeof(id) || '':'' || quote(id), typeof(a) || '':'' || quote(a), typeof(b) || '':'' || quote(b), " ++
        "typeof(c) || '':'' || quote(c), typeof(f) || '':'' || quote(f), typeof(g) || '':'' || quote(g) FROM t ORDER BY id')";
    try got.appendSlice(t.allocator, "source: ");
    try appendRows(&db, &got, cells);
    try appendSaved(&db, &tmp, &got, &.{cells});
    const stored = "integer:1|real:1.5|real:1.239|integer:1000000|integer:1|integer:2; integer:2|null:NULL|integer:2|integer:3|integer:0|integer:-1\n";
    try t.expectEqualStrings("grid: id BIGINT, a DECIMAL(10,2), b DOUBLE, c DOUBLE, f BOOLEAN, g BIGINT\n1|1.50|1.239|1000000.0|true|2; 2|NULL|2.0|3.0|false|-1\n" ++
        "csv: \xEF\xBB\xBFid,a,b,c,f,g\r\n1,1.50,1.239,1000000.0,true,2\r\n2,,2.0,3.0,false,-1\r\n\n" ++
        "source: " ++ stored ++ "sqlite: " ++ stored ++
        "duckdb: id BIGINT, a DECIMAL(10,2), b DOUBLE, c DOUBLE, f BOOLEAN, g BIGINT\n1|1.50|1.239|1000000.0|true|2; 2|NULL|2.0|3.0|false|-1\n", got.items);
}

test "1.5.1: a DECIMAL column holding the smallest 64-bit integer opens and reads untyped (the fit flag does not overflow)" {
    var tmp = t.tmpDir(.{});
    defer tmp.cleanup();
    var b: [256]u8 = undefined;
    const lite = dbm.tmpPath(&b, &tmp, "min.sqlite");
    var db = dbm.testDb();
    defer db.close();
    try sqliteFile(&db, lite, &.{ "CREATE TABLE n (id INTEGER, d DECIMAL(10,2))", "INSERT INTO n VALUES (1, -9223372036854775808)" }, &.{});
    db.openReadOnly(lite) catch |e| {
        std.debug.print("{s}\n", .{db.lastError()});
        return e;
    };
    var got: std.ArrayList(u8) = .empty;
    defer got.deinit(t.allocator);
    try appendRows(&db, &got, "SELECT string_agg(column_name || ' ' || column_type, ', ') FROM (DESCRIBE n)");
    try appendRows(&db, &got, "SELECT count(*) FROM n");
    // d como a coluna c do teste acima (DECIMAL que nao cabe): DOUBLE
    try t.expectEqualStrings("id BIGINT, d DOUBLE\n1\n", got.items);
}

test "1.5.1: a REAL column of a plain SQLite file is saved with its exact 64-bit values (FLOAT only for a converted Access)" {
    var tmp = t.tmpDir(.{});
    defer tmp.cleanup();
    var b: [3][256]u8 = undefined;
    const lite = dbm.tmpPath(&b[0], &tmp, "real.sqlite");
    var db = dbm.testDb();
    defer db.close();
    try sqliteFile(&db, lite, &.{"CREATE TABLE r (id INTEGER, x REAL)"}, &.{"INSERT INTO w.r VALUES (1, 0.1::DOUBLE), (2, 1e300::DOUBLE)"});
    try db.openReadOnly(lite);
    var p: Progress = .{};
    const lite_out = dbm.tmpPath(&b[1], &tmp, "out.sqlite");
    try database(&db, t.io, .sqlite, lite_out, &p);
    const duck_out = dbm.tmpPath(&b[2], &tmp, "out.duckdb");
    database(&db, t.io, .duckdb, duck_out, &p) catch |e| {
        std.debug.print("{s}\n", .{db.lastError()});
        return e;
    };
    const want = [_]f64{ 0.1, 1e300 };
    var check = dbm.testDb();
    defer check.close();
    // Salvar como SQLite: as duas linhas real, com o valor exato
    try check.openReadOnly(lite_out);
    var g = try check.run("SELECT * FROM sqlite_query('src', 'SELECT typeof(x), x FROM r ORDER BY id')", &.{});
    defer g.deinit();
    try t.expectEqual(2, g.rows.len);
    for (g.rows, want) |row, w| {
        try t.expectEqualStrings("real", row[0].?);
        try t.expectEqual(w, try std.fmt.parseFloat(f64, row[1].?));
    }
    // Salvar como DuckDB: x DOUBLE, com o valor exato
    try check.openReadOnly(duck_out);
    var ty = try check.run("SELECT data_type FROM duckdb_columns() WHERE database_name = 'src' AND table_name = 'r' AND column_name = 'x'", &.{});
    defer ty.deinit();
    try t.expectEqualStrings("DOUBLE", ty.rows[0][0].?);
    var d = try check.run("SELECT x FROM r ORDER BY id", &.{});
    defer d.deinit();
    try t.expectEqual(2, d.rows.len);
    for (d.rows, want) |row, w| try t.expectEqual(w, try std.fmt.parseFloat(f64, row[0].?));
}

const sqliteFile = dbm.sqliteFile;

test "1.5.1: a DECIMAL value with too many digits to convert exactly does not fit: the column reads DOUBLE with its exact values" {
    var tmp = t.tmpDir(.{});
    defer tmp.cleanup();
    var b: [2][256]u8 = undefined;
    const lite = dbm.tmpPath(&b[0], &tmp, "m.sqlite");
    var db = dbm.testDb();
    defer db.close();
    // os doubles exatos pelo DuckDB: o SQLite do leitor le o literal 90782541791057.33 como ...3125 e
    // 999999999999999.9 como 1e15 (nao arredonda certo)
    try sqliteFile(&db, lite, &.{"CREATE TABLE m (id INTEGER, a DECIMAL(18,2), b DECIMAL(16,1), c DECIMAL(18,2))"}, &.{
        "INSERT INTO w.m VALUES (1, 90782541791057.33::DOUBLE, 999999999999999.9::DOUBLE, 1.25::DOUBLE), (2, NULL, NULL, 2.5::DOUBLE)",
    });
    try db.openReadOnly(lite);
    var got: std.ArrayList(u8) = .empty;
    defer got.deinit(t.allocator);
    try appendRows(&db, &got, "SELECT string_agg(column_name || ' ' || column_type, ', ') FROM (DESCRIBE m)");
    var p: Progress = .{};
    const csv_out = dbm.tmpPath(&b[1], &tmp, "m.csv");
    _ = try selection(&db, t.io, .csv, .{ .sql = "SELECT id, c FROM m ORDER BY id", .sheet = "m" }, csv_out, &p, 2);
    var cbuf: [64]u8 = undefined;
    try got.appendSlice(t.allocator, try Io.Dir.cwd().readFile(t.io, csv_out, &cbuf));
    try t.expectEqualStrings("id BIGINT, a DOUBLE, b DOUBLE, c DECIMAL(18,2)\n\xEF\xBB\xBFid,c\r\n1,1.25\r\n2,2.50\r\n", got.items);
    // o DuckDB multiplica por 10^s em double: com o tipo declarado, a lia 90782541791057.32 e b 999999999999999.8
    var g = try db.run("SELECT a, b FROM m WHERE id = 1", &.{});
    defer g.deinit();
    errdefer std.debug.print("a {s}, b {s}\n", .{ g.rows[0][0].?, g.rows[0][1].? });
    try t.expectEqual(@as(f64, 90782541791057.33), try std.fmt.parseFloat(f64, g.rows[0][0].?));
    try t.expectEqual(@as(f64, 999999999999999.9), try std.fmt.parseFloat(f64, g.rows[0][1].?));
}

test "1.5.1: a fit query that fails (a SQLite view that breaks when it runs) does not stop the open; that view's columns read untyped" {
    var tmp = t.tmpDir(.{});
    defer tmp.cleanup();
    var b: [2][256]u8 = undefined;
    const lite = dbm.tmpPath(&b[0], &tmp, "v.sqlite");
    var db = dbm.testDb();
    defer db.close();
    try sqliteFile(&db, lite, &.{
        "CREATE TABLE t (id INTEGER, d DECIMAL(10,2), n INTEGER)",
        // DISTINCT: o SQLite nao pula o abs, que estoura nesse n
        "CREATE VIEW v AS SELECT DISTINCT d, abs(n) AS a FROM t",
    }, &.{"INSERT INTO w.t VALUES (1, 1.5::DOUBLE, 1), (2, 2.5::DOUBLE, -9223372036854775808)"});
    db.openReadOnly(lite) catch |e| {
        std.debug.print("{s}\n", .{db.lastError()});
        return e;
    };
    var got: std.ArrayList(u8) = .empty;
    defer got.deinit(t.allocator);
    try appendRows(&db, &got, "SELECT string_agg(column_name || ' ' || column_type, ', ') FROM (DESCRIBE t)");
    var p: Progress = .{};
    const csv_out = dbm.tmpPath(&b[1], &tmp, "t.csv");
    _ = try selection(&db, t.io, .csv, .{ .sql = "SELECT id, d FROM t ORDER BY id", .sheet = "t" }, csv_out, &p, 2);
    var cbuf: [64]u8 = undefined;
    try got.appendSlice(t.allocator, try Io.Dir.cwd().readFile(t.io, csv_out, &cbuf));
    try t.expectEqualStrings("id BIGINT, d DECIMAL(10,2), n BIGINT\n\xEF\xBB\xBFid,d\r\n1,1.50\r\n2,2.50\r\n", got.items);
}

test "1.5.1: the decimal places of the fit check are decided in DuckDB: 30 opens of one file give the same types every time" {
    var tmp = t.tmpDir(.{});
    defer tmp.cleanup();
    var b: [2][256]u8 = undefined;
    const lite = dbm.tmpPath(&b[0], &tmp, "q.sqlite");
    var db = dbm.testDb();
    defer db.close();
    try sqliteFile(&db, lite, &.{"CREATE TABLE q(id INTEGER, x DECIMAL(15,2), y DECIMAL(10,2))"}, &.{
        "INSERT INTO w.q VALUES (1, 1234567890123.45::DOUBLE, 1.239::DOUBLE), (2, 0.07::DOUBLE, 1.5::DOUBLE), (3, 98765432109.87::DOUBLE, NULL)",
    });
    const csv_out = dbm.tmpPath(&b[1], &tmp, "q.csv");
    var got: std.ArrayList(u8) = .empty;
    defer got.deinit(t.allocator);
    // o SQLite da extensao (3.38.1) da round() diferente a cada vez no mesmo processo
    for (0..30) |n| {
        try db.openReadOnly(lite);
        got.clearRetainingCapacity();
        try appendRows(&db, &got, "SELECT string_agg(column_name || ' ' || column_type, ', ') FROM (DESCRIBE q)");
        var p: Progress = .{};
        _ = try selection(&db, t.io, .csv, .{ .sql = "SELECT x FROM q ORDER BY id", .sheet = "q" }, csv_out, &p, 3);
        var cbuf: [128]u8 = undefined;
        try got.appendSlice(t.allocator, try Io.Dir.cwd().readFile(t.io, csv_out, &cbuf));
        errdefer std.debug.print("open {d}\n", .{n + 1});
        try t.expectEqualStrings("id BIGINT, x DECIMAL(15,2), y DOUBLE\n\xEF\xBB\xBFx\r\n1234567890123.45\r\n0.07\r\n98765432109.87\r\n", got.items);
    }
}

test "1.5.1: a value that rounds past its DECIMAL makes only its own column untyped (stage 2 uses TRY_CAST)" {
    var tmp = t.tmpDir(.{});
    defer tmp.cleanup();
    var b: [2][256]u8 = undefined;
    const lite = dbm.tmpPath(&b[0], &tmp, "w.sqlite");
    var db = dbm.testDb();
    defer db.close();
    try sqliteFile(&db, lite, &.{"CREATE TABLE w(id INTEGER, x DECIMAL(10,2), y DECIMAL(10,2))"}, &.{
        "INSERT INTO w.main.w VALUES (1, 99999999.999::DOUBLE, 1.5::DOUBLE), (2, 1.25::DOUBLE, 3::DOUBLE)",
    });
    db.openReadOnly(lite) catch |e| {
        std.debug.print("{s}\n", .{db.lastError()});
        return e;
    };
    var got: std.ArrayList(u8) = .empty;
    defer got.deinit(t.allocator);
    try appendRows(&db, &got, "SELECT string_agg(column_name || ' ' || column_type, ', ') FROM (DESCRIBE w)");
    var p: Progress = .{};
    const csv_out = dbm.tmpPath(&b[1], &tmp, "w.csv");
    _ = try selection(&db, t.io, .csv, .{ .sql = "SELECT y FROM w ORDER BY id", .sheet = "w" }, csv_out, &p, 2);
    var cbuf: [64]u8 = undefined;
    try got.appendSlice(t.allocator, try Io.Dir.cwd().readFile(t.io, csv_out, &cbuf));
    // 99999999.999 arredonda para 100000000.00, alem do DECIMAL(10,2): so x fica sem o tipo
    try t.expectEqualStrings("id BIGINT, x DOUBLE, y DECIMAL(10,2)\n\xEF\xBB\xBFy\r\n1.50\r\n3.00\r\n", got.items);
}

test "1.5.1: an INTEGER whose cast to the DECIMAL is exact keeps the type, even at or above M" {
    var tmp = t.tmpDir(.{});
    defer tmp.cleanup();
    var b: [2][256]u8 = undefined;
    const lite = dbm.tmpPath(&b[0], &tmp, "i.sqlite");
    var db = dbm.testDb();
    defer db.close();
    try sqliteFile(&db, lite, &.{"CREATE TABLE i(id INTEGER, a DECIMAL(38,10), b DECIMAL(18,0), c DECIMAL(38,10))"}, &.{
        "INSERT INTO w.main.i VALUES (1, 200000, 1125899906842625, 200000), (2, 7, 3, 1000000000)",
    });
    db.openReadOnly(lite) catch |e| {
        std.debug.print("{s}\n", .{db.lastError()});
        return e;
    };
    var got: std.ArrayList(u8) = .empty;
    defer got.deinit(t.allocator);
    // os valores ficam INTEGER no arquivo (afinidade NUMERIC)
    try appendRows(&db, &got, "SELECT * FROM sqlite_query('src', 'SELECT typeof(a) || typeof(b) || typeof(c) FROM i ORDER BY id')");
    try appendRows(&db, &got, "SELECT string_agg(column_name || ' ' || column_type, ', ') FROM (DESCRIBE i)");
    var p: Progress = .{};
    const csv_out = dbm.tmpPath(&b[1], &tmp, "i.csv");
    _ = try selection(&db, t.io, .csv, .{ .sql = "SELECT a, b FROM i ORDER BY id", .sheet = "i" }, csv_out, &p, 2);
    var cbuf: [128]u8 = undefined;
    try got.appendSlice(t.allocator, try Io.Dir.cwd().readFile(t.io, csv_out, &cbuf));
    // F para s' 10 e 922337203: c (1000000000) nao cabe
    try t.expectEqualStrings("integerintegerinteger; integerintegerinteger\nid BIGINT, a DECIMAL(38,10), b DECIMAL(18,0), c DOUBLE\n" ++
        "\xEF\xBB\xBFa,b\r\n200000.0000000000,1125899906842625\r\n7.0000000000,3\r\n", got.items);
}

test "1.5.1: DECIMAL(p) and NUMERIC(p) with one number read as DECIMAL(p,0)" {
    var tmp = t.tmpDir(.{});
    defer tmp.cleanup();
    var b: [2][256]u8 = undefined;
    const lite = dbm.tmpPath(&b[0], &tmp, "d1.sqlite");
    var db = dbm.testDb();
    defer db.close();
    try sqliteFile(&db, lite, &.{ "CREATE TABLE d1(id INTEGER, a DECIMAL(10), b NUMERIC(5))", "INSERT INTO d1 VALUES (1, 3, 7), (2, 12, NULL)" }, &.{});
    db.openReadOnly(lite) catch |e| {
        std.debug.print("{s}\n", .{db.lastError()});
        return e;
    };
    var got: std.ArrayList(u8) = .empty;
    defer got.deinit(t.allocator);
    try appendRows(&db, &got, "SELECT string_agg(column_name || ' ' || column_type, ', ') FROM (DESCRIBE d1)");
    var p: Progress = .{};
    const csv_out = dbm.tmpPath(&b[1], &tmp, "d1.csv");
    _ = try selection(&db, t.io, .csv, .{ .sql = "SELECT a, b FROM d1 ORDER BY id", .sheet = "d1" }, csv_out, &p, 2);
    var cbuf: [64]u8 = undefined;
    try got.appendSlice(t.allocator, try Io.Dir.cwd().readFile(t.io, csv_out, &cbuf));
    try t.expectEqualStrings("id BIGINT, a DECIMAL(10,0), b DECIMAL(5,0)\n\xEF\xBB\xBFa,b\r\n3,7\r\n12,\r\n", got.items);
}

test "1.5.1: DECIMAL(0,0) is not a candidate: the file opens and the column is not a DECIMAL" {
    var tmp = t.tmpDir(.{});
    defer tmp.cleanup();
    var b: [256]u8 = undefined;
    const lite = dbm.tmpPath(&b, &tmp, "z.sqlite");
    var db = dbm.testDb();
    defer db.close();
    try sqliteFile(&db, lite, &.{ "CREATE TABLE z(id INTEGER, d DECIMAL(0,0))", "INSERT INTO z VALUES (1, 0)" }, &.{});
    db.openReadOnly(lite) catch |e| {
        std.debug.print("{s}\n", .{db.lastError()});
        return e;
    };
    var g = try db.run("SELECT (SELECT count(*) FROM z), (SELECT column_type FROM (DESCRIBE z) WHERE column_name = 'd')", &.{});
    defer g.deinit();
    try t.expectEqualStrings("1", g.rows[0][0].?);
    try t.expect(!std.mem.startsWith(u8, g.rows[0][1].?, "DECIMAL"));
}

test "1.5.1: a SQLite file with a view (and no DECIMAL or BOOLEAN column) is read through the typed views too" {
    var tmp = t.tmpDir(.{});
    defer tmp.cleanup();
    var b: [256]u8 = undefined;
    const lite = dbm.tmpPath(&b, &tmp, "view.sqlite");
    var db = dbm.testDb();
    defer db.close();
    try sqliteFile(&db, lite, &.{ "CREATE TABLE p (x INTEGER)", "CREATE VIEW pv AS SELECT x FROM p" }, &.{});
    try db.openReadOnly(lite);
    var got: std.ArrayList(u8) = .empty;
    defer got.deinit(t.allocator);
    // as colunas da view do SQLite no catalogo (o DuckDB nao as lista), e a tabela com o rowid
    try appendRows(&db, &got, "SELECT current_database() || ':' || (SELECT count(*) FROM duckdb_columns() WHERE database_name = current_database() AND table_name = 'pv')");
    try t.expectEqualStrings("typed:1\n", got.items);
    try t.expectEqual(query.RowKey.rowid, try db.rowKey("p", &.{"x"}));
}

// Le as abas de volta: nomes no workbook.xml e numero de <row> em cada sheetN.xml
fn readBack(path: []const u8, sheet_names: *std.ArrayList(u8), rows_per_sheet: *std.ArrayList(usize)) !void {
    const file = try Io.Dir.cwd().openFile(t.io, path, .{});
    defer file.close(t.io);
    var rbuf: [4096]u8 = undefined;
    var reader = file.reader(t.io, &rbuf);
    var it = try std.zip.Iterator.init(&reader);
    var sheets: [16]usize = @splat(0);
    var n_sheets: usize = 0;
    while (try it.next()) |e| {
        var name_buf: [64]u8 = undefined;
        try reader.seekTo(e.header_zip_offset + @sizeOf(std.zip.CentralDirectoryFileHeader));
        const name = name_buf[0..e.filename_len];
        try reader.interface.readSliceAll(name);
        var data: Io.Writer.Allocating = .init(t.allocator);
        defer data.deinit();
        try e.extractTo(&reader, &data.writer);
        if (std.mem.startsWith(u8, name, "xl/worksheets/sheet")) {
            const idx = try std.fmt.parseInt(usize, name["xl/worksheets/sheet".len .. name.len - 4], 10);
            sheets[idx - 1] = std.mem.count(u8, data.written(), "<row ");
            n_sheets = @max(n_sheets, idx);
        } else if (std.mem.eql(u8, name, "xl/workbook.xml")) {
            var rest = data.written();
            while (std.mem.indexOf(u8, rest, "<sheet name=\"")) |i| {
                rest = rest[i + 13 ..];
                const end = std.mem.indexOfScalar(u8, rest, '"').?;
                try sheet_names.appendSlice(t.allocator, rest[0..end]);
                try sheet_names.append(t.allocator, '|');
            }
        }
    }
    try rows_per_sheet.appendSlice(t.allocator, sheets[0..n_sheets]);
}

test "xlsx: cells over 32,767 characters and columns past 16,384 are counted for the user (audit item 13)" {
    var tmp = t.tmpDir(.{});
    defer tmp.cleanup();
    var b0: [256]u8 = undefined;
    var db = try sampleDb(&tmp, &b0);
    defer db.close();
    var p: Progress = .{};
    // 3 linhas, 2 com texto de 40.000 "é" (alem de 32.767) e 1 com texto de 32.767 (cabe)
    var b1: [256]u8 = undefined;
    const out = dbm.tmpPath(&b1, &tmp, "wide.xlsx");
    const long = "SELECT repeat('é', CASE WHEN i = 1 THEN 32767 ELSE 40000 END) AS a FROM range(3) r(i)";
    try t.expectEqual(3, try selection(&db, t.io, .xlsx, .{ .sql = long, .sheet = "Query" }, out, &p, 3));
    try t.expectEqual(2, p.cut_cells);
    // colunas alem de 16.384 (consulta de 16.386 colunas: lenta demais para o teste) sao n_cols - max_cols
    // por tabela; aqui o contador fica no zero
    try t.expectEqual(0, p.cut_cols);
    p.cut_cols = 9; // e a exportacao seguinte zera os dois
    // a exportacao seguinte comeca do zero
    try t.expectEqual(1, try selection(&db, t.io, .xlsx, .{ .sql = "SELECT 'x' AS s", .sheet = "Query" }, out, &p, 1));
    try t.expectEqual(0, p.cut_cells);
    try t.expectEqual(0, p.cut_cols);
}

test "xlsx: one sheet per table, big table split, typed cells, result export" {
    var tmp = t.tmpDir(.{});
    defer tmp.cleanup();
    var b0: [256]u8 = undefined;
    var db = try sampleDb(&tmp, &b0);
    defer db.close();
    var p: Progress = .{};

    var b1: [256]u8 = undefined;
    const out = dbm.tmpPath(&b1, &tmp, "all.xlsx");
    try workbookAll(&db, t.io, out, &p, 100); // 100 linhas por aba: "big" (250) vira 3 abas
    try t.expectEqual(254, p.done.load(.monotonic));
    var names: std.ArrayList(u8) = .empty;
    defer names.deinit(t.allocator);
    var counts: std.ArrayList(usize) = .empty;
    defer counts.deinit(t.allocator);
    try readBack(out, &names, &counts);
    // ordem do SHOW TABLES: big, people, strict
    try t.expectEqualStrings("big|big (2)|big (3)|people|strict|", names.items);
    try t.expectEqualSlices(usize, &.{ 101, 101, 51, 5, 1 }, counts.items);

    // tabela atual com busca para .xlsx e .csv
    const cols = [_][]const u8{ "id", "name", "score" };
    const built = try query.buildSelect(t.allocator, .{ .table = "people", .tables = db.table_names, .columns = &cols, .search = "acao", .sort_column = "id", .limit = 0 });
    defer built.deinit(t.allocator);
    var b2: [256]u8 = undefined;
    const one = dbm.tmpPath(&b2, &tmp, "people.xlsx");
    try t.expectEqual(2, try selection(&db, t.io, .xlsx, .{ .sql = built.sql, .params = built.params, .sheet = "people" }, one, &p, 2));
    var b3: [256]u8 = undefined;
    const csv_path = dbm.tmpPath(&b3, &tmp, "people.csv");
    try t.expectEqual(2, try selection(&db, t.io, .csv, .{ .sql = built.sql, .params = built.params, .sheet = "people" }, csv_path, &p, 2));
    var cbuf: [256]u8 = undefined;
    const text = try Io.Dir.cwd().readFile(t.io, csv_path, &cbuf);
    try t.expectEqualStrings("\xEF\xBB\xBFid,name,score\r\n1,Ação,10.5\r\n3,acao,3.0\r\n", text);

    // resultado de SQL livre: numero vira <v>, texto vira inlineStr, booleano vira t="b"
    const r = "SELECT 7 AS n, 'x' AS s, true AS b, 1.25::DOUBLE AS d, NULL AS z";
    try t.expectEqual(1, try selection(&db, t.io, .xlsx, .{ .sql = r, .sheet = "Query" }, one, &p, 1));
    const file = try Io.Dir.cwd().openFile(t.io, one, .{});
    defer file.close(t.io);
    var rbuf: [4096]u8 = undefined;
    var reader = file.reader(t.io, &rbuf);
    var it = try std.zip.Iterator.init(&reader);
    while (try it.next()) |e| {
        var data: Io.Writer.Allocating = .init(t.allocator);
        defer data.deinit();
        try e.extractTo(&reader, &data.writer);
        if (std.mem.indexOf(u8, data.written(), "<row r=\"2\">")) |i| {
            try t.expectEqualStrings("<row r=\"2\"><c r=\"A2\"><v>7</v></c><c r=\"B2\" t=\"inlineStr\"><is><t xml:space=\"preserve\">x</t></is></c>" ++
                "<c r=\"C2\" t=\"b\"><v>1</v></c><c r=\"D2\"><v>1.25</v></c></row>", data.written()[i .. std.mem.indexOfPos(u8, data.written(), i, "</row>").? + 6]);
        }
    }
}
