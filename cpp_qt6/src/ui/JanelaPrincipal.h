// Main window of mdb2sql (C++/Qt6): async database viewer with Data, Schema and read-only SQL tabs.
#pragma once

#include "infra/WorkerBanco.h"
#include "modelos/ModeloListaTabelas.h"
#include "modelos/ModeloPaginaTabela.h"
#include "ui/Preferencias.h"

#include <QMainWindow>
#include <QPointer>

#include <chrono>
#include <optional>

class QAction;
class QActionGroup;
class QCloseEvent;
class QComboBox;
class QDialog;
class QDragEnterEvent;
class QDropEvent;
class QLabel;
class QLineEdit;
class QMenu;
class QModelIndex;
class QPlainTextEdit;
class QPushButton;
class QSortFilterProxyModel;
class QTabWidget;
class QTableView;
class QTimer;
class QToolButton;
class QTranslator;
class QSplitter;
class QWidget;

namespace mdb2sql {

    class ColunasDaGrade;
    class ListaTabelas;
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
        void marcarConfiguracoes();
        void usarModo(tema::Modo modo);
        void aplicarPreferencias(const PreferenciasGerais& novas);
        void mostrarPreferencias();
        void carregarTextosDoQt();
        void mostrarNulos();
        void contarOcultas(); // "2 hidden columns" in the status bar, of the grid on the screen
        [[nodiscard]] ColunasDaGrade* colunasDaAba() const;
        void abrirMenuCopia(QTableView* grade, const QPoint& pos);
        void alternarFavorita(const QString& tabela);
        void ajustarNomeMaisLongo();
        [[nodiscard]] int linhasPorPagina(const QTableView* grade) const;
        void ajustarPaginaAJanela();
        QWidget* criarPainelTabelas();
        QWidget* criarAbaDados();
        QWidget* criarAbaSchema();
        QWidget* criarAbaSql();
        void conectarSinais();
        void ajustarLarguraLista();
        void retraduzir();
        void mostrarMotor();
        void mostrarEsquema();

        void escolherArquivo();
        void reabrirBanco();
        void fecharBanco();
        void cancelarTrabalho();
        void retomarBancoAnterior(const QString& mensagem, const QString& nivel);
        void registrarDescarte();
        void limparVista();
        bool salvarBanco(bool naUltimaPasta = false); // false: the save dialog was canceled
        void exportarTabelaAtualCsv();
        void exportarSqlAtualCsv();
        void exportarBanco(const QString& formato, const QString& extensao);
        void exportarBancoPastaCsvMenu();
        void exportarTermosTabela(const QString& tabela);
        void exportarTermosCsv(const PaginaDados& pagina);
        void exportarTermosMultiplasPaginas(const QList<QPair<QString, PaginaDados>>& abas);
        void atualizarAcoesSql();
        [[nodiscard]] bool obterSelecaoGradeAtiva(const ModeloPaginaTabela** modelo,
                                                  QModelIndex* indice) const;
        void copiarCelulaAtiva() const;   // the selected text of a box with the focus, else the cell
        void copiarCelulaDaGrade() const;
        void copiarLinhaAtiva(bool comCabecalho) const;
        void focarBuscaDados();
        void limparFiltrosAtivos();
        void mostrarSobre();
        [[nodiscard]] QString pedirDestino(const QString& titulo, const QString& nomeSugerido,
                                           const QString& filtros, const QString& extPadrao = {},
                                           const QString& pasta = {});
        [[nodiscard]] QString pedirDestinoTermos(const QString& tabela);
        void iniciarExportacao(const QString& destino, bool salvando = false);
        void concluirExportacao(const QString& destino, bool ok, const QString& erro);
        // Asks about the integers SQLite cannot hold; true = the save started again with the answer.
        [[nodiscard]] bool regravarComEscolha(const QString& destino);
        [[nodiscard]] bool trabalhando() const; // opening, saving or exporting: one job at a time
        [[nodiscard]] ConsultaPagina montarConsultaAtual() const;

        void definirVisibilidadeLog(bool visivel);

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
        void aoExportacaoConcluida(const QString& destino, bool ok, const QString& erro);
        void aoCopiaSqliteSalva(const QString& destino, bool ok, const QString& erro);

        void aoCabecalhoClicado(int secao);
        void abrirMenuCelula(const QPoint& pos);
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
        bool salvandoBanco_ = false; // File > Save, not an export
        QString motorAtual_;         // the reader of the open file, as in the status bar
        bool motorConverteu_ = false;
        QList<ColunaEsquema> esquemaAtual_;
        bool conversaoNaoSalva_ = false;
        bool aberturaEmAndamento_ = false;
        bool exportacaoEmAndamento_ = false;
        bool exportacaoCancelada_ = false;
        bool fecharAposSalvar_ = false;
        bool fecharAposCancelar_ = false;
        bool sincronizandoLista_ = false;
        bool restaurandoVista_ = false; // first page after F5, with the previous filters and order
        QString sqlEmExecucao_;
        QString ultimaSqlExecutada_;
        QString tabelaAtual_;
        QString colunaOrdem_;
        bool ordemDesc_ = false;
        qint64 deslocamentoAtual_ = 0;
        qint64 totalFiltradoAtual_ = 0;
        int linhasPedidas_ = 0; // of the last page asked for (Fit to window: the ones that fitted then)
        QTimer* timerAjuste_ = nullptr;
        QList<FiltroValor> filtrosAtivos_;
        bool paginaFiltrada_ = false; // the page on the screen came from a search or a filter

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

        QTableView* gradeSchema_ = nullptr;
        ModeloPaginaTabela* modeloSchema_ = nullptr;

        QPlainTextEdit* editorSql_ = nullptr;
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
        QAction* acaoExportarTabelaCsv_ = nullptr;
        QAction* acaoExportarSqlCsv_ = nullptr;
        QAction* acaoExportarBancoXlsx_ = nullptr;
        QAction* acaoExportarBancoDuckDb_ = nullptr;
        QAction* acaoExportarPastaCsv_ = nullptr;
        QAction* acaoLimparFiltros_ = nullptr;
        QAction* acaoExecutarSql_ = nullptr;
        QAction* acaoExecutarTermos_ = nullptr;
        QAction* acaoToggleLog_ = nullptr;
        QList<QAction*> acoesLinhas_;

        QToolButton* botaoLogStatus_ = nullptr;
        QToolButton* botaoCancelar_ = nullptr;
        QLabel* mensagemStatus_ = nullptr;
        QLabel* rotuloMotorStatus_ = nullptr;
        QLabel* rotuloOcultas_ = nullptr;
        QAction* acaoFavoritar_ = nullptr;
        QAction* acaoColunas_ = nullptr;
        QPointer<QDialog> dialogoSobre_;
    };

} // namespace mdb2sql
