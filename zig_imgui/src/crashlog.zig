// Queda do programa: o motivo e a pilha num arquivo, porque o exe do Windows nao tem console e o stderr se perde (uma
// captura saiu com codigo 3 em 12 s, sem caixa e sem evento do Windows). main.zig chama panicked no panico do Zig;
// faulted vem do tratador de sinal do Zig no Linux e, no Windows, de unhandled (SetUnhandledExceptionFilter): so a
// excecao que ninguem tratou, em qualquer thread e modulo (DuckDB, sqlite_scanner, driver OpenGL). Depois disso o
// programa segue o caminho padrao (panico: caixa e saida 3; Windows: o evento do sistema e a saida com o codigo da
// excecao). Arquivo: zig-imgui-crash-<data>_<hora>.log na pasta do zig-imgui.ini.
// !T: A crash writes its reason and stack to zig-imgui-crash-<date>_<time>.log next to zig-imgui.ini

const std = @import("std");
const Io = std.Io;
const options = @import("build_options");
const about = @import("about.zig");
const log = @import("log.zig");

var dir_buf: [@import("settings.zig").path_max]u8 = undefined;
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

// Grava o registro em <dir>/<fileName> (cria a pasta). Os buffers sao estaticos, nao da pilha: num estouro de pilha
// o filtro roda na pilha que sobrou (guardStack) e 8 KB locais caiam de novo, sem registro (grava-se uma vez so)
var name_buf: [64]u8 = undefined;
var path_buf: [dir_buf.len + 64]u8 = undefined;
var write_buf: [4096]u8 = undefined;

pub fn save(io: Io, dir: []const u8, now: [6]u32, reason: []const u8, stack: std.debug.StackUnwindOptions) !void {
    try Io.Dir.cwd().createDirPath(io, dir);
    const path = try std.fmt.bufPrint(&path_buf, "{s}{c}{s}", .{ dir, std.fs.path.sep, fileName(&name_buf, now) });
    const file = try Io.Dir.cwd().createFile(io, path, .{});
    defer file.close(io);
    var fw = file.writer(io, &write_buf);
    try write(&fw.interface, now, reason, stack);
    try fw.end();
}

// Windows: pilha reservada para o tratamento de um estouro de pilha nesta thread (o filtro grava o registro nela);
// main.zig chama na thread da tela e o worker na dele
extern "kernel32" fn SetThreadStackGuarantee(size: *u32) callconv(.winapi) c_int;

