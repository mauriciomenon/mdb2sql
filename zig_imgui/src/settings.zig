// Preferencias gravadas entre execucoes (%APPDATA%\mdb2sql\zig-imgui.ini; Linux: ~/.config/mdb2sql/zig-imgui.ini;
// macOS: ~/Library/Application Support/mdb2sql/zig-imgui.ini, prefsPath) e pasta padrao dos dialogos
// !T: Persisted settings (theme, language, last folder used) and the default folder of the save dialogs

const std = @import("std");
const builtin = @import("builtin");
const Io = std.Io;
const Lang = @import("i18n.zig").Lang;
const query = @import("query.zig");

// bytes de um caminho de arquivo nos buffers (o PATH_MAX do Linux; 1.5.3: um numero so, era o 4096 em 11 arquivos)
pub const path_max = 4096;

pub const Theme = enum { system, light, dark };

// Busca da aba Data: so na tabela aberta ou em todas as tabelas
pub const SearchScope = enum { table, all };

// Aba Termos: a celula inteira igual ao termo, ou a celula contem o termo
pub const TermMatch = enum { whole, contains };

// Painel de Log (REGRA_VISUAL): ~10% da altura, ate 25% (o minimo de 3 linhas e conferido pela UI)
pub const default_log_frac: f32 = 0.10;
pub const max_log_frac: f32 = 0.25;

pub fn clampLogFrac(f: f32) f32 {
    if (!(f > 0)) return default_log_frac; // NaN ou zero
    return @min(f, max_log_frac);
}

// Versao de um arquivo (a chave do Go: caminho + tamanho + data de modificacao)
pub const FileKey = struct { size: u64, mtime: i96 };

pub fn fileKey(io: Io, path: []const u8) ?FileKey {
    const st = Io.Dir.cwd().statFile(io, path, .{}) catch return null;
    return .{ .size = st.size, .mtime = st.mtime.nanoseconds };
}

// !T: The same file by its path text (the file already open is F5; the saved SQLite of an Access file; an export over
// the open file): on Windows without case and with / equal to \ (C:/x and C:\x were two files); on Linux exact, as
// Python, Go and Rust (review 15/12; one rule for every caller since review 16/12)
pub fn samePath(a: []const u8, b: []const u8) bool {
    return samePathOn(builtin.os.tag == .windows, a, b);
}

fn samePathOn(windows: bool, a: []const u8, b: []const u8) bool {
    if (!windows) return std.mem.eql(u8, a, b);
    if (builtin.os.tag == .windows) if (sameWindowsName(a, b)) |same| return same;
    // so ASCII: a regra do Windows testada em outro sistema, ou um texto que nao e UTF-8
    if (a.len != b.len) return false;
    for (a, b) |x, y| {
        const nx = if (x == '/') '\\' else std.ascii.toLower(x);
        const ny = if (y == '/') '\\' else std.ascii.toLower(y);
        if (nx != ny) return false;
    }
    return true;
}

// O Windows compara nomes com a tabela de maiusculas dele (como o NTFS): Ä.db e ä.db sao o mesmo arquivo, como no
// Python, Go e Rust (PR 35: so ASCII antes); null = texto que nao e UTF-8 ou maior que path_max
fn sameWindowsName(a: []const u8, b: []const u8) ?bool {
    if (a.len > path_max or b.len > path_max) return null; // UTF-16 nunca tem mais unidades que bytes do UTF-8
    var wa: [path_max]u16 = undefined;
    var wb: [path_max]u16 = undefined;
    const na = std.unicode.utf8ToUtf16Le(&wa, a) catch return null;
    const nb = std.unicode.utf8ToUtf16Le(&wb, b) catch return null;
    for (wa[0..na]) |*c| if (c.* == '/') {
        c.* = '\\';
    };
    for (wb[0..nb]) |*c| if (c.* == '/') {
        c.* = '\\';
    };
    return CompareStringOrdinal(&wa, @intCast(na), &wb, @intCast(nb), 1) == 2; // ignorar caixa; CSTR_EQUAL
}

extern "kernel32" fn CompareStringOrdinal(a: [*]const u16, na: c_int, b: [*]const u16, nb: c_int, ignore_case: c_int) callconv(.winapi) c_int;

test "the same file by its path: Windows ignores case and / against \\, Linux is exact" {
    try std.testing.expect(samePathOn(true, "C:/Dados/A.db", "c:\\dados\\a.DB"));
    try std.testing.expect(!samePathOn(true, "C:\\dados\\a.db", "C:\\dados\\b.db"));
    try std.testing.expect(!samePathOn(false, "/dados/A.db", "/dados/a.db"));
    try std.testing.expect(samePathOn(false, "/dados/a.db", "/dados/a.db"));
    // letras fora do ASCII sem caixa, so no Windows (o teste do Windows roda no Windows)
    if (builtin.os.tag == .windows) try std.testing.expect(samePathOn(true, "C:\\Ação\\Ä.db", "c:/AÇÃO/ä.DB"));
    try std.testing.expect(!samePathOn(false, "/dados/Ä.db", "/dados/ä.db"));
}

