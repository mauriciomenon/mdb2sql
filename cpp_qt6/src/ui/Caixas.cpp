#include "ui/Caixas.h"

#include "dominio/Idioma.h"
#include "infra/CatalogoSqlite.h"
#include "infra/DuckDbApi.h"
#include "ui/CaixaBase.h"
#include "ui/DicaTermos.h"
#include "ui/Tema.h"

#include <QApplication>
#include <QCoreApplication>
#include <QDialog>
#include <QDir>
#include <QFile>
#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QIcon>
#include <QLabel>
#include <QPushButton>
#include <QRegularExpression>
#include <QVBoxLayout>

#include <algorithm>

namespace mdb2sql {

    namespace {

        // First line of the VERSION.txt packed with the tools: "mdbtools 1.0.1 ...". Empty without it.
        QString versaoMdbtools() {
            QFile arquivo(QDir(QCoreApplication::applicationDirPath()).filePath(QStringLiteral("mdbtools/VERSION.txt")));
            if (!arquivo.open(QIODevice::ReadOnly)) {
                return {};
            }
            static const QRegularExpression re(QStringLiteral(R"(mdbtools\s+([\w.]+))"));
            return re.match(QString::fromUtf8(arquivo.readAll())).captured(1);
        }

        QStringList linhasDoSobre() {
            QStringList ferramentas = {QStringLiteral("SQLite %1").arg(versaoSqlite())};
            if (const QString duckdb = DuckDbApi::instancia().versao(); !duckdb.isEmpty()) {
                ferramentas.append(QStringLiteral("DuckDB %1").arg(duckdb.startsWith(QLatin1Char('v')) ? duckdb.mid(1) : duckdb));
            }
            if (const QString mdbtools = versaoMdbtools(); !mdbtools.isEmpty()) {
                ferramentas.append(QStringLiteral("mdbtools %1").arg(mdbtools));
            }
            return {
                QStringLiteral("MDB2SQL (C++) - " MDB2SQL_MOMENTO),
                t("about.version").arg(QCoreApplication::applicationVersion(), QStringLiteral(MDB2SQL_COMMIT)),
                QStringLiteral("C++20, Qt %1").arg(QString::fromLatin1(qVersion())),
                t("about.tools").arg(ferramentas.join(QStringLiteral(", "))),
                t("about.odbc"),
                t("about.author").arg(QStringLiteral("Mauricio Menon")),
                t("about.license").arg(QStringLiteral("GPLv2")),
            };
        }

    } // namespace

    int perguntar(QWidget* pai, const Pergunta& pergunta) {
        QDialog caixa(pai);
        caixa.setObjectName(QStringLiteral("caixaPergunta"));
        caixa.setWindowTitle(pergunta.titulo);
        QVBoxLayout* raiz = criarRaiz(&caixa, tema::espacoTextoBotoes);

        auto* texto = new QLabel(pergunta.texto);
        texto->setObjectName(QStringLiteral("textoPergunta"));
        texto->setTextFormat(Qt::PlainText);
        texto->setTextInteractionFlags(Qt::TextSelectableByMouse);
        texto->setWordWrap(true);
        int largura = 0;
        for (const QString& linha : pergunta.texto.split(QLatin1Char('\n'))) {
            largura = std::max(largura, texto->fontMetrics().horizontalAdvance(linha) + 1);
        }
        texto->setFixedWidth(pergunta.larguraDeSaida ? tema::larguraTextoCaixa
                                                     : std::min(largura, tema::larguraTextoCaixa));
        raiz->addWidget(texto, 0, Qt::AlignLeft);

        int resposta = pergunta.escape;
        auto* linha = new QHBoxLayout;
        linha->setSpacing(tema::espacoGrupo);
        QList<QPushButton*> botoes;
        for (int i = 0; i < pergunta.botoes.size(); ++i) {
            if (i == pergunta.botoesAEsquerda) {
                linha->addStretch(1);
            }
            auto* botao = new QPushButton(pergunta.botoes.at(i));
            QObject::connect(botao, &QPushButton::clicked, &caixa, [&caixa, &resposta, i] {
                resposta = i;
                caixa.accept();
            });
            linha->addWidget(botao);
            botoes.append(botao);
        }
        igualarBotoes(botoes);
        raiz->addLayout(linha);
        botoes.at(pergunta.padrao)->setDefault(true);
        botoes.at(pergunta.padrao)->setFocus();
        if (pergunta.larguraDeSaida) {
            caixa.setFixedWidth(tema::larguraCaixaSaida);
        }
        raiz->setSizeConstraint(pergunta.larguraDeSaida ? QLayout::SetMinimumSize : QLayout::SetFixedSize);
        caixa.exec();
        return resposta;
    }

