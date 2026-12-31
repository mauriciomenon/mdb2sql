// Save and export of the main window: the dialogs, the questions and what the status bar says.
#include "ui/JanelaPrincipal.h"

#include "dominio/Formatacao.h"
#include "infra/Exportador.h"
#include "ui/Caixas.h"
#include "ui/PainelLog.h"
#include "ui/PainelPesquisaAvancada.h"

#include <QAction>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QToolButton>

#include <algorithm>
#include <utility>

namespace mdb2sql {

    namespace {

        constexpr auto kFiltrosTabela = "CSV (*.csv);;Excel (*.xlsx);;DuckDB (*.duckdb);;"
                                        "SQLite (*.sqlite *.db);;Todos os arquivos (*)";

        QString normalizarDestinoPorFiltro(QString destino, const QString& filtro,
                                           const QString& extPadrao = {}) {
            if (destino.isEmpty()) {
                return destino;
            }
            QString extAlvo;
            if (filtro.startsWith(QLatin1StringView("Excel"), Qt::CaseInsensitive)) {
                extAlvo = QStringLiteral("xlsx");
            } else if (filtro.startsWith(QLatin1StringView("DuckDB"), Qt::CaseInsensitive)) {
                extAlvo = QStringLiteral("duckdb");
            } else if (filtro.startsWith(QLatin1StringView("SQLite"), Qt::CaseInsensitive)) {
                extAlvo = QStringLiteral("sqlite");
            } else if (filtro.startsWith(QLatin1StringView("CSV"), Qt::CaseInsensitive)) {
                extAlvo = QStringLiteral("csv");
            }
            if (extAlvo.isEmpty()) {
                if (!extPadrao.isEmpty() && QFileInfo(destino).suffix().isEmpty()) {
                    return destino + QLatin1Char('.') + extPadrao;
                }
                return destino;
            }
            const QString extAtual = QFileInfo(destino).suffix().toLower();
            const bool ehSqliteValido =
                (extAlvo == QLatin1StringView("sqlite") &&
                 (extAtual == QLatin1StringView("sqlite") || extAtual == QLatin1StringView("db")));
            const bool ehDuckValido =
                (extAlvo == QLatin1StringView("duckdb") &&
                 (extAtual == QLatin1StringView("duckdb") || extAtual == QLatin1StringView("ddb")));
            if (extAtual == extAlvo || ehSqliteValido || ehDuckValido) {
                return destino;
            }
            if (extAtual.isEmpty()) {
                return destino + QLatin1Char('.') + extAlvo;
            }
            static const QStringList kSufixosExport = {
                QStringLiteral("csv"),    QStringLiteral("xlsx"),   QStringLiteral("duckdb"),
                QStringLiteral("ddb"),    QStringLiteral("sqlite"), QStringLiteral("db"),
            };
            if (kSufixosExport.contains(extAtual)) {
                destino.chop(extAtual.size());
                return destino + extAlvo;
            }
            return destino + QLatin1Char('.') + extAlvo;
        }

        QString confirmarDestinoNormalizado(QWidget* pai, const QString& escolhido,
                                            const QString& filtro,
                                            const QString& extPadrao = {}) {
            if (escolhido.isEmpty()) {
                return {};
            }
            const QString final = normalizarDestinoPorFiltro(escolhido, filtro, extPadrao);
            if (!mesmoCaminho(escolhido, final) && QFileInfo::exists(final)) {
                const QString texto = QStringLiteral("O arquivo %1 já existe. Deseja substituí-lo?")
                                          .arg(QFileInfo(final).fileName());
                if (perguntar(pai, {.titulo = QStringLiteral("Substituir arquivo"),
                                    .texto = texto,
                                    .botoes = {QStringLiteral("Sim"), QStringLiteral("Não")},
                                    .padrao = 1,
                                    .escape = 1}) != 0) {
                    return {};
                }
            }
            return final;
        }

        QString rotuloFormatoDestino(const QString& destino) {
            const QFileInfo info(destino);
            if (info.isDir()) {
                return QStringLiteral("Pasta CSV");
            }
            const QString ext = info.suffix().toLower();
            if (ext == QLatin1StringView("xlsx")) {
                return QStringLiteral("XLSX");
            }
            if (ext == QLatin1StringView("duckdb") || ext == QLatin1StringView("ddb")) {
                return QStringLiteral("DuckDB");
            }
            if (ext == QLatin1StringView("sqlite") || ext == QLatin1StringView("sqlite3") ||
                ext == QLatin1StringView("db") || ext == QLatin1StringView("s3db")) {
                return QStringLiteral("SQLite");
            }
            return QStringLiteral("CSV");
        }