// !T: An Access file converted and saved as SQLite: the source and the saved file, each with its key when saved.
// Kept between runs: the same Access file, unchanged, opens the saved SQLite without converting or asking; if either
// file changed (or the SQLite is gone), the Access file is converted again.
pub const Saved = struct {
    src_buf: [1024]u8 = undefined,
    src_len: usize = 0,
    src_key: FileKey = .{ .size = 0, .mtime = 0 },
    dest_buf: [1024]u8 = undefined,
    dest_len: usize = 0,
    dest_key: FileKey = .{ .size = 0, .mtime = 0 },

    pub fn src(e: *const Saved) []const u8 {
        return e.src_buf[0..e.src_len];
    }

    pub fn dest(e: *const Saved) []const u8 {
        return e.dest_buf[0..e.dest_len];
    }

    fn make(src_path: []const u8, sk: FileKey, dest_path: []const u8, dk: FileKey) ?Saved {
        // tab e quebra de linha separam os campos no arquivo de configuracoes
        for ([_][]const u8{ src_path, dest_path }) |p| if (p.len == 0 or p.len > 1024 or std.mem.indexOfAny(u8, p, "\t\r\n") != null) return null;
        var e: Saved = .{ .src_len = src_path.len, .src_key = sk, .dest_len = dest_path.len, .dest_key = dk };
        @memcpy(e.src_buf[0..src_path.len], src_path);
        @memcpy(e.dest_buf[0..dest_path.len], dest_path);
        return e;
    }
};
pub const max_saved = 8; // os mais recentes

// Versao do conversor do Access (item 19 b): entra na chave do convertido lembrado. Um convertido salvo por outra
// versao (linha sem ela ou com outro numero) e ignorado e o Access e convertido de novo, com os tipos de hoje.
pub const converter_version = 2;

