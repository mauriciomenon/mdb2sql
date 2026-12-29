#include "infra/GravadorSqlite.h"

#include "dominio/Formatacao.h"
#include "infra/ClausulasSql.h"

#include <QRegularExpression>
#include <QSet>
#include <QSqlError>
#include <QStringList>
#include <QUuid>

#include <algorithm>
#include <cmath>
#include <limits>

namespace mdb2sql {

    namespace {

        constexpr int kMaxDigitosDecimal = 38;
        constexpr int kMaxDigitosInteiro64 = 18;
        constexpr int kDigitosExatosReal = 15; // what SQLite preserves when a NUMERIC column stores text as REAL
        const QString kTipoTexto = QStringLiteral("TEXT");
        // Unique per run: the source may have a table with any fixed name.
        const QString kTabelaTroca =
            QStringLiteral("mdb2sql_troca_") + QUuid::createUuid().toString(QUuid::Id128);

        int digitosSignificativos(const QString& numero) {
            QString digitos;
            for (const QChar ch : numero) {
                if (ch.isDigit()) {
                    digitos.append(ch);
                } else if (ch == QLatin1Char('e') || ch == QLatin1Char('E')) {
                    break;
                }
            }
            qsizetype inicio = 0;
            while (inicio < digitos.size() && digitos.at(inicio) == QLatin1Char('0')) {
                ++inicio;
            }
            qsizetype fim = digitos.size();
            while (fim > inicio && digitos.at(fim - 1) == QLatin1Char('0')) {
                --fim;
            }
            return static_cast<int>(fim - inicio);
        }

        // Both beyond the limit: is `novo` the one to show?
        bool maisLonge(const QString& novo, const QString& atual) {
            const bool negativo = novo.startsWith(QLatin1Char('-'));
            if (negativo != atual.startsWith(QLatin1Char('-'))) {
                return !negativo;
            }
            return novo.size() != atual.size() ? novo.size() > atual.size() : novo > atual;
        }

    } // namespace

    QString tipoDecimalSqlite(int precisao, int escala) {
        const int p = std::min(precisao > 0 ? precisao : kMaxDigitosInteiro64, kMaxDigitosDecimal);
        const int s = std::clamp(escala, 0, p);
        return (s == 0 && p <= kMaxDigitosInteiro64) ? QStringLiteral("INTEGER")
                                                     : QStringLiteral("DECIMAL(%1,%2)").arg(p).arg(s);
    }

    bool ehTipoInteiroSqlite(const QString& tipo) {
        static const QSet<QString> tipos = {
            QStringLiteral("TINYINT"), QStringLiteral("SMALLINT"),  QStringLiteral("INTEGER"),
            QStringLiteral("INT"),     QStringLiteral("BIGINT"),    QStringLiteral("UTINYINT"),
            QStringLiteral("UINTEGER"), QStringLiteral("USMALLINT"),
        };
        return tipos.contains(tipo);
    }

    bool ehTipoRealSqlite(const QString& tipo) {
        return tipo == QLatin1StringView("REAL") || tipo == QLatin1StringView("FLOAT") ||
               tipo == QLatin1StringView("DOUBLE");
    }

    bool ehTipoBooleanoSqlite(const QString& tipo) {
        const QString t = tipo.trimmed().toUpper();
        return t == QLatin1StringView("BOOLEAN") || t == QLatin1StringView("BOOL");
    }

    namespace {

        // MEDIUMINT, INT UNSIGNED, FLOAT8, NUMERIC...: the affinity SQLite gives them.
        QString afinidadeNumerica(const QString& tipo) {
            if (tipo.contains(QLatin1StringView("INT"))) {
                return QStringLiteral("INTEGER");
            }
            const bool real = tipo.contains(QLatin1StringView("REAL")) || tipo.contains(QLatin1StringView("FLOA")) ||
                              tipo.contains(QLatin1StringView("DOUB"));
            return real ? QStringLiteral("DOUBLE") : QStringLiteral("NUMERIC");
        }

