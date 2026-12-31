#include "modelos/ModeloListaTabelas.h"

#include "dominio/Formatacao.h"
#include "dominio/Idioma.h"

namespace mdb2sql {

    namespace {

        QVariant dadosColunaNome(const EntradaCatalogo& item, int role) {
            if (role == Qt::DisplayRole || role == ModeloListaTabelas::OrdenacaoRole) {
                return item.nome;
            }
            if (role == Qt::ToolTipRole) {
                return item.visao ? t("tables.view").arg(item.nome) : item.nome;
            }
            if (role == Qt::TextAlignmentRole) {
                return QVariant(static_cast<int>(Qt::AlignLeft | Qt::AlignVCenter));
            }
            return {};
        }

        QVariant textoContagem(const EntradaCatalogo& item) {
            switch (item.estado) {
            case EstadoContagem::Pendente:
                return QStringLiteral("...");
            case EstadoContagem::Pronta:
                return formatarNumeroMilhar(item.linhas);
            case EstadoContagem::Erro:
                return QString(); // the tip says why
            }
            return {};
        }

        QVariant dadosColunaLinhas(const EntradaCatalogo& item, int role) {
            if (role == Qt::DisplayRole) {
                return textoContagem(item);
            }
            if (role == ModeloListaTabelas::OrdenacaoRole) {
                if (item.estado == EstadoContagem::Pronta) {
                    return item.linhas;
                }
                return item.estado == EstadoContagem::Pendente ? qint64(-1) : qint64(-2);
            }
            if (role == Qt::ToolTipRole) {
                return item.estado == EstadoContagem::Erro ? QVariant(item.erroContagem)
                                                           : QVariant();
            }
            if (role == Qt::TextAlignmentRole) {
                return QVariant(static_cast<int>(Qt::AlignRight | Qt::AlignVCenter));
            }
            return {};
        }

    } // namespace

    QRegularExpression filtroMultiPalavraRegex(const QString& texto) {
        const QStringList palavras = normalizarTexto(texto).simplified().split(QLatin1Char(' '), Qt::SkipEmptyParts);
        if (palavras.isEmpty()) {
            return QRegularExpression();
        }
        QString padrao = QStringLiteral("^");
        for (const QString& p : palavras) {
            padrao += QStringLiteral("(?=.*%1)").arg(QRegularExpression::escape(p));
        }
        return QRegularExpression(padrao, QRegularExpression::CaseInsensitiveOption);
    }

    ModeloListaTabelas::ModeloListaTabelas(QObject* pai) : QAbstractTableModel(pai) {
        connect(&Idioma::instancia(), &Idioma::mudou, this, [this] {
            emit headerDataChanged(Qt::Horizontal, 0, TotalColunas - 1);
            if (!entradas_.isEmpty()) { // the thousands separator of the counts
                emit dataChanged(index(0, ColunaLinhas), index(rowCount() - 1, ColunaLinhas), {Qt::DisplayRole});
            }
        });
    }

    void ModeloListaTabelas::definirEntradas(QList<EntradaCatalogo> entradas) {
        beginResetModel();
        entradas_ = std::move(entradas);
        indicePorNome_.clear();
        indicePorNome_.reserve(entradas_.size());
        for (int i = 0; i < static_cast<int>(entradas_.size()); ++i) {
            indicePorNome_.insert(entradas_.at(i).nome, i);
        }
        endResetModel();
    }

    void ModeloListaTabelas::limpar() {
        beginResetModel();
        entradas_.clear();
        indicePorNome_.clear();
        endResetModel();
    }

    bool ModeloListaTabelas::atualizarContagem(const QString& nome, bool ok, qint64 linhas,
                                               const QString& erro) {
        const auto it = indicePorNome_.constFind(nome);
        if (it == indicePorNome_.cend()) {
            return false;
        }
        const int row = it.value();
        EntradaCatalogo& item = entradas_[row];
        if (ok) {
            item.estado = EstadoContagem::Pronta;
            item.linhas = linhas;
            item.erroContagem.clear();
        } else {
            item.estado = EstadoContagem::Erro;
            item.linhas = 0;
            item.erroContagem = erro;
        }
        const QModelIndex idx = index(row, ColunaLinhas);
        emit dataChanged(idx, idx,
                         {Qt::DisplayRole, Qt::ToolTipRole, OrdenacaoRole, EstadoContagemRole});
        return true;
    }

