// Leitura de .mdb/.accdb: converte o banco Access UMA vez para um arquivo SQLite temporario e le dali (como
// qualquer .sqlite). Ao fechar, a UI pergunta se salva esse SQLite ou se apaga (main.zig).
// !T: Access reader, in this order: (a) the 64-bit "Microsoft Access Driver (*.mdb, *.accdb)" ODBC driver
// (Windows only, optional, faster), (b) the embedded mdbtools (mdb-tables / mdb-schema / mdb-export), (c) a clear
// message. MDB2SQL_ACCESS_READER=odbc|mdbtools forces one of them. Either way the tables are written once into
// a SQLite file in the temporary folder (pickTempDir: the user's, else the system's, last the folder of the source
// file; always in a subfolder of the program), through DuckDB's sqlite extension, and the program reads that file.

const std = @import("std");
const builtin = @import("builtin");
const c = @import("duckdb_c");
const dbm = @import("db.zig");
const i18n = @import("i18n.zig");
const query = dbm.query;
const Progress = @import("exporter.zig").Progress;
const Io = std.Io;
const Allocator = std.mem.Allocator;
const Db = dbm.Db;
const path_max = @import("settings.zig").path_max;

const is_windows = builtin.os.tag == .windows;
const exe_ext = if (is_windows) ".exe" else "";

pub const driver_name = "Microsoft Access Driver (*.mdb, *.accdb)";
pub const mdbtools_tools = [_][]const u8{ "mdb-tables" ++ exe_ext, "mdb-schema" ++ exe_ext, "mdb-export" ++ exe_ext };

pub const Reader = enum { odbc, mdbtools };

// !T: Reader choice. forced = value of MDB2SQL_ACCESS_READER ("" = automatic: ODBC first, then mdbtools)
pub fn choose(forced: []const u8, odbc_ok: bool, mdbtools_ok: bool) error{ NoAccessReader, BadReaderName }!Reader {
    if (std.ascii.eqlIgnoreCase(forced, "odbc")) return if (odbc_ok) .odbc else error.NoAccessReader;
    if (std.ascii.eqlIgnoreCase(forced, "mdbtools")) return if (mdbtools_ok) .mdbtools else error.NoAccessReader;
    if (forced.len > 0 and !std.ascii.eqlIgnoreCase(forced, "auto")) return error.BadReaderName;
    if (odbc_ok) return .odbc;
    if (mdbtools_ok) return .mdbtools;
    return error.NoAccessReader;
}

pub const Options = struct {
    forced: []const u8 = "", // MDB2SQL_ACCESS_READER
    tools_dir: []const u8 = "", // pasta com os mdb-*; vazio = sem mdbtools
    // SQLite convertido e CSVs do mdbtools: as pastas temporarias em ordem (a do usuario, a do sistema), ja com a
    // subpasta do programa; a pasta do arquivo de origem e a ultima tentativa (pickTempDir)
    temp_dirs: []const []const u8 = &.{},
};

pub const temp_subdir = "mdb2sql-zig";

// A subpasta do programa numa pasta temporaria. No Linux uma por usuario: /tmp e de todos, e com um nome so o segundo usuario
// da maquina caia sempre na pasta do arquivo de origem
pub fn userSubdir(buf: *[temp_subdir.len + 11]u8) []const u8 {
    if (is_windows) return temp_subdir;
    return std.fmt.bufPrint(buf, temp_subdir ++ "-{d}", .{std.os.linux.getuid()}) catch unreachable;
}

// A ultima tentativa: a subpasta ao lado do arquivo de origem, tambem uma por usuario no Linux (numa pasta de todos a do
// primeiro, so dele, deixava o segundo sem nenhuma)
pub fn besideDir(buf: []u8, source_path: []const u8) error{NameTooLong}![]const u8 {
    var sub: [temp_subdir.len + 11]u8 = undefined;
    return std.fmt.bufPrint(buf, "{s}{s}{s}", .{ std.fs.path.dirname(source_path) orelse ".", std.fs.path.sep_str, userSubdir(&sub) }) catch error.NameTooLong;
}

// !T: Folder of the converted SQLite: the first of `dirs` where a file can be created (the user's temporary folder,
// then the system's), last the folder of the source file, in the program's own subfolder. Nothing is asked.
pub fn pickTempDir(io: Io, buf: []u8, dirs: []const []const u8, source_path: []const u8) ![]const u8 {
    for (dirs) |d| if (canCreateIn(io, d)) |_| return d else |_| {};
    const beside = try besideDir(buf, source_path);
    canCreateIn(io, beside) catch |e| {
        Io.Dir.cwd().deleteDir(io, beside) catch {}; // nada fica na pasta do original
        return e;
    };
    return beside;
}

// so o usuario le a pasta do convertido: em /tmp, com a permissao padrao, qualquer usuario da maquina lia o banco. No
// Windows a pasta temporaria ja e do usuario
const private_dir: Io.File.Permissions = if (is_windows) .default_dir else .fromMode(0o700);

fn canCreateIn(io: Io, dir: []const u8) !void {
    const status = try Io.Dir.cwd().createDirPathStatus(io, dir, private_dir);
    if (!is_windows and status == .existed) {
        // de uma versao anterior (0755); a de outro usuario, ou um link posto no lugar dela, da erro aqui, e vale a seguinte
        var d = try Io.Dir.cwd().openDir(io, dir, .{ .iterate = true, .follow_symlinks = false });
        defer d.close(io);
        try d.setPermissions(io, private_dir);
    }
    var nb: [4200]u8 = undefined;
    const probe = std.fmt.bufPrint(&nb, "{s}{s}{d}-probe.tmp", .{ dir, std.fs.path.sep_str, pid() }) catch return error.NameTooLong;
    const file = try Io.Dir.cwd().createFile(io, probe, .{});
    file.close(io);
    deleteQuiet(io, probe);
}

// Apaga o SQLite convertido; a subpasta do programa criada ao lado do arquivo de origem (ultima tentativa de
// pickTempDir) sai junto quando fica vazia
pub fn deleteTemp(io: Io, tmp_path: []const u8, source_path: []const u8) void {
    deleteQuiet(io, tmp_path);
    const dir = std.fs.path.dirname(tmp_path) orelse return;
    const beside = std.fs.path.dirname(source_path) orelse ".";
    if (std.mem.eql(u8, std.fs.path.dirname(dir) orelse ".", beside)) Io.Dir.cwd().deleteDir(io, dir) catch {};
}

// Caminho do SQLite convertido: temporario ate a UI salvar ou apagar
pub const TempPath = struct {
    buf: [path_max]u8 = undefined,
    len: usize = 0,

    pub fn slice(p: *const TempPath) []const u8 {
        return p.buf[0..p.len];
    }
};

fn isForced(forced: []const u8) bool {
    return forced.len > 0 and !std.ascii.eqlIgnoreCase(forced, "auto");
}

// Converte o arquivo Access para `tmp` (SQLite) e abre esse SQLite como "src". Devolve por onde o Access foi lido.
// Erro error.Failed: texto em db.lastError(). Em erro ou Cancelar o temporario e apagado e tmp.len fica 0.
pub fn open(db: *Db, io: Io, path: []const u8, opts: Options, progress: *Progress, tmp: *TempPath) !dbm.Source {
    tmp.len = 0;
    // o arquivo tem de existir (o driver ODBC daria uma mensagem confusa)
    Io.Dir.cwd().access(io, path, .{}) catch return error.FileNotFound;
    const tools_ok = opts.tools_dir.len > 0 and mdbtoolsPresent(io, opts.tools_dir);
    const odbc_ok = is_windows and odbcDriverInstalled();
    const reader = choose(opts.forced, odbc_ok, tools_ok) catch |e| return fail(db, switch (e) {
        error.BadReaderName => i18n.tr("err_reader_name"),
        error.NoAccessReader => if (isForced(opts.forced)) i18n.tr("err_reader_forced") else i18n.tr("err_no_reader"),
    });

    try db.start();
    // o arquivo anterior fica aberto durante a conversao: so sai quando o convertido abre (db.attachAs, dono 1.5.2)
    try db.loadSqlite();
    var dir_buf: [path_max]u8 = undefined;
    const temp_dir = pickTempDir(io, &dir_buf, opts.temp_dirs, path) catch |e| return failFmt(db, "err_temp_dir", .{ std.fs.path.dirname(path) orelse ".", i18n.errText(e) });
    const name = std.fmt.bufPrint(&tmp.buf, "{s}{s}{d}-{x}.sqlite", .{ temp_dir, std.fs.path.sep_str, pid(), randomU64(io) }) catch return error.NameTooLong;
    tmp.len = name.len;
    errdefer {
        db.exec("ROLLBACK") catch {};
        db.exec("DETACH DATABASE IF EXISTS conv") catch {};
        deleteQuiet(io, tmp.slice());
        tmp.len = 0;
    }
    try attachConv(db, tmp.slice());
    // a conversao inteira numa transacao so: o SQLite grava o arquivo uma vez no fim, e nao a cada tabela
    try db.exec("BEGIN TRANSACTION");

    var used = reader;
    switch (reader) {
        .odbc => if (is_windows) odbcImport(db, path, progress) catch |e| {
            // driver presente mas com falha (instalacao quebrada, arquivo que ele recusa): recomeca com o mdbtools,
            // a nao ser que o ODBC tenha sido forcado ou o usuario tenha cancelado
            if (e == error.Canceled or progress.cancel.load(.monotonic) or isForced(opts.forced) or !tools_ok) return e;
            db.exec("ROLLBACK") catch {};
            try db.exec("DETACH DATABASE conv");
            deleteQuiet(io, tmp.slice());
            try attachConv(db, tmp.slice());
            try db.exec("BEGIN TRANSACTION");
            used = .mdbtools;
            try mdbtoolsImport(db, io, path, opts, temp_dir, progress);
        } else unreachable,
        .mdbtools => try mdbtoolsImport(db, io, path, opts, temp_dir, progress),
    }
    try db.exec("COMMIT");
    try db.exec("DETACH DATABASE conv");
    try db.openReadOnly(tmp.slice());
    db.source = if (used == .odbc) .access_odbc else .access_mdbtools;
    return db.source.?;
}

// SQLite novo e gravavel com o nome "conv" (a conversao escreve nele)
fn attachConv(db: *Db, path: []const u8) !void {
    var sql: std.ArrayList(u8) = .empty;
    defer sql.deinit(db.gpa);
    try sql.appendSlice(db.gpa, "ATTACH ");
    try query.writeLiteral(&sql, db.gpa, path);
    try sql.appendSlice(db.gpa, " AS conv (TYPE sqlite)");
    try sql.append(db.gpa, 0);
    try db.exec(sql.items[0 .. sql.items.len - 1 :0]);
}

pub fn mdbtoolsPresent(io: Io, dir: []const u8) bool {
    for (mdbtools_tools) |exe| {
        var buf: [path_max]u8 = undefined;
        Io.Dir.cwd().access(io, toolPath(&buf, dir, exe), .{}) catch return false;
    }
    return true;
}

// ------------------------------------------------------------------ temporarios

// Id do processo: entra no nome dos temporarios para a limpeza saber se o dono ainda roda
pub fn pid() u32 {
    if (is_windows) return GetCurrentProcessId();
    return @intCast(std.os.linux.getpid());
}

extern "kernel32" fn GetCurrentProcessId() callconv(.winapi) u32;
extern "kernel32" fn OpenProcess(access: u32, inherit: c_int, id: u32) callconv(.winapi) ?*anyopaque;
extern "kernel32" fn GetExitCodeProcess(h: *anyopaque, code: *u32) callconv(.winapi) c_int;
extern "kernel32" fn CloseHandle(h: *anyopaque) callconv(.winapi) c_int;
extern "kernel32" fn GetLastError() callconv(.winapi) u32;

fn pidAlive(io: Io, id: u32) bool {
    if (is_windows) {
        const h = OpenProcess(0x1000, 0, id) orelse return GetLastError() == 5; // sem permissao = existe
        defer _ = CloseHandle(h);
        var code: u32 = 0;
        return GetExitCodeProcess(h, &code) == 0 or code == 259; // STILL_ACTIVE
    }
    var buf: [32]u8 = undefined;
    const p = std.fmt.bufPrint(&buf, "/proc/{d}", .{id}) catch return true;
    Io.Dir.cwd().access(io, p, .{}) catch return false;
    return true;
}

