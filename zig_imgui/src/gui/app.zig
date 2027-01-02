// O App: os campos (o estado da tela), a ligacao dos metodos aos arquivos de src/gui/ (cada `pub const x = m.x;`
// mantem a chamada app.x()) e a montagem do quadro: a barra de cima, as abas, a aba SQL, o Log e a barra de baixo

const std = @import("std");
const ig = @import("cimgui");
const glfw = @import("zglfw");
const dbm = @import("db");
const query = dbm.query;
const worker = dbm.worker;
const settings = dbm.settings;
const access = dbm.access;
const i18n = dbm.i18n;
const tr = i18n.tr;
const ExportKind = worker.ExportKind;
const capture_on = @import("build_options").capture;
const widgets = @import("widgets.zig");
const style = @import("style.zig");
const status = @import("status.zig");
const grid = @import("grid.zig");
const menu = @import("menu.zig");
const dialogs = @import("dialogs.zig");
const exporting = @import("exporting.zig");
const sidebar = @import("sidebar.zig");
const data_tab = @import("data_tab.zig");
const terms_tab = @import("terms_tab.zig");
const jobs = @import("jobs.zig");
const actions = @import("actions.zig");
const state = @import("state.zig");
const Marks = dbm.marks.Marks;
const Msg = status.Msg;
const PrefsWindow = dialogs.PrefsWindow;
const plainEnter = widgets.plainEnter;
const px = widgets.px;
const sameWidth = widgets.sameWidth;
const sizedButton = widgets.sizedButton;
const tabItem = widgets.tabItem;
const textWidth = widgets.textWidth;
const idLabel = widgets.idLabel;
const log_pad_y = status.log_pad_y;
const GridSel = grid.GridSel;
const drawGrid = grid.drawGrid;

const Tab = enum { data, schema, sql, terms };

// Caixa da aba Termos: 1 MiB (uma coluna do Excel com dezenas de milhares de termos)
// shortcut: a fixed box, text beyond 1 MiB is not accepted; grow it with ImGuiInputTextFlags_CallbackResize if needed
pub const terms_box_size = 1 << 20;

// 0,15 s com a grade da mesma altura antes de Ajustar a janela medir de novo (como Python e Go)
const fit_delay = 0.15;

// Busca em todas as tabelas: o termo buscado e as tabelas com linhas (hits do gpa)
const Global = struct { term: [256:0]u8, hits: []worker.Hit };

// A tabela aberta pela lista de Todas as tabelas (pickGlobal): o termo daquela lista (a seta de voltar, dono 16/12, pedido
// 100), o escopo e a caixa de antes do clique e se o pedido dele (o .select ou o .reload da mesma tabela) ainda nao chegou:
// se ele falha, escopo e caixa voltam (revisao 16/12, R4-3)
const ListPick = struct { table: usize, term: [256:0]u8, scope: settings.SearchScope, box: [256:0]u8, pending: bool = true };

// Pergunta aberta ao sair do programa: exportacao em andamento (Voltar / Sair) ou Access convertido e nao salvo
// (Salvar / Voltar / Sair)
pub const ExitAsk = enum { export_running, unsaved };
// Arquivo > Salvar (pasta do original) e Salvar como... (ultima pasta em que o usuario salvou ou exportou)
pub const SaveMode = enum { save, save_as };
// Exportar a tabela com busca ou filtro: a tabela inteira ou so as linhas encontradas; o resultado da Pesquisa Avancada com
// linhas marcadas (exportar e Copiar Dados): todas as encontradas (whole) ou so as marcadas
pub const ExportScope = enum { whole, found, marked };
// O que espera essa resposta na Pesquisa Avancada
pub const MarkedAsk = union(enum) { copy, report: ExportKind };
// Um clique nas etapas da Pesquisa Avancada: Voltar, a linha da etapa (editar) ou o x dela (tirar)
pub const StepAsk = union(enum) { back, edit: usize, remove: usize };

