// Ferramenta de build do executavel unico (launcher.zig):
//   pack <entrada> <saida.gz>                                    comprime um arquivo em gzip, para ir embutido
//   pack --hash <saida.txt> <nome> <arquivo.gz> [<nome> <arquivo.gz>...]   o nome da pasta de extracao (16 hex)
const std = @import("std");
const flate = std.compress.flate;

pub fn main(init: std.process.Init) !void {
    const arena = init.arena.allocator();
    const args = try init.minimal.args.toSlice(arena);
    const io = init.io;
    if (args.len >= 3 and std.mem.eql(u8, args[1], "--hash")) {
        if (args.len % 2 == 0) return error.Usage; // pares nome + arquivo
        var h: std.hash.Wyhash = .init(0);
        var i: usize = 3;
        while (i < args.len) : (i += 2) hashFile(&h, args[i], try std.Io.Dir.cwd().readFileAlloc(io, args[i + 1], arena, .unlimited));
        var buf: [16]u8 = undefined;
        return std.Io.Dir.cwd().writeFile(io, .{ .sub_path = args[2], .data = hashText(&buf, h.final()) });
    }
    if (args.len != 3) return error.Usage;
    const in = try std.Io.Dir.cwd().openFile(io, args[1], .{});
    defer in.close(io);
    var rbuf: [64 * 1024]u8 = undefined;
    var reader = in.reader(io, &rbuf);
    const out = try std.Io.Dir.cwd().createFile(io, args[2], .{});
    defer out.close(io);
    var wbuf: [64 * 1024]u8 = undefined;
    var writer = out.writer(io, &wbuf);
    try pack(&reader.interface, &writer.interface);
    try writer.end();
}

pub fn pack(r: *std.Io.Reader, w: *std.Io.Writer) !void {
    var window: [flate.max_window_len]u8 = undefined;
    var comp = try flate.Compress.init(w, &window, .gzip, .level_6);
    _ = try r.streamRemaining(&comp.writer);
    try comp.finish();
}

// !T: Name of the single exe's extraction folder: Wyhash of every packed file's name and compressed bytes, computed
// once here at build time (the launcher used to hash its 37 MB payload on every start). Any change in a file gives
// another folder, so a new build with the same version never reuses old files.
pub fn hashFile(h: *std.hash.Wyhash, name: []const u8, data: []const u8) void {
    h.update(name);
    h.update(data);
}

pub fn hashText(buf: *[16]u8, hash: u64) []const u8 {
    return std.fmt.bufPrint(buf, "{x:0>16}", .{hash}) catch unreachable;
}

test "gzip round trip (the launcher unpacks with std.compress.flate.Decompress)" {
    const data = comptime blk: {
        @setEvalBranchQuota(20000);
        var d: []const u8 = "";
        for (0..5000) |_| d = d ++ "MDB2SQL ";
        break :blk d ++ "fim";
    };
    var in: std.Io.Reader = .fixed(data);
    var packed_buf: [8192]u8 = undefined;
    var w: std.Io.Writer = .fixed(&packed_buf);
    try pack(&in, &w);
    try std.testing.expect(w.buffered().len < data.len / 10);
    var src: std.Io.Reader = .fixed(w.buffered());
    var dbuf: [flate.max_window_len]u8 = undefined;
    var d: flate.Decompress = .init(&src, .gzip, &dbuf);
    const back = try d.reader.allocRemaining(std.testing.allocator, .unlimited);
    defer std.testing.allocator.free(back);
    try std.testing.expectEqualStrings(data, back);
}

test "extraction folder hash: 16 hex digits, another folder for any changed byte or name" {
    const files = [_][2][]const u8{ .{ "mdb2sql-zig.exe", "exe bytes" }, .{ "duckdb.dll", "dll bytes" } };
    var hashes: [4]u64 = undefined;
    for (&hashes, 0..) |*out, variant| {
        var h: std.hash.Wyhash = .init(0);
        for (files, 0..) |f, i| hashFile(&h, if (variant == 1 and i == 1) "duckdb2.dll" else f[0], if (variant == 2 and i == 0) "exe bytez" else f[1]);
        if (variant == 3) hashFile(&h, "mdbtools\\COPYING", ""); // um arquivo a mais, mesmo vazio
        out.* = h.final();
    }
    for (hashes[1..]) |other| try std.testing.expect(other != hashes[0]);
    var buf: [16]u8 = undefined;
    const text = hashText(&buf, hashes[0]);
    try std.testing.expectEqual(16, text.len);
    for (text) |ch| try std.testing.expect(std.ascii.isHex(ch) and !std.ascii.isUpper(ch));
    try std.testing.expectEqualStrings("000000000000002a", hashText(&buf, 42));
}