// O nome inteiro e o de um temporario do programa: <pid>-<hexadecimal de randomU64>.sqlite (ou o -journal dele), ou com
// -<n>.csv; devolve o pid. Um 2026-nota.csv do usuario numa pasta de mesmo nome nao e
fn tempOwner(n: []const u8) ?u32 {
    const dash = std.mem.indexOfScalar(u8, n, '-') orelse return null;
    const rest = n[dash + 1 ..];
    const hex = for (rest, 0..) |ch, i| {
        if (!std.ascii.isHex(ch)) break i;
    } else rest.len;
    if (hex < 8) return null; // 16 algarismos; menos de 8 uma vez em 4 bilhoes
    const end = rest[hex..];
    if (!std.mem.eql(u8, end, ".sqlite") and !std.mem.eql(u8, end, ".sqlite-journal")) {
        if (end.len < 6 or end[0] != '-' or !std.mem.endsWith(u8, end, ".csv")) return null;
        for (end[1 .. end.len - 4]) |ch| if (!std.ascii.isDigit(ch)) return null;
    }
    return std.fmt.parseInt(u32, n[0..dash], 10) catch null;
}

// !T: Crash cleanup: deletes the temporaries (<pid>-*.sqlite/.csv) left in `dir` by programs that no longer run.
// Returns how many were deleted. Files of running programs (this one included) stay. A link is not followed: it would
// delete files of the folder it points to.
pub fn cleanupStale(io: Io, dir_path: []const u8) usize {
    var dir = Io.Dir.cwd().openDir(io, dir_path, .{ .iterate = true, .follow_symlinks = false }) catch return 0;
    defer dir.close(io);
    var deleted: usize = 0;
    var it = dir.iterate();
    while (it.next(io) catch null) |entry| {
        if (entry.kind != .file) continue;
        const n = entry.name;
        const owner = tempOwner(n) orelse continue;
        if (owner == pid() or pidAlive(io, owner)) continue;
        dir.deleteFile(io, n) catch continue;
        deleted += 1;
    }
    return deleted;
}

pub fn deleteQuiet(io: Io, path: []const u8) void {
    Io.Dir.cwd().deleteFile(io, path) catch {};
}

// ------------------------------------------------------------------ tipos

// Tipo DuckDB de uma coluna do Access pelo nome que o mdb-schema (backend "access") imprime (item 20: o tipo e da
// coluna). Numeric(p,0) com p <= 18 e inteiro; Currency e DECIMAL(19,4) e Numeric(p,s) e DECIMAL(p,s); Single FLOAT;
// Double DOUBLE. No SQLite convertido cada tabela e criada pelo proprio SQLite (Db.createSqliteTable) com o tipo
// declarado de query.sqliteType: INTEGER, DECIMAL(p,s), REAL, DOUBLE, TIMESTAMP, BOOLEAN, TEXT, BLOB; os numeros
// ficam guardados como numero (afinidade numerica), nunca como texto.
pub fn duckTypeFromAccess(buf: []u8, access_type: []const u8) []const u8 {
    const ty = std.mem.trim(u8, access_type, " \t,");
    const paren = std.mem.indexOfScalar(u8, ty, '(');
    const name = std.mem.trim(u8, if (paren) |p| ty[0..p] else ty, " ");
    const simple = [_]struct { []const u8, []const u8 }{
        .{ "Boolean", "BOOLEAN" },      .{ "Byte", "UTINYINT" },          .{ "Integer", "SMALLINT" },
        .{ "Long Integer", "INTEGER" }, .{ "Currency", "DECIMAL(19,4)" }, .{ "Single", "FLOAT" },
        .{ "Double", "DOUBLE" },        .{ "DateTime", "TIMESTAMP" },     .{ "OLE", "BLOB" },
        .{ "Binary", "BLOB" },
    };
    for (simple) |s| if (std.mem.eql(u8, name, s[0])) return s[1];
    if (std.mem.eql(u8, name, "Numeric")) {
        const args = if (paren) |p| std.mem.trim(u8, ty[p + 1 ..], " )") else "";
        var it = std.mem.splitScalar(u8, args, ',');
        const prec = std.fmt.parseInt(u8, std.mem.trim(u8, it.next() orelse "", " "), 10) catch return "DOUBLE";
        const scale = std.fmt.parseInt(u8, std.mem.trim(u8, it.next() orelse "0", " "), 10) catch return "DOUBLE";
        return numericType(buf, prec, scale);
    }
    return "VARCHAR"; // Text, Memo/Hyperlink, Replication ID e o que vier de desconhecido
}

// Numeric/Decimal(p, s) do Access (mdbtools ou ODBC): inteiro ate 18 digitos sem casas; senao DECIMAL(p,s) (o
// DuckDB vai ate 38 digitos; alem disso DOUBLE)
fn numericType(buf: []u8, prec: usize, scale: usize) []const u8 {
    if (scale == 0 and prec > 0 and prec <= 18) return "BIGINT";
    if (prec == 0 or prec > 38 or scale > prec) return "DOUBLE";
    return std.fmt.bufPrint(buf, "DECIMAL({d},{d})", .{ prec, scale }) catch "DOUBLE";
}

pub const Column = struct { name: []const u8, ty: []const u8 };
pub const Table = struct { name: []const u8, columns: []Column };

// !T: Parse "mdb-schema <file> access" output: CREATE TABLE [name] ( [col] Type (args), ... );
pub fn parseSchema(a: Allocator, text: []const u8) Allocator.Error![]Table {
    var tables: std.ArrayList(Table) = .empty;
    var cols: std.ArrayList(Column) = .empty;
    var current: ?[]const u8 = null;
    var lines = std.mem.splitScalar(u8, text, '\n');
    while (lines.next()) |raw| {
        const line = std.mem.trimEnd(u8, raw, "\r");
        if (std.mem.startsWith(u8, line, "CREATE TABLE [")) {
            const end = std.mem.lastIndexOfScalar(u8, line, ']') orelse continue;
            current = line["CREATE TABLE [".len..end];
            cols.clearRetainingCapacity();
        } else if (current != null and std.mem.startsWith(u8, std.mem.trimStart(u8, line, " \t"), "[")) {
            const l = std.mem.trimStart(u8, line, " \t");
            const end = std.mem.indexOfScalar(u8, l, ']') orelse continue;
            var tbuf: [32]u8 = undefined;
            const ty = duckTypeFromAccess(&tbuf, l[end + 1 ..]);
            try cols.append(a, .{ .name = l[1..end], .ty = try a.dupe(u8, ty) });
        } else if (current != null and std.mem.startsWith(u8, std.mem.trim(u8, line, " \t"), ");")) {
            try tables.append(a, .{ .name = current.?, .columns = try cols.toOwnedSlice(a) });
            current = null;
        }
    }
    return tables.toOwnedSlice(a);
}

// ------------------------------------------------------------------ mdbtools

fn toolPath(buf: []u8, dir: []const u8, exe: []const u8) []const u8 {
    return std.fmt.bufPrint(buf, "{s}{s}{s}", .{ dir, std.fs.path.sep_str, exe }) catch "";
}

// Tempo de cada etapa da ultima conversao pelo mdbtools (o teste de desempenho imprime)
pub var stats: struct { schema_ms: i64 = 0, export_wait_ms: i64 = 0, load_ms: i64 = 0 } = .{};

fn msSince(io: Io, t0: Io.Timestamp) i64 {
    return t0.durationTo(Io.Timestamp.now(io, .awake)).toMilliseconds();
}

fn mdbtoolsImport(db: *Db, io: Io, path: []const u8, opts: Options, temp_dir: []const u8, progress: *Progress) !void {
    stats = .{};
    const t_schema = Io.Timestamp.now(io, .awake);
    const gpa = db.gpa;
    var arena_state: std.heap.ArenaAllocator = .init(gpa);
    defer arena_state.deinit();
    const arena = arena_state.allocator();

    var pb: [path_max]u8 = undefined;
    // um processo para o esquema de todas as tabelas (sem indices nem relacoes)
    const schema = std.process.run(arena, io, .{
        .argv = &.{ toolPath(&pb, opts.tools_dir, mdbtools_tools[1]), "--no-relations", "--no-indexes", "--no-not-null", "--no-default-values", path, "access" },
        .create_no_window = true,
    }) catch |e| return failFmt(db, "err_tool_run", .{ "mdb-schema", i18n.errText(e) });
    if (!schema.term.success()) return failFmt(db, "err_tool_failed", .{ "mdb-schema", std.mem.trim(u8, schema.stderr, " \r\n") });
    const tables = try parseSchema(arena, schema.stdout);
    progress.begin(tables.len);
    stats.schema_ms = msSince(io, t_schema);

    // Cada mdb-export le o catalogo do arquivo de novo (~0,5 s em bancos grandes): roda varios ao mesmo tempo (nucleos - 1, ate
    // 6), um CSV temporario por processo. Em fila: a tabela i e gravada no SQLite enquanto as seguintes ainda exportam,
    // e o processo que terminou ja recebe a proxima tabela (antes: lotes de 8 que esperavam o mais lento).
    const parallel = std.math.clamp((std.Thread.getCpuCount() catch 4) -| 1, 2, max_parallel);
    const tag = randomU64(io);
    var csv_bufs: [max_parallel][path_max]u8 = undefined;
    var csv_paths: [max_parallel][]const u8 = undefined;
    for (&csv_paths, &csv_bufs, 0..) |*p, *b, i|
        p.* = std.fmt.bufPrint(b, "{s}{s}{d}-{x}-{d}.csv", .{ temp_dir, std.fs.path.sep_str, pid(), tag, i }) catch return error.NameTooLong;
    defer for (csv_paths) |p| deleteQuiet(io, p);

    var children: [max_parallel]?std.process.Child = @splat(null);
    // nenhum processo fica para tras: em erro, os que ainda rodam sao encerrados
    defer for (&children, &tool_ids) |*ch, *id| {
        id.store(0, .release);
        if (ch.*) |*child| child.kill(io);
    };
    var started: usize = 0;
    while (started < @min(parallel, tables.len)) : (started += 1) {
        children[started % parallel] = try spawnExport(db, io, opts, path, tables[started].name, csv_paths[started % parallel]);
        noteTool(started % parallel, &children[started % parallel].?);
    }

    var sql: std.ArrayList(u8) = .empty;
    defer sql.deinit(gpa);
    for (tables, 0..) |table, i| {
        try progress.check();
        const slot = i % parallel;
        const t_wait = Io.Timestamp.now(io, .awake);
        const waited = children[slot].?.wait(io);
        tool_ids[slot].store(0, .release);
        children[slot] = null;
        try progress.check(); // o Cancelar encerrou o processo (stopTools)
        const term = waited catch |e| return failFmt(db, "err_tool_run", .{ "mdb-export", i18n.errText(e) });
        stats.export_wait_ms += msSince(io, t_wait);
        if (!term.success()) return failFmt(db, "err_export_table", .{table.name});
        const t_load = Io.Timestamp.now(io, .awake);
        try loadCsv(db, table, csv_paths[slot], &sql);
        stats.load_ms += msSince(io, t_load);
        progress.add(1);
        // o CSV desta vaga ja foi lido: a vaga recebe a proxima tabela da fila
        if (started < tables.len) {
            children[slot] = try spawnExport(db, io, opts, path, tables[started].name, csv_paths[slot]);
            noteTool(slot, &children[slot].?);
            started += 1;
        }
    }
}

const max_parallel = 6;

// Os mdb-export em andamento (handle no Windows, pid no Linux; 0 = vaga livre): o Cancelar os encerra pela thread da tela, sem
// esperar o fim da tabela, que pode levar minutos
var tool_ids: [max_parallel]std.atomic.Value(usize) = @splat(.init(0));

fn noteTool(slot: usize, child: *const std.process.Child) void {
    const id = child.id orelse return;
    tool_ids[slot].store(if (is_windows) @intFromPtr(id) else @intCast(id), .release);
}

