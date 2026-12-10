#include "ui/JanelaPrincipal.h"

#include "ui/Tema.h"

#include <QFileDialog>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QLocale>
#include <QPushButton>
#include <QSortFilterProxyModel>
#include <QSplitter>
#include <QStandardItemModel>
#include <QStatusBar>
#include <QTabWidget>
#include <QTableView>
#include <QTreeView>
#include <QVBoxLayout>

namespace mdb2sql {

    namespace {

        constexpr int limiteLinhas = 100; // rows loaded per table, as the 4 versions

        // "36.804": thousands with a dot, as in the Portuguese texts of the other versions.
        QString numero(qint64 valor) {
            return QLocale(QLocale::Portuguese, QLocale::Brazil).toString(valor);
        }

    } // namespace

    JanelaPrincipal::JanelaPrincipal(QWidget* pai) : QMainWindow(pai) {
        setWindowTitle(QStringLiteral("mdb2sql"));
        resize(1100, 700);

        auto* centro = new QWidget(this);
        auto* coluna = new QVBoxLayout(centro);
        coluna->setContentsMargins(tema::lado, tema::lado, tema::lado, 0);
        coluna->setSpacing(tema::vaoMinimo * 2);

        // Top bar: path field, Abrir..., Exportar... (disabled in this slice).
        auto* barra = new QHBoxLayout;
        barra->setSpacing(tema::vaoMinimo * 2);
        caminho_ = new QLineEdit;
        caminho_->setPlaceholderText(QStringLiteral("Caminho do arquivo .sqlite"));
        caminho_->setFixedHeight(tema::alturaControle);
        abrir_ = new QPushButton(QStringLiteral("Abrir..."));
        exportar_ = new QPushButton(QStringLiteral("Exportar..."));
        for (QPushButton* botao : {abrir_, exportar_}) {
            botao->setFixedSize(tema::larguraBotaoBarra, tema::alturaControle);
        }
        exportar_->setEnabled(false);
        barra->addWidget(caminho_, 1);
        barra->addWidget(abrir_);
        barra->addWidget(exportar_);
        coluna->addLayout(barra);

        // Left: filter + table list (Tabela | Linhas).
        auto* esquerda = new QWidget;
        auto* colunaEsquerda = new QVBoxLayout(esquerda);
        colunaEsquerda->setContentsMargins(0, 0, 0, 0);
        colunaEsquerda->setSpacing(tema::vaoMinimo * 2);
        filtro_ = new QLineEdit;
        filtro_->setClearButtonEnabled(true);
        filtro_->setFixedHeight(tema::alturaControle);
        modeloTabelas_ = new QStandardItemModel(this);
        modeloTabelas_->setHorizontalHeaderLabels({QStringLiteral("Tabela"), QStringLiteral("Linhas")});
        proxyTabelas_ = new QSortFilterProxyModel(this);
        proxyTabelas_->setSourceModel(modeloTabelas_);
        proxyTabelas_->setFilterCaseSensitivity(Qt::CaseInsensitive);
        proxyTabelas_->setFilterKeyColumn(0);
        listaTabelas_ = new QTreeView;
        listaTabelas_->setModel(proxyTabelas_);
        listaTabelas_->setRootIsDecorated(false);
        listaTabelas_->setAlternatingRowColors(true);
        listaTabelas_->setEditTriggers(QAbstractItemView::NoEditTriggers);
        listaTabelas_->setSelectionBehavior(QAbstractItemView::SelectRows);
        listaTabelas_->header()->setStretchLastSection(false);
        listaTabelas_->header()->setSectionResizeMode(0, QHeaderView::Stretch);
        listaTabelas_->header()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
        colunaEsquerda->addWidget(filtro_);
        colunaEsquerda->addWidget(listaTabelas_, 1);
        atualizarDicaFiltro();

        // Right: four tabs; only Dados works.
        auto* abas = new QTabWidget;
        auto* paginaDados = new QWidget;
        auto* colunaDados = new QVBoxLayout(paginaDados);
        colunaDados->setContentsMargins(0, tema::vaoMinimo * 2, 0, 0);
        colunaDados->setSpacing(tema::vaoMinimo);
        modeloGrade_ = new QStandardItemModel(this);
        grade_ = new QTableView;
        grade_->setModel(modeloGrade_);
        grade_->setAlternatingRowColors(true);
        grade_->setEditTriggers(QAbstractItemView::NoEditTriggers);
        grade_->verticalHeader()->setDefaultSectionSize(tema::linhaTexto + 2 * tema::vaoMinimo);
        linhaBaixo_ = new QLabel;
        linhaBaixo_->setProperty("linhaBaixo", true);
        linhaBaixo_->setFixedHeight(tema::linhaTexto + tema::vaoMinimo);
        colunaDados->addWidget(grade_, 1);
        colunaDados->addWidget(linhaBaixo_);
        abas->addTab(paginaDados, QStringLiteral("Dados"));
        for (const QString& titulo : {QStringLiteral("Schema"), QStringLiteral("SQL"),
                                      QStringLiteral("Pesquisa Avancada")}) {
            const int indice = abas->addTab(new QWidget, titulo);
            abas->setTabEnabled(indice, false); // next slices
        }

        auto* divisor = new QSplitter;
        divisor->addWidget(esquerda);
        divisor->addWidget(abas);
        divisor->setStretchFactor(1, 1);
        divisor->setSizes({280, 820});
        divisor->setChildrenCollapsible(false);
        coluna->addWidget(divisor, 1);
        setCentralWidget(centro);

        // Status bar: the box of the theme (margins come from QStatusBar in the style sheet).
        // QStatusBar paints showMessage() outside its styled box, so the message is a label inside it.
        statusBar()->setSizeGripEnabled(false);
        mensagemStatus_ = new QLabel(QStringLiteral("Nenhum banco aberto."));
        mensagemStatus_->setContentsMargins(tema::statusEsquerda, tema::statusTopo, tema::statusDireita,
                                            tema::statusBaixo);
        statusBar()->addWidget(mensagemStatus_, 1);

        connect(abrir_, &QPushButton::clicked, this, &JanelaPrincipal::escolherArquivo);
        connect(caminho_, &QLineEdit::returnPressed, this, [this] { abrirBanco(caminho_->text().trimmed()); });
        connect(filtro_, &QLineEdit::textChanged, proxyTabelas_, &QSortFilterProxyModel::setFilterFixedString);
        connect(listaTabelas_->selectionModel(), &QItemSelectionModel::currentRowChanged, this,
                &JanelaPrincipal::mostrarTabela);
    }

