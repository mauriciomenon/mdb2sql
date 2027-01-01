// The Schema and SQL tabs of the main window.
#include "dominio/Idioma.h"
#include "ui/JanelaPrincipal.h"

#include "dominio/Formatacao.h"
#include "dominio/ModelosSql.h"
#include "ui/Colunas.h"
#include "ui/Grades.h"
#include "ui/PainelLog.h"
#include "ui/RotuloElidido.h"
#include "ui/Tema.h"
#include "ui/Textos.h"

#include <QAction>
#include <QHBoxLayout>
#include <QKeySequence>
#include <QLabel>
#include <QMenu>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QShortcut>
#include <QTableView>
#include <QTextCursor>
#include <QVBoxLayout>

#include <algorithm>
#include <utility>

namespace mdb2sql {

    QWidget* JanelaPrincipal::criarAbaSchema() {
        auto* aba = new QWidget;
        auto* layout = new QVBoxLayout(aba);
        layout->setContentsMargins(0, tema::espacoGrupo, 0, 0);
        layout->setSpacing(tema::espacoGrupo);

        modeloSchema_ = new ModeloPaginaTabela(this);
        gradeSchema_ = new QTableView;
        gradeSchema_->setObjectName(QStringLiteral("gradeSchema"));
        comNome(gradeSchema_, "a11y.schema");
        gradeSchema_->setModel(modeloSchema_);
        configurarGradePadrao(gradeSchema_);
        gradeSchema_->setStyleSheet(QStringLiteral("QTableView::item { padding: 0 %1px; }"
                                                   "QHeaderView::section:horizontal { padding: 3px 11px; }")
                                        .arg(tema::paddingCelulaSchemaX));
        colunasSchema_ = new ColunasDaGrade(gradeSchema_, [this] { return tabelaAtual_; }, tema::paddingCelulaSchemaX);
        connect(colunasSchema_, &ColunasDaGrade::mudou, this, &JanelaPrincipal::contarOcultas);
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
        comNome(editorSql_, "sql.editor");
        editorSql_->setPlaceholderText(QStringLiteral("SELECT * FROM ..."));
        comDica(editorSql_, "sql.editor_tip");
        editorSql_->setFixedHeight(tema::alturaEditorSql);
        editorSql_->document()->setDocumentMargin(0);

        auto* barraSql = new QHBoxLayout;
        barraSql->setSpacing(tema::espacoGrupo);
        botaoExecutarSql_ = comDica(comTexto(new QPushButton, "button.run"), "tip.run_sql");
        botaoExecutarSql_->setObjectName(QStringLiteral("botaoExecutarSql"));
        botaoExecutarSql_->setFixedHeight(tema::alturaControle);
        botaoExecutarSql_->setMinimumWidth(tema::larguraBotaoComum());
        botaoExecutarSql_->setEnabled(false);
        rodapeSql_ = new RotuloElidido;
        botaoModelos_ = comTexto(new QPushButton, "button.templates");
        botaoModelos_->setObjectName(QStringLiteral("botaoModelos"));
        botaoModelos_->setFixedHeight(tema::alturaControle);
        botaoModelos_->setMinimumWidth(tema::larguraBotaoComum());
        botaoModelos_->setMenu(new QMenu(botaoModelos_));
        connect(botaoModelos_->menu(), &QMenu::aboutToShow, this, &JanelaPrincipal::preencherModelosSql);
        barraSql->addWidget(botaoModelos_);
        barraSql->addWidget(botaoExecutarSql_);
        barraSql->addWidget(rodapeSql_, 1);

        modeloSql_ = new ModeloPaginaTabela(this);
        gradeSql_ = new QTableView;
        gradeSql_->setObjectName(QStringLiteral("gradeSql"));
        comNome(gradeSql_, "a11y.sql_result");
        gradeSql_->setModel(modeloSql_);
        configurarGradePadrao(gradeSql_);
        colunasSql_ = new ColunasDaGrade(gradeSql_, [] { return t("a11y.sql_result"); }, tema::paddingCelulaGradeX);
        connect(colunasSql_, &ColunasDaGrade::mudou, this, &JanelaPrincipal::contarOcultas);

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

    void JanelaPrincipal::aoEsquemaCarregado(const QString& /*tabela*/,
                                             const QList<ColunaEsquema>& colunas) {
        esquemaAtual_ = colunas;
        mostrarEsquema();
        atualizarAcoesExportacao();
    }

    void JanelaPrincipal::mostrarEsquema() {
        if (esquemaAtual_.isEmpty()) {
            modeloSchema_->limpar();
            return;
        }
        const bool temPk = std::any_of(esquemaAtual_.cbegin(), esquemaAtual_.cend(),
                                       [](const ColunaEsquema& c) { return c.chavePrimaria > 0; });
        PaginaDados pag;
        pag.tabela = tabelaAtual_;
        pag.colunas = {t("schema.column"), t("schema.type"),
                       t("schema.nullable")};
        pag.ehNumerica = {false, false, false};
        if (temPk) {
            pag.colunas.append(t("schema.key"));
            pag.ehNumerica.append(true);
        }
        for (const ColunaEsquema& c : esquemaAtual_) {
            QVariantList linha{c.nome, c.tipo,
                               c.naoNulo ? t("schema.no") : t("schema.yes")};
            if (temPk) {
                linha.append(c.chavePrimaria > 0 ? QVariant(c.chavePrimaria) : QVariant());
            }
            pag.linhas.append(std::move(linha));
        }
        pag.totalFiltrado = pag.linhas.size();
        colunasSchema_->trocarLinhas(std::exchange(tabelaNoSchema_, tabelaAtual_) == tabelaAtual_,
                                     [this, &pag] { modeloSchema_->definirPagina(std::move(pag)); });
    }

    void JanelaPrincipal::aoErroEsquema(const QString& /*tabela*/, const QString& mensagem) {
        esquemaAtual_.clear();
        mostrarEsquema();
        atualizarAcoesExportacao();
        avisar(t("status.table_error").arg(mensagem), NivelLog::Erro);
    }

    namespace {

        DialetoSql dialetoDe(const QString& motor, bool convertido) {
            return motor == u"DuckDB" && !convertido ? DialetoSql::DuckDb : DialetoSql::Sqlite;
        }

    } // namespace

    // With the table on the screen and its first column, made each time the menu opens.
    void JanelaPrincipal::preencherModelosSql() {
        const bool daTabela = !esquemaAtual_.isEmpty() && tabelaNoSchema_ == tabelaAtual_; // not the one of the table before
        const QString coluna = daTabela ? esquemaAtual_.constFirst().nome : QString();
        QMenu* menu = botaoModelos_->menu();
        menu->clear();
        for (const ModeloSql& modelo : modelosSql(tabelaAtual_, coluna, dialetoDe(motorAtual_, motorConverteu_))) {
            menu->addAction(t(modelo.rotulo), this, [this, sql = modelo.sql] { inserirSql(sql); });
        }
    }

    // An empty box gets the query; one with text gets it at the end, in a new paragraph. Nothing is erased (Ctrl+Z undoes)
    // and nothing runs.
    void JanelaPrincipal::inserirSql(const QString& sql) {
        QTextCursor cursor(editorSql_->document());
        const QString texto = editorSql_->toPlainText();
        QString mantido = texto;
        while (!mantido.isEmpty() && mantido.back().isSpace()) {
            mantido.chop(1);
        }
        if (mantido.isEmpty()) {
            cursor.select(QTextCursor::Document);
            cursor.insertText(sql);
        } else {
            cursor.movePosition(QTextCursor::End);
            cursor.movePosition(QTextCursor::Left, QTextCursor::KeepAnchor, static_cast<int>(texto.size() - mantido.size()));
            // After a "--" the ";" goes to the next line: on the same one it would be part of the comment.
            const bool comentario = mantido.section(QLatin1Char('\n'), -1).contains(QStringLiteral("--"));
            const QString fim = comentario                                ? QStringLiteral("\n;")
                                : mantido.endsWith(QLatin1Char(';')) ? QString()
                                                                          : QStringLiteral(";");
            cursor.insertText(fim + QStringLiteral("\n\n") + sql);
        }
        editorSql_->setTextCursor(cursor);
        editorSql_->setFocus();
    }

    // Of several queries, the result of the last one. All of them only read, so the ones before it are checked, not run.
    void JanelaPrincipal::executarConsultaSql() {
        const QString sql = editorSql_->toPlainText().trimmed();
        if (caminhoAtual_.isEmpty() || aberturaEmAndamento_ || sql.isEmpty()) { // it would run on the file that is opening
            return;
        }
        const DialetoSql dialeto = dialetoDe(motorAtual_, motorConverteu_);
        const QStringList instrucoes = separarInstrucoes(sql, dialeto);
        for (qsizetype i = 0; i + 1 < instrucoes.size(); ++i) {
            QString motivo;
            if (!ehConsultaSomenteLeitura(instrucoes.at(i), &motivo, dialeto)) {
                controlador_.cancelarSql(); // the answer of the one before would come over this error
                aoErroSql(motivo);
                return;
            }
        }
        sqlRodando_ = true;
        sqlEmExecucao_ = instrucoes.isEmpty() ? sql : instrucoes.constLast();
        rodapeSql_->setText(t("status.sql_running"));
        controlador_.executarSql(sqlEmExecucao_, linhasPorPagina(gradeSql_)); // Rows is also for the result, as in the other versions
    }

    void JanelaPrincipal::aoSqlExecutado(const PaginaDados& pagina, qint64 duracaoMs) {
        sqlRodando_ = false;
        ultimaSqlExecutada_ = sqlEmExecucao_;
        atualizarAcoesExportacao();
        const qint64 n = pagina.linhas.size();
        const bool trunc = pagina.truncado;
        colunasSql_->trocarLinhas(false, [this, &pagina] { modeloSql_->definirPagina(pagina); });
        const QString linhas = trunc ? t("sql.rows_more").arg(formatarNumeroMilhar(n)) : tq("sql.rows", n);
        const QString resumo = QStringLiteral("%1, %2").arg(linhas, tq("sql.columns", pagina.colunas.size()));
        rodapeSql_->setText(resumo);
        if (!erroSql_.isEmpty()) { // this one worked: the error is gone
            painelLog_->esquecer(NivelLog::Erro, erroSql_);
            erroSql_.clear();
        }
        if (mensagemStatus_->property("alerta").toString() == u"erro") { // also one already seen in the Log; an unread one comes back
            mostrarArquivoAberto();
        }
        registrar(t("log.sql_done").arg(resumo, formatarNumeroMilhar(duracaoMs)), NivelLog::Info);
    }

    void JanelaPrincipal::aoErroSql(const QString& mensagem) {
        sqlRodando_ = false;
        ultimaSqlExecutada_.clear();
        atualizarAcoesExportacao();
        modeloSql_->limpar();
        const QString texto = t("status.sql_error").arg(mensagem);
        rodapeSql_->setText(texto);
        erroSql_ = texto;
        avisar(texto, NivelLog::Erro);
    }

    void JanelaPrincipal::atualizarAcoesSql() {
        const bool podeSql = !caminhoAtual_.isEmpty() && !aberturaEmAndamento_ && editorSql_ &&
                             !editorSql_->toPlainText().trimmed().isEmpty();
        if (botaoExecutarSql_) {
            botaoExecutarSql_->setEnabled(podeSql);
        }
        if (acaoExecutarSql_) {
            acaoExecutarSql_->setEnabled(podeSql);
        }
    }

} // namespace mdb2sql