pub const Settings = struct {
    theme: Theme = .system,
    lang: Lang = .pt_br, // portugues por padrao (dono 07/12)
    log_open: bool = false, // painel de Log aberto (padrao: recolhido)
    log_frac: f32 = default_log_frac, // altura do painel de Log, fracao da janela
    search_scope: SearchScope = .all, // escopo padrao da busca da aba Dados: Todas as tabelas (item 18 a)
    term_match: TermMatch = .whole, // comparacao padrao da pesquisa de termos
    // padroes da Pesquisa Avancada (Configuracoes > Preferencias..., secao 22): onde pesquisar e as linhas que viram
    // termo (gravadas como "manter": o arquivo antigo, sem a chave, fica com o padrao, ignorar)
    terms_scope: SearchScope = .all,
    terms_keep_blank: bool = false,
    terms_keep_dash: bool = false,
    show_null: bool = false, // ligado, NULL aparece como "NULL"; desligado (padrao), celula vazia
    // Preferencias > Geral > Linhas padrao (1.5.4): as Linhas com que o programa abre (query.row_choices; fit_rows =
    // Ajustar a janela), gravadas como o Go ("50" ... "1000" ou "fit"); arquivo antigo, sem a linha: 100
    rows: u32 = query.default_limit,
    last_dir_buf: [2048]u8 = undefined,
    last_dir_len: usize = 0,
    default_dir_buf: [2048]u8 = undefined, // a pasta do Arquivo > Abrir (Preferencias); vazia = Downloads
    default_dir_len: usize = 0,
    saved: [max_saved]Saved = undefined, // Access convertido e salvo, o mais recente primeiro
    saved_len: usize = 0,

    // Lembra (no comeco da lista) o SQLite salvo de `src_path`, com as chaves dos dois arquivos agora
    pub fn rememberSaved(s: *Settings, io: Io, src_path: []const u8, dest_path: []const u8) void {
        const e = Saved.make(src_path, fileKey(io, src_path) orelse return, dest_path, fileKey(io, dest_path) orelse return) orelse return;
        s.putSaved(e);
    }

    fn putSaved(s: *Settings, e: Saved) void {
        // a entrada antiga do mesmo arquivo sai; cheia, a mais antiga sai
        var n: usize = 0;
        for (s.saved[0..s.saved_len]) |old| {
            if (!samePath(old.src(), e.src())) {
                s.saved[n] = old;
                n += 1;
            }
        }
        if (n == max_saved) n -= 1;
        std.mem.copyBackwards(Saved, s.saved[1 .. n + 1], s.saved[0..n]);
        s.saved[0] = e;
        s.saved_len = n + 1;
    }

    // SQLite salvo deste Access, se nenhum dos dois mudou desde que foi salvo; null = converter
    pub fn savedFor(s: *const Settings, io: Io, src_path: []const u8) ?[]const u8 {
        for (s.saved[0..s.saved_len]) |*e| {
            if (!samePath(e.src(), src_path)) continue;
            const sk = fileKey(io, src_path) orelse return null;
            const dk = fileKey(io, e.dest()) orelse return null;
            if (std.meta.eql(sk, e.src_key) and std.meta.eql(dk, e.dest_key)) return e.dest();
            return null;
        }
        return null;
    }

    pub fn lastDir(s: *const Settings) []const u8 {
        return s.last_dir_buf[0..s.last_dir_len];
    }

    pub fn setLastDir(s: *Settings, dir: []const u8) void {
        s.last_dir_len = @min(dir.len, s.last_dir_buf.len);
        @memcpy(s.last_dir_buf[0..s.last_dir_len], dir[0..s.last_dir_len]);
    }

    pub fn defaultDir(s: *const Settings) []const u8 {
        return s.default_dir_buf[0..s.default_dir_len];
    }

    pub fn setDefaultDir(s: *Settings, dir: []const u8) void {
        s.default_dir_len = @min(dir.len, s.default_dir_buf.len);
        @memcpy(s.default_dir_buf[0..s.default_dir_len], dir[0..s.default_dir_len]);
    }

    // Linhas chave=valor; o que nao for reconhecido e ignorado (arquivo de outra versao)
    pub fn parse(text: []const u8) Settings {
        var s: Settings = .{};
        var lines = std.mem.splitScalar(u8, text, '\n');
        while (lines.next()) |raw| {
            const line = std.mem.trim(u8, raw, " \t\r");
            const eq = std.mem.indexOfScalar(u8, line, '=') orelse continue;
            const key = line[0..eq];
            const value = line[eq + 1 ..];
            if (std.mem.eql(u8, key, "theme")) s.theme = std.meta.stringToEnum(Theme, value) orelse .system;
            if (std.mem.eql(u8, key, "lang")) s.lang = std.meta.stringToEnum(Lang, value) orelse .pt_br;
            if (std.mem.eql(u8, key, "last_dir")) s.setLastDir(value);
            if (std.mem.eql(u8, key, "default_dir")) s.setDefaultDir(value);
            if (std.mem.eql(u8, key, "log_open")) s.log_open = std.mem.eql(u8, value, "1");
            if (std.mem.eql(u8, key, "log_frac")) s.log_frac = clampLogFrac(std.fmt.parseFloat(f32, value) catch default_log_frac);
            if (std.mem.eql(u8, key, "search_scope")) s.search_scope = std.meta.stringToEnum(SearchScope, value) orelse .all;
            if (std.mem.eql(u8, key, "term_match")) s.term_match = std.meta.stringToEnum(TermMatch, value) orelse .whole;
            if (std.mem.eql(u8, key, "show_null")) s.show_null = std.mem.eql(u8, value, "1");
            if (std.mem.eql(u8, key, "terms_scope")) s.terms_scope = std.meta.stringToEnum(SearchScope, value) orelse .all;
            if (std.mem.eql(u8, key, "terms_keep_blank")) s.terms_keep_blank = std.mem.eql(u8, value, "1");
            if (std.mem.eql(u8, key, "terms_keep_dash")) s.terms_keep_dash = std.mem.eql(u8, value, "1");
            if (std.mem.eql(u8, key, "rows")) s.rows = query.rowsChoice(value);
            // saved=<conversor>|<tamanho>|<data>|<tamanho do sqlite>|<data do sqlite>|<access>TAB<sqlite> (na ordem: mais
            // recente primeiro)
            if (std.mem.eql(u8, key, "saved") and s.saved_len < max_saved) if (parseSaved(value)) |e| {
                s.saved[s.saved_len] = e;
                s.saved_len += 1;
            };
        }
        return s;
    }

    fn parseSaved(value: []const u8) ?Saved {
        var it = std.mem.splitScalar(u8, value, '|');
        // convertido por outra versao do conversor: esquecido (o Access e convertido de novo)
        if ((std.fmt.parseInt(u32, it.next() orelse return null, 10) catch return null) != converter_version) return null;
        var nums: [4]i128 = undefined;
        for (&nums) |*n| n.* = std.fmt.parseInt(i128, it.next() orelse return null, 10) catch return null;
        const paths = it.rest();
        const tab = std.mem.indexOfScalar(u8, paths, '\t') orelse return null;
        if (nums[0] < 0 or nums[2] < 0) return null;
        return Saved.make(paths[0..tab], .{ .size = @intCast(nums[0]), .mtime = std.math.cast(i96, nums[1]) orelse return null }, paths[tab + 1 ..], .{ .size = @intCast(nums[2]), .mtime = std.math.cast(i96, nums[3]) orelse return null });
    }

    pub fn write(s: *const Settings, w: *Io.Writer) Io.Writer.Error!void {
        try w.print("theme={t}\r\nlang={t}\r\nlog_open={d}\r\nlog_frac={d:.3}\r\nsearch_scope={t}\r\nterm_match={t}\r\nshow_null={d}\r\nlast_dir={s}\r\n", .{
            s.theme,        s.lang,       @intFromBool(s.log_open),  s.log_frac,
            s.search_scope, s.term_match, @intFromBool(s.show_null), s.lastDir(),
        });
        try w.print("terms_scope={t}\r\nterms_keep_blank={d}\r\nterms_keep_dash={d}\r\ndefault_dir={s}\r\n", .{ s.terms_scope, @intFromBool(s.terms_keep_blank), @intFromBool(s.terms_keep_dash), s.defaultDir() });
        if (s.rows == query.fit_rows) try w.writeAll("rows=fit\r\n") else try w.print("rows={d}\r\n", .{s.rows});
        for (s.saved[0..s.saved_len]) |*e|
            try w.print("saved={d}|{d}|{d}|{d}|{d}|{s}\t{s}\r\n", .{ converter_version, e.src_key.size, e.src_key.mtime, e.dest_key.size, e.dest_key.mtime, e.src(), e.dest() });
    }

    pub fn load(io: Io, path: []const u8) Settings {
        var buf: [32768]u8 = undefined;
        const text = Io.Dir.cwd().readFile(io, path, &buf) catch return .{};
        return parse(text);
    }

    // Grava num arquivo temporario e troca: um erro no meio nao deixa o arquivo pela metade
    pub fn save(s: *const Settings, io: Io, path: []const u8) !void {
        if (std.fs.path.dirname(path)) |dir| try Io.Dir.cwd().createDirPath(io, dir);
        var tmp_buf: [path_max]u8 = undefined;
        const tmp = try std.fmt.bufPrint(&tmp_buf, "{s}.{d}.tmp", .{ path, @import("access.zig").pid() }); // duas copias abertas
        {
            const file = try Io.Dir.cwd().createFile(io, tmp, .{});
            defer file.close(io);
            var wbuf: [4096]u8 = undefined;
            var fw = file.writer(io, &wbuf);
            try s.write(&fw.interface);
            try fw.end();
        }
        try Io.Dir.cwd().rename(tmp, Io.Dir.cwd(), path, io);
    }
};

