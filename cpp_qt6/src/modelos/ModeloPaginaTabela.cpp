#include "modelos/ModeloPaginaTabela.h"

#include "dominio/Formatacao.h"
#include "dominio/Idioma.h"

#include <QByteArray>

namespace mdb2sql {

    namespace {

        constexpr qsizetype limiteExibicao = 400;
        constexpr qsizetype limiteTooltip = 400;

        bool ehValorNulo(const QVariant& v) {
            return !v.isValid() || v.isNull();
        }

        QString formatarValor(const QVariant& v) {
            if (ehValorNulo(v)) {
                return {};
            }
            if (v.typeId() == QMetaType::QByteArray) {
                return textoDeBytes(v.toByteArray());
            }
            return formatarEscalar(v);
        }

        QString truncarTexto(const QString& texto, qsizetype limite) {
            if (texto.size() <= limite) {
                return texto;
            }
            return texto.left(limite) + QStringLiteral("...");
        }

        QString escaparCampoTsv(const QString& texto) {
            if (!texto.contains(QLatin1Char('\t')) && !texto.contains(QLatin1Char('\n')) &&
                !texto.contains(QLatin1Char('\r')) && !texto.contains(QLatin1Char('"'))) {
                return texto;
            }
            QString escaped = texto;
            escaped.replace(QLatin1Char('"'), QStringLiteral("\"\""));
            return QStringLiteral("\"%1\"").arg(escaped);
        }

    } // namespace

    ModeloPaginaTabela::ModeloPaginaTabela(QObject* pai) : QAbstractTableModel(pai) {}

    void ModeloPaginaTabela::definirColunaMarcaHabilitada(bool habilitada) {
        if (colunaMarcaHabilitada_ == habilitada) {
            return;
        }
        beginResetModel();
        colunaMarcaHabilitada_ = habilitada;
        endResetModel();
    }

    bool ModeloPaginaTabela::colunaMarcaHabilitada() const {
        return colunaMarcaHabilitada_;
    }

    void ModeloPaginaTabela::definirMarcas(QSet<qint64> marcas) {
        marcas_ = std::move(marcas);
        if (colunaMarcaHabilitada_ && rowCount() > 0) {
            emit dataChanged(index(0, 0), index(rowCount() - 1, 0), {Qt::CheckStateRole});
        }
    }

    const QSet<qint64>& ModeloPaginaTabela::marcas() const {
        return marcas_;
    }

    qint64 ModeloPaginaTabela::chaveLinha(int linha) const {
        if (linha >= 0 && linha < static_cast<int>(pagina_.chavesLinhas.size())) {
            return pagina_.chavesLinhas.at(linha);
        }
        return pagina_.deslocamento + linha + 1;
    }

    bool ModeloPaginaTabela::alternarMarcaLinha(int linha) {
        if (linha < 0 || linha >= rowCount()) {
            return false;
        }
        const qint64 chave = chaveLinha(linha);
        const bool novoEstado = !marcas_.contains(chave);
        if (novoEstado) {
            marcas_.insert(chave);
        } else {
            marcas_.remove(chave);
        }
        if (colunaMarcaHabilitada_ && columnCount() > 0) {
            const QModelIndex idx = index(linha, 0);
            emit dataChanged(idx, idx, {Qt::CheckStateRole});
        }
        emit marcasAlteradas();
        return novoEstado;
    }

    void ModeloPaginaTabela::definirPagina(PaginaDados pagina) {
        beginResetModel();
        pagina_ = std::move(pagina);
        endResetModel();
    }

    void ModeloPaginaTabela::limpar() {
        beginResetModel();
        pagina_ = PaginaDados{};
        endResetModel();
    }

    void ModeloPaginaTabela::definirTextoNulo(const QString& texto) {
        if (textoNulo_ != texto) {
            textoNulo_ = texto;
            if (rowCount() > 0) {
                emit dataChanged(index(0, 0), index(rowCount() - 1, columnCount() - 1), {Qt::DisplayRole});
            }
        }
    }

    const PaginaDados& ModeloPaginaTabela::pagina() const {
        return pagina_;
    }

    QString ModeloPaginaTabela::textoCelulaBruto(int linha, int colunaDados) const {
        if (linha < 0 || linha >= static_cast<int>(pagina_.linhas.size())) {
            return {};
        }
        const QVariantList& row = pagina_.linhas.at(linha);
        if (colunaDados < 0 || colunaDados >= static_cast<int>(row.size())) {
            return {};
        }
        return formatarValor(row.at(colunaDados));
    }

    QString ModeloPaginaTabela::cabecalhoComoTsv() const {
        QStringList cabecalho;
        cabecalho.reserve(pagina_.colunas.size());
        for (const QString& col : pagina_.colunas) {
            cabecalho.append(escaparCampoTsv(col));
        }
        return cabecalho.join(QLatin1Char('\t'));
    }

    QString ModeloPaginaTabela::linhaComoTsv(int linha) const {
        if (linha < 0 || linha >= static_cast<int>(pagina_.linhas.size())) {
            return {};
        }
        const QVariantList& row = pagina_.linhas.at(linha);
        QStringList campos;
        campos.reserve(row.size());
        for (const QVariant& v : row) {
            campos.append(escaparCampoTsv(formatarValor(v)));
        }
        return campos.join(QLatin1Char('\t'));
    }

