// Independent Advanced Search tab widget:
// - Segmented target ("Nova pesquisa" | "No resultado"), "Limpar", "Voltar", "Pesquisar"
// - 3 vertically resizable non-collapsible boxes (Terms, with its steps: EtapasTermos.h | Results | Not found) + horizontal
//   List|Grid splitter
// - Independent row markings of each table ("So as marcadas", "Desmarcar todas", Space toggle) and export/copy/save prompts
#pragma once

#include "infra/PesquisaTermos.h"
#include "modelos/ModeloPaginaTabela.h"
#include "ui/Caixas.h"
#include "ui/EtapasTermos.h"

#include <QHash>
#include <QSet>
#include <QWidget>

#include <functional>
#include <optional>

class QButtonGroup;
class QCheckBox;
class QLabel;
class QListWidget;
class QMenu;
class QPushButton;
class QSortFilterProxyModel;
class QSplitter;
class QTableView;

namespace mdb2sql {

    class ColunasDaGrade;
    class DicaTermos;

    class PainelPesquisaAvancada : public QWidget {
        Q_OBJECT
        Q_DISABLE_COPY_MOVE(PainelPesquisaAvancada)

    public:
        enum class EscolhaMarcadas {
            Cancelar,
            SomenteMarcadas,
            ResultadoCompleto
        };

        explicit PainelPesquisaAvancada(QWidget* pai = nullptr);

        void definirBancoAberto(bool aberto);
        void definirTabelaAtual(const QString& tabela);
        void aplicarResultado(const ResultadoPesquisaTermos& resultado, qint64 duracaoMs);
        [[nodiscard]] bool podeExecutarPesquisa() const;
        void executarPesquisa();
        void cancelarPesquisa(); // what was on the screen before it comes back
        void limpar();
        void definirPreferencias(const PreferenciasPesquisa& preferencias); // the stored ones, for the next searches
        void definirContem(bool contem);
        // How many rows the grid shows (Rows of the Data tab), asked at every table; without it, all the ones read.
        void definirLinhasNaTela(std::function<int()> quantas);
        void atualizarLinhasNaTela(); // the choice or the height of the window changed
        [[nodiscard]] ColunasDaGrade* colunas() const;
        [[nodiscard]] bool obterSelecaoResultado(const ModeloPaginaTabela** modelo,
                                                 QModelIndex* indiceFonte) const;

        [[nodiscard]] bool temLinhasMarcadas() const;
        [[nodiscard]] int totalLinhasMarcadas() const;
        [[nodiscard]] QSet<qint64> marcasDaTabela(const QString& tabela) const;
        [[nodiscard]] bool temMarcasNaTela() const; // in the table on the screen
        void alternarMarcaLinhaAtual();
        void desmarcarTodas(); // of the table on the screen
        [[nodiscard]] QList<QPair<QString, PaginaDados>> paginasMarcadasTodas() const;
        [[nodiscard]] QStringList tabelasEncontradas() const;
        [[nodiscard]] QHash<QString, PaginaDados> paginasInteiras() const; // of the tables with every row found in the memory
        // Every row found in the table on the screen or, if it has marked ones and the answer is so, only them.
        void copiarDadosResultado();
        void receberAchadas(const PaginaDados& pagina); // for achadasSolicitadas; late for another copy or result: ignored
        [[nodiscard]] const QList<EtapaPesquisaTermos>& etapasDoResultado() const { return ultimoResultado_.etapas; }
        [[nodiscard]] bool temRelatorio() const { return !pesquisando_ && !ultimoResultado_.tabelas.isEmpty(); }
        // The report with every table of the result; with marked rows, first asks between all the rows and them.
        void pedirRelatorio(const QString& extensao);
        void definirMenuExportar(QMenu* menu); // of the Export button

        [[nodiscard]] EscolhaMarcadas perguntarEscopoMarcadas(const char* titulo, const char* pergunta, qint64 marcadas);

        // Test hook to bypass the modal question during automated tests.
        void definirEscolhaMarcadasParaTeste(std::optional<EscolhaMarcadas> escolha);
        [[nodiscard]] int perguntasMarcadasExibidas() const;

        // Accessors used by UI tests.
        [[nodiscard]] EditorTermosComEtapas* editorTermos() const;
        [[nodiscard]] QPlainTextEdit* caixaNaoEncontrados() const;
        [[nodiscard]] QSplitter* divisorVertical() const;
        [[nodiscard]] QSplitter* divisorResultado() const;
        [[nodiscard]] QTableView* gradeResultado() const;
        [[nodiscard]] ModeloPaginaTabela* modeloResultado() const;
        [[nodiscard]] const QList<EtapaPesquisaTermos>& etapasAtivas() const;

