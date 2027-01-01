// GUI Dear ImGui (cimgui + GLFW + OpenGL3): abre .accdb/.mdb/.sqlite/.duckdb, lista tabelas, pagina dados,
// roda SQL e exporta (banco inteiro, tabela ou resultado) para SQLite, DuckDB, Excel e CSV.
// Todo texto da tela vem dos catalogos de idioma (src/lang/*.zig, via i18n.tr/fmt).
// !T: Same core flows as python_pyqt6 (load database -> pick table -> grid), plus paging, free SQL and exports

const std = @import("std");
const ig = @import("cimgui");
const glfw = @import("zglfw");
const dbm = @import("db");
const dialog = @import("dialog.zig");
const platform = @import("platform.zig");
const build_options = @import("build_options");
const worker = dbm.worker;
const settings = dbm.settings;
const access = dbm.access;
const i18n = dbm.i18n;
const tr = i18n.tr;
const ExportKind = worker.ExportKind;
const glcc = platform.glcc;
// --capture (src/capture.zig, src/gui/capture_steps.zig e capture_frames.zig) so com zig build -Dcapture=true; o exe
// de producao nao o tem
const capture_on = build_options.capture;

// a interface em src/gui/, uma responsabilidade por arquivo
const style = @import("gui/style.zig");
const applyTheme = style.applyTheme;
const setupSizes = style.setupSizes;
const widgets = @import("gui/widgets.zig");
const font_size_100 = widgets.font_size_100;
const zstr = widgets.zstr;
const copyZ = widgets.copyZ;
const localizeImGui = widgets.localizeImGui;
const status = @import("gui/status.zig");
const session_log = &status.session_log;
const logEvent = status.logEvent;
const logStale = status.logStale;
const steps = @import("gui/capture_steps.zig");
const Capture = steps.Capture;
const frames = @import("gui/capture_frames.zig");
const Fbo = frames.Fbo;
const App = @import("gui/app.zig").App;
const terms_box_size = @import("gui/app.zig").terms_box_size;

// Backends do ImGui (imgui_impl_glfw/opengl3, compilados com IMGUI_IMPL_API=extern "C")
extern fn ImGui_ImplGlfw_InitForOpenGL(window: *anyopaque, install_callbacks: bool) bool;
extern fn ImGui_ImplGlfw_NewFrame() void;
extern fn ImGui_ImplGlfw_Shutdown() void;
extern fn ImGui_ImplOpenGL3_Init(glsl_version: [*:0]const u8) bool;
extern fn ImGui_ImplOpenGL3_NewFrame() void;
extern fn ImGui_ImplOpenGL3_RenderDrawData(draw_data: ?*anyopaque) void;
extern fn ImGui_ImplOpenGL3_Shutdown() void;

// src/shim.c: campos de structs que o translate-c deixa opacos
extern fn shim_io_setup() void;
extern fn shim_add_font(path: [*:0]const u8, size_pixels: f32) ?*ig.ImFont;
extern fn shim_merge_glyphs(path: [*:0]const u8, size_pixels: f32, ranges: [*]const ig.ImWchar) ?*ig.ImFont;
// juntados da fonte de simbolos: setas das paginas da aba Dados, a estrela das favoritas e o ✕ dos dialogos
// (spec_x_prefs, 16/12) (pares inicio-fim, 0 no fim)
const symbol_glyphs = [_]ig.ImWchar{ 0x25B6, 0x25B6, 0x25C0, 0x25C0, 0x2605, 0x2605, 0x2715, 0x2715, 0 };
extern fn shim_capture_setup() void;
extern fn shim_capture_frame(w: f32, h: f32) void;

pub fn glProc(comptime T: type, name: [*:0]const u8) !T {
    return @ptrCast(glfw.getProcAddress(name) orelse return error.APIUnavailable);
}

