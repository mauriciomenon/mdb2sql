// Trabalhos do banco fora da thread da UI: um por vez, com o resultado num slot
// !T: Database jobs off the UI thread. One job at a time owns the Db; the UI thread polls the slot

const std = @import("std");
const dbm = @import("db.zig");
const query = dbm.query;
const exporter = @import("exporter.zig");
const access = @import("access.zig");
const Allocator = std.mem.Allocator;

pub const Kind = enum { open, counts, select, reload, sql, export_, search_all, terms, terms_page, terms_copy };
const terms = dbm.terms;
const Marks = dbm.marks.Marks;

// Busca em todas as tabelas: tabela (indice em db.table_names) e linhas encontradas
pub const Hit = struct { table: usize, rows: u64 };

// Cada exportacao: o que vai e o formato, `<o que>_<formato>` (what e format leem o nome)
pub const ExportKind = enum {
    db_duckdb, // o banco inteiro (Exportar > Banco inteiro e Arquivo > Salvar)
    db_sqlite,
    db_xlsx,
    table_csv,
    table_xlsx,
    table_sqlite, // SQLite e DuckDB de uma tabela, das marcadas e do SQL: um banco novo com uma tabela so (1.5.11)
    table_duckdb,
    result_csv,
    result_xlsx,
    result_sqlite,
    result_duckdb,
    marked_csv, // linhas marcadas da tabela atual (item 31)
    marked_xlsx,
    marked_sqlite,
    marked_duckdb,
    terms_xlsx, // relatorio da pesquisa de termos (item 32); CSV: uma pasta, um arquivo por aba
    terms_csv,
    terms_sqlite,
    terms_duckdb,
    schema_csv, // esquema da tabela atual (a UI monta o SQL e exporta como resultado)
    schema_xlsx,
    dbschema_csv, // esquema do banco (idem)
    dbschema_xlsx,
    all_csv, // todas as tabelas, um CSV por tabela numa pasta
    global_xlsx, // resultado da busca em todas as tabelas: uma aba por tabela com acerto

    pub const What = enum { db, table, result, marked, terms, schema, dbschema, all, global };
    pub const Format = exporter.FileFormat;

    pub fn what(k: ExportKind) What {
        return switch (k) {
            inline else => |tag| comptime part(What, tag, 0),
        };
    }

    pub fn format(k: ExportKind) Format {
        return switch (k) {
            inline else => |tag| comptime part(Format, tag, 1),
        };
    }

    fn part(comptime T: type, comptime k: ExportKind, comptime i: usize) T {
        @setEvalBranchQuota(10_000);
        const name = @tagName(k);
        const cut = std.mem.indexOfScalar(u8, name, '_').?;
        return std.meta.stringToEnum(T, if (i == 0) name[0..cut] else name[cut + 1 ..]).?;
    }

    // A exportacao de `w` em `f` (os submenus de formatos da lista Exportar)
    pub fn of(w: What, f: Format) ExportKind {
        for (std.enums.values(ExportKind)) |k| if (k.what() == w and k.format() == f) return k;
        unreachable; // cada submenu so mostra os formatos que existem
    }

    pub fn ext(k: ExportKind) []const u8 {
        return switch (k.format()) {
            .duckdb => ".duckdb",
            .sqlite => ".sqlite",
            .xlsx => ".xlsx",
            .csv => ".csv",
        };
    }

    // O andamento conta tabelas (varias num banco novo) ou linhas (o resto)
    pub fn countsTables(k: ExportKind) bool {
        return k.saysTables() and (k.format() == .sqlite or k.format() == .duckdb);
    }

    // A frase do fim diz quantas tabelas (o que tem varias) ou quantas linhas, como as outras versoes
    pub fn saysTables(k: ExportKind) bool {
        return switch (k.what()) {
            .db, .all, .global, .terms => true,
            .table, .result, .marked, .schema, .dbschema => false,
        };
    }

    // Destino e uma pasta (um CSV por tabela ou por aba)
    pub fn toFolder(k: ExportKind) bool {
        return k.format() == .csv and (k.what() == .terms or k.what() == .all);
    }
};

test "export kinds: what goes and the format come from the name; the extension, the folder and what the last sentence counts" {
    try std.testing.expect(ExportKind.what(.table_sqlite) == .table and ExportKind.format(.table_sqlite) == .sqlite);
    try std.testing.expect(ExportKind.what(.dbschema_csv) == .dbschema and ExportKind.ext(.dbschema_csv).len == 4);
    for ([_]ExportKind.What{ .table, .marked, .result }) |w| for (std.enums.values(ExportKind.Format)) |f| {
        const k = ExportKind.of(w, f);
        try std.testing.expect(k.what() == w and k.format() == f);
        try std.testing.expect(!k.saysTables() and !k.countsTables() and !k.toFolder());
    };
    for ([_]ExportKind.Format{ .xlsx, .sqlite, .duckdb }) |f| try std.testing.expect(ExportKind.of(.db, f).saysTables());
    try std.testing.expect(ExportKind.countsTables(.db_sqlite) and !ExportKind.countsTables(.db_xlsx));
    for (std.enums.values(ExportKind)) |k| try std.testing.expectEqual(k == .terms_csv or k == .all_csv, k.toFolder());
}

// !T: Exporting the table of the Data tab while a search or a value filter narrows it asks first: the whole table or
// only the rows found (the 4 stacks). The schema, the SQL result and the database are exported as they are.
pub fn asksExportScope(kind: ExportKind, on_data_tab: bool, narrowed: bool) bool {
    return kind.what() == .table and on_data_tab and narrowed;
}

test "export question only for the Data tab table with a search or filter" {
    try std.testing.expect(asksExportScope(.table_csv, true, true));
    try std.testing.expect(asksExportScope(.table_xlsx, true, true));
    try std.testing.expect(!asksExportScope(.table_csv, true, false)); // sem busca: a tabela inteira, sem pergunta
    try std.testing.expect(!asksExportScope(.table_csv, false, true)); // aba Esquema
    try std.testing.expect(!asksExportScope(.result_csv, true, true));
    try std.testing.expect(!asksExportScope(.db_sqlite, true, true));
}

// Pedido: copia do estado da UI, para a UI poder continuar editando os campos durante o trabalho
pub const Req = struct {
    kind: Kind = .open,
    path: [1024:0]u8 = @splat(0), // open
    table_name: []const u8 = "", // open: tabela inicial (sem diferenciar caixa); vazio = a primeira (F5: a aberta)
    table: usize = 0, // select, reload, export de tabela
    columns: []const []const u8 = &.{}, // reload/export: colunas da tabela (do schema ja carregado)
    search: [256:0]u8 = @splat(0), // open (F5), select (vazio = sem busca), reload, export, search_all
    filters: []const query.Criterion = &.{}, // reload/export: filtros coluna = valor exato (a UI so muda a lista sem trabalho rodando)
    key: ?query.RowKey = null, // reload/export: identidade de linha da tabela (a do Out.key do select)
    // select/reload/export: linhas marcadas da tabela; terms_page/terms_copy: so estas linhas achadas (vazio: todas). As da UI;
    // o Slot fica com copias
    marks: []const []const u8 = &.{},
    only_marked: bool = false, // reload, terms: so as linhas marcadas
    sort_col: ?usize = null,
    sort_desc: bool = false,
    limit: u32 = query.default_limit, // open, select, reload, sql, terms: linhas carregadas (Linhas, ou as que cabem na grade) = tamanho da pagina
    offset: u64 = 0, // reload: primeira linha da pagina, sem contar as marcadas (que vem no topo de toda pagina)
    sql: [query.sql_max:0]u8 = @splat(0), // sql, export do resultado
    export_kind: ExportKind = .db_duckdb,
    wide_choice: ?exporter.WideChoice = null, // export .sqlite: a resposta da pergunta dos inteiros que nao cabem em 64 bits
    dest: [@import("settings.zig").path_max]u8 = undefined, // export: arquivo de destino (UTF-8)
    dest_len: usize = 0,
    total_hint: u64 = 0, // export de tabela/resultado: linhas esperadas (progresso)
    // Pesquisa de termos (item 32)
    terms_steps: []const terms.Step = &.{}, // terms: as etapas (da UI, que so as muda sem pesquisa rodando)
    terms_only: ?usize = null, // terms: so esta tabela (Tabela atual); null = todas
    // linhas marcadas das achadas (da UI, como `marks`), por tabela. terms: as que continuam achadas ficam marcadas (null:
    // pesquisa nova); relatorio: so elas (null: todas as achadas)
    term_marks: ?*const Marks = null,
    terms_res: ?*const terms.Result = null, // terms_page, terms_copy, relatorio: o resultado mostrado (da UI)
    terms_hit: usize = 0, // terms_page, terms_copy: indice em terms_res.tables
    hits: []const Hit = &.{}, // export global_xlsx: as tabelas da busca em todas as tabelas (copia do gpa da UI)

    pub fn destPath(r: *const Req) []const u8 {
        return r.dest[0..r.dest_len];
    }

    pub fn setDest(r: *Req, p: []const u8) void {
        r.dest_len = @min(p.len, r.dest.len);
        @memcpy(r.dest[0..r.dest_len], p[0..r.dest_len]);
    }
};

// Resultado: o que nao for aproveitado pela UI e liberado por deinit
pub const Out = struct {
    kind: Kind,
    err: ?anyerror = null, // error.DuckDb/Failed: texto em db.lastError()
    counts: []u64 = &.{}, // counts: linhas por tabela, na ordem de db.table_names
    source: ?dbm.Source = null, // open: por onde o arquivo foi lido
    table: ?usize = null,
    schema: ?dbm.Grid = null, // open, select
    columns: []const []const u8 = &.{}, // vive na arena de schema
    data: ?dbm.Grid = null, // open, select, reload
    key: ?query.RowKey = null, // open, select: identidade de linha da tabela
    marked: usize = 0, // open, select, reload: as primeiras linhas de `data` sao as marcadas
    total: u64 = 0, // linhas da tabela que casam com a busca e os filtros (mais as marcadas, no topo)
    found: u64 = 0, // so as que casam, sem olhar as marcadas: as que a exportacao das encontradas grava
    result: ?dbm.Grid = null, // sql
    sql_ms: u64 = 0, // sql: o tempo da consulta
    exported: u64 = 0, // export: tabelas ou linhas gravadas
    converted: access.TempPath = .{}, // open de Access: o SQLite temporario (len 0 = nenhum)
    reattached: bool = false, // open que falhou depois de soltar o anterior: ele foi anexado de novo (sem a Pesquisa Avancada)
    relisted: bool = false, // reattached, e a lista de tabelas mudou no disco: os indices da tela sao de outras tabelas
    hits: []Hit = &.{}, // search_all: tabelas com linhas encontradas
    terms: ?terms.Result = null, // terms: o resultado (a grade da 1a tabela vem em `data`)
    term_marks: ?Marks = null, // terms: as marcas que continuam no resultado
    copied: ?[]u8 = null, // terms_copy: o texto para a area de transferencia (gpa)

    pub fn deinit(out: *Out, gpa: Allocator) void {
        gpa.free(out.counts);
        gpa.free(out.hits);
        if (out.schema) |*g| g.deinit();
        if (out.data) |*g| g.deinit();
        if (out.result) |*g| g.deinit();
        if (out.terms) |*r| r.deinit();
        if (out.term_marks) |*m| m.deinit(gpa);
        if (out.copied) |c| gpa.free(c);
        out.* = .{ .kind = out.kind, .converted = out.converted };
    }
};

// Contexto fixo dos trabalhos (o mesmo a cada pedido)
pub const Env = struct {
    io: std.Io,
    access: access.Options = .{},
};

// Executa o pedido (bloqueia). Erro fica em out.err; o texto de error.DuckDb em db.lastError()
pub fn run(db: *dbm.Db, gpa: Allocator, env: Env, req: *const Req, progress: *exporter.Progress) Out {
    var out: Out = .{ .kind = req.kind };
    execFit(db, gpa, env, req, progress, &out) catch |e| {
        // consulta interrompida pelo Cancelar: mostra "Canceled", nao o erro cru do DuckDB
        out.err = if (progress.cancel.load(.monotonic) and (e == error.DuckDb or e == error.Failed)) error.Canceled else e;
    };
    return out;
}

// O pedido e, se um valor guardado nao combina com o tipo da coluna, ele de novo depois de o arquivo passar a ler essas colunas
// como texto (Db.fitStored). A abertura trata disso na 1a tabela (loadFirst): de novo, ela soltaria o arquivo
fn execFit(db: *dbm.Db, gpa: Allocator, env: Env, req: *const Req, progress: *exporter.Progress, out: *Out) !void {
    exec(db, gpa, env, req, progress, out) catch |e| {
        if (e != error.DuckDb or req.kind == .open or progress.cancel.load(.monotonic) or !try db.fitStored(&progress.cancel)) return e;
        out.deinit(gpa);
        return exec(db, gpa, env, req, progress, out);
    };
}

fn loadFirst(db: *dbm.Db, gpa: Allocator, index: usize, req: *const Req, progress: *exporter.Progress, out: *Out) !void {
    const search = std.mem.sliceTo(&req.search, 0); // F5: a pesquisa que valia
    loadTable(db, index, search, req.limit, &.{}, out) catch |e| {
        if (e != error.DuckDb or progress.cancel.load(.monotonic) or !try db.fitStored(&progress.cancel)) return e;
        const source = out.source;
        out.deinit(gpa);
        out.source = source;
        return loadTable(db, index, search, req.limit, &.{}, out);
    };
}

// A abertura cancelada no fim: fecha o arquivo e apaga o SQLite convertido do Access (antes a tela o guardava sem
// arquivo aberto e o Sair perguntava se salvava um arquivo que nao estava aberto)
fn dropOpened(db: *dbm.Db, io: std.Io, out: *Out) void {
    db.closeSource();
    if (out.converted.len > 0) access.deleteQuiet(io, out.converted.slice());
    out.converted.len = 0;
}

// A abertura falhou antes de fechar o arquivo anterior (caminho que nao existe, tipo nao suportado, sem leitor de
// Access, arquivo que o motor recusa, conversao do Access que falhou ou foi cancelada: db.attachAs so fecha o anterior
// quando o novo abre): ele segue aberto e inteiro, e a tela fica como estava (so o erro aparece), como nas outras 3
pub fn keptPrevious(out: *const Out, db: *const dbm.Db) bool {
    return out.kind == .open and out.err != null and out.source == null and db.isOpen();
}