pub const App = struct {
    gpa: std.mem.Allocator,
    io: std.Io,
    db: dbm.Db,
    slot: worker.Slot, // consultas rodam fora da thread da UI; slot.db aponta para `db`
    busy_since: f64 = 0,
    hwnd: ?*anyopaque = null,
    window: ?*glfw.Window = null, // titulo com o arquivo aberto
    status: Msg = .{},
    prefs: settings.Settings = .{},
    prefs_path: []const u8 = "",
    gtk_theme: []const u8 = "",
    user_dirs: settings.UserDirs = .{}, // Downloads e a pasta do usuario (onde o Arquivo > Abrir comeca)

    path: [1024:0]u8 = @splat(0),
    loaded_path: [1024:0]u8 = @splat(0), // arquivo aberto agora (pasta padrao dos dialogos de salvar)
    source: ?dbm.Source = null,
    counts: []u64 = &.{}, // linhas por tabela, mesma ordem de db.table_names (vazio ate o trabalho .counts voltar)
    counts_due: bool = false, // o arquivo abriu e as contagens dele ainda nao foram pedidas
    table_filter: [128:0]u8 = @splat(0),
    table_filter_applied: [128:0]u8 = @splat(0), // o que filtra a lista: o texto da caixa 300 ms depois da ultima tecla
    table_filter_wait: dbm.gridtools.Debounce = .{},
    filter_scratch: std.ArrayList(u8) = .empty, // nome de tabela em forma de busca (reaproveitado a cada quadro)
    tables_w: f32 = 0, // largura inicial do painel das tabelas (0 = calcular)
    tables_win_w: f32 = 0, // largura da janela no quadro anterior: mudou, a lista volta para dentro dos limites
    opened: u32 = 0, // arquivos abertos na sessao (ID do painel das tabelas)

    // Access aberto = SQLite temporario. Fechar, abrir outro e Reabrir o apagam sem perguntar; so ao sair do programa,
    // e so se ele nao foi salvo (Arquivo > Salvar), a UI pergunta
    converted: ?struct { tmp: access.TempPath, source: [1024:0]u8, saved: bool = false } = null,
    exit_ask: ?ExitAsk = null, // pergunta de saida aberta
    exit_save: bool = false, // "Salvar" na pergunta de saida: o programa fecha quando o arquivo estiver salvo
    saving: bool = false, // a exportacao em andamento e um Salvar (no fim o Access conta como salvo)
    want_save: ?SaveMode = null, // abre a caixa de salvar quando nenhum trabalho roda
    want_close: bool = false, // Arquivo > Fechar
    open_request: [1024:0]u8 = @splat(0), // arquivo pedido no open em andamento (o Access, mesmo abrindo o SQLite salvo)
    opened_file: [1024:0]u8 = @splat(0), // arquivo que o banco tem aberto (o SQLite salvo, quando reaproveitado)
    save_dir: [1024:0]u8 = @splat(0), // ultima pasta em que o usuario salvou ou exportou nesta sessao
    quit: bool = false,
    capture_mode: bool = false, // --capture (auxiliar de teste)
    // Linux sem X11: aviso da abertura (texto copiavel, terminado em 0); null = sem aviso
    display_warning: ?dbm.display.Warning = null,
    display_cmd: [320:0]u8 = @splat(0), // o comando de instalacao, na caixa selecionavel
    display_shown: bool = false,
    display_dismiss: bool = false, // --capture: fecha o aviso no passo seguinte

    selected: ?usize = null,
    schema: ?dbm.Grid = null,
    col_names: []const []const u8 = &.{}, // vive na arena de schema
    data: ?dbm.Grid = null,
    search: [256:0]u8 = @splat(0),
    search_wait: dbm.gridtools.Debounce = .{}, // a busca roda 300 ms depois da ultima tecla (Enter: na hora)
    scope: settings.SearchScope = .table, // escopo atual da busca (o padrao vem das configuracoes)
    global: ?Global = null, // resultado da busca em todas as tabelas
    list_pick: ?ListPick = null, // a tabela aberta pela lista de Todas as tabelas (a seta de voltar a ela)
    sort_col: ?usize = null,
    sort_desc: bool = false,
    // Linhas: 50 / 100 / 500 / 1000 ou query.fit_rows (Ajustar a janela); comeca em Preferencias > Geral (main.zig)
    limit: u32 = query.default_limit,
    // Ajustar a janela (dono 15/12, 1.5.4): as linhas que cabem na grade da aba Dados, do SQL e da Pesquisa Avancada,
    // medidas no ultimo quadro em que ela apareceu (0: nunca); outra medida pede de novo quando a altura para (fit_wait)
    fit_data: u32 = 0,
    fit_sql: u32 = 0,
    fit_terms: u32 = 0,
    fit_wait: dbm.gridtools.Debounce = .{ .delay = fit_delay },
    shown_rows: u32 = query.default_limit, // as linhas pedidas pela pagina da aba Dados na tela (as paginas contam com elas)
    // a escolha de Linhas (numero ou fit_rows) dessa pagina e a do pedido em andamento: a recarga que falha volta a ela
    // (revisao 16/12, OC-2: o limite novo com a pagina das linhas antigas pulava linhas)
    shown_limit: u32 = query.default_limit,
    asked_limit: u32 = query.default_limit,
    terms_rows: u32 = query.default_limit, // as pedidas pela grade da Pesquisa Avancada na tela
    page: u64 = 0, // pagina da aba Dados (0 = a primeira); as marcadas ficam fora dela, no topo
    // ◀ ▶ (state.turnPage): a 1a linha da pagina pedida, ao lado da da tela; null: page x as linhas do pedido. Outra
    // pagina pedida (pagina 1, Ajustar a janela, outra tabela ou arquivo, a ultima que existe) a tira; a recarga que falha
    // a poe na 1a linha da tela (restoreApplied)
    page_at: ?u64 = null,
    total: u64 = 0,
    // busca que vale para as linhas na tela (a caixa de busca pode ter texto ainda nao aplicado)
    applied_search: [256:0]u8 = @splat(0),
    // a pesquisa que deu erro: a caixa com o foco regrava o texto dela, e sem isto a pesquisa falhava de novo a cada 300 ms
    failed_search: [256:0]u8 = @splat(0),
    found: u64 = 0, // as linhas que casam com a busca e os filtros, sem olhar as marcadas (worker.Out.found)
    // Filtros coluna = valor exato (clique direito na celula), somados com AND na consulta ao banco.
    // `column` aponta para col_names e `value` e do gpa; a lista so muda sem trabalho rodando (o pedido a le).
    filters: std.ArrayList(query.Criterion) = .empty,
    want_filter: ?struct { col: usize, value: ?[]u8 } = null, // novo filtro pedido (valor do gpa; null = NULL)
    want_unfilter: ?usize = null, // remover o filtro de indice N
    want_clear_filters: bool = false,
    // Linhas marcadas (item 31), por tabela, enquanto o arquivo estiver aberto (o pedido em andamento tem copias: worker.Slot)
    marks: Marks = .{},
    data_key: ?query.RowKey = null, // identidade de linha da tabela aberta
    marked_top: usize = 0, // as primeiras linhas de `data` sao as marcadas
    only_marked: bool = false, // Exibir > So as linhas marcadas (a caixa "So as marcadas")
    // o que a grade `data` mostra de fato (so muda quando a pagina chega, dono 10/12): a linha de baixo e o numero das
    // linhas leem estes, nao `page` e `only_marked`, que ja valem o pedido em andamento
    shown_offset: u64 = 0,
    shown_only: bool = false,
    // os filtros (valores do gpa) e a ordem das linhas da tela: a recarga dela que falha volta a eles (PR 35)
    applied_filters: std.ArrayList(query.Criterion) = .empty,
    applied_sort_col: ?usize = null,
    applied_sort_desc: bool = false,
    want_mark: ?usize = null, // marcar ou desmarcar esta linha da grade de Dados
    want_unmark_all: bool = false,

    // Aba Termos (item 32)
    terms_text: []u8 = &.{}, // a caixa (terms_box_size + 1 bytes do gpa, terminada em 0)
    terms_box: c_int = 0, // outro texto posto na caixa pelo programa: outro ID, o ImGui le o texto de novo (boxChanged)
    focus_terms: bool = false, // o foco na caixa dos termos no proximo quadro
    steps: dbm.steps.Steps = .{}, // as etapas ja pesquisadas e o alvo Nova pesquisa | No resultado
    want_step: ?StepAsk = null, // Voltar ou um clique na linha de uma etapa
    // as linhas marcadas das achadas, separadas das da aba Dados; "So as marcadas" desta grade e o que ela mostra de fato
    term_marks: Marks = .{},
    terms_only_marked: bool = false,
    terms_shown_only: bool = false,
    want_term_mark: ?usize = null, // marcar ou desmarcar esta linha da grade das achadas
    want_term_unmark: bool = false, // desmarcar todas as desta tabela
    ask_terms: ?MarkedAsk = null, // pergunta aberta: todas as encontradas ou so as marcadas
    copy_scope: ?ExportScope = null, // a resposta dela, usada pelo proximo Copiar Dados
    terms_wrap_h: f32 = 0, // o que o resumo e a contagem das achadas quebraram de linha no ultimo quadro (janela estreita)
    terms_counted: [2]usize = .{ 0, 0 }, // termos sem os repetidos e os repetidos da caixa (refeito ao editar)
    terms_share: [3]f32 = .{ 1, 1, 1 }, // dono 13/12: os pesos de pesquisa, achou e nao achou (as divisorias)
    sql_box_h: f32 = 100, // dono 13/12: a caixa do SQL (px a 100%), a divisoria embaixo dela a estica
    terms_lines: usize = 0, // as linhas da caixa: "N linhas de entrada" (secao 22)
    terms_match: settings.TermMatch = .whole, // Exato | Contem (padrao em Configuracoes)
    // Tabela atual | Todas as tabelas: o padrao da Pesquisa Avancada (Configuracoes > Preferencias..., inicial Todas as
    // tabelas: itens 17 e 22), nunca o escopo padrao da aba Dados; e as linhas que nao viram termo
    terms_scope: settings.SearchScope = .all,
    terms_ignore: dbm.terms.Ignore = .{},
    prefs_open: ?PrefsWindow = null, // a janela de Preferencias aberta (secao 22)
    want_pick_default_dir: bool = false, // Preferencias: o Escolher... da pasta padrao (a caixa abre no update)
    terms_res: ?dbm.terms.Result = null, // resultado mostrado
    terms_hit: usize = 0, // tabela escolhida na lista (indice em terms_res.tables)
    terms_grid: ?dbm.Grid = null, // as linhas achadas da tabela escolhida (so as colunas dela, item 19 d)
    terms_sel: GridSel = .{},
    terms_left: bool = false, // a lista pediu outra tabela que a da grade: a que vier comeca de novo (A, B e A de novo)
    terms_seconds: f64 = 0, // tempo da ultima pesquisa
    want_terms: bool = false, // Pesquisar termos (botao, Ctrl+Enter)
    want_terms_page: ?usize = null, // outra tabela escolhida na lista
    want_terms_copy: bool = false, // Copiar as linhas encontradas desta tabela

    sql: [query.sql_max:0]u8 = @splat(0),
    focus_sql: bool = false, // um modelo entrou na caixa do SQL: ela fica com o foco
    open_templates: bool = false, // Exibir > Modelos... e o --capture: abre o menu do Modelos...
    result: ?dbm.Grid = null,
    result_sql: [query.sql_max:0]u8 = @splat(0), // SQL que gerou `result` (a exportacao roda de novo, sem limite)
    sql_msg: Msg = .{ .sql = true },
    tab: Tab = .data,
    data_sel: GridSel = .{},
    schema_sel: GridSel = .{},
    result_sel: GridSel = .{},

    // Acoes pedidas pela UI, executadas no inicio de um proximo quadro (nunca no meio do desenho).
    // As que usam o banco esperam o trabalho em andamento terminar.
    want_open: bool = false,
    want_select: ?usize = null,
    want_reload: bool = false,
    // F5 (o mesmo arquivo de novo): a tabela aberta, os filtros de valor, as colunas ocultas e a ordem dela, ate a
    // abertura terminar; a pesquisa, o escopo e o filtro da lista nem saem (como no Python)
    reopen: ?Reopen = null,
    want_run: bool = false,
    want_global: bool = false,
    want_browse: bool = false,
    want_export: ?ExportKind = null, // abre o dialogo de salvar e dispara a exportacao
    ask_export: ?ExportKind = null, // pergunta aberta: tabela inteira ou so as linhas encontradas
    export_scope: ?ExportScope = null, // resposta, usada pelo proximo startExport
    // pasta de exportacao com arquivos que ja existem: a pergunta Substituir? aberta; o Sim exporta para replace_dir, com a
    // resposta da outra pergunta (scope)
    ask_replace: ?struct { kind: ExportKind, count: usize, scope: ?ExportScope } = null,
    // inteiros que nao cabem no SQLite (dono 28/12): a pergunta aberta e a resposta, com que o update recomeca a gravacao
    ask_wide: ?dbm.exporter.Wide = null,
    want_wide: ?dbm.exporter.WideChoice = null,
    ask_cancel_open: bool = false, // pergunta aberta: o Esc durante a abertura de um arquivo (decisao 5)
    replace_dir: [dbm.settings.path_max:0]u8 = @splat(0),
    replace_for: ?ExportKind = null, // o Sim da pergunta de substituir: so a proxima exportacao deste tipo (screen.takeAnswer)
    want_theme: ?settings.Theme = null,
    want_lang: ?i18n.Lang = null,
    want_about: bool = false,
    want_prefs: ?enum { terms, settings } = null, // abrir as Preferencias (da aba ou de Configuracoes, secao 22)
    about_open: bool = false,
    want_how: bool = false, // o ? da Pesquisa Avancada: abrir o "Como a pesquisa compara" (pedido 102)
    how_open: bool = false,
    about_icon: ig.ImTextureID = 0, // o icone do app no Sobre (textura; 0 = sem icone)
    log_seen: usize = 0, // tamanho do log no ultimo quadro (linha nova: rola para o fim)
    want_tab: ?Tab = null, // aba a selecionar no proximo quadro (atalhos, --sql)
    focus_search: bool = false, // Ctrl+F: foco na busca da aba Dados
    focus_tables: bool = false, // Exibir > Ir para a lista de tabelas: foco na tabela escolhida (ou na primeira)
    want_refresh: bool = false, // F5: abre de novo o arquivo aberto
    close_popups: bool = false, // --capture: cada passo comeca sem os menus do passo anterior
    reveal_selected: bool = false, // rola a lista de tabelas ate a selecionada (ex.: --table)
    start_table: []const u8 = "", // --table: tabela inicial do proximo open
    start_sql: bool = false, // --sql: roda depois do primeiro open
    start_search: []const u8 = "", // --search: busca na aba Data depois do primeiro open
    start_cell: ?[2]usize = null, // --cell: linha e coluna (base 0) que abrem com o menu de copia
    start_menu: ?enum { File, Edit, View, Settings, Help, Export } = null, // --menu: menu aberto quando o banco abrir (capturas)
    start_export: ?ExportKind = null, // --export: abre o dialogo de salvar dessa exportacao quando o banco abrir
    // Tabelas favoritas (item 34): pelo nome (do gpa), so na memoria; valem em qualquer arquivo aberto na sessao
    favorites: std.ArrayList([]const u8) = .empty,
    table_order: std.ArrayList(usize) = .empty, // ordem da lista de tabelas no quadro (favoritas primeiro)
    want_fav: ?usize = null, // favoritar ou desfavoritar esta tabela (indice em db.table_names)
    fav_menu: ?usize = null, // --capture: abre o menu do clique direito desta tabela da lista

    // Log e barra de baixo (gui/status.zig)
    pub const setLogOpen = status.setLogOpen;
    pub const drawLogPanel = status.drawLogPanel;
    pub const drawStatus = status.drawStatus;
    pub const loadingTable = status.loadingTable;

    // menus e atalhos (gui/menu.zig)
    pub const currentGrid = menu.currentGrid;
    pub const drawMenu = menu.drawMenu;
    pub const takeStartMenu = menu.takeStartMenu;

    // dialogos (gui/dialogs.zig)
    pub const drawPrefs = dialogs.drawPrefs;
    pub const drawProgress = dialogs.drawProgress;
    pub const drawCancelOpen = dialogs.drawCancelOpen;
    pub const progressText = dialogs.progressText;
    pub const applyPrefs = dialogs.applyPrefs;
    pub const drawAbout = dialogs.drawAbout;
    pub const drawHow = dialogs.drawHow;
    pub const drawDisplayWarning = dialogs.drawDisplayWarning;
    pub const drawExit = dialogs.drawExit;

    // exportacao (gui/exporting.zig)
    pub const startExport = exporting.startExport;
    pub const pickExportFolder = exporting.pickExportFolder;
    pub const folderFiles = exporting.folderFiles;
    pub const exportItems = exporting.exportItems;
    pub const drawExportScope = exporting.drawExportScope;
    pub const drawTermsMarked = exporting.drawTermsMarked;
    pub const drawReplace = exporting.drawReplace;
    pub const drawWide = exporting.drawWide;

    // lateral (gui/sidebar.zig)
    pub const drawTables = sidebar.drawTables;

    // aba Dados (gui/data_tab.zig)
    pub const drawData = data_tab.drawData;
    pub const scopeSelector = data_tab.scopeSelector;
    pub const drawGlobal = data_tab.drawGlobal;

    // aba Pesquisa Avancada (gui/terms_tab.zig)
    pub const drawTerms = terms_tab.drawTerms;
    pub const drawTermsResult = terms_tab.drawTermsResult;

    // trabalhos (gui/jobs.zig)
    pub const start = jobs.start;
    pub const apply = jobs.apply;
    pub const setLoadedStatus = jobs.setLoadedStatus;
    pub const updateTitle = jobs.updateTitle;
    pub const sourceText = jobs.sourceText;
    pub const hiddenNow = jobs.hiddenNow;
    pub const takeTable = jobs.takeTable;

    // acoes de arquivo e saida, pedidos do quadro (gui/actions.zig)
    pub const rememberDir = actions.rememberDir;
    pub const savePrefs = actions.savePrefs;
    pub const requestExit = actions.requestExit;
    pub const exitUnlessUnsaved = actions.exitUnlessUnsaved;
    pub const isOpenFile = actions.isOpenFile;
    pub const startSave = actions.startSave;
    pub const saveTo = actions.saveTo;
    pub const saved = actions.saved;
    pub const closeFile = actions.closeFile;
    pub const dropConverted = actions.dropConverted;
    pub const update = actions.update;

    // estado (gui/state.zig)
    pub const toggleFavorite = state.toggleFavorite;
    pub const deinit = state.deinit;
    pub const clearFilters = state.clearFilters;
    pub const keepApplied = state.keepApplied;
    pub const restoreApplied = state.restoreApplied;
    pub const keepView = state.keepView;
    pub const Reopen = struct {
        table: []const u8 = "", // do gpa, o nome inteiro (cortado em 256 bytes o F5 abria a 1a tabela)
        filters: std.ArrayList(query.Criterion) = .empty,
        hidden: std.ArrayList([]const u8) = .empty, // do gpa: as colunas ocultas pelo nome, como a ordem (PR 32)
        sort_name: []const u8 = "", // do gpa: a ordem pelo nome da coluna, que pode mudar de lugar no disco (PR 32)
        sort_desc: bool = false,
        // as ocultas do Schema (as colunas fixas, pela posicao): ficam no F5 com as larguras dele, como as da aba
        // Dados (15/12, as 4)
        schema_hidden: @FieldType(GridSel, "hidden") = .empty,
        // a medida pendente de cada grade (outra tabela ou idioma sem a grade desenhada ainda): o F5 a mantem
        data_fresh: bool = false,
        schema_fresh: bool = false,

        pub fn deinit(k: *Reopen, gpa: std.mem.Allocator) void {
            dbm.gridtools.freeKept(gpa, &k.filters);
            gpa.free(k.table);
            gpa.free(k.sort_name);
            for (k.hidden.items) |name| gpa.free(name);
            k.hidden.deinit(gpa);
            k.hidden = .empty;
            k.sort_name = "";
            k.table = "";
        }
    };
    pub const editFilters = state.editFilters;
    pub const dropQuestions = actions.dropQuestions;
    pub const freeMarks = state.freeMarks;
    pub const resetMarks = state.resetMarks;
    pub const marksOf = state.marksOf;
    pub const editMarks = state.editMarks;
    pub const editTermMarks = state.editTermMarks;
    pub const resetTermMarks = state.resetTermMarks;
    pub const clearTerms = state.clearTerms;
    pub const clearSteps = state.clearSteps;
    pub const dropSteps = state.dropSteps;
    pub const searchTerms = state.searchTerms;
    pub const changeSteps = state.changeSteps;
    pub const pickTarget = state.pickTarget;
    pub const boxChanged = state.boxChanged;
    pub const termsTable = state.termsTable;
    pub const countTerms = state.countTerms;
    pub const hasTermsReport = state.hasTermsReport;
    pub const termsButtons = state.termsButtons;
    pub const clearTable = state.clearTable;
    pub const clearGlobal = state.clearGlobal;
    pub const reloadFirstPage = state.reloadFirstPage;
    pub const turnPage = state.turnPage;
    pub const setLimit = state.setLimit;
    pub const pageRows = state.pageRows;
    pub const fitSeen = state.fitSeen;
    pub const fitToWindow = state.fitToWindow;
    pub const tableWanted = state.tableWanted;
    pub const termsHitWanted = state.termsHitWanted;
    pub const runSearch = state.runSearch;
    pub const wantsGlobal = state.wantsGlobal;
    pub const narrowed = state.narrowed;
    pub const listsAll = state.listsAll;
    pub const setScope = state.setScope;
    pub const pickGlobal = state.pickGlobal;
    pub const pickDone = state.pickDone;
    pub const keepBack = state.keepBack;
    pub const backToList = state.backToList;
    pub const clearResult = state.clearResult;
    pub const fail = state.fail;
    pub const setPath = state.setPath;
    pub const openTyped = state.openTyped;
    pub const opening = state.opening;
    pub const hasSql = state.hasSql;
    pub const leaving = state.leaving;

    pub fn draw(app: *App) void {
        if (capture_on and app.close_popups) {
            app.close_popups = false;
            ig.igClosePopupsExceptModals();
        }
        app.drawMenu();
        const vp = ig.igGetMainViewport();
        ig.igSetNextWindowPos(vp.*.WorkPos, ig.ImGuiCond_Always, .{ .x = 0, .y = 0 });
        ig.igSetNextWindowSize(vp.*.WorkSize, ig.ImGuiCond_Always);
        // NoScrollWithMouse: a caixa da barra de status entra na margem de baixo da janela, que nunca rola com a roda.
        // Dono 10/12: `side` dos lados, como nas outras 3; so nesta janela (as de dentro ficam com a margem de sempre)
        widgets.pushPanelBorder();
        ig.igPushStyleVar_Vec2(ig.ImGuiStyleVar_WindowPadding, .{ .x = px(style.side), .y = ig.igGetStyle().*.WindowPadding.y });
        _ = ig.igBegin("##main", null, ig.ImGuiWindowFlags_NoDecoration | ig.ImGuiWindowFlags_NoMove | ig.ImGuiWindowFlags_NoScrollWithMouse |
            ig.ImGuiWindowFlags_NoSavedSettings | ig.ImGuiWindowFlags_NoBringToFrontOnFocus);
        ig.igPopStyleVar(1);
        ig.igPopStyleColor(1);
        defer ig.igEnd();
        app.drawAbout();
        app.drawHow();
        app.drawPrefs();
        app.drawProgress();
        app.drawExit();
        app.drawExportScope();
        app.drawTermsMarked();
        app.drawReplace();
        app.drawWide();
        app.drawCancelOpen();
        app.drawDisplayWarning();

        // Barra superior (item 14): caminho | Abrir... | Exportar... (tambem aceita arrastar o arquivo para a janela).
        // Abrir... escolhe o arquivo na caixa (= Arquivo > Abrir..., Ctrl+O); o caminho digitado abre com Enter. O
        // caminho ocupa a linha toda menos os 2 botoes: o status foi para a barra de baixo
        const bw = sameWidth();
        const buttons = 2 * bw + 2 * ig.igGetStyle().*.ItemSpacing.x;
        ig.igSetNextItemWidth(ig.igGetContentRegionAvail().x - buttons);
        // ElideLeft: caminho maior que a linha perde o comeco (com ...), nunca o nome do arquivo
        if (plainEnter(ig.igInputTextWithHint("##path", tr("path_hint"), &app.path, app.path.len + 1, ig.ImGuiInputTextFlags_EnterReturnsTrue | ig.ImGuiInputTextFlags_ElideLeft, null, null))) app.openTyped();
        ig.igSameLine(0, -1);
        ig.igBeginDisabled(app.opening());
        if (sizedButton(tr("open"), bw, false)) app.want_browse = true;
        ig.igEndDisabled();
        ig.igSameLine(0, -1);
        ig.igBeginDisabled(app.opening() or !app.db.isOpen());
        if (sizedButton(tr("export_button"), bw, false) or app.takeStartMenu(.Export)) _ = ig.igOpenPopup_Str("##export_menu", 0);
        // o menu abre logo abaixo do botao (e nao onde o mouse estiver)
        const below_x = ig.igGetItemRectMin().x;
        const below_y = ig.igGetItemRectMax().y;
        ig.igEndDisabled();
        ig.igSetNextWindowPos(.{ .x = below_x, .y = below_y }, ig.ImGuiCond_Appearing, .{ .x = 0, .y = 0 });
        widgets.pushMenuBox(); // o menu do Tauri, como o Arquivo > Exportar (dono 10/12)
        widgets.pushPanelBorder();
        const export_open = ig.igBeginPopup("##export_menu", 0);
        widgets.popMenuBox();
        if (export_open) {
            defer ig.igEndPopup();
            ig.igPushStyleColor_U32(ig.ImGuiCol_NavCursor, 0); // sem o anel do foco, como a barra de menus (item 5)
            defer ig.igPopStyleColor(1);
            widgets.pushMenuItems(false, widgets.bar_menu);
            defer ig.igPopStyleVar(2);
            app.exportItems();
        }
        ig.igPopStyleColor(1);
        // mockup v8: a linha 8 px abaixo do campo (barra de 46 px); as tabelas e o conteudo comecam na linha (a borda
        // de cima do painel das tabelas cai em cima dela)
        const st = ig.igGetStyle();
        ig.igSetCursorPosY(ig.igGetCursorPosY() + px(8) - st.*.ItemSpacing.y);
        ig.igSeparator();
        ig.igSetCursorPosY(ig.igGetCursorPosY() - st.*.ItemSpacing.y - st.*.SeparatorSize);

        // Embaixo: painel de Log (quando aberto, com a borda de cima arrastavel) e a barra de status. Dono 10/12: a barra
        // e a caixa do Rust nas 4, a `tight` do que fica acima e a `status_edge` do fundo da janela
        const status_h = px(style.tight + style.status_box + style.status_edge) - st.*.WindowPadding.y;
        const avail_h = ig.igGetContentRegionAvail().y - status_h;
        const split_h: f32 = 6;
        const log_h: f32 = if (app.prefs.log_open) logPanelHeight(app.prefs.log_frac, vp.*.WorkSize.y) else 0;
        // aberto: a borda arrastavel e o painel, cada um com o seu espacamento
        const content_h = @max(ig.igGetFrameHeight() * 3, avail_h - log_h - (if (app.prefs.log_open) split_h + 2 * st.*.ItemSpacing.y else 0));

        if (!app.opening() and app.db.isOpen()) {
            // lista de tabelas, regra unica nas 4 (gridtools.tablesListWidth): ao abrir o arquivo, o nome mais longo (com a
            // estrela da favorita) e a coluna Linhas, de 262 px a 35% da janela; um ID por arquivo aberto para a largura
            // inicial valer de novo a cada arquivo
            const gt = dbm.gridtools;
            if (app.tables_w == 0) {
                var longest: f32 = 0;
                for (app.db.table_names) |n| longest = @max(longest, textWidth(n) + (if (gt.isFavorite(app.favorites.items, n)) textWidth("\u{2605} ") else 0));
                const rows_w = @max(textWidth(gt.tables_rows_sample), textWidth(tr("col_rows")));
                app.tables_w = gt.tablesListWidth(gt.tablesListNeeded(longest, rows_w, st.*.CellPadding.x, st.*.ScrollbarSize), vp.*.WorkSize.x);
            }
            ig.igPushID_Int(@intCast(app.opened % 1_000_000));
            widgets.pushPanelBorder();
            // o arraste da borda: tables_drag_min px a tables_drag_max da janela
            ig.igSetNextWindowSizeConstraints(.{ .x = gt.tables_drag_min, .y = 0 }, .{ .x = gt.tablesDragWidth(vp.*.WorkSize.x, vp.*.WorkSize.x), .y = std.math.floatMax(f32) }, null, null);
            const tables = ig.igBeginChild_Str("##tables", .{ .x = app.tables_w, .y = content_h }, ig.ImGuiChildFlags_ResizeX, 0); // 1.5.3: sem a moldura externa (a lista tem a dela), como as outras 3
            // janela redimensionada: a lista volta para dentro de 262 px..35% (o ResizeX guarda a largura do arraste)
            if (vp.*.WorkSize.x != app.tables_win_w) {
                const fit = gt.tablesListWidth(ig.igGetWindowWidth(), vp.*.WorkSize.x);
                if (app.tables_win_w != 0 and fit != ig.igGetWindowWidth()) widgets.shim_set_window_width(widgets.currentWindow(), fit);
                app.tables_win_w = vp.*.WorkSize.x;
            }
            ig.igPopStyleColor(1);
            if (tables) app.drawTables();
            ig.igEndChild();
            ig.igPopID();
            ig.igSameLine(0, px(16)); // 16 px da lista ao conteudo, como as outras 3 (1.5.3)
            if (ig.igBeginChild_Str("##content", .{ .x = 0, .y = content_h }, 0, 0)) app.drawContent();
            ig.igEndChild();
        } else {
            // sem banco, como o Python: so "No database loaded" no meio da area
            const top = ig.igGetCursorPosY();
            if (!app.opening()) {
                const text = tr("no_db");
                ig.igSetCursorPos(.{ .x = (ig.igGetWindowWidth() - textWidth(text)) / 2, .y = top + (content_h - ig.igGetTextLineHeight()) / 2 });
                ig.igTextDisabled("%s", text.ptr);
            }
            ig.igSetCursorPosY(top);
            ig.igDummy(.{ .x = 1, .y = content_h });
        }
        if (app.prefs.log_open) {
            // borda arrastavel: muda a altura do Log (fracao da janela, gravada ao soltar)
            _ = ig.igInvisibleButton("##logsplit", .{ .x = @max(1, ig.igGetContentRegionAvail().x), .y = split_h }, 0);
            if (ig.igIsItemHovered(0) or ig.igIsItemActive()) ig.igSetMouseCursor(ig.ImGuiMouseCursor_ResizeNS);
            if (ig.igIsItemActive()) {
                const dy = ig.igGetMouseDragDelta(0, 0).y; // desde o quadro anterior (zerado logo abaixo)
                ig.igResetMouseDragDelta(0);
                app.prefs.log_frac = settings.clampLogFrac(app.prefs.log_frac - dy / @max(1, vp.*.WorkSize.y));
            }
            if (ig.igIsItemDeactivated()) app.savePrefs();
            app.drawLogPanel(log_h);
        }
        // a caixa: moldura com o fundo dos campos e o canto dos botoes; o item de cima ja somou o ItemSpacing.y
        ig.igSetCursorPosY(ig.igGetCursorPosY() - st.*.ItemSpacing.y + px(style.tight));
        ig.igPushStyleColor_U32(ig.ImGuiCol_ChildBg, ig.igGetColorU32_Col(ig.ImGuiCol_FrameBg, 1));
        ig.igPushStyleVar_Float(ig.ImGuiStyleVar_ChildRounding, st.*.FrameRounding);
        ig.igPushStyleVar_Vec2(ig.ImGuiStyleVar_WindowPadding, .{ .x = st.*.WindowPadding.x + 1, .y = (px(style.status_box) - ig.igGetFrameHeight()) / 2 });
        widgets.pushPanelBorder();
        const box = ig.igBeginChild_Str("##status", .{ .x = 0, .y = px(style.status_box) }, ig.ImGuiChildFlags_Borders, ig.ImGuiWindowFlags_NoScrollbar);
        ig.igPopStyleVar(2);
        ig.igPopStyleColor(2);
        if (box) app.drawStatus();
        ig.igEndChild();
        if (status.copied) |what| {
            status.copied = null;
            var cb: [96]u8 = undefined;
            app.status.setText(false, dbm.screen.copiedText(&cb, what));
        }
    }

    fn drawContent(app: *App) void {
        // mockup v8: abas de 33 px (este painel comeca na linha da barra de cima, 1 px antes); dono 10/12: 3 px abaixo dela
        // (eram 8): o texto das abas a 14 px da linha, como nas outras 3
        ig.igSetCursorPosY(ig.igGetCursorPosY() + ig.igGetStyle().*.SeparatorSize + px(3));
        widgets.pushFont(widgets.font_tab_ratio); // a barra na altura da letra das abas (widgets.tabItem)
        const tab_pad = (px(33) - ig.igGetFontSize()) / 2;
        ig.igPushStyleVarY(ig.ImGuiStyleVar_FramePadding, tab_pad);
        const bar = ig.igBeginTabBar("##tabs", 0);
        ig.igPopStyleVar(1);
        ig.igPopFont();
        if (!bar) return;
        defer ig.igEndTabBar();
        var lb: [4][64]u8 = undefined;
        // aba pedida por menu, atalho (Ctrl+F) ou pelo --sql
        const pick = app.want_tab;
        app.want_tab = null;
        const sel = ig.ImGuiTabItemFlags_SetSelected;

        if (tabItem(idLabel(&lb[0], "tab_data", "data"), if (pick == .data) sel else 0, tab_pad)) {
            defer ig.igEndTabItem();
            app.tab = .data;
            app.drawData();
        }
        if (tabItem(idLabel(&lb[1], "tab_schema", "schema"), if (pick == .schema) sel else 0, tab_pad)) {
            defer ig.igEndTabItem();
            app.tab = .schema;
            if (app.schema) |*g| {
                // um pouco mais de espaco entre as colunas (so o horizontal das celulas, +6 px de cada lado nos 5 das
                // outras grades: dono 10/12)
                const pad = ig.igGetStyle().*.CellPadding;
                ig.igPushStyleVar_Vec2(ig.ImGuiStyleVar_CellPadding, .{ .x = px(5 + 6), .y = pad.y });
                // a tabela no titulo da caixa Colunas, como na aba Dados (dono 14/12: o menu do cabecalho em toda grade)
                const table = if (app.selected) |i| (if (i < app.db.table_names.len) app.db.table_names[i] else "") else "";
                _ = drawGrid("##schema", g, null, &app.schema_sel, null, .plain, &app.prefs, table, 0, null, 1);
                ig.igPopStyleVar(1);
            }
        }
        if (tabItem(idLabel(&lb[2], "tab_sql", "sql"), if (pick == .sql) sel else 0, tab_pad)) {
            defer ig.igEndTabItem();
            app.tab = .sql;
            app.drawSql();
        }
        if (tabItem(idLabel(&lb[3], "tab_terms", "terms"), if (pick == .terms) sel else 0, tab_pad)) {
            defer ig.igEndTabItem();
            app.tab = .terms;
            app.drawTerms();
        }
    }

    // Modelos... da aba SQL (1.5.0): o modelo, com a tabela aberta e a 1a coluna dela, vai para a caixa (sozinho, ou no
    // fim depois de uma linha em branco) e a caixa fica com o foco; nunca executa. Sem lugar na caixa, nada muda
    pub fn insertTemplate(app: *App, template: []const u8) void {
        const open = app.selected != null and app.selected.? < app.db.table_names.len;
        const text = query.withTemplate(app.gpa, widgets.zstr(&app.sql), template, .{
            .table = if (open) app.db.table_names[app.selected.?] else tr("tpl_word_table"),
            .column = if (open and app.col_names.len > 0) app.col_names[0] else tr("tpl_word_column"),
            .text = tr("tpl_word_text"),
            .empty = tr("tpl_word_empty"),
        }) catch return;
        defer app.gpa.free(text);
        if (text.len > app.sql.len) return;
        widgets.copyZ(&app.sql, text);
        app.focus_sql = true;
    }

    fn drawSql(app: *App) void {
        if (app.focus_sql) ig.igSetKeyboardFocusHere(0);
        app.focus_sql = false;
        // campo vazio com a dica "SELECT * FROM ..." (o do Python); InputTextMultiline nao aceita dica, InputTextEx sim
        widgets.escKeepsText("##sql");
        const enter = ig.igInputTextEx("##sql", tr("sql_hint"), &app.sql, app.sql.len + 1, .{ .x = -1, .y = px(app.sql_box_h) }, ig.ImGuiInputTextFlags_Multiline | ig.ImGuiInputTextFlags_EnterReturnsTrue, null, null);
        const running = app.slot.busyWith(.sql);
        // Modelos... a esquerda do Executar, na largura comum dos botoes; o menu abre logo abaixo do botao
        if (sizedButton(tr("templates"), sameWidth(), false) or app.open_templates) _ = ig.igOpenPopup_Str("##sql_templates", 0);
        app.open_templates = false;
        ig.igSetNextWindowPos(.{ .x = ig.igGetItemRectMin().x, .y = ig.igGetItemRectMax().y }, ig.ImGuiCond_Appearing, .{ .x = 0, .y = 0 });
        widgets.pushMenuBox(); // o menu do Tauri, como os da barra (dono 10/12)
        widgets.pushPanelBorder();
        const templates_open = ig.igBeginPopup("##sql_templates", 0);
        widgets.popMenuBox();
        if (templates_open) {
            defer ig.igEndPopup();
            ig.igPushStyleColor_U32(ig.ImGuiCol_NavCursor, 0); // sem o anel do foco, como a barra de menus (item 5)
            defer ig.igPopStyleColor(1);
            widgets.pushMenuItems(false, widgets.bar_menu);
            defer ig.igPopStyleVar(2);
            inline for (query.sql_templates) |tp| if (widgets.menuItem(tr(tp[0]), null, false, true)) app.insertTemplate(tp[1]);
        }
        ig.igPopStyleColor(1);
        ig.igSameLine(0, -1);
        ig.igBeginDisabled(running or !app.hasSql()); // caixa vazia: desligado, como nas outras 3 (antes o erro do motor)
        if ((sizedButton(tr("run"), sameWidth(), false) or enter) and app.hasSql()) app.want_run = true;
        ig.igEndDisabled();
        ig.igSameLine(0, -1);
        if (running) ig.igTextDisabled("%s", tr("busy_running").ptr) else app.sql_msg.draw();
        // dono 13/12: a divisoria entre a caixa do SQL e o resultado estica a caixa (100 px no minimo, como Go e Rust)
        ig.igDummy(.{ .x = 0, .y = 0 }); // fecha a linha dos botoes: a divisoria fica embaixo dela, nunca ao lado da mensagem
        const dsql = widgets.dividerLine("##sql_div");
        if (dsql != 0) app.sql_box_h = @max(100, app.sql_box_h + dsql / px(1));
        // Ajustar a janela (1.5.4): as linhas que cabem na grade do resultado (ou na moldura vazia), pedidas no Executar
        app.fit_sql = grid.fitRows(ig.igGetContentRegionAvail().y - ig.igGetStyle().*.ItemSpacing.y);
        // como o Python: SQL, Executar com a mensagem e o resultado (sem filtro nem Colunas na aba)
        const g = if (app.result) |*x| x else {
            // 1.5.3: antes de executar (e depois de um erro), a moldura vazia da grade, como as outras 3 (era so a divisoria)
            widgets.emptyFrame("##result_empty", .{ .x = 0, .y = -ig.igGetStyle().*.ItemSpacing.y });
            return;
        };
        _ = drawGrid("##result", g, null, &app.result_sel, null, .hide, &app.prefs, tr("sql_result"), 0, null, 1);
    }

    // Altura do painel de Log: fracao da janela (~10%), entre 3 linhas (+ cabecalho) e 25%
    fn logPanelHeight(frac: f32, win_h: f32) f32 {
        // cabecalho + 3 linhas da fonte do log (um passo menor) + as margens da caixa e do painel
        const min_h = ig.igGetFrameHeightWithSpacing() + 3 * @max(13, ig.igGetFontSize() - 2) + 2 * ig.igGetStyle().*.FramePadding.y + 2 * log_pad_y + 2;
        return std.math.clamp(frac * win_h, min_h, @max(min_h, settings.max_log_frac * win_h));
    }
};