        // The count of all columns, then the first ones, each with its value and what would be written.
        QString textoInteirosLargos(const QList<InteiroLargo>& largos) {
            constexpr qsizetype kColunasMostradas = 5;
            qint64 quantos = 0;
            QStringList linhas;
            for (const InteiroLargo& largo : largos) {
                quantos += largo.quantos;
                if (linhas.size() < kColunasMostradas) {
                    // No-break spaces: a value and its limit stay on one line.
                    linhas.append(QStringLiteral("%1.%2\n%3\u00A0\u2192\u00A0%4")
                                      .arg(largo.tabela, largo.coluna, largo.valor)
                                      .arg(limiteInt64(largo.valor)));
                }
            }
            if (const qsizetype resto = largos.size() - kColunasMostradas; resto > 0) {
                linhas.append(resto == 1 ? QStringLiteral("e mais 1 coluna")
                                         : QStringLiteral("e mais %1 colunas").arg(resto));
            }
            const QString frase =
                quantos == 1 ? QStringLiteral("O SQLite aceita inteiros de até 64 bits. 1 valor não cabe:")
                             : QStringLiteral("O SQLite aceita inteiros de até 64 bits. %1 valores não cabem:")
                                   .arg(formatarNumeroMilhar(quantos));
            return frase + QStringLiteral("\n\n") + linhas.join(QLatin1Char('\n'));
        }

    } // namespace

    QString JanelaPrincipal::pedirDestino(const QString& titulo, const QString& nomeSugerido,
                                          const QString& filtros, const QString& extPadrao) {
        // The save dialog starts in the folder of the open file, as in the other stacks.
        const QString sugestao = QFileInfo(caminhoAtual_).absoluteDir().filePath(nomeSugerido);
        QString filtroEscolhido;
        const QString escolhido =
            QFileDialog::getSaveFileName(this, titulo, sugestao, filtros, &filtroEscolhido);
        return confirmarDestinoNormalizado(this, escolhido, filtroEscolhido, extPadrao);
    }

    void JanelaPrincipal::iniciarExportacao(const QString& destino, const QString& acao) {
        exportacaoEmAndamento_ = true;
        exportacaoCancelada_ = false;
        destinoEmAndamento_ = QFileInfo(destino).fileName();
        acaoEmAndamento_ = acao;
        atualizarAcoesExportacao();
        mensagemStatus_->setText(QStringLiteral("%1 %2").arg(acao, destinoEmAndamento_));
    }

    bool JanelaPrincipal::salvarBanco() {
        if (caminhoAtual_.isEmpty() || trabalhando()) {
            return false;
        }
        const QString destino =
            pedirDestino(QStringLiteral("Salvar como SQLite, DuckDB ou Excel (arquivos .mdb e .accdb não podem ser gravados)"),
                         QFileInfo(caminhoAtual_).completeBaseName() + QStringLiteral(".sqlite"),
                         QStringLiteral("SQLite (*.sqlite *.db);;"
                                        "DuckDB (*.duckdb);;"
                                        "Excel (*.xlsx);;"
                                        "Todos os arquivos (*)"));
        if (destino.isEmpty()) {
            return false;
        }
        iniciarExportacao(destino, QStringLiteral("Salvando em"));
        controlador_.salvarCopiaSqlite(destino);
        return true;
    }

    void JanelaPrincipal::exportarTabelaAtualCsv() {
        if (tabelaAtual_.isEmpty() || trabalhando()) {
            return;
        }
        ConsultaPagina consulta = montarConsultaAtual();
        if (!consulta.busca.trimmed().isEmpty() || !consulta.filtros.isEmpty()) {
            const QString n = formatarNumeroMilhar(totalFiltradoAtual_);
            const bool uma = totalFiltradoAtual_ == 1;
            const QString texto = uma ? QStringLiteral("Exportar a tabela inteira ou só a %1 linha encontrada?")
                                      : QStringLiteral("Exportar a tabela inteira ou só as %1 linhas encontradas?");
            const QString achadas = uma ? QStringLiteral("Só a %1 linha encontrada")
                                        : QStringLiteral("Só as %1 linhas encontradas");
            const int resposta = perguntar(
                this, {.titulo = QStringLiteral("Exportar"),
                       .texto = texto.arg(n),
                       .botoes = {QStringLiteral("Tabela inteira"), achadas.arg(n), QStringLiteral("Cancelar")},
                       .escape = 2});
            if (resposta == 2) {
                return;
            }
            if (resposta == 0) {
                consulta.busca.clear();
                consulta.filtros.clear();
            }
        }
        const QString destino = pedirDestino(QStringLiteral("Exportar tabela atual"),
                                             nomesArquivosCsv({tabelaAtual_}).constFirst(),
                                             QString::fromUtf8(kFiltrosTabela));
        if (destino.isEmpty()) {
            return;
        }
        iniciarExportacao(destino);
        controlador_.exportarTabelaCsv(consulta, destino);
    }