extern "kernel32" fn TerminateProcess(h: *anyopaque, code: u32) callconv(.winapi) c_int;

pub fn stopTools() void {
    for (&tool_ids) |*slot| {
        const id = slot.load(.acquire);
        if (id == 0) continue;
        if (is_windows) _ = TerminateProcess(@ptrFromInt(id), 1) else std.posix.kill(@intCast(id), .KILL) catch {};
    }
}

// Um mdb-export da tabela para o CSV (o processo herda o arquivo; o pai fecha a sua copia)
fn spawnExport(db: *Db, io: Io, opts: Options, path: []const u8, table: []const u8, csv_path: []const u8) !std.process.Child {
    const out = try Io.Dir.cwd().createFile(io, csv_path, .{});
    defer out.close(io);
    var pb: [path_max]u8 = undefined;
    return std.process.spawn(io, .{
        .argv = &.{ toolPath(&pb, opts.tools_dir, mdbtools_tools[2]), "-D", "%Y-%m-%d %H:%M:%S", "-T", "%Y-%m-%d %H:%M:%S", "-b", "hex", path, table },
        .stdin = .ignore,
        .stdout = .{ .file = out },
        .stderr = .ignore,
        .create_no_window = true,
    }) catch |e| failFmt(db, "err_tool_run", .{ "mdb-export", i18n.errText(e) });
}

// CSV do mdb-export -> tabela do SQLite "conv" com os tipos do Access no schema (criada pelo SQLite, item 20) e os
// valores nativos; NULL = campo vazio sem aspas, "" = texto vazio
fn loadCsv(db: *Db, table: Table, csv_path: []const u8, sql: *std.ArrayList(u8)) !void {
    const gpa = db.gpa;
    try createConvTable(db, table.name, table.columns);
    if (table.columns.len > 0) {
        sql.clearRetainingCapacity();
        try sql.appendSlice(gpa, "INSERT INTO conv.main.");
        try query.writeIdent(sql, gpa, table.name);
        try sql.appendSlice(gpa, " SELECT * ");
        var any_blob = false;
        for (table.columns) |col| any_blob = any_blob or std.mem.eql(u8, col.ty, "BLOB");
        if (any_blob) {
            try sql.appendSlice(gpa, "REPLACE (");
            var first = true;
            for (table.columns) |col| if (std.mem.eql(u8, col.ty, "BLOB")) {
                if (!first) try sql.appendSlice(gpa, ", ");
                first = false;
                try sql.appendSlice(gpa, "from_hex(");
                try query.writeIdent(sql, gpa, col.name);
                try sql.appendSlice(gpa, ") AS ");
                try query.writeIdent(sql, gpa, col.name);
            };
            try sql.appendSlice(gpa, ") ");
        }
        try sql.appendSlice(gpa, "FROM read_csv(");
        try query.writeLiteral(sql, gpa, csv_path);
        // max_line_size: uma foto num campo OLE passa dos 2 MB por linha do padrao (em hexadecimal, o dobro do tamanho dela) e
        // derrubava a conversao inteira
        try sql.appendSlice(gpa, ", header = true, auto_detect = false, delim = ',', quote = '\"', escape = '\"', " ++
            "allow_quoted_nulls = false, strict_mode = false, max_line_size = 1073741824, columns = {");
        for (table.columns, 0..) |col, i| {
            if (i > 0) try sql.appendSlice(gpa, ", ");
            try query.writeLiteral(sql, gpa, col.name);
            try sql.appendSlice(gpa, ": ");
            // o hex do binario chega como texto e vira BLOB no REPLACE acima; o Single, como o texto do mdb-export (0.1)
            const blob = std.mem.eql(u8, col.ty, "BLOB");
            try query.writeLiteral(sql, gpa, if (blob) "VARCHAR" else if (std.mem.eql(u8, col.ty, "FLOAT")) "DOUBLE" else col.ty);
        }
        try sql.appendSlice(gpa, "})");
        try sql.append(gpa, 0);
        try db.exec(sql.items[0 .. sql.items.len - 1 :0]);
    }
}

// A tabela do convertido, criada pelo proprio SQLite com o tipo declarado de cada coluna (query.sqliteType do tipo
// DuckDB que veio do Access): DECIMAL(19,4) da Currency, INTEGER do Numeric(p,0), TIMESTAMP da data... (item 20)
fn createConvTable(db: *Db, name: []const u8, columns: []const Column) !void {
    const names = try db.gpa.alloc([]const u8, columns.len);
    defer db.gpa.free(names);
    const types = try db.gpa.alloc([]const u8, columns.len);
    defer db.gpa.free(types);
    for (columns, names, types) |col, *n, *ty| {
        n.* = col.name;
        ty.* = query.sqliteType(col.ty);
    }
    try db.createSqliteTable("conv", name, names, types);
}

pub fn randomU64(io: Io) u64 {
    var b: [8]u8 = undefined;
    io.random(&b);
    return std.mem.readInt(u64, &b, .little);
}

fn fail(db: *Db, text: []const u8) error{Failed} {
    db.setErrorText(text);
    return error.Failed;
}

fn failFmt(db: *Db, comptime key: []const u8, args: anytype) error{Failed} {
    var buf: [1024]u8 = undefined;
    db.setErrorText(i18n.fmt(&buf, key, args));
    return error.Failed;
}

// ------------------------------------------------------------------ ODBC (odbc32.dll)

const SQLHANDLE = ?*anyopaque;
const SQLRETURN = i16;
const SQL_SUCCESS = 0;
const SQL_SUCCESS_WITH_INFO = 1;
const SQL_NO_DATA = 100;
const SQL_NTS = -3;
const SQL_NULL_DATA = -1;
const SQL_NO_TOTAL = -4;
const H_ENV = 1;
const H_DBC = 2;
const H_STMT = 3;
const SQL_C_WCHAR = -8;
const SQL_C_SBIGINT = -25;
const SQL_C_DOUBLE = 8;
const SQL_C_BIT = -7;
const SQL_C_BINARY = -2;

extern "odbc32" fn SQLAllocHandle(kind: i16, input: SQLHANDLE, out: *SQLHANDLE) callconv(.winapi) SQLRETURN;
extern "odbc32" fn SQLFreeHandle(kind: i16, h: SQLHANDLE) callconv(.winapi) SQLRETURN;
extern "odbc32" fn SQLSetEnvAttr(env: SQLHANDLE, attr: i32, value: ?*anyopaque, len: i32) callconv(.winapi) SQLRETURN;
extern "odbc32" fn SQLDriversW(env: SQLHANDLE, dir: u16, desc: [*]u16, desc_max: i16, desc_len: *i16, attrs: [*]u16, attrs_max: i16, attrs_len: *i16) callconv(.winapi) SQLRETURN;
extern "odbc32" fn SQLDriverConnectW(dbc: SQLHANDLE, hwnd: ?*anyopaque, in: [*]const u16, in_len: i16, out: ?[*]u16, out_max: i16, out_len: ?*i16, completion: u16) callconv(.winapi) SQLRETURN;
extern "odbc32" fn SQLDisconnect(dbc: SQLHANDLE) callconv(.winapi) SQLRETURN;
extern "odbc32" fn SQLTablesW(stmt: SQLHANDLE, cat: ?[*]const u16, cat_len: i16, sch: ?[*]const u16, sch_len: i16, name: ?[*]const u16, name_len: i16, kind: ?[*]const u16, kind_len: i16) callconv(.winapi) SQLRETURN;
extern "odbc32" fn SQLExecDirectW(stmt: SQLHANDLE, sql: [*]const u16, len: i32) callconv(.winapi) SQLRETURN;
extern "odbc32" fn SQLNumResultCols(stmt: SQLHANDLE, n: *i16) callconv(.winapi) SQLRETURN;
extern "odbc32" fn SQLDescribeColW(stmt: SQLHANDLE, col: u16, name: [*]u16, name_max: i16, name_len: *i16, data_type: *i16, size: *usize, digits: *i16, nullable: *i16) callconv(.winapi) SQLRETURN;
extern "odbc32" fn SQLFetch(stmt: SQLHANDLE) callconv(.winapi) SQLRETURN;
extern "odbc32" fn SQLGetData(stmt: SQLHANDLE, col: u16, target: i16, value: ?*anyopaque, max: isize, ind: *isize) callconv(.winapi) SQLRETURN;
extern "odbc32" fn SQLFreeStmt(stmt: SQLHANDLE, option: u16) callconv(.winapi) SQLRETURN;
extern "odbc32" fn SQLGetDiagRecW(kind: i16, h: SQLHANDLE, rec: i16, state: *[6]u16, native: *i32, msg: [*]u16, msg_max: i16, msg_len: *i16) callconv(.winapi) SQLRETURN;

fn ok(r: SQLRETURN) bool {
    return r == SQL_SUCCESS or r == SQL_SUCCESS_WITH_INFO;
}

fn newEnv() ?SQLHANDLE {
    var env: SQLHANDLE = null;
    if (!ok(SQLAllocHandle(H_ENV, null, &env))) return null;
    if (!ok(SQLSetEnvAttr(env, 200, @ptrFromInt(3), 0))) { // SQL_ATTR_ODBC_VERSION = SQL_OV_ODBC3
        _ = SQLFreeHandle(H_ENV, env);
        return null;
    }
    return env;
}

// !T: The 64-bit Access ODBC driver is installed (SQLDrivers lists it)
pub fn odbcDriverInstalled() bool {
    const env = newEnv() orelse return false;
    defer _ = SQLFreeHandle(H_ENV, env);
    const want = std.unicode.utf8ToUtf16LeStringLiteral(driver_name);
    var desc: [256]u16 = undefined;
    var attrs: [1024]u16 = undefined;
    var dl: i16 = 0;
    var al: i16 = 0;
    var dir: u16 = 2; // SQL_FETCH_FIRST
    while (ok(SQLDriversW(env, dir, &desc, desc.len, &dl, &attrs, attrs.len, &al))) : (dir = 1) { // SQL_FETCH_NEXT
        const n: usize = @intCast(@min(@max(dl, 0), desc.len));
        if (std.mem.eql(u16, desc[0..n], want)) return true;
    }
    return false;
}

// Mensagem de diagnostico do ODBC em db.lastError()
fn odbcFail(db: *Db, kind: i16, h: SQLHANDLE, what: []const u8) error{Failed} {
    var state: [6]u16 = undefined;
    var native: i32 = 0;
    var msg: [512]u16 = undefined;
    var len: i16 = 0;
    var buf: [1024]u8 = undefined;
    var w: Io.Writer = .fixed(&buf);
    w.print("{s}: ", .{what}) catch {};
    if (ok(SQLGetDiagRecW(kind, h, 1, &state, &native, &msg, msg.len, &len))) {
        const n: usize = @intCast(@min(@max(len, 0), msg.len));
        w.print("{f}", .{std.unicode.fmtUtf16Le(msg[0..n])}) catch {};
    } else w.writeAll("ODBC error") catch {};
    db.setErrorText(w.buffered());
    return error.Failed;
}

// Como cada tipo SQL do driver chega e vira coluna DuckDB
const Fetch = enum { int, double, single, bit, text, binary };

// Single do Access (f32): o numero mais curto que da o mesmo f32 (0.1), nao ele alargado (0.10000000149011612)
fn shortSingle(v: f32) f64 {
    var buf: [32]u8 = undefined;
    return std.fmt.parseFloat(f64, std.fmt.bufPrint(&buf, "{e}", .{v}) catch return v) catch v;
}

test "Access Single keeps its shortest number" {
    try std.testing.expectEqual(@as(f64, 0.1), shortSingle(0.1));
    try std.testing.expectEqual(@as(f64, -3.14159), shortSingle(-3.14159));
}

