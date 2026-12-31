// The Schema and SQL tabs of the main window.
#include "ui/JanelaPrincipal.h"

#include "dominio/Formatacao.h"
#include "ui/Grades.h"
#include "ui/PainelLog.h"
#include "ui/RotuloElidido.h"
#include "ui/Tema.h"

#include <QAction>
#include <QHBoxLayout>
#include <QKeySequence>
#include <QLabel>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QShortcut>
#include <QTableView>
#include <QVBoxLayout>

#include <algorithm>
#include <utility>

namespace mdb2sql {

    namespace {

        constexpr int limiteLinhasSql = 1000;

    } // namespace

    QWidget* JanelaPrincipal::criarAbaSchema() {
        auto* aba = new QWidget;
        auto* layout = new QVBoxLayout(aba);
        layout->setContentsMargins(0, tema::espacoGrupo, 0, 0);
        layout->setSpacing(tema::espacoGrupo);

        modeloSchema_ = new ModeloPaginaTabela(this);
        gradeSchema_ = new QTableView;
        gradeSchema_->setObjectName(QStringLiteral("gradeSchema"));
        gradeSchema_->setAccessibleName(QStringLiteral("Estrutura da tabela"));
        gradeSchema_->setModel(modeloSchema_);
        configurarGradePadrao(gradeSchema_);
        gradeSchema_->setStyleSheet(QStringLiteral("QTableView::item { padding: 0 %1px; }"
                                                   "QHeaderView::section:horizontal { padding: 3px 11px; }")
                                        .arg(tema::paddingCelulaSchemaX));
        layout->addWidget(gradeSchema_, 1);
        return aba;
    }

    QWidget* JanelaPrincipal::criarAbaSql() {
        auto* aba = new QWidget;
        auto* layout = new QVBoxLayout(aba);
        layout->setContentsMargins(0, tema::espacoGrupo, 0, 0);
        layout->setSpacing(tema::espacoGrupo);

        editorSql_ = new QPlainTextEdit;
        editorSql_->setObjectName(QStringLiteral("editorSql"));
        editorSql_->setAccessibleName(QStringLiteral("Editor de consulta SQL"));
        editorSql_->setPlaceholderText(QStringLiteral("SELECT * FROM ..."));
        editorSql_->setToolTip(QStringLiteral("Somente leitura; Ctrl+Enter executa"));
        editorSql_->setFixedHeight(tema::alturaEditorSql);
        editorSql_->document()->setDocumentMargin(0);

        auto* barraSql = new QHBoxLayout;
        barraSql->setSpacing(tema::espacoGrupo);
        botaoExecutarSql_ = new QPushButton(QStringLiteral("Executar"));
        botaoExecutarSql_->setObjectName(QStringLiteral("botaoExecutarSql"));
        botaoExecutarSql_->setFixedHeight(tema::alturaControle);
        botaoExecutarSql_->setMinimumWidth(tema::larguraBotaoComum());
        botaoExecutarSql_->setEnabled(false);
        rodapeSql_ = new RotuloElidido;
        barraSql->addWidget(botaoExecutarSql_);
        barraSql->addWidget(rodapeSql_, 1);

        modeloSql_ = new ModeloPaginaTabela(this);
        gradeSql_ = new QTableView;
        gradeSql_->setObjectName(QStringLiteral("gradeSql"));
        gradeSql_->setAccessibleName(QStringLiteral("Resultado SQL"));
        gradeSql_->setModel(modeloSql_);
        configurarGradePadrao(gradeSql_);

        layout->addWidget(editorSql_);
        layout->addLayout(barraSql);
        layout->addWidget(gradeSql_, 1);

        auto* atalhoRet = new QShortcut(QKeySequence(QStringLiteral("Ctrl+Return")), editorSql_,
                                        nullptr, nullptr, Qt::WidgetShortcut);
        connect(atalhoRet, &QShortcut::activated, this, &JanelaPrincipal::executarConsultaSql);
        auto* atalhoEnt = new QShortcut(QKeySequence(QStringLiteral("Ctrl+Enter")), editorSql_,
                                        nullptr, nullptr, Qt::WidgetShortcut);
        connect(atalhoEnt, &QShortcut::activated, this, &JanelaPrincipal::executarConsultaSql);
        return aba;
    }

