#include "infra/CatalogoSqlite.h"

#include "dominio/Idioma.h"
#include "infra/ClausulasSql.h"
#include "infra/Exportador.h"
#include "infra/GravadorSqlite.h"
#include "infra/LinhasMarcadas.h"

#include <QAtomicInt>
#include <QFileInfo>
#include <QHash>
#include <QLocale>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlField>
#include <QSqlQuery>
#include <QSqlRecord>

#include <algorithm>
#include <cmath>
#include <utility>

namespace mdb2sql {

    namespace {

        QAtomicInt contadorConexoes;

        void preencherNomesColunas(const QSqlQuery& query, QStringList* colunasOut) {
            if (!colunasOut) {
                return;
            }
            colunasOut->clear();
            const QSqlRecord rec = query.record();
            colunasOut->reserve(rec.count());
            for (int i = 0; i < rec.count(); ++i) {
                colunasOut->append(rec.fieldName(i));
            }
        }

        // 1.5 in a DECIMAL(10,2) is 1.50; a value with more digits than the type declares stays as it is.
        QVariant comCasas(const QVariant& v, int casas) {
            QString texto = v.toString();
            if (v.typeId() == QMetaType::Double) {
                const double d = v.toDouble();
                if (!std::isfinite(d)) {
                    return v;
                }
                texto = QString::number(d == 0.0 ? 0.0 : d, 'f', QLocale::FloatingPointShortest);
            }
            const qsizetype ponto = texto.indexOf(QLatin1Char('.'));
            const qsizetype faltam = casas - (ponto < 0 ? 0 : texto.size() - ponto - 1);
            if (faltam < 0) {
                return v;
            }
            return texto + (ponto < 0 ? QStringLiteral(".") : QString()) + QString(faltam, QLatin1Char('0'));
        }

        // What the declared type of a column says beyond what SQLite stores in it.
        struct ColunaLida {
            explicit ColunaLida(const ColunaEsquema& c)
                : nome(c.nome), tipo(c.tipo), numerica(c.ehNumerica), booleana(ehTipoBooleanoSqlite(c.tipo)),
                  casas(casasDecimais(c.tipo)) {}

            // BOOLEAN stores 0 and 1: true and false.
            [[nodiscard]] QVariant valor(const QVariant& v) const {
                if (v.typeId() == QMetaType::QByteArray && v.toByteArray().isNull()) {
                    return QByteArray(""); // X'': the driver gives a null one, that a filter or an export would write as NULL
                }
                const bool inteiro = v.typeId() == QMetaType::LongLong || v.typeId() == QMetaType::Int;
                if (booleana && inteiro && (v.toLongLong() == 0 || v.toLongLong() == 1)) {
                    return v.toBool();
                }
                return casas > 0 && (inteiro || v.typeId() == QMetaType::Double) ? comCasas(v, casas) : v;
            }

            QString nome;
            QString tipo;
            bool numerica;
            bool booleana;
            int casas;
        };

        // The columns of a SELECT *, by their place in the table: the driver takes the quotes out of their names, and the row
        // number that may come after them may have the name of one.
        QList<ColunaLida> colunasDaTabela(const QSqlRecord& rec, const QList<ColunaEsquema>& esquema) {
            QList<ColunaLida> colunas;
            for (int i = 0; i < rec.count(); ++i) {
                ColunaEsquema semTipo;
                semTipo.nome = rec.fieldName(i);
                colunas.append(ColunaLida(esquema.value(i, semTipo)));
            }
            return colunas;
        }

        // Rows with the same sort value, or found through an index, follow the table. `numero`: numeroDaLinha.
        QString comDesempate(const QString& orderSql, const QString& numero) {
            return numero.isEmpty() ? orderSql : (orderSql.isEmpty() ? QStringLiteral(" ORDER BY ") : orderSql + QStringLiteral(", ")) + numero;
        }

        // Runtime errors (overflow, malformed JSON, damaged page) arrive while the rows are read.
        QString erroDeLeitura(const QSqlQuery& query) {
            const QSqlError erro = query.lastError();
            return erro.type() == QSqlError::NoError ? QString() : textoDoErro(erro);
        }

