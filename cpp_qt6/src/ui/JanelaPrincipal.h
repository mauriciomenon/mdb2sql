// Main window of mdb2sql (C++/Qt6): async database viewer with Data, Schema and read-only SQL tabs.
#pragma once

#include "infra/WorkerBanco.h"
#include "modelos/ModeloListaTabelas.h"
#include "modelos/ModeloPaginaTabela.h"
#include "ui/Preferencias.h"

#include <QMainWindow>
#include <QPointer>

#include <chrono>
#include <functional>
#include <initializer_list>
#include <optional>

class QAction;
class QActionGroup;
class QCheckBox;
class QCloseEvent;
class QComboBox;
class QDialog;
class QDragEnterEvent;
class QDropEvent;
class QLabel;
class QLineEdit;
class QListWidget;
class QMenu;
class QModelIndex;
class QPlainTextEdit;
class QPushButton;
class QSortFilterProxyModel;
class QStackedWidget;
class QTabWidget;
class QTableView;
class QProgressBar;
class QShortcut;
class QTimer;
class QToolButton;
class QTranslator;
class QSplitter;
class QWidget;

namespace mdb2sql {

    class CaixaAndamento;
    class ColunasDaGrade;
    class ListaTabelas;
    enum class NivelLog;
    class PainelLog;
    class PainelPesquisaAvancada;

    class JanelaPrincipal : public QMainWindow {
        Q_OBJECT
        Q_DISABLE_COPY_MOVE(JanelaPrincipal)

    public:
        // `modo`: the theme already applied, when it is not the stored one (--claro, --escuro).
        explicit JanelaPrincipal(std::optional<tema::Modo> modo = {}, QWidget* pai = nullptr);

        void abrirBanco(const QString& caminho);
        // Stops the worker before the process ends; false = an engine call is still running.
        [[nodiscard]] bool encerrarTrabalho(std::chrono::milliseconds prazo);
        QMenu* createPopupMenu() override { return nullptr; }

    protected:
        void closeEvent(QCloseEvent* evento) override;
        void resizeEvent(QResizeEvent* evento) override;
        bool eventFilter(QObject* alvo, QEvent* evento) override;
        void dragEnterEvent(QDragEnterEvent* evento) override;
        void dropEvent(QDropEvent* evento) override;

    private:
        void montarMenus();
        void montarMenuConfiguracoes();
        void montarMenuExportar();
        void montarMenuMarcas(QMenu* menuEditar);
        void marcarConfiguracoes();
        void usarModo(tema::Modo modo);
        void aplicarPreferencias(const PreferenciasGerais& novas);
        void mostrarPreferencias();
        void carregarTextosDoQt();
        void mostrarNulos();
        void contarOcultas(); // "2 hidden columns" in the status bar, of the grid on the screen
        [[nodiscard]] ColunasDaGrade* colunasDaAba() const;
        void abrirMenuCelula(QTableView* grade, const QPoint& pos);
        void alternarFavorita(const QString& tabela);
        void ajustarNomeMaisLongo();
        [[nodiscard]] int linhasPorPagina(const QTableView* grade) const;
        void ajustarPaginaAJanela();
        QWidget* criarPainelTabelas();
        QWidget* criarAbaDados();
        QWidget* criarEscopo();
        QWidget* criarListaDeAchadas();
        QWidget* criarAbaSchema();
        QWidget* criarAbaSql();
        void conectarSinais();
        void ajustarLarguraLista();
        void retraduzir();
        void mostrarMotor();
        void mostrarArquivoAberto(); // in the status bar, where the last message was
        void mostrarEsquema();

        void escolherArquivo();
        void reabrirBanco();
        void fecharBanco();
        void cancelarTrabalho();
        void perguntarSeCancelaAbertura(); // Esc
        void retomarBancoAnterior(const QString& mensagem, NivelLog nivel);
        void registrarDescarte();
        void limparVista(bool mesmoArquivo = false);
        bool salvarBanco(bool naUltimaPasta = false); // false: the save dialog was canceled