// !T: Settings file: %APPDATA%\mdb2sql (Windows), $HOME/Library/Application Support/mdb2sql (macOS, as Go's
// os.UserConfigDir), $XDG_CONFIG_HOME/mdb2sql or ~/.config/mdb2sql (Linux); null without the variable
pub fn prefsPath(a: std.mem.Allocator, os: std.Target.Os.Tag, env: anytype) !?[]const u8 {
    const file = "zig-imgui.ini";
    switch (os) {
        .windows => {
            const appdata = env.get("APPDATA") orelse return null;
            return try std.fs.path.join(a, &.{ appdata, "mdb2sql", file });
        },
        .macos => {
            const home = env.get("HOME") orelse return null;
            return try std.fs.path.join(a, &.{ home, "Library", "Application Support", "mdb2sql", file });
        },
        else => {
            if (env.get("XDG_CONFIG_HOME")) |x| if (x.len > 0) return try std.fs.path.join(a, &.{ x, "mdb2sql", file });
            const home = env.get("HOME") orelse return null;
            return try std.fs.path.join(a, &.{ home, ".config", "mdb2sql", file });
        },
    }
}

// !T: Default folder of a save dialog: the folder of the open file; with no file open, the last folder used
pub fn defaultDir(source_path: []const u8, last_dir: []const u8) []const u8 {
    if (source_path.len > 0) if (std.fs.path.dirname(source_path)) |d| return d;
    return last_dir;
}

// !T: Folder where File > Open starts (1.5.1): the folder of the preferences, else Downloads, else home; a folder that
// no longer exists, or a path to a file, is skipped (and stays in the settings)
pub fn openDir(io: Io, chosen: []const u8, downloads: []const u8, home: []const u8) []const u8 {
    for ([_][]const u8{ chosen, downloads }) |path| if (path.len > 0) {
        var dir = Io.Dir.cwd().openDir(io, path, .{}) catch continue;
        dir.close(io);
        return path;
    };
    return home;
}

pub const UserDirs = struct { downloads: []const u8 = "", home: []const u8 = "" };

// The home and Downloads folders; `system`: the Downloads the system gives (systemDownloads), else <home>/Downloads
pub fn userDirs(a: std.mem.Allocator, os: std.Target.Os.Tag, env: anytype, system: ?[]const u8) !UserDirs {
    const home = env.get(if (os == .windows) "USERPROFILE" else "HOME") orelse return .{};
    return .{ .downloads = system orelse try std.fs.path.join(a, &.{ home, "Downloads" }), .home = home };
}

// !T: The Downloads folder of the system: on Windows the known folder (SHGetKnownFolderPath, FOLDERID_Downloads), on
// Linux XDG_DOWNLOAD_DIR of $XDG_CONFIG_HOME/user-dirs.dirs (default ~/.config/user-dirs.dirs); null: <home>/Downloads
pub fn systemDownloads(a: std.mem.Allocator, io: Io, env: anytype) ?[]const u8 {
    if (builtin.os.tag == .windows) {
        var wide: ?[*:0]u16 = null;
        defer known.CoTaskMemFree(@ptrCast(wide)); // a documentacao manda liberar mesmo quando a chamada falha
        if (known.SHGetKnownFolderPath(&known.downloads, 0, null, &wide) < 0) return null;
        return std.unicode.wtf16LeToWtf8Alloc(a, std.mem.span(wide orelse return null)) catch null;
    }
    const home = env.get("HOME") orelse return null;
    const config = env.get("XDG_CONFIG_HOME") orelse "";
    const path = (if (config.len > 0) std.fs.path.join(a, &.{ config, "user-dirs.dirs" }) else std.fs.path.join(a, &.{ home, ".config", "user-dirs.dirs" })) catch return null;
    const text = Io.Dir.cwd().readFileAlloc(io, path, a, .limited(64 * 1024)) catch return null;
    return xdgDownloads(a, text, home) catch null;
}

const known = struct {
    const GUID = extern struct { a: u32, b: u16, c: u16, d: [8]u8 };
    // FOLDERID_Downloads {374DE290-123F-4565-9164-39C4925E467B}
    const downloads: GUID = .{ .a = 0x374DE290, .b = 0x123F, .c = 0x4565, .d = .{ 0x91, 0x64, 0x39, 0xC4, 0x92, 0x5E, 0x46, 0x7B } };
    extern "shell32" fn SHGetKnownFolderPath(id: *const GUID, flags: u32, token: ?*anyopaque, path: *?[*:0]u16) callconv(.winapi) i32;
    extern "ole32" fn CoTaskMemFree(p: ?*anyopaque) callconv(.winapi) void;
};