        class CursorSqlite final : public ICursorDados {
        public:
            CursorSqlite(QSqlQuery query, QList<ColunaLida> lidas) : query_(std::move(query)), lidas_(std::move(lidas)) {
                for (const ColunaLida& c : lidas_) {
                    colunas_.append(c.nome);
                    numericas_.append(c.numerica);
                    tipos_.append(c.tipo);
                }
            }

            QStringList colunas() const override { return colunas_; }
            QList<bool> colunasNumericas() const override { return numericas_; }
            QStringList tiposDeclarados() const override { return tipos_; }
            QString erro() const override { return erro_; }

            bool proximo() override {
                if (query_.next()) {
                    return true;
                }
                erro_ = erroDeLeitura(query_);
                return false;
            }

            QVariant valor(int indiceColuna) const override {
                const QVariant v = query_.value(indiceColuna);
                return indiceColuna < lidas_.size() ? lidas_.at(indiceColuna).valor(v) : v;
            }

        private:
            QSqlQuery query_;
            QList<ColunaLida> lidas_;
            QStringList colunas_;
            QList<bool> numericas_;
            QStringList tipos_;
            QString erro_;
        };

    } // namespace

    QString versaoSqlite() {
        const QString conexao = QStringLiteral("mdb2sql_versao_%1").arg(contadorConexoes.fetchAndAddRelaxed(1));
        QString versao;
        {
            QSqlDatabase db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), conexao);
            db.setDatabaseName(QStringLiteral(":memory:"));
            if (db.open()) {
                QSqlQuery q(db);
                if (q.exec(QStringLiteral("SELECT sqlite_version()")) && q.next()) {
                    versao = q.value(0).toString();
                }
            }
        }
        QSqlDatabase::removeDatabase(conexao);
        return versao;
    }

    CatalogoSqlite::CatalogoSqlite() = default;

    CatalogoSqlite::~CatalogoSqlite() {
        fechar();
    }

    bool CatalogoSqlite::abrir(const QString& caminho) {
        erro_.clear();
        const QFileInfo info(caminho);
        if (!info.exists() || !info.isFile()) {
            erro_ = t("status.not_found").arg(caminho);
            return false;
        }
        const QString nome =
            QStringLiteral("mdb2sql_%1").arg(contadorConexoes.fetchAndAddRelaxed(1));
        QSqlDatabase db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), nome);
        db.setDatabaseName(caminho);
        db.setConnectOptions(QStringLiteral("QSQLITE_OPEN_READONLY"));
        if (!db.open()) {
            erro_ = textoDoErro(db.lastError());
            db = QSqlDatabase();
            QSqlDatabase::removeDatabase(nome);
            return false;
        }
        {
            QSqlQuery guard(db);
            QSqlQuery probe(db);
            const bool protegido = guard.exec(QStringLiteral("PRAGMA query_only = ON"));
            if (!protegido || !probe.exec(QStringLiteral("SELECT 1 FROM sqlite_master LIMIT 1"))) {
                erro_ = textoDoErro(protegido ? probe.lastError() : guard.lastError());
                probe.finish();
                guard.finish();
                db.close();
                db = QSqlDatabase();
                QSqlDatabase::removeDatabase(nome);
                return false;
            }
        }
        // Only close the previously active database once the new one is validated.
        fechar();
        conexao_ = nome;
        caminho_ = caminho;
        return true;
    }

    void CatalogoSqlite::fechar() {
        if (conexao_.isEmpty()) {
            return;
        }
        const QString nome = conexao_;
        conexao_.clear();
        caminho_.clear();
        {
            QSqlDatabase db = QSqlDatabase::database(nome, false);
            if (db.isValid()) {
                db.close();
            }
        }
        QSqlDatabase::removeDatabase(nome);
    }

    bool CatalogoSqlite::aberto() const {
        return !conexao_.isEmpty();
    }

    const QString& CatalogoSqlite::caminho() const {
        return caminho_;
    }

    const QString& CatalogoSqlite::erro() const {
        return erro_;
    }

    QString CatalogoSqlite::nomeMotor() const {
        return QStringLiteral("SQLite");
    }

    std::optional<QList<EntradaCatalogo>> CatalogoSqlite::listarEntradas() {
        if (!aberto()) {
            erro_ = t("status.empty");
            return std::nullopt;
        }
        QSqlDatabase db = QSqlDatabase::database(conexao_, false);
        QSqlQuery consulta(db);
        consulta.setForwardOnly(true);
        if (!consulta.exec(QStringLiteral(
                "SELECT name, type FROM sqlite_master WHERE type IN ('table','view') "
                "AND name NOT LIKE 'sqlite~_%' ESCAPE '~'"))) { // without it "_" is any letter: "SQLite Config" went away
            erro_ = textoDoErro(consulta.lastError());
            return std::nullopt;
        }
        QList<EntradaCatalogo> lista;
        while (consulta.next()) {
            EntradaCatalogo item;
            item.nome = consulta.value(0).toString();
            item.visao = (consulta.value(1).toString() == QLatin1StringView("view"));
            item.estado = EstadoContagem::Pendente;
            lista.append(item);
        }
        if (const QString erro = erroDeLeitura(consulta); !erro.isEmpty()) {
            erro_ = erro;
            return std::nullopt;
        }
        ordenarPorNome(lista);
        return lista;
    }

    ResultadoContagem CatalogoSqlite::contarTabela(const QString& nome) {
        ResultadoContagem res;
        if (!aberto()) {
            res.erro = t("status.empty");
            return res;
        }
        QSqlDatabase db = QSqlDatabase::database(conexao_, false);
        QSqlQuery contagem(db);
        contagem.setForwardOnly(true);
        if (!contagem.exec(
                QStringLiteral("SELECT COUNT(*) FROM %1").arg(citarIdentificadorSql(nome))) ||
            !contagem.next()) {
            res.erro = textoDoErro(contagem.lastError());
            return res;
        }
        res.ok = true;
        res.linhas = contagem.value(0).toLongLong();
        return res;
    }

    std::optional<QList<ColunaEsquema>> CatalogoSqlite::esquemaTabela(const QString& nome) {
        if (!aberto()) {
            erro_ = t("status.empty");
            return std::nullopt;
        }
        QSqlDatabase db = QSqlDatabase::database(conexao_, false);
        QSqlQuery consulta(db);
        consulta.setForwardOnly(true);
        consulta.prepare(
            // xinfo: table_info leaves out the generated columns that SELECT * brings; hidden = 1 comes in neither.
            QStringLiteral("SELECT name, type, [notnull], pk FROM pragma_table_xinfo(?) WHERE hidden <> 1"));
        consulta.addBindValue(nome);
        if (!consulta.exec()) {
            erro_ = textoDoErro(consulta.lastError());
            return std::nullopt;
        }
        QList<ColunaEsquema> colunas;
        while (consulta.next()) {
            ColunaEsquema col;
            col.nome = consulta.value(0).toString();
            col.tipo = consulta.value(1).toString();
            col.ehNumerica = ehTipoNumerico(col.tipo);
            col.naoNulo = consulta.value(2).toInt() != 0;
            col.chavePrimaria = consulta.value(3).toInt();
            colunas.append(col);
        }
        if (colunas.isEmpty()) {
            QSqlQuery probe(db);
            if (!probe.exec(QStringLiteral("SELECT * FROM %1 LIMIT 0")
                                .arg(citarIdentificadorSql(nome)))) {
                erro_ = textoDoErro(probe.lastError());
                return std::nullopt;
            }
        }
        return colunas;
    }

    // The columns of a free SQL, each with its type in the table it comes from; an expression has none. The driver only tells
    // the name of a column in the result: SELECT qtd AS ativo is not the column "ativo" when the driver sees another type in it.
    QList<ColunaEsquema> CatalogoSqlite::colunasDaConsulta(const QSqlRecord& rec) {
        struct Origem {
            QSqlRecord colunas;
            QList<ColunaEsquema> esquema;
        };
        QHash<QString, Origem> origens;
        QList<ColunaEsquema> colunas;
        for (int i = 0; i < rec.count(); ++i) {
            const QSqlField campo = rec.field(i);
            const QString tabela = campo.tableName();
            if (!tabela.isEmpty() && !origens.contains(tabela)) {
                QSqlQuery q(QSqlDatabase::database(conexao_, false));
                (void)q.exec(QStringLiteral("SELECT * FROM %1 LIMIT 0").arg(citarIdentificadorSql(tabela)));
                origens.insert(tabela, {q.record(), esquemaTabela(tabela).value_or(QList<ColunaEsquema>{})});
            }
            ColunaEsquema coluna;
            coluna.nome = campo.name();
            if (campo.metaType().id() == QMetaType::Bool) {
                coluna.tipo = QStringLiteral("BOOLEAN"); // the driver knows it also under another name (SELECT ativo AS x)
            }
            const Origem origem = origens.value(tabela);
            const int c = origem.colunas.indexOf(campo.name());
            const bool mesma = c >= 0 && origem.colunas.field(c).metaType() == campo.metaType();
            colunas.append(mesma ? origem.esquema.value(c, coluna) : coluna);
        }
        return colunas;
    }

    std::optional<PaginaDados> CatalogoSqlite::paginaTabela(const ConsultaPagina& req) {
        if (!aberto()) {
            erro_ = t("status.empty");
            return std::nullopt;
        }
        const auto esquema = esquemaTabela(req.tabela);
        if (!esquema) {
            return std::nullopt;
        }

        ClausulasTabela clausulas;
        if (!montarClausulasTabela(req, *esquema, false, clausulas, erro_)) {
            return std::nullopt;
        }

        const QString numero = numeroDaLinha(req.tabela, *esquema);
        std::optional<PaginaDados> marcadas;
        if (!req.marcadas.isEmpty() || req.soMarcadas) {
            marcadas = linhasMarcadas(req.tabela, numero, *esquema, req.marcadas);
            if (!marcadas || req.soMarcadas) {
                return marcadas;
            }
        }

        const int limite = limitarTamanhoPagina(req.limite, kLimitePaginaPadrao);
        const qint64 deslocamento = std::max<qint64>(0, req.deslocamento);
        QSqlDatabase db = QSqlDatabase::database(conexao_, false);

        const ResultadoContagem contagem = contarEncontradas(req);
        if (!contagem.ok) {
            erro_ = contagem.erro;
            return std::nullopt;
        }
        const qint64 totalFiltrado = contagem.linhas;

        QSqlQuery qDados(db);
        qDados.setForwardOnly(true);
        qDados.prepare(
            QStringLiteral("SELECT *%4 FROM %1%2%3 LIMIT ? OFFSET ?")
                .arg(citarIdentificadorSql(req.tabela), clausulas.whereSql, comDesempate(clausulas.orderSql, numero),
                     numero.isEmpty() ? QString() : QStringLiteral(", ") + numero));
        for (const QVariant& p : clausulas.parametros) {
            qDados.addBindValue(p);
        }
        qDados.addBindValue(limite);
        qDados.addBindValue(deslocamento);
        if (!qDados.exec()) {
            erro_ = textoDoErro(qDados.lastError());
            return std::nullopt;
        }

        PaginaDados pagina;
        pagina.tabela = req.tabela;
        pagina.totalFiltrado = totalFiltrado;
        pagina.deslocamento = deslocamento;

        QList<ColunaLida> lidas = colunasDaTabela(qDados.record(), *esquema);
        CursorSqlite linhas(std::move(qDados), std::move(lidas));
        pagina.colunas = linhas.colunas();
        pagina.ehNumerica = linhas.colunasNumericas();
        while (linhas.proximo()) {
            QVariantList linha;
            linha.reserve(pagina.colunas.size());
            for (int i = 0; i < pagina.colunas.size(); ++i) {
                linha.append(linhas.valor(i));
            }
            pagina.linhas.append(std::move(linha));
        }
        if (!linhas.erro().isEmpty()) {
            erro_ = linhas.erro();
            return std::nullopt;
        }
        preencherChaves(pagina, !numero.isEmpty());
        pagina.linhasDaConsulta = pagina.linhas.size();
        if (marcadas) {
            porMarcadasNoTopo(pagina, *marcadas);
        }
        return pagina;
    }

    // The name of the row number in this table; empty in a view, in a WITHOUT ROWID table and when a column took its names.
    QString CatalogoSqlite::numeroDaLinha(const QString& tabela, const QList<ColunaEsquema>& esquema) const {
        QSqlQuery q(QSqlDatabase::database(conexao_, false));
        q.prepare(QStringLiteral("SELECT 1 FROM sqlite_master WHERE type = 'table' AND name = ?"));
        q.addBindValue(tabela);
        if (!q.exec() || !q.next()) {
            return {};
        }
        for (const QString& nome : {QStringLiteral("rowid"), QStringLiteral("_rowid_"), QStringLiteral("oid")}) {
            const bool ocupado = std::ranges::any_of(
                esquema, [&nome](const ColunaEsquema& c) { return c.nome.compare(nome, Qt::CaseInsensitive) == 0; });
            if (!ocupado) {
                return q.exec(QStringLiteral("SELECT %1 FROM %2 LIMIT 0").arg(nome, citarIdentificadorSql(tabela))) ? nome : QString();
            }
        }
        return {};
    }

    std::optional<PaginaDados> CatalogoSqlite::linhasMarcadas(const QString& tabela, const QString& numero,
                                                              const QList<ColunaEsquema>& esquema, const QSet<qint64>& chaves) {
        std::optional<PaginaDados> pagina;
        if (numero.isEmpty()) {
            pagina = marcadasPorConteudo(*this, tabela, chaves, erro_);
        } else {
            QSqlQuery q(QSqlDatabase::database(conexao_, false));
            q.setForwardOnly(true);
            if (!q.exec(QStringLiteral("SELECT *, %1 FROM %2 WHERE %1 IN (%3) ORDER BY %1")
                            .arg(numero, citarIdentificadorSql(tabela), listaDeChaves(chaves)))) {
                erro_ = textoDoErro(q.lastError());
                return std::nullopt;
            }
            QList<ColunaLida> lidas = colunasDaTabela(q.record(), esquema);
            CursorSqlite linhas(std::move(q), std::move(lidas));
            pagina.emplace();
            pagina->tabela = tabela;
            pagina->colunas = linhas.colunas();
            pagina->ehNumerica = linhas.colunasNumericas();
            pagina->tipos = linhas.tiposDeclarados();
            while (linhas.proximo()) {
                QVariantList linha;
                for (int c = 0; c < pagina->colunas.size(); ++c) {
                    linha.append(linhas.valor(c));
                }
                pagina->linhas.append(std::move(linha));
            }
            if (!linhas.erro().isEmpty()) {
                erro_ = linhas.erro();
                return std::nullopt;
            }
            preencherChaves(*pagina, true);
        }
        if (pagina) {
            pagina->linhasDaConsulta = pagina->totalFiltrado = pagina->linhas.size();
        }
        return pagina;
    }

    ResultadoContagem CatalogoSqlite::contarEncontradas(const ConsultaPagina& consulta) {
        ResultadoContagem res;
        const auto esquema = esquemaTabela(consulta.tabela);
        ClausulasTabela clausulas;
        if (!esquema || !montarClausulasTabela(consulta, *esquema, false, clausulas, erro_)) {
            res.erro = erro_;
            return res;
        }
        QSqlQuery q(QSqlDatabase::database(conexao_, false));
        q.setForwardOnly(true);
        q.prepare(QStringLiteral("SELECT COUNT(*) FROM %1%2").arg(citarIdentificadorSql(consulta.tabela), clausulas.whereSql));
        for (const QVariant& p : clausulas.parametros) {
            q.addBindValue(p);
        }
        res.ok = q.exec() && q.next();
        if (res.ok) {
            res.linhas = q.value(0).toLongLong();
        } else {
            res.erro = textoDoErro(q.lastError());
        }
        return res;
    }

    std::optional<PaginaDados> CatalogoSqlite::executarSqlSomenteLeitura(const QString& sql,
                                                                         int limite) {
        if (!aberto()) {
            erro_ = t("status.empty");
            return std::nullopt;
        }
        QString motivo;
        if (!ehConsultaSomenteLeitura(sql, &motivo)) {
            erro_ = motivo;
            return std::nullopt;
        }
        const int maxLinhas = limitarTamanhoPagina(limite, kLimiteLinhasPadrao);
        QSqlDatabase db = QSqlDatabase::database(conexao_, false);
        QSqlQuery consulta(db);
        consulta.setForwardOnly(true);
        if (!consulta.exec(sql)) {
            erro_ = textoDoErro(consulta.lastError());
            return std::nullopt;
        }

        PaginaDados pagina;
        const QSqlRecord rec = consulta.record();
        QList<ColunaLida> tipadas;
        for (const ColunaEsquema& coluna : colunasDaConsulta(rec)) {
            tipadas.append(ColunaLida(coluna));
        }
        QList<bool> tipoDetectado;
        for (int i = 0; i < rec.count(); ++i) {
            pagina.colunas.append(tipadas.at(i).nome);
            pagina.ehNumerica.append(false);
            tipoDetectado.append(false);
        }
        pagina.colunas = nomesUnicosColunas(pagina.colunas);
        int lidas = 0;
        while (consulta.next()) {
            if (lidas >= maxLinhas) {
                pagina.truncado = true;
                break;
            }
            QVariantList linha;
            linha.reserve(rec.count());
            for (int i = 0; i < rec.count(); ++i) {
                const QVariant v = consulta.value(i);
                if (!tipoDetectado.at(i) && v.isValid() && !v.isNull()) {
                    tipoDetectado[i] = true;
                    pagina.ehNumerica[i] = !tipadas.at(i).booleana &&
                                           (v.typeId() == QMetaType::Int || v.typeId() == QMetaType::LongLong ||
                                            v.typeId() == QMetaType::Double || v.typeId() == QMetaType::Float);
                }
                linha.append(tipadas.at(i).valor(v));
            }
            pagina.linhas.append(std::move(linha));
            ++lidas;
        }
        if (const QString erro = erroDeLeitura(consulta); !erro.isEmpty()) {
            erro_ = erro;
            return std::nullopt;
        }
        pagina.totalFiltrado = pagina.linhas.size();
        return pagina;
    }

    std::unique_ptr<ICursorDados>
    CatalogoSqlite::abrirCursorConsulta(const ConsultaPagina& consulta) {
        if (!aberto()) {
            erro_ = t("status.empty");
            return nullptr;
        }
        const auto esquema = esquemaTabela(consulta.tabela);
        if (!esquema) {
            return nullptr;
        }
        if (consulta.soMarcadas) {
            auto marcadas = linhasMarcadas(consulta.tabela, numeroDaLinha(consulta.tabela, *esquema), *esquema, consulta.marcadas);
            return marcadas ? cursorDaPagina(std::move(*marcadas)) : nullptr;
        }
        QSqlQuery query;
        if (!abrirConsultaComEsquema(consulta, *esquema, query, nullptr)) {
            return nullptr;
        }
        QList<ColunaLida> lidas = colunasDaTabela(query.record(), *esquema);
        return std::make_unique<CursorSqlite>(std::move(query), std::move(lidas));
    }

    std::unique_ptr<ICursorDados> CatalogoSqlite::abrirCursorSql(const QString& sql) {
        QSqlQuery query;
        if (!abrirSqlStreaming(sql, query)) {
            return nullptr;
        }
        QList<ColunaLida> lidas;
        for (const ColunaEsquema& coluna : colunasDaConsulta(query.record())) {
            lidas.append(ColunaLida(coluna));
        }
        return std::make_unique<CursorSqlite>(std::move(query), std::move(lidas));
    }

    std::unique_ptr<ICursorDados>
    CatalogoSqlite::abrirCursorVarredura(const QString& tabela, QList<ColunaEsquema>* esquemaOut) {
        QSqlQuery query;
        QList<ColunaEsquema> esq;
        if (!abrirVarreduraTabela(tabela, query, &esq)) {
            return nullptr;
        }
        if (esquemaOut) {
            *esquemaOut = esq;
        }
        QList<ColunaLida> lidas = colunasDaTabela(query.record(), esq);
        return std::make_unique<CursorSqlite>(std::move(query), std::move(lidas));
    }

    bool CatalogoSqlite::salvarComoSqlite(const QString& destino, const TokenCancelamento& token,
                                          QString* erroOut) const {
        if (!aberto()) {
            if (erroOut) {
                *erroOut = t("status.empty");
            }
            return false;
        }
        if (token.cancelado()) {
            if (erroOut) {
                *erroOut = t("error.cancelled");
            }
            return false;
        }
        return salvarCopiaSqlite(caminho_, destino, token, erroOut);
    }

    bool CatalogoSqlite::abrirConsultaComEsquema(const ConsultaPagina& req,
                                                 const QList<ColunaEsquema>& esquema,
                                                 QSqlQuery& outQuery, QStringList* colunasOut) {
        ClausulasTabela clausulas;
        if (!montarClausulasTabela(req, esquema, false, clausulas, erro_)) {
            return false;
        }
        QSqlDatabase db = QSqlDatabase::database(conexao_, false);
        outQuery = QSqlQuery(db);
        outQuery.setForwardOnly(true);
        outQuery.prepare(
            QStringLiteral("SELECT * FROM %1%2%3")
                .arg(citarIdentificadorSql(req.tabela), clausulas.whereSql,
                     comDesempate(clausulas.orderSql, numeroDaLinha(req.tabela, esquema))));
        for (const QVariant& p : clausulas.parametros) {
            outQuery.addBindValue(p);
        }
        if (!outQuery.exec()) {
            erro_ = textoDoErro(outQuery.lastError());
            return false;
        }
        preencherNomesColunas(outQuery, colunasOut);
        return true;
    }

    bool CatalogoSqlite::abrirConsultaStreaming(const ConsultaPagina& req, QSqlQuery& outQuery,
                                                QStringList* colunasOut) {
        if (!aberto()) {
            erro_ = t("status.empty");
            return false;
        }
        const auto esquema = esquemaTabela(req.tabela);
        if (!esquema) {
            return false;
        }
        return abrirConsultaComEsquema(req, *esquema, outQuery, colunasOut);
    }

    bool CatalogoSqlite::abrirSqlStreaming(const QString& sql, QSqlQuery& outQuery,
                                           QStringList* colunasOut) {
        if (!aberto()) {
            erro_ = t("status.empty");
            return false;
        }
        QString motivo;
        if (!ehConsultaSomenteLeitura(sql, &motivo)) {
            erro_ = motivo;
            return false;
        }
        QSqlDatabase db = QSqlDatabase::database(conexao_, false);
        outQuery = QSqlQuery(db);
        outQuery.setForwardOnly(true);
        if (!outQuery.exec(sql)) {
            erro_ = textoDoErro(outQuery.lastError());
            return false;
        }
        preencherNomesColunas(outQuery, colunasOut);
        return true;
    }

    bool CatalogoSqlite::abrirVarreduraTabela(const QString& tabela, QSqlQuery& outQuery,
                                              QList<ColunaEsquema>* esquemaOut) {
        if (!aberto()) {
            erro_ = t("status.empty");
            return false;
        }
        const auto esquema = esquemaTabela(tabela);
        if (!esquema) {
            return false;
        }
        QSqlDatabase db = QSqlDatabase::database(conexao_, false);
        outQuery = QSqlQuery(db);
        outQuery.setForwardOnly(true);
        if (!outQuery.exec(
                QStringLiteral("SELECT * FROM %1").arg(citarIdentificadorSql(tabela)))) {
            erro_ = textoDoErro(outQuery.lastError());
            return false;
        }
        if (esquemaOut) {
            *esquemaOut = *esquema;
        }
        return true;
    }

} // namespace mdb2sql