fn exec(db: *dbm.Db, gpa: Allocator, env: Env, req: *const Req, progress: *exporter.Progress, out: *Out) !void {
    switch (req.kind) {
        .open => {
            const path = std.mem.sliceTo(&req.path, 0);
            // arquivo que nao existe ou uma pasta: so "Arquivo nao encontrado: <caminho>" (nunca o texto do sistema
            // nem do motor), antes da extensao, como o Python
            const st = std.Io.Dir.cwd().statFile(env.io, path, .{}) catch return error.FileNotFound;
            if (st.kind != .file) return error.FileNotFound;
            const kind = try query.sourceKind(path);
            // o arquivo aberto sai quando o novo se anexa (db.attachAs; o mesmo caminho sai antes de se anexar de novo):
            // se a abertura falha ou e cancelada depois disso, ele volta e a tela fica com ele, como nas outras 3
            // (revisao 16/12: antes a tela ficava sem arquivo e o convertido do Access nao salvo era apagado)
            var prev_buf: [@import("settings.zig").path_max]u8 = undefined;
            const prev_source = db.source;
            const prev = db.sourcePath(&prev_buf);
            const prev_list = listHash(db.table_names);
            errdefer if (prev) |p| if (!db.isOpen()) {
                db.returning.store(true, .release);
                defer db.returning.store(false, .release);
                db.openReadOnly(p) catch {}; // sumiu ou estragou nesse meio tempo: nada aberto, como antes
                if (db.isOpen()) {
                    db.source = prev_source;
                    out.source = null;
                    out.reattached = true;
                    out.relisted = listHash(db.table_names) != prev_list;
                }
            };
            if (kind == .access) {
                out.source = try access.open(db, env.io, path, env.access, progress, &out.converted);
            } else {
                try db.openReadOnly(path);
                out.source = db.source;
            }
            // o Cancelar durante o ATTACH ou no fim da conversao do Access: o interrupt do DuckDB so para uma consulta
            // que esta rodando. Nada fica aberto (o anterior saiu quando este abriu, db.attachAs; antes disso ele fica)
            progress.check() catch |e| {
                dropOpened(db, env.io, out);
                return e;
            };
            // a lista e a 1a tabela vao para a tela sem esperar as contagens (o trabalho .counts, depois)
            const names = db.table_names;
            if (names.len == 0) return;
            // a 1a da lista que se le: uma view sobre tabela apagada (412) so da o erro dela quando o usuario a abre
            var index: usize = for (names, 0..) |n, i| {
                if (!db.isBroken(n)) break i;
            } else 0;
            for (names, 0..) |n, i| {
                if (std.ascii.eqlIgnoreCase(n, req.table_name)) index = i;
            }
            loadFirst(db, gpa, index, req, progress, out) catch |e| {
                // o Cancelar durante a 1a tabela vale como antes dela: o arquivo de antes fica, com o convertido nao salvo dele
                if (!progress.cancel.load(.monotonic)) return e;
                dropOpened(db, env.io, out);
                return error.Canceled;
            };
        },
        // !T: Row counts of the table list (the Rows column), a job of its own after the open: 32 tables per query,
        // stopping between blocks (Cancel, another file opening, this one closing: Slot.stopCounts)
        .counts => {
            const names = db.table_names;
            out.counts = try gpa.alloc(u64, names.len);
            progress.begin(names.len);
            var first: usize = 0;
            while (first < names.len) : (first += 32) {
                try progress.check();
                const end = @min(first + 32, names.len);
                try db.countMany(names[first..end], out.counts[first..end]);
                progress.add(end - first);
            }
        },
        .select => try loadTable(db, req.table, std.mem.sliceTo(&req.search, 0), req.limit, req.marks, out),
        .reload => {
            out.table = req.table;
            var spec = try tableSpec(db, req);
            spec.limit = req.limit;
            spec.offset = req.offset;
            spec.with_key = spec.key != null;
            try loadRows(db, spec, req.only_marked, out);
        },
        .sql => {
            const t0 = std.Io.Timestamp.now(env.io, .awake);
            out.result = try db.runReadOnly(std.mem.sliceTo(&req.sql, 0), req.limit); // a aba SQL so le, ate Linhas
            out.sql_ms = @intCast(t0.durationTo(std.Io.Timestamp.now(env.io, .awake)).toMilliseconds());
        },
        .export_ => {
            const rows = try exportJob(db, gpa, env, req, progress);
            out.exported = if (req.export_kind.saysTables()) progress.tables else rows;
        },
        .search_all => out.hits = try searchAll(db, gpa, std.mem.sliceTo(&req.search, 0), progress),
        .terms => {
            var res = try terms.searchSteps(db, gpa, req.terms_steps, req.terms_only, progress);
            errdefer res.deinit();
            if (req.term_marks) |m| out.term_marks = try terms.survivingMarks(db, gpa, &res, m, progress);
            // a grade da primeira tabela com acerto ja vem junto
            if (res.tables.len > 0) {
                const first = res.tables[0];
                const marked = if (out.term_marks) |*m| m.of(first.table) else &.{};
                out.data = try terms.page(db, gpa, &res, first, .{ .limit = req.limit, .marks = if (req.only_marked) marked else &.{} });
            }
            out.terms = res;
        },
        .terms_page => {
            const res = req.terms_res orelse return error.TableNotFound;
            if (req.terms_hit >= res.tables.len) return error.TableNotFound;
            out.data = try terms.page(db, gpa, res, res.tables[req.terms_hit], .{ .limit = req.limit, .marks = req.marks });
        },
        .terms_copy => {
            const res = req.terms_res orelse return error.TableNotFound;
            if (req.terms_hit >= res.tables.len) return error.TableNotFound;
            out.copied = try terms.copyText(db, gpa, res, res.tables[req.terms_hit], req.marks, progress);
        },
    }
}

fn listHash(names: []const []const u8) u64 {
    var h: std.hash.Wyhash = .init(0);
    for (names) |n| {
        h.update(n);
        h.update("\x00");
    }
    return h.final();
}

// Colunas de todas as tabelas do arquivo aberto (tabela, coluna), na ordem das colunas
const columns_sql = "SELECT table_name, column_name FROM duckdb_columns() WHERE database_name = current_database() " ++
    "AND schema_name = current_schema() AND column_name <> '' ORDER BY table_name, column_index"; // '': query.writeFromWhere

// !T: Search in every table with the rule and the query of the Data tab search (query.buildCount: every column as
// text, every word in one cell, ignoring case and accents), so the count listed is the row count the table shows
// when opened with the same search. The columns of all tables come from one query and the counts go in UNION ALL
// batches (a DESCRIBE + COUNT per table took ~0.2 s each on a SQLite file). Returns the tables with at least one
// row, in table order.
pub fn searchAll(db: *dbm.Db, gpa: Allocator, term: []const u8, progress: *exporter.Progress) ![]Hit {
    var hits: std.ArrayList(Hit) = .empty;
    errdefer hits.deinit(gpa);
    if (std.mem.indexOfNone(u8, term, &std.ascii.whitespace) == null) return hits.toOwnedSlice(gpa);
    const names = db.table_names;
    // o catalogo inteiro: com o teto do SQL livre (max_rows) as tabelas depois da coluna 10.000 ficavam de fora
    var cols = try db.runMax(columns_sql, &.{}, std.math.maxInt(usize));
    defer cols.deinit();
    var text: std.ArrayList([]const u8) = .empty; // colunas da tabela
    defer text.deinit(gpa);
    var sql: std.ArrayList(u8) = .empty;
    defer sql.deinit(gpa);
    var params: std.ArrayList([]const u8) = .empty; // fatias de `term`
    defer params.deinit(gpa);
    progress.begin(names.len);
    var first: usize = 0;
    while (first < names.len) : (first += 32) {
        try progress.check();
        const end = @min(first + 32, names.len);
        sql.clearRetainingCapacity();
        params.clearRetainingCapacity();
        for (first..end) |i| {
            text.clearRetainingCapacity();
            for (cols.rows) |row| if (std.mem.eql(u8, row[0] orelse "", names[i])) try text.append(gpa, row[1] orelse "");
            if (text.items.len == 0) continue;
            if (sql.items.len > 0) try sql.appendSlice(gpa, " UNION ALL ");
            const built = try query.buildCount(gpa, .{ .table = names[i], .tables = names, .columns = text.items, .search = term });
            defer built.deinit(gpa);
            try sql.print(gpa, "SELECT {d}, ({s})", .{ i, built.sql });
            try params.appendSlice(gpa, built.params);
        }
        if (sql.items.len > 0) {
            try sql.append(gpa, 0);
            var g = try db.run(sql.items[0 .. sql.items.len - 1 :0], params.items);
            defer g.deinit();
            for (g.rows) |row| {
                const i = std.fmt.parseInt(usize, row[0] orelse continue, 10) catch continue;
                const n = std.fmt.parseInt(u64, row[1] orelse "0", 10) catch 0;
                if (n > 0) try hits.append(gpa, .{ .table = i, .rows = n });
            }
        }
        progress.add(end - first);
    }
    std.mem.sort(Hit, hits.items, {}, struct {
        fn less(_: void, a: Hit, b: Hit) bool {
            return a.table < b.table;
        }
    }.less);
    return hits.toOwnedSlice(gpa);
}

// Tabela atual com a busca e a ordenacao da tela (sem o limite de linhas)
fn tableSpec(db: *dbm.Db, req: *const Req) !query.Spec {
    if (req.table >= db.table_names.len) return error.TableNotFound;
    return .{
        .table = db.table_names[req.table],
        .tables = db.table_names,
        .columns = req.columns,
        .search = std.mem.sliceTo(&req.search, 0),
        .criteria = req.filters,
        .sort_column = if (req.sort_col) |c| if (c < req.columns.len) req.columns[c] else null else null,
        .sort_desc = req.sort_desc,
        .key = req.key,
        .marks = req.marks,
    };
}

fn exportJob(db: *dbm.Db, gpa: Allocator, env: Env, req: *const Req, progress: *exporter.Progress) !u64 {
    const dest = req.destPath();
    const format = req.export_kind.format();
    progress.wide_choice = req.wide_choice;
    switch (req.export_kind.what()) {
        .db => {
            if (format == .xlsx) {
                try exporter.workbookAll(db, env.io, dest, progress, @import("xlsx.zig").max_data_rows);
                return progress.done.load(.monotonic);
            }
            try exporter.database(db, env.io, if (format == .duckdb) .duckdb else .sqlite, dest, progress);
            return db.table_names.len;
        },
        .table, .marked => {
            var spec = try tableSpec(db, req);
            spec.limit = 0; // todas as linhas
            // a tabela: a busca e os filtros da tela, sem olhar as marcas; as marcadas: todas, na ordem da tabela
            if (req.export_kind.what() == .marked) spec.marked = .only else spec.marks = &.{};
            const built = try query.buildSelect(gpa, db.keyedSpec(spec));
            defer built.deinit(gpa);
            return exporter.selection(db, env.io, format, .{ .sql = built.sql, .params = built.params, .sheet = spec.table }, dest, progress, req.total_hint);
        },
        // os esquemas chegam aqui como resultado (a UI monta o SQL)
        .result, .schema, .dbschema => {
            // um comando so e sem o ";": cabe no SELECT que passa cada valor a texto (com um comentario depois do ";" a data saia
            // "(not text)" no CSV e no Excel, e com dois comandos os dois falhavam)
            const sql = try gpa.dupeSentinel(u8, query.lastStatement(std.mem.sliceTo(&req.sql, 0)), 0);
            defer gpa.free(sql);
            if (format == .sqlite or format == .duckdb) {
                defer dropPivotTypes(db, gpa);
                const one = try asTable(db, gpa, sql);
                defer gpa.free(one);
                return exporter.selection(db, env.io, format, .{ .sql = one, .sheet = "query", .typed = false }, dest, progress, 0);
            }
            const tx = try db.beginIfMulti(sql);
            defer if (tx) db.exec("ROLLBACK") catch {};
            return exporter.selection(db, env.io, format, .{ .sql = sql, .sheet = "query" }, dest, progress, req.total_hint);
        },
        .all => {
            // <pasta>/<tabela>.csv, todas as linhas e colunas
            var arena: std.heap.ArenaAllocator = .init(gpa);
            defer arena.deinit();
            const a = arena.allocator();
            const items = try a.alloc(exporter.Select, db.table_names.len);
            for (items, db.table_names) |*item, name| {
                const built = try query.buildSelect(a, .{ .table = name, .tables = db.table_names, .columns = &.{}, .limit = 0 });
                item.* = .{ .sql = built.sql, .sheet = name };
            }
            return exporter.bundle(db, env.io, .csv_dir, items, dest, progress, req.total_hint);
        },
        .global => {
            // uma aba por tabela com acerto: as linhas que a busca acha (a regra da aba Dados), todas as colunas
            var arena: std.heap.ArenaAllocator = .init(gpa);
            defer arena.deinit();
            const a = arena.allocator();
            var cols = try db.runMax(columns_sql, &.{}, std.math.maxInt(usize));
            defer cols.deinit();
            const items = try a.alloc(exporter.Select, req.hits.len);
            for (items, req.hits) |*item, hit| {
                if (hit.table >= db.table_names.len) return error.TableNotFound;
                const name = db.table_names[hit.table];
                var text: std.ArrayList([]const u8) = .empty;
                for (cols.rows) |row| if (std.mem.eql(u8, row[0] orelse "", name)) try text.append(a, row[1] orelse "");
                const built = try query.buildSelect(a, .{ .table = name, .tables = db.table_names, .columns = text.items, .search = std.mem.sliceTo(&req.search, 0), .limit = 0 });
                item.* = .{ .sql = built.sql, .params = built.params, .sheet = name };
            }
            return exporter.bundle(db, env.io, .xlsx, items, dest, progress, req.total_hint);
        },
        .terms => {
            // uma aba por tabela com acerto, so com as colunas dela (a mesma lista nos 4 formatos; item 19 d)
            const res = req.terms_res orelse return error.TableNotFound;
            var arena: std.heap.ArenaAllocator = .init(gpa);
            defer arena.deinit();
            const items = try terms.reportItems(arena.allocator(), db, res, req.term_marks);
            const files: exporter.BundleFormat = switch (format) {
                .xlsx => .xlsx,
                .csv => .csv_dir,
                .sqlite => .sqlite,
                .duckdb => .duckdb,
            };
            return exporter.bundle(db, env.io, files, items, dest, progress, req.total_hint);
        },
    }
}

// !T: The command of the SQL tab as the source of one table: inside a FROM, with the column names the grid shows
// (query.uniqueNames).
// shortcut: a command that cannot be read from (EXPLAIN, PRAGMA) gives the engine's error, write its rows to a temporary table if someone needs them
fn asTable(db: *dbm.Db, gpa: Allocator, sql: [:0]const u8) dbm.Error![:0]u8 {
    var arena: std.heap.ArenaAllocator = .init(gpa);
    defer arena.deinit();
    const a = arena.allocator();
    const names = (try db.describe(a, sql)).names;
    var out: std.ArrayList(u8) = .empty;
    try out.print(a, "SELECT * FROM (\n{s}\n) AS mdb2sql_q", .{sql});
    for (try query.uniqueNames(a, names), 0..) |name, i| {
        try out.appendSlice(a, if (i == 0) "(" else ", ");
        try query.writeIdent(&out, a, name);
    }
    if (names.len > 0) try out.append(a, ')');
    return gpa.dupeSentinel(u8, out.items, 0);
}

