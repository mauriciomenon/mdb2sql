#include "ui/Colunas.h"

#include "dominio/Formatacao.h"
#include "dominio/Idioma.h"
#include "modelos/ModeloListaTabelas.h"
#include "ui/CaixaBase.h"
#include "ui/Tema.h"

#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QResizeEvent>
#include <QTableView>

#include <algorithm>
#include <utility>

namespace mdb2sql {

    namespace {

        constexpr int kMaxColunasDaLista = 6;
        constexpr int kLarguraMinima = 420;
        constexpr int kLarguraMaxima = 900;
        constexpr int kPorcentoDaJanela = 65;
        constexpr int kPorcentoDaAltura = 70;
        constexpr int kAlturaMinimaLista = 80;
        constexpr int kCelulaMinima = 172; // 160 and the 12 px between two names, as in the other versions
        constexpr int kSobraDaCelula = 24; // around the check and the name
        constexpr int kSobraDaLinha = 10;
        constexpr QMargins kRespiroLista(10, 8, 10, 8);

        // The names in a grid of one to six columns of one width; it only scrolls down.
        class ListaDeColunas final : public QListWidget {
        public:
            explicit ListaDeColunas(const QStringList& nomes) {
                setFlow(QListView::LeftToRight);
                setWrapping(true);
                setResizeMode(QListView::Adjust);
                setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
                setTextElideMode(Qt::ElideNone);
                setSelectionMode(QAbstractItemView::ExtendedSelection);
                setViewportMargins(kRespiroLista);
                ensurePolished();
                int maior = 0;
                for (const QString& nome : nomes) {
                    maior = std::max(maior, fontMetrics().horizontalAdvance(nome));
                }
                celula_ = std::max(kCelulaMinima, maior + tema::ladoCheckPx + kSobraDaCelula);
                alturaLinha_ = fontMetrics().height() + kSobraDaLinha;
            }

            [[nodiscard]] int alturaPara(int largura, int itens) const {
                const int colunas = colunasEm(largura - kRespiroLista.left() - kRespiroLista.right() - trilho());
                const int linhas = (itens + colunas - 1) / colunas;
                return std::max(kAlturaMinimaLista,
                                linhas * alturaLinha_ + 2 * frameWidth() + kRespiroLista.top() + kRespiroLista.bottom());
            }

        protected:
            void resizeEvent(QResizeEvent* evento) override {
                QListWidget::resizeEvent(evento);
                // The room of the scroll bar is always kept: the grid does not change when it appears.
                const int livre = width() - 2 * frameWidth() - kRespiroLista.left() - kRespiroLista.right() - trilho();
                setGridSize({livre / colunasEm(livre), alturaLinha_});
            }

        private:
            [[nodiscard]] int trilho() const { return style()->pixelMetric(QStyle::PM_ScrollBarExtent) + tema::espacoMinimo; }
            [[nodiscard]] int colunasEm(int livre) const { return std::clamp(livre / celula_, 1, kMaxColunasDaLista); }

            int celula_ = kCelulaMinima;
            int alturaLinha_ = 0;
        };

        [[nodiscard]] QSet<QString> desmarcadas(const QListWidget* lista) {
            QSet<QString> nomes;
            for (int i = 0; i < lista->count(); ++i) {
                if (lista->item(i)->checkState() == Qt::Unchecked) {
                    nomes.insert(lista->item(i)->text());
                }
            }
            return nomes;
        }

    } // namespace

    ColunasDaGrade::ColunasDaGrade(QTableView* grade, std::function<QString()> titulo, int respiroDaCelula)
        : QObject(grade), grade_(grade), titulo_(std::move(titulo)), respiroDaCelula_(respiroDaCelula) {
        QHeaderView* cabecalho = grade_->horizontalHeader();
        cabecalho->setContextMenuPolicy(Qt::CustomContextMenu);
        connect(cabecalho, &QHeaderView::customContextMenuRequested, this, [this, cabecalho](const QPoint& pos) {
            if (QMenu* menu = criarMenu(cabecalho->logicalIndexAt(pos))) {
                menu->setAttribute(Qt::WA_DeleteOnClose);
                menu->popup(cabecalho->viewport()->mapToGlobal(pos));
            }
        });
    }

    int ColunasDaGrade::primeira() const {
        const QAbstractItemModel* modelo = grade_->model();
        return modelo->columnCount() > 0 && !modelo->headerData(0, Qt::Horizontal).isValid() ? 1 : 0;
    }

    QStringList ColunasDaGrade::nomes() const {
        QStringList todos;
        for (int c = primeira(); c < grade_->model()->columnCount(); ++c) {
            todos.append(grade_->model()->headerData(c, Qt::Horizontal).toString());
        }
        return todos;
    }

    void ColunasDaGrade::ocultar(const QSet<QString>& escolhidas) {
        const QStringList todos = nomes();
        if (!todos.isEmpty() && std::ranges::all_of(todos, [&escolhidas](const QString& nome) { return escolhidas.contains(nome); })) {
            return;
        }
        ocultas_ = escolhidas;
        aplicarOcultas();
    }

