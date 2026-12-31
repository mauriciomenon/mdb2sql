// File > Export: which rows go to a file (the table, the marked ones, the schemas, the results of the searches and of the
// SQL) and in which type. How a file is written and what the status bar says are in JanelaExportacao.cpp.
#include "ui/JanelaPrincipal.h"

#include "infra/Exportador.h"
#include "ui/Caixas.h"
#include "ui/PainelPesquisaAvancada.h"
#include "ui/Textos.h"

#include <QAction>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QLineEdit>
#include <QMenu>
#include <QPushButton>
#include <QToolButton>

#include <algorithm>
#include <utility>

namespace mdb2sql {

    namespace {

        // "CSV UTF-8 (*.csv)", the only type of a save dialog.
        QString tipoDeArquivo(const QString& extensao) {
            const char* nome = extensao == u"csv"      ? "filter.csv"
                               : extensao == u"xlsx"   ? "filter.xlsx"
                               : extensao == u"duckdb" ? "filter.duckdb"
                                                       : "filter.sqlite";
            return QStringLiteral("%1 (*.%2)").arg(t(nome), extensao);
        }

    } // namespace

    // One item per type of file: "export.csv", "export.xlsx"... name the text and, after the dot, the extension.
    QMenu* JanelaPrincipal::criarMenuDeFormatos(const char* titulo, const QString& nome, std::initializer_list<const char*> formatos,
                                                const std::function<void(const QString&)>& exportar) {
        QMenu* menu = comTexto(menuExportar_->addMenu(QString()), titulo);
        for (const char* formato : formatos) {
            const QString extensao = QString::fromLatin1(formato).section(QLatin1Char('.'), 1);
            QAction* acao = comTexto(menu->addAction(QString()), formato);
            acao->setObjectName(QStringLiteral("acaoExportar%1_%2").arg(nome, extensao));
            connect(acao, &QAction::triggered, this, [exportar, extensao] { exportar(extensao); });
        }
        return menu;
    }

    void JanelaPrincipal::montarMenuExportar() {
        const std::initializer_list<const char*> deTexto = {"export.csv", "export.xlsx"};
        const std::initializer_list<const char*> todos = {"export.csv", "export.xlsx", "export.sqlite", "export.duckdb"};
        const auto separado = [this](const char* chave, const char* nome, auto aoEscolher) {
            QAction* acao = comTexto(menuExportar_->addAction(QString()), chave);
            acao->setObjectName(QLatin1StringView(nome));
            connect(acao, &QAction::triggered, this, aoEscolher);
            return acao;
        };
        menuExportarTabela_ = criarMenuDeFormatos("export.table", QStringLiteral("Tabela"), todos,
                                                  [this](const QString& extensao) { exportarTabela(extensao); });
        menuExportarMarcadas_ = criarMenuDeFormatos("export.marked", QStringLiteral("Marcadas"), todos,
                                                    [this](const QString& extensao) { exportarMarcadas(extensao); });
        menuExportarSchemaTabela_ = criarMenuDeFormatos("export.table_schema", QStringLiteral("SchemaTabela"), deTexto,
                                                        [this](const QString& extensao) { exportarSchemaDaTabela(extensao); });
        menuExportarSchemaBanco_ = criarMenuDeFormatos("export.db_schema", QStringLiteral("SchemaBanco"), deTexto,
                                                       [this](const QString& extensao) { exportarSchemaDoBanco(extensao); });
        acaoExportarPastaCsv_ = separado("export.all_csv", "acaoExportarPastaCsv", [this] { exportarBancoPastaCsvMenu(); });
        menuExportarSql_ = criarMenuDeFormatos("export.sql", QStringLiteral("Sql"), todos,
                                               [this](const QString& extensao) { exportarSql(extensao); });
        acaoExportarBusca_ = separado("export.search_all", "acaoExportarBusca", [this] { exportarBuscaEmTodas(); });
        menuExportarTermos_ = criarMenuDeFormatos("export.terms", QStringLiteral("Termos"),
                                                  {"export.xlsx", "export.csv", "export.sqlite", "export.duckdb"},
                                                  [this](const QString& extensao) { painelTermos_->pedirRelatorio(extensao); });
        menuExportar_->addSeparator();
        acaoExportarBancoXlsx_ = separado("export.db_xlsx", "acaoExportarBancoXlsx",
                                          [this] { exportarBanco(QStringLiteral("Excel"), QStringLiteral("xlsx")); });
        acaoExportarBancoDuckDb_ = separado("export.db_duckdb", "acaoExportarBancoDuckDb",
                                            [this] { exportarBanco(QStringLiteral("DuckDB"), QStringLiteral("duckdb")); });
        botaoExportar_->setMenu(menuExportar_);
        painelTermos_->definirMenuExportar(menuExportarTermos_);
        connect(painelTermos_, &PainelPesquisaAvancada::relatorioSolicitado, this, &JanelaPrincipal::exportarRelatorioTermos);
    }