// O PIVOT sem a lista de valores cria um tipo a cada leitura, que na aba e no CSV some com o ROLLBACK e aqui ficava na
// conexao com o COMMIT da gravacao
fn dropPivotTypes(db: *dbm.Db, gpa: Allocator) void {
    var g = db.run("SELECT type_name FROM duckdb_types() WHERE database_name = 'temp' AND starts_with(type_name, '__pivot_enum_')", &.{}) catch return;
    defer g.deinit();
    for (g.rows) |r| {
        const sql = dropTypeSql(gpa, r[0] orelse continue) catch return;
        defer gpa.free(sql);
        db.exec(sql) catch {};
    }
}

fn dropTypeSql(gpa: Allocator, name: []const u8) Allocator.Error![:0]u8 {
    var out: std.ArrayList(u8) = .empty;
    errdefer out.deinit(gpa);
    try out.appendSlice(gpa, "DROP TYPE temp.main.");
    try query.writeIdent(&out, gpa, name);
    return out.toOwnedSliceSentinel(gpa, 0);
}

// Schema + as primeiras `limit` linhas, sem ordenacao; com a busca pedida (vazia = nenhuma) e as linhas marcadas da
// tabela no topo
fn loadTable(db: *dbm.Db, index: usize, search: []const u8, limit: u32, marks: []const []const u8, out: *Out) dbm.Error!void {
    if (index >= db.table_names.len) return error.TableNotFound;
    out.table = index;
    out.schema = try db.schema(db.table_names[index]);
    const sch = &out.schema.?;
    const cols = try sch.arena.allocator().alloc([]const u8, sch.rows.len);
    for (cols, sch.rows) |*n, row| n.* = row[0] orelse "";
    out.columns = cols;
    out.key = try db.rowKey(db.table_names[index], cols);
    try loadRows(db, .{ .table = db.table_names[index], .tables = db.table_names, .columns = cols, .search = search, .limit = limit, .key = out.key, .with_key = true, .marks = marks }, false, out);
}

// !T: Rows of the Data tab: the count of the rows that match and the page spec.offset .. +spec.limit of them. With marked rows
// (item 31) they all come first, in table order, whatever the search, the filters or the sort; below them the
// search without them, paged; the total counts both. only_marked: just the marked rows.
fn loadRows(db: *dbm.Db, spec: query.Spec, only_marked: bool, out: *Out) dbm.Error!void {
    if (spec.marks.len == 0 and !only_marked) {
        out.total = try db.count(spec);
        out.found = out.total;
        out.data = try db.page(spec);
        return;
    }
    var plain = spec;
    plain.marks = &.{};
    if (std.mem.trim(u8, spec.search, &std.ascii.whitespace).len > 0 or spec.criteria.len > 0) out.found = try db.count(plain);
    var top_spec = spec;
    top_spec.marked = .only;
    top_spec.limit = 0;
    top_spec.offset = 0; // a pagina e so das outras linhas
    out.data = try db.page(top_spec);
    const top = &out.data.?;
    out.marked = top.rows.len;
    out.total = top.rows.len;
    if (only_marked) return;
    var rest_spec = spec;
    rest_spec.marked = .without;
    out.total += try db.count(rest_spec);
    var rest = try db.page(rest_spec);
    defer rest.deinit();
    try top.append(&rest);
}

// Uma thread por trabalho. Enquanto busy(), so a thread do trabalho usa o Db.
pub const Slot = struct {
    db: *dbm.Db,
    gpa: Allocator, // precisa ser thread-safe
    env: Env,
    req: Req = .{},
    out: Out = .{ .kind = .open },
    progress: exporter.Progress = .{},
    thread: ?std.Thread = null,
    done: std.atomic.Value(bool) = .init(false),
    marks: ?std.heap.ArenaAllocator = null, // as copias de req.marks e req.term_marks (keepMarks)

    // Preencha `req` antes. So pode haver um trabalho por vez.
    pub fn start(s: *Slot) std.Thread.SpawnError!void {
        std.debug.assert(s.thread == null);
        try s.keepMarks();
        s.done.store(false, .release);
        s.progress.cancel.store(false, .monotonic);
        s.progress.begin(0);
        s.thread = try std.Thread.spawn(.{}, work, .{s});
    }

    fn work(s: *Slot) void {
        dbm.crashlog.guardStack(); // pilha para o registro de um estouro de pilha nesta thread
        s.out = run(s.db, s.gpa, s.env, &s.req, &s.progress);
        s.done.store(true, .release);
    }

    pub fn busy(s: *const Slot) bool {
        return s.thread != null;
    }

    pub fn busyWith(s: *const Slot, kind: Kind) bool {
        return s.thread != null and s.req.kind == kind;
    }

    // Sem bloquear: devolve o resultado uma unica vez, quando o trabalho terminou
    pub fn poll(s: *Slot) ?Out {
        if (!s.done.load(.acquire)) return null;
        return s.wait();
    }

    // Bloqueia ate o trabalho terminar; null se nao ha trabalho
    pub fn wait(s: *Slot) ?Out {
        const th = s.thread orelse return null;
        th.join();
        s.thread = null;
        s.done.store(false, .release);
        return s.out;
    }

    // Pede para parar: o trabalho confere a marca entre tabelas/blocos e o DuckDB interrompe a
    // consulta em andamento. A conexao vive o programa inteiro, entao interromper e sempre seguro.
    pub fn cancel(s: *Slot) void {
        if (!s.busy()) return;
        s.progress.cancel.store(true, .monotonic);
        s.db.interrupt();
        access.stopTools();
    }

    // O pedido fica com copias das marcas: a tela marca e desmarca na hora, com o trabalho rodando. Valem ate o pedido
    // seguinte (a gravacao que pergunta dos inteiros recomeca com elas)
    fn keepMarks(s: *Slot) Allocator.Error!void {
        var arena: std.heap.ArenaAllocator = .init(s.gpa);
        errdefer arena.deinit();
        const a = arena.allocator();
        const marks = try a.alloc([]const u8, s.req.marks.len);
        for (marks, s.req.marks) |*own, key| own.* = try a.dupe(u8, key);
        var by_table: ?*Marks = null;
        if (s.req.term_marks) |m| {
            by_table = try a.create(Marks);
            by_table.?.* = try m.dupe(a);
        }
        s.deinit(); // so agora: as de um pedido repetido sao as copias anteriores
        s.marks = arena;
        s.req.marks = marks;
        s.req.term_marks = by_table;
    }

    pub fn deinit(s: *Slot) void {
        if (s.marks) |*arena| arena.deinit();
        s.marks = null;
    }

    // Outro arquivo vai abrir, este fecha (os numeros seriam do arquivo que sai) ou o usuario pediu outra coisa (a
    // contagem volta depois, counts_due na tela): as contagens param; qualquer outro trabalho segue
    pub fn stopCounts(s: *Slot) void {
        if (s.busyWith(.counts)) s.cancel();
    }
};

// -------------------------------------------------------------------- tests

const t = std.testing;

fn setZ(buf: anytype, s: []const u8) void {
    @memcpy(buf[0..s.len], s);
    buf[s.len] = 0;
}

fn pollUntilDone(slot: *Slot) Out {
    while (true) {
        if (slot.poll()) |out| return out;
        std.Thread.yield() catch {};
    }
}

test "jobs run on a worker thread: open, select, reload, sql, export, errors" {
    var tmp = t.tmpDir(.{});
    defer tmp.cleanup();
    var buf: [256]u8 = undefined;
    const sample = try dbm.startedSample(&tmp, &buf);
    var db = sample.db;
    defer db.close();
    const path = sample.path;
    var slot: Slot = .{ .db = &db, .gpa = t.allocator, .env = .{ .io = t.io } };
    try t.expect(slot.poll() == null and slot.wait() == null);

    // open: a lista + schema e primeira pagina da tabela pedida, sem as contagens (vem no .counts, logo abaixo)
    slot.req = .{ .kind = .open, .table_name = "PEOPLE" };
    setZ(&slot.req.path, path);
    try slot.start();
    try t.expect(slot.busy() and slot.busyWith(.open) and !slot.busyWith(.sql));
    var out = pollUntilDone(&slot);
    try t.expect(!slot.busy() and slot.poll() == null);
    try t.expect(out.err == null);
    try t.expectEqual(.duckdb, out.source.?);
    try t.expectEqual(3, db.table_names.len);
    try t.expectEqual(0, out.counts.len);
    const people = out.table.?;
    try t.expectEqualStrings("people", db.table_names[people]);
    try t.expectEqual(3, out.columns.len);
    try t.expectEqual(4, out.total);
    try t.expectEqual(4, out.data.?.rows.len);
    var schema = out.schema.?; // a UI fica com o schema (dono de `columns`) e libera o resto
    out.schema = null;
    defer schema.deinit();
    const columns = out.columns;
    out.deinit(t.allocator);

    // counts: as linhas de todas as tabelas, na ordem da lista
    slot.req = .{ .kind = .counts };
    try slot.start();
    out = slot.wait().?;
    try t.expect(out.err == null);
    try t.expectEqual(3, out.counts.len);
    try t.expectEqual(4, out.counts[people]);
    try t.expectEqual(250, out.counts[out_table(&db, "big")]);
    try t.expectEqual(0, out.counts[out_table(&db, "strict")]);
    out.deinit(t.allocator);

    // reload: busca sem acento, ordenacao desc
    slot.req = .{ .kind = .reload, .table = people, .columns = columns, .sort_col = 0, .sort_desc = true };
    setZ(&slot.req.search, "ACAO");
    try slot.start();
    out = slot.wait().?;
    try t.expect(out.err == null);
    try t.expectEqual(2, out.total);
    try t.expectEqual(2, out.data.?.rows.len);
    try t.expectEqualStrings("3", out.data.?.rows[0][0].?);
    out.deinit(t.allocator);

    // filtro de valor exato somado a busca: so o id 3 ("acao")
    slot.req.filters = &.{.{ .column = "name", .op = .exact, .value = "acao" }};
    try slot.start();
    out = slot.wait().?;
    try t.expect(out.err == null);
    try t.expectEqual(1, out.total);
    try t.expectEqualStrings("3", out.data.?.rows[0][0].?);
    out.deinit(t.allocator);
    slot.req.filters = &.{};

    // export da tabela atual com a mesma busca: so as 2 linhas que casam
    slot.req.kind = .export_;
    slot.req.export_kind = .table_csv;
    var b2: [256]u8 = undefined;
    slot.req.setDest(dbm.tmpPath(&b2, &tmp, "people.csv"));
    try slot.start();
    out = slot.wait().?;
    try t.expect(out.err == null);
    try t.expectEqual(2, out.exported);
    out.deinit(t.allocator);
    // resposta "Tabela inteira": o mesmo pedido sem a busca e sem filtros grava as 4 linhas
    slot.req.search = @splat(0);
    slot.req.filters = &.{};
    try slot.start();
    out = slot.wait().?;
    try t.expect(out.err == null);
    try t.expectEqual(4, out.exported);
    out.deinit(t.allocator);

    // busca em todas as tabelas; a tabela escolhida abre com a mesma busca e mostra a mesma contagem
    slot.req = .{ .kind = .search_all };
    setZ(&slot.req.search, "ACAO");
    try slot.start();
    out = slot.wait().?;
    try t.expect(out.err == null);
    try t.expectEqual(1, out.hits.len);
    try t.expectEqual(people, out.hits[0].table);
    try t.expectEqual(2, out.hits[0].rows); // "Ação" e "acao"
    out.deinit(t.allocator);
    slot.req = .{ .kind = .select, .table = people };
    setZ(&slot.req.search, "acao");
    try slot.start();
    out = slot.wait().?;
    try t.expect(out.err == null);
    try t.expectEqual(2, out.total);
    out.deinit(t.allocator);
    // colunas de numero tambem, como texto (a mesma regra da aba Data): 149 so em big.n; termo em branco nao busca
    var p: exporter.Progress = .{};
    const n149 = try searchAll(&db, t.allocator, "149", &p);
    defer t.allocator.free(n149);
    try t.expect(n149.len == 1 and n149[0].rows == 1 and std.mem.eql(u8, db.table_names[n149[0].table], "big"));
    const blank = try searchAll(&db, t.allocator, "  ", &p);
    defer t.allocator.free(blank);
    try t.expectEqual(0, blank.len);

    // select de outra tabela: as primeiras 100 linhas (padrao); a lista Linhas pede 500 ou 1000 (aqui o total, 250)
    const big = out_table(&db, "big");
    slot.req = .{ .kind = .select, .table = big };
    try slot.start();
    out = pollUntilDone(&slot);
    try t.expect(out.err == null);
    try t.expectEqual(250, out.total);
    try t.expectEqual(100, out.data.?.rows.len);
    var big_schema = out.schema.?;
    out.schema = null;
    defer big_schema.deinit();
    const big_cols = out.columns;
    out.deinit(t.allocator);
    for (query.row_limits) |limit| {
        slot.req = .{ .kind = .reload, .table = big, .columns = big_cols, .limit = limit };
        try slot.start();
        out = slot.wait().?;
        try t.expect(out.err == null);
        try t.expectEqual(250, out.total);
        try t.expectEqual(@min(limit, 250), out.data.?.rows.len);
        out.deinit(t.allocator);
    }
    try t.expectEqualSlices(u32, &.{ 50, 100, 500, 1000 }, &query.row_limits); // 1.5.4 (dono 15/12): 50 e Ajustar a janela

    // sql livre e erro de sql (a mensagem fica no Db)
    slot.req = .{ .kind = .sql };
    setZ(&slot.req.sql, "SELECT COUNT(*) AS n FROM big");
    try slot.start();
    out = slot.wait().?;
    try t.expectEqualStrings("250", out.result.?.rows[0][0].?);
    out.deinit(t.allocator);
    // 1.5.4 (dono 15/12): o resultado obedece Linhas, como nas outras 3 (eram ate 10.000 linhas): "50+ linhas"
    slot.req.limit = 50;
    setZ(&slot.req.sql, "SELECT * FROM big");
    try slot.start();
    out = slot.wait().?;
    try t.expect(out.result.?.rows.len == 50 and out.result.?.truncated);
    out.deinit(t.allocator);

    setZ(&slot.req.sql, "SELEC nonsense");
    try slot.start();
    out = slot.wait().?;
    try t.expectEqual(error.DuckDb, out.err.?);
    try t.expect(out.result == null and db.lastError().len > 0);
    out.deinit(t.allocator);

    // a aba SQL so le: o comando que escreve e recusado antes de rodar
    setZ(&slot.req.sql, "CREATE TABLE memory.main.x AS SELECT 1 AS a");
    try slot.start();
    out = slot.wait().?;
    try t.expectEqual(error.SqlReadOnly, out.err.?);
    try t.expect(out.result == null);
    out.deinit(t.allocator);

    // 1.5.1 (auditoria): exportar o resultado SQL roda o SQL de novo; o PIVOT (MULTI) na transacao so de leitura
    // desfeita, como na aba SQL e nas outras 3: um CREATE TEMP ... AS PIVOT nao fica na conexao
    var b_pv: [256]u8 = undefined;
    for ([_][]const u8{ "PIVOT people ON name USING count(*)", "CREATE TEMP TABLE pv AS PIVOT people ON name USING count(*)" }, 0..) |sql, i| {
        slot.req = .{ .kind = .export_, .export_kind = .result_csv };
        setZ(&slot.req.sql, sql);
        slot.req.setDest(dbm.tmpPath(&b_pv, &tmp, "pivot.csv"));
        try slot.start();
        out = slot.wait().?;
        if (i == 0) try t.expect(out.err == null and out.exported == 4);
        out.deinit(t.allocator);
    }
    try t.expectError(error.DuckDb, db.exec("SELECT * FROM temp.main.pv"));

    slot.req = .{ .kind = .select, .table = 99 };
    try slot.start();
    out = slot.wait().?;
    try t.expectEqual(error.TableNotFound, out.err.?);
    out.deinit(t.allocator);

    // arquivo que nao e banco: erro, sem quebrar; uma pasta e "nao encontrado", como o Python (ZI-A10)
    var b9: [256]u8 = undefined;
    var b10: [256]u8 = undefined;
    const txt = dbm.tmpPath(&b9, &tmp, "nada.txt");
    try std.Io.Dir.cwd().writeFile(t.io, .{ .sub_path = txt, .data = "x" });
    for ([_][]const u8{ txt, dbm.tmpPath(&b10, &tmp, "") }, [_]anyerror{ error.UnsupportedExtension, error.FileNotFound }) |file, want| {
        slot.req = .{ .kind = .open };
        setZ(&slot.req.path, file);
        try slot.start();
        out = slot.wait().?;
        try t.expectEqual(want, out.err.?);
        out.deinit(t.allocator);
    }

    // banco que nao existe (item 14): error.FileNotFound, que a tela mostra como "Arquivo nao encontrado: <caminho>",
    // nunca o texto do sistema ou do motor
    for ([_][]const u8{ "nao_existe.duckdb", "nao_existe.sqlite", "nao_existe.accdb" }) |missing| {
        slot.req = .{ .kind = .open };
        setZ(&slot.req.path, missing);
        try slot.start();
        out = slot.wait().?;
        try t.expectEqual(error.FileNotFound, out.err.?);
        out.deinit(t.allocator);
    }
}