    void ColunasDaGrade::aplicarOcultas() {
        const QStringList todos = nomes();
        for (int i = 0; i < todos.size(); ++i) {
            const int coluna = primeira() + i;
            const bool ocultar = ocultas_.contains(todos.at(i));
            if (ocultar && !grade_->isColumnHidden(coluna)) {
                larguras_.insert(todos.at(i), grade_->columnWidth(coluna)); // a hidden one has no width to read later
            }
            grade_->setColumnHidden(coluna, ocultar);
        }
        emit mudou();
    }

    void ColunasDaGrade::trocarLinhas(bool mesmaTabela, const std::function<void()>& trocar) {
        const QStringList antes = nomes();
        for (int i = 0; i < antes.size(); ++i) {
            if (!grade_->isColumnHidden(primeira() + i)) {
                larguras_.insert(antes.at(i), grade_->columnWidth(primeira() + i));
            }
        }
        if (!mesmaTabela) {
            larguras_.clear();
            ocultas_.clear();
        }
        trocar();
        const QStringList depois = nomes();
        if (!depois.isEmpty()) { // the same table may have come back without a column
            const QSet<QString> nomesDepois(depois.cbegin(), depois.cend());
            ocultas_.intersect(nomesDepois);
            if (ocultas_ == nomesDepois) { // the ones left were all hidden
                ocultas_.clear();
            }
        }
        QHeaderView* cabecalho = grade_->horizontalHeader();
        if (primeira() > 0 && !depois.isEmpty()) { // the marks: one width, the others can be dragged
            grade_->setColumnHidden(0, false);
            cabecalho->setSectionResizeMode(0, QHeaderView::Fixed);
            grade_->setColumnWidth(0, tema::larguraColunaMarca);
        }
        for (int i = 0; i < depois.size(); ++i) {
            const int coluna = primeira() + i;
            cabecalho->setSectionResizeMode(coluna, QHeaderView::Interactive);
            grade_->setColumnHidden(coluna, false); // the header keeps what was hidden by its place
            const auto largura = larguras_.constFind(depois.at(i));
            if (largura != larguras_.cend()) {
                grade_->setColumnWidth(coluna, *largura);
            } else {
                tema::ajustarColunaPorTexto(grade_, coluna, respiroDaCelula_);
            }
        }
        aplicarOcultas();
    }

    void ColunasDaGrade::ajustarLarguras() {
        tema::ajustarColunasPorTexto(grade_, primeira(), respiroDaCelula_);
    }

    QMenu* ColunasDaGrade::criarMenu(int secao) {
        const QStringList todos = nomes();
        if (todos.isEmpty()) {
            return nullptr;
        }
        const int coluna = secao - primeira();
        const bool naColuna = coluna >= 0 && coluna < todos.size();
        const bool soUmaVisivel = todos.size() - ocultas_.size() <= 1;
        auto* menu = new QMenu(grade_);
        QAction* ajustar = menu->addAction(t("columns.fit"), this, [this, secao] {
            tema::ajustarColunaPorTexto(grade_, secao, respiroDaCelula_);
        });
        ajustar->setEnabled(naColuna);
        menu->addAction(t("columns.fit_all"), this, &ColunasDaGrade::ajustarLarguras);
        menu->addSeparator();
        QAction* ocultarEsta = menu->addAction(t("columns.hide_this"), this,
                                               [this, nome = todos.value(coluna)] { ocultar(ocultas_ + QSet{nome}); });
        ocultarEsta->setEnabled(naColuna && !soUmaVisivel);
        menu->addAction(t("action.columns"), this, &ColunasDaGrade::abrirCaixa);
        menu->addAction(t("columns.show_all_columns"), this, [this] { ocultar({}); })->setEnabled(!ocultas_.isEmpty());
        menu->addSeparator();
        for (const QString& nome : todos) {
            // "&" in the name of a column is text, not a shortcut.
            QAction* alternar = menu->addAction(QString(nome).replace(QLatin1Char('&'), QStringLiteral("&&")), this, [this, nome] {
                ocultar(ocultas_.contains(nome) ? ocultas_ - QSet{nome} : ocultas_ + QSet{nome});
            });
            alternar->setCheckable(true);
            alternar->setChecked(!ocultas_.contains(nome));
            alternar->setEnabled(ocultas_.contains(nome) || !soUmaVisivel);
        }
        return menu;
    }