    void JanelaPrincipal::aoEsquemaCarregado(const QString& tabela,
                                             const QList<ColunaEsquema>& colunas) {
        const bool temPk = std::any_of(colunas.cbegin(), colunas.cend(),
                                       [](const ColunaEsquema& c) { return c.chavePrimaria > 0; });
        PaginaDados pag;
        pag.tabela = tabela;
        pag.colunas = {QStringLiteral("Coluna"), QStringLiteral("Tipo"),
                       QStringLiteral("Aceita nulo")};
        pag.ehNumerica = {false, false, false};
        if (temPk) {
            pag.colunas.append(QStringLiteral("Chave primária"));
            pag.ehNumerica.append(true);
        }
        for (const ColunaEsquema& c : colunas) {
            QVariantList linha{c.nome, c.tipo,
                               c.naoNulo ? QStringLiteral("Não") : QStringLiteral("Sim")};
            if (temPk) {
                linha.append(c.chavePrimaria > 0 ? QVariant(c.chavePrimaria) : QVariant());
            }
            pag.linhas.append(std::move(linha));
        }
        pag.totalFiltrado = pag.linhas.size();
        modeloSchema_->definirPagina(std::move(pag));
        tema::ajustarColunasPorTexto(gradeSchema_, 0, tema::paddingCelulaSchemaX);
    }

    void JanelaPrincipal::aoErroEsquema(const QString& /*tabela*/, const QString& mensagem) {
        modeloSchema_->limpar();
        mensagemStatus_->setText(QStringLiteral("Erro ao carregar a tabela: %1").arg(mensagem));
    }

    void JanelaPrincipal::executarConsultaSql() {
        const QString sql = editorSql_->toPlainText().trimmed();
        if (caminhoAtual_.isEmpty() || sql.isEmpty()) {
            return;
        }
        sqlEmExecucao_ = sql;
        rodapeSql_->setText(QStringLiteral("Executando SQL"));
        controlador_.executarSql(sql, limiteLinhasSql);
    }

    void JanelaPrincipal::aoSqlExecutado(const PaginaDados& pagina, qint64 duracaoMs) {
        ultimaSqlExecutada_ = sqlEmExecucao_;
        atualizarAcoesExportacao();
        const qint64 n = pagina.linhas.size();
        const bool trunc = pagina.truncado;
        modeloSql_->definirPagina(pagina);
        tema::ajustarColunasPorTexto(gradeSql_);
        const QString linhas = trunc ? QStringLiteral("%1+ linhas").arg(formatarNumeroMilhar(n))
                                     : pluralizar(n, QStringLiteral("linha"), QStringLiteral("linhas"));
        const QString resumo = QStringLiteral("%1, %2").arg(
            linhas, pluralizar(pagina.colunas.size(), QStringLiteral("coluna"), QStringLiteral("colunas")));
        rodapeSql_->setText(resumo);
        painelLog_->registrar(QStringLiteral("INFO"), QStringLiteral("SQL: %1 em %2 ms").arg(resumo, formatarNumeroMilhar(duracaoMs)));
    }

    void JanelaPrincipal::aoErroSql(const QString& mensagem) {
        ultimaSqlExecutada_.clear();
        atualizarAcoesExportacao();
        modeloSql_->limpar();
        const QString texto = QStringLiteral("Erro na consulta SQL: %1").arg(mensagem);
        rodapeSql_->setText(texto);
        mensagemStatus_->setText(texto);
        painelLog_->registrar(QStringLiteral("ERRO"), texto);
    }

    void JanelaPrincipal::atualizarAcoesSql() {
        const bool podeSql =
            !caminhoAtual_.isEmpty() && editorSql_ && !editorSql_->toPlainText().trimmed().isEmpty();
        if (botaoExecutarSql_) {
            botaoExecutarSql_->setEnabled(podeSql);
        }
        if (acaoExecutarSql_) {
            acaoExecutarSql_->setEnabled(podeSql);
        }
    }

} // namespace mdb2sql
