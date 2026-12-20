#include "ui/PainelPesquisaAvancada.h"

#include "ui/Tema.h"

#include <QCheckBox>
#include <QComboBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QListWidget>
#include <QLocale>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSplitter>
#include <QTableView>
#include <QVBoxLayout>

namespace mdb2sql {

    namespace {

        QString formatarNum(qint64 valor) {
            return QLocale(QLocale::Portuguese, QLocale::Brazil).toString(valor);
        }

    } // namespace

    PainelPesquisaAvancada::PainelPesquisaAvancada(QWidget* pai) : QWidget(pai) {
        auto* raiz = new QVBoxLayout(this);
        raiz->setContentsMargins(tema::espacoGrupo, tema::espacoGrupo, tema::espacoGrupo,
                                 tema::espacoCurto);
        raiz->setSpacing(tema::espacoCurto);

        caixaTermos_ = new QPlainTextEdit;
        caixaTermos_->setObjectName(QStringLiteral("caixaTermosAvancada"));
        caixaTermos_->setPlaceholderText(
            QStringLiteral("Cole um termo por linha (ignora maiusculas e acentos)"));
        caixaTermos_->setMaximumHeight(tema::alturaCaixaTermos);
        raiz->addWidget(caixaTermos_);

        auto* controles = new QHBoxLayout;
        controles->setSpacing(tema::espacoGrupo);

        seletorModo_ = new QComboBox;
        seletorModo_->setObjectName(QStringLiteral("modoPesquisaAvancada"));
        seletorModo_->addItem(QStringLiteral("Exato"), false);
        seletorModo_->addItem(QStringLiteral("Contem"), true);

        seletorEscopo_ = new QComboBox;
        seletorEscopo_->setObjectName(QStringLiteral("escopoPesquisaAvancada"));
        seletorEscopo_->addItem(QStringLiteral("Todas as tabelas"), false);
        seletorEscopo_->addItem(QStringLiteral("Tabela atual"), true);

        checkIgnorarVazias_ = new QCheckBox(QStringLiteral("Ignorar vazias"));
        checkIgnorarVazias_->setObjectName(QStringLiteral("checkIgnorarVazias"));
        checkIgnorarVazias_->setChecked(true);

        checkIgnorarTraco_ = new QCheckBox(QStringLiteral("Ignorar '-'"));
        checkIgnorarTraco_->setObjectName(QStringLiteral("checkIgnorarTraco"));
        checkIgnorarTraco_->setChecked(true);

        botaoPesquisar_ = new QPushButton(QStringLiteral("Pesquisar termos"));
        botaoPesquisar_->setObjectName(QStringLiteral("botaoPesquisarTermos"));
        botaoPesquisar_->setEnabled(false);

        botaoExportarCsv_ = new QPushButton(QStringLiteral("Exportar CSV..."));
        botaoExportarCsv_->setObjectName(QStringLiteral("botaoExportarTermosCsv"));
        botaoExportarCsv_->setEnabled(false);

        controles->addWidget(seletorModo_);
        controles->addWidget(seletorEscopo_);
        controles->addWidget(checkIgnorarVazias_);
        controles->addWidget(checkIgnorarTraco_);
        controles->addStretch(1);
        controles->addWidget(botaoPesquisar_);
        controles->addWidget(botaoExportarCsv_);
        raiz->addLayout(controles);

        resumo_ = new QLabel;
        resumo_->setObjectName(QStringLiteral("resumoPesquisaAvancada"));
        rotuloNaoEncontrados_ = new QLabel;
        rotuloNaoEncontrados_->setWordWrap(true);
        rotuloNaoEncontrados_->setVisible(false);
        raiz->addWidget(resumo_);
        raiz->addWidget(rotuloNaoEncontrados_);

        auto* divisor = new QSplitter;
        listaTabelasHit_ = new QListWidget;
        listaTabelasHit_->setObjectName(QStringLiteral("listaTabelasTermos"));

        modeloResultado_ = new ModeloPaginaTabela(this);
        gradeResultado_ = new QTableView;
        gradeResultado_->setObjectName(QStringLiteral("gradePesquisaAvancada"));
        gradeResultado_->setModel(modeloResultado_);
        gradeResultado_->setAlternatingRowColors(true);
        gradeResultado_->setEditTriggers(QAbstractItemView::NoEditTriggers);
        gradeResultado_->verticalHeader()->setDefaultSectionSize(tema::alturaLinhaGrade);
        gradeResultado_->horizontalHeader()->setMaximumSectionSize(tema::larguraMaxColuna);

        divisor->addWidget(listaTabelasHit_);
        divisor->addWidget(gradeResultado_);
        divisor->setStretchFactor(1, 1);
        divisor->setSizes({tema::larguraListaTermos, tema::larguraGradeTermos});
        divisor->setChildrenCollapsible(false);
        raiz->addWidget(divisor, 1);

        connect(botaoPesquisar_, &QPushButton::clicked, this,
                &PainelPesquisaAvancada::iniciarPesquisa);
        connect(listaTabelasHit_, &QListWidget::currentRowChanged, this,
                &PainelPesquisaAvancada::aoTabelaResultadoSelecionada);
        connect(botaoExportarCsv_, &QPushButton::clicked, this, [this] {
            if (!modeloResultado_->pagina().colunas.isEmpty()) {
                emit exportacaoCsvSolicitada(modeloResultado_->pagina());
            }
        });
    }