fn mapOdbcType(buf: []u8, sql_type: i16, size: usize, digits: i16) struct { []const u8, Fetch } {
    return switch (sql_type) {
        4 => .{ "INTEGER", .int }, // SQL_INTEGER
        5 => .{ "SMALLINT", .int }, // SQL_SMALLINT
        -6 => .{ "UTINYINT", .int }, // SQL_TINYINT (Byte do Access, 0-255)
        -5 => .{ "BIGINT", .int }, // SQL_BIGINT
        -7 => .{ "BOOLEAN", .bit }, // SQL_BIT
        7 => .{ "FLOAT", .single }, // SQL_REAL
        6, 8 => .{ "DOUBLE", .double }, // SQL_FLOAT, SQL_DOUBLE
        2, 3 => blk: { // SQL_NUMERIC, SQL_DECIMAL (Currency e Numeric(19,4)): texto exato evita perda de double
            const ty = numericType(buf, size, @intCast(@max(digits, 0)));
            break :blk if (std.mem.eql(u8, ty, "BIGINT")) .{ ty, .int } else .{ ty, .text };
        },
        9, 10, 11, 91, 92, 93 => .{ "TIMESTAMP", .text }, // datas: "aaaa-mm-dd hh:mm:ss"
        -2, -3, -4 => .{ "BLOB", .binary },
        else => .{ "VARCHAR", .text }, // texto, memo, GUID e o resto
    };
}

fn utf16z(a: Allocator, s: []const u8) ![:0]u16 {
    return std.unicode.wtf8ToWtf16LeAllocZ(a, s) catch |e| switch (e) {
        error.OutOfMemory => error.OutOfMemory,
        error.InvalidWtf8 => error.Failed,
    };
}

fn escapeOdbcAttr(a: Allocator, s: []const u8) ![]u8 {
    if (std.mem.indexOfAny(u8, s, ";{}") == null) return a.dupe(u8, s);
    var out: std.ArrayList(u8) = .empty;
    errdefer out.deinit(a);
    try out.append(a, '{');
    for (s) |ch| {
        if (ch == '}') try out.append(a, '}');
        try out.append(a, ch);
    }
    try out.append(a, '}');
    return out.toOwnedSlice(a);
}

fn escapeBracketIdent(a: Allocator, s: []const u8) ![]u8 {
    var out: std.ArrayList(u8) = .empty;
    errdefer out.deinit(a);
    for (s) |ch| {
        if (ch == ']') try out.append(a, ']');
        try out.append(a, ch);
    }
    return out.toOwnedSlice(a);
}

fn odbcImport(db: *Db, path: []const u8, progress: *Progress) !void {
    const gpa = db.gpa;
    const env = newEnv() orelse return fail(db, "ODBC");
    defer _ = SQLFreeHandle(H_ENV, env);
    var dbc: SQLHANDLE = null;
    if (!ok(SQLAllocHandle(H_DBC, env, &dbc))) return odbcFail(db, H_ENV, env, "ODBC");
    defer _ = SQLFreeHandle(H_DBC, dbc);

    const dbq = try escapeOdbcAttr(gpa, path);
    defer gpa.free(dbq);
    const conn_str = try std.fmt.allocPrint(gpa, "Driver={{" ++ driver_name ++ "}};DBQ={s};ReadOnly=1;", .{dbq});
    defer gpa.free(conn_str);
    const conn_w = try utf16z(gpa, conn_str);
    defer gpa.free(conn_w);
    if (!ok(SQLDriverConnectW(dbc, null, conn_w.ptr, SQL_NTS, null, 0, null, 0))) return odbcFail(db, H_DBC, dbc, "Access ODBC");
    defer _ = SQLDisconnect(dbc);

    var stmt: SQLHANDLE = null;
    if (!ok(SQLAllocHandle(H_STMT, dbc, &stmt))) return odbcFail(db, H_DBC, dbc, "Access ODBC");
    defer _ = SQLFreeHandle(H_STMT, stmt);

    // nomes das tabelas de usuario (TABLE_NAME e a 3a coluna de SQLTables)
    var arena_state: std.heap.ArenaAllocator = .init(gpa);
    defer arena_state.deinit();
    const arena = arena_state.allocator();
    var names: std.ArrayList([]const u8) = .empty;
    if (!ok(SQLTablesW(stmt, null, 0, null, 0, null, 0, std.unicode.utf8ToUtf16LeStringLiteral("TABLE"), SQL_NTS))) return odbcFail(db, H_STMT, stmt, "Access ODBC tables");
    var text: std.ArrayList(u8) = .empty;
    defer text.deinit(gpa);
    var wide: std.ArrayList(u16) = .empty;
    defer wide.deinit(gpa);
    while (true) {
        const r = SQLFetch(stmt);
        if (r == SQL_NO_DATA) break;
        if (!ok(r)) return odbcFail(db, H_STMT, stmt, "Access ODBC tables");
        if (try getText(db, stmt, 3, &wide, &text)) try names.append(arena, try arena.dupe(u8, text.items));
    }
    _ = SQLFreeStmt(stmt, 0); // SQL_CLOSE
    progress.begin(names.items.len);

    for (names.items) |name| {
        try progress.check();
        try copyTable(db, stmt, name, &wide, &text, progress);
        progress.add(1);
    }
}

// Le uma coluna texto (em partes, memo longo incluso) para `text` em UTF-8; false = NULL
fn getText(db: *Db, stmt: SQLHANDLE, col: u16, wide: *std.ArrayList(u16), text: *std.ArrayList(u8)) !bool {
    const gpa = db.gpa;
    wide.clearRetainingCapacity();
    var piece: [2048]u16 = undefined;
    while (true) {
        var ind: isize = 0;
        const r = SQLGetData(stmt, col, SQL_C_WCHAR, &piece, @sizeOf(@TypeOf(piece)), &ind);
        if (r == SQL_NO_DATA) break;
        if (!ok(r)) return odbcFail(db, H_STMT, stmt, "Access ODBC read");
        if (ind == SQL_NULL_DATA) return false;
        // cada parte vem terminada em 0; com SQL_NO_TOTAL ou dado maior que o buffer ela esta cheia
        const full = piece.len - 1;
        const n: usize = if (ind == SQL_NO_TOTAL or @as(usize, @intCast(ind)) / 2 > full) full else @as(usize, @intCast(ind)) / 2;
        try wide.appendSlice(gpa, piece[0..n]);
        if (r == SQL_SUCCESS) break;
    }
    text.clearRetainingCapacity();
    try text.resize(gpa, std.unicode.calcWtf8Len(wide.items));
    _ = std.unicode.wtf16LeToWtf8(text.items, wide.items);
    std.unicode.wtf8ToUtf8Lossy(text.items, text.items) catch {}; // surrogate solto vira U+FFFD (DuckDB quer UTF-8 valido)
    return true;
}

fn getBinary(db: *Db, stmt: SQLHANDLE, col: u16, out: *std.ArrayList(u8)) !bool {
    out.clearRetainingCapacity();
    var piece: [8192]u8 = undefined;
    while (true) {
        var ind: isize = 0;
        const r = SQLGetData(stmt, col, SQL_C_BINARY, &piece, piece.len, &ind);
        if (r == SQL_NO_DATA) break;
        if (!ok(r)) return odbcFail(db, H_STMT, stmt, "Access ODBC read");
        if (ind == SQL_NULL_DATA) return false;
        const n: usize = if (ind == SQL_NO_TOTAL or @as(usize, @intCast(ind)) > piece.len) piece.len else @intCast(ind);
        try out.appendSlice(db.gpa, piece[0..n]);
        if (r == SQL_SUCCESS) break;
    }
    return true;
}

fn appenderFail(db: *Db, app: c.duckdb_appender) error{Failed} {
    var err = c.duckdb_appender_error_data(app);
    defer c.duckdb_destroy_error_data(&err);
    db.setError(c.duckdb_error_data_message(err));
    return error.Failed;
}

fn copyTable(db: *Db, stmt: SQLHANDLE, name: []const u8, wide: *std.ArrayList(u16), text: *std.ArrayList(u8), progress: *Progress) !void {
    const gpa = db.gpa;
    const esc_name = try escapeBracketIdent(gpa, name);
    defer gpa.free(esc_name);
    const select = try std.fmt.allocPrint(gpa, "SELECT * FROM [{s}]", .{esc_name});
    defer gpa.free(select);
    const select_w = try utf16z(gpa, select);
    defer gpa.free(select_w);
    if (!ok(SQLExecDirectW(stmt, select_w.ptr, SQL_NTS))) return odbcFail(db, H_STMT, stmt, name);
    defer _ = SQLFreeStmt(stmt, 0);

    var n_cols: i16 = 0;
    _ = SQLNumResultCols(stmt, &n_cols);
    const fetch = try gpa.alloc(Fetch, @intCast(@max(n_cols, 0)));
    defer gpa.free(fetch);

    // a tabela com os tipos que o driver informa, criada pelo SQLite com o tipo declarado de cada coluna (item 20)
    var arena_state: std.heap.ArenaAllocator = .init(gpa);
    defer arena_state.deinit();
    const arena = arena_state.allocator();
    const columns = try arena.alloc(Column, fetch.len);
    for (fetch, columns, 1..) |*f, *column, col| {
        var col_name: [256]u16 = undefined;
        var name_len: i16 = 0;
        var data_type: i16 = 0;
        var size: usize = 0;
        var digits: i16 = 0;
        var nullable: i16 = 0;
        if (!ok(SQLDescribeColW(stmt, @intCast(col), &col_name, col_name.len, &name_len, &data_type, &size, &digits, &nullable)))
            return odbcFail(db, H_STMT, stmt, name);
        var tbuf: [32]u8 = undefined;
        const duck, f.* = mapOdbcType(&tbuf, data_type, size, digits);
        const nl: usize = @intCast(@min(@max(name_len, 0), col_name.len));
        var name_buf: [768]u8 = undefined;
        column.* = .{
            .name = try arena.dupe(u8, name_buf[0..std.unicode.wtf16LeToWtf8(&name_buf, col_name[0..nl])]),
            .ty = try arena.dupe(u8, duck),
        };
    }
    try createConvTable(db, name, columns);
    if (n_cols == 0) return;

    const name_z = try gpa.dupeSentinel(u8, name, 0);
    defer gpa.free(name_z);
    var app: c.duckdb_appender = null;
    if (c.duckdb_appender_create_ext(db.conn, "conv", "main", name_z, &app) != c.DuckDBSuccess) return appenderFail(db, app);
    defer _ = c.duckdb_appender_destroy(&app);

    var rows: usize = 0;
    while (true) {
        const r = SQLFetch(stmt);
        if (r == SQL_NO_DATA) break;
        if (!ok(r)) return odbcFail(db, H_STMT, stmt, name);
        for (fetch, 1..) |f, col_i| {
            const col: u16 = @intCast(col_i);
            var ind: isize = 0;
            const state = switch (f) {
                .int => blk: {
                    var v: i64 = 0;
                    if (!ok(SQLGetData(stmt, col, SQL_C_SBIGINT, &v, 8, &ind))) return odbcFail(db, H_STMT, stmt, name);
                    break :blk if (ind == SQL_NULL_DATA) c.duckdb_append_null(app) else c.duckdb_append_int64(app, v);
                },
                .double, .single => blk: {
                    var v: f64 = 0;
                    if (!ok(SQLGetData(stmt, col, SQL_C_DOUBLE, &v, 8, &ind))) return odbcFail(db, H_STMT, stmt, name);
                    break :blk if (ind == SQL_NULL_DATA) c.duckdb_append_null(app) else c.duckdb_append_double(app, if (f == .single) shortSingle(@floatCast(v)) else v);
                },
                .bit => blk: {
                    var v: u8 = 0;
                    if (!ok(SQLGetData(stmt, col, SQL_C_BIT, &v, 1, &ind))) return odbcFail(db, H_STMT, stmt, name);
                    break :blk if (ind == SQL_NULL_DATA) c.duckdb_append_null(app) else c.duckdb_append_bool(app, v != 0);
                },
                .text => if (try getText(db, stmt, col, wide, text))
                    c.duckdb_append_varchar_length(app, text.items.ptr, text.items.len)
                else
                    c.duckdb_append_null(app),
                .binary => if (try getBinary(db, stmt, col, text))
                    c.duckdb_append_blob(app, text.items.ptr, text.items.len)
                else
                    c.duckdb_append_null(app),
            };
            if (state != c.DuckDBSuccess) return appenderFail(db, app);
        }
        if (c.duckdb_appender_end_row(app) != c.DuckDBSuccess) return appenderFail(db, app);
        rows += 1;
        if (rows % 4096 == 0) try progress.check();
    }
    if (c.duckdb_appender_close(app) != c.DuckDBSuccess) return appenderFail(db, app);
}
// -------------------------------------------------------------------- tests