    void JanelaPrincipal::exportarSqlAtualCsv() {
        const QString sql = ultimaSqlExecutada_.trimmed();
        if (caminhoAtual_.isEmpty() || sql.isEmpty() || trabalhando()) {
            return;
        }
        const QString destino =
            pedirDestino(QStringLiteral("Exportar resultado SQL"), QStringLiteral("consulta.csv"),
                         QString::fromUtf8(kFiltrosTabela));
        if (destino.isEmpty()) {
            return;
        }
        iniciarExportacao(destino);
        controlador_.exportarSqlCsv(sql, destino);
    }

    void JanelaPrincipal::exportarBanco(const QString& formato, const QString& extensao) {
        if (caminhoAtual_.isEmpty() || trabalhando()) {
            return;
        }
        const QString destino = pedirDestino(
            QStringLiteral("Exportar banco inteiro para %1").arg(formato),
            QFileInfo(caminhoAtual_).completeBaseName() + QLatin1Char('.') + extensao,
            QStringLiteral("%1 (*.%2);;Todos os arquivos (*)").arg(formato, extensao), extensao);
        if (destino.isEmpty()) {
            return;
        }
        iniciarExportacao(destino);
        controlador_.exportarBancoArquivo(destino);
    }

    void JanelaPrincipal::exportarBancoPastaCsvMenu() {
        if (caminhoAtual_.isEmpty() || trabalhando()) {
            return;
        }
        const QString pasta = QFileDialog::getExistingDirectory(
            this, QStringLiteral("Escolher pasta para os arquivos CSV"),
            QFileInfo(caminhoAtual_).absolutePath());
        if (pasta.isEmpty()) {
            return;
        }
        QStringList tabelas;
        for (const EntradaCatalogo& entrada : modeloTabelas_->entradas()) {
            tabelas.append(entrada.nome);
        }
        const QStringList arquivos = nomesArquivosCsv(tabelas);
        const auto existentes =
            std::count_if(arquivos.cbegin(), arquivos.cend(), [&pasta](const QString& nome) {
                return QFileInfo::exists(QDir(pasta).filePath(nome));
            });
        if (existentes > 0 &&
            perguntar(this, {.titulo = QStringLiteral("Exportar"),
                             .texto = existentes == 1
                                          ? QStringLiteral("1 arquivo já existe nesta pasta. Substituir?")
                                          : QStringLiteral("%1 arquivos já existem nesta pasta. Substituir?")
                                                .arg(existentes),
                             .botoes = {QStringLiteral("Sim"), QStringLiteral("Não")},
                             .padrao = 1,
                             .escape = 1}) != 0) {
            return;
        }
        iniciarExportacao(pasta);
        controlador_.exportarBancoPastaCsv(pasta);
    }

    void JanelaPrincipal::exportarTermosTabela(const QString& tabela) {
        const QString destino = pedirDestinoTermos(tabela);
        if (destino.isEmpty()) {
            return;
        }
        iniciarExportacao(destino);
        controlador_.exportarTermosTabela(painelTermos_->etapasAtivas(), tabela, destino);
    }

    void JanelaPrincipal::exportarTermosCsv(const PaginaDados& pagina) {
        const QString destino =
            pagina.colunas.isEmpty() ? QString() : pedirDestinoTermos(pagina.tabela);
        if (destino.isEmpty()) {
            return;
        }
        iniciarExportacao(destino);
        controlador_.exportarPaginaCsv(pagina, destino);
    }

    QString JanelaPrincipal::pedirDestinoTermos(const QString& tabela) {
        if (trabalhando()) {
            return {};
        }
        const QString base = tabela.isEmpty() ? QStringLiteral("pesquisa") : tabela;
        return pedirDestino(QStringLiteral("Exportar Pesquisa Avançada"),
                            nomesArquivosCsv({base + QStringLiteral("_termos")}).constFirst(),
                            QString::fromUtf8(kFiltrosTabela));
    }

    void JanelaPrincipal::exportarTermosMultiplasPaginas(
        const QList<QPair<QString, PaginaDados>>& abas) {
        if (abas.isEmpty() || trabalhando()) {
            return;
        }
        const QString destino =
            pedirDestino(QStringLiteral("Exportar marcadas (%1 tabelas)").arg(abas.size()),
                         QFileInfo(caminhoAtual_).completeBaseName() +
                             QStringLiteral("_marcadas.xlsx"),
                         QStringLiteral("Excel (*.xlsx);;"
                                        "DuckDB (*.duckdb);;"
                                        "SQLite (*.sqlite *.db);;"
                                        "Todos os arquivos (*)"));
        if (destino.isEmpty()) {
            return;
        }
        iniciarExportacao(destino);
        controlador_.exportarPaginasXlsx(abas, destino);
    }

