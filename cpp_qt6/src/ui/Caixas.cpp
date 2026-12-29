#include "ui/Caixas.h"

#include "infra/CatalogoSqlite.h"
#include "infra/DuckDbApi.h"
#include "ui/DicaTermos.h"
#include "ui/Tema.h"

#include <QApplication>
#include <QButtonGroup>
#include <QCheckBox>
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
#include <QRadioButton>
#include <QRegularExpression>
#include <QVBoxLayout>

#include <algorithm>

namespace mdb2sql {

    namespace {

        // One size for the buttons of a dialog: the longest text plus its padding, never narrower than the top bar ones.
        void igualarBotoes(const QList<QPushButton*>& botoes) {
            int largura = tema::larguraBotaoComum();
            for (const QPushButton* botao : botoes) {
                largura = std::max(largura, botao->fontMetrics().horizontalAdvance(botao->text()) + 2 * tema::respiroBotaoX);
            }
            for (QPushButton* botao : botoes) {
                botao->setFixedSize(largura, tema::alturaControle);
            }
        }

        QVBoxLayout* criarRaiz(QDialog* caixa, int espaco) {
            auto* raiz = new QVBoxLayout(caixa);
            raiz->setContentsMargins(tema::margemCaixa, tema::margemCaixa, tema::margemCaixa, tema::margemCaixa);
            raiz->setSpacing(espaco);
            return raiz;
        }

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
                QStringLiteral("Versão %1 - commit " MDB2SQL_COMMIT).arg(QCoreApplication::applicationVersion()),
                QStringLiteral("C++20, Qt %1").arg(QString::fromLatin1(qVersion())),
                QStringLiteral("Ferramentas: %1").arg(ferramentas.join(QStringLiteral(", "))),
                QStringLiteral("Suporte ao driver ODBC, caso instalado."),
                QStringLiteral("Autor: Mauricio Menon"),
                QStringLiteral("Licença: GPLv2"),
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

    bool editarPreferenciasPesquisa(QWidget* pai, PreferenciasPesquisa& preferencias) {
        QDialog caixa(pai);
        caixa.setObjectName(QStringLiteral("preferenciasPesquisa"));
        caixa.setWindowTitle(QStringLiteral("Preferências desta pesquisa"));
        QVBoxLayout* raiz = criarRaiz(&caixa, 28);
        raiz->addStrut(tema::larguraMinPreferencias - 2 * tema::margemCaixa);
        auto* grupos = new QVBoxLayout;
        grupos->setSpacing(tema::espacoCurto);
        const auto titulo = [grupos](const QString& texto) {
            auto* rotulo = new QLabel(texto);
            rotulo->setForegroundRole(QPalette::PlaceholderText);
            grupos->addWidget(rotulo);
        };
        const auto linhaTenue = [grupos] {
            auto* linha = new QFrame;
            linha->setFixedHeight(1);
            linha->setObjectName(QStringLiteral("linhaTenue"));
            grupos->addSpacing(tema::espacoMinimo);
            grupos->addWidget(linha);
            grupos->addSpacing(tema::espacoMinimo);
        };
        // Two options, the second one chosen when `segunda`; returns the button of the second.
        const auto par = [&caixa, grupos](const QString& a, const QString& b, bool segunda) {
            auto* grupo = new QButtonGroup(&caixa);
            auto* primeiro = new QRadioButton(a);
            auto* segundo = new QRadioButton(b);
            (segunda ? segundo : primeiro)->setChecked(true);
            for (QRadioButton* opcao : {primeiro, segundo}) {
                grupo->addButton(opcao);
                opcao->setFixedHeight(tema::alturaOpcao);
                grupos->addWidget(opcao);
            }
            return segundo;
        };
        titulo(QStringLiteral("Comparação dos termos"));
        const QRadioButton* contem = par(QStringLiteral("Exato"), QStringLiteral("Contém"), preferencias.opcoes.contem);
        linhaTenue();
        titulo(QStringLiteral("Pesquisar em"));
        const QRadioButton* todas = par(QStringLiteral("Tabela atual"), QStringLiteral("Todas as tabelas"),
                                        !preferencias.soTabelaAtual);
        linhaTenue();
        titulo(QStringLiteral("Linhas da entrada"));
        auto* vazias = new QCheckBox(QStringLiteral("Ignorar linhas em branco"));
        vazias->setChecked(preferencias.opcoes.ignorarVazias);
        auto* traco = new QCheckBox(QStringLiteral("Ignorar linhas só com \"-\""));
        traco->setChecked(preferencias.opcoes.ignorarTraco);
        for (QCheckBox* opcao : {vazias, traco}) {
            opcao->setFixedHeight(tema::alturaOpcao);
            grupos->addWidget(opcao);
        }
        raiz->addLayout(grupos);

        auto* ok = new QPushButton(QStringLiteral("OK"));
        auto* cancelar = new QPushButton(QStringLiteral("Cancelar"));
        QObject::connect(ok, &QPushButton::clicked, &caixa, &QDialog::accept);
        QObject::connect(cancelar, &QPushButton::clicked, &caixa, &QDialog::reject);
        igualarBotoes({ok, cancelar});
        auto* linha = new QHBoxLayout;
        linha->setSpacing(tema::espacoGrupo);
        linha->addStretch(1);
        linha->addWidget(ok);
        linha->addWidget(cancelar);
        raiz->addLayout(linha);
        raiz->setSizeConstraint(QLayout::SetFixedSize);
        ok->setDefault(true);
        ok->setFocus();
        if (caixa.exec() != QDialog::Accepted) {
            return false;
        }
        preferencias.opcoes.contem = contem->isChecked();
        preferencias.opcoes.ignorarVazias = vazias->isChecked();
        preferencias.opcoes.ignorarTraco = traco->isChecked();
        preferencias.soTabelaAtual = !todas->isChecked();
        return true;
    }