        // The types that keep their name in the new file.
        bool ficaComoEsta(const QString& tipo) {
            static const QSet<QString> outros = {QStringLiteral("BLOB"), QStringLiteral("DATE"), QStringLiteral("TIME")};
            return ehTipoInteiroSqlite(tipo) || ehTipoRealSqlite(tipo) || ehTipoBooleanoSqlite(tipo) || outros.contains(tipo) ||
                   casasDecimais(tipo) >= 0;
        }

    } // namespace

    QString tipoSqliteDeclarado(const QString& tipoMotor) {
        // Beyond 64 bits: EscolhaInteiro.
        static const QSet<QString> largos = {QStringLiteral("HUGEINT"), QStringLiteral("UHUGEINT"), QStringLiteral("UBIGINT")};
        const QString t = tipoMotor.trimmed().toUpper();
        if (t.isEmpty() || ficaComoEsta(t)) {
            return t;
        }
        if (t.startsWith(QLatin1StringView("TIMESTAMP")) || t == QLatin1StringView("DATETIME")) {
            return QStringLiteral("DATETIME");
        }
        if (largos.contains(t)) {
            return QStringLiteral("BIGINT");
        }
        return ehTipoNumerico(t) ? afinidadeNumerica(t) : kTipoTexto;
    }

    GravadorSqlite::GravadorSqlite(QSqlDatabase db, QString tabela, QList<ColunaGravada> colunas,
                                   InteirosLargos* inteiros)
        : db_(std::move(db)),
          tabela_(std::move(tabela)),
          colunas_(std::move(colunas)),
          insercao_(db_),
          inteiros_(inteiros),
          registroDaColuna_(colunas_.size(), -1) {
        for (const ColunaGravada& c : colunas_) {
            escalas_.append(casasDecimais(c.tipo));
            inteiras_.append(ehTipoInteiroSqlite(c.tipo));
        }
    }

    bool GravadorSqlite::executar(const QString& sql) {
        QSqlQuery q(db_);
        if (!q.exec(sql)) {
            erro_ = QStringLiteral("%1: %2").arg(tabela_, textoDoErro(q.lastError()));
            return false;
        }
        return true;
    }

    bool GravadorSqlite::criarTabela() {
        QStringList defs;
        for (const ColunaGravada& c : colunas_) {
            defs.append(QStringLiteral("%1 %2").arg(citarIdentificadorSql(c.nome), c.tipo).trimmed());
        }
        return executar(QStringLiteral("CREATE TABLE %1 (%2)")
                            .arg(citarIdentificadorSql(tabela_), defs.join(QStringLiteral(", "))));
    }

    bool GravadorSqlite::criar() {
        return criarTabela() && prepararInsercao();
    }

    bool GravadorSqlite::prepararInsercao() {
        insercao_ = QSqlQuery(db_);
        const QStringList marcadores(colunas_.size(), QStringLiteral("?"));
        if (!insercao_.prepare(QStringLiteral("INSERT INTO %1 VALUES (%2)")
                                   .arg(citarIdentificadorSql(tabela_),
                                        marcadores.join(QStringLiteral(", "))))) {
            erro_ = QStringLiteral("%1: %2").arg(tabela_, textoDoErro(insercao_.lastError()));
            return false;
        }
        return true;
    }