        // The search of the Data tab: the current table, or all of them with a list in the place of the grid.
        [[nodiscard]] bool procurandoEmTodas() const;
        [[nodiscard]] bool listaNaTela() const;
        void definirEscopo(bool soTabelaAtual);
        void mudarEscopo();
        void procurar();
        void limparAchadas();
        void aoTabelasAchadas(const QList<EntradaCatalogo>& tabelas);
        void abrirAchada(const QString& tabela);

        // The marked rows of the Data tab, by table.
        [[nodiscard]] bool soMarcadas() const;
        void definirSoMarcadas(bool so);
        void mostrarSoMarcadas(bool so); // the box and the menu, without loading the page
        void aoMarcasMudarem();
        void alternarMarcaAtual();
        void desmarcarTodas();
        void limparMarcas();

        // File > Export; `extensao`: csv, xlsx, duckdb or sqlite.
        QMenu* criarMenuDeFormatos(const char* titulo, const QString& nome, std::initializer_list<const char*> formatos,
                                   const std::function<void(const QString&)>& exportar);
        void exportarTabela(const QString& extensao);
        void exportarMarcadas(const QString& extensao);
        void exportarSql(const QString& extensao);
        void exportarSchemaDaTabela(const QString& extensao);
        void exportarSchemaDoBanco(const QString& extensao);
        void exportarBuscaEmTodas();
        void exportarRelatorioTermos(const QString& extensao, const QList<QPair<QString, PaginaDados>>& marcadas);
        void exportarBanco(const QString& extensao);
        void exportarBancoPastaCsvMenu();
        void atualizarAcoesSql();
        void preencherModelosSql();
        void inserirSql(const QString& sql);
        [[nodiscard]] bool obterSelecaoGradeAtiva(const ModeloPaginaTabela** modelo,
                                                  QModelIndex* indice) const;
        void copiarCelulaAtiva(); // the selected text of a box with the focus, else the cell
        void copiarCelulaDaGrade();
        void copiarLinhaAtiva(bool comCabecalho);
        void focarBuscaDados();
        void filtrarPelaCelula();
        void limparFiltrosAtivos();
        void mostrarSobre();
        [[nodiscard]] QString pedirDestino(const QString& titulo, const QString& nomeSugerido,
                                           const QString& filtros, const QString& extPadrao = {},
                                           const QString& pasta = {});
        [[nodiscard]] QString pedirArquivo(const QString& titulo, const QString& nome, const QString& extensao);
        [[nodiscard]] QString pedirPastaCsv(const QString& titulo, const QStringList& tabelas);
        // What is being written: the words of the messages follow it.
        enum class Gravacao {
            Linhas,
            Tabelas,
            Banco // File > Save, not an export
        };
        void iniciarExportacao(const QString& destino, Gravacao gravacao);
        void concluirExportacao(const QString& destino, bool ok, const QString& erro, qint64 quantos);
        // Asks about the integers SQLite cannot hold; true = the save started again with the answer.
        [[nodiscard]] bool regravarComEscolha(const QString& destino);
        [[nodiscard]] bool trabalhando() const; // opening, saving or exporting: one job at a time
        [[nodiscard]] ConsultaPagina montarConsultaAtual() const;

        void definirVisibilidadeLog(bool visivel);
        void mostrarMensagem(const QString& texto, NivelLog nivel); // in the status bar
        void registrar(const QString& texto, NivelLog nivel);       // in the Log
        void avisar(const QString& texto, NivelLog nivel);          // in both
        [[nodiscard]] NivelLog nivelDaNaoLida(const QString& nome) const;
        void atualizarAlertas();
        void mostrarEspera(bool esperando);
        void encerrarAndamento(QPointer<CaixaAndamento>& caixa);