// !T: XDG_DOWNLOAD_DIR of a user-dirs.dirs text: the value in double quotes, a leading $HOME replaced by `home`; no
// such line or an empty value gives null
pub fn xdgDownloads(a: std.mem.Allocator, text: []const u8, home: []const u8) !?[]const u8 {
    var found: ?[]const u8 = null;
    var lines = std.mem.tokenizeAny(u8, text, "\r\n");
    while (lines.next()) |raw| {
        const line = std.mem.trim(u8, raw, " \t");
        const key = "XDG_DOWNLOAD_DIR=";
        if (!std.mem.startsWith(u8, line, key)) continue;
        // como o shell que le o arquivo: vale a ultima linha
        found = std.mem.trim(u8, line[key.len..], "\"");
    }
    const value = found orelse return null;
    if (value.len == 0) return null;
    if (std.mem.startsWith(u8, value, "$HOME")) return try std.mem.concat(a, u8, &.{ home, value["$HOME".len..] });
    return try a.dupe(u8, value);
}

// Caminho completo sugerido ao dialogo (pasta + nome); sem pasta, so o nome
pub fn suggest(buf: []u8, dir: []const u8, name: []const u8) []const u8 {
    if (dir.len == 0) return name;
    const sep = if (dir[dir.len - 1] == '\\' or dir[dir.len - 1] == '/') "" else std.fs.path.sep_str;
    return std.fmt.bufPrint(buf, "{s}{s}{s}", .{ dir, sep, name }) catch name;
}

// Nome de arquivo seguro a partir de um nome de tabela (sem \ / : * ? " < > |)
// Um caractere que o Windows recusa num nome de arquivo: \ / : * ? " < > | e os de controle (U+0000-U+001F); o nome
// sugerido ao salvar e os .csv da exportacao em pasta o trocam por "_" (1.5.3: uma regra so)
pub fn badFileChar(ch: u8) bool {
    return ch < 0x20 or std.mem.indexOfScalar(u8, "\\/:*?\"<>|", ch) != null;
}

pub fn fileName(buf: []u8, base: []const u8, ext: []const u8) []const u8 {
    var w: Io.Writer = .fixed(buf);
    for (@import("gridtools.zig").cutUtf8(base, 150)) |ch| w.writeByte(if (badFileChar(ch)) '_' else ch) catch break;
    w.writeAll(ext) catch {};
    return w.buffered();
}

// Tema do sistema para "Sistema". Windows: HKCU\...\Themes\Personalize\AppsUseLightTheme (sem a chave: claro).
// Linux: GTK_THEME terminado em ":dark" ou com "-dark" no nome e escuro; o resto, claro.
extern "advapi32" fn RegGetValueW(key: usize, sub: [*:0]const u16, value: [*:0]const u16, flags: u32, kind: ?*u32, data: ?*anyopaque, size: ?*u32) callconv(.winapi) i32;

pub fn systemPrefersLight(gtk_theme: []const u8) bool {
    if (builtin.os.tag != .windows) return std.ascii.findIgnoreCase(gtk_theme, "dark") == null;
    const L = std.unicode.utf8ToUtf16LeStringLiteral;
    var v: u32 = 1;
    var size: u32 = @sizeOf(u32);
    const HKEY_CURRENT_USER: usize = 0x80000001;
    const RRF_RT_REG_DWORD = 0x10;
    if (RegGetValueW(HKEY_CURRENT_USER, L("Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize"), L("AppsUseLightTheme"), RRF_RT_REG_DWORD, null, &v, &size) != 0) return true;
    return v != 0;
}

pub fn isLight(theme: Theme, gtk_theme: []const u8) bool {
    return switch (theme) {
        .light => true,
        .dark => false,
        .system => systemPrefersLight(gtk_theme),
    };
}

// -------------------------------------------------------------------- tests

const t = std.testing;

// As variaveis de ambiente de um teste (nome, valor); 1.5.3: uma para os testes de pastas
const Env = struct {
    kv: []const [2][]const u8,
    pub fn get(e: @This(), k: []const u8) ?[]const u8 {
        for (e.kv) |p| if (std.mem.eql(u8, p[0], k)) return p[1];
        return null;
    }
};