const t = std.testing;

test "Access reader choice: ODBC first, mdbtools as fallback, forced by the variable" {
    try t.expectEqual(.odbc, try choose("", true, true));
    try t.expectEqual(.mdbtools, try choose("", false, true));
    try t.expectEqual(.odbc, try choose("auto", true, false));
    try t.expectError(error.NoAccessReader, choose("", false, false));
    try t.expectEqual(.mdbtools, try choose("mdbtools", true, true));
    try t.expectEqual(.mdbtools, try choose("MDBTOOLS", false, true));
    try t.expectError(error.NoAccessReader, choose("mdbtools", true, false));
    try t.expectEqual(.odbc, try choose("odbc", true, true));
    try t.expectError(error.NoAccessReader, choose("odbc", false, true));
    try t.expectError(error.BadReaderName, choose("jet", true, true));
    if (is_windows) _ = odbcDriverInstalled(); // a deteccao real roda sem quebrar, com ou sem o driver
}

// Variavel do teste ou o padrao (o build.zig poe o .mdb versionado e o mdbtools na pasta do teste)
fn envOr(name: []const u8, default: []const u8) ![]u8 {
    return t.environ.getAlloc(t.allocator, name) catch t.allocator.dupe(u8, default);
}

fn envOrEmpty(name: []const u8) ![]u8 {
    return envOr(name, "");
}

test "a file that is not Access fails with a message, through every reader available, and leaves no temporary" {
    var tmp = t.tmpDir(.{});
    defer tmp.cleanup();
    var b: [256]u8 = undefined;
    const path = dbm.tmpPath(&b, &tmp, "fake.accdb");
    try Io.Dir.cwd().writeFile(t.io, .{ .sub_path = path, .data = "not an access file" });
    var db = dbm.testDb();
    defer db.close();
    var p: Progress = .{};
    const tools = try envOr("MDB2SQL_TEST_MDBTOOLS", "mdbtools");
    defer t.allocator.free(tools);
    var tb: [256]u8 = undefined;
    const temp_dir = try std.fmt.bufPrint(&tb, ".zig-cache/tmp/{s}/conv", .{tmp.sub_path});
    var out: TempPath = .{};
    try t.expectError(error.Failed, open(&db, t.io, path, .{ .tools_dir = tools, .temp_dirs = &.{temp_dir} }, &p, &out));
    try t.expect(db.lastError().len > 0 and !db.isOpen() and out.len == 0);
    // nenhum .sqlite nem .csv ficou para tras
    if (Io.Dir.cwd().openDir(t.io, temp_dir, .{ .iterate = true })) |d| {
        var dir = d;
        defer dir.close(t.io);
        var it = dir.iterate();
        try t.expect(try it.next(t.io) == null);
    } else |_| {}
    try t.expectError(error.FileNotFound, open(&db, t.io, "nao/existe.accdb", .{ .tools_dir = tools }, &p, &out));
}

test "Access types from mdb-schema" {
    var b: [32]u8 = undefined;
    // item 20: o tipo e da coluna: Numeric(p,0) inteiro, Numeric(p,s) e Currency DECIMAL, Single FLOAT, Double DOUBLE
    try t.expectEqualStrings("BIGINT", duckTypeFromAccess(&b, "Numeric (10, 0), "));
    try t.expectEqualStrings("DECIMAL(10,2)", duckTypeFromAccess(&b, "Numeric (10, 2), "));
    try t.expectEqualStrings("DECIMAL(18,4)", duckTypeFromAccess(&b, "Numeric (18, 4)"));
    try t.expectEqualStrings("DECIMAL(28,0)", duckTypeFromAccess(&b, "Numeric (28, 0)"));
    try t.expectEqualStrings("DOUBLE", duckTypeFromAccess(&b, "Numeric (60, 2)"));
    try t.expectEqualStrings("FLOAT", duckTypeFromAccess(&b, "Single"));
    try t.expectEqualStrings("DOUBLE", duckTypeFromAccess(&b, "Double"));
    try t.expectEqualStrings("VARCHAR", duckTypeFromAccess(&b, "Text (48), "));
    try t.expectEqualStrings("VARCHAR", duckTypeFromAccess(&b, "Memo/Hyperlink (255)"));
    try t.expectEqualStrings("INTEGER", duckTypeFromAccess(&b, "Long Integer, "));
    try t.expectEqualStrings("SMALLINT", duckTypeFromAccess(&b, "Integer"));
    try t.expectEqualStrings("TIMESTAMP", duckTypeFromAccess(&b, "DateTime, "));
    try t.expectEqualStrings("DECIMAL(19,4)", duckTypeFromAccess(&b, "Currency"));
    try t.expectEqualStrings("BLOB", duckTypeFromAccess(&b, "OLE"));
    try t.expectEqualStrings("VARCHAR", duckTypeFromAccess(&b, "Replication ID"));
    if (is_windows) {
        var o: [32]u8 = undefined;
        try t.expectEqualStrings("DECIMAL(19,4)", mapOdbcType(&o, 2, 19, 4)[0]); // Currency
        try t.expectEqual(.text, mapOdbcType(&o, 2, 19, 4)[1]);
        try t.expectEqualStrings("BIGINT", mapOdbcType(&o, 2, 10, 0)[0]);
        try t.expectEqual(.int, mapOdbcType(&o, 2, 10, 0)[1]);
        try t.expectEqual(.text, mapOdbcType(&o, 3, 10, 2)[1]);
        try t.expectEqual(.int, mapOdbcType(&o, 4, 10, 0)[1]);
        try t.expectEqualStrings("TIMESTAMP", mapOdbcType(&o, 93, 19, 0)[0]);
        const esc_attr = try escapeOdbcAttr(t.allocator, "C:/a;b}c.accdb");
        defer t.allocator.free(esc_attr);
        try t.expectEqualStrings("{C:/a;b}}c.accdb}", esc_attr);
        const esc_ident = try escapeBracketIdent(t.allocator, "tab]1");
        defer t.allocator.free(esc_ident);
        try t.expectEqualStrings("tab]]1", esc_ident);
    }
}

test "mdb-schema output parser" {
    var arena: std.heap.ArenaAllocator = .init(t.allocator);
    defer arena.deinit();
    const text =
        "-- That file uses encoding ISO-8859-1\n\nCREATE TABLE [ORDERS_SUMMARY]\n (\n" ++
        "\t[DEPT_ID]\t\t\tNumeric (10, 0), \n\t[ITEM_NAME]\t\t\tText (48), \n\t[Data de criação]\t\t\tDateTime\n);\n\n" ++
        "CREATE TABLE [Outra tabela]\n (\n\t[ID]\t\t\tLong Integer\n);\n";
    const tables = try parseSchema(arena.allocator(), text);
    try t.expectEqual(2, tables.len);
    try t.expectEqualStrings("ORDERS_SUMMARY", tables[0].name);
    try t.expectEqual(3, tables[0].columns.len);
    try t.expectEqualStrings("BIGINT", tables[0].columns[0].ty);
    try t.expectEqualStrings("Data de criação", tables[0].columns[2].name);
    try t.expectEqualStrings("TIMESTAMP", tables[0].columns[2].ty);
    try t.expectEqualStrings("Outra tabela", tables[1].name);
    try t.expectEqualStrings("INTEGER", tables[1].columns[0].ty);
}

test "crash cleanup deletes temporaries of programs that no longer run, keeps the others" {
    var tmp = t.tmpDir(.{});
    defer tmp.cleanup();
    var db: [256]u8 = undefined;
    const dir = try std.fmt.bufPrint(&db, ".zig-cache/tmp/{s}", .{tmp.sub_path});
    var nb: [64]u8 = undefined;
    const mine = try std.fmt.bufPrint(&nb, "{d}-abcdef0123.sqlite", .{pid()});
    // 4294967291: nenhum processo tem esse id
    for ([_][]const u8{ "4294967291-abcdef0123.sqlite", "4294967291-abcdef0123-0.csv", mine, "notes.txt", "x-1.sqlite", "2026-dados.csv", "2026-abcdef0123-dados.csv" }) |n|
        try tmp.dir.writeFile(t.io, .{ .sub_path = n, .data = "x" });
    try t.expectEqual(2, cleanupStale(t.io, dir));
    try tmp.dir.access(t.io, mine, .{});
    try tmp.dir.access(t.io, "notes.txt", .{});
    try tmp.dir.access(t.io, "x-1.sqlite", .{});
    try tmp.dir.access(t.io, "2026-dados.csv", .{}); // do usuario: so o nome inteiro de um temporario sai
    try tmp.dir.access(t.io, "2026-abcdef0123-dados.csv", .{});
    try t.expectError(error.FileNotFound, tmp.dir.access(t.io, "4294967291-abcdef0123.sqlite", .{}));
    try t.expectEqual(0, cleanupStale(t.io, "nao/existe"));
}

test "1.5.11: a picture of more than 2 MB in a field does not stop the conversion by mdbtools" {
    var tmp = t.tmpDir(.{});
    defer tmp.cleanup();
    var b: [2][256]u8 = undefined;
    const csv = dbm.tmpPath(&b[0], &tmp, "foto.csv");
    const hex = try t.allocator.alloc(u8, 3 * 1024 * 1024);
    defer t.allocator.free(hex);
    @memset(hex, 'A');
    const text = try std.fmt.allocPrint(t.allocator, "id,foto\n1,\"{s}\"\n2,\"FF\"\n", .{hex});
    defer t.allocator.free(text);
    try Io.Dir.cwd().writeFile(t.io, .{ .sub_path = csv, .data = text });
    var db = dbm.testDb();
    defer db.close();
    try db.start();
    try db.loadSqlite();
    try attachConv(&db, dbm.tmpPath(&b[1], &tmp, "conv.sqlite"));
    var columns = [_]Column{ .{ .name = "id", .ty = "INTEGER" }, .{ .name = "foto", .ty = "BLOB" } };
    var sql: std.ArrayList(u8) = .empty;
    defer sql.deinit(t.allocator);
    try loadCsv(&db, .{ .name = "fotos", .columns = &columns }, csv, &sql);
    var g = try db.run("SELECT octet_length(foto) FROM conv.main.fotos ORDER BY id", &.{});
    defer g.deinit();
    try t.expectEqualStrings("1572864", g.rows[0][0].?);
    try t.expectEqualStrings("1", g.rows[1][0].?);
}