pub fn guardStack() void {
    if (@import("builtin").os.tag != .windows) return;
    var size: u32 = 64 * 1024;
    _ = SetThreadStackGuarantee(&size);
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

// Windows: o tratador de falha do proprio Zig e vectored (ve a excecao antes do __try/__except de quem falhou) e
// derrubava o programa com uma excecao que o driver OpenGL da Intel trata sozinho; main.zig o desliga e instala este
const win = std.os.windows;
const Filter = *const fn (*win.EXCEPTION_POINTERS) callconv(.winapi) c_long;
extern "kernel32" fn SetUnhandledExceptionFilter(filter: ?Filter) callconv(.winapi) ?Filter;

// O filtro que estava no lugar (o do driver OpenGL, carregado depois): chamado quando o nosso nao trata
var prev_filter: ?Filter = null;

pub fn watchUnhandled() void {
    // instalar de novo (depois do contexto OpenGL, o driver pode ter trocado o filtro) e guardar o dele para seguir;
    // se o da vez ja era o nosso, o guardado antes continua
    const prev = SetUnhandledExceptionFilter(unhandled);
    if (prev != @as(?Filter, &unhandled)) prev_filter = prev;
}

// Grava o registro e devolve CONTINUE_SEARCH: o Windows segue como sempre (evento, saida com o codigo da excecao)
fn unhandled(info: *win.EXCEPTION_POINTERS) callconv(.winapi) c_long {
    const r = info.ExceptionRecord;
    const ctx = std.debug.cpu_context.fromWindowsContext(info.ContextRecord);
    var buf: [32]u8 = undefined;
    switch (r.ExceptionCode) {
        win.EXCEPTION_ACCESS_VIOLATION => faulted(r.ExceptionInformation[1], "Segmentation fault", &ctx),
        win.EXCEPTION_STACK_OVERFLOW => faulted(null, "Stack overflow", &ctx),
        else => faulted(@intFromPtr(r.ExceptionAddress), std.fmt.bufPrint(&buf, "Exception 0x{x}", .{r.ExceptionCode}) catch "Exception", &ctx),
    }
    // o filtro anterior decide (o nosso nao trata); sem ele, o caminho padrao do Windows
    // fora do lugar durante a chamada: um anterior que encadeia de volta para o nosso nao entra em laco
    const p = prev_filter orelse return win.EXCEPTION_CONTINUE_SEARCH;
    prev_filter = null;
    defer prev_filter = p;
    return p(info);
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
    // o caminho passou pelo buffer estatico (nada de buffer grande na pilha de um estouro de pilha)
    try t.expect(std.mem.indexOf(u8, &path_buf, "zig-imgui-crash-2026-11-30_23-36-08.log") != null);
    var nb: [64]u8 = undefined;
    try t.expectEqualStrings("zig-imgui-crash-2027-01-02_03-04-05.log", fileName(&nb, .{ 2027, 1, 2, 3, 4, 5 }));
}

test "crash log on Windows: the unhandled-exception filter writes the reason and the stack, and Windows goes on" {
    if (@import("builtin").os.tag != .windows) return error.SkipZigTest;
    var tmp = t.tmpDir(.{});
    defer tmp.cleanup();
    var b: [256]u8 = undefined;
    setDir(try std.fmt.bufPrint(&b, ".zig-cache/tmp/{s}/mdb2sql", .{tmp.sub_path}));
    defer dir_len = 0;
    var ctx: win.CONTEXT = undefined;
    win.ntdll.RtlCaptureContext(&ctx);
    const cases = [_]struct { code: u32, reason: []const u8 }{
        .{ .code = win.EXCEPTION_ACCESS_VIOLATION, .reason = "\nSegmentation fault at address 0x10\n\n" },
        // excecao C++ sem catch (codigo do MSVC): o codigo e o endereco
        .{ .code = 0xE06D7363, .reason = "\nException 0xe06d7363 at address 0x1234\n\n" },
    };
    for (cases) |c| {
        defer recorded.store(false, .release);
        var rec: win.EXCEPTION_RECORD = .{ .ExceptionCode = c.code, .ExceptionFlags = 0, .ExceptionRecord = undefined, .ExceptionAddress = @ptrFromInt(0x1234), .NumberParameters = 2, .ExceptionInformation = @splat(0) };
        rec.ExceptionInformation[1] = 0x10;
        var info: win.EXCEPTION_POINTERS = .{ .ExceptionRecord = &rec, .ContextRecord = &ctx };
        try t.expectEqual(win.EXCEPTION_CONTINUE_SEARCH, unhandled(&info));
        var dir = try tmp.dir.openDir(t.io, "mdb2sql", .{ .iterate = true });
        defer dir.close(t.io);
        var it = dir.iterate();
        const entry = (try it.next(t.io)).?;
        const text = try dir.readFileAlloc(t.io, entry.name, t.allocator, .unlimited);
        defer t.allocator.free(text);
        try t.expect(std.mem.indexOf(u8, text, c.reason) != null);
        // a pilha vem do contexto da excecao: os quadros deste teste
        try t.expect(std.mem.indexOf(u8, text, "crashlog.zig:") != null);
        try dir.deleteFile(t.io, entry.name);
    }
}

var probe_called: bool = false;

// Um filtro alheio: retorna que tratou (o driver OpenGL, ao ser carregado, troca o filtro)
fn probe(_: *win.EXCEPTION_POINTERS) callconv(.winapi) c_long {
    probe_called = true;
    return 1; // EXCEPTION_EXECUTE_HANDLER
}

test "the unhandled filter installed again after the OpenGL context chains to the previous filter" {
    if (@import("builtin").os.tag != .windows) return error.SkipZigTest;
    const original = SetUnhandledExceptionFilter(probe);
    watchUnhandled(); // main.zig instala o nosso de novo depois do contexto OpenGL
    watchUnhandled(); // de novo sem ninguem ter trocado o filtro: o anterior guardado continua
    defer {
        _ = SetUnhandledExceptionFilter(original);
        prev_filter = null;
    }
    var ctx: win.CONTEXT = undefined;
    win.ntdll.RtlCaptureContext(&ctx);
    var rec: win.EXCEPTION_RECORD = .{ .ExceptionCode = win.EXCEPTION_ACCESS_VIOLATION, .ExceptionFlags = 0, .ExceptionRecord = undefined, .ExceptionAddress = @ptrFromInt(0x1234), .NumberParameters = 2, .ExceptionInformation = @splat(0) };
    var info: win.EXCEPTION_POINTERS = .{ .ExceptionRecord = &rec, .ContextRecord = &ctx };
    dir_len = 0; // este teste e do encadeamento: nada e gravado
    probe_called = false;
    // o nosso nao trata: o filtro anterior e chamado e decide
    try t.expectEqual(@as(c_long, 1), unhandled(&info)); // EXCEPTION_EXECUTE_HANDLER
    try t.expect(probe_called);
    // um filtro que encadeia de volta para o nosso (instalado antes dele) e chamado uma vez so, sem laco
    prev_filter = back;
    try t.expectEqual(win.EXCEPTION_CONTINUE_SEARCH, unhandled(&info));
    try t.expectEqual(1, back_calls);
}

var back_calls: u32 = 0;

fn back(info: *win.EXCEPTION_POINTERS) callconv(.winapi) c_long {
    back_calls += 1;
    return if (back_calls < 3) unhandled(info) else 1;
}
