// What the grids of the main window have in common: the setup and the copies.
#include "ui/Grades.h"
#include "ui/JanelaPrincipal.h"

#include "ui/Colunas.h"
#include "ui/DicaTexto.h"
#include "ui/PainelLog.h"
#include "ui/PainelPesquisaAvancada.h"
#include "ui/Tema.h"

#include <QApplication>
#include <QClipboard>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QPlainTextEdit>
#include <QTabWidget>
#include <QTableView>

namespace mdb2sql {

    void configurarGradePadrao(QTableView* grade) {
        grade->setItemDelegate(new DelegadoDicaTexto(grade));
        grade->setAlternatingRowColors(true);
        grade->setEditTriggers(QAbstractItemView::NoEditTriggers);
        grade->setSelectionBehavior(QAbstractItemView::SelectItems);
        grade->setSelectionMode(QAbstractItemView::SingleSelection);
        grade->setSortingEnabled(false);
        grade->setWordWrap(false);
        grade->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOn);
        grade->setHorizontalScrollMode(QAbstractItemView::ScrollPerPixel);
        grade->verticalHeader()->setDefaultSectionSize(tema::alturaLinhaGrade);
        grade->horizontalHeader()->setFixedHeight(tema::alturaCabecalhoGrade);
        grade->horizontalHeader()->setDefaultAlignment(Qt::AlignLeft | Qt::AlignVCenter);
        grade->horizontalHeader()->setHighlightSections(false);
        grade->horizontalHeader()->setMaximumSectionSize(tema::larguraMaxColuna);
        grade->horizontalHeader()->setStretchLastSection(false);
    }

    ColunasDaGrade* JanelaPrincipal::colunasDaAba() const {
        switch (abas_->currentIndex()) {
        case 0:
            return colunasDados_;
        case 1:
            return colunasSchema_;
        case 2:
            return colunasSql_;
        default:
            return painelTermos_->colunas();
        }
    }

    void JanelaPrincipal::contarOcultas() {
        const qsizetype ocultas = colunasDaAba()->ocultas().size();
        rotuloOcultas_->setText(ocultas > 0 ? tq("status.hidden", ocultas) : QString());
        rotuloOcultas_->setVisible(ocultas > 0);
    }

    // Right click in a cell of any grid: the copies; in the Data tab, also the filters and the marks; in the Advanced Search,
    // every row found, its marks and the report. The same items and the same order in all the versions.
    void JanelaPrincipal::abrirMenuCelula(QTableView* grade, const QPoint& pos) {
        const QModelIndex celula = grade->indexAt(pos);
        if (!celula.isValid()) {
            return;
        }
        grade->setCurrentIndex(celula);
        auto* menu = new QMenu(this);
        menu->setAttribute(Qt::WA_DeleteOnClose);
        const auto formatosDe = [menu](const QMenu* exportar, const char* titulo) { // the items of File > Export
            QMenu* formatos = menu->addMenu(t(titulo));
            formatos->addActions(exportar->actions());
            formatos->setEnabled(exportar->isEnabled());
        };
        if (grade == gradeDados_) {
            menu->addAction(acaoFiltrarValor_);
            menu->addAction(acaoLimparFiltros_);
            menu->addSeparator();
        }
        menu->addAction(t("action.copy_value"), this, &JanelaPrincipal::copiarCelulaDaGrade);
        menu->addAction(t("action.copy_row"), this, [this] { copiarLinhaAtiva(false); });
        menu->addAction(t("action.copy_row_header"), this, [this] { copiarLinhaAtiva(true); });
        if (grade == gradeDados_) {
            menu->addSeparator();
            menu->addAction(acaoMarcar_);
            formatosDe(menuExportarMarcadas_, "mark.export");
            menu->addAction(acaoDesmarcarTodas_);
        } else if (grade == painelTermos_->gradeResultado()) {
            menu->addAction(t("terms.copy_hits"), painelTermos_, &PainelPesquisaAvancada::copiarDadosResultado);
            menu->addSeparator();
            menu->addAction(t("action.mark"), painelTermos_, &PainelPesquisaAvancada::alternarMarcaLinhaAtual)
                ->setShortcut(Qt::Key_Space);
            menu->addAction(t("action.unmark_all"), painelTermos_, &PainelPesquisaAvancada::desmarcarTodas)
                ->setEnabled(painelTermos_->temMarcasNaTela());
            menu->addSeparator();
            formatosDe(menuExportarTermos_, "export.terms");
        }
        menu->popup(grade->viewport()->mapToGlobal(pos));
    }

    bool JanelaPrincipal::obterSelecaoGradeAtiva(const ModeloPaginaTabela** modelo,
                                                 QModelIndex* indice) const {
        const int aba = abas_->currentIndex();
        if (aba == 3) {
            return painelTermos_ && painelTermos_->obterSelecaoResultado(modelo, indice);
        }
        const QTableView* grade = nullptr;
        const ModeloPaginaTabela* alvo = nullptr;
        if (aba == 0) {
            grade = gradeDados_;
            alvo = modeloDados_;
        } else if (aba == 1) {
            grade = gradeSchema_;
            alvo = modeloSchema_;
        } else if (aba == 2) {
            grade = gradeSql_;
            alvo = modeloSql_;
        }
        if (!grade || !alvo) {
            return false;
        }
        const QModelIndex idx = grade->currentIndex();
        if (!idx.isValid()) {
            return false;
        }
        if (modelo) {
            *modelo = alvo;
        }
        if (indice) {
            *indice = idx;
        }
        return true;
    }

    void JanelaPrincipal::copiarCelulaAtiva() {
        if (QWidget* foco = QApplication::focusWidget()) {
            if (auto* ed = qobject_cast<QLineEdit*>(foco)) {
                if (ed->hasSelectedText()) {
                    ed->copy();
                }
                return;
            }
            if (auto* pe = qobject_cast<QPlainTextEdit*>(foco)) {
                if (pe->textCursor().hasSelection()) {
                    pe->copy();
                }
                return;
            }
        }
        copiarCelulaDaGrade();
    }

    void JanelaPrincipal::copiarCelulaDaGrade() {
        const ModeloPaginaTabela* modelo = nullptr;
        QModelIndex idx;
        if (!obterSelecaoGradeAtiva(&modelo, &idx) || !modelo) {
            return;
        }
        const int colDados = modelo->colunaMarcaHabilitada() ? (idx.column() - 1) : idx.column();
        if (colDados < 0) {
            return;
        }
        QApplication::clipboard()->setText(modelo->textoCelulaBruto(idx.row(), colDados));
        avisar(t("copied.value"), NivelLog::Info);
    }

    void JanelaPrincipal::copiarLinhaAtiva(bool comCabecalho) {
        const ModeloPaginaTabela* modelo = nullptr;
        QModelIndex idx;
        if (!obterSelecaoGradeAtiva(&modelo, &idx) || !modelo) {
            return;
        }
        QString texto = modelo->linhaComoTsv(idx.row());
        if (comCabecalho) {
            texto = modelo->cabecalhoComoTsv() + QLatin1Char('\n') + texto;
        }
        QApplication::clipboard()->setText(texto);
        avisar(t(comCabecalho ? "copied.row_header" : "copied.row"), NivelLog::Info);
    }

} // namespace mdb2sql