test "temporary folder: the first where a file can be created, last the subfolder beside the source file" {
    var tmp = t.tmpDir(.{});
    defer tmp.cleanup();
    var b: [4][256]u8 = undefined;
    const root = try std.fmt.bufPrint(&b[0], ".zig-cache/tmp/{s}", .{tmp.sub_path});
    // um arquivo no lugar da pasta: nada pode ser criado dentro dele
    try tmp.dir.writeFile(t.io, .{ .sub_path = "blocked", .data = "x" });
    const bad = try std.fmt.bufPrint(&b[1], "{s}/blocked/" ++ temp_subdir, .{root});
    const user = try std.fmt.bufPrint(&b[2], "{s}/user/" ++ temp_subdir, .{root});
    const source = try std.fmt.bufPrint(&b[3], "{s}/data/DB.accdb", .{root});
    try tmp.dir.createDirPath(t.io, "data");
    var buf: [512]u8 = undefined;
    try t.expectEqualStrings(user, try pickTempDir(t.io, &buf, &.{ user, bad }, source)); // a do usuario serve
    try t.expectEqualStrings(user, try pickTempDir(t.io, &buf, &.{ bad, user }, source)); // senao a do sistema
    // nenhuma das duas: a subpasta ao lado do original
    const beside = try pickTempDir(t.io, &buf, &.{ bad, bad }, source);
    var sub: [temp_subdir.len + 11]u8 = undefined;
    var ob: [64]u8 = undefined;
    const own = try std.fmt.bufPrint(&ob, "data{s}{s}", .{ std.fs.path.sep_str, userSubdir(&sub) }); // no Linux, com o usuario
    try t.expect(std.mem.endsWith(u8, beside, own));
    try tmp.dir.access(t.io, own, .{});
    // nada sobra da tentativa (o arquivo de prova some) e, apagado o convertido, a subpasta ao lado do original sai
    var it_dir = try tmp.dir.openDir(t.io, own, .{ .iterate = true });
    var it = it_dir.iterate();
    try t.expect(try it.next(t.io) == null);
    it_dir.close(t.io);
    var fb: [600]u8 = undefined;
    const conv = try std.fmt.bufPrint(&fb, "{s}{s}1-ab.sqlite", .{ beside, std.fs.path.sep_str });
    try Io.Dir.cwd().writeFile(t.io, .{ .sub_path = conv, .data = "x" });
    deleteTemp(t.io, conv, source);
    try t.expectError(error.FileNotFound, tmp.dir.access(t.io, own, .{}));
    // a pasta temporaria normal fica (outros programas a usam)
    const conv2 = try std.fmt.bufPrint(&fb, "{s}/1-ab.sqlite", .{user});
    try Io.Dir.cwd().writeFile(t.io, .{ .sub_path = conv2, .data = "x" });
    deleteTemp(t.io, conv2, source);
    try tmp.dir.access(t.io, "user/" ++ temp_subdir, .{});
    try t.expectError(error.FileNotFound, Io.Dir.cwd().access(t.io, conv2, .{}));
    // original numa pasta em que nada pode ser criado: erro, sem pasta nova
    const nowhere = try std.fmt.bufPrint(&fb, "{s}/blocked/DB.accdb", .{root});
    try t.expect(std.meta.isError(pickTempDir(t.io, &buf, &.{bad}, nowhere)));
}

test "temporary folder of the converted file: only its user reads it on Linux, also one an older version left open to all" {
    if (is_windows) return error.SkipZigTest;
    var tmp = t.tmpDir(.{});
    defer tmp.cleanup();
    var b: [256]u8 = undefined;
    const dir = try std.fmt.bufPrint(&b, ".zig-cache/tmp/{s}/" ++ temp_subdir, .{tmp.sub_path});
    var buf: [512]u8 = undefined;
    for ([_]bool{ false, true }) |old| {
        if (old) {
            var d = try tmp.dir.openDir(t.io, temp_subdir, .{ .iterate = true });
            defer d.close(t.io);
            try d.setPermissions(t.io, .fromMode(0o755));
        }
        try t.expectEqualStrings(dir, try pickTempDir(t.io, &buf, &.{dir}, "DB.accdb"));
        const st = try tmp.dir.statFile(t.io, temp_subdir, .{});
        try t.expectEqual(0o700, st.permissions.toMode() & 0o777);
    }
}

// /tmp e de todos: um link com o nome da pasta, posto por outro usuario, levava a permissao 0700 a pasta para onde ele aponta
test "temporary folder of the converted file: only its user reads it on Linux; a link in its place is passed over and its target stays as it was" {
    if (is_windows) return error.SkipZigTest;
    var tmp = t.tmpDir(.{});
    defer tmp.cleanup();
    try tmp.dir.createDirPath(t.io, "alvo");
    try tmp.dir.writeFile(t.io, .{ .sub_path = "alvo/2026-nota.csv", .data = "x" }); // parece a sobra do processo 2026
    try tmp.dir.symLink(t.io, "alvo", "link", .{ .is_directory = true });
    var target = try tmp.dir.openDir(t.io, "alvo", .{ .iterate = true });
    defer target.close(t.io);
    try target.setPermissions(t.io, .fromMode(0o755));
    var b: [2][256]u8 = undefined;
    const link = try std.fmt.bufPrint(&b[0], ".zig-cache/tmp/{s}/link", .{tmp.sub_path});
    const next = try std.fmt.bufPrint(&b[1], ".zig-cache/tmp/{s}/next", .{tmp.sub_path});
    var buf: [512]u8 = undefined;
    try t.expectEqualStrings(next, try pickTempDir(t.io, &buf, &.{ link, next }, "DB.accdb"));
    try t.expectEqual(0o755, (try tmp.dir.statFile(t.io, "alvo", .{})).permissions.toMode() & 0o777);
    try t.expectEqual(0, cleanupStale(t.io, link));
    try tmp.dir.access(t.io, "alvo/2026-nota.csv", .{});
    // uma pasta por usuario em /tmp
    var sub: [temp_subdir.len + 11]u8 = undefined;
    const uid = userSubdir(&sub)[temp_subdir.len + 1 ..];
    try t.expectEqual(std.os.linux.getuid(), try std.fmt.parseInt(u32, uid, 10));
}

fn cellOf(db: *Db, sql: [:0]const u8) ![]u8 {
    var g = try db.run(sql, &.{});
    defer g.deinit();
    return t.allocator.dupe(u8, g.rows[0][0] orelse "NULL");
}

fn expectCell(db: *Db, want: []const u8, sql: [:0]const u8) !void {
    const got = try cellOf(db, sql);
    defer t.allocator.free(got);
    try t.expectEqualStrings(want, got);
}

// O .mdb pequeno versionado (testdata/mdb2sql_test.mdb, gerado por scripts/make_test_mdb.ps1), lido pelo mdbtools
// embutido: vira um arquivo SQLite com os tipos, os NULL e os acentos do Access. build.zig passa os caminhos.
test "versioned .mdb through mdbtools becomes a SQLite file with types and NULLs" {
    const mdb = try envOr("MDB2SQL_TEST_MDB", "mdb2sql_test.mdb");
    defer t.allocator.free(mdb);
    const tools = try envOr("MDB2SQL_TEST_MDBTOOLS", "mdbtools");
    defer t.allocator.free(tools);
    try t.expect(mdbtoolsPresent(t.io, tools)); // o build.zig sempre poe o mdbtools: faltar e erro, nao pulo
    var tmp = t.tmpDir(.{});
    defer tmp.cleanup();
    var tb: [256]u8 = undefined;
    const temp_dir = try std.fmt.bufPrint(&tb, ".zig-cache/tmp/{s}", .{tmp.sub_path});

    var db = dbm.testDb();
    defer db.close();
    var p: Progress = .{};
    var out: TempPath = .{};
    const src = open(&db, t.io, mdb, .{ .forced = "mdbtools", .tools_dir = tools, .temp_dirs = &.{temp_dir} }, &p, &out) catch |e| {
        std.debug.print("{s}\n", .{db.lastError()});
        return e;
    };
    try t.expectEqual(dbm.Source.access_mdbtools, src);
    try t.expectEqual(3, p.done.load(.monotonic));
    // o temporario e um SQLite de verdade, na pasta dos temporarios, com o id do processo no nome
    try t.expect(std.mem.endsWith(u8, out.slice(), ".sqlite") and std.mem.startsWith(u8, out.slice(), temp_dir));
    var hb: [16]u8 = undefined;
    try t.expectEqualStrings("SQLite format 3\x00", try Io.Dir.cwd().readFile(t.io, out.slice(), &hb));

    try t.expectEqual(3, db.table_names.len);
    var counts: [3]u64 = undefined;
    try db.countMany(&.{ "Tipos", "Medições de campo", "Vazia" }, &counts);
    try t.expectEqualSlices(u64, &.{ 3, 2, 0 }, &counts);

    // tipos lidos de volta do SQLite
    var sch = try db.schema("Tipos");
    defer sch.deinit();
    const want_types = [_][]const u8{ "BIGINT", "VARCHAR", "DECIMAL(10,2)", "DECIMAL(19,4)", "DOUBLE", "TIMESTAMP", "BOOLEAN", "BIGINT", "BIGINT", "VARCHAR", "BLOB" };
    for (sch.rows, want_types) |row, ty| try t.expectEqualStrings(ty, row[1].?);
    // item 20: o schema do SQLite convertido tem o tipo do Access de cada coluna (Numeric(10,2) e Currency DECIMAL,
    // Double DOUBLE, DateTime TIMESTAMP, Boolean BOOLEAN, Long/Byte/Integer INTEGER, Text/Memo TEXT, OLE BLOB)
    try expectCell(&db, "INTEGER|TEXT|DECIMAL(10,2)|DECIMAL(19,4)|DOUBLE|TIMESTAMP|BOOLEAN|INTEGER|INTEGER|TEXT|BLOB", "SELECT string_agg(type, '|' ORDER BY cid::INTEGER) FROM sqlite_query('src', 'SELECT cid, type FROM pragma_table_info(''Tipos'')')");
    // no proprio SQLite todo numero tem afinidade numerica (filtro, ORDER BY e SUM comparam numeros)
    try expectCell(&db, "integer|real|real|real|text|integer|integer", "SELECT concat_ws('|', a, b, c, d, e, f, g) FROM sqlite_query('src', 'SELECT typeof(id) a, typeof(valor) b, typeof(preco) c, typeof(razao) d, typeof(quando) e, typeof(ativo) f, typeof(curto) g FROM Tipos WHERE id = 1')");
    try expectCell(&db, "2|19.99|1", "SELECT concat_ws('|', n, s, m) FROM sqlite_query('src', 'SELECT count(*) n, sum(preco) s, min(id) m FROM Tipos WHERE preco >= 0')");
    try expectCell(&db, "1|2|3", "SELECT g FROM sqlite_query('src', 'SELECT group_concat(id, ''|'') g FROM (SELECT id FROM Tipos ORDER BY preco DESC NULLS LAST, id)')");
    // valores: decimais com a escala declarada, data ISO, booleano true/false, binario, acentos e aspas
    try expectCell(&db, "Ação|1234.56|19.9900|0.5|2026-07-14 10:30:00|true|255|-7|linha 1|\\x00\\xFF\\x10", "SELECT concat_ws('|', nome, valor, preco, razao, quando, ativo, pequeno, curto, nota, dados) FROM Tipos WHERE id = 1");
    try expectCell(&db, "it's \"q\"|-0.01|0.0000|2316.0|1999-12-31 00:00:00|false|0|32000", "SELECT concat_ws('|', nome, valor, preco, razao, quando, ativo, pequeno, curto) FROM Tipos WHERE id = 2");
    // NULL continua NULL (a linha 3 so tem id e o booleano, que no Access nunca e nulo)
    try expectCell(&db, "9", "SELECT CAST(count(*) FILTER (WHERE nome IS NULL) + count(*) FILTER (WHERE valor IS NULL) + count(*) FILTER (WHERE preco IS NULL) + count(*) FILTER (WHERE razao IS NULL) + count(*) FILTER (WHERE quando IS NULL) + count(*) FILTER (WHERE pequeno IS NULL) + count(*) FILTER (WHERE curto IS NULL) + count(*) FILTER (WHERE nota IS NULL) + count(*) FILTER (WHERE dados IS NULL) AS VARCHAR) FROM Tipos WHERE id = 3");
    try expectCell(&db, "TENSÃO DE CAMPO", "SELECT \"Descrição\" FROM \"Medições de campo\" WHERE \"Ponto nº\" = 10");
    try expectCell(&db, "NULL", "SELECT \"Descrição\" FROM \"Medições de campo\" WHERE \"Ponto nº\" = 20");
    // a pesquisa da aba Dados roda no banco tambem pelo SQLite: sem acentos nem caixa, palavras em qualquer ordem
    const cols = [_][]const u8{ "Ponto nº", "Descrição" };
    var spec: query.Spec = .{ .table = "Medições de campo", .tables = db.table_names, .columns = &cols, .search = "campo TENSAO" };
    try t.expectEqual(1, try db.count(spec));
    spec.search = "tensao de campo 20";
    try t.expectEqual(0, try db.count(spec)); // palavras em celulas diferentes nao valem

    // a UI solta o arquivo e apaga (ou salva) o temporario
    db.closeSource();
    try Io.Dir.cwd().deleteFile(t.io, out.slice());
}