// As poucas funcoes do OpenGL que o programa chama (o backend do ImGui carrega as dele); pelo GLFW, igual no
// Windows e no Linux
const Gl = struct {
    viewport: *const fn (c_int, c_int, c_int, c_int) callconv(glcc) void,
    clearColor: *const fn (f32, f32, f32, f32) callconv(glcc) void,
    clear: *const fn (c_uint) callconv(glcc) void,
    readPixels: *const fn (c_int, c_int, c_int, c_int, c_uint, c_uint, [*]u8) callconv(glcc) void,
    // a textura do icone do Sobre
    genTextures: *const fn (c_int, *c_uint) callconv(glcc) void,
    bindTexture: *const fn (c_uint, c_uint) callconv(glcc) void,
    texParameteri: *const fn (c_uint, c_uint, c_int) callconv(glcc) void,
    texImage2D: *const fn (c_uint, c_int, c_int, c_int, c_int, c_int, c_uint, c_uint, [*]const u8) callconv(glcc) void,

    fn load() !Gl {
        return .{
            .viewport = try glProc(@FieldType(Gl, "viewport"), "glViewport"),
            .clearColor = try glProc(@FieldType(Gl, "clearColor"), "glClearColor"),
            .clear = try glProc(@FieldType(Gl, "clear"), "glClear"),
            .readPixels = try glProc(@FieldType(Gl, "readPixels"), "glReadPixels"),
            .genTextures = try glProc(@FieldType(Gl, "genTextures"), "glGenTextures"),
            .bindTexture = try glProc(@FieldType(Gl, "bindTexture"), "glBindTexture"),
            .texParameteri = try glProc(@FieldType(Gl, "texParameteri"), "glTexParameteri"),
            .texImage2D = try glProc(@FieldType(Gl, "texImage2D"), "glTexImage2D"),
        };
    }
};
pub var gl: Gl = undefined;

// O icone do app no Sobre, como o Python: a textura do icone que o exe embute (o da janela), no tamanho de
// about.icon; 0 = sem icone (Linux). shortcut: the texture lives until the window closes, nothing frees it before
fn aboutIcon(gpa: std.mem.Allocator, size: u32) ig.ImTextureID {
    const rgba = gpa.alloc(u8, @as(usize, size) * size * 4) catch return 0;
    defer gpa.free(rgba);
    if (!platform.appIcon(rgba, size)) return 0;
    const tex_2d = 0x0DE1; // GL_TEXTURE_2D
    var tex: c_uint = 0;
    gl.genTextures(1, &tex);
    gl.bindTexture(tex_2d, tex);
    gl.texParameteri(tex_2d, 0x2801, 0x2601); // GL_TEXTURE_MIN_FILTER = GL_LINEAR
    gl.texParameteri(tex_2d, 0x2800, 0x2601); // GL_TEXTURE_MAG_FILTER = GL_LINEAR
    gl.texImage2D(tex_2d, 0, 0x8058, @intCast(size), @intCast(size), 0, 0x1908, 0x1401, rgba.ptr); // RGBA8, RGBA, UNSIGNED_BYTE
    return tex;
}

pub const app_title = dbm.about.window_title; // "mdb2sql <versao> - Zig": janela e caixas de mensagem

pub var main_io: ?std.Io = null; // para a caixa de mensagem do Linux (zenity) e para abrir links

// Abre no navegador padrao so os links fixos do Sobre (about.allowedLink); qualquer outro texto e ignorado
pub fn openLink(url: []const u8) void {
    const safe = dbm.about.allowedLink(url) orelse return;
    platform.openUrl(main_io orelse return, safe);
}

fn messageBox(text_utf8: []const u8, icon: platform.Icon) void {
    platform.messageBox(main_io, app_title, text_utf8, icon);
}

// Panico (checagem de seguranca do ReleaseSafe): grava o motivo e a pilha (crashlog.zig) e mostra a mensagem antes de
// encerrar, em vez de sumir calado
pub const panic = std.debug.FullPanic(panicBox);