    // The name comes from a table or from the open file: what a file name cannot have goes away.
    QString JanelaPrincipal::pedirArquivo(const QString& titulo, const QString& nome, const QString& extensao) {
        return pedirDestino(titulo, nomesArquivosCsv({nome}).constFirst().chopped(3) + extensao, tipoDeArquivo(extensao), extensao);
    }

    // A folder for one CSV per table, after the question about the files it already has; empty: canceled.
    QString JanelaPrincipal::pedirPastaCsv(const QString& titulo, const QStringList& tabelas) {
        const QString pasta =
            QFileDialog::getExistingDirectory(this, titulo, QFileInfo(caminhoAtual_).absolutePath());
        if (pasta.isEmpty()) {
            return {};
        }
        const auto existentes = std::ranges::count_if(nomesArquivosCsv(tabelas), [&pasta](const QString& nome) {
            return QFileInfo::exists(QDir(pasta).filePath(nome));
        });
        if (existentes > 0 &&
            perguntar(this, {.titulo = t("export.title"),
                             .texto = tq("export.overwrite_many", existentes),
                             .botoes = {t("button.yes"), t("button.no")},
                             .padrao = 1,
                             .escape = 1}) != 0) {
            return {};
        }
        guardarPastaDeSalvar(pasta);
        return pasta;
    }

    // What the grid shows: with a search or a filter, asks between the whole table and the rows found.
    void JanelaPrincipal::exportarTabela(const QString& extensao) {
        ConsultaPagina consulta = consultaNaTela_; // read before the question: the screen may change while it is open
        if (consulta.tabela.isEmpty() || trabalhando()) {
            return;
        }
        if (std::exchange(consulta.soMarcadas, false)) {
            consulta.busca.clear(); // the grid has the marked rows, not the ones found
            consulta.filtros.clear();
        }
        if (!consulta.busca.trimmed().isEmpty() || !consulta.filtros.isEmpty()) {
            const int resposta = perguntar(
                this, {.titulo = t("export.title"),
                       .texto = tq("export.ask", totalFiltradoAtual_),
                       .botoes = {t("export.whole_table"), tq("export.found_rows", totalFiltradoAtual_), t("button.cancel")},
                       .escape = 2});
            if (resposta == 2) {
                return;
            }
            if (resposta == 0) {
                consulta.busca.clear();
                consulta.filtros.clear();
            }
        }
        const QString destino = pedirArquivo(t("export.table"), consulta.tabela, extensao);
        if (!destino.isEmpty()) {
            iniciarExportacao(destino, Gravacao::Linhas);
            controlador_.exportarTabelaCsv(consulta, destino);
        }
    }

    // Every column of the marked rows, in the order of the table.
    void JanelaPrincipal::exportarMarcadas(const QString& extensao) {
        ConsultaPagina consulta;
        consulta.tabela = consultaNaTela_.tabela;
        consulta.marcadas = marcas_.value(consulta.tabela);
        consulta.soMarcadas = true;
        if (consulta.marcadas.isEmpty() || trabalhando()) {
            return;
        }
        const QString destino = pedirArquivo(t("mark.export"), consulta.tabela + QStringLiteral("_marcadas"), extensao);
        if (!destino.isEmpty()) {
            iniciarExportacao(destino, Gravacao::Linhas);
            controlador_.exportarTabelaCsv(consulta, destino);
        }
    }

    // The result of the last query that worked, whole.
    void JanelaPrincipal::exportarSql(const QString& extensao) {
        const QString sql = ultimaSqlExecutada_.trimmed();
        if (caminhoAtual_.isEmpty() || sql.isEmpty() || trabalhando()) {
            return;
        }
        const QString destino = pedirArquivo(t("export.sql"), QStringLiteral("query"), extensao);
        if (!destino.isEmpty()) {
            iniciarExportacao(destino, Gravacao::Linhas);
            controlador_.exportarSqlCsv(sql, destino);
        }
    }

    void JanelaPrincipal::exportarSchemaDaTabela(const QString& extensao) {
        PaginaDados pagina = modeloSchema_->pagina(); // as in the Schema tab
        if (pagina.linhas.isEmpty() || trabalhando()) {
            return;
        }
        pagina.tabela += QStringLiteral("_schema");
        const QString destino = pedirArquivo(t("export.table_schema"), pagina.tabela, extensao);
        if (!destino.isEmpty()) {
            iniciarExportacao(destino, Gravacao::Linhas);
            controlador_.exportarPaginaCsv(pagina, destino);
        }
    }

    void JanelaPrincipal::exportarSchemaDoBanco(const QString& extensao) {
        if (caminhoAtual_.isEmpty() || trabalhando()) {
            return;
        }
        const QString nome = QFileInfo(caminhoAtual_).completeBaseName() + QStringLiteral("_schema");
        const QString destino = pedirArquivo(t("export.db_schema"), nome, extensao);
        if (!destino.isEmpty()) {
            iniciarExportacao(destino, Gravacao::Linhas);
            controlador_.exportarEsquemaDoBanco(modeloTabelas_->nomes(), nome, destino);
        }
    }