    void mostrarAjudaPesquisa(QWidget* pai) {
        QDialog caixa(pai);
        caixa.setObjectName(QStringLiteral("ajudaPesquisa"));
        caixa.setWindowTitle(QStringLiteral("Como a pesquisa compara"));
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
        paragrafo(QStringLiteral("Exato: a célula inteira é igual ao termo. Contém: a célula contém o termo. Maiúsculas, "
                                 "acentos e espaços nas pontas não contam."));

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
        linha(0, {QStringLiteral("Modo"), QStringLiteral("Termo"), QStringLiteral("Encontra"),
                  QStringLiteral("Não encontra")});
        int numero = 0;
        for (const ExemploTermo& exemplo : kExemplosTermos) {
            linha(++numero, {exemplo.contem ? QStringLiteral("Contém") : QStringLiteral("Exato"), exemplo.termo.toString(),
                             exemplo.acha.toString(), exemplo.naoAcha.toString()});
        }
        raiz->addWidget(tabela, 0, Qt::AlignLeft);
        paragrafo(QStringLiteral(
            "• Cada linha da caixa é um termo; maiúsculas, acentos e espaços nas pontas não contam.\n"
            "• Linhas em branco e linhas só com \"-\" ficam de fora (Preferências...).\n"
            "• Exato com número: o termo vale como número nas colunas numéricas (1.234,5 e 1,234.5 = 1234,5); nas colunas de "
            "texto, compara o texto.\n"
            "• Todas as colunas de todas as tabelas (ou só da tabela atual, nas Preferências...)."));
        raiz->addSpacing(tema::espacoGrupo);

        auto* fechar = new QPushButton(QStringLiteral("Fechar"));
        QObject::connect(fechar, &QPushButton::clicked, &caixa, &QDialog::accept);
        igualarBotoes({fechar});
        raiz->addWidget(fechar, 0, Qt::AlignRight);
        fechar->setDefault(true);
        fechar->setFocus();
        caixa.exec();
    }

    QDialog* criarSobre(QWidget* pai) {
        auto* caixa = new QDialog(pai);
        caixa->setObjectName(QStringLiteral("dialogoSobre"));
        caixa->setAttribute(Qt::WA_DeleteOnClose);
        caixa->setWindowTitle(QStringLiteral("Sobre o mdb2sql"));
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

        auto* fechar = new QPushButton(QStringLiteral("Fechar"));
        fechar->setObjectName(QStringLiteral("botaoFecharSobre"));
        fechar->setDefault(true);
        QObject::connect(fechar, &QPushButton::clicked, caixa, &QDialog::accept);
        igualarBotoes({fechar});
        raiz->addWidget(fechar, 0, Qt::AlignRight);
        fechar->setFocus();
        return caixa;
    }

} // namespace mdb2sql