    void ColunasDaGrade::abrirCaixa() {
        if (caixa_) {
            caixa_->raise();
            return;
        }
        const QStringList todos = nomes();
        if (todos.isEmpty()) {
            return;
        }
        auto* caixa = new QDialog(grade_->window());
        caixa_ = caixa;
        caixa->setObjectName(QStringLiteral("caixaColunas"));
        caixa->setAttribute(Qt::WA_DeleteOnClose);
        caixa->setWindowTitle(t("columns.title").arg(titulo_()));
        QVBoxLayout* raiz = criarRaiz(caixa, kSobraDaLinha);

        auto* busca = new QLineEdit;
        busca->setObjectName(QStringLiteral("filtroColunas"));
        busca->setPlaceholderText(t("columns.search"));
        busca->setAccessibleName(t("columns.search"));
        busca->setClearButtonEnabled(true);
        busca->setFixedHeight(tema::alturaControle);
        auto* contagem = new QLabel;
        contagem->setObjectName(QStringLiteral("contagemColunas"));
        auto* topo = new QHBoxLayout;
        topo->setSpacing(tema::espacoGrupo);
        topo->addWidget(busca, 1);
        topo->addWidget(contagem);

        auto* lista = new ListaDeColunas(todos);
        lista->setObjectName(QStringLiteral("listaColunas"));
        lista->setAccessibleName(t("columns.visible"));
        for (const QString& nome : todos) {
            auto* item = new QListWidgetItem(nome, lista);
            item->setToolTip(nome);
            item->setFlags(item->flags() | Qt::ItemIsUserCheckable);
            item->setCheckState(ocultas_.contains(nome) ? Qt::Unchecked : Qt::Checked);
        }
        const auto contar = [lista, contagem] {
            contagem->setText(t("columns.count").arg(formatarNumeroMilhar(lista->count() - desmarcadas(lista).size()),
                                                     formatarNumeroMilhar(lista->count())));
        };
        // Every change is on the grid at once. One column always stays: with none checked, `volta` comes back.
        const auto valer = [this, lista, contar](QListWidgetItem* volta) {
            if (desmarcadas(lista).size() == lista->count()) {
                volta->setCheckState(Qt::Checked);
            }
            contar();
            ocultar(desmarcadas(lista));
        };
        connect(lista, &QListWidget::itemChanged, caixa, [lista, valer](QListWidgetItem* mudado) {
            const QSignalBlocker calado(lista);
            if (mudado->isSelected()) { // several selected: they follow the one that was checked
                for (QListWidgetItem* item : lista->selectedItems()) {
                    item->setCheckState(mudado->checkState());
                }
            }
            valer(mudado);
        });
        connect(busca, &QLineEdit::textChanged, caixa, [lista](const QString& texto) {
            const QRegularExpression palavras = filtroMultiPalavraRegex(texto);
            for (int i = 0; i < lista->count(); ++i) {
                lista->item(i)->setHidden(!palavras.match(normalizarTexto(lista->item(i)->text())).hasMatch());
            }
        });

        auto* mostrar = new QPushButton(t("columns.show_all"));
        auto* esconder = new QPushButton(t("columns.hide_all"));
        auto* fechar = new QPushButton(t("button.close"));
        mostrar->setObjectName(QStringLiteral("botaoMostrarColunas"));
        esconder->setObjectName(QStringLiteral("botaoOcultarColunas"));
        for (const auto& [botao, estado] : {std::pair{mostrar, Qt::Checked}, {esconder, Qt::Unchecked}}) {
            connect(botao, &QPushButton::clicked, caixa, [lista, valer, estado] { // the ones the search lists
                const QSignalBlocker calado(lista);
                QListWidgetItem* primeiro = nullptr;
                for (int i = 0; i < lista->count(); ++i) {
                    if (!lista->item(i)->isHidden()) {
                        primeiro = primeiro ? primeiro : lista->item(i);
                        lista->item(i)->setCheckState(estado);
                    }
                }
                if (primeiro) {
                    valer(primeiro);
                }
            });
        }
        connect(fechar, &QPushButton::clicked, caixa, &QDialog::accept);
        igualarBotoes({mostrar, esconder, fechar}, emTodasAsLinguas("columns.show_all") + emTodasAsLinguas("columns.hide_all") +
                                                       emTodasAsLinguas("button.close"));
        auto* botoes = new QHBoxLayout;
        botoes->setSpacing(tema::espacoGrupo);
        botoes->addWidget(mostrar);
        botoes->addWidget(esconder);
        botoes->addStretch(1);
        botoes->addWidget(fechar);
        fechar->setDefault(true);

        raiz->addLayout(topo);
        raiz->addWidget(lista, 1);
        raiz->addLayout(botoes);
        contar();

        // About two thirds of the window; as high as the names need, up to 70% of it.
        const QSize janela = grade_->window()->size();
        const int largura = std::clamp(janela.width() * kPorcentoDaJanela / 100, kLarguraMinima, kLarguraMaxima);
        const int resto = 2 * tema::margemCaixa + 2 * raiz->spacing() + 2 * tema::alturaControle;
        const int altura = resto + lista->alturaPara(largura - 2 * tema::margemCaixa, static_cast<int>(todos.size()));
        caixa->setMinimumSize(kLarguraMinima, resto + kAlturaMinimaLista);
        caixa->resize(largura, std::min(altura, std::max(caixa->minimumHeight(), janela.height() * kPorcentoDaAltura / 100)));
        fechar->setFocus();
        caixa->open();
    }

} // namespace mdb2sql
