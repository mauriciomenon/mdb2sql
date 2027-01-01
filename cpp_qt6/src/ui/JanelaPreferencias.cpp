// The Settings menu of the main window and what each choice does. The general choices go through aplicarPreferencias; how the
// terms are compared is stored with the preferences of the Advanced Search.
#include "ui/JanelaPrincipal.h"

#include "ui/Caixas.h"
#include "ui/PainelPesquisaAvancada.h"
#include "ui/Textos.h"

#include <QAction>
#include <QActionGroup>
#include <QApplication>
#include <QComboBox>
#include <QGuiApplication>
#include <QMenu>
#include <QMenuBar>
#include <QStyleHints>
#include <QTabWidget>
#include <QTranslator>

#include <initializer_list>
#include <utility>

namespace mdb2sql {


    void JanelaPrincipal::montarMenuConfiguracoes() {
        QMenu* menu = comTexto(menuBar()->addMenu(QString()), "menu.settings");
        // One submenu of exclusive choices; the data of each action is its value.
        const auto escolha = [this, menu](const char* titulo, const char* nome,
                                          std::initializer_list<std::pair<const char*, int>> opcoes, auto aoEscolher) {
            QMenu* submenu = comTexto(menu->addMenu(QString()), titulo);
            auto* grupo = new QActionGroup(this);
            for (const auto& [chave, valor] : opcoes) {
                QAction* acao = comTexto(submenu->addAction(QString()), chave);
                acao->setObjectName(QStringLiteral("%1_%2").arg(QLatin1StringView(nome)).arg(valor));
                acao->setCheckable(true);
                acao->setData(valor);
                grupo->addAction(acao);
            }
            connect(grupo, &QActionGroup::triggered, this, [aoEscolher](const QAction* acao) { aoEscolher(acao->data().toInt()); });
            return grupo;
        };
        const auto geral = [this](auto mudar) {
            return [this, mudar](int valor) {
                PreferenciasGerais novas = prefs_;
                mudar(novas, valor);
                aplicarPreferencias(novas);
            };
        };
        using tema::Modo;
        grupoModo_ = escolha("menu.theme", "acaoTema",
                             {{"theme.system", static_cast<int>(Modo::Sistema)},
                              {"theme.light", static_cast<int>(Modo::Claro)},
                              {"theme.dark", static_cast<int>(Modo::Escuro)}},
                             [this](int valor) {
                                 PreferenciasGerais novas = prefs_;
                                 novas.modo = static_cast<Modo>(valor);
                                 usarModo(novas.modo); // also when it is the stored one and --claro or --escuro is in use
                                 aplicarPreferencias(novas);
                             });
        grupoLingua_ = escolha("menu.language", "acaoIdioma",
                               {{"language.en", static_cast<int>(Lingua::En)},
                                {"language.pt-BR", static_cast<int>(Lingua::PtBr)},
                                {"language.es", static_cast<int>(Lingua::Es)}},
                               geral([](PreferenciasGerais& p, int valor) { p.lingua = static_cast<Lingua>(valor); }));
        grupoEscopo_ = escolha("menu.search_scope", "acaoEscopoPadrao", {{"scope.table", 1}, {"scope.all", 0}},
                               geral([](PreferenciasGerais& p, int valor) { p.soTabelaAtual = valor == 1; }));
        grupoComparacao_ = escolha("menu.terms_match", "acaoComparacaoPadrao", {{"terms.whole", 0}, {"terms.contains", 1}},
                                   [this](int valor) {
                                       PreferenciasPesquisa novas = lerPreferenciasPesquisa();
                                       novas.opcoes.contem = valor == 1;
                                       gravarPreferenciasPesquisa(novas);
                                       painelTermos_->definirContem(novas.opcoes.contem);
                                   });
        acaoExibirNulo_ = comTexto(menu->addAction(QString()), "settings.show_null");
        acaoExibirNulo_->setObjectName(QStringLiteral("acaoExibirNulo"));
        acaoExibirNulo_->setCheckable(true);
        connect(acaoExibirNulo_, &QAction::triggered, this, [this](bool marcada) {
            PreferenciasGerais novas = prefs_;
            novas.exibirNulo = marcada;
            aplicarPreferencias(novas);
        });
        menu->addSeparator();
        QAction* acaoPreferencias = comTexto(menu->addAction(QString()), "menu.preferences");
        acaoPreferencias->setObjectName(QStringLiteral("acaoPreferencias"));
        connect(acaoPreferencias, &QAction::triggered, this, &JanelaPrincipal::mostrarPreferencias);
        marcarConfiguracoes();
    }