fn panicBox(msg: []const u8, ret_addr: ?usize) noreturn {
    dbm.crashlog.panicked(msg, ret_addr orelse @returnAddress());
    var buf: [1200]u8 = undefined;
    messageBox(i18n.fmt(&buf, "err_internal", .{msg}), .err);
    std.debug.defaultPanic(msg, ret_addr);
}

// O tratador de falha do Zig no Windows e vectored: via a excecao antes do __try/__except de quem falhou e derrubava
// o programa (saida 3) com um acesso invalido que o driver OpenGL da Intel trata sozinho. No Windows ele fica desligado
// e a queda e registrada pelo filtro do que ninguem tratou (crashlog.watchUnhandled, em run); no Linux fica o do Zig.
pub const std_options: std.Options = .{ .enable_segfault_handler = !platform.is_windows and std.debug.default_enable_segfault_handler };

// Linux: falha de memoria (tambem no DuckDB e no sqlite_scanner), pega pelo tratador de sinal do Zig: grava o motivo e
// a pilha e segue o padrao (stderr e saida 3)
pub const debug = struct {
    pub fn handleSegfault(addr: ?usize, name: []const u8, ctx: ?std.debug.CpuContextPtr) noreturn {
        dbm.crashlog.faulted(addr, name, ctx);
        std.debug.defaultHandleSegfault(addr, name, ctx);
    }
};

var dropped: [1024:0]u8 = @splat(0); // caminho solto na janela (callback do GLFW)

fn onDrop(_: *glfw.Window, count: i32, paths: [*][*:0]const u8) callconv(.c) void {
    if (count < 1) return;
    copyZ(&dropped, std.mem.span(paths[0]));
}

fn showUsage() void {
    std.debug.print("{s}", .{tr("usage")});
    if (!build_options.console) messageBox(tr("usage"), .info);
}

pub fn main(init: std.process.Init) void {
    main_io = init.io;
    run(init) catch |e| {
        // sem console no release: o motivo aparece numa caixa, nao some calado
        var buf: [512]u8 = undefined;
        const hint = if (e == error.APIUnavailable or e == error.VersionUnavailable or e == error.PlatformError) tr("err_opengl") else "";
        messageBox(i18n.fmt(&buf, "err_start", .{ i18n.errText(e), hint }), .err);
        std.process.exit(1);
    };
    if (capture_on and capture_failed) std.process.exit(2);
}

// Abre o GLFW no sistema de janelas decidido por display.decide. Devolve o texto do aviso quando ficou no Wayland
// por reserva; sem X11 e sem Wayland, mensagem no stderr e saida 3.
fn initLinuxDisplay(a: std.mem.Allocator, io: std.Io, env: anytype) !?dbm.display.Warning {
    const display = dbm.display;
    var missing: std.ArrayList([]const u8) = .empty;
    const x_display = env.get("DISPLAY");
    const has_display = if (x_display) |d| d.len > 0 else false;
    if (has_display) for (display.x11_libs) |lib| if (!platform.libLoads(lib)) try missing.append(a, lib);
    const d = display.decide(.{ .user = env.get("MDB2SQL_DISPLAY"), .display = x_display, .wayland_display = env.get("WAYLAND_DISPLAY") }, missing.items);
    var warn = d.warn;
    openBackend(d.backend) catch |e| {
        const fb = d.fallback orelse return noWindow(e);
        openBackend(fb) catch |e2| return noWindow(e2);
        // DISPLAY definido mas o X11 nao abriu (servidor fora do ar): Wayland por reserva, com aviso
        warn = true;
        try missing.append(a, try std.fmt.allocPrint(a, "X11 (DISPLAY={s}: {t})", .{ x_display.?, e }));
    };
    if (!warn) return null;
    var os_buf: [4096]u8 = undefined;
    const os_release = std.Io.Dir.cwd().readFile(io, "/etc/os-release", &os_buf) catch
        std.Io.Dir.cwd().readFile(io, "/usr/lib/os-release", &os_buf) catch "";
    return display.warning(os_release, !has_display, missing.items);
}