test "cancel interrupts a long query and the next job still works" {
    var db = dbm.Db.init(t.allocator);
    defer db.close();
    try db.start();
    var slot: Slot = .{ .db = &db, .gpa = t.allocator, .env = .{ .io = t.io }, .req = .{ .kind = .sql } };
    setZ(&slot.req.sql, "SELECT COUNT(*) FROM range(100000000000) a, range(100000) b");
    try slot.start();
    // o interrupt so pega depois que a consulta comecou: repete ate o trabalho terminar
    var out = while (true) {
        slot.cancel();
        if (slot.poll()) |o| break o;
        std.Thread.yield() catch {};
    };
    try t.expectEqual(error.Canceled, out.err.?);
    try t.expect(std.ascii.findIgnoreCase(db.lastError(), "interrupt") != null); // o DuckDB parou mesmo
    out.deinit(t.allocator);

    // um interrupt que chega sem consulta rodando nao pode derrubar o proximo trabalho
    db.interrupt();
    setZ(&slot.req.sql, "SELECT 42");
    try slot.start();
    out = slot.wait().?;
    defer out.deinit(t.allocator);
    try t.expect(out.err == null);
    try t.expectEqualStrings("42", out.result.?.rows[0][0].?);
}

test "1.5.1: Cancel while a SQLite or DuckDB file opens stops the opening before the first table loads" {
    var tmp = t.tmpDir(.{});
    defer tmp.cleanup();
    var buf: [256]u8 = undefined;
    const sample = try dbm.startedSample(&tmp, &buf);
    var db = sample.db;
    defer db.close();
    const path = sample.path;
    var req: Req = .{ .kind = .open };
    setZ(&req.path, path);
    // o Cancelar chegou durante o ATTACH (o interrupt do DuckDB so para uma consulta que esta rodando)
    var p: exporter.Progress = .{};
    p.cancel.store(true, .monotonic);
    var out = run(&db, t.allocator, .{ .io = t.io }, &req, &p);
    defer out.deinit(t.allocator);
    try t.expectEqual(@as(?anyerror, error.Canceled), out.err);
    try t.expect(out.data == null);
    // nada fica aberto (o arquivo anterior ja tinha sido fechado: fechar antes de abrir)
    try t.expect(!db.isOpen());
}

test "1.5.1 (audit): Cancel at the very end of an Access opening also deletes the converted SQLite" {
    var tmp = t.tmpDir(.{});
    defer tmp.cleanup();
    var buf: [256]u8 = undefined;
    const path = dbm.tmpPath(&buf, &tmp, "converted.duckdb");
    try dbm.makeSample(path);
    var db = dbm.testDb();
    defer db.close();
    try db.openReadOnly(path); // o convertido, aberto como access.open o deixa
    var out: Out = .{ .kind = .open };
    @memcpy(out.converted.buf[0..path.len], path);
    out.converted.len = path.len;
    dropOpened(&db, t.io, &out);
    // nada aberto e nada para a tela guardar (antes o Sair perguntava por um arquivo que nao estava aberto)
    try t.expect(!db.isOpen());
    try t.expectEqual(0, out.converted.len);
    try t.expectError(error.FileNotFound, std.Io.Dir.cwd().access(t.io, path, .{}));
}

test "1.5.1 (audit): a path that does not exist leaves the open file as it was (the screen keeps it)" {
    var tmp = t.tmpDir(.{});
    defer tmp.cleanup();
    var buf: [256]u8 = undefined;
    const path = dbm.tmpPath(&buf, &tmp, "open.duckdb");
    try dbm.makeSample(path);
    var db = dbm.testDb();
    defer db.close();
    try db.start();
    try db.openReadOnly(path);
    var bad: [256]u8 = undefined;
    for ([_][]const u8{ "nao_existe.duckdb", "open.txt" }) |name| {
        const other = dbm.tmpPath(&bad, &tmp, name);
        if (std.mem.endsWith(u8, name, ".txt")) try std.Io.Dir.cwd().writeFile(t.io, .{ .sub_path = other, .data = "x" });
        var req: Req = .{ .kind = .open };
        setZ(&req.path, other);
        var p: exporter.Progress = .{};
        var out = run(&db, t.allocator, .{ .io = t.io }, &req, &p);
        defer out.deinit(t.allocator);
        try t.expect(out.err != null);
        try t.expect(keptPrevious(&out, &db));
        try t.expectEqual(3, db.table_names.len); // o anterior, inteiro
    }
}

test "review 16/12: an open canceled after the open file left attaches that file again (another file and F5)" {
    var tmp = t.tmpDir(.{});
    defer tmp.cleanup();
    var buf: [256]u8 = undefined;
    const path = dbm.tmpPath(&buf, &tmp, "open.duckdb");
    try dbm.makeSample(path);
    var other_buf: [256]u8 = undefined;
    const other = dbm.tmpPath(&other_buf, &tmp, "other.duckdb");
    try dbm.makeSample(other);
    var db = dbm.testDb();
    defer db.close();
    try db.start();
    try db.openReadOnly(path);
    for ([_][]const u8{ other, path }) |next| {
        var req: Req = .{ .kind = .open };
        setZ(&req.path, next);
        // o Cancelar no fim da abertura: o novo ja se anexou e o aberto ja tinha saido (db.attachAs)
        var p: exporter.Progress = .{};
        p.cancel.store(true, .monotonic);
        var out = run(&db, t.allocator, .{ .io = t.io }, &req, &p);
        defer out.deinit(t.allocator);
        try t.expectEqual(@as(?anyerror, error.Canceled), out.err);
        try t.expect(out.reattached and keptPrevious(&out, &db));
        var got: [256]u8 = undefined;
        try t.expect(std.mem.endsWith(u8, db.sourcePath(&got).?, "open.duckdb")); // o anterior (o DuckDB guarda o caminho dele)
        try t.expectEqual(3, db.table_names.len);
    }
}

test "1.5.11: Cancel while the first table of a file loads gives the file open before back" {
    var tmp = t.tmpDir(.{});
    defer tmp.cleanup();
    var b1: [256]u8 = undefined;
    const path = dbm.tmpPath(&b1, &tmp, "open.duckdb");
    try dbm.makeSample(path);
    var b2: [256]u8 = undefined;
    const slow = dbm.tmpPath(&b2, &tmp, "slow.duckdb");
    {
        // a 1a da lista levaria horas para contar
        var w = dbm.Db.init(t.allocator);
        defer w.close();
        try w.open(slow, false);
        try w.exec("CREATE VIEW a_slow AS SELECT range AS n FROM range(1000000000000) WHERE hash(range) % 7 = 3");
    }
    var db = dbm.testDb();
    defer db.close();
    try db.start();
    try db.openReadOnly(path);
    var slot: Slot = .{ .db = &db, .gpa = t.allocator, .env = .{ .io = t.io }, .req = .{ .kind = .open } };
    setZ(&slot.req.path, slow);
    try slot.start();
    const t0 = stamp();
    var out = while (true) {
        if (since(t0) > 700) slot.cancel(); // o ATTACH ja passou: a contagem da 1a tabela esta rodando
        if (slot.poll()) |o| break o;
        try std.Thread.yield();
    };
    defer out.deinit(t.allocator);
    try t.expectEqual(@as(?anyerror, error.Canceled), out.err);
    try t.expect(out.reattached and keptPrevious(&out, &db));
    var got: [256]u8 = undefined;
    try t.expect(std.mem.endsWith(u8, db.sourcePath(&got).?, "open.duckdb"));
}

test "1.5.11: a file whose first view does not run opens on the first table that does" {
    var tmp = t.tmpDir(.{});
    defer tmp.cleanup();
    var buf: [256]u8 = undefined;
    const path = dbm.tmpPath(&buf, &tmp, "view.sqlite");
    var db = dbm.testDb();
    defer db.close();
    try dbm.sqliteFile(&db, path, &.{ "CREATE TABLE gone (id INTEGER)", "CREATE VIEW a_broken AS SELECT * FROM gone", "DROP TABLE gone", "CREATE TABLE good (id INTEGER)", "INSERT INTO good VALUES (1)" }, &.{});
    var req: Req = .{ .kind = .open };
    setZ(&req.path, path);
    var p: exporter.Progress = .{};
    var out = run(&db, t.allocator, .{ .io = t.io }, &req, &p);
    defer out.deinit(t.allocator);
    try t.expectEqual(null, out.err);
    try t.expectEqualStrings("a_broken", db.table_names[0]);
    try t.expectEqualStrings("good", db.table_names[out.table.?]);
    try t.expectEqual(1, out.data.?.rows.len);
}

fn stamp() std.Io.Timestamp {
    return std.Io.Timestamp.now(t.io, .awake);
}

fn since(t0: std.Io.Timestamp) i64 {
    return t0.durationTo(stamp()).toMilliseconds();
}

// O trabalho termina em ate `ms`; passou do prazo: cancela e devolve null (o teste falha em vez de travar)
fn waitAtMost(slot: *Slot, ms: i64) !?Out {
    const t0 = stamp();
    while (since(t0) < ms) {
        if (slot.poll()) |o| return o;
        try std.Thread.yield();
    }
    slot.cancel();
    var late = slot.wait().?;
    late.deinit(t.allocator);
    return null;
}

test "open shows the list and the first table before the row counts; another file opening stops the counts" {
    var tmp = t.tmpDir(.{});
    defer tmp.cleanup();
    var b1: [256]u8 = undefined;
    const slow = dbm.tmpPath(&b1, &tmp, "slow.duckdb");
    var b2: [256]u8 = undefined;
    const other = dbm.tmpPath(&b2, &tmp, "other.duckdb");
    try dbm.makeSample(other);
    {
        // contador lento: contar a view "slow" levaria horas (10^12 linhas filtradas)
        var w = dbm.Db.init(t.allocator);
        defer w.close();
        try w.open(slow, false);
        try w.exec("CREATE TABLE a AS SELECT range AS n FROM range(7)");
        try w.exec("CREATE VIEW slow AS SELECT range AS n FROM range(1000000000000) WHERE hash(range) % 7 = 3");
    }
    var db = dbm.testDb();
    defer db.close();
    try db.start();
    var slot: Slot = .{ .db = &db, .gpa = t.allocator, .env = .{ .io = t.io } };

    // abrir: a lista inteira e a 1a tabela com as linhas, sem contar nada
    slot.req = .{ .kind = .open };
    setZ(&slot.req.path, slow);
    try slot.start();
    var out = (try waitAtMost(&slot, 20_000)) orelse return error.OpenWaitedForTheCounts;
    try t.expect(out.err == null);
    try t.expectEqual(2, db.table_names.len);
    try t.expectEqual(0, out.counts.len);
    try t.expectEqualStrings("a", db.table_names[out.table.?]);
    try t.expectEqual(7, out.data.?.rows.len);
    out.deinit(t.allocator);

    // outro trabalho rodando: stopCounts nao o para
    slot.req = .{ .kind = .sql };
    setZ(&slot.req.sql, "SELECT COUNT(*) FROM range(300000000)");
    try slot.start();
    slot.stopCounts();
    out = slot.wait().?;
    try t.expect(out.err == null);
    try t.expectEqualStrings("300000000", out.result.?.rows[0][0].?);
    out.deinit(t.allocator);

    // as contagens rodando no contador lento; outro arquivo ou um pedido do usuario chama stopCounts e elas param logo
    slot.req = .{ .kind = .counts };
    try slot.start();
    try t.io.sleep(.fromMilliseconds(300), .awake);
    try t.expect(slot.busyWith(.counts) and !slot.done.load(.acquire)); // ainda contando "slow"
    slot.stopCounts();
    out = (try waitAtMost(&slot, 10_000)) orelse return error.CountsDidNotStop;
    try t.expectEqual(error.Canceled, out.err.?);
    out.deinit(t.allocator);

    // um pedido do usuario (.select) roda logo depois no mesmo banco e a contagem volta a rodar
    slot.req = .{ .kind = .select, .table = out_table(&db, "a") };
    try slot.start();
    out = slot.wait().?;
    try t.expect(out.err == null and out.data.?.rows.len == 7);
    out.deinit(t.allocator);
    slot.req = .{ .kind = .counts };
    try slot.start();
    try t.io.sleep(.fromMilliseconds(150), .awake);
    try t.expect(slot.busyWith(.counts));
    slot.stopCounts();
    out = (try waitAtMost(&slot, 10_000)) orelse return error.CountsDidNotStop;
    try t.expectEqual(error.Canceled, out.err.?);
    out.deinit(t.allocator);

    // o outro arquivo abre e as contagens dele sao as dele
    slot.req = .{ .kind = .open };
    setZ(&slot.req.path, other);
    try slot.start();
    out = slot.wait().?;
    try t.expect(out.err == null);
    try t.expectEqual(3, db.table_names.len);
    out.deinit(t.allocator);
    slot.req = .{ .kind = .counts };
    try slot.start();
    out = slot.wait().?;
    defer out.deinit(t.allocator);
    try t.expect(out.err == null);
    try t.expectEqual(4, out.counts[out_table(&db, "people")]);
    try t.expectEqual(250, out.counts[out_table(&db, "big")]);
    try t.expectEqual(0, out.counts[out_table(&db, "strict")]);
}

