#include "modelos/ModeloPaginaTabela.h"

#include <QByteArray>
#include <QLocale>

#include <cmath>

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
                const QByteArray bytes = v.toByteArray();
                return QStringLiteral("<BLOB %1 bytes>").arg(bytes.size());
            }
            if (v.typeId() == QMetaType::Double || v.typeId() == QMetaType::Float) {
                const double d = v.toDouble();
                if (std::isfinite(d) && std::floor(d) == d && std::abs(d) < 1e15) {
                    return QString::number(static_cast<qint64>(d));
                }
                return QString::number(d, 'g', 15);
            }
            return v.toString();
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

    const PaginaDados& ModeloPaginaTabela::pagina() const {
        return pagina_;
    }

    QString ModeloPaginaTabela::textoCelulaBruto(int linha, int coluna) const {
        if (linha < 0 || linha >= static_cast<int>(pagina_.linhas.size())) {
            return {};
        }
        const QVariantList& row = pagina_.linhas.at(linha);
        if (coluna < 0 || coluna >= static_cast<int>(row.size())) {
            return {};
        }
        return formatarValor(row.at(coluna));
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

    int ModeloPaginaTabela::rowCount(const QModelIndex& parent) const {
        if (parent.isValid()) {
            return 0;
        }
        return static_cast<int>(pagina_.linhas.size());
    }

    int ModeloPaginaTabela::columnCount(const QModelIndex& parent) const {
        if (parent.isValid()) {
            return 0;
        }
        return static_cast<int>(pagina_.colunas.size());
    }

    QVariant ModeloPaginaTabela::data(const QModelIndex& index, int role) const {
        if (!checkIndex(index, CheckIndexOption::IndexIsValid)) {
            return {};
        }
        const int r = index.row();
        const int c = index.column();
        if (r < 0 || r >= static_cast<int>(pagina_.linhas.size())) {
            return {};
        }
        const QVariantList& row = pagina_.linhas.at(r);
        if (c < 0 || c >= static_cast<int>(row.size())) {
            return {};
        }
        const QVariant& valor = row.at(c);

        if (role == Qt::DisplayRole) {
            return truncarTexto(formatarValor(valor), limiteExibicao);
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

    QVariant ModeloPaginaTabela::headerData(int section, Qt::Orientation orientation,
                                            int role) const {
        if (section < 0) {
            return {};
        }
        if (orientation == Qt::Horizontal) {
            if (section >= static_cast<int>(pagina_.colunas.size())) {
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
            return QVariant(static_cast<int>(Qt::AlignRight | Qt::AlignVCenter));
        }
        return {};
    }

} // namespace mdb2sql