    void JanelaPrincipal::escolherArquivo() {
        const QString arquivo = QFileDialog::getOpenFileName(
            this, QStringLiteral("Abrir banco SQLite"), QString(),
            QStringLiteral("SQLite (*.sqlite *.sqlite3 *.db *.db3);;Todos os arquivos (*)"));
        if (!arquivo.isEmpty()) {
            abrirBanco(arquivo);
        }
    }

    void JanelaPrincipal::abrirBanco(const QString& arquivo) {
        caminho_->setText(arquivo);
        modeloTabelas_->removeRows(0, modeloTabelas_->rowCount());
        modeloGrade_->clear();
        linhaBaixo_->clear();
        if (!catalogo_.abrir(arquivo)) {
            mensagemStatus_->setText(QStringLiteral("Erro ao abrir: %1").arg(catalogo_.erro()));
            atualizarDicaFiltro();
            return;
        }
        const auto entradas = catalogo_.entradas();
        if (!entradas) {
            mensagemStatus_->setText(QStringLiteral("Erro ao ler o banco: %1").arg(catalogo_.erro()));
            catalogo_.fechar();
            atualizarDicaFiltro();
            return;
        }
        for (const EntradaCatalogo& entrada : *entradas) {
            auto* nome = new QStandardItem(entrada.nome);
            auto* linhas = new QStandardItem(numero(entrada.linhas));
            linhas->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
            modeloTabelas_->appendRow({nome, linhas});
        }
        atualizarDicaFiltro();
        mensagemStatus_->setText(QStringLiteral("%1 tabelas e visoes em %2").arg(entradas->size()).arg(arquivo));
        if (!entradas->isEmpty()) {
            listaTabelas_->setCurrentIndex(proxyTabelas_->index(0, 0));
        }
    }

    void JanelaPrincipal::mostrarTabela(const QModelIndex& indiceProxy) {
        modeloGrade_->clear();
        if (!indiceProxy.isValid()) {
            linhaBaixo_->clear();
            return;
        }
        const QString nome = indiceProxy.siblingAtColumn(0).data().toString();
        const QString total = indiceProxy.siblingAtColumn(1).data().toString();
        const auto pagina = catalogo_.primeirasLinhas(nome, limiteLinhas);
        if (!pagina) {
            mensagemStatus_->setText(QStringLiteral("Erro ao ler %1: %2").arg(nome, catalogo_.erro()));
            linhaBaixo_->clear();
            return;
        }
        modeloGrade_->setHorizontalHeaderLabels(pagina->colunas);
        for (const QVariantList& linha : pagina->linhas) {
            QList<QStandardItem*> itens;
            for (const QVariant& valor : linha) {
                itens.append(new QStandardItem(valor.toString())); // NULL shows empty
            }
            modeloGrade_->appendRow(itens);
        }
        grade_->resizeColumnsToContents();
        const qint64 mostradas = pagina->linhas.size();
        linhaBaixo_->setText(mostradas == 0 ? QStringLiteral("%1: sem linhas").arg(nome)
                                            : QStringLiteral("%1: linhas 1 a %2 de %3")
                                                  .arg(nome, numero(mostradas), total));
    }

    void JanelaPrincipal::atualizarDicaFiltro() {
        filtro_->setPlaceholderText(QStringLiteral("Filtrar %1 tabelas").arg(modeloTabelas_->rowCount()));
    }

} // namespace mdb2sql