    void JanelaPrincipal::marcarConfiguracoes() {
        const auto marcar = [](const QActionGroup* grupo, int valor) {
            for (QAction* acao : grupo->actions()) {
                if (acao->data().toInt() == valor) {
                    acao->setChecked(true);
                }
            }
        };
        marcar(grupoModo_, static_cast<int>(modoAtual_));
        marcar(grupoLingua_, static_cast<int>(prefs_.lingua));
        marcar(grupoEscopo_, prefs_.soTabelaAtual ? 1 : 0);
        marcar(grupoComparacao_, lerPreferenciasPesquisa().opcoes.contem ? 1 : 0);
        acaoExibirNulo_->setChecked(prefs_.exibirNulo);
    }

    void JanelaPrincipal::usarModo(tema::Modo modo) {
        if (std::exchange(modoAtual_, modo) != modo) {
            tema::aplicar(*qApp, modo);
        }
    }

    void JanelaPrincipal::aplicarPreferencias(const PreferenciasGerais& novas) {
        const PreferenciasGerais antes = std::exchange(prefs_, novas);
        if (novas != antes) {
            gravarPreferencias(novas);
        }
        if (novas.modo != antes.modo) {
            usarModo(novas.modo);
        }
        if (novas.linhas != antes.linhas) {
            seletorLinhas_->setCurrentIndex(seletorLinhas_->findData(novas.linhas));
        }
        if (novas.soTabelaAtual != antes.soTabelaAtual) {
            definirEscopo(novas.soTabelaAtual);
        }
        mostrarNulos();
        if (novas.lingua != antes.lingua) {
            carregarTextosDoQt();
            Idioma::instancia().definir(novas.lingua);
        }
        marcarConfiguracoes();
    }

    void JanelaPrincipal::mostrarPreferencias() {
        PreferenciasGerais geral = prefs_;
        geral.modo = modoAtual_;
        PreferenciasPesquisa pesquisa = lerPreferenciasPesquisa();
        if (!editarPreferencias(this, geral, pesquisa, abas_->currentWidget() == painelTermos_)) {
            return;
        }
        gravarPreferenciasPesquisa(pesquisa);
        painelTermos_->definirPreferencias(pesquisa);
        if (geral.modo == modoAtual_) {
            geral.modo = prefs_.modo; // not changed in the box: --claro and --escuro are only of this run
        } else {
            usarModo(geral.modo);
        }
        aplicarPreferencias(geral);
    }

    // The texts of Qt itself (the menu of the text boxes, its dialogs) in the chosen language; without the file, English.
    void JanelaPrincipal::carregarTextosDoQt() {
        if (!textosDoQt_) {
            textosDoQt_ = new QTranslator(this);
        }
        QCoreApplication::removeTranslator(textosDoQt_);
        const QString sufixo = prefs_.lingua == Lingua::PtBr ? QStringLiteral("pt_BR") : codigoDaLingua(prefs_.lingua);
        if (prefs_.lingua != Lingua::En && textosDoQt_->load(QStringLiteral(":/qt/qtbase_%1.qm").arg(sufixo))) {
            QCoreApplication::installTranslator(textosDoQt_);
        }
    }

    // NULL as a word or as an empty cell: only in the grids; copies, filters and exports keep the value. The Schema has no
    // NULL of the file: a column out of the primary key stays empty.
    void JanelaPrincipal::mostrarNulos() {
        const QString texto = prefs_.exibirNulo ? t("grid.null") : QString();
        for (ModeloPaginaTabela* modelo : {modeloDados_, modeloSql_, painelTermos_->modeloResultado()}) {
            modelo->definirTextoNulo(texto);
        }
    }

} // namespace mdb2sql
