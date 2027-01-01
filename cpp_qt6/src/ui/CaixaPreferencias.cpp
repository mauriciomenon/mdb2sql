// The two preference boxes: Settings > Preferences... (General and the defaults of the Advanced Search) and the one of the
// Advanced Search, for the next searches only.
#include "ui/CaixaBase.h"
#include "ui/Caixas.h"

#include <QButtonGroup>
#include <QCheckBox>
#include <QDir>
#include <QFileDialog>
#include <QFrame>
#include <QLabel>
#include <QLineEdit>
#include <QRadioButton>
#include <QTabBar>
#include <QTabWidget>

#include <utility>

namespace mdb2sql {

    namespace {

        constexpr int kEspacoAteOsBotoes = 28;

        QString semAtalho(const char* chave) {
            return t(chave).remove(QLatin1Char('&'));
        }

        // Groups of options in a column: a faint title, one option per line, a faint line between groups.
        class Grupos final : public QVBoxLayout {
        public:
            Grupos() { setSpacing(tema::espacoCurto); }

            void titulo(const char* chave) {
                auto* rotulo = new QLabel(semAtalho(chave));
                rotulo->setForegroundRole(QPalette::PlaceholderText);
                addWidget(rotulo);
            }

            void separar() {
                auto* linha = new QFrame;
                linha->setFixedHeight(1);
                linha->setObjectName(QStringLiteral("linhaTenue"));
                addSpacing(tema::espacoMinimo);
                addWidget(linha);
                addSpacing(tema::espacoMinimo);
            }

            // One chosen among `chaves`; its index is checkedId() of the group.
            QButtonGroup* opcoes(QObject* pai, const QStringList& textos, int escolhida) {
                auto* grupo = new QButtonGroup(pai);
                for (const QString& texto : textos) {
                    auto* opcao = new QRadioButton(texto);
                    opcao->setFixedHeight(tema::alturaOpcao);
                    grupo->addButton(opcao, static_cast<int>(grupo->buttons().size()));
                    addWidget(opcao);
                }
                grupo->button(escolhida)->setChecked(true);
                return grupo;
            }

            QCheckBox* caixinha(const QString& texto, bool marcada) {
                auto* caixa = new QCheckBox(texto);
                caixa->setChecked(marcada);
                caixa->setFixedHeight(tema::alturaOpcao);
                addWidget(caixa);
                return caixa;
            }
        };

        // How the terms are compared, where, and which lines count: the same in the two boxes.
        struct FormularioPesquisa {
            Grupos* grupos = new Grupos;
            QButtonGroup* comparacao;
            QButtonGroup* escopo;
            QCheckBox* vazias;
            QCheckBox* traco;

            FormularioPesquisa(QObject* pai, const PreferenciasPesquisa& atuais) {
                grupos->titulo("terms.matching");
                comparacao = grupos->opcoes(pai, {t("terms.whole"), t("terms.contains")}, atuais.opcoes.contem ? 1 : 0);
                for (QAbstractButton* opcao : comparacao->buttons()) {
                    opcao->setToolTip(t("terms.match_tip"));
                }
                grupos->separar();
                grupos->titulo("scope.name");
                escopo = grupos->opcoes(pai, {t("scope.table"), t("scope.all")}, atuais.soTabelaAtual ? 0 : 1);
                grupos->separar();
                grupos->titulo("terms.input_lines");
                vazias = grupos->caixinha(t("terms.ignore_blank"), atuais.opcoes.ignorarVazias);
                traco = grupos->caixinha(t("terms.ignore_dash"), atuais.opcoes.ignorarTraco);
            }

            void ler(PreferenciasPesquisa& novas) const {
                novas.opcoes.contem = comparacao->checkedId() == 1;
                novas.opcoes.ignorarVazias = vazias->isChecked();
                novas.opcoes.ignorarTraco = traco->isChecked();
                novas.soTabelaAtual = escopo->checkedId() == 0;
            }
        };

    } // namespace

    void preencherOpcoesDeLinhas(QComboBox* lista) {
        lista->setFixedHeight(tema::alturaControle);
        lista->setMinimumWidth(tema::larguraMinSeletorLinhas);
        for (const int n : kOpcoesTamanhoPagina) {
            lista->addItem(n == kLinhasAjustadas ? t("rows.fit") : QString::number(n), n);
        }
    }

    bool editarPreferenciasPesquisa(QWidget* pai, PreferenciasPesquisa& preferencias) {
        QDialog caixa(pai);
        caixa.setObjectName(QStringLiteral("preferenciasPesquisa"));
        caixa.setWindowTitle(t("terms.prefs_title"));
        QVBoxLayout* raiz = criarRaiz(&caixa, kEspacoAteOsBotoes);
        raiz->addStrut(tema::larguraMinPreferencias - 2 * tema::margemCaixa);
        const FormularioPesquisa formulario(&caixa, preferencias);
        raiz->addLayout(formulario.grupos);
        raiz->addLayout(linhaOkCancelar(&caixa));
        raiz->setSizeConstraint(QLayout::SetFixedSize);
        if (caixa.exec() != QDialog::Accepted) {
            return false;
        }
        formulario.ler(preferencias);
        return true;
    }