    QString ModeloPaginaTabela::paginaComoTsv(bool incluirCabecalho) const {
        if (pagina_.colunas.isEmpty()) {
            return {};
        }
        QStringList linhasOut;
        linhasOut.reserve(pagina_.linhas.size() + (incluirCabecalho ? 1 : 0));
        if (incluirCabecalho) {
            linhasOut.append(cabecalhoComoTsv());
        }
        for (int r = 0; r < static_cast<int>(pagina_.linhas.size()); ++r) {
            linhasOut.append(linhaComoTsv(r));
        }
        return linhasOut.join(QLatin1Char('\n'));
    }

    int ModeloPaginaTabela::rowCount(const QModelIndex& parent) const {
        if (parent.isValid()) {
            return 0;
        }
        return static_cast<int>(pagina_.linhas.size());
    }

    int ModeloPaginaTabela::columnCount(const QModelIndex& parent) const {
        if (parent.isValid() || pagina_.colunas.isEmpty()) {
            return 0;
        }
        const int base = static_cast<int>(pagina_.colunas.size());
        return colunaMarcaHabilitada_ ? (base + 1) : base;
    }

    Qt::ItemFlags ModeloPaginaTabela::flags(const QModelIndex& index) const {
        if (!checkIndex(index, CheckIndexOption::IndexIsValid)) {
            return Qt::NoItemFlags;
        }
        Qt::ItemFlags f = QAbstractTableModel::flags(index);
        if (colunaMarcaHabilitada_ && index.column() == 0) {
            f |= Qt::ItemIsUserCheckable;
        }
        return f;
    }

    QVariant ModeloPaginaTabela::data(const QModelIndex& index, int role) const {
        if (!checkIndex(index, CheckIndexOption::IndexIsValid)) {
            return {};
        }
        const int r = index.row();
        if (r < 0 || r >= static_cast<int>(pagina_.linhas.size())) {
            return {};
        }
        if (role == ChaveLinhaRole) {
            return chaveLinha(r);
        }
        if (colunaMarcaHabilitada_ && index.column() == 0) {
            if (role == Qt::CheckStateRole) {
                return marcas_.contains(chaveLinha(r)) ? Qt::Checked : Qt::Unchecked;
            }
            if (role == Qt::TextAlignmentRole) {
                return QVariant(static_cast<int>(Qt::AlignCenter));
            }
            return {};
        }

        const int c = colunaMarcaHabilitada_ ? (index.column() - 1) : index.column();
        const QVariantList& row = pagina_.linhas.at(r);
        if (c < 0 || c >= static_cast<int>(row.size())) {
            return {};
        }
        const QVariant& valor = row.at(c);

        if (role == Qt::DisplayRole) {
            return ehValorNulo(valor) ? textoNulo_ : truncarTexto(formatarValor(valor), limiteExibicao);
        }
        if (role == Qt::ToolTipRole) {
            const QString texto = formatarValor(valor);
            if (texto.isEmpty()) {
                return {};
            }
            return truncarTexto(texto, limiteTooltip);
        }
        if (role == Qt::TextAlignmentRole) {
            const bool num = (c < static_cast<int>(pagina_.ehNumerica.size()) &&
                              pagina_.ehNumerica.at(c));
            return num ? QVariant(static_cast<int>(Qt::AlignRight | Qt::AlignVCenter))
                       : QVariant(static_cast<int>(Qt::AlignLeft | Qt::AlignVCenter));
        }
        if (role == ValorBrutoRole) {
            return valor;
        }
        if (role == EhNuloRole) {
            return ehValorNulo(valor);
        }
        return {};
    }

    bool ModeloPaginaTabela::setData(const QModelIndex& index, const QVariant& value, int role) {
        if (!colunaMarcaHabilitada_ || role != Qt::CheckStateRole ||
            !checkIndex(index, CheckIndexOption::IndexIsValid) || index.column() != 0) {
            return false;
        }
        const qint64 chave = chaveLinha(index.row());
        bool marcado = false;
        if (value.metaType() == QMetaType::fromType<Qt::CheckState>()) {
            marcado = (value.value<Qt::CheckState>() == Qt::Checked);
        } else if (value.metaType() == QMetaType::fromType<bool>()) {
            marcado = value.toBool();
        } else {
            marcado = (value.toInt() == Qt::Checked);
        }
        if (marcas_.contains(chave) == marcado) {
            return true;
        }
        if (marcado) {
            marcas_.insert(chave);
        } else {
            marcas_.remove(chave);
        }
        emit dataChanged(index, index, {Qt::CheckStateRole});
        emit marcasAlteradas();
        return true;
    }

    QVariant ModeloPaginaTabela::headerData(int section, Qt::Orientation orientation,
                                            int role) const {
        if (section < 0) {
            return {};
        }
        if (orientation == Qt::Horizontal) {
            if (colunaMarcaHabilitada_) {
                if (section == 0) {
                    if (role == Qt::ToolTipRole) {
                        return t("mark.tip");
                    }
                    return {};
                }
                --section;
            }
            if (section < 0 || section >= static_cast<int>(pagina_.colunas.size())) {
                return {};
            }
            if (role == Qt::DisplayRole || role == Qt::ToolTipRole) {
                return pagina_.colunas.at(section);
            }
            if (role == Qt::TextAlignmentRole) {
                return QVariant(static_cast<int>(Qt::AlignLeft | Qt::AlignVCenter));
            }
            return {};
        }
        if (section >= static_cast<int>(pagina_.linhas.size())) {
            return {};
        }
        if (role == Qt::DisplayRole) {
            return QString::number(pagina_.deslocamento + section + 1);
        }
        if (role == Qt::TextAlignmentRole) {
            return QVariant(static_cast<int>(Qt::AlignLeft | Qt::AlignVCenter));
        }
        return {};
    }

} // namespace mdb2sql