// Parte opcional da conferencia com um Access real: sem a variavel ela nao roda, e o teste diz isso
fn optionalEnv(name: []const u8) ?[]u8 {
    return std.testing.environ.getAlloc(std.testing.allocator, name) catch {
        std.debug.print("\nnao conferido: {s} nao definida\n", .{name});
        return null;
    };
}

// Com MDB2SQL_TEST_OUT (pasta): exporta o banco convertido para .duckdb, .sqlite e .xlsx e confere as
// contagens de todas as tabelas reabrindo o .duckdb e o .sqlite (o .xlsx e conferido fora, com openpyxl)
fn exportAndCompare(db: *Db, total: u64) !void {
    const exporter = @import("exporter.zig");
    const dir = optionalEnv("MDB2SQL_TEST_OUT") orelse return;
    defer t.allocator.free(dir);
    var p: Progress = .{};
    var b: [3][1024]u8 = undefined;
    const outs = [_][]const u8{
        try std.fmt.bufPrint(&b[0], "{s}/export.duckdb", .{dir}),
        try std.fmt.bufPrint(&b[1], "{s}/export.sqlite", .{dir}),
        try std.fmt.bufPrint(&b[2], "{s}/export.xlsx", .{dir}),
    };
    try exporter.database(db, t.io, .duckdb, outs[0], &p);
    try exporter.database(db, t.io, .sqlite, outs[1], &p);
    try exporter.workbookAll(db, t.io, outs[2], &p, @import("xlsx.zig").max_data_rows);
    try t.expectEqual(total, p.done.load(.monotonic));
    const want = try t.allocator.alloc(u64, db.table_names.len);
    defer t.allocator.free(want);
    try db.countMany(db.table_names, want);
    for (outs[0..2]) |out| {
        var check = dbm.testDb();
        defer check.close();
        try check.openReadOnly(out);
        try t.expectEqual(db.table_names.len, check.table_names.len);
        for (db.table_names, want) |name, n| {
            try t.expectEqual(n, try check.count(.{ .table = name, .tables = check.table_names, .columns = &.{} }));
        }
        std.debug.print("{s}: {d} tables, every count equal\n", .{ std.fs.path.basename(out), check.table_names.len });
    }
}

// Verifica que cada coluna convertida preserva o tipo do Access (ODBC e mdbtools): inteiros nao viram texto (VARCHAR).
fn checkTypes(db: *Db, reader: []const u8) !void {
    var g = try db.run("SELECT CASE WHEN data_type IN ('TINYINT', 'SMALLINT', 'INTEGER', 'BIGINT', 'UTINYINT', 'USMALLINT', 'UINTEGER') THEN 'int' " ++
        "WHEN data_type IN ('DOUBLE', 'FLOAT') THEN 'float' WHEN data_type = 'VARCHAR' THEN 'text' ELSE data_type END AS k, count(*) " ++
        "FROM duckdb_columns() WHERE database_name = 'src' GROUP BY k ORDER BY k", &.{});
    defer g.deinit();
    var line: std.ArrayList(u8) = .empty;
    defer line.deinit(t.allocator);
    for (g.rows) |r| try line.print(t.allocator, "{s} {s}; ", .{ r[0].?, r[1].? });
    std.debug.print("{s}: column types {s}\n", .{ reader, line.items });
    // o schema do SQLite convertido (o tipo declarado de cada coluna, PRAGMA table_info)
    var decl = try db.run("SELECT string_agg(t || ' ' || n, '; ' ORDER BY t) FROM sqlite_query('src', 'SELECT p.type t, count(*) n FROM sqlite_master m, " ++
        "pragma_table_info(m.name) p WHERE m.type = ''table'' GROUP BY p.type')", &.{});
    defer decl.deinit();
    std.debug.print("{s}: declared types {s}\n", .{ reader, decl.rows[0][0] orelse "" });
    const want_duck = optionalEnv("MDB2SQL_TEST_TYPES_DUCK") orelse return;
    defer t.allocator.free(want_duck);
    const want_sqlite = optionalEnv("MDB2SQL_TEST_TYPES_SQLITE") orelse return;
    defer t.allocator.free(want_sqlite);
    try t.expectEqualStrings(want_duck, line.items);
    try t.expectEqualStrings(want_sqlite, decl.rows[0][0].?);
    if (t.environ.getAlloc(t.allocator, "MDB2SQL_TEST_INT_CHECK") catch null) |spec| {
        defer t.allocator.free(spec);
        // formato opcional: table:col1:col2
        var parts = std.mem.splitScalar(u8, spec, ':');
        const tbl = parts.next() orelse "";
        const c1 = parts.next() orelse "";
        const c2 = parts.next() orelse "";
        if (tbl.len > 0 and c1.len > 0 and c2.len > 0) {
            var q: std.ArrayList(u8) = .empty;
            defer q.deinit(t.allocator);
            try q.appendSlice(t.allocator, "SELECT column_name || ' ' || data_type FROM duckdb_columns() WHERE database_name = 'src' AND table_name = ");
            try query.writeLiteral(&q, t.allocator, tbl);
            try q.appendSlice(t.allocator, " AND column_name IN (");
            try query.writeLiteral(&q, t.allocator, c1);
            try q.appendSlice(t.allocator, ", ");
            try query.writeLiteral(&q, t.allocator, c2);
            try q.appendSlice(t.allocator, ") ORDER BY column_name");
            try q.append(t.allocator, 0);
            var key = try db.run(q.items[0 .. q.items.len - 1 :0], &.{});
            defer key.deinit();
            try t.expectEqual(2, key.rows.len);
            for (key.rows) |r| try t.expect(std.mem.endsWith(u8, r[0].?, "INT") or std.mem.endsWith(u8, r[0].?, "INTEGER"));
        }
    }
    try reportOfTerms(db);
}

// Pesquisa Avancada de lista de termos (MDB2SQL_TEST_TERMS) no banco convertido, exportada para .xlsx e lida de volta:
// celulas numericas preservadas, titulos da tabela presentes, sem coluna Termo.
fn reportOfTerms(db: *Db) !void {
    const terms = @import("terms.zig");
    const exporter = @import("exporter.zig");
    const xlsx = @import("xlsx.zig");
    const list = optionalEnv("MDB2SQL_TEST_TERMS") orelse return;
    defer t.allocator.free(list);
    var buf: [64 * 1024]u8 = undefined;
    const text = try std.Io.Dir.cwd().readFile(t.io, list, &buf);
    const body = text[(std.mem.indexOfScalar(u8, text, '\n') orelse return) + 1 ..];
    var p: Progress = .{};
    var res = try terms.search(db, t.allocator, body, .whole, null, .{}, &p);
    defer res.deinit();
    try t.expectEqual(res.terms.len, res.found);
    var arena: std.heap.ArenaAllocator = .init(t.allocator);
    defer arena.deinit();
    const items = try terms.reportItems(arena.allocator(), db, &res, null);
    const out = ".zig-cache/tmp/sample - Pesquisa Avançada.xlsx";
    defer deleteQuiet(t.io, out);
    try t.expect(items.len > 0);
    var expected_rows: u64 = 0;
    for (res.tables) |hit| expected_rows += hit.rows;
    try t.expectEqual(expected_rows, try exporter.bundle(db, t.io, .xlsx, items, out, &p, 0));
    const needle = t.environ.getAlloc(t.allocator, "MDB2SQL_TEST_XLSX_NEEDLE") catch null;
    defer if (needle) |s| t.allocator.free(s);
    const num = t.environ.getAlloc(t.allocator, "MDB2SQL_TEST_XLSX_NUM") catch null;
    defer if (num) |s| t.allocator.free(s);
    var saw_needle = needle == null;
    var saw_num = num == null;
    for (0..items.len) |idx| {
        var part_buf: [64]u8 = undefined;
        const part = try std.fmt.bufPrint(&part_buf, "xl/worksheets/sheet{d}.xml", .{idx + 1});
        const sheet = try xlsx.readPart(t.allocator, t.io, out, part);
        defer t.allocator.free(sheet);
        try t.expect(std.mem.indexOf(u8, sheet, ">Termo<") == null and std.mem.indexOf(u8, sheet, ">Term<") == null);
        try t.expect(std.mem.indexOf(u8, sheet, "<cols>") != null);
        if (needle) |s| if (std.mem.indexOf(u8, sheet, s) != null) {
            saw_needle = true;
        };
        if (num) |s| if (std.mem.indexOf(u8, sheet, s) != null) {
            saw_num = true;
        };
    }
    try t.expect(saw_needle);
    try t.expect(saw_num);
    std.debug.print("terms report: {d} sheets, numeric cells preserved, no Term column\n", .{items.len});
}

// Tabelas e linhas do Access convertido iguais as do conversor de referencia (MDB2SQL_TEST_REF: .sqlite ou .duckdb)
fn compareWithReference(db: *Db, counts: []const u64) !void {
    const ref_path = optionalEnv("MDB2SQL_TEST_REF") orelse return;
    defer t.allocator.free(ref_path);
    var ref = dbm.testDb();
    defer ref.close();
    try ref.openReadOnly(ref_path);
    var diffs: usize = 0;
    for (db.table_names, counts) |name, n| {
        if (!query.contains(ref.table_names, name)) {
            std.debug.print("  only in the Access file: {s}\n", .{name});
            diffs += 1;
            continue;
        }
        const m = try ref.count(.{ .table = name, .tables = ref.table_names, .columns = &.{} });
        if (m != n) {
            std.debug.print("  {s}: {d} here, {d} in the reference\n", .{ name, n, m });
            diffs += 1;
        }
    }
    for (ref.table_names) |name| if (!query.contains(db.table_names, name)) {
        std.debug.print("  only in the reference: {s}\n", .{name});
        diffs += 1;
    };
    std.debug.print("reference {s}: {d} tables here, {d} there, {d} differences\n", .{ std.fs.path.basename(ref_path), db.table_names.len, ref.table_names.len, diffs });
    try t.expectEqual(0, diffs);
}

// Pesquisa da aba Dados na tabela inteira pelo SQLite convertido: acha termo alem da primeira pagina.
fn searchBeyondFirstPage(db: *Db) !void {
    const table = optionalEnv("MDB2SQL_TEST_SEARCH_TABLE") orelse return;
    defer t.allocator.free(table);
    const needle = optionalEnv("MDB2SQL_TEST_SEARCH_QUERY") orelse return;
    defer t.allocator.free(needle);
    try t.expect(query.contains(db.table_names, table));
    var sch = try db.schema(table);
    defer sch.deinit();
    const cols = try t.allocator.alloc([]const u8, sch.rows.len);
    defer t.allocator.free(cols);
    for (cols, sch.rows) |*cn, row| cn.* = row[0].?;
    var spec: query.Spec = .{ .table = table, .tables = db.table_names, .columns = cols };
    const all = try db.count(spec);
    spec.search = needle;
    const found = try db.count(spec);
    // a primeira pagina sem pesquisa nao tem o termo: achar prova que a pesquisa nao ficou na pagina
    spec.search = "";
    var first = try db.page(spec);
    defer first.deinit();
    var on_first = false;
    var scratch: std.ArrayList(u8) = .empty;
    defer scratch.deinit(t.allocator);
    for (first.rows) |row| on_first = on_first or try @import("gridtools.zig").rowMatches(t.allocator, &scratch, row, needle);
    std.debug.print("search in {s} ({d} rows): \"{s}\" {d}, on the first page: {}\n", .{ table, all, needle, found, on_first });
    try t.expect(all > 1000 and found > 0 and !on_first);
}

// Filtro numerico, ORDER BY e SUM em colunas numericas, pelo SQL do programa (DuckDB) e direto no SQLite
// (sqlite_query), no convertido e na referencia (MDB2SQL_TEST_REF): os quatro resultados tem de ser iguais.
// Consultas opcionais separadas por ';' em MDB2SQL_TEST_NUMERIC_SQL.
fn numericResult(db: *Db, sql: []const u8, native: bool, out: *std.ArrayList(u8)) !void {
    var q: std.ArrayList(u8) = .empty;
    defer q.deinit(t.allocator);
    if (native) {
        try q.appendSlice(t.allocator, "SELECT * FROM sqlite_query('src', ");
        try query.writeLiteral(&q, t.allocator, sql);
        try q.append(t.allocator, ')');
    } else try q.appendSlice(t.allocator, sql);
    try q.append(t.allocator, 0);
    var g = try db.run(q.items[0 .. q.items.len - 1 :0], &.{});
    defer g.deinit();
    out.clearRetainingCapacity();
    for (g.rows[0], 0..) |cell, i| {
        if (i > 0) try out.append(t.allocator, '|');
        const s = cell orelse "NULL";
        // numero: 6 casas (DuckDB e SQLite formatam o mesmo DOUBLE de jeitos diferentes); data: so ate os segundos
        if (std.fmt.parseFloat(f64, s)) |v| try out.print(t.allocator, "{d:.6}", .{v}) else |_| try out.appendSlice(t.allocator, s[0..@min(s.len, 19)]);
    }
}

