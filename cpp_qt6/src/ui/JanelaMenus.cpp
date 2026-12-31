// The menu bar of the main window.
#include "ui/JanelaPrincipal.h"

#include "ui/PainelLog.h"
#include "ui/PainelPesquisaAvancada.h"
#include "ui/Tema.h"

#include <QAction>
#include <QActionGroup>
#include <QComboBox>
#include <QKeySequence>
#include <QMenu>
#include <QMenuBar>
#include <QPushButton>
#include <QTabWidget>

namespace mdb2sql {

    void JanelaPrincipal::montarMenus() {
        menuBar()->setFixedHeight(tema::alturaBarraMenu);

        // 1. Arquivo (matches Python/Go/Rust/Zig top-level menu structure)
        QMenu* menuArquivo = menuBar()->addMenu(QStringLiteral("&Arquivo"));
        acaoAbrir_ = menuArquivo->addAction(QStringLiteral("&Abrir..."), QKeySequence::Open);
        acaoAbrir_->setObjectName(QStringLiteral("acaoAbrir"));
        connect(acaoAbrir_, &QAction::triggered, this, &JanelaPrincipal::escolherArquivo);

        acaoReabrir_ = menuArquivo->addAction(QStringLiteral("&Reabrir"), QKeySequence::Refresh);
        acaoReabrir_->setObjectName(QStringLiteral("acaoReabrir"));
        acaoReabrir_->setEnabled(false);
        connect(acaoReabrir_, &QAction::triggered, this, &JanelaPrincipal::reabrirBanco);

        menuArquivo->addSeparator();
        acaoSalvarSqlite_ = menuArquivo->addAction(
            QStringLiteral("Salvar &como..."), QKeySequence(QStringLiteral("Ctrl+Shift+S")));
        acaoSalvarSqlite_->setObjectName(QStringLiteral("acaoSalvarSqlite"));
        acaoSalvarSqlite_->setEnabled(false);
        connect(acaoSalvarSqlite_, &QAction::triggered, this, &JanelaPrincipal::salvarBanco);

        menuExportar_ = menuArquivo->addMenu(QStringLiteral("E&xportar"));
        acaoExportarTabelaCsv_ =
            menuExportar_->addAction(QStringLiteral("Tabela atual (CSV / Excel / DuckDB)..."));
        acaoExportarTabelaCsv_->setObjectName(QStringLiteral("acaoExportarTabelaCsv"));
        acaoExportarTabelaCsv_->setEnabled(false);
        connect(acaoExportarTabelaCsv_, &QAction::triggered, this,
                &JanelaPrincipal::exportarTabelaAtualCsv);

        acaoExportarSqlCsv_ =
            menuExportar_->addAction(QStringLiteral("Resultado do SQL (CSV / Excel / DuckDB)..."));
        acaoExportarSqlCsv_->setObjectName(QStringLiteral("acaoExportarSqlCsv"));
        acaoExportarSqlCsv_->setEnabled(false);
        connect(acaoExportarSqlCsv_, &QAction::triggered, this,
                &JanelaPrincipal::exportarSqlAtualCsv);

        menuExportar_->addSeparator();
        acaoExportarBancoXlsx_ =
            menuExportar_->addAction(QStringLiteral("Banco inteiro (Excel .xlsx)..."));
        acaoExportarBancoXlsx_->setObjectName(QStringLiteral("acaoExportarBancoXlsx"));
        acaoExportarBancoXlsx_->setEnabled(false);
        connect(acaoExportarBancoXlsx_, &QAction::triggered, this,
                [this] { exportarBanco(QStringLiteral("Excel"), QStringLiteral("xlsx")); });

        acaoExportarBancoDuckDb_ =
            menuExportar_->addAction(QStringLiteral("Banco inteiro (DuckDB .duckdb)..."));
        acaoExportarBancoDuckDb_->setObjectName(QStringLiteral("acaoExportarBancoDuckDb"));
        acaoExportarBancoDuckDb_->setEnabled(false);
        connect(acaoExportarBancoDuckDb_, &QAction::triggered, this,
                [this] { exportarBanco(QStringLiteral("DuckDB"), QStringLiteral("duckdb")); });

        acaoExportarPastaCsv_ =
            menuExportar_->addAction(QStringLiteral("Todas as tabelas em CSV (um arquivo por tabela)..."));
        acaoExportarPastaCsv_->setObjectName(QStringLiteral("acaoExportarPastaCsv"));
        acaoExportarPastaCsv_->setEnabled(false);
        connect(acaoExportarPastaCsv_, &QAction::triggered, this,
                &JanelaPrincipal::exportarBancoPastaCsvMenu);

        botaoExportar_->setMenu(menuExportar_);

        menuArquivo->addSeparator();
        acaoFechar_ = menuArquivo->addAction(QStringLiteral("&Fechar"), QKeySequence::Close);
        acaoFechar_->setObjectName(QStringLiteral("acaoFechar"));
        acaoFechar_->setEnabled(false);
        connect(acaoFechar_, &QAction::triggered, this, &JanelaPrincipal::fecharBanco);

        menuArquivo->addSeparator();
        QAction* acaoSair = menuArquivo->addAction(QStringLiteral("Sa&ir"), QKeySequence::Quit);
        connect(acaoSair, &QAction::triggered, this, &QWidget::close);
        addAction(acaoSair);

        // 2. Editar
        QMenu* menuEditar = menuBar()->addMenu(QStringLiteral("&Editar"));
        QAction* acaoCopiarCelula =
            menuEditar->addAction(QStringLiteral("&Copiar valor"), QKeySequence::Copy);
        acaoCopiarCelula->setObjectName(QStringLiteral("acaoCopiarCelula"));
        connect(acaoCopiarCelula, &QAction::triggered, this, &JanelaPrincipal::copiarCelulaAtiva);

        QAction* acaoCopiarLinha = menuEditar->addAction(QStringLiteral("Copiar &linha"));
        connect(acaoCopiarLinha, &QAction::triggered, this,
                [this] { copiarLinhaAtiva(false); });

        QAction* acaoCopiarLinhaCab =
            menuEditar->addAction(QStringLiteral("Copiar linha com &cabeçalho"));
        connect(acaoCopiarLinhaCab, &QAction::triggered, this,
                [this] { copiarLinhaAtiva(true); });

        QAction* acaoCopiarLog = menuEditar->addAction(QStringLiteral("Copiar todo o &Log"));
        connect(acaoCopiarLog, &QAction::triggered, painelLog_, &PainelLog::copiarTudo);

        menuEditar->addSeparator();
        QAction* acaoPesquisar =
            menuEditar->addAction(QStringLiteral("&Pesquisar"), QKeySequence::Find);
        connect(acaoPesquisar, &QAction::triggered, this, &JanelaPrincipal::focarBuscaDados);

        acaoLimparFiltros_ = menuEditar->addAction(QStringLiteral("&Limpar filtros"));
        acaoLimparFiltros_->setObjectName(QStringLiteral("acaoLimparFiltros"));
        acaoLimparFiltros_->setEnabled(false);
        connect(acaoLimparFiltros_, &QAction::triggered, this,
                &JanelaPrincipal::limparFiltrosAtivos);

        // 3. Exibir
        QMenu* menuExibir = menuBar()->addMenu(QStringLiteral("E&xibir"));
        const QStringList nomesAbas = {
            QStringLiteral("&Dados"),
            QStringLiteral("&Schema"),
            QStringLiteral("S&QL"),
            QStringLiteral("Pesquisa &Avançada"),
        };
        for (int i = 0; i < nomesAbas.size(); ++i) {
            QAction* acaoAba = menuExibir->addAction(nomesAbas.at(i));
            acaoAba->setObjectName(QStringLiteral("acaoAba_%1").arg(i));
            connect(acaoAba, &QAction::triggered, this,
                    [this, i] { abas_->setCurrentIndex(i); });
        }

        menuExibir->addSeparator();
        QMenu* menuLinhas = menuExibir->addMenu(QStringLiteral("Linhas"));
        auto* grupoLinhas = new QActionGroup(this);
        grupoLinhas->setExclusive(true);
        acoesLinhas_.clear();
        for (int i = 0; i < seletorLinhas_->count(); ++i) {
            QAction* acaoLim = menuLinhas->addAction(seletorLinhas_->itemText(i));
            acaoLim->setObjectName(QStringLiteral("acaoLinhas_%1").arg(seletorLinhas_->itemText(i)));
            acaoLim->setCheckable(true);
            acaoLim->setChecked(i == seletorLinhas_->currentIndex());
            grupoLinhas->addAction(acaoLim);
            acoesLinhas_.append(acaoLim);
            connect(acaoLim, &QAction::triggered, this,
                    [this, i] { seletorLinhas_->setCurrentIndex(i); });
        }

        menuExibir->addSeparator();
        acaoExecutarSql_ = menuExibir->addAction(QStringLiteral("&Executar SQL"));
        acaoExecutarSql_->setObjectName(QStringLiteral("acaoExecutarSql"));
        acaoExecutarSql_->setEnabled(false);
        connect(acaoExecutarSql_, &QAction::triggered, this, [this] {
            abas_->setCurrentIndex(2);
            executarConsultaSql();
        });

        acaoExecutarTermos_ =
            menuExibir->addAction(QStringLiteral("Pesquisar termos"));
        acaoExecutarTermos_->setObjectName(QStringLiteral("acaoExecutarTermos"));
        acaoExecutarTermos_->setEnabled(painelTermos_->podeExecutarPesquisa());
        connect(painelTermos_, &PainelPesquisaAvancada::disponibilidadePesquisaAlterada,
                acaoExecutarTermos_, &QAction::setEnabled);
        connect(acaoExecutarTermos_, &QAction::triggered, this, [this] {
            abas_->setCurrentIndex(3);
            painelTermos_->executarPesquisa();
        });

        menuExibir->addSeparator();
        acaoToggleLog_ = menuExibir->addAction(QStringLiteral("&Log"));
        acaoToggleLog_->setObjectName(QStringLiteral("acaoToggleLog"));
        acaoToggleLog_->setCheckable(true);
        acaoToggleLog_->setChecked(false);
        connect(acaoToggleLog_, &QAction::toggled, this,
                &JanelaPrincipal::definirVisibilidadeLog);

        // 4. Configurações
        QMenu* menuConfig = menuBar()->addMenu(QStringLiteral("&Configurações"));
        QMenu* menuTema = menuConfig->addMenu(QStringLiteral("&Tema"));
        auto* grupoTema = new QActionGroup(this);
        grupoTema->setExclusive(true);
        QAction* acaoClaro = menuTema->addAction(QStringLiteral("&Claro"));
        acaoClaro->setCheckable(true);
        acaoClaro->setChecked(!temaEscuro_);
        grupoTema->addAction(acaoClaro);
        connect(acaoClaro, &QAction::triggered, this, [this] { alternarTema(false); });
        QAction* acaoEscuro = menuTema->addAction(QStringLiteral("&Escuro"));
        acaoEscuro->setCheckable(true);
        acaoEscuro->setChecked(temaEscuro_);
        grupoTema->addAction(acaoEscuro);
        connect(acaoEscuro, &QAction::triggered, this, [this] { alternarTema(true); });

        // 5. Ajuda
        QMenu* menuAjuda = menuBar()->addMenu(QStringLiteral("Aj&uda"));
        QAction* acaoSobre = menuAjuda->addAction(QStringLiteral("&Sobre o mdb2sql"));
        acaoSobre->setObjectName(QStringLiteral("acaoSobre"));
        connect(acaoSobre, &QAction::triggered, this, &JanelaPrincipal::mostrarSobre);
    }

} // namespace mdb2sql