    void PainelPesquisaAvancada::definirBancoAberto(bool aberto) {
        botaoPesquisar_->setEnabled(aberto);
        if (!aberto) {
            limpar();
        }
    }

    void PainelPesquisaAvancada::definirTabelaAtual(const QString& tabela) {
        tabelaAtual_ = tabela;
    }

    void PainelPesquisaAvancada::limpar() {
        ultimoResultado_ = ResultadoPesquisaTermos{};
        listaTabelasHit_->clear();
        modeloResultado_->limpar();
        resumo_->clear();
        rotuloNaoEncontrados_->clear();
        rotuloNaoEncontrados_->setVisible(false);
        botaoExportarCsv_->setEnabled(false);
    }

    void PainelPesquisaAvancada::iniciarPesquisa() {
        const QString texto = caixaTermos_->toPlainText();
        if (texto.trimmed().isEmpty() && checkIgnorarVazias_->isChecked()) {
            return;
        }
        OpcoesTermos op;
        op.contem = seletorModo_->currentData().toBool();
        op.ignorarVazias = checkIgnorarVazias_->isChecked();
        op.ignorarTraco = checkIgnorarTraco_->isChecked();
        const bool apenasAtual = seletorEscopo_->currentData().toBool();
        if (apenasAtual && tabelaAtual_.isEmpty()) {
            resumo_->setText(QStringLiteral("Selecione uma tabela antes de pesquisar na tabela atual."));
            return;
        }
        const QString restrita = apenasAtual ? tabelaAtual_ : QString();
        resumo_->setText(QStringLiteral("Pesquisando..."));
        emit pesquisaSolicitada(texto, op, restrita);
    }

    void PainelPesquisaAvancada::aplicarResultado(const ResultadoPesquisaTermos& resultado,
                                                  qint64 duracaoMs) {
        ultimoResultado_ = resultado;
        listaTabelasHit_->clear();
        modeloResultado_->limpar();
        botaoExportarCsv_->setEnabled(false);

        const qsizetype buscados = resultado.termosBuscados.size();
        const qsizetype achados = buscados - resultado.naoEncontrados.size();
        resumo_->setText(
            QStringLiteral("%1 de %2 termos encontrados em %3 tabela(s) (%4 ms, %5 repetido(s))")
                .arg(achados)
                .arg(buscados)
                .arg(resultado.tabelas.size())
                .arg(formatarNum(duracaoMs))
                .arg(resultado.repetidos));

        if (!resultado.naoEncontrados.isEmpty()) {
            rotuloNaoEncontrados_->setText(
                QStringLiteral("Nao encontrados: %1")
                    .arg(resultado.naoEncontrados.join(QStringLiteral(", "))));
            rotuloNaoEncontrados_->setVisible(true);
        } else {
            rotuloNaoEncontrados_->setVisible(false);
        }

        for (const ResultadoTabelaTermos& hit : resultado.tabelas) {
            listaTabelasHit_->addItem(
                QStringLiteral("%1 (%2)").arg(hit.tabela, formatarNum(hit.linhasEncontradas)));
        }
        if (!resultado.tabelas.isEmpty()) {
            listaTabelasHit_->setCurrentRow(0);
        }
    }

    void PainelPesquisaAvancada::aoTabelaResultadoSelecionada(int linha) {
        if (linha < 0 || linha >= static_cast<int>(ultimoResultado_.tabelas.size())) {
            modeloResultado_->limpar();
            botaoExportarCsv_->setEnabled(false);
            return;
        }
        modeloResultado_->definirPagina(ultimoResultado_.tabelas.at(linha).pagina);
        gradeResultado_->resizeColumnsToContents();
        botaoExportarCsv_->setEnabled(true);
    }

} // namespace mdb2sql