    signals:
        void etapasPesquisaSolicitada(const QList<mdb2sql::EtapaPesquisaTermos>& etapas,
                                      const QString& tabelaRestrita);
        void pesquisaCancelada();
        void relatorioSolicitado(const QString& extensao, // empty `marcadas`: every row found, no row limit
                                 const QList<QPair<QString, mdb2sql::PaginaDados>>& marcadas);
        void achadasSolicitadas(const QString& tabela); // all its rows, for receberAchadas: not all of them are here
        void copiado(const QString& aviso);             // what the status bar says of the copy
        void disponibilidadePesquisaAlterada(bool disponivel);

    private:
        struct SnapshotEtapa {
            QList<EtapaPesquisaTermos> etapas;
            QString tabelaRestrita;
            ResultadoPesquisaTermos resultado;
            qint64 duracaoMs = 0;
        };

        [[nodiscard]] OpcoesTermos lerOpcoesAtuais() const;
        void aplicarOpcoesNosControles(const OpcoesTermos& op);
        void definirAlvoNoResultado(bool noResultado);
        void aoAlvoAlterado(bool noResultado);
        void sincronizarBarraEtapas();
        void atualizarContagemTermos();
        void atualizarEstadoBotoes();
        void atualizarControlesDeMarcas();
        void podarMarcas(const ResultadoPesquisaTermos& resultado);
        [[nodiscard]] QString resumoDoResultado(const ResultadoPesquisaTermos& resultado) const;
        void mostrarTitulos();
        void limparResultado();
        void limparMarcas();
        void retraduzir();
        bool pesquisando_ = false;
        ColunasDaGrade* colunas_ = nullptr;
        QString tabelaMostrada_;
        QString copiaPedida_; // the table of the copy that waits for its rows
        void atualizarInfoResultado();
        void abrirPreferencias();

        void iniciarPesquisa();
        void voltarEtapa();
        void editarEtapa(int indice);
        void removerEtapa(int indice);
        void dispararEtapas(const QList<EtapaPesquisaTermos>& etapas, const QString& restrita);

        void reconstruirListaTabelas(const QString& preservarTabela = {});
        void aoTabelaResultadoSelecionada(int linha);
        void aoMarcasModeloAlteradas();
        void copiarPagina(PaginaDados pagina);
        void copiarTexto(const QString& texto, const QString& aviso);
        [[nodiscard]] PaginaDados paginaNaTela(const ResultadoTabelaTermos& achada) const;
        [[nodiscard]] const ResultadoTabelaTermos* tabelaResultadoAtual() const;

        bool bancoAberto_ = false;
        QString tabelaAtual_;
        QString tabelaRestritaAtiva_;
        QString textoSincronizadoEtapa1_;
        QList<EtapaPesquisaTermos> etapasAtivas_;
        QList<SnapshotEtapa> historico_;
        ResultadoPesquisaTermos ultimoResultado_;
        qint64 ultimaDuracaoMs_ = 0;

        std::function<int()> linhasNaTela_;
        QHash<QString, QSet<qint64>> marcasPorTabela_;
        std::optional<EscolhaMarcadas> escolhaMarcadasTeste_;
        int contadorPerguntasMarcadas_ = 0;

        QButtonGroup* grupoAlvo_ = nullptr;
        QPushButton* botaoAlvoNova_ = nullptr;
        QPushButton* botaoAlvoResultado_ = nullptr;
        QPushButton* botaoModoExato_ = nullptr;
        QPushButton* botaoModoContem_ = nullptr;
        PreferenciasPesquisa preferencias_; // the mode is read from its buttons
        DicaTermos* dicaTermos_ = nullptr;
        QPushButton* botaoLimpar_ = nullptr;
        QPushButton* botaoVoltar_ = nullptr;
        QPushButton* botaoPesquisar_ = nullptr;

        QSplitter* divisorVertical_ = nullptr;
        QLabel* rotuloContagemTermos_ = nullptr;
        EditorTermosComEtapas* caixaTermos_ = nullptr;

        QLabel* resumo_ = nullptr;
        QLabel* infoResultado_ = nullptr;
        QCheckBox* checkSoMarcadas_ = nullptr;
        QPushButton* botaoDesmarcarTodas_ = nullptr;
        QPushButton* botaoCopiarDados_ = nullptr;
        QPushButton* botaoExportarCsv_ = nullptr;
        QPushButton* botaoSalvar_ = nullptr;
        QSplitter* divisorResultado_ = nullptr;
        QListWidget* listaTabelasHit_ = nullptr;
        QTableView* gradeResultado_ = nullptr;
        ModeloPaginaTabela* modeloResultado_ = nullptr;
        QSortFilterProxyModel* proxyResultado_ = nullptr;

        QLabel* rotuloTituloNaoEncontrados_ = nullptr;
        QPlainTextEdit* caixaNaoEncontrados_ = nullptr;
        QPushButton* botaoCopiarNaoEncontrados_ = nullptr;
    };

} // namespace mdb2sql