test "settings folder: APPDATA on Windows, Application Support on macOS (as Go), XDG or ~/.config on Linux" {
    var arena: std.heap.ArenaAllocator = .init(t.allocator);
    defer arena.deinit();
    const a = arena.allocator();
    const J = std.fs.path.join;
    const all: Env = .{ .kv = &.{ .{ "APPDATA", "C:\\U\\AppData\\Roaming" }, .{ "HOME", "/Users/u" }, .{ "XDG_CONFIG_HOME", "" } } };
    try t.expectEqualStrings(try J(a, &.{ "C:\\U\\AppData\\Roaming", "mdb2sql", "zig-imgui.ini" }), (try prefsPath(a, .windows, all)).?);
    try t.expectEqualStrings(try J(a, &.{ "/Users/u", "Library", "Application Support", "mdb2sql", "zig-imgui.ini" }), (try prefsPath(a, .macos, all)).?);
    try t.expectEqualStrings(try J(a, &.{ "/Users/u", ".config", "mdb2sql", "zig-imgui.ini" }), (try prefsPath(a, .linux, all)).?); // XDG vazio
    const xdg: Env = .{ .kv = &.{ .{ "XDG_CONFIG_HOME", "/x" }, .{ "HOME", "/h" } } };
    try t.expectEqualStrings(try J(a, &.{ "/x", "mdb2sql", "zig-imgui.ini" }), (try prefsPath(a, .linux, xdg)).?);
    // macOS ignora o XDG, como o os.UserConfigDir do Go
    try t.expectEqualStrings(try J(a, &.{ "/h", "Library", "Application Support", "mdb2sql", "zig-imgui.ini" }), (try prefsPath(a, .macos, xdg)).?);
    const none: Env = .{ .kv = &.{} };
    for ([_]std.Target.Os.Tag{ .windows, .macos, .linux }) |os| try t.expect((try prefsPath(a, os, none)) == null);
    // o alvo atual, como o programa chama
    const here = (try prefsPath(a, builtin.os.tag, all)).?;
    try t.expect(std.mem.endsWith(u8, here, "zig-imgui.ini"));
}

test "Access converted and saved: reused while neither file changes, kept between runs, newest first" {
    var tmp = t.tmpDir(.{});
    defer tmp.cleanup();
    var b1: [256]u8 = undefined;
    var b2: [256]u8 = undefined;
    var b3: [256]u8 = undefined;
    const src = try std.fmt.bufPrint(&b1, ".zig-cache/tmp/{s}/DB4.accdb", .{tmp.sub_path});
    const dest = try std.fmt.bufPrint(&b2, ".zig-cache/tmp/{s}/DB4.sqlite", .{tmp.sub_path});
    const ini = try std.fmt.bufPrint(&b3, ".zig-cache/tmp/{s}/zig-imgui.ini", .{tmp.sub_path});
    try Io.Dir.cwd().writeFile(t.io, .{ .sub_path = src, .data = "access v1" });
    try Io.Dir.cwd().writeFile(t.io, .{ .sub_path = dest, .data = "SQLite format 3\x00" });
    var s: Settings = .{};
    try t.expect(s.savedFor(t.io, src) == null); // nada salvo: converte
    s.rememberSaved(t.io, src, dest);
    try t.expectEqualStrings(dest, s.savedFor(t.io, src).?);
    // a resposta vale na proxima execucao (gravada e lida de novo)
    try s.save(t.io, ini);
    var back = Settings.load(t.io, ini);
    try t.expectEqual(1, back.saved_len);
    try t.expectEqualStrings(dest, back.savedFor(t.io, src).?);
    // o Access mudou (tamanho): converte de novo
    try Io.Dir.cwd().writeFile(t.io, .{ .sub_path = src, .data = "access v2, maior" });
    try t.expect(back.savedFor(t.io, src) == null);
    // salvo de novo: uma entrada so para o mesmo arquivo; o SQLite apagado: converte de novo
    back.rememberSaved(t.io, src, dest);
    try t.expectEqual(1, back.saved_len);
    try t.expect(back.savedFor(t.io, src) != null);
    try Io.Dir.cwd().deleteFile(t.io, dest);
    try t.expect(back.savedFor(t.io, src) == null);
    // no maximo max_saved, o mais recente primeiro; linha estragada e ignorada
    var many: Settings = .{};
    for (0..max_saved + 2) |i| {
        var nb: [32]u8 = undefined;
        many.putSaved(Saved.make(try std.fmt.bufPrint(&nb, "C:\\a{d}.accdb", .{i}), .{ .size = i, .mtime = 1 }, "C:\\x.sqlite", .{ .size = 1, .mtime = 1 }).?);
    }
    try t.expectEqual(max_saved, many.saved_len);
    try t.expectEqualStrings("C:\\a9.accdb", many.saved[0].src());
    try t.expectEqual(0, Settings.parse("saved=2|1|2|x|4|a\tb\r\nsaved=2|1|2|3|4|sem tab\r\n").saved_len);
    // item 19 b: convertido lembrado por um conversor antigo (linha sem a versao ou com outra): converte de novo
    var lb: [600]u8 = undefined;
    const line = try std.fmt.bufPrint(&lb, "saved={d}|1|2|3|4|C:\\a.accdb\tC:\\a.sqlite\r\n", .{converter_version});
    try t.expectEqual(1, Settings.parse(line).saved_len);
    try t.expectEqual(0, Settings.parse("saved=1|2|3|4|C:\\a.accdb\tC:\\a.sqlite\r\n").saved_len);
    try t.expectEqual(0, Settings.parse("saved=1|1|2|3|4|C:\\a.accdb\tC:\\a.sqlite\r\n").saved_len);
    try t.expect(Saved.make("a\tb", .{ .size = 1, .mtime = 1 }, "c", .{ .size = 1, .mtime = 1 }) == null);
}

