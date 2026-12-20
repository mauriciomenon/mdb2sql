// Independent Advanced Search tab widget (multi-term list, Exact/Contains, table results, CSV export).
#pragma once

#include "infra/PesquisaTermos.h"
#include "modelos/ModeloPaginaTabela.h"

#include <QWidget>

class QCheckBox;
class QComboBox;
class QLabel;
class QListWidget;
class QPlainTextEdit;
class QPushButton;
class QTableView;

namespace mdb2sql {

    class PainelPesquisaAvancada : public QWidget {
        Q_OBJECT
        Q_DISABLE_COPY_MOVE(PainelPesquisaAvancada)

    public:
        explicit PainelPesquisaAvancada(QWidget* pai = nullptr);

        void definirBancoAberto(bool aberto);
        void definirTabelaAtual(const QString& tabela);
        void aplicarResultado(const ResultadoPesquisaTermos& resultado, qint64 duracaoMs);
        void limpar();

    signals:
        void pesquisaSolicitada(const QString& texto, const mdb2sql::OpcoesTermos& opcoes,
                                const QString& tabelaRestrita);
        void exportacaoCsvSolicitada(const mdb2sql::PaginaDados& pagina);

    private:
        void iniciarPesquisa();
        void aoTabelaResultadoSelecionada(int linha);

        QString tabelaAtual_;
        ResultadoPesquisaTermos ultimoResultado_;

        QPlainTextEdit* caixaTermos_ = nullptr;
        QComboBox* seletorModo_ = nullptr;
        QComboBox* seletorEscopo_ = nullptr;
        QCheckBox* checkIgnorarVazias_ = nullptr;
        QCheckBox* checkIgnorarTraco_ = nullptr;
        QPushButton* botaoPesquisar_ = nullptr;
        QPushButton* botaoExportarCsv_ = nullptr;
        QLabel* resumo_ = nullptr;
        QLabel* rotuloNaoEncontrados_ = nullptr;
        QListWidget* listaTabelasHit_ = nullptr;
        QTableView* gradeResultado_ = nullptr;
        ModeloPaginaTabela* modeloResultado_ = nullptr;
    };

} // namespace mdb2sql