// Sessao longa: abre e reabre (DuckDB e SQLite), troca de tabela, erra SQL, pede resultado enorme,
// exporta e cancela, muitas vezes seguidas. O alocador de teste acusa qualquer vazamento no fim.
test "long session: reopen, errors, huge result, export and cancel in a loop" {
    var tmp = t.tmpDir(.{});
    defer tmp.cleanup();
    var b1: [256]u8 = undefined;
    const duck = dbm.tmpPath(&b1, &tmp, "s.duckdb");
    try dbm.makeSample(duck);
    var b2: [256]u8 = undefined;
    const lite = dbm.tmpPath(&b2, &tmp, "s.sqlite");
    var b3: [256]u8 = undefined;
    const out_path = dbm.tmpPath(&b3, &tmp, "out.xlsx");

    var db = dbm.testDb();
    defer db.close();
    try db.start();
    var slot: Slot = .{ .db = &db, .gpa = t.allocator, .env = .{ .io = t.io } };
    // o .sqlite de teste nasce de uma exportacao do .duckdb
    try db.openReadOnly(duck);
    var p: exporter.Progress = .{};
    try exporter.database(&db, t.io, .sqlite, lite, &p);

    for (0..25) |round| {
        slot.req = .{ .kind = .open };
        setZ(&slot.req.path, if (round % 2 == 0) duck else lite);
        try slot.start();
        var out = slot.wait().?;
        try t.expect(out.err == null);
        try t.expectEqual(3, db.table_names.len);
        var schema = out.schema.?;
        out.schema = null;
        const columns = out.columns;
        out.deinit(t.allocator);
        defer schema.deinit();

        const jobs = [_]struct { Kind, []const u8 }{
            .{ .sql, "SELECT nope FROM nowhere" }, // erro
            .{ .sql, "SELECT a.range FROM range(100000) a, range(100000) b" }, // 10^10 linhas: so 10.000 lidas
            .{ .sql, "PRAGMA version" }, // nao da para embrulhar: roda como veio
        };
        for (jobs) |job| {
            slot.req = .{ .kind = job[0] };
            setZ(&slot.req.sql, job[1]);
            try slot.start();
            out = slot.wait().?;
            if (out.result) |g| try t.expect(g.rows.len <= dbm.max_rows);
            out.deinit(t.allocator);
        }

        // exporta a tabela atual; a cada 3 rodadas, cancela no meio
        slot.req = .{ .kind = .export_, .export_kind = .table_xlsx, .table = out_table(&db, "big"), .columns = columns[0..0] };
        slot.req.setDest(out_path);
        try slot.start();
        if (round % 3 == 0) slot.cancel();
        out = slot.wait().?;
        if (out.err) |e| try t.expectEqual(error.Canceled, e);
        out.deinit(t.allocator);
    }
}

test "search in every table: a SQLite file finds what the DuckDB file finds" {
    var tmp = t.tmpDir(.{});
    defer tmp.cleanup();
    var b1: [256]u8 = undefined;
    const duck = dbm.tmpPath(&b1, &tmp, "g.duckdb");
    try dbm.makeSample(duck);
    var b2: [256]u8 = undefined;
    const lite = dbm.tmpPath(&b2, &tmp, "g.sqlite");
    var db = dbm.testDb();
    defer db.close();
    try db.start();
    try db.openReadOnly(duck);
    var p: exporter.Progress = .{};
    try exporter.database(&db, t.io, .sqlite, lite, &p);
    for ([_][:0]const u8{ duck, lite }) |path| {
        try db.openReadOnly(path);
        const people = out_table(&db, "people");
        // caixa e acentos dos dois lados, palavras em qualquer ordem na mesma celula; numero tambem ("10.5" so em
        // people.score)
        for ([_]struct { []const u8, u64 }{ .{ "ACAO", 2 }, .{ "ação", 2 }, .{ "zé", 1 }, .{ "uno br", 1 }, .{ "bru zz", 0 }, .{ "10.5", 1 } }) |c| {
            const hits = try searchAll(&db, t.allocator, c[0], &p);
            defer t.allocator.free(hits);
            try t.expect(hits.len <= 1);
            if (hits.len == 1) try t.expectEqual(people, hits[0].table);
            try t.expectEqual(c[1], if (hits.len == 1) hits[0].rows else 0);
        }
    }
}

// Um catalogo grande passa de 10.000 colunas: o catalogo inteiro entra na busca, nao so as max_rows primeiras linhas
test "search in every table reads the whole column catalog, beyond max_rows columns" {
    var db = dbm.testDb();
    defer db.close();
    try db.start();
    // 100 tabelas de 100 colunas = 10.000 linhas do catalogo antes de "z"
    var sql: std.ArrayList(u8) = .empty;
    defer sql.deinit(t.allocator);
    for (0..100) |i| {
        sql.clearRetainingCapacity();
        try sql.print(t.allocator, "CREATE TABLE t{d:0>3} (", .{i});
        for (0..100) |col| try sql.print(t.allocator, "{s}c{d} INTEGER", .{ if (col > 0) ", " else "", col });
        try sql.appendSlice(t.allocator, ")\x00");
        try db.exec(sql.items[0 .. sql.items.len - 1 :0]);
    }
    try db.exec("CREATE TABLE z AS SELECT 'needle' AS note");
    try db.refreshTables();
    var p: exporter.Progress = .{};
    const hits = try searchAll(&db, t.allocator, "needle", &p);
    defer t.allocator.free(hits);
    try t.expectEqual(1, hits.len);
    try t.expectEqualStrings("z", db.table_names[hits[0].table]);
    // tabela que falha na contagem: a busca devolve o erro (a UI mostra), nunca um resultado pela metade
    try db.exec("CREATE VIEW zz AS SELECT CAST(error('broken view') AS VARCHAR) AS s");
    try db.refreshTables();
    try t.expectError(error.DuckDb, searchAll(&db, t.allocator, "needle", &p));
    try t.expect(std.mem.indexOf(u8, db.lastError(), "broken view") != null);
}

// Ids (1a coluna) das linhas de uma grade, "3,4|2"; `top`: quantas sao as marcadas (antes da barra)
fn idsOf(buf: []u8, g: dbm.Grid, top: usize) []const u8 {
    var w: std.Io.Writer = .fixed(buf);
    for (g.rows, 0..) |r, i| {
        if (i == top and top > 0) w.writeByte('|') catch {} else if (i > 0) w.writeByte(',') catch {};
        w.writeAll(r[0] orelse "-") catch {};
    }
    return w.buffered();
}

// O exemplo do dono: busca kkk, marca 1 de 3; busca jjj, a de kkk continua no topo; marca 1 de jjj; busca hhh,
// marca 1: as 3 marcadas no topo, na ordem da tabela
fn expectMarks(db: *dbm.Db, table: []const u8) !void {
    const index = out_table(db, table);
    var out: Out = .{ .kind = .select };
    try loadTable(db, index, "acao", 100, &.{}, &out);
    defer out.deinit(t.allocator);
    const key = out.key.?;
    const cols = out.columns;
    var marks: std.ArrayList([]const u8) = .empty;
    defer marks.deinit(t.allocator);
    var keep: std.heap.ArenaAllocator = .init(t.allocator);
    defer keep.deinit();
    // a grade traz a identidade de cada linha fora das colunas
    try t.expectEqual(cols.len, out.data.?.columns.len);
    try t.expectEqual(out.data.?.rows.len, out.data.?.keys.len);
    try marks.append(t.allocator, out.data.?.keys[1]); // id 3, "acao"
    var buf: [64]u8 = undefined;
    const steps = [_]struct { []const u8, ?usize, []const u8, u64 }{
        .{ "zé", 0, "3|4", 2 }, // a marcada continua no topo; embaixo a busca sem ela; marca o Zé
        .{ "bruno", 0, "3,4|2", 3 }, // as 2 marcadas na ordem da tabela, depois a busca
        .{ "", null, "2,3,4|1", 4 }, // a 3a marcada; sem busca, o resto (ordenado por id desc)
    };
    for (steps) |s| {
        var r: Out = .{ .kind = .reload };
        defer r.deinit(t.allocator);
        try loadRows(db, .{ .table = table, .tables = db.table_names, .columns = cols, .search = s[0], .sort_column = "id", .sort_desc = true, .key = key, .with_key = true, .marks = marks.items }, false, &r);
        try t.expectEqualStrings(s[2], idsOf(&buf, r.data.?, r.marked));
        try t.expectEqual(s[3], r.total);
        // a UI guarda a identidade copiada (a grade troca a cada busca)
        if (s[1]) |i| try marks.append(t.allocator, try keep.allocator().dupe(u8, r.data.?.keys[r.marked + i])) else break;
    }
    try t.expectEqual(3, marks.items.len);
    // so as marcadas
    var only: Out = .{ .kind = .reload };
    defer only.deinit(t.allocator);
    try loadRows(db, .{ .table = table, .tables = db.table_names, .columns = cols, .search = "acao", .key = key, .with_key = true, .marks = marks.items }, true, &only);
    try t.expectEqualStrings("2,3,4", idsOf(&buf, only.data.?, 0));
    try t.expectEqual(3, only.total);
}

// A unica tabela de um arquivo exportado: o nome, as colunas, quantas linhas e os valores ("1|a; 2|b")
fn expectOneTable(path: []const u8, name: []const u8, columns: []const []const u8, rows: u64, values: []const u8) !void {
    var db = dbm.testDb();
    defer db.close();
    try db.openReadOnly(path);
    try t.expectEqual(1, db.table_names.len);
    try t.expectEqualStrings(name, db.table_names[0]);
    var g = try db.page(.{ .table = name, .tables = db.table_names, .columns = columns, .limit = 100 });
    defer g.deinit();
    try t.expectEqual(columns.len, g.columns.len);
    for (columns, g.columns) |want, got| try t.expectEqualStrings(want, got);
    try t.expectEqual(rows, g.rows.len);
    var text: std.ArrayList(u8) = .empty;
    defer text.deinit(t.allocator);
    for (g.rows, 0..) |row, r| for (row, 0..) |cell, c|
        try text.print(t.allocator, "{s}{s}", .{ if (c > 0) "|" else if (r > 0) "; " else "", cell orelse "NULL" });
    try t.expectEqualStrings(values, text.items);
}

// O resultado de um SQL nos 4 formatos: o CSV inteiro, as celulas da 2a linha do Excel e a tabela do SQLite e do DuckDB
fn expectResult(slot: *Slot, tmp: *const t.TmpDir, sql: []const u8, csv: []const u8, cells: []const u8, columns: []const []const u8, values: []const u8) !void {
    for ([_]ExportKind{ .result_csv, .result_xlsx, .result_sqlite, .result_duckdb }) |kind| {
        errdefer std.debug.print("{t} of {s}: {s}\n", .{ kind, sql, slot.db.lastError() });
        var nb: [32]u8 = undefined;
        var b: [256]u8 = undefined;
        slot.req = .{ .kind = .export_, .export_kind = kind };
        setZ(&slot.req.sql, sql);
        slot.req.setDest(dbm.tmpPath(&b, tmp, try std.fmt.bufPrint(&nb, "result{s}", .{kind.ext()})));
        try slot.start();
        var out = slot.wait().?;
        defer out.deinit(t.allocator);
        try t.expectEqual(null, out.err);
        try t.expectEqual(1, out.exported);
        switch (kind.format()) {
            .csv => {
                var cbuf: [128]u8 = undefined;
                try t.expectEqualStrings(csv, try std.Io.Dir.cwd().readFile(t.io, slot.req.destPath(), &cbuf));
            },
            .xlsx => {
                const xml = try @import("xlsx.zig").readPart(t.allocator, t.io, slot.req.destPath(), "xl/worksheets/sheet1.xml");
                defer t.allocator.free(xml);
                try t.expect(std.mem.indexOf(u8, xml, cells) != null);
            },
            .sqlite, .duckdb => try expectOneTable(slot.req.destPath(), "query", columns, 1, values),
        }
    }
}

test "export of a SQL result: the last command, as the grid shows it, in the 4 formats" {
    var tmp = t.tmpDir(.{});
    defer tmp.cleanup();
    var buf: [256]u8 = undefined;
    const sample = try dbm.startedSample(&tmp, &buf);
    var db = sample.db;
    defer db.close();
    try db.openReadOnly(sample.path);
    var slot: Slot = .{ .db = &db, .gpa = t.allocator, .env = .{ .io = t.io } };
    // um comentario depois do ";" e dois comandos: data, decimal e HUGEINT (sum) com o valor e, no Excel, com o tipo
    const last = "SELECT DATE '2026-01-02' AS d, 1.50::DECIMAL(6,2) AS v, sum(n) AS s FROM big;";
    for ([_][]const u8{ last ++ " -- nota", "SELECT 9 AS z; " ++ last }) |sql|
        try expectResult(&slot, &tmp, sql, "\xEF\xBB\xBFd,v,s\r\n2026-01-02,1.50,31125\r\n", "<c r=\"A2\" s=\"3\"><v>46024</v></c><c r=\"B2\"><v>1.50</v></c><c r=\"C2\"><v>31125</v></c>", &.{ "d", "v", "s" }, "2026-01-02|1.50|31125");
}