    bool editarPreferencias(QWidget* pai, PreferenciasGerais& geral, PreferenciasPesquisa& pesquisa, bool abrirNaPesquisa) {
        QDialog caixa(pai);
        caixa.setObjectName(QStringLiteral("preferencias"));
        caixa.setWindowTitle(t("prefs.title"));
        QVBoxLayout* raiz = criarRaiz(&caixa, kEspacoAteOsBotoes);
        raiz->addStrut(tema::larguraMinPreferenciasGerais - 2 * tema::margemCaixa);

        auto* grupos = new Grupos;
        grupos->titulo("menu.theme");
        // In the order of the enums Modo and Lingua.
        const QButtonGroup* modo = grupos->opcoes(&caixa, {semAtalho("theme.system"), semAtalho("theme.light"), semAtalho("theme.dark")},
                                                  static_cast<int>(geral.modo));
        grupos->separar();
        grupos->titulo("menu.language");
        const QButtonGroup* lingua = grupos->opcoes(&caixa, {t("language.en"), t("language.pt-BR"), t("language.es")},
                                                    static_cast<int>(geral.lingua));
        grupos->separar();
        grupos->titulo("menu.search_scope");
        const QButtonGroup* escopo = grupos->opcoes(&caixa, {t("scope.table"), t("scope.all")}, geral.soTabelaAtual ? 0 : 1);
        grupos->separar();
        auto* linhaLinhas = new QHBoxLayout;
        linhaLinhas->setSpacing(tema::espacoCurto);
        auto* linhas = new tema::ComboLimpo;
        linhas->setObjectName(QStringLiteral("linhasPadrao"));
        linhas->setAccessibleName(t("prefs.rows"));
        preencherOpcoesDeLinhas(linhas);
        linhas->setCurrentIndex(linhas->findData(geral.linhas));
        linhaLinhas->addWidget(new QLabel(t("prefs.rows")));
        linhaLinhas->addWidget(linhas);
        linhaLinhas->addStretch(1);
        grupos->addLayout(linhaLinhas);
        grupos->separar();
        const QCheckBox* nulo = grupos->caixinha(semAtalho("settings.show_null"), geral.exibirNulo);
        grupos->separar();
        grupos->titulo("prefs.default_dir");
        auto* pasta = new QLineEdit(QDir::toNativeSeparators(pastaDeAbrir(geral)));
        const QString pastaAntes = pasta->text();
        pasta->setObjectName(QStringLiteral("pastaPadrao"));
        pasta->setAccessibleName(t("prefs.default_dir"));
        pasta->setFixedHeight(tema::alturaControle);
        auto* escolher = new QPushButton(t("button.choose"));
        igualarBotoes({escolher}, emTodasAsLinguas("button.choose"));
        QObject::connect(escolher, &QPushButton::clicked, &caixa, [&caixa, pasta] {
            const QString nova = QFileDialog::getExistingDirectory(&caixa, t("prefs.default_dir"), pasta->text().trimmed());
            if (!nova.isEmpty()) {
                pasta->setText(QDir::toNativeSeparators(nova));
            }
        });
        auto* linhaPasta = new QHBoxLayout;
        linhaPasta->setSpacing(tema::espacoGrupo);
        linhaPasta->addWidget(pasta, 1);
        linhaPasta->addWidget(escolher);
        grupos->addLayout(linhaPasta);

        const FormularioPesquisa formulario(&caixa, pesquisa);
        auto* abas = new QTabWidget;
        abas->setObjectName(QStringLiteral("abasPreferencias"));
        abas->tabBar()->setDrawBase(false);
        for (const auto& [layout, chave] : {std::pair{grupos, "prefs.general"}, {formulario.grupos, "tab.terms"}}) {
            auto* pagina = new QWidget;
            layout->setContentsMargins(0, tema::margemLateral, 0, 0);
            layout->addStretch(1);
            pagina->setLayout(layout);
            abas->addTab(pagina, t(chave));
        }
        abas->setCurrentIndex(abrirNaPesquisa ? 1 : 0);
        raiz->addWidget(abas);
        raiz->addLayout(linhaOkCancelar(&caixa));
        raiz->setSizeConstraint(QLayout::SetFixedSize);
        if (caixa.exec() != QDialog::Accepted) {
            return false;
        }
        geral.modo = static_cast<tema::Modo>(modo->checkedId());
        geral.lingua = static_cast<Lingua>(lingua->checkedId());
        geral.soTabelaAtual = escopo->checkedId() == 0;
        geral.linhas = linhas->currentData().toInt();
        geral.exibirNulo = nulo->isChecked();
        if (pasta->text().trimmed() != pastaAntes) { // untouched: it goes on following the system
            geral.pastaPadrao = QDir::fromNativeSeparators(pasta->text().trimmed());
        }
        formulario.ler(pesquisa);
        return true;
    }

} // namespace mdb2sql
