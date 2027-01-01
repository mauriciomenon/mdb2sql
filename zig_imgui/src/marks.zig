// Linhas marcadas por tabela, sem tela nem banco: a aba Dados e a Pesquisa Avancada tem cada uma a sua (Marks)
// !T: Marked rows per table: each row by its identity (query.RowKey: the rowid, or the md5 of the whole row in a view)

const std = @import("std");
const Allocator = std.mem.Allocator;

pub const Marks = struct {
    tables: []Keys = &.{}, // pelo indice em db.table_names; as identidades sao do gpa

    const Keys = std.StringArrayHashMapUnmanaged(void);

    pub fn init(gpa: Allocator, tables: usize) Allocator.Error!Marks {
        const m: Marks = .{ .tables = try gpa.alloc(Keys, tables) };
        @memset(m.tables, .empty);
        return m;
    }

    pub fn deinit(m: *Marks, gpa: Allocator) void {
        for (0..m.tables.len) |i| {
            m.clear(gpa, i);
            m.tables[i].deinit(gpa);
        }
        gpa.free(m.tables);
        m.* = .{};
    }

    pub fn dupe(m: *const Marks, gpa: Allocator) Allocator.Error!Marks {
        var own = try init(gpa, m.tables.len);
        errdefer own.deinit(gpa);
        for (m.tables, 0..) |keys, i| for (keys.keys()) |k| try own.add(gpa, i, k);
        return own;
    }

    pub fn of(m: *const Marks, table: ?usize) []const []const u8 {
        const i = table orelse return &.{};
        return if (i < m.tables.len) m.tables[i].keys() else &.{};
    }

    pub fn has(m: *const Marks, table: usize, key: []const u8) bool {
        return table < m.tables.len and m.tables[table].contains(key);
    }

    pub fn add(m: *Marks, gpa: Allocator, table: usize, key: []const u8) Allocator.Error!void {
        if (table >= m.tables.len or m.has(table, key)) return;
        const own = try gpa.dupe(u8, key);
        errdefer gpa.free(own);
        try m.tables[table].put(gpa, own, {});
    }

    // Marca a linha ou, marcada, desmarca
    pub fn toggle(m: *Marks, gpa: Allocator, table: usize, key: []const u8) Allocator.Error!void {
        if (table < m.tables.len) if (m.tables[table].fetchSwapRemove(key)) |old| return gpa.free(old.key);
        try m.add(gpa, table, key);
    }

    // Desmarca todas as linhas da tabela
    pub fn clear(m: *Marks, gpa: Allocator, table: usize) void {
        if (table >= m.tables.len) return;
        for (m.tables[table].keys()) |k| gpa.free(k);
        m.tables[table].clearRetainingCapacity();
    }

    // Quantas linhas marcadas em todas as tabelas
    pub fn total(m: *const Marks) usize {
        var n: usize = 0;
        for (m.tables) |keys| n += keys.count();
        return n;
    }
};

const t = std.testing;

test "marked rows: each table keeps its own, a second mark takes the row out, unmark all and the total" {
    var m = try Marks.init(t.allocator, 3);
    defer m.deinit(t.allocator);
    for ([_]usize{ 0, 2, 2, 0 }, [_][]const u8{ "7", "7", "9", "8" }) |table, key| try m.toggle(t.allocator, table, key);
    try t.expect(m.has(0, "7") and m.has(2, "7") and !m.has(1, "7"));
    try t.expectEqual(4, m.total());
    try m.toggle(t.allocator, 0, "7");
    try t.expect(!m.has(0, "7") and m.has(2, "7"));
    try t.expectEqualStrings("8", m.of(0)[0]);
    m.clear(t.allocator, 2);
    try t.expect(m.of(2).len == 0 and m.total() == 1);
    // sem tabela escolhida ou com um indice de outro arquivo: nenhuma, sem erro
    try m.toggle(t.allocator, 9, "x");
    try t.expect(m.of(null).len == 0 and m.of(9).len == 0 and !m.has(9, "x"));
}
