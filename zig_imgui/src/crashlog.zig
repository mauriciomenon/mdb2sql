// Queda do programa: o motivo e a pilha num arquivo, porque o exe do Windows nao tem console e o stderr se perde (uma
// captura saiu com codigo 3 em 12 s, sem caixa e sem evento do Windows). main.zig chama panicked no panico do Zig e
// faulted no tratador de falha de memoria do Zig (vectored exception handler no Windows, sinal no Linux), que pega
// tambem o acesso invalido em codigo nativo (DuckDB, sqlite_scanner). Depois disso o programa segue o caminho padrao
// do Zig (caixa do panico, saida 3). Arquivo: zig-imgui-crash-<data>_<hora>.log na pasta do zig-imgui.ini.
// !T: A crash writes its reason and stack to zig-imgui-crash-<date>_<time>.log next to zig-imgui.ini

const std = @import("std");
const Io = std.Io;
const options = @import("build_options");
const about = @import("about.zig");
const log = @import("log.zig");

var dir_buf: [4096]u8 = undefined;
var dir_len: usize = 0;
var recorded: std.atomic.Value(bool) = .init(false);

// A pasta do zig-imgui.ini, copiada (o caminho do run() e da arena); sem ela nada e gravado
pub fn setDir(dir: []const u8) void {
    if (dir.len > dir_buf.len) return;
    @memcpy(dir_buf[0..dir.len], dir);
    dir_len = dir.len;
}

// zig-imgui-crash-2026-11-30_23-36-08.log (hora local, a mesma do Log)
pub fn fileName(buf: []u8, now: [6]u32) []const u8 {
    return std.fmt.bufPrint(buf, "zig-imgui-crash-{d:0>4}-{d:0>2}-{d:0>2}_{d:0>2}-{d:0>2}-{d:0>2}.log", .{ now[0], now[1], now[2], now[3], now[4], now[5] }) catch "zig-imgui-crash.log";
}

// O registro: programa e commit, hora e thread, motivo e a pilha do Zig (endereco e modulo de cada quadro; nome e linha
// quando o .pdb esta ao lado do exe)
pub fn write(w: *Io.Writer, now: [6]u32, reason: []const u8, stack: std.debug.StackUnwindOptions) Io.Writer.Error!void {
    try w.print("{s} (commit {s})\n", .{ about.window_title, if (options.commit.len > 0) options.commit else "dev" });
    try w.print("{d:0>4}-{d:0>2}-{d:0>2} {d:0>2}:{d:0>2}:{d:0>2}, thread {d}\n{s}\n\n", .{ now[0], now[1], now[2], now[3], now[4], now[5], std.Thread.getCurrentId(), reason });
    try std.debug.writeCurrentStackTrace(stack, .{ .writer = w, .mode = .no_color });
}

// Grava o registro em <dir>/<fileName> (cria a pasta)
pub fn save(io: Io, dir: []const u8, now: [6]u32, reason: []const u8, stack: std.debug.StackUnwindOptions) !void {
    try Io.Dir.cwd().createDirPath(io, dir);
    var nb: [64]u8 = undefined;
    var pb: [dir_buf.len + 64]u8 = undefined;
    const path = try std.fmt.bufPrint(&pb, "{s}{c}{s}", .{ dir, std.fs.path.sep, fileName(&nb, now) });
    const file = try Io.Dir.cwd().createFile(io, path, .{});
    defer file.close(io);
    var wbuf: [4096]u8 = undefined;
    var fw = file.writer(io, &wbuf);
    try write(&fw.interface, now, reason, stack);
    try fw.end();
}

// Uma vez so: uma falha durante a gravacao (ou outra thread caindo junto) nao entra de novo; erros ignorados
fn record(reason: []const u8, stack: std.debug.StackUnwindOptions) void {
    if (dir_len == 0 or recorded.swap(true, .acq_rel)) return;
    save(std.Options.debug_io, dir_buf[0..dir_len], log.localNow(), reason, stack) catch {};
}

// Panico do Zig (checagem de seguranca do ReleaseSafe)
pub fn panicked(msg: []const u8, first_address: usize) void {
    var buf: [1200]u8 = undefined;
    record(std.fmt.bufPrint(&buf, "panic: {s}", .{msg}) catch msg, .{ .first_address = first_address, .allow_unsafe_unwind = true });
}

// Falha de memoria, instrucao invalida ou estouro de pilha, no Zig ou em codigo nativo
pub fn faulted(addr: ?usize, name: []const u8, ctx: ?std.debug.CpuContextPtr) void {
    var buf: [160]u8 = undefined;
    const reason = if (addr) |a| std.fmt.bufPrint(&buf, "{s} at address 0x{x}", .{ name, a }) catch name else name;
    record(reason, .{ .context = ctx, .allow_unsafe_unwind = true });
}

const t = std.testing;

test "crash log: file with the date and time in the settings folder (created), the reason and the stack" {
    var tmp = t.tmpDir(.{});
    defer tmp.cleanup();
    var b: [256]u8 = undefined;
    const dir = try std.fmt.bufPrint(&b, ".zig-cache/tmp/{s}/mdb2sql", .{tmp.sub_path});
    try save(t.io, dir, .{ 2026, 11, 30, 23, 36, 8 }, "Segmentation fault at address 0x0", .{});
    const text = try tmp.dir.readFileAlloc(t.io, "mdb2sql/zig-imgui-crash-2026-11-30_23-36-08.log", t.allocator, .unlimited);
    defer t.allocator.free(text);
    try t.expect(std.mem.startsWith(u8, text, about.window_title ++ " (commit "));
    try t.expect(std.mem.indexOf(u8, text, "\n2026-11-30 23:36:08, thread ") != null);
    try t.expect(std.mem.indexOf(u8, text, "\nSegmentation fault at address 0x0\n\n") != null);
    // os quadros deste teste, com nome e linha (informacao de depuracao do exe de teste)
    try t.expect(std.mem.indexOf(u8, text, "crashlog.zig:") != null);
    var nb: [64]u8 = undefined;
    try t.expectEqualStrings("zig-imgui-crash-2027-01-02_03-04-05.log", fileName(&nb, .{ 2027, 1, 2, 3, 4, 5 }));
}