    void JanelaPrincipal::aoProgressoExportacao(int /*atual*/, int /*total*/, const QString& item) {
        mensagemStatus_->setText(QStringLiteral("%1 %2: %3").arg(acaoEmAndamento_, destinoEmAndamento_, item));
    }

    bool JanelaPrincipal::regravarComEscolha(const QString& destino) {
        const QList<InteiroLargo> largos = controlador_.inteirosSemEscolha();
        if (largos.isEmpty() || exportacaoCancelada_) {
            return false;
        }
        const int resposta = perguntar(
            this, {.titulo = QStringLiteral("Inteiro fora do limite do SQLite"),
                   .texto = textoInteirosLargos(largos),
                   .botoes = {QStringLiteral("Gravar o maior valor"), QStringLiteral("Gravar como texto"),
                              QStringLiteral("Cancelar")},
                   .escape = 2});
        if (resposta == 2) {
            exportacaoCancelada_ = true;
            return false;
        }
        iniciarExportacao(destino, acaoEmAndamento_);
        controlador_.repetirExportacao(resposta == 0 ? EscolhaInteiro::MaiorValor
                                                     : EscolhaInteiro::Texto);
        return true;
    }

    void JanelaPrincipal::aoExportacaoConcluida(const QString& destino, bool ok,
                                                const QString& erro) {
        if (!ok && regravarComEscolha(destino)) {
            return;
        }
        concluirExportacao(QStringLiteral("exportado para"), destino, ok, erro);
    }

    void JanelaPrincipal::aoCopiaSqliteSalva(const QString& destino, bool ok,
                                             const QString& erro) {
        if (!ok && regravarComEscolha(destino)) {
            return;
        }
        conversaoNaoSalva_ = conversaoNaoSalva_ && !ok; // saved in any of the formats
        concluirExportacao(QStringLiteral("salvo em"), destino, ok, erro);
        if (std::exchange(fecharAposSalvar_, false) && ok) {
            close();
        }
    }

    void JanelaPrincipal::concluirExportacao(const QString& verbo, const QString& destino, bool ok,
                                             const QString& erro) {
        exportacaoEmAndamento_ = false;
        atualizarAcoesExportacao();
        QString texto = QStringLiteral("%1 %2 %3").arg(rotuloFormatoDestino(destino), verbo, destino);
        QString nivel = QStringLiteral("INFO");
        if (!ok && std::exchange(exportacaoCancelada_, false)) {
            texto = QStringLiteral("Exportação cancelada: %1 não foi gravado").arg(destinoEmAndamento_);
            // Canceled in the question about the integers: an error, not the wish of the user (owner, 28/12).
            nivel = controlador_.inteirosSemEscolha().isEmpty() ? QStringLiteral("AVISO")
                                                                : QStringLiteral("ERRO");
        } else if (!ok) {
            texto = QStringLiteral("Falha na exportação: %1").arg(erro);
            nivel = QStringLiteral("ERRO");
        } else if (!erro.isEmpty()) {
            texto += QStringLiteral(" (%1)").arg(erro); // a notice, such as cells cut at Excel's limit
            nivel = QStringLiteral("AVISO");
        }
        mensagemStatus_->setText(texto);
        painelLog_->registrar(nivel, texto);
        if (std::exchange(fecharAposCancelar_, false)) {
            close();
        }
    }

    void JanelaPrincipal::atualizarAcoesExportacao() {
        const bool aberto = !caminhoAtual_.isEmpty();
        const bool livre = !trabalhando();
        const bool pode = aberto && livre;
        acaoAbrir_->setEnabled(livre);
        botaoAbrir_->setEnabled(livre);
        caminho_->setEnabled(livre);
        botaoCancelar_->setVisible(!livre);
        acaoReabrir_->setEnabled(pode);
        acaoFechar_->setEnabled(pode);
        botaoExportar_->setEnabled(pode);
        acaoSalvarSqlite_->setEnabled(pode);
        acaoExportarTabelaCsv_->setEnabled(pode && !tabelaAtual_.isEmpty());
        acaoExportarSqlCsv_->setEnabled(pode && !ultimaSqlExecutada_.isEmpty());
        acaoExportarBancoXlsx_->setEnabled(pode);
        acaoExportarBancoDuckDb_->setEnabled(pode);
        acaoExportarPastaCsv_->setEnabled(pode);
    }

} // namespace mdb2sql