test "export of a PIVOT without its list of values: the names of the grid and the numbers as numbers, in the 4 formats" {
    var tmp = t.tmpDir(.{});
    defer tmp.cleanup();
    var buf: [256]u8 = undefined;
    const sample = try dbm.startedSample(&tmp, &buf);
    var db = sample.db;
    defer db.close();
    try db.openReadOnly(sample.path);
    var slot: Slot = .{ .db = &db, .gpa = t.allocator, .env = .{ .io = t.io } };
    // o preparo do DuckDB so da uma coluna, "unknown"
    try expectResult(&slot, &tmp, "PIVOT (SELECT 7 AS k, 'a' AS name, 10 AS n UNION ALL SELECT 7, 'b', 20) ON name USING sum(n)", "\xEF\xBB\xBFk,a,b\r\n7,10,20\r\n", "<c r=\"A2\"><v>7</v></c><c r=\"B2\"><v>10</v></c><c r=\"C2\"><v>20</v></c>", &.{ "k", "a", "b" }, "7|10|20");
    try t.expectError(error.DuckDb, db.exec("ROLLBACK")); // nenhuma transacao ficou aberta
    // nem os tipos que ele cria a cada leitura
    var left = try db.run("SELECT count(*) FROM duckdb_types() WHERE database_name = 'temp' AND NOT internal", &.{});
    defer left.deinit();
    try t.expectEqualStrings("0", left.rows[0][0].?);
}

// A tela marca e desmarca na hora, com o trabalho rodando; a gravacao que pergunta dos inteiros recomeca com o mesmo pedido
test "the request keeps its own copy of the marks: marking while the job runs changes neither list of it" {
    var tmp = t.tmpDir(.{});
    defer tmp.cleanup();
    var buf: [256]u8 = undefined;
    const sample = try dbm.startedSample(&tmp, &buf);
    var db = sample.db;
    defer db.close();
    try db.openReadOnly(sample.path);
    var slot: Slot = .{ .db = &db, .gpa = t.allocator, .env = .{ .io = t.io } };
    defer slot.deinit();
    var marks: Marks = try .init(t.allocator, 1);
    defer marks.deinit(t.allocator);
    for ([_][]const u8{ "1", "2" }) |key| try marks.add(t.allocator, 0, key);
    slot.req = .{ .kind = .counts, .marks = marks.of(0), .term_marks = &marks };
    for (0..2) |_| { // a 2a vez, de novo com o mesmo pedido
        try slot.start();
        try marks.toggle(t.allocator, 0, "1");
        var out = slot.wait().?;
        defer out.deinit(t.allocator);
        try t.expectEqualStrings("1", slot.req.marks[0]);
        try t.expectEqual(2, slot.req.marks.len);
        try t.expect(slot.req.term_marks.?.total() == 2 and slot.req.term_marks.?.has(0, "1"));
    }
}

test "export in SQLite and DuckDB: the table, its marked rows and the SQL result as the only table of a new file; the whole database in the 3 formats" {
    var tmp = t.tmpDir(.{});
    defer tmp.cleanup();
    var b: [3][256]u8 = undefined;
    const duck = dbm.tmpPath(&b[0], &tmp, "one.duckdb");
    const lite = dbm.tmpPath(&b[1], &tmp, "one.sqlite");
    try dbm.makeSample(duck);
    var db = dbm.testDb();
    defer db.close();
    try db.open(duck, false);
    try db.exec("CREATE TABLE query (z INTEGER)"); // o resultado do SQL nao tem as colunas da tabela deste nome
    try db.open(":memory:", false);
    try db.openReadOnly(duck);
    var p: exporter.Progress = .{};
    try exporter.database(&db, t.io, .sqlite, lite, &p);
    const sql = "SELECT 9 AS z; SELECT 1 AS a, 2 AS a, 3 AS A -- o ultimo comando";
    for ([_][:0]const u8{ duck, lite }) |path| {
        try db.openReadOnly(path);
        const people = out_table(&db, "people");
        var sel: Out = .{ .kind = .select };
        defer sel.deinit(t.allocator);
        try loadTable(&db, people, "", 10, &.{}, &sel);
        // os nomes do resultado sao os que a grade mostra
        var shown = try db.runReadOnly(sql, 10);
        defer shown.deinit();
        var names: [3][]const u8 = undefined;
        for (&names, shown.columns) |*n, c| n.* = c;
        try t.expectEqualStrings("a", names[0]);
        try t.expect(!std.ascii.eqlIgnoreCase(names[1], "a") and !std.ascii.eqlIgnoreCase(names[2], names[1]) and !std.ascii.eqlIgnoreCase(names[2], "a"));
        try t.expect(std.mem.eql(u8, names[1], "a_2") and std.mem.eql(u8, names[2], "A_3")); // como nas outras 4
        var slot: Slot = .{ .db = &db, .gpa = t.allocator, .env = .{ .io = t.io } };
        defer slot.deinit();
        for ([_]ExportKind.Format{ .sqlite, .duckdb }) |format| for ([_]ExportKind.What{ .table, .marked, .result }, [_]u64{ 2, 1, 1 }, [_][]const u8{ "1|Ação|10.5; 3|acao|3.0", "4|Zé|20.0", "1|2|3" }) |what, rows, values| {
            slot.req = .{ .kind = .export_, .export_kind = .of(what, format), .table = people, .columns = sel.columns, .key = sel.key, .marks = sel.data.?.keys[3..4] };
            if (what == .table) setZ(&slot.req.search, "acao"); // com a busca da tela: Ação e acao
            setZ(&slot.req.sql, sql);
            slot.req.setDest(dbm.tmpPath(&b[2], &tmp, if (format == .sqlite) "out.sqlite" else "out.duckdb"));
            try slot.start();
            var out = slot.wait().?;
            defer out.deinit(t.allocator);
            errdefer std.debug.print("{t} from {s}: {s}\n", .{ slot.req.export_kind, path, db.lastError() });
            try t.expect(out.err == null);
            try t.expectEqual(rows, out.exported);
            if (what == .result) try expectOneTable(slot.req.destPath(), "query", &names, 1, values) else try expectOneTable(slot.req.destPath(), "people", &.{ "id", "name", "score" }, rows, values);
        };
        // CSV e Excel: os nomes como vieram no SQL, como nas outras 4; a aba do Excel se chama query
        for ([_]ExportKind{ .result_csv, .result_xlsx }, [_][]const u8{ "out.csv", "out.xlsx" }) |kind, name| {
            slot.req = .{ .kind = .export_, .export_kind = kind };
            setZ(&slot.req.sql, "SELECT 1 AS a, 2 AS a, 3 AS A");
            slot.req.setDest(dbm.tmpPath(&b[2], &tmp, name));
            try slot.start();
            var out = slot.wait().?;
            defer out.deinit(t.allocator);
            try t.expect(out.err == null);
            if (kind == .result_csv) {
                var cbuf: [64]u8 = undefined;
                try t.expectEqualStrings("\xEF\xBB\xBFa,a,A\r\n1,2,3\r\n", try std.Io.Dir.cwd().readFile(t.io, slot.req.destPath(), &cbuf));
            } else for ([_][]const u8{ "xl/workbook.xml", "xl/worksheets/sheet1.xml" }, [_][]const u8{ "<sheet name=\"query\"", ">a</t></is></c><c r=\"C1\"" }) |part, want| {
                const xml = try @import("xlsx.zig").readPart(t.allocator, t.io, slot.req.destPath(), part);
                defer t.allocator.free(xml);
                try t.expect(std.mem.indexOf(u8, xml, want) != null);
            }
        }
        // Banco inteiro: a frase conta as tabelas nos 3 formatos
        for ([_]ExportKind{ .db_xlsx, .db_sqlite, .db_duckdb }, [_][]const u8{ "all.xlsx", "all.sqlite", "all.duckdb" }) |kind, name| {
            slot.req = .{ .kind = .export_, .export_kind = kind };
            slot.req.setDest(dbm.tmpPath(&b[2], &tmp, name));
            try slot.start();
            var out = slot.wait().?;
            defer out.deinit(t.allocator);
            try t.expect(out.err == null);
            try t.expectEqual(4, out.exported);
            try std.Io.Dir.cwd().access(t.io, slot.req.destPath(), .{});
        }
    }
}

test "marked rows (item 31): always on top in table order during other searches, only the marked, export; DuckDB, SQLite and a view" {
    var tmp = t.tmpDir(.{});
    defer tmp.cleanup();
    var b1: [256]u8 = undefined;
    const duck = dbm.tmpPath(&b1, &tmp, "m.duckdb");
    try dbm.makeSample(duck);
    var b2: [256]u8 = undefined;
    const lite = dbm.tmpPath(&b2, &tmp, "m.sqlite");
    var db = dbm.testDb();
    defer db.close();
    // view (sem rowid): a identidade e o texto da linha inteira
    try db.open(duck, false);
    try db.exec("CREATE VIEW pv AS SELECT * FROM people");
    try db.open(":memory:", false);
    try db.openReadOnly(duck);
    var p: exporter.Progress = .{};
    try exporter.database(&db, t.io, .sqlite, lite, &p);

    try expectMarks(&db, "people");
    try t.expectEqual(query.RowKey.rowid, try db.rowKey("people", &.{ "id", "name", "score" }));
    try t.expectEqual(query.RowKey.hash, try db.rowKey("pv", &.{ "id", "name", "score" }));
    try t.expectEqual(query.RowKey.hash, try db.rowKey("people", &.{ "id", "RowID" })); // coluna propria chamada rowid
    try expectMarks(&db, "pv");

    // exportar as marcadas: todas as colunas, na ordem da tabela, sem a identidade
    var sel: Out = .{ .kind = .select };
    defer sel.deinit(t.allocator);
    try loadTable(&db, out_table(&db, "people"), "", 100, &.{}, &sel);
    const keys = [_][]const u8{ sel.data.?.keys[3], sel.data.?.keys[0] };
    var b3: [256]u8 = undefined;
    const out_csv = dbm.tmpPath(&b3, &tmp, "people_marcadas.csv");
    var req: Req = .{ .kind = .export_, .export_kind = .marked_csv, .table = out_table(&db, "people"), .columns = sel.columns, .key = sel.key, .marks = &keys };
    setZ(&req.search, "nada"); // a busca da tela nao vale para as marcadas
    req.sort_col = 9; // nem a ordem, que pode ser a de outra tabela (com mais colunas)
    req.setDest(out_csv);
    try t.expectEqual(2, try exportJob(&db, t.allocator, .{ .io = t.io }, &req, &p));
    var cbuf: [256]u8 = undefined;
    try t.expectEqualStrings("\xEF\xBB\xBFid,name,score\r\n1,Ação,10.5\r\n4,Zé,20.0\r\n", try std.Io.Dir.cwd().readFile(t.io, out_csv, &cbuf));

    // a marcada fora da pesquisa conta no total da grade, mas nao nas encontradas (as que a exportacao delas grava)
    var hit: Out = .{ .kind = .select };
    defer hit.deinit(t.allocator);
    try loadTable(&db, out_table(&db, "people"), "acao", 100, &.{sel.data.?.keys[1]}, &hit);
    try t.expectEqual(3, hit.total);
    try t.expectEqual(2, hit.found);

    // o Access convertido e lido como SQLite: rowid do SQLite
    try db.openReadOnly(lite);
    try expectMarks(&db, "people");
    try t.expectEqual(query.RowKey.rowid, try db.rowKey("people", &.{ "id", "name", "score" }));
}

test "1.5.1: a SQLite table with a column named mdb2sql_id gets no keyed SELECT: the grid shows that column's own values" {
    var tmp = t.tmpDir(.{});
    defer tmp.cleanup();
    var b: [256]u8 = undefined;
    const lite = dbm.tmpPath(&b, &tmp, "u.sqlite");
    var db = dbm.testDb();
    defer db.close();
    try dbm.sqliteFile(&db, lite, &.{"CREATE TABLE u (mdb2sql_id INTEGER, price DECIMAL(10,2))"}, &.{"INSERT INTO w.main.u VALUES (5, 1.5::DOUBLE), (6, 2.25::DOUBLE)"});
    try db.openReadOnly(lite);
    var sel: Out = .{ .kind = .select };
    defer sel.deinit(t.allocator);
    try loadTable(&db, out_table(&db, "u"), "", 100, &.{}, &sel);
    var got: std.ArrayList(u8) = .empty;
    defer got.deinit(t.allocator);
    for (sel.data.?.columns) |col| try got.print(t.allocator, "{s};", .{col});
    for (sel.data.?.rows) |r| for (r) |cell| try got.print(t.allocator, " {s}", .{cell orelse "NULL"});
    try t.expectEqualStrings("mdb2sql_id;price; 5 1.50 6 2.25", got.items);
}