test "default folder of the save dialog" {
    const s = std.fs.path.sep_str;
    try t.expectEqualStrings("C:" ++ s ++ "dados", defaultDir("C:" ++ s ++ "dados" ++ s ++ "2026-07-14 DB4.accdb", "D:\\ultima"));
    try t.expectEqualStrings("D:\\ultima", defaultDir("", "D:\\ultima"));
    try t.expectEqualStrings("", defaultDir("", ""));
    var b: [256]u8 = undefined;
    try t.expectEqualStrings("C:" ++ s ++ "dados" ++ s ++ "DB4.xlsx", suggest(&b, "C:" ++ s ++ "dados", "DB4.xlsx"));
    try t.expectEqualStrings("C:\\DB4.xlsx", suggest(&b, "C:\\", "DB4.xlsx"));
    try t.expectEqualStrings("DB4.xlsx", suggest(&b, "", "DB4.xlsx"));
    try t.expectEqualStrings("a_b_c.csv", fileName(&b, "a/b:c", ".csv"));
    // cortado numa letra inteira: com meia letra a caixa de salvar abria sem nome
    var long: [201]u8 = undefined;
    long[0] = 'a';
    for (0..100) |i| long[1 + 2 * i ..][0..2].* = "ç".*;
    const cut = fileName(&b, &long, ".csv");
    try t.expect(cut.len == 149 + ".csv".len and std.unicode.utf8ValidateSlice(cut));
}

test "1.5.1: File > Open starts in the folder of the preferences; without it (or gone), in Downloads; else in home" {
    var arena: std.heap.ArenaAllocator = .init(t.allocator);
    defer arena.deinit();
    const a = arena.allocator();
    const J = std.fs.path.join;
    const env: Env = .{ .kv = &.{ .{ "USERPROFILE", "C:\\Users\\u" }, .{ "HOME", "/home/u" } } };
    const win = try userDirs(a, .windows, env, null);
    try t.expectEqualStrings(try J(a, &.{ "C:\\Users\\u", "Downloads" }), win.downloads);
    try t.expectEqualStrings("C:\\Users\\u", win.home);
    try t.expectEqualStrings(try J(a, &.{ "/home/u", "Downloads" }), (try userDirs(a, .linux, env, null)).downloads);
    try t.expectEqualStrings("", (try userDirs(a, .windows, Env{ .kv = &.{} }, null)).downloads);
    // a pasta que o sistema da vale no lugar de <home>/Downloads
    try t.expectEqualStrings("D:\\Baixados", (try userDirs(a, .windows, env, "D:\\Baixados")).downloads);
    var tmp = t.tmpDir(.{});
    defer tmp.cleanup();
    try tmp.dir.createDirPath(t.io, "bancos");
    try tmp.dir.createDirPath(t.io, "Downloads");
    const chosen = try std.fmt.allocPrint(a, ".zig-cache/tmp/{s}/bancos", .{tmp.sub_path});
    const downloads = try std.fmt.allocPrint(a, ".zig-cache/tmp/{s}/Downloads", .{tmp.sub_path});
    const gone = try std.fmt.allocPrint(a, ".zig-cache/tmp/{s}/gone", .{tmp.sub_path});
    try t.expectEqualStrings(chosen, openDir(t.io, chosen, downloads, "H"));
    try t.expectEqualStrings(downloads, openDir(t.io, "", downloads, "H"));
    try t.expectEqualStrings(downloads, openDir(t.io, gone, downloads, "H"));
    try t.expectEqualStrings("H", openDir(t.io, "", gone, "H"));
}

test "1.5.1: Downloads from the system: the known folder on Windows, XDG_DOWNLOAD_DIR of user-dirs.dirs on Linux" {
    var arena: std.heap.ArenaAllocator = .init(t.allocator);
    defer arena.deinit();
    const a = arena.allocator();
    const dirs = "# comentario\nXDG_DESKTOP_DIR=\"$HOME/Desktop\"\nXDG_DOWNLOAD_DIR=\"$HOME/Baixados\"\n";
    try t.expectEqualStrings("/home/u/Baixados", (try xdgDownloads(a, dirs, "/home/u")).?);
    try t.expectEqualStrings("/dados/dl", (try xdgDownloads(a, "XDG_DOWNLOAD_DIR=\"/dados/dl\"\n", "/home/u")).?);
    // linha vazia, sem a linha ou sem o arquivo: <home>/Downloads (userDirs)
    try t.expect(try xdgDownloads(a, "XDG_DOWNLOAD_DIR=\"\"\n", "/home/u") == null);
    try t.expect(try xdgDownloads(a, "XDG_DESKTOP_DIR=\"$HOME/Desktop\"\n", "/home/u") == null);
    try t.expect(try xdgDownloads(a, "", "/home/u") == null);
    // no Windows a pasta conhecida Downloads existe
    if (builtin.os.tag == .windows) {
        const sys = systemDownloads(a, t.io, Env{ .kv = &.{} }) orelse return error.TestUnexpectedResult;
        var d = try Io.Dir.cwd().openDir(t.io, sys, .{});
        d.close(t.io);
    }
}

test "1.5.1: File > Open skips a preference or a Downloads that is a file, as a missing folder" {
    var tmp = t.tmpDir(.{});
    defer tmp.cleanup();
    try tmp.dir.writeFile(t.io, .{ .sub_path = "bancos.txt", .data = "x" });
    try tmp.dir.createDirPath(t.io, "Downloads");
    var b1: [256]u8 = undefined;
    var b2: [256]u8 = undefined;
    const file = try std.fmt.bufPrint(&b1, ".zig-cache/tmp/{s}/bancos.txt", .{tmp.sub_path});
    const downloads = try std.fmt.bufPrint(&b2, ".zig-cache/tmp/{s}/Downloads", .{tmp.sub_path});
    try t.expectEqualStrings(downloads, openDir(t.io, file, downloads, "H"));
    try t.expectEqualStrings("H", openDir(t.io, "", file, "H"));
}