    void mostrarAjudaPesquisa(QWidget* pai) {
        QDialog caixa(pai);
        caixa.setObjectName(QStringLiteral("ajudaPesquisa"));
        caixa.setWindowTitle(t("terms.help_title"));
        QVBoxLayout* raiz = criarRaiz(&caixa, tema::espacoGrupo);
        raiz->setSizeConstraint(QLayout::SetFixedSize);
        // In a narrow window the box stays 16 px from its sides.
        const int largura = std::min(tema::larguraTextoAjuda,
                                     pai->window()->width() - 2 * (tema::margemLateral + tema::margemCaixa) - 2);
        const auto paragrafo = [raiz, largura](const QString& texto) {
            auto* rotulo = new QLabel(texto);
            rotulo->setWordWrap(true);
            rotulo->setFixedWidth(largura);
            rotulo->setTextInteractionFlags(Qt::TextSelectableByMouse);
            raiz->addWidget(rotulo);
        };
        paragrafo(t("terms.match_tip"));

        auto* tabela = new QFrame;
        tabela->setObjectName(QStringLiteral("tabelaAjuda"));
        auto* grade = new QGridLayout(tabela);
        grade->setContentsMargins(1, 1, 1, 1);
        grade->setSpacing(0);
        const auto linha = [grade](int numero, const QStringList& textos) {
            for (int c = 0; c < textos.size(); ++c) {
                auto* rotulo = new QLabel(textos.at(c));
                rotulo->setProperty("faixa", numero > 0 && numero % 2 == 0);
                rotulo->setTextInteractionFlags(Qt::TextSelectableByMouse);
                grade->addWidget(rotulo, numero, c);
            }
        };
        linha(0, {t("terms.help_mode"), t("terms.help_term"), t("terms.help_finds"),
                  t("terms.help_misses")});
        int numero = 0;
        for (const ExemploTermo& exemplo : kExemplosTermos) {
            linha(++numero, {exemplo.contem ? t("terms.contains") : t("terms.whole"), exemplo.termo.toString(),
                             exemplo.acha.toString(), exemplo.naoAcha.toString()});
        }
        raiz->addWidget(tabela, 0, Qt::AlignLeft);
        QStringList regras;
        for (const char* regra : {"terms.help_rule1", "terms.help_rule2", "terms.help_rule3", "terms.help_rule4"}) {
            regras.append(QStringLiteral("• ") + t(regra));
        }
        paragrafo(regras.join(QLatin1Char('\n')));
        raiz->addSpacing(tema::espacoGrupo);

        auto* fechar = new QPushButton(t("button.close"));
        QObject::connect(fechar, &QPushButton::clicked, &caixa, &QDialog::accept);
        igualarBotoes({fechar}, emTodasAsLinguas("button.close"));
        raiz->addWidget(fechar, 0, Qt::AlignRight);
        fechar->setDefault(true);
        fechar->setFocus();
        caixa.exec();
    }

    QDialog* criarSobre(QWidget* pai) {
        auto* caixa = new QDialog(pai);
        caixa->setObjectName(QStringLiteral("dialogoSobre"));
        caixa->setAttribute(Qt::WA_DeleteOnClose);
        caixa->setWindowTitle(t("about.title"));
        QVBoxLayout* raiz = criarRaiz(caixa, tema::margemCaixa);
        raiz->setSizeConstraint(QLayout::SetFixedSize);

        auto* topo = new QHBoxLayout;
        topo->setSpacing(tema::margemLateral);
        auto* icone = new QLabel;
        icone->setPixmap(QPixmap(QStringLiteral(":/recursos/mdb2sql.png"))
                             .scaled(tema::tamanhoIconeSobre, tema::tamanhoIconeSobre, Qt::KeepAspectRatio,
                                     Qt::SmoothTransformation));
        topo->addWidget(icone, 0, Qt::AlignTop);

        auto* linhas = new QVBoxLayout;
        linhas->setSpacing(tema::espacoLinhaSobre);
        for (const QString& linha : linhasDoSobre()) {
            auto* rotulo = new QLabel(linha);
            rotulo->setTextInteractionFlags(Qt::TextSelectableByMouse);
            linhas->addWidget(rotulo);
        }
        auto* links = new QLabel(QStringLiteral("<a href=\"https://github.com/mauriciomenon/mdb2sql\">GitHub</a> / "
                                                "<a href=\"https://gitlab.com/mauricio.menon/mdb2sql\">GitLab</a>"));
        links->setObjectName(QStringLiteral("linksSobre"));
        links->setOpenExternalLinks(true);
        links->setTextInteractionFlags(Qt::TextBrowserInteraction);
        linhas->addWidget(links);
        topo->addLayout(linhas, 1);
        raiz->addLayout(topo);

        auto* fechar = new QPushButton(t("button.close"));
        fechar->setObjectName(QStringLiteral("botaoFecharSobre"));
        fechar->setDefault(true);
        QObject::connect(fechar, &QPushButton::clicked, caixa, &QDialog::accept);
        igualarBotoes({fechar}, emTodasAsLinguas("button.close"));
        raiz->addWidget(fechar, 0, Qt::AlignRight);
        fechar->setFocus();
        return caixa;
    }

} // namespace mdb2sql