test "1.5.1: a SQLite table read with its declared types keeps the rowid: grid, marked rows, exports, term search" {
    var tmp = t.tmpDir(.{});
    defer tmp.cleanup();
    var b: [3][256]u8 = undefined;
    const lite = dbm.tmpPath(&b[0], &tmp, "keyed.sqlite");
    var db = dbm.testDb();
    defer db.close();
    try dbm.sqliteFile(&db, lite, &.{ "CREATE TABLE t (id INTEGER, price DECIMAL(10,2))", "INSERT INTO t VALUES (1, 1.5), (1, 1.5), (2, 2.5)" }, &.{});
    try db.openReadOnly(lite);
    try t.expectEqual(query.RowKey.rowid, try db.rowKey("t", &.{ "id", "price" }));
    // a grade: 3 linhas, cada uma com a sua identidade, so com as colunas da tabela
    var sel: Out = .{ .kind = .select };
    defer sel.deinit(t.allocator);
    try loadTable(&db, out_table(&db, "t"), "", 100, &.{}, &sel);
    const g = sel.data.?;
    try t.expectEqual(2, g.columns.len);
    try t.expectEqualStrings("id", g.columns[0]);
    try t.expectEqualStrings("price", g.columns[1]);
    for (g.keys, [_][]const u8{ "1", "2", "3" }) |k, want| try t.expectEqualStrings(want, k);
    for (g.rows, [_][]const u8{ "1.50", "1.50", "2.50" }) |r, want| try t.expectEqualStrings(want, r[1].?);
    // so a 1a linha marcada: 1 linha nas marcadas e na exportacao delas
    const marks = [_][]const u8{g.keys[0]};
    var only: Out = .{ .kind = .reload };
    defer only.deinit(t.allocator);
    try loadRows(&db, .{ .table = "t", .tables = db.table_names, .columns = sel.columns, .key = sel.key, .with_key = true, .marks = &marks }, true, &only);
    try t.expectEqual(1, only.data.?.rows.len);
    try t.expectEqualStrings("1", only.data.?.rows[0][0].?);
    try t.expectEqualStrings("1.50", only.data.?.rows[0][1].?);
    var p: exporter.Progress = .{};
    var cbuf: [256]u8 = undefined;
    var req: Req = .{ .kind = .export_, .export_kind = .marked_csv, .table = out_table(&db, "t"), .columns = sel.columns, .key = sel.key, .marks = &marks };
    req.setDest(dbm.tmpPath(&b[1], &tmp, "marcadas.csv"));
    try t.expectEqual(1, try exportJob(&db, t.allocator, .{ .io = t.io }, &req, &p));
    try t.expectEqualStrings("\xEF\xBB\xBFid,price\r\n1,1.50\r\n", try std.Io.Dir.cwd().readFile(t.io, req.destPath(), &cbuf));
    // a tabela inteira: sem a coluna da identidade, 3 linhas
    req.export_kind = .table_csv;
    req.setDest(dbm.tmpPath(&b[2], &tmp, "t.csv"));
    try t.expectEqual(3, try exportJob(&db, t.allocator, .{ .io = t.io }, &req, &p));
    try t.expectEqualStrings("\xEF\xBB\xBFid,price\r\n1,1.50\r\n1,1.50\r\n2,2.50\r\n", try std.Io.Dir.cwd().readFile(t.io, req.destPath(), &cbuf));
    // a pesquisa do termo 1.5 (valor inteiro): as 2 linhas iguais sao 2 linhas, e as achadas so tem as colunas da tabela
    var slot: Slot = .{ .db = &db, .gpa = t.allocator, .env = .{ .io = t.io } };
    var out = try searchJob(&slot, "1.5");
    try t.expect(out.err == null);
    var res = out.terms.?;
    out.terms = null;
    defer res.deinit();
    try t.expectEqual(1, res.tables.len);
    try t.expectEqual(2, res.tables[0].rows);
    try t.expectEqual(2, out.data.?.columns.len);
    try t.expectEqualStrings("id", out.data.?.columns[0]);
    try t.expectEqualStrings("price", out.data.?.columns[1]);
    try t.expectEqual(2, out.data.?.rows.len);
    out.deinit(t.allocator);
    slot.req = .{ .kind = .terms_copy, .terms_res = &res, .terms_hit = 0 };
    try slot.start();
    out = slot.wait().?;
    try t.expectEqualStrings("id\tprice\r\n1\t1.50\r\n1\t1.50", out.copied.?);
    out.deinit(t.allocator);

    // tabelas WITHOUT ROWID num arquivo sem view e sem coluna DECIMAL (o indice FTS5 cria duas): o motor aceita o rowid delas e
    // so falha ao ler as linhas; cada tabela abre, com a identidade de cada linha, e a pesquisa passa por todas
    const fts = dbm.tmpPath(&b[2], &tmp, "fts.sqlite");
    try dbm.sqliteFile(&db, fts, &.{ "CREATE TABLE notas (txt TEXT)", "INSERT INTO notas VALUES (''bomba 1''), (''x'')", "CREATE VIRTUAL TABLE busca USING fts5(txt)", "INSERT INTO busca SELECT txt FROM notas" }, &.{});
    try db.openReadOnly(fts);
    try t.expectEqual(7, db.table_names.len);
    for (db.table_names, 0..) |name, i| {
        errdefer std.debug.print("{s}: {s}\n", .{ name, db.lastError() });
        var one: Out = .{ .kind = .select };
        defer one.deinit(t.allocator);
        try loadTable(&db, i, "", 100, &.{}, &one);
        try t.expectEqual(one.total, one.data.?.keys.len);
        try t.expectEqual(if (std.mem.endsWith(u8, name, "_idx") or std.mem.endsWith(u8, name, "_config")) query.RowKey.hash else .rowid, one.key.?);
    }
    out = try searchJob(&slot, "bomba 1\nversion");
    defer out.deinit(t.allocator);
    try t.expect(out.err == null);
    // a linha 1 de notas, busca e busca_content; version, da busca_config (WITHOUT ROWID)
    try t.expectEqual(4, out.terms.?.tables.len);
    try t.expectEqual(4, out.terms.?.rows);
}

// O trabalho .terms de uma etapa so (Exato, todas as tabelas), ate o fim
fn searchJob(slot: *Slot, text: []const u8) !Out {
    const step = try terms.Step.init(t.allocator, text, .whole, .{});
    defer step.deinit(t.allocator);
    slot.req = .{ .kind = .terms, .terms_steps = &.{step}, .limit = 100 };
    try slot.start();
    return slot.wait().?;
}

test "1.5.11: SQLite values that are not of the declared type: the table opens, is searched and exported, the column as text and the others typed" {
    var tmp = t.tmpDir(.{});
    defer tmp.cleanup();
    var b: [3][256]u8 = undefined;
    const path = dbm.tmpPath(&b[0], &tmp, "misfit.sqlite");
    {
        var w = dbm.testDb();
        defer w.close();
        try w.start();
        try w.loadSqlite();
        var sb: [512]u8 = undefined;
        try w.exec(try std.fmt.bufPrintSentinel(&sb, "ATTACH '{s}' AS w (TYPE sqlite)", .{path}, 0));
        for ([_][:0]const u8{
            "CREATE TABLE a_first (id INTEGER PRIMARY KEY, n INTEGER, d DATE, r REAL, p DECIMAL(10,2), z BLOB, s TEXT)",
            "INSERT INTO a_first VALUES (1, 1.5, ''2026-12-01'', 0.1, 2.25, x''FF00'', ''one''), (2, ''abc'', ''yesterday'', 0.30000000000000004, 3, NULL, NULL), " ++
                "(3, 7, NULL, NULL, NULL, NULL, '''')",
            "CREATE TABLE b_good (n INTEGER, v TEXT)",
            "INSERT INTO b_good VALUES (10, ''abc''), (20, ''x'')",
            // so valores que a conversao do DuckDB mudaria sem erro: a fracao, a data com hora
            "CREATE TABLE d_quiet (n INTEGER, d DATE, t DATETIME, e INTEGER)",
            "INSERT INTO d_quiet VALUES (1.5, ''2026-12-01 10:30:00'', ''2026-12-01 10:30'', 7), (2, ''2026-12-02'', ''2026-12-02'', '''')",
            "CREATE VIEW c_view AS SELECT n, s FROM a_first",
        }) |sql| {
            var eb: [1024]u8 = undefined;
            try w.exec(try std.fmt.bufPrintSentinel(&eb, "SELECT * FROM sqlite_query('w', '{s}')", .{sql}, 0));
        }
    }
    var db = dbm.testDb();
    defer db.close();
    var slot: Slot = .{ .db = &db, .gpa = t.allocator, .env = .{ .io = t.io } };
    defer slot.deinit();
    const run1 = struct {
        fn run1(s: *Slot) !Out {
            try s.start();
            return s.wait().?;
        }
    }.run1;
    setZ(&slot.req.path, path);
    var open = try run1(&slot);
    defer open.deinit(t.allocator);
    try t.expectEqual(null, open.err);
    try t.expectEqual(4, db.table_names.len);
    try t.expectEqual(query.RowKey.rowid, open.key.?);
    for (open.schema.?.rows, [_][]const u8{ "BIGINT", "VARCHAR", "VARCHAR", "DOUBLE", "DECIMAL(10,2)", "BLOB", "VARCHAR" }) |r, ty| try t.expectEqualStrings(ty, r[1].?);
    var quiet = try db.run("SELECT n || '|' || d || '|' || t || '|' || e || '|' || typeof(t) FROM d_quiet ORDER BY ALL", &.{});
    defer quiet.deinit();
    try t.expectEqualStrings("1.5|2026-12-01 10:30:00|2026-12-01 10:30:00|7|TIMESTAMP", quiet.rows[0][0].?);
    try t.expectEqualStrings("2|2026-12-02|2026-12-02 00:00:00||TIMESTAMP", quiet.rows[1][0].?);
    const want = [_][7]?[]const u8{
        .{ "1", "1.5", "2026-12-01", "0.1", "2.25", "\\xFF\\x00", "one" }, .{ "2", "abc", "yesterday", "0.30000000000000004", "3.00", null, null },
        .{ "3", "7", null, null, null, null, "" },
    };
    for (open.data.?.rows, want) |r, w| for (r, w) |got, cell| if (cell) |c| try t.expectEqualStrings(c, got.?) else try t.expectEqual(null, got);

    // cancelada no meio, a leitura do arquivo recomeca na proxima vez (a tabela ficava sem abrir ate reabrir o arquivo)
    var again = dbm.testDb();
    defer again.close();
    try again.openReadOnly(path);
    try t.expectError(error.DuckDb, again.page(.{ .table = "a_first", .tables = again.table_names, .columns = &.{"n"} }));
    var cancel: std.atomic.Value(bool) = .init(true);
    try t.expectError(error.Canceled, again.fitStored(&cancel));
    cancel.store(false, .monotonic);
    try t.expect(try again.fitStored(&cancel));

    // a outra tabela continua com os tipos dela e a identidade de linha; a view tambem se le
    for ([_]usize{ 1, 2 }, [_][]const u8{ "BIGINT", "VARCHAR" }, [_]query.RowKey{ .rowid, .hash }) |table, ty, key| {
        slot.req = .{ .kind = .select, .table = table };
        var out = try run1(&slot);
        defer out.deinit(t.allocator);
        try t.expectEqual(null, out.err);
        try t.expectEqualStrings(ty, out.schema.?.rows[0][1].?);
        try t.expectEqual(key, out.key.?);
    }
    // a busca em todas as tabelas e a Pesquisa Avancada, que paravam nesta tabela
    slot.req = .{ .kind = .search_all };
    setZ(&slot.req.search, "abc");
    var all = try run1(&slot);
    defer all.deinit(t.allocator);
    try t.expectEqual(3, all.hits.len);
    const step = try terms.Step.init(t.allocator, "abc\n0.1", .whole, .{});
    defer step.deinit(t.allocator);
    slot.req = .{ .kind = .terms, .terms_steps = &.{step} };
    var found = try run1(&slot);
    defer found.deinit(t.allocator);
    try t.expectEqual(null, found.err);
    try t.expectEqual(4, found.terms.?.rows);

    // gravada em SQLite: a coluna vai como texto, as outras com o tipo declarado, e nenhum valor muda
    slot.req = .{ .kind = .export_, .export_kind = .db_sqlite };
    slot.req.setDest(dbm.tmpPath(&b[1], &tmp, "copy.sqlite"));
    var saved = try run1(&slot);
    defer saved.deinit(t.allocator);
    try t.expectEqual(null, saved.err);
    var back = dbm.testDb();
    defer back.close();
    try back.openReadOnly(slot.req.destPath());
    var g = try back.run("SELECT * FROM sqlite_query('src', 'SELECT n || ''|'' || typeof(p) || ''|'' || (r = 0.30000000000000004) || ''|'' || d FROM a_first WHERE id = 2')", &.{});
    defer g.deinit();
    try t.expectEqualStrings("abc|integer|1|yesterday", g.rows[0][0].?);

    // um erro do proprio SQL nao muda nada: o texto dele fica
    slot.req = .{ .kind = .sql };
    setZ(&slot.req.sql, "SELECT CAST('x' AS DATE)");
    var bad = try run1(&slot);
    defer bad.deinit(t.allocator);
    try t.expect(bad.err.? == error.DuckDb and std.mem.indexOf(u8, db.lastError(), "\"x\"") != null);
}

test "term search jobs (item 32): result with the first table's grid, another table's page, copy and report" {
    var tmp = t.tmpDir(.{});
    defer tmp.cleanup();
    var b1: [256]u8 = undefined;
    const path = dbm.tmpPath(&b1, &tmp, "tj.duckdb");
    try dbm.makeSample(path);
    var db = dbm.testDb();
    defer db.close();
    try db.openReadOnly(path);
    var slot: Slot = .{ .db = &db, .gpa = t.allocator, .env = .{ .io = t.io } };
    defer slot.deinit();
    var out = try searchJob(&slot, "nada\n149\nZé\nacao");
    try t.expect(out.err == null);
    var res = out.terms.?; // a UI fica com o resultado
    out.terms = null;
    defer res.deinit();
    // 149 em big.n; Zé e acao em people (valor inteiro, sem diferenciar maiusculas nem acentos: acao acha Ação; dono 16/12)
    try t.expectEqual(2, res.tables.len);
    try t.expectEqualStrings("nada", res.not_found);
    // so as colunas da tabela (item 19 d): big tem uma, n
    try t.expectEqual(1, out.data.?.columns.len);
    try t.expectEqualStrings("n", out.data.?.columns[0]);
    try t.expectEqualStrings("149", out.data.?.rows[0][0].?);
    out.deinit(t.allocator);

    slot.req = .{ .kind = .terms_page, .terms_res = &res, .terms_hit = 1, .limit = 1 };
    try slot.start();
    out = slot.wait().?;
    try t.expect(out.err == null and out.data.?.rows.len == 1);
    try t.expectEqualStrings("id", out.data.?.columns[0]);
    try t.expectEqualStrings("Zé", out.data.?.rows[0][1].?); // ordem dos termos colados
    out.deinit(t.allocator);

    slot.req.kind = .terms_copy;
    try slot.start();
    out = slot.wait().?;
    try t.expectEqualStrings("id\tname\tscore\r\n4\tZé\t20.0\r\n1\tAção\t10.5\r\n3\tacao\t3.0", out.copied.?);
    out.deinit(t.allocator);

    // mais uma etapa com uma linha marcada e so as marcadas: a marca que continua volta com o resultado, e a 1a grade e dela
    var marks: Marks = try .init(t.allocator, db.table_names.len);
    defer marks.deinit(t.allocator);
    try marks.add(t.allocator, res.tables[1].table, "0"); // people, id 1 (Ação)
    try marks.add(t.allocator, res.tables[1].table, "3"); // id 4 (Zé): sai na 2a etapa
    const step = try terms.Step.init(t.allocator, "nada\n149\nZé\nacao", .whole, .{});
    defer step.deinit(t.allocator);
    const more = try terms.Step.init(t.allocator, "ação", .contains, .{});
    defer more.deinit(t.allocator);
    slot.req = .{ .kind = .terms, .terms_steps = &.{ step, more }, .term_marks = &marks, .only_marked = true, .limit = 100 };
    try slot.start();
    out = slot.wait().?;
    try t.expect(out.err == null);
    try t.expectEqual(2, out.terms.?.rows); // Ação e acao
    try t.expectEqual(1, out.term_marks.?.total());
    try t.expectEqualStrings("0", out.term_marks.?.of(res.tables[1].table)[0]);
    try t.expectEqual(1, out.data.?.rows.len);
    try t.expectEqualStrings("Ação", out.data.?.rows[0][1].?);
    out.deinit(t.allocator);

    // relatorio em CSV: uma pasta, um arquivo por aba
    var b2: [256]u8 = undefined;
    slot.req = .{ .kind = .export_, .export_kind = .terms_csv, .terms_res = &res };
    slot.req.setDest(dbm.tmpPath(&b2, &tmp, ""));
    try slot.start();
    out = slot.wait().?;
    try t.expect(out.err == null);
    out.deinit(t.allocator);
    var b3: [300]u8 = undefined;
    var cbuf: [256]u8 = undefined;
    // um arquivo por tabela com acerto, com os titulos dela; sem Resultado Filtro
    const csv = try std.Io.Dir.cwd().readFile(t.io, try exporter.csvPath(&b3, dbm.tmpPath(&b2, &tmp, ""), "people.csv"), &cbuf);
    try t.expect(std.mem.startsWith(u8, csv, "\xEF\xBB\xBFid,name,score") and std.mem.indexOf(u8, csv, "Zé") != null);
    try t.expectError(error.FileNotFound, std.Io.Dir.cwd().access(t.io, try exporter.csvPath(&b3, dbm.tmpPath(&b2, &tmp, ""), "Resultado Filtro.csv"), .{}));
}