    // One sheet per table of the list on the screen, with the rows the search finds.
    void JanelaPrincipal::exportarBuscaEmTodas() {
        if (!achadas_ || achadas_->isEmpty() || trabalhando()) {
            return;
        }
        QStringList tabelas;
        for (const EntradaCatalogo& achada : *achadas_) {
            tabelas.append(achada.nome);
        }
        const QString termo = termoAchado_;
        const QString destino = pedirArquivo(t("export.search_all").remove(QStringLiteral("...")),
                                             QFileInfo(caminhoAtual_).completeBaseName() + QStringLiteral("_busca"), QStringLiteral("xlsx"));
        if (!destino.isEmpty()) {
            iniciarExportacao(destino, Gravacao::Tabelas);
            controlador_.exportarAchadas(termo, tabelas, destino);
        }
    }

    // One sheet, table or file per table with a hit: every row found or, with `marcadas`, only them.
    void JanelaPrincipal::exportarRelatorioTermos(const QString& extensao, const QList<QPair<QString, PaginaDados>>& marcadas) {
        if (trabalhando()) {
            return;
        }
        QStringList tabelas;
        for (const auto& [tabela, pagina] : marcadas) {
            tabelas.append(tabela);
        }
        if (marcadas.isEmpty()) {
            tabelas = painelTermos_->tabelasEncontradas();
        }
        const QString destino =
            extensao == u"csv" ? pedirPastaCsv(t("export.terms"), tabelas)
                               : pedirArquivo(t("export.terms"),
                                              QStringLiteral("%1 - %2").arg(QFileInfo(caminhoAtual_).completeBaseName(), t("tab.terms")), extensao);
        if (destino.isEmpty()) {
            return;
        }
        iniciarExportacao(destino, Gravacao::Tabelas);
        if (marcadas.isEmpty()) {
            controlador_.exportarRelatorioTermos(painelTermos_->etapasDoResultado(), tabelas, destino);
        } else {
            controlador_.exportarPaginasXlsx(marcadas, destino);
        }
    }

    void JanelaPrincipal::exportarBanco(const QString& formato, const QString& extensao) {
        if (caminhoAtual_.isEmpty() || trabalhando()) {
            return;
        }
        const QString destino = pedirArquivo(t("export.db_to").arg(formato), QFileInfo(caminhoAtual_).completeBaseName(), extensao);
        if (!destino.isEmpty()) {
            iniciarExportacao(destino, Gravacao::Tabelas);
            controlador_.exportarBancoArquivo(destino);
        }
    }

    void JanelaPrincipal::exportarBancoPastaCsvMenu() {
        if (caminhoAtual_.isEmpty() || trabalhando()) {
            return;
        }
        const QString pasta = pedirPastaCsv(t("export.choose_folder"), modeloTabelas_->nomes());
        if (!pasta.isEmpty()) {
            iniciarExportacao(pasta, Gravacao::Tabelas);
            controlador_.exportarBancoPastaCsv(pasta);
        }
    }

    void JanelaPrincipal::atualizarAcoesExportacao() {
        const bool aberto = !caminhoAtual_.isEmpty();
        const bool livre = !trabalhando();
        const bool pode = aberto && livre;
        const bool naGrade = !consultaNaTela_.tabela.isEmpty();
        const bool marcadas = !marcas_.value(consultaNaTela_.tabela).isEmpty();
        acaoAbrir_->setEnabled(livre);
        acaoAbrirDigitado_->setEnabled(livre);
        caminho_->setEnabled(livre);
        botaoAbrir_->setEnabled(livre);
        botaoCancelar_->setVisible(!livre);
        for (QAction* acao : {acaoSalvar_, acaoSalvarSqlite_, acaoReabrir_, acaoFechar_, acaoExportarBancoXlsx_, acaoExportarBancoDuckDb_}) {
            acao->setEnabled(pode);
        }
        acaoExportarPastaCsv_->setEnabled(pode && modeloTabelas_->rowCount() > 0);
        acaoExportarBusca_->setEnabled(pode && achadas_ && !achadas_->isEmpty());
        botaoExportar_->setEnabled(pode);
        menuExportar_->setEnabled(pode);
        menuExportarTabela_->setEnabled(pode && naGrade);
        menuExportarMarcadas_->setEnabled(pode && marcadas);
        menuExportarSchemaTabela_->setEnabled(pode && modeloSchema_->rowCount() > 0);
        menuExportarSchemaBanco_->setEnabled(pode);
        menuExportarSql_->setEnabled(pode && !ultimaSqlExecutada_.isEmpty());
        menuExportarTermos_->setEnabled(pode && painelTermos_->temRelatorio());
        acaoFavoritar_->setEnabled(!tabelaAtual_.isEmpty());
        acaoColunas_->setEnabled(!tabelaAtual_.isEmpty());
        botaoColunas_->setEnabled(!tabelaAtual_.isEmpty());
        acaoFiltrarValor_->setEnabled(naGrade);
        acaoMarcar_->setEnabled(naGrade);
        acaoDesmarcarTodas_->setEnabled(marcadas);
        acaoSoMarcadas_->setEnabled(marcadas);
        acaoModelos_->setEnabled(aberto);
        botaoModelos_->setEnabled(aberto);
        atualizarAcoesSql();
    }

} // namespace mdb2sql