fn compareNumericQueries(db: *Db) !void {
    const raw_queries = optionalEnv("MDB2SQL_TEST_NUMERIC_SQL") orelse return;
    defer t.allocator.free(raw_queries);
    const ref_path = optionalEnv("MDB2SQL_TEST_REF") orelse return;
    defer t.allocator.free(ref_path);
    var ref = dbm.testDb();
    defer ref.close();
    try ref.openReadOnly(ref_path);
    var want: std.ArrayList(u8) = .empty;
    defer want.deinit(t.allocator);
    var got: std.ArrayList(u8) = .empty;
    defer got.deinit(t.allocator);
    // tipos declarados no SQLite convertido (afinidade de cada coluna)
    var hist = try db.run("SELECT t || ' ' || count(*) FROM sqlite_query('src', 'SELECT p.type t FROM sqlite_master m, pragma_table_info(m.name) p WHERE m.type = ''table''') GROUP BY t ORDER BY t", &.{});
    defer hist.deinit();
    std.debug.print("declared types in the converted SQLite:", .{});
    for (hist.rows) |r| std.debug.print(" {s};", .{r[0].?});
    std.debug.print("\n", .{});
    var diffs: usize = 0;
    var ran: usize = 0;
    var it = std.mem.splitScalar(u8, raw_queries, ';');
    while (it.next()) |raw| {
        const sql = std.mem.trim(u8, raw, &std.ascii.whitespace);
        if (sql.len == 0) continue;
        ran += 1;
        try numericResult(db, sql, false, &want); // a aba SQL do programa
        std.debug.print("  {s}\n    app SQL tab: {s}\n", .{ sql, want.items });
        const others = [_]struct { *Db, bool, []const u8 }{ .{ db, true, "converted, sqlite" }, .{ &ref, false, "reference, app" }, .{ &ref, true, "reference, sqlite" } };
        for (others) |o| {
            try numericResult(o[0], sql, o[1], &got);
            if (!std.mem.eql(u8, want.items, got.items)) {
                diffs += 1;
                std.debug.print("    DIFFERENT in {s}: {s}\n", .{ o[2], got.items });
            }
        }
    }
    std.debug.print("numeric filter/ORDER BY/SUM: {d} queries x 4 ways, {d} differences\n", .{ ran, diffs });
    try t.expectEqual(0, diffs);
}

// Conversao real quando MDB2SQL_TEST_ACCDB aponta para uma COPIA de um .accdb/.mdb (opcional).
// MDB2SQL_TEST_READERS=mdbtools limita aos leitores da lista (padrao: odbc e mdbtools no Windows, mdbtools fora).
test "real Access file through the readers, compared with the reference converter (optional)" {
    const path = t.environ.getAlloc(t.allocator, "MDB2SQL_TEST_ACCDB") catch return error.SkipZigTest;
    defer t.allocator.free(path);
    const tools = try envOr("MDB2SQL_TEST_MDBTOOLS", "mdbtools");
    defer t.allocator.free(tools);
    const readers_env = try envOrEmpty("MDB2SQL_TEST_READERS");
    defer t.allocator.free(readers_env);
    const readers = if (readers_env.len > 0) readers_env else if (is_windows) "odbc,mdbtools" else "mdbtools";
    var first_total: ?u64 = null;
    var it = std.mem.splitScalar(u8, readers, ',');
    var i: usize = 0;
    while (it.next()) |reader| : (i += 1) {
        var db = dbm.testDb();
        defer db.close();
        var p: Progress = .{};
        var out: TempPath = .{};
        const t0 = std.Io.Timestamp.now(t.io, .awake);
        _ = open(&db, t.io, path, .{ .forced = reader, .tools_dir = tools, .temp_dirs = &.{".zig-cache/tmp"} }, &p, &out) catch |e| {
            std.debug.print("{s}: {s}\n", .{ reader, db.lastError() });
            return e;
        };
        defer {
            db.closeSource();
            deleteQuiet(t.io, out.slice());
        }
        const ms = t0.durationTo(std.Io.Timestamp.now(t.io, .awake)).toMilliseconds();
        const counts = try t.allocator.alloc(u64, db.table_names.len);
        defer t.allocator.free(counts);
        const t1 = std.Io.Timestamp.now(t.io, .awake);
        try db.countMany(db.table_names, counts);
        const count_ms = t1.durationTo(std.Io.Timestamp.now(t.io, .awake)).toMilliseconds();
        var total: u64 = 0;
        for (counts) |n| total += n;
        std.debug.print("{s}: {d} tables, {d} rows, converted to SQLite in {d} ms, counted in {d} ms\n", .{ reader, db.table_names.len, total, ms, count_ms });
        if (first_total) |ft| try t.expectEqual(ft, total) else first_total = total;
        try compareWithReference(&db, counts);
        try checkTypes(&db, reader);
        try searchBeyondFirstPage(&db);
        try compareNumericQueries(&db);
        if (i == 0) try exportAndCompare(&db, total);
    }
}

// Benchmark opcional: com MDB2SQL_PERF=1, MDB2SQL_TEST_ACCDB e MDB2SQL_TEST_REF (.sqlite; o
// .duckdb de mesmo nome ao lado). 3 execucoes de cada caso, mediana em segundos. Mesmo codigo do programa: abrir
// (conversao), contar as tabelas (a lista aparece), esquema + 1a pagina da 1a tabela (a tabela aparece).
fn median3(v: [3]i64) f64 {
    var s = v;
    std.mem.sort(i64, &s, {}, std.sort.asc(i64));
    return @as(f64, @floatFromInt(s[1])) / 1000.0;
}

fn now() Io.Timestamp {
    return Io.Timestamp.now(t.io, .awake);
}

fn firstTable(db: *Db) !void {
    if (db.table_names.len == 0) return;
    var sch = try db.schema(db.table_names[0]);
    defer sch.deinit();
    var g = try db.page(.{ .table = db.table_names[0], .tables = db.table_names, .columns = &.{} });
    defer g.deinit();
}

fn openAndCount(path: []const u8) !i64 {
    const t0 = now();
    var db = dbm.testDb();
    defer db.close();
    try db.openReadOnly(path);
    const counts = try t.allocator.alloc(u64, db.table_names.len);
    defer t.allocator.free(counts);
    try db.countMany(db.table_names, counts);
    try firstTable(&db);
    return t0.durationTo(now()).toMilliseconds();
}

test "performance protocol: Access through the readers, saved SQLite, exports, reference files (optional)" {
    const on = t.environ.getAlloc(t.allocator, "MDB2SQL_PERF") catch return error.SkipZigTest;
    t.allocator.free(on);
    const path = try envOrEmpty("MDB2SQL_TEST_ACCDB");
    defer t.allocator.free(path);
    const ref = try envOrEmpty("MDB2SQL_TEST_REF");
    defer t.allocator.free(ref);
    const tools = try envOr("MDB2SQL_TEST_MDBTOOLS", "mdbtools");
    defer t.allocator.free(tools);
    const readers_env = try envOrEmpty("MDB2SQL_TEST_READERS");
    defer t.allocator.free(readers_env);
    const readers = if (readers_env.len > 0) readers_env else if (is_windows) "odbc,mdbtools" else "mdbtools";
    const exporter = @import("exporter.zig");
    std.debug.print("\nperf {s} (median of 3, s)\n", .{std.fs.path.basename(path)});
    var it = std.mem.splitScalar(u8, readers, ',');
    while (it.next()) |reader| {
        var conv: [3]i64 = undefined;
        var list: [3]i64 = undefined;
        var first: [3]i64 = undefined;
        var reopen: [3]i64 = undefined;
        var exp_sqlite: [3]i64 = undefined;
        var exp_duck: [3]i64 = undefined;
        var st: [3]@TypeOf(stats) = undefined;
        for (0..3) |run| {
            var db = dbm.testDb();
            defer db.close();
            var p: Progress = .{};
            var out: TempPath = .{};
            const t0 = now();
            _ = try open(&db, t.io, path, .{ .forced = reader, .tools_dir = tools, .temp_dirs = &.{".zig-cache/tmp"} }, &p, &out);
            conv[run] = t0.durationTo(now()).toMilliseconds();
            st[run] = stats;
            // a ordem do programa (1.4.1): a lista e a 1a tabela, depois as contagens da coluna Linhas
            try firstTable(&db);
            first[run] = t0.durationTo(now()).toMilliseconds();
            const counts = try t.allocator.alloc(u64, db.table_names.len);
            defer t.allocator.free(counts);
            try db.countMany(db.table_names, counts);
            list[run] = t0.durationTo(now()).toMilliseconds();
            // exportar a partir do Access aberto
            var eb: [2][64]u8 = undefined;
            const outs = [_][]const u8{
                try std.fmt.bufPrint(&eb[0], ".zig-cache/tmp/perf-{d}.sqlite", .{run}),
                try std.fmt.bufPrint(&eb[1], ".zig-cache/tmp/perf-{d}.duckdb", .{run}),
            };
            var t1 = now();
            try exporter.database(&db, t.io, .sqlite, outs[0], &p);
            exp_sqlite[run] = t1.durationTo(now()).toMilliseconds();
            t1 = now();
            try exporter.database(&db, t.io, .duckdb, outs[1], &p);
            exp_duck[run] = t1.durationTo(now()).toMilliseconds();
            // reabrir o SQLite salvo (o temporario copiado, como o Salvar faz)
            db.closeSource();
            var sb: [64]u8 = undefined;
            const saved = try std.fmt.bufPrint(&sb, ".zig-cache/tmp/perf-saved-{d}.sqlite", .{run});
            try Io.Dir.cwd().copyFile(out.slice(), Io.Dir.cwd(), saved, t.io, .{});
            deleteQuiet(t.io, out.slice());
            reopen[run] = try openAndCount(saved);
            for ([_][]const u8{ outs[0], outs[1], saved }) |f| deleteQuiet(t.io, f);
        }
        std.debug.print("  {s}: table list and first table {d:.1} | row counts {d:.1} | conversion {d:.1}", .{ reader, median3(first), median3(list), median3(conv) });
        if (std.mem.eql(u8, reader, "mdbtools")) std.debug.print(" (schema {d:.1}, waiting mdb-export {d:.1}, writing SQLite {d:.1})", .{
            median3(.{ st[0].schema_ms, st[1].schema_ms, st[2].schema_ms }),
            median3(.{ st[0].export_wait_ms, st[1].export_wait_ms, st[2].export_wait_ms }),
            median3(.{ st[0].load_ms, st[1].load_ms, st[2].load_ms }),
        });
        std.debug.print("\n    reopen saved SQLite {d:.1} | export to SQLite {d:.1} | export to DuckDB {d:.1}\n", .{ median3(reopen), median3(exp_sqlite), median3(exp_duck) });
    }
    if (ref.len > 0) {
        var rs: [3]i64 = undefined;
        var rd: [3]i64 = undefined;
        var db_buf: [1024]u8 = undefined;
        const ref_duck = try std.fmt.bufPrint(&db_buf, "{s}.duckdb", .{ref[0 .. ref.len - std.fs.path.extension(ref).len]});
        for (0..3) |run| {
            rs[run] = try openAndCount(ref);
            rd[run] = openAndCount(ref_duck) catch -1000;
        }
        std.debug.print("  reference: open .sqlite {d:.1} | open .duckdb {d:.1}\n", .{ median3(rs), median3(rd) });
    }
}