        void aoProgressoConversao(int atual, int total, const QString& tabela);
        void aoProgressoExportacao(int atual, int total, const QString& item);
        void aoOrigemBancoAtualizada(bool ehConvertido, const QString& caminhoEfetivo);
        void aoMotorAberto(const QString& descricaoMotor);
        void aoBancoAberto(const QString& caminho, const QList<EntradaCatalogo>& entradas);
        void aoErroBanco(const QString& mensagem);
        void aoContagemAtualizada(const QString& tabela, bool ok, qint64 linhas,
                                  const QString& erro);
        void abrirTabela(const QString& nome);
        void marcarNaLista(const QString& nome); // selects the row without opening the table
        void solicitarPaginaAtual();
        void aoPaginaCarregada(const PaginaDados& pagina);
        void aoErroPagina(const QString& tabela, const QString& mensagem);
        void aoEsquemaCarregado(const QString& tabela, const QList<ColunaEsquema>& colunas);
        void aoErroEsquema(const QString& tabela, const QString& mensagem);
        void executarConsultaSql();
        void aoSqlExecutado(const PaginaDados& pagina, qint64 duracaoMs);
        void aoErroSql(const QString& mensagem);
        void aoTermosPesquisados(const ResultadoPesquisaTermos& resultado, qint64 duracaoMs);
        void aoExportacaoConcluida(const QString& destino, bool ok, const QString& erro, qint64 quantos);
        void aoCopiaSqliteSalva(const QString& destino, bool ok, const QString& erro);

        void aoCabecalhoClicado(int secao);
        void mostrarOrdem();
        void atualizarBarraFiltros();
        void atualizarControlesPaginacao();
        void atualizarDicaFiltro();
        void atualizarDicaBusca();
        void atualizarRodapeDados();
        void atualizarAcoesExportacao();
        void atualizarTituloJanela();

        PreferenciasGerais prefs_; // the stored ones
        tema::Modo modoAtual_ = tema::Modo::Sistema;
        QTranslator* textosDoQt_ = nullptr;
        QActionGroup* grupoModo_ = nullptr;
        QActionGroup* grupoLingua_ = nullptr;
        QActionGroup* grupoEscopo_ = nullptr;
        QActionGroup* grupoComparacao_ = nullptr;
        QAction* acaoExibirNulo_ = nullptr;

        ControladorBanco controlador_{this};
        QString caminhoAtual_;
        QString destinoEmAndamento_; // name of the file being written
        Gravacao gravacao_ = Gravacao::Linhas;
        QString versaoPedida_; // of the file that is opening, read before it: size and date
        QString versaoAtual_;
        QString lidoDe_; // the file saved from an Access one that is opening in its place
        QString erroSql_; // of the last query, while it is the unread error of the status bar
        QString motorAtual_;         // the reader of the open file, as in the status bar
        bool motorConverteu_ = false;
        QList<ColunaEsquema> esquemaAtual_;
        bool conversaoNaoSalva_ = false;
        bool aberturaEmAndamento_ = false;
        bool exportacaoEmAndamento_ = false;
        bool exportacaoCancelada_ = false;
        bool recusouInteiros_ = false; // canceled in the question about them, not in the progress box
        bool fecharAposSalvar_ = false;
        bool fecharAposCancelar_ = false;
        bool sincronizandoLista_ = false;
        bool restaurandoVista_ = false; // first page after F5, with the previous filters and order
        QString sqlEmExecucao_;
        bool sqlRodando_ = false;
        QString ultimaSqlExecutada_;
        QString tabelaAtual_;
        QString colunaOrdem_;
        bool ordemDesc_ = false;
        qint64 deslocamentoAtual_ = 0;
        qint64 totalFiltradoAtual_ = 0;
        ConsultaPagina consultaPedida_; // the last page asked for
        ConsultaPagina consultaNaTela_; // the one of the rows in the grid; no table: nothing there
        QTimer* timerAjuste_ = nullptr;
        QTimer* timerEspera_ = nullptr; // a page that takes more than a second
        QList<FiltroValor> filtrosAtivos_;
        QHash<QString, QSet<qint64>> marcas_;
        std::optional<QList<EntradaCatalogo>> achadas_; // empty while the search in all the tables runs
        QString termoAchado_;

        QLineEdit* caminho_ = nullptr;
        QPushButton* botaoAbrir_ = nullptr;
        QPushButton* botaoExportar_ = nullptr;
        QLineEdit* filtroTabelas_ = nullptr;
        ListaTabelas* listaTabelas_ = nullptr;
        QSplitter* divisorLista_ = nullptr;
        bool listaArrastada_ = false; // the user moved the divider: kept until another file opens
        ModeloListaTabelas* modeloTabelas_ = nullptr;
        QSortFilterProxyModel* proxyTabelas_ = nullptr;

