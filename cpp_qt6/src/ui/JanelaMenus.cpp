// The menu bar of the main window.
#include "dominio/Idioma.h"
#include "ui/JanelaPrincipal.h"

#include "ui/Colunas.h"
#include "ui/ListaTabelas.h"
#include "ui/PainelLog.h"
#include "ui/PainelPesquisaAvancada.h"
#include "ui/Tema.h"
#include "ui/Textos.h"

#include <QAction>
#include <QActionGroup>
#include <QComboBox>
#include <QKeySequence>
#include <QLineEdit>
#include <QMenu>
#include <QMenuBar>
#include <QPushButton>
#include <QTabWidget>

namespace mdb2sql {

    void JanelaPrincipal::montarMenus() {
        menuBar()->setFixedHeight(tema::alturaBarraMenu);

        // 1. Arquivo (matches Python/Go/Rust/Zig top-level menu structure)
        QMenu* menuArquivo = comTexto(menuBar()->addMenu(QString()), "menu.file");
        acaoAbrir_ = comTexto(menuArquivo->addAction(QString(), QKeySequence::Open), "action.open");
        acaoAbrir_->setObjectName(QStringLiteral("acaoAbrir"));
        connect(acaoAbrir_, &QAction::triggered, this, &JanelaPrincipal::escolherArquivo);

        acaoAbrirDigitado_ = comTexto(menuArquivo->addAction(QString()), "action.open_typed");
        connect(acaoAbrirDigitado_, &QAction::triggered, this, [this] {
            const QString digitado = caminho_->text().trimmed();
            digitado.isEmpty() ? escolherArquivo() : abrirBanco(digitado);
        });

        acaoReabrir_ = comTexto(menuArquivo->addAction(QString(), QKeySequence::Refresh), "action.reload");
        acaoReabrir_->setObjectName(QStringLiteral("acaoReabrir"));
        acaoReabrir_->setEnabled(false);
        connect(acaoReabrir_, &QAction::triggered, this, &JanelaPrincipal::reabrirBanco);

        menuArquivo->addSeparator();
        acaoSalvar_ = comTexto(menuArquivo->addAction(QString(), QKeySequence::Save), "action.save");
        acaoSalvar_->setObjectName(QStringLiteral("acaoSalvar"));
        connect(acaoSalvar_, &QAction::triggered, this, [this] { salvarBanco(); });
        acaoSalvarSqlite_ = comTexto(menuArquivo->addAction(QString(), QKeySequence(QStringLiteral("Ctrl+Shift+S"))), "action.save_as");
        acaoSalvarSqlite_->setObjectName(QStringLiteral("acaoSalvarSqlite"));
        acaoSalvarSqlite_->setEnabled(false);
        connect(acaoSalvarSqlite_, &QAction::triggered, this, [this] { salvarBanco(true); });

        menuExportar_ = comTexto(menuArquivo->addMenu(QString()), "menu.export");
        montarMenuExportar();

        menuArquivo->addSeparator();
        acaoFechar_ = comTexto(menuArquivo->addAction(QString(), QKeySequence::Close), "action.close");
        acaoFechar_->setObjectName(QStringLiteral("acaoFechar"));
        acaoFechar_->setEnabled(false);
        connect(acaoFechar_, &QAction::triggered, this, &JanelaPrincipal::fecharBanco);

        menuArquivo->addSeparator();
        QAction* acaoSair = comTexto(menuArquivo->addAction(QString(), QKeySequence::Quit), "action.quit");
        connect(acaoSair, &QAction::triggered, this, &QWidget::close);
        addAction(acaoSair);

        // 2. Editar
        QMenu* menuEditar = comTexto(menuBar()->addMenu(QString()), "menu.edit");
        QAction* acaoCopiarCelula =
            comTexto(menuEditar->addAction(QString(), QKeySequence::Copy), "action.copy_value");
        acaoCopiarCelula->setObjectName(QStringLiteral("acaoCopiarCelula"));
        connect(acaoCopiarCelula, &QAction::triggered, this, &JanelaPrincipal::copiarCelulaAtiva);

        QAction* acaoCopiarLinha = comTexto(menuEditar->addAction(QString()), "action.copy_row");
        connect(acaoCopiarLinha, &QAction::triggered, this,
                [this] { copiarLinhaAtiva(false); });

        QAction* acaoCopiarLinhaCab =
            comTexto(menuEditar->addAction(QString()), "action.copy_row_header");
        connect(acaoCopiarLinhaCab, &QAction::triggered, this,
                [this] { copiarLinhaAtiva(true); });

        QAction* acaoCopiarLog = comTexto(menuEditar->addAction(QString()), "action.copy_log");
        connect(acaoCopiarLog, &QAction::triggered, painelLog_, &PainelLog::copiarTudo);

        menuEditar->addSeparator();
        QAction* acaoPesquisar =
            comTexto(menuEditar->addAction(QString(), QKeySequence::Find), "action.find");
        connect(acaoPesquisar, &QAction::triggered, this, &JanelaPrincipal::focarBuscaDados);
        acaoFiltrarValor_ = comTexto(menuEditar->addAction(QString()), "action.filter_value");
        acaoFiltrarValor_->setObjectName(QStringLiteral("acaoFiltrarValor"));
        connect(acaoFiltrarValor_, &QAction::triggered, this, &JanelaPrincipal::filtrarPelaCelula);

        acaoLimparFiltros_ = comTexto(menuEditar->addAction(QString()), "action.clear_filters");
        acaoLimparFiltros_->setObjectName(QStringLiteral("acaoLimparFiltros"));
        acaoLimparFiltros_->setEnabled(false);
        connect(acaoLimparFiltros_, &QAction::triggered, this,
                &JanelaPrincipal::limparFiltrosAtivos);
        menuEditar->addSeparator();
        montarMenuMarcas(menuEditar);

        // 3. Exibir
        QMenu* menuExibir = comTexto(menuBar()->addMenu(QString()), "menu.view");
        int i = 0;
        for (const char* chave : {"tab.data_menu", "tab.schema_menu", "tab.sql_menu", "tab.terms_menu"}) {
            QAction* acaoAba = comTexto(menuExibir->addAction(QString()), chave);
            acaoAba->setObjectName(QStringLiteral("acaoAba_%1").arg(i));
            connect(acaoAba, &QAction::triggered, this,
                    [this, i] { abas_->setCurrentIndex(i); });
            ++i;
        }

        menuExibir->addSeparator();
        QMenu* menuLinhas = comTexto(menuExibir->addMenu(QString()), "rows.label");
        auto* grupoLinhas = new QActionGroup(this);
        grupoLinhas->setExclusive(true);
        acoesLinhas_.clear();
        for (int i = 0; i < seletorLinhas_->count(); ++i) {
            const int linhas = seletorLinhas_->itemData(i).toInt();
            QAction* acaoLim = linhas == kLinhasAjustadas ? comTexto(menuLinhas->addAction(QString()), "rows.fit")
                                                          : menuLinhas->addAction(QString::number(linhas));
            acaoLim->setObjectName(QStringLiteral("acaoLinhas_%1").arg(linhas));
            acaoLim->setCheckable(true);
            acaoLim->setChecked(i == seletorLinhas_->currentIndex());
            grupoLinhas->addAction(acaoLim);
            acoesLinhas_.append(acaoLim);
            connect(acaoLim, &QAction::triggered, this,
                    [this, i] { seletorLinhas_->setCurrentIndex(i); });
        }

        acaoColunas_ = comTexto(menuExibir->addAction(QString()), "action.columns");
        acaoColunas_->setObjectName(QStringLiteral("acaoColunas"));
        connect(acaoColunas_, &QAction::triggered, this, [this] {
            abas_->setCurrentIndex(0);
            colunasDados_->abrirCaixa();
        });
        QMenu* menuEscopo = comTexto(menuExibir->addMenu(QString()), "scope.name");
        auto* grupoEscopo = new QActionGroup(this);
        const auto escopo = [this, menuEscopo, grupoEscopo](const char* chave, const QString& nome, bool soTabelaAtual) {
            QAction* acao = comTexto(menuEscopo->addAction(QString()), chave);
            acao->setObjectName(nome);
            acao->setCheckable(true);
            acao->setChecked(soTabelaAtual == prefs_.soTabelaAtual);
            grupoEscopo->addAction(acao);
            connect(acao, &QAction::triggered, this, [this, soTabelaAtual] { definirEscopo(soTabelaAtual); });
            return acao;
        };
        acaoEscopoAtual_ = escopo("scope.table", QStringLiteral("acaoEscopoTabela"), true);
        acaoEscopoTodas_ = escopo("scope.all", QStringLiteral("acaoEscopoTodas"), false);
        acaoSoMarcadas_ = comTexto(menuExibir->addAction(QString()), "action.only_marked");
        acaoSoMarcadas_->setObjectName(QStringLiteral("acaoSoMarcadas"));
        acaoSoMarcadas_->setCheckable(true);
        connect(acaoSoMarcadas_, &QAction::toggled, this, &JanelaPrincipal::definirSoMarcadas);
        QAction* acaoTabelas = comTexto(menuExibir->addAction(QString()), "action.go_tables");
        connect(acaoTabelas, &QAction::triggered, this, [this] { listaTabelas_->setFocus(); });
        acaoFavoritar_ = comTexto(menuExibir->addAction(QString(), QKeySequence(QStringLiteral("Ctrl+D"))), "action.fav_toggle");
        acaoFavoritar_->setObjectName(QStringLiteral("acaoFavoritar"));
        connect(acaoFavoritar_, &QAction::triggered, this, [this] { alternarFavorita(tabelaAtual_); });

        menuExibir->addSeparator();
        acaoExecutarSql_ = comTexto(menuExibir->addAction(QString()), "action.run_sql");
        acaoExecutarSql_->setObjectName(QStringLiteral("acaoExecutarSql"));
        acaoExecutarSql_->setEnabled(false);
        connect(acaoExecutarSql_, &QAction::triggered, this, [this] {
            abas_->setCurrentIndex(2);
            executarConsultaSql();
        });
        acaoModelos_ = comTexto(menuExibir->addAction(QString()), "button.templates");
        acaoModelos_->setObjectName(QStringLiteral("acaoModelos"));
        connect(acaoModelos_, &QAction::triggered, this, [this] {
            abas_->setCurrentIndex(2);
            botaoModelos_->showMenu();
        });

        acaoExecutarTermos_ =
            comTexto(menuExibir->addAction(QString()), "terms.run");
        acaoExecutarTermos_->setObjectName(QStringLiteral("acaoExecutarTermos"));
        acaoExecutarTermos_->setEnabled(painelTermos_->podeExecutarPesquisa());
        connect(painelTermos_, &PainelPesquisaAvancada::disponibilidadePesquisaAlterada,
                acaoExecutarTermos_, &QAction::setEnabled);
        connect(acaoExecutarTermos_, &QAction::triggered, this, [this] {
            abas_->setCurrentIndex(3);
            painelTermos_->executarPesquisa();
        });

        menuExibir->addSeparator();
        acaoToggleLog_ = comTexto(menuExibir->addAction(QString()), "menu.log");
        acaoToggleLog_->setObjectName(QStringLiteral("acaoToggleLog"));
        acaoToggleLog_->setCheckable(true);
        acaoToggleLog_->setChecked(false);
        connect(acaoToggleLog_, &QAction::toggled, this,
                &JanelaPrincipal::definirVisibilidadeLog);

        // 4. Configurações
        montarMenuConfiguracoes();

        // 5. Ajuda
        QMenu* menuAjuda = comTexto(menuBar()->addMenu(QString()), "menu.help");
        QAction* acaoSobre = comTexto(menuAjuda->addAction(QString()), "menu.about");
        acaoSobre->setObjectName(QStringLiteral("acaoSobre"));
        connect(acaoSobre, &QAction::triggered, this, &JanelaPrincipal::mostrarSobre);
    }

} // namespace mdb2sql