    bool GravadorSqlite::trocarColunaParaTexto(qsizetype coluna) {
        QStringList leitura;
        for (qsizetype c = 0; c < colunas_.size(); ++c) {
            const QString nome = citarIdentificadorSql(colunas_.at(c).nome);
            leitura.append(c == coluna ? textoDecimalSqlite(nome, std::max(0, escalas_.at(coluna))) : nome);
        }
        insercao_.clear();
        colunas_[coluna].tipo = kTipoTexto;
        escalas_[coluna] = -1;
        inteiras_[coluna] = false;
        const QString alvo = citarIdentificadorSql(tabela_);
        return executar(QStringLiteral("ALTER TABLE %1 RENAME TO %2").arg(alvo, kTabelaTroca)) &&
               criarTabela() &&
               executar(QStringLiteral("INSERT INTO %1 SELECT %2 FROM %3 ORDER BY rowid")
                          .arg(alvo, leitura.join(QStringLiteral(", ")), kTabelaTroca)) &&
               executar(QStringLiteral("DROP TABLE %1").arg(kTabelaTroca)) && prepararInsercao();
    }

    bool GravadorSqlite::foraDe64Bits(qsizetype coluna, const QVariant& valor) const {
        if (!inteiras_.at(coluna)) {
            return false;
        }
        if (valor.typeId() == QMetaType::ULongLong) {
            return valor.toULongLong() > static_cast<qulonglong>((std::numeric_limits<qlonglong>::max)());
        }
        if (valor.typeId() != QMetaType::QString) {
            return false; // the common case: every other type fits
        }
        static const QRegularExpression reInteiro(QStringLiteral(R"(^-?\d+$)"));
        const QString texto = valor.toString();
        bool cabe = false;
        (void)texto.toLongLong(&cabe);
        return !cabe && reInteiro.match(texto).hasMatch();
    }

    bool GravadorSqlite::tratarInteiroLargo(qsizetype coluna, const QString& valor) {
        if (!inteiros_ || inteiros_->escolha == EscolhaInteiro::Texto) {
            return trocarColunaParaTexto(coluna);
        }
        if (inteiros_->escolha == EscolhaInteiro::Perguntar) {
            parado_ = true;
            qsizetype& registro = registroDaColuna_[coluna];
            if (registro < 0) {
                registro = inteiros_->colunas.size();
                inteiros_->colunas.append({tabela_, colunas_.at(coluna).nome, 0, valor});
            }
            InteiroLargo& largo = inteiros_->colunas[registro];
            ++largo.quantos;
            if (maisLonge(valor, largo.valor)) {
                largo.valor = valor;
            }
        }
        return true;
    }

    bool GravadorSqlite::perderiaDigitos(qsizetype coluna, const QVariant& valor) const {
        return escalas_.at(coluna) >= 0 && valor.typeId() == QMetaType::QString &&
               digitosSignificativos(valor.toString()) > kDigitosExatosReal;
    }

    QVariant GravadorSqlite::valorParaGravar(qsizetype coluna, const QVariant& v) const {
        if (foraDe64Bits(coluna, v)) {
            return limiteInt64(v.toString()); // the user chose the largest value
        }
        if (v.typeId() == QMetaType::ULongLong &&
            v.toULongLong() > static_cast<qulonglong>((std::numeric_limits<qlonglong>::max)())) {
            return QString::number(v.toULongLong()); // SQLite integers are signed 64-bit
        }
        if (v.typeId() == QMetaType::Double && std::isnan(v.toDouble())) {
            return QStringLiteral("nan"); // SQLite would store NULL
        }
        return v;
    }

    bool GravadorSqlite::inserir(const QVariantList& linha) {
        for (qsizetype c = 0; c < colunas_.size(); ++c) {
            const QVariant& v = linha.value(c);
            if ((foraDe64Bits(c, v) && !tratarInteiroLargo(c, v.toString())) ||
                (!parado_ && perderiaDigitos(c, v) && !trocarColunaParaTexto(c))) {
                return false;
            }
        }
        if (parado_) {
            return true;
        }
        for (qsizetype c = 0; c < colunas_.size(); ++c) {
            insercao_.bindValue(static_cast<int>(c), valorParaGravar(c, linha.value(c)));
        }
        if (!insercao_.exec()) {
            erro_ = QStringLiteral("%1: %2").arg(tabela_, textoDoErro(insercao_.lastError()));
            return false;
        }
        return true;
    }

} // namespace mdb2sql