fn openBackend(b: dbm.display.Backend) !void {
    try glfw.initHint(.platform, if (b == .x11) glfw.Platform.x11 else glfw.Platform.wayland);
    try glfw.init();
}

fn noWindow(e: anyerror) noreturn {
    var buf: [600]u8 = undefined;
    std.debug.print("{s}", .{i18n.fmt(&buf, "display_none", .{ e, dbm.display.help_url })});
    std.process.exit(3);
}

fn run(init: std.process.Init) !void {
    var app: App = .{ .gpa = init.gpa, .io = init.io, .db = .init(init.gpa), .slot = undefined };
    const arena = init.arena.allocator();
    widgets.log_gpa = init.gpa;
    defer session_log.deinit(init.gpa);
    // uma queda grava o motivo e a pilha ao lado do zig-imgui.ini (crashlog.zig)
    const prefs_path = try settings.prefsPath(arena, @import("builtin").os.tag, init.environ_map);
    if (prefs_path) |p| dbm.crashlog.setDir(std.fs.path.dirname(p) orelse "");
    if (platform.is_windows) dbm.crashlog.watchUnhandled();
    dbm.crashlog.guardStack(); // pilha para o registro de um estouro de pilha nesta thread

    // Arquivos que vem junto do programa (pasta do exe): extensao sqlite e mdbtools/
    const exe_dir = std.process.executableDirPathAlloc(init.io, arena) catch "";
    const sqlite_ext = try std.fs.path.join(arena, &.{ exe_dir, "sqlite_scanner.duckdb_extension" });
    if (std.Io.Dir.cwd().access(init.io, sqlite_ext, .{})) |_| app.db.sqlite_ext = sqlite_ext else |_| {}
    // temporarios (SQLite convertido do Access, CSVs do mdbtools), na subpasta access.userSubdir: a pasta temporaria do
    // usuario, senao a do sistema; por ultimo (access.pickTempDir) a pasta do arquivo de origem. Os de um programa
    // que caiu sao apagados aqui (os da pasta do original, ao abrir o arquivo)
    const env = init.environ_map;
    const user_tmp = env.get("TEMP") orelse env.get("TMP") orelse env.get("TMPDIR") orelse "";
    const sys_tmp = if (platform.is_windows) try std.fs.path.join(arena, &.{ env.get("SystemRoot") orelse "C:\\Windows", "Temp" }) else "/tmp";
    var temp_dirs: std.ArrayList([]const u8) = .empty;
    var stale: usize = 0;
    for ([_][]const u8{ user_tmp, sys_tmp }) |dir| {
        if (dir.len == 0 or std.mem.eql(u8, dir, user_tmp) and temp_dirs.items.len > 0) continue;
        var sub: [access.temp_subdir.len + 11]u8 = undefined;
        try temp_dirs.append(arena, try std.fs.path.join(arena, &.{ dir, access.userSubdir(&sub) }));
        stale += access.cleanupStale(init.io, temp_dirs.getLast());
        // as sobras das versoes de antes da 1.5.11, na pasta com um nome so
        if (!platform.is_windows) stale += access.cleanupStale(init.io, try std.fs.path.join(arena, &.{ dir, access.temp_subdir }));
    }
    app.slot = .{ .db = &app.db, .gpa = init.gpa, .env = .{ .io = init.io, .access = .{
        .forced = init.environ_map.get("MDB2SQL_ACCESS_READER") orelse "",
        .tools_dir = try std.fs.path.join(arena, &.{ exe_dir, "mdbtools" }),
        .temp_dirs = temp_dirs.items,
    } } };
    defer app.deinit();
    app.gtk_theme = init.environ_map.get("GTK_THEME") orelse "";
    app.user_dirs = try settings.userDirs(arena, @import("builtin").os.tag, init.environ_map, settings.systemDownloads(arena, init.io, init.environ_map));

    // Argumentos: caminho do banco e estado inicial opcional
    const args = try init.minimal.args.toSlice(arena);
    // --capture: auxiliar de teste (README-BUILD.txt); nao le nem grava as configuracoes salvas
    const capture_opts: ?dbm.capture.Options = if (capture_on) (dbm.capture.parse(args) catch return showUsage()) else null;
    if (capture_opts == null) if (prefs_path) |p| {
        app.prefs_path = p;
        app.prefs = settings.Settings.load(init.io, app.prefs_path);
    };
    i18n.lang = app.prefs.lang;
    // o Log abre sempre fechado (item 18 d); a aba Dados e a Pesquisa Avançada, cada uma com o seu padrao; a caixa vazia
    const at_start = dbm.screen.start(&app.prefs);
    app.scope = at_start.scope;
    app.terms_match = at_start.terms_match;
    app.terms_scope = at_start.terms_scope;
    app.terms_ignore = at_start.terms_ignore;
    app.limit = at_start.rows; // Linhas de Preferencias > Geral (1.5.4)
    app.terms_text = try init.gpa.alloc(u8, terms_box_size + 1);
    @memset(app.terms_text, 0);
    var theme = app.prefs.theme;
    var i: usize = 1;
    while (i < args.len) : (i += 1) {
        const arg = args[i];
        if (!std.mem.startsWith(u8, arg, "-")) {
            app.setPath(arg);
        } else if (std.mem.eql(u8, arg, "--about")) {
            app.want_about = true;
        } else {
            i += 1;
            if (i >= args.len) return showUsage();
            const value = args[i];
            if (std.mem.eql(u8, arg, "--table")) {
                app.start_table = value;
            } else if (std.mem.eql(u8, arg, "--sql")) {
                copyZ(&app.sql, value);
            } else if (std.mem.eql(u8, arg, "--search")) {
                app.start_search = value;
            } else if (std.mem.eql(u8, arg, "--cell")) {
                // ROW,COL a partir de 1, como aparecem na grade
                const comma = std.mem.indexOfScalar(u8, value, ',') orelse return showUsage();
                const row = std.fmt.parseInt(usize, value[0..comma], 10) catch return showUsage();
                const col = std.fmt.parseInt(usize, value[comma + 1 ..], 10) catch return showUsage();
                if (row == 0 or col == 0) return showUsage();
                app.start_cell = .{ row - 1, col - 1 };
            } else if (std.mem.eql(u8, arg, "--theme")) {
                theme = std.meta.stringToEnum(settings.Theme, value) orelse return showUsage();
            } else if (std.mem.eql(u8, arg, "--lang")) {
                i18n.lang = std.meta.stringToEnum(i18n.Lang, value) orelse return showUsage();
            } else if (std.mem.eql(u8, arg, "--export")) {
                app.start_export = std.meta.stringToEnum(ExportKind, value) orelse return showUsage();
            } else if (std.mem.eql(u8, arg, "--db")) {
                app.setPath(value);
            } else if (capture_on and std.mem.eql(u8, arg, "--capture")) {
                // lido por dbm.capture.parse (sem -Dcapture=true e opcao desconhecida)
            } else if (std.mem.eql(u8, arg, "--menu")) {
                app.start_menu = std.meta.stringToEnum(@typeInfo(@FieldType(App, "start_menu")).optional.child, value) orelse return showUsage();
            } else return showUsage();
        }
    }
    if (app.path[0] == 0) if (init.environ_map.get("MDB2SQL_DB_PATH")) |p| app.setPath(p);
    app.want_open = app.path[0] != 0;
    app.start_sql = app.want_open and app.sql[0] != 0;
    if (capture_opts != null and app.start_table.len == 0) app.start_table = dbm.capture.first_table;
    app.capture_mode = capture_opts != null;
    logStale(stale); // ja no idioma da tela

    // Linux: X11 (XWayland, se houver) antes do Wayland nativo (REGRA_X11, src/display.zig). No Wayland o GLFW decora a
    // janela pelo libdecor, que carrega o GTK; no WSLg recem-reiniciado o programa caiu 2 vezes dentro dele.
    if (platform.is_windows) try glfw.init() else if (try initLinuxDisplay(arena, init.io, init.environ_map)) |w| {
        app.display_warning = w;
        logEvent(.warn, w.text()); // no log as 3 linhas viram uma
    }
    defer glfw.terminate();
    glfw.windowHint(.context_version_major, 3);
    glfw.windowHint(.context_version_minor, 3);
    glfw.windowHint(.opengl_profile, .opengl_core_profile);
    if (capture_opts != null) glfw.windowHint(.visible, false); // nada aparece na tela do usuario
    // por dentro: a janela de 1280x800 com a moldura do Windows (16x39), a do Go; igual nas 4
    const window = try glfw.Window.create(1264, 761, app_title, null, null);
    defer window.destroy();
    glfw.makeContextCurrent(window);
    glfw.swapInterval(if (capture_opts != null) 0 else 1);
    _ = glfw.setDropCallback(window, onDrop);
    if (platform.is_windows) app.hwnd = @ptrCast(glfw.getWin32Window(window));
    app.window = window;
    gl = try Gl.load();
    // o driver OpenGL carregado com o contexto pode ter trocado o filtro: instala o nosso de novo (encadeado)
    if (platform.is_windows) dbm.crashlog.watchUnhandled();

    _ = ig.igCreateContext(null);
    defer ig.igDestroyContext(null);
    shim_io_setup();
    localizeImGui();
    const scale = window.getContentScale()[0];
    widgets.ui_scale = scale;
    setupSizes(scale);
    applyTheme(settings.isLight(theme, app.gtk_theme), app.hwnd);
    // Segoe UI (Windows) ou DejaVu/Noto Sans (Linux) quando existe (acentos legiveis); senao fica a fonte embutida
    // do ImGui. O ImGui mede a altura da linha (no Segoe UI, 1.33x a letra): 18.6 = letra de 14 px, a do Go/Wails
    // (com 16 ficava em 12 px, pequena); titulos seguem proporcionais (FontSizeBase)
    // Os glifos (acentos, setas U+2190-21FF) entram no atlas sob demanda (fontes dinamicas do Dear ImGui 1.92+)
    // (as abas na mesma letra, um tamanho acima e no peso normal: dono 10/12, sem a semibold)
    for (platform.fonts) |font| {
        if (std.Io.Dir.cwd().access(init.io, font, .{})) |_| {
            _ = shim_add_font(font, font_size_100 * scale);
            // a estrela das favoritas (U+2605) e as setas das paginas (U+25B6, U+25C0) de outra fonte, juntada a esta
            for (platform.star_fonts) |star| if (std.Io.Dir.cwd().access(init.io, star, .{})) |_| {
                _ = shim_merge_glyphs(star, font_size_100 * scale, &symbol_glyphs);
                break;
            } else |_| {};
            break;
        } else |_| {}
    } else ig.igGetStyle().*.FontScaleDpi = scale;

    // no --capture o GLFW nao entrega mouse nem teclado reais ao ImGui
    if (!ImGui_ImplGlfw_InitForOpenGL(window, capture_opts == null)) return error.PlatformError;
    defer ImGui_ImplGlfw_Shutdown();
    if (!ImGui_ImplOpenGL3_Init("#version 330")) return error.APIUnavailable;
    defer ImGui_ImplOpenGL3_Shutdown();
    app.about_icon = aboutIcon(init.gpa, @intFromFloat(dbm.about.icon(true, scale).size));
    var capture: ?Capture = null;
    if (capture_on) if (capture_opts) |o| {
        shim_capture_setup();
        try std.Io.Dir.cwd().createDirPath(init.io, o.out_dir);
        const save_type = if (init.environ_map.get("MDB2SQL_CAPTURE_SAVE")) |v| std.meta.stringToEnum(dialog.SaveType, v) else null;
        capture = .{ .out_dir = o.out_dir, .fbo = try Fbo.load(), .save_type = save_type };
        capture.?.terms_file = init.environ_map.get("MDB2SQL_CAPTURE_TERMS") orelse "";
        capture.?.dialog = if (init.environ_map.get("MDB2SQL_CAPTURE_DIALOG")) |v| std.mem.eql(u8, v, "1") else false;
        capture.?.only = init.environ_map.get("MDB2SQL_CAPTURE_ONLY") orelse "";
    };
    defer if (capture_on) if (capture) |*c| {
        c.fbo.deinit();
        if (c.failed != null or c.wrong.items.len > 0) capture_failed = true;
        c.report(init.gpa, init.io);
    };

    // parado (sem trabalho em curso e alguns quadros depois do ultimo evento) espera um evento ou 250 ms, em vez de
    // redesenhar 60 vezes por segundo (revisao 30/11); o cursor que pisca e os textos com hora seguem a 4 quadros/s
    var idle: dbm.screen.Idle = .{};
    var drawn = false; // o 1o quadro ja foi desenhado
    while (!app.quit) {
        // a instancia DuckDB do programa nasce aqui, na thread da UI, depois do 1o quadro na tela (a janela nao espera
        // por ela) e antes de qualquer trabalho: update so dispara trabalhos com ela de pe (ver db.zig)
        if (drawn and app.db.conn == null) try app.db.start();
        var waited: ?f64 = null; // veio um evento antes dos 250 ms: alguns quadros cheios para assentar (Idle.frame)
        if (idle.waits(app.slot.busy(), capture != null)) {
            const t0 = glfw.getTime();
            glfw.waitEventsTimeout(0.25);
            waited = glfw.getTime() - t0;
        } else glfw.pollEvents();
        idle.frame(waited);
        // X da janela e Alt+F4: a mesma saida de Arquivo > Sair (Voltar mantem o programa aberto)
        if (window.shouldClose()) {
            window.setShouldClose(false);
            app.requestExit();
        }
        if (dropped[0] != 0) {
            // abrindo um arquivo: o arrastado e ignorado, como o Abrir... (ele trocava o arquivo que acabou de abrir)
            if (!app.opening()) {
                ig.igClearActiveID(); // a caixa do caminho com o foco regravava o texto dela por cima
                app.setPath(zstr(&dropped));
                app.want_open = true;
            }
            dropped[0] = 0;
        }
        if (capture_on) if (capture) |*c| c.before(&app);
        app.update();

        ImGui_ImplOpenGL3_NewFrame();
        ImGui_ImplGlfw_NewFrame();
        if (capture_on) if (capture) |*c| {
            const sz = c.size();
            shim_capture_frame(@floatFromInt(sz[0]), @floatFromInt(sz[1]));
        };
        ig.igNewFrame();
        app.draw();
        ig.igRender();

        var fb = window.getFramebufferSize();
        if (capture_on) if (capture) |*c| {
            const sz = c.size();
            try c.fbo.use(sz[0], sz[1]);
            fb = .{ @intCast(sz[0]), @intCast(sz[1]) };
        };
        gl.viewport(0, 0, fb[0], fb[1]);
        gl.clearColor(0.1, 0.1, 0.1, 1);
        gl.clear(0x4000); // GL_COLOR_BUFFER_BIT
        ImGui_ImplOpenGL3_RenderDrawData(ig.igGetDrawData());
        drawn = true;
        if (capture_on) if (capture) |*c| {
            if (c.after(&app, init.io)) break;
            continue; // janela invisivel: nada para mostrar
        };
        window.swapBuffers();
    }
}

pub var capture_failed = false; // --capture terminou com erro (detalhe em <pasta>/capture_error.txt)