    void ModeloListaTabelas::alternarFavorita(const QString& nome) {
        if (!favoritas_.remove(nome)) {
            favoritas_.insert(nome);
        }
        const auto it = indicePorNome_.constFind(nome);
        if (it != indicePorNome_.cend()) {
            const QModelIndex idx = index(*it, ColunaNome);
            emit dataChanged(idx, idx, {Qt::DisplayRole, FavoritaRole});
        }
    }

    bool OrdemDasTabelas::lessThan(const QModelIndex& a, const QModelIndex& b) const {
        const bool favorita = a.data(ModeloListaTabelas::FavoritaRole).toBool();
        if (favorita != b.data(ModeloListaTabelas::FavoritaRole).toBool()) {
            return favorita == (sortOrder() == Qt::AscendingOrder);
        }
        return QSortFilterProxyModel::lessThan(a, b);
    }

    const QList<EntradaCatalogo>& ModeloListaTabelas::entradas() const {
        return entradas_;
    }

    QStringList ModeloListaTabelas::nomes() const {
        QStringList todos;
        todos.reserve(entradas_.size());
        for (const EntradaCatalogo& entrada : entradas_) {
            todos.append(entrada.nome);
        }
        return todos;
    }

    const EntradaCatalogo* ModeloListaTabelas::entradaPorNome(const QString& nome) const {
        const auto it = indicePorNome_.constFind(nome);
        if (it == indicePorNome_.cend()) {
            return nullptr;
        }
        return &entradas_.at(it.value());
    }

    int ModeloListaTabelas::rowCount(const QModelIndex& parent) const {
        if (parent.isValid()) {
            return 0;
        }
        return static_cast<int>(entradas_.size());
    }

    int ModeloListaTabelas::columnCount(const QModelIndex& parent) const {
        if (parent.isValid()) {
            return 0;
        }
        return TotalColunas;
    }

    QVariant ModeloListaTabelas::data(const QModelIndex& index, int role) const {
        if (!checkIndex(index, CheckIndexOption::IndexIsValid)) {
            return {};
        }
        const int r = index.row();
        const int c = index.column();
        if (r < 0 || r >= static_cast<int>(entradas_.size())) {
            return {};
        }
        const EntradaCatalogo& item = entradas_.at(r);

        if (role == NomeTabelaRole) {
            return item.nome;
        }
        if (role == FiltroRole) {
            return normalizarTexto(item.nome);
        }
        if (role == EhVisaoRole) {
            return item.visao;
        }
        if (role == FavoritaRole) {
            return ehFavorita(item.nome);
        }
        if (role == Qt::DisplayRole && c == ColunaNome && ehFavorita(item.nome)) {
            return QStringLiteral("\u2605 ") + item.nome;
        }
        if (role == EstadoContagemRole) {
            return static_cast<int>(item.estado);
        }

        if (c == ColunaNome) {
            return dadosColunaNome(item, role);
        }
        if (c == ColunaLinhas) {
            return dadosColunaLinhas(item, role);
        }
        return {};
    }

    QVariant ModeloListaTabelas::headerData(int section, Qt::Orientation orientation,
                                            int role) const {
        if (orientation != Qt::Horizontal || section < 0 || section >= TotalColunas) {
            return {};
        }
        if (role == Qt::DisplayRole) {
            return section == ColunaNome ? t("tables.column_table") : t("tables.column_rows");
        }
        if (role == Qt::TextAlignmentRole) {
            return section == ColunaLinhas
                       ? QVariant(static_cast<int>(Qt::AlignRight | Qt::AlignVCenter))
                       : QVariant(static_cast<int>(Qt::AlignLeft | Qt::AlignVCenter));
        }
        return {};
    }

} // namespace mdb2sql