        QTabWidget* abas_ = nullptr;
        QLineEdit* buscaDados_ = nullptr;
        QTimer* timerBusca_ = nullptr;
        QComboBox* seletorLinhas_ = nullptr;
        QPushButton* botaoAnterior_ = nullptr;
        QPushButton* botaoProxima_ = nullptr;
        QWidget* barraFiltros_ = nullptr;

        QPushButton* botaoLimparFiltros_ = nullptr;
        QPushButton* botaoColunas_ = nullptr;
        ColunasDaGrade* colunasDados_ = nullptr;
        ColunasDaGrade* colunasSchema_ = nullptr;
        ColunasDaGrade* colunasSql_ = nullptr;
        QString tabelaNaGrade_;
        QString tabelaNoSchema_;
        QTableView* gradeDados_ = nullptr;
        ModeloPaginaTabela* modeloDados_ = nullptr;
        QLabel* rodapeDados_ = nullptr;
        QPushButton* botaoSoAtual_ = nullptr;
        QPushButton* botaoTodas_ = nullptr;
        QStackedWidget* pilhaDados_ = nullptr;
        QListWidget* listaAchadas_ = nullptr;
        QAction* voltarParaLista_ = nullptr;
        QCheckBox* caixaSoMarcadas_ = nullptr;

        QTableView* gradeSchema_ = nullptr;
        ModeloPaginaTabela* modeloSchema_ = nullptr;

        QPlainTextEdit* editorSql_ = nullptr;
        QPushButton* botaoModelos_ = nullptr;
        QPushButton* botaoExecutarSql_ = nullptr;
        QTableView* gradeSql_ = nullptr;
        ModeloPaginaTabela* modeloSql_ = nullptr;
        QLabel* rodapeSql_ = nullptr;

        PainelPesquisaAvancada* painelTermos_ = nullptr;
        PainelLog* painelLog_ = nullptr;

        QMenu* menuExportar_ = nullptr;
        QAction* acaoAbrir_ = nullptr;
        QAction* acaoAbrirDigitado_ = nullptr;
        QAction* acaoSalvar_ = nullptr;
        QAction* acaoReabrir_ = nullptr;
        QAction* acaoFechar_ = nullptr;
        QAction* acaoSalvarSqlite_ = nullptr;
        QMenu* menuExportarTabela_ = nullptr;
        QMenu* menuExportarMarcadas_ = nullptr;
        QMenu* menuExportarSchemaTabela_ = nullptr;
        QMenu* menuExportarSchemaBanco_ = nullptr;
        QMenu* menuExportarSql_ = nullptr;
        QMenu* menuExportarTermos_ = nullptr;
        QAction* acaoExportarBusca_ = nullptr;
        QMenu* menuExportarBanco_ = nullptr;
        QAction* acaoExportarPastaCsv_ = nullptr;
        QAction* acaoFiltrarValor_ = nullptr;
        QAction* acaoLimparFiltros_ = nullptr;
        QAction* acaoMarcar_ = nullptr;
        QAction* acaoDesmarcarTodas_ = nullptr;
        QAction* acaoSoMarcadas_ = nullptr;
        QAction* acaoEscopoAtual_ = nullptr;
        QAction* acaoEscopoTodas_ = nullptr;
        QAction* acaoModelos_ = nullptr;
        QAction* acaoExecutarSql_ = nullptr;
        QAction* acaoExecutarTermos_ = nullptr;
        QAction* acaoToggleLog_ = nullptr;
        QList<QAction*> acoesLinhas_;

        QToolButton* botaoLogStatus_ = nullptr;
        QToolButton* botaoCancelar_ = nullptr;
        QShortcut* escCancela_ = nullptr;
        QProgressBar* barraEspera_ = nullptr;
        QLabel* rotuloNaoLidos_ = nullptr;
        QLabel* mensagemStatus_ = nullptr;
        QLabel* rotuloMotorStatus_ = nullptr;
        QLabel* rotuloOcultas_ = nullptr;
        QAction* acaoFavoritar_ = nullptr;
        QAction* acaoColunas_ = nullptr;
        QPointer<QDialog> dialogoSobre_;
        QPointer<CaixaAndamento> andamento_; // of the save or export that runs
        QPointer<CaixaAndamento> andamentoTermos_;
    };

} // namespace mdb2sql