test "settings round trip through the file" {
    var s: Settings = .{ .theme = .dark, .lang = .es, .log_open = true, .log_frac = 0.22, .search_scope = .all, .term_match = .contains, .show_null = true, .terms_scope = .table, .terms_keep_dash = true };
    s.setLastDir("C:\\pasta com espaço");
    s.setDefaultDir("D:\\bancos padrão");
    var tmp = t.tmpDir(.{});
    defer tmp.cleanup();
    var pb: [256]u8 = undefined;
    const path = try std.fmt.bufPrint(&pb, ".zig-cache/tmp/{s}/sub/zig-imgui.ini", .{tmp.sub_path});
    try s.save(t.io, path);
    const back = Settings.load(t.io, path);
    try t.expectEqual(.dark, back.theme);
    try t.expectEqual(.es, back.lang); // nao o padrao: prova que gravou
    try t.expect(back.log_open);
    try t.expectApproxEqAbs(@as(f32, 0.22), back.log_frac, 0.001);
    try t.expectEqual(.all, back.search_scope);
    try t.expectEqual(.contains, back.term_match);
    try t.expectEqual(.whole, Settings.parse("term_match=x\n").term_match); // padrao: valor inteiro
    try t.expect(back.show_null);
    // secao 22: os padroes da Pesquisa Avancada; arquivo antigo: Todas as tabelas, as duas linhas ignoradas
    try t.expect(back.terms_scope == .table and back.terms_keep_dash and !back.terms_keep_blank);
    const old_file = Settings.parse("theme=dark\n");
    try t.expect(old_file.terms_scope == .all and !old_file.terms_keep_blank and !old_file.terms_keep_dash);
    // padrao: busca em Todas as tabelas (item 18 a), NULL como celula vazia (arquivo de versao anterior tambem)
    try t.expectEqual(.all, Settings.parse("theme=dark\n").search_scope);
    try t.expectEqual(.table, Settings.parse("search_scope=table\n").search_scope); // a escolha salva continua valendo
    try t.expect(!Settings.parse("theme=dark\n").show_null);
    // a opcao "copiar com cabecalho" saiu (o menu da celula tem os dois itens): arquivo antigo com ela abre igual
    // e ela nao volta a ser gravada
    const old = Settings.parse("show_null=1\r\ncopy_header=1\r\nlast_dir=C:\\x\r\n");
    try t.expect(old.show_null);
    try t.expectEqualStrings("C:\\x", old.lastDir());
    var wb: [512]u8 = undefined;
    var w: Io.Writer = .fixed(&wb);
    try old.write(&w);
    try t.expect(std.mem.indexOf(u8, w.buffered(), "copy_header") == null);
    try t.expectEqual(.all, Settings.parse("search_scope=x\n").search_scope);
    // padrao: Log recolhido, 10%; fracao fora do limite volta para dentro
    try t.expect(!Settings.parse("").log_open);
    try t.expectEqual(default_log_frac, Settings.parse("").log_frac);
    try t.expectEqual(max_log_frac, Settings.parse("log_frac=0.9").log_frac);
    try t.expectEqual(default_log_frac, Settings.parse("log_frac=x").log_frac);
    try t.expectEqualStrings("C:\\pasta com espaço", back.lastDir());
    // 1.5.1: a pasta padrao do Abrir volta; arquivo antigo, sem a linha: vazia (Downloads)
    try t.expectEqualStrings("D:\\bancos padrão", back.defaultDir());
    try t.expectEqualStrings("", Settings.parse("theme=dark\nlast_dir=C:\\x\n").defaultDir());
    // arquivo ausente ou estranho: padroes
    try t.expectEqual(.system, Settings.load(t.io, "nao/existe.ini").theme);
    try t.expectEqual(.system, Settings.parse("theme=roxo\nlixo\n").theme);
    try t.expectEqual(.pt_br, Settings.load(t.io, "nao/existe.ini").lang); // portugues e o padrao (dono 07/12)
    try t.expectEqual(.es, Settings.parse("lang=es\n").lang);
    try t.expectEqual(.pt_br, Settings.parse("lang=klingon\n").lang);
    _ = isLight(.system, ""); // le o registro sem quebrar
    if (builtin.os.tag != .windows) try t.expect(!systemPrefersLight("Adwaita:dark") and systemPrefersLight("Adwaita"));
}

// 1.5.4 (dono 15/12): Preferencias > Geral > Linhas padrao: 100 num arquivo antigo, depois a escolhida (Ajustar a janela
// e "fit", como o Go); outro valor volta ao padrao
test "Default rows of Preferences > General: 100 in an older file, then the chosen one, Fit to window included" {
    try t.expectEqual(query.default_limit, Settings.parse("theme=dark\n").rows);
    for ([_]u32{ 50, query.fit_rows, 1000 }) |rows| {
        var wb: [512]u8 = undefined;
        var w: Io.Writer = .fixed(&wb);
        try (Settings{ .rows = rows }).write(&w);
        try t.expectEqual(rows, Settings.parse(w.buffered()).rows);
    }
    try t.expectEqual(query.default_limit, Settings.parse("rows=7\n").rows);
}