test "integers past 64 bits: Save and the Advanced Search report to SQLite stop to ask, and start again with the answer" {
    var tmp = t.tmpDir(.{});
    defer tmp.cleanup();
    var b: [2][256]u8 = undefined;
    const path = dbm.tmpPath(&b[0], &tmp, "wide.duckdb");
    const out_path = dbm.tmpPath(&b[1], &tmp, "wide.sqlite");
    var db = dbm.testDb();
    defer db.close();
    try db.open(path, false);
    try db.exec("CREATE TABLE w AS SELECT 'x' AS name, 18446744073709551615::UBIGINT AS u");
    try db.open(":memory:", false);
    try db.openReadOnly(path);
    var slot: Slot = .{ .db = &db, .gpa = t.allocator, .env = .{ .io = t.io } };
    var out = try searchJob(&slot, "x");
    var res = out.terms.?;
    out.terms = null;
    defer res.deinit();
    out.deinit(t.allocator);
    for ([_]ExportKind{ .db_sqlite, .terms_sqlite }) |kind| for ([_]?exporter.WideChoice{ null, .limit, .text }, [_][]const u8{ "", "9223372036854775807", "18446744073709551615" }) |choice, want| {
        slot.req = .{ .kind = .export_, .export_kind = kind, .terms_res = &res, .wide_choice = choice };
        slot.req.setDest(out_path);
        if (choice == null) tmp.dir.deleteFile(t.io, "wide.sqlite") catch {}; // o da volta anterior
        try slot.start();
        out = slot.wait().?;
        if (choice == null) {
            try t.expectEqual(@as(?anyerror, error.WideIntegers), out.err);
            try t.expectEqual(1, slot.progress.wide.columns);
            try t.expectError(error.FileNotFound, std.Io.Dir.cwd().access(t.io, out_path, .{}));
            continue;
        }
        try t.expectEqual(null, out.err);
        var check = dbm.testDb();
        defer check.close();
        try check.openReadOnly(out_path);
        var g = try check.run("SELECT u FROM w", &.{});
        defer g.deinit();
        try t.expectEqualStrings(want, g.rows[0][0].?);
    };
}

test "Export list (item 28): every table to CSV in a folder, the all-tables search to Excel, the database schema" {
    var tmp = t.tmpDir(.{});
    defer tmp.cleanup();
    var b1: [256]u8 = undefined;
    const path = dbm.tmpPath(&b1, &tmp, "e.duckdb");
    try dbm.makeSample(path);
    var db = dbm.testDb();
    defer db.close();
    try db.openReadOnly(path);
    var p: exporter.Progress = .{};
    // um CSV por tabela: <pasta>/<tabela>.csv com todas as linhas (big 250, people 4, strict 0)
    var b2: [256]u8 = undefined;
    const folder = dbm.tmpPath(&b2, &tmp, "");
    var req: Req = .{ .kind = .export_, .export_kind = .all_csv };
    req.setDest(folder);
    try t.expectEqual(254, try exportJob(&db, t.allocator, .{ .io = t.io }, &req, &p));
    var b3: [300]u8 = undefined;
    var cbuf: [256]u8 = undefined;
    try t.expectEqualStrings("\xEF\xBB\xBFid,note\r\n", try std.Io.Dir.cwd().readFile(t.io, try exporter.csvPath(&b3, folder, "strict.csv"), &cbuf));
    // busca em todas as tabelas: as linhas que ela acha, uma aba por tabela com acerto
    const hits = try searchAll(&db, t.allocator, "acao", &p);
    defer t.allocator.free(hits);
    req = .{ .kind = .export_, .export_kind = .global_xlsx, .hits = hits };
    setZ(&req.search, "acao");
    var b4: [256]u8 = undefined;
    req.setDest(dbm.tmpPath(&b4, &tmp, "e_busca.xlsx"));
    try t.expectEqual(2, try exportJob(&db, t.allocator, .{ .io = t.io }, &req, &p));
    // esquema do banco: tabela, coluna, tipo, aceita nulo (no idioma da tela), na ordem da lista de tabelas
    const sql = try query.buildDbSchemaExport(t.allocator, .{ "Tabela", "Coluna", "Tipo", "Aceita nulo" }, "Sim", "Não");
    defer t.allocator.free(sql);
    var g = try db.run(sql, &.{});
    defer g.deinit();
    try t.expectEqual(6, g.rows.len);
    try t.expectEqualStrings("Aceita nulo", g.columns[3]);
    try t.expectEqualStrings("big", g.rows[0][0].?);
    try t.expectEqualStrings("strict", g.rows[4][0].?);
    try t.expectEqualStrings("id", g.rows[4][1].?);
    try t.expectEqualStrings("INTEGER", g.rows[4][2].?);
    try t.expectEqualStrings("Não", g.rows[4][3].?);
}

test "marked rows come in table order on a big table too (several row groups read in parallel)" {
    var db = dbm.testDb();
    defer db.close();
    try db.start();
    try db.exec("CREATE TABLE big2 AS SELECT range AS id FROM range(300000)");
    try db.refreshTables();
    const marks = [_][]const u8{ "250000", "7", "120000", "299999" };
    var g = try db.page(.{ .table = "big2", .tables = db.table_names, .columns = &.{"id"}, .key = .rowid, .with_key = true, .marks = &marks, .marked = .only, .limit = 0 });
    defer g.deinit();
    var buf: [64]u8 = undefined;
    try t.expectEqualStrings("7,120000,250000,299999", idsOf(&buf, g, 0));
}

test "item 18 a: the Data search in All tables (the default scope) finds the owner's term in DB3 (optional)" {
    const path = t.environ.getAlloc(t.allocator, "MDB2SQL_TEST_TERMS_DB") catch return error.SkipZigTest;
    defer t.allocator.free(path);
    const term = t.environ.getAlloc(t.allocator, "MDB2SQL_TEST_TERMS_QUERY") catch return error.SkipZigTest;
    defer t.allocator.free(term);
    const t1 = t.environ.getAlloc(t.allocator, "MDB2SQL_TEST_TERMS_T1") catch return error.SkipZigTest;
    defer t.allocator.free(t1);
    const t2 = t.environ.getAlloc(t.allocator, "MDB2SQL_TEST_TERMS_T2") catch return error.SkipZigTest;
    defer t.allocator.free(t2);
    const want_s = t.environ.getAlloc(t.allocator, "MDB2SQL_TEST_TERMS_HITS") catch return error.SkipZigTest;
    defer t.allocator.free(want_s);
    const want = try std.fmt.parseInt(u64, want_s, 10);
    var db = dbm.testDb();
    defer db.close();
    try db.openReadOnly(path);
    var p: exporter.Progress = .{};
    const hits = try searchAll(&db, t.allocator, term, &p);
    defer t.allocator.free(hits);
    var count1: u64 = 0;
    var count2: u64 = 0;
    for (hits) |h| {
        std.debug.print("search all: {s} {d}\n", .{ db.table_names[h.table], h.rows });
        if (std.mem.eql(u8, db.table_names[h.table], t1)) count1 = h.rows;
        if (std.mem.eql(u8, db.table_names[h.table], t2)) count2 = h.rows;
    }
    try t.expectEqual(want, count1);
    try t.expectEqual(want, count2);
}

test "item 13 h: pages of the Data tab: 2,500 rows in pages of 1000, the last one incomplete; marked rows on top of every page" {
    var db = dbm.testDb();
    defer db.close();
    try db.start();
    try db.exec("CREATE TABLE pg AS SELECT range AS id FROM range(2500)");
    try db.refreshTables();
    const cols = [_][]const u8{"id"};
    const spec: query.Spec = .{ .table = "pg", .tables = db.table_names, .columns = &cols, .key = .rowid, .with_key = true, .limit = 1000 };
    // pagina 3: as linhas 2001 a 2500 (500), de 2500
    var last: Out = .{ .kind = .reload };
    defer last.deinit(t.allocator);
    var s3 = spec;
    s3.offset = 2000;
    try loadRows(&db, s3, false, &last);
    try t.expectEqual(2500, last.total);
    try t.expectEqual(500, last.data.?.rows.len);
    try t.expectEqualStrings("2000", last.data.?.rows[0][0].?);
    try t.expectEqualStrings("2499", last.data.?.rows[499][0].?);
    // 2 marcadas no topo; a pagina 2 e das outras 2498 linhas, em ordem decrescente: 1498 ... 499
    const marks = [_][]const u8{ "1500", "5" };
    var mid: Out = .{ .kind = .reload };
    defer mid.deinit(t.allocator);
    var s2 = spec;
    s2.offset = 1000;
    s2.sort_column = "id";
    s2.sort_desc = true;
    s2.marks = &marks;
    try loadRows(&db, s2, false, &mid);
    try t.expectEqual(2, mid.marked);
    try t.expectEqual(2500, mid.total);
    try t.expectEqual(2 + 1000, mid.data.?.rows.len);
    try t.expectEqualStrings("5", mid.data.?.rows[0][0].?);
    try t.expectEqualStrings("1500", mid.data.?.rows[1][0].?);
    try t.expectEqualStrings("1498", mid.data.?.rows[2][0].?);
    try t.expectEqualStrings("499", mid.data.?.rows[1001][0].?);
}

test "identical rows of a table without rowid are one row for the marks" {
    var db = dbm.testDb();
    defer db.close();
    try db.start();
    try db.exec("CREATE TABLE twins AS SELECT * FROM (VALUES (1, 'x'), (1, 'x'), (2, 'y')) v(id, s)");
    try db.exec("CREATE VIEW tv AS SELECT * FROM twins");
    try db.refreshTables();
    const cols = [_][]const u8{ "id", "s" };
    var g = try db.page(.{ .table = "tv", .tables = db.table_names, .columns = &cols, .key = .hash, .with_key = true });
    defer g.deinit();
    try t.expectEqualStrings(g.keys[0], g.keys[1]);
    const marks = [_][]const u8{g.keys[0]};
    try t.expectEqual(2, try db.count(.{ .table = "tv", .tables = db.table_names, .columns = &cols, .key = .hash, .marks = &marks, .marked = .only }));
    try t.expectEqual(1, try db.count(.{ .table = "tv", .tables = db.table_names, .columns = &cols, .key = .hash, .marks = &marks, .marked = .without }));
}

fn out_table(db: *dbm.Db, name: []const u8) usize {
    for (db.table_names, 0..) |n, i| if (std.mem.eql(u8, n, name)) return i;
    return 0;
}

// Protocolo de tempo da abertura (onda 2 da 1.4.1): MDB2SQL_PERF_OPEN=<arquivo>[;<arquivo>...] (COPIAS dos bancos).
// Os trabalhos do programa na ordem da UI, 3 vezes por arquivo, mediana em segundos: a = so o passo que faz a lista
// (openReadOnly ou access.open, o que o .open chama primeiro); b = o .open (a lista e a 1a tabela chegam juntas na
// tela); c = b + o .counts (a coluna Linhas). Sem o trabalho .counts (codigo anterior), c = b.
test "open timing protocol: list, first table, row counts (optional)" {
    const env = t.environ.getAlloc(t.allocator, "MDB2SQL_PERF_OPEN") catch return error.SkipZigTest;
    defer t.allocator.free(env);
    const opts: access.Options = .{ .tools_dir = "mdbtools", .temp_dirs = &.{".zig-cache/tmp"} };
    var it = std.mem.splitScalar(u8, env, ';');
    while (it.next()) |path| {
        var ms: [3][3]i64 = undefined; // a, b, c de cada execucao
        var tables: usize = 0;
        var rows: u64 = 0;
        for (0..3) |rep| {
            {
                var db = dbm.testDb();
                defer db.close();
                try db.start();
                var p: exporter.Progress = .{};
                var conv: access.TempPath = .{};
                defer access.deleteQuiet(t.io, conv.slice());
                const t0 = stamp();
                if (try query.sourceKind(path) == .access) _ = try access.open(&db, t.io, path, opts, &p, &conv) else try db.openReadOnly(path);
                ms[rep][0] = since(t0);
                db.closeSource();
            }
            var db = dbm.testDb();
            defer db.close();
            try db.start();
            var slot: Slot = .{ .db = &db, .gpa = t.allocator, .env = .{ .io = t.io, .access = opts } };
            slot.req = .{ .kind = .open };
            setZ(&slot.req.path, path);
            const t0 = stamp();
            try slot.start();
            var out = slot.wait().?;
            ms[rep][1] = since(t0);
            defer {
                db.closeSource();
                access.deleteQuiet(t.io, out.converted.slice());
            }
            if (out.err) |e| {
                std.debug.print("{s}: {s}\n", .{ path, db.lastError() });
                out.deinit(t.allocator);
                return e;
            }
            const counts = out.counts;
            out.counts = &.{};
            defer t.allocator.free(counts);
            out.deinit(t.allocator);
            var later: Out = .{ .kind = .open };
            defer later.deinit(t.allocator);
            if (comptime @hasField(Kind, "counts")) {
                slot.req = .{ .kind = @field(Kind, "counts") };
                try slot.start();
                later = slot.wait().?;
                if (later.err) |e| return e;
            }
            ms[rep][2] = since(t0);
            tables = db.table_names.len;
            rows = 0;
            for (if (later.counts.len > 0) later.counts else counts) |n| rows += n;
        }
        var med: [3]f64 = undefined;
        for (&med, 0..) |*m, k| {
            var col = [3]i64{ ms[0][k], ms[1][k], ms[2][k] };
            std.mem.sort(i64, &col, {}, std.sort.asc(i64));
            m.* = @as(f64, @floatFromInt(col[1])) / 1000.0;
        }
        std.debug.print("perf {s}: {d} tables, {d} rows; median of 3 (s): a {d:.2}, b {d:.2}, c {d:.2}; ms a/b/c per run: {any}\n", .{ std.fs.path.basename(path), tables, rows, med[0], med[1], med[2], ms });
    }
}
