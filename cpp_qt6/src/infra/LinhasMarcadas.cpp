#include "infra/LinhasMarcadas.h"

#include "dominio/Formatacao.h"

#include <QStringList>

#include <algorithm>
#include <utility>

namespace mdb2sql {

    namespace {

        class CursorComPagina final : public ICursorDados {
        public:
            explicit CursorComPagina(PaginaDados pagina) : pagina_(std::move(pagina)), cursor_(pagina_) {}
            [[nodiscard]] QStringList colunas() const override { return cursor_.colunas(); }
            [[nodiscard]] QList<bool> colunasNumericas() const override { return cursor_.colunasNumericas(); }
            [[nodiscard]] QStringList tiposDeclarados() const override { return cursor_.tiposDeclarados(); }
            [[nodiscard]] bool proximo() override { return cursor_.proximo(); }
            [[nodiscard]] QVariant valor(int coluna) const override { return cursor_.valor(coluna); }
            [[nodiscard]] QString erro() const override { return {}; }

        private:
            PaginaDados pagina_;
            CursorPaginaDados cursor_; // reads pagina_: declared after it
        };

    } // namespace

    qint64 chavePorConteudo(const QVariantList& linha) {
        QString texto;
        for (const QVariant& v : linha) {
            texto += v.isNull()                               ? QStringLiteral("\u0001")
                     : v.typeId() == QMetaType::QByteArray ? QString::fromLatin1(v.toByteArray().toHex())
                                                           : formatarEscalar(v);
            texto += QChar(0x1F);
        }
        return static_cast<qint64>(qHash(texto, 0));
    }

    void preencherChaves(PaginaDados& pagina, bool numeroNaUltima) {
        pagina.chavesLinhas.clear();
        pagina.chavesLinhas.reserve(pagina.linhas.size());
        for (QVariantList& linha : pagina.linhas) {
            pagina.chavesLinhas.append(numeroNaUltima ? linha.takeLast().toLongLong() : chavePorConteudo(linha));
        }
        if (numeroNaUltima) {
            pagina.colunas.removeLast();
            pagina.ehNumerica.removeLast();
            if (pagina.tipos.size() > pagina.colunas.size()) {
                pagina.tipos.removeLast();
            }
        }
    }

    void porMarcadasNoTopo(PaginaDados& pagina, const PaginaDados& marcadas) {
        const QSet<qint64> noTopo(marcadas.chavesLinhas.cbegin(), marcadas.chavesLinhas.cend());
        QList<QVariantList> linhas = marcadas.linhas;
        QList<qint64> chaves = marcadas.chavesLinhas;
        for (qsizetype i = 0; i < pagina.linhas.size(); ++i) {
            if (!noTopo.contains(pagina.chavesLinhas.at(i))) {
                linhas.append(std::move(pagina.linhas[i]));
                chaves.append(pagina.chavesLinhas.at(i));
            }
        }
        pagina.linhas = std::move(linhas);
        pagina.chavesLinhas = std::move(chaves);
    }

    std::optional<PaginaDados> marcadasPorConteudo(IMotorBanco& motor, const QString& tabela, const QSet<qint64>& chaves,
                                                   QString& erro) {
        const auto cursor = motor.abrirCursorVarredura(tabela, nullptr);
        if (!cursor) {
            erro = motor.erro();
            return std::nullopt;
        }
        PaginaDados pagina;
        pagina.tabela = tabela;
        pagina.colunas = cursor->colunas();
        pagina.ehNumerica = cursor->colunasNumericas();
        pagina.tipos = cursor->tiposDeclarados();
        while (cursor->proximo()) { // to the end: an equal row may come later
            QVariantList linha;
            for (int c = 0; c < pagina.colunas.size(); ++c) {
                linha.append(cursor->valor(c));
            }
            if (const qint64 chave = chavePorConteudo(linha); chaves.contains(chave)) {
                pagina.linhas.append(std::move(linha));
                pagina.chavesLinhas.append(chave);
            }
        }
        if (!cursor->erro().isEmpty()) {
            erro = cursor->erro();
            return std::nullopt;
        }
        return pagina;
    }

    QString listaDeChaves(const QSet<qint64>& chaves) {
        QStringList textos;
        textos.reserve(chaves.size());
        for (const qint64 chave : chaves) {
            textos.append(QString::number(chave));
        }
        return textos.join(QStringLiteral(", "));
    }

    std::unique_ptr<ICursorDados> cursorDaPagina(PaginaDados pagina) {
        return std::make_unique<CursorComPagina>(std::move(pagina));
    }

} // namespace mdb2sql
