#include "modelos/ModeloListaTabelas.h"

#include <QLocale>

namespace mdb2sql {

    namespace {

        QString formatarNumero(qint64 valor) {
            return QLocale(QLocale::Portuguese, QLocale::Brazil).toString(valor);
        }

    } // namespace

    QRegularExpression filtroMultiPalavraRegex(const QString& texto) {
        const QStringList palavras = texto.trimmed().split(QStringLiteral(" "), Qt::SkipEmptyParts);
        if (palavras.isEmpty()) {
            return QRegularExpression();
        }
        QString padrao = QStringLiteral("^");
        for (const QString& p : palavras) {
            padrao += QStringLiteral("(?=.*%1)").arg(QRegularExpression::escape(p));
        }
        return QRegularExpression(padrao, QRegularExpression::CaseInsensitiveOption);
    }

    ModeloListaTabelas::ModeloListaTabelas(QObject* pai) : QAbstractTableModel(pai) {}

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

    const QList<EntradaCatalogo>& ModeloListaTabelas::entradas() const {
        return entradas_;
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
        if (role == EhVisaoRole) {
            return item.visao;
        }
        if (role == EstadoContagemRole) {
            return static_cast<int>(item.estado);
        }

        if (c == ColunaNome) {
            if (role == Qt::DisplayRole || role == OrdenacaoRole) {
                return item.nome;
            }
            if (role == Qt::ToolTipRole) {
                return item.visao ? QStringLiteral("%1 (view)").arg(item.nome) : item.nome;
            }
            if (role == Qt::TextAlignmentRole) {
                return QVariant(static_cast<int>(Qt::AlignLeft | Qt::AlignVCenter));
            }
            return {};
        }

        if (c == ColunaLinhas) {
            if (role == Qt::DisplayRole) {
                switch (item.estado) {
                case EstadoContagem::Pendente:
                    return QStringLiteral("...");
                case EstadoContagem::Pronta:
                    return formatarNumero(item.linhas);
                case EstadoContagem::Erro:
                    return QStringLiteral("!");
                }
            }
            if (role == OrdenacaoRole) {
                if (item.estado == EstadoContagem::Pronta) {
                    return item.linhas;
                }
                return item.estado == EstadoContagem::Pendente ? qint64(-1) : qint64(-2);
            }
            if (role == Qt::ToolTipRole) {
                if (item.estado == EstadoContagem::Erro) {
                    return item.erroContagem;
                }
                return {};
            }
            if (role == Qt::TextAlignmentRole) {
                return QVariant(static_cast<int>(Qt::AlignRight | Qt::AlignVCenter));
            }
        }
        return {};
    }

    QVariant ModeloListaTabelas::headerData(int section, Qt::Orientation orientation,
                                            int role) const {
        if (orientation != Qt::Horizontal || section < 0 || section >= TotalColunas) {
            return {};
        }
        if (role == Qt::DisplayRole) {
            return section == ColunaNome ? QStringLiteral("Tabela") : QStringLiteral("Linhas");
        }
        if (role == Qt::TextAlignmentRole) {
            return section == ColunaLinhas
                       ? QVariant(static_cast<int>(Qt::AlignRight | Qt::AlignVCenter))
                       : QVariant(static_cast<int>(Qt::AlignLeft | Qt::AlignVCenter));
        }
        return {};
    }

} // namespace mdb2sql
