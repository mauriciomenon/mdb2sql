#include "dominio/Arquivos.h"
#include "dominio/ValidadorSql.h"
#include "infra/CatalogoDuckDb.h"
#include "infra/CatalogoSqlite.h"
#include "infra/ClausulasSql.h"
#include "infra/ConversorAccess.h"
#include "infra/ConversorAccessOdbc.h"
#include "infra/DuckDbApi.h"
#include "infra/EscritorXlsx.h"
#include "infra/Exportador.h"
#include "infra/PesquisaTermos.h"
#include "infra/WorkerBanco.h"

#include "AuxiliarTestes.h"

#include <QByteArray>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QSignalSpy>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <QtTest>

#include <cstdint>

using namespace mdb2sql;

namespace {

    uint16_t lerLe16(const QByteArray& b, qsizetype pos) {
        return static_cast<uint16_t>(uint8_t(b.at(pos))) |
               (static_cast<uint16_t>(uint8_t(b.at(pos + 1))) << 8U);
    }

    uint32_t lerLe32(const QByteArray& b, qsizetype pos) {
        return static_cast<uint32_t>(uint8_t(b.at(pos))) |
               (static_cast<uint32_t>(uint8_t(b.at(pos + 1))) << 8U) |
               (static_cast<uint32_t>(uint8_t(b.at(pos + 2))) << 16U) |
               (static_cast<uint32_t>(uint8_t(b.at(pos + 3))) << 24U);
    }

    // Minimal ZIP Central Directory reader (verifies ZIP structure and entry names).
    QHash<QString, QByteArray> descompactarEntradasZip(const QString& caminhoZip) {
        QHash<QString, QByteArray> resultado;
        QFile f(caminhoZip);
        if (!f.open(QIODevice::ReadOnly)) {
            return resultado;
        }
        const QByteArray zip = f.readAll();
        if (zip.size() < 22) {
            return resultado;
        }
        qsizetype eocdPos = -1;
        for (qsizetype p = zip.size() - 22; p >= 0; --p) {
            if (lerLe32(zip, p) == 0x06054B50U) {
                eocdPos = p;
                break;
            }
        }
        if (eocdPos < 0) {
            return resultado;
        }
        const uint16_t totalEntradas = lerLe16(zip, eocdPos + 10);
        auto cdPos = static_cast<qsizetype>(lerLe32(zip, eocdPos + 16));
        for (uint16_t i = 0; i < totalEntradas && cdPos + 46 <= zip.size(); ++i) {
            if (lerLe32(zip, cdPos) != 0x02014B50U) {
                break;
            }
            const uint16_t metodo = lerLe16(zip, cdPos + 10);
            const uint32_t compSize = lerLe32(zip, cdPos + 20);
            const uint16_t nameLen = lerLe16(zip, cdPos + 28);
            const uint16_t extraLen = lerLe16(zip, cdPos + 30);
            const uint16_t commentLen = lerLe16(zip, cdPos + 32);
            const auto localOff = static_cast<qsizetype>(lerLe32(zip, cdPos + 42));
            const QString nome = QString::fromUtf8(zip.mid(cdPos + 46, nameLen));
            cdPos += 46 + nameLen + extraLen + commentLen;

            if (localOff + 30 > zip.size() || lerLe32(zip, localOff) != 0x04034B50U) {
                continue;
            }
            const uint16_t lNameLen = lerLe16(zip, localOff + 26);
            const uint16_t lExtraLen = lerLe16(zip, localOff + 28);
            const qsizetype dataOff = localOff + 30 + lNameLen + lExtraLen;
            const QByteArray payload = zip.mid(dataOff, compSize);

            if (metodo == 0 || metodo == 8) {
                resultado.insert(nome, payload);
            }
        }
        return resultado;
    }

    // `comViewQuebrada`: a view over a dropped table, which stops the export of the whole file.
    bool criarBancoSqliteAmostra(const QString& caminho, bool comViewQuebrada = false) {
        const QString conn = QStringLiteral("fatia3_seed");
        bool ok = false;
        {
            QSqlDatabase db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), conn);
            db.setDatabaseName(caminho);
            if (db.open()) {
                QSqlQuery q(db);
                ok = q.exec(
                    QStringLiteral("CREATE TABLE sensores (id INTEGER, tag TEXT, leitura REAL, "
                                   "descricao_longa TEXT, data_medicao TEXT, payload BLOB)"));
                ok = ok && q.exec(QStringLiteral(
                               "INSERT INTO sensores VALUES "
                               "(1, 'PT-101', 1234.5, 'Transmissor de pressao principal caldeira A', "
                               "'2026-12-24 12:00:00', x'0102FF00AABBCCDD1122334455667788'),"
                               "(2, 'TT-202', 10.0, 'Sensor de temperatura vapor superaquecido B', "
                               "'2026-12-24', x'DEADBEEF'),"
                               "(3, 'FT-303', NULL, 'Medidor de vazao com acento acao e espaco ', "
                               "'1899-12-31', NULL)"));
                ok = ok && q.exec(QStringLiteral(
                               "CREATE TABLE CON (codigo INTEGER, status TEXT)"));
                ok = ok &&
                     q.exec(QStringLiteral("INSERT INTO CON VALUES (10, 'ATIVO'), (20, 'FALHA')"));
                ok = ok && q.exec(QStringLiteral(
                               "CREATE TABLE misto (id INTEGER, valor INTEGER, coord POINT)"));
                ok = ok && q.exec(QStringLiteral(
                               "INSERT INTO misto VALUES (1, 100, '10,20'), (2, 'N/A', '30,40')"));
                if (comViewQuebrada) {
                    ok = ok && q.exec(QStringLiteral("CREATE TABLE tmp_v (id INTEGER)"));
                    ok = ok && q.exec(QStringLiteral("CREATE VIEW V_quebrada AS SELECT * FROM tmp_v"));
                    ok = ok && q.exec(QStringLiteral("DROP TABLE tmp_v"));
                }
                db.close();
            }
        }
        QSqlDatabase::removeDatabase(conn);
        return ok;
    }

} // namespace

class Fatia3Tests : public QObject {
    Q_OBJECT

private slots:
    void regrasNomesAbasEColunasXlsx();
    void datasSeriaisExcel();
    void escritaXlsxMultiplasAbasECancelamento();
    void nomesSegurosEPastaCsvAtomica();
    void cicloCompletoDuckDbSomenteLeituraEPesquisaTermos();
    void duckDbPragmaFiltrosNumericosBlobsETiposMistos();
    void workerAbreDuckDbEExportaFormatos();
    void cancelamentoExportacaoEnfileirada();
    void conexaoOdbcEFallbackAccess();
    void validacaoSqlPrecisaoDuckDbESegurancaExport();
};

void Fatia3Tests::regrasNomesAbasEColunasXlsx() {
    QCOMPARE(letrasColunaExcel(0), QByteArray("A"));
    QCOMPARE(letrasColunaExcel(25), QByteArray("Z"));
    QCOMPARE(letrasColunaExcel(26), QByteArray("AA"));
    QCOMPARE(letrasColunaExcel(701), QByteArray("ZZ"));
    QCOMPARE(letrasColunaExcel(702), QByteArray("AAA"));
    QCOMPARE(letrasColunaExcel(16383), QByteArray("XFD"));

    QSet<QString> usados;
    QCOMPARE(nomeAbaXlsxUnico(QStringLiteral("a/b:c*d?[e]"), 1, usados),
             QStringLiteral("a_b_c_d__e_"));
    QCOMPARE(nomeAbaXlsxUnico(QStringLiteral("A/B:C*D?[E]"), 1, usados),
             QStringLiteral("A_B_C_D__E_~2"));
    QCOMPARE(nomeAbaXlsxUnico(QStringLiteral("History"), 1, usados), QStringLiteral("History~2"));
    QCOMPARE(nomeAbaXlsxUnico(QStringLiteral("'orcamento'"), 1, usados),
             QStringLiteral("orcamento"));

    // Surrogate pair (emoji U+1F600 = 2 UTF-16 code units) at boundary 31 must not split!
    const QString prefixo30(30, QLatin1Char('X'));
    const char32_t cpEmoji = 0x1F600U;
    const QString emoji = QString::fromUcs4(&cpEmoji, 1);
    const QString truncado = nomeAbaXlsxUnico(prefixo30 + emoji, 1, usados);
    QVERIFY(truncado.size() <= kMaxUnidadesNomeAbaXlsx);
    QVERIFY(!truncado.back().isHighSurrogate());
}

void Fatia3Tests::datasSeriaisExcel() {
    // Before 1900-03-01 must stay text (Excel 1900 leap-year bug).
    QVERIFY(!converterDataSerialExcel(QStringLiteral("1900-02-28")).has_value());
    QVERIFY(!converterDataSerialExcel(QStringLiteral("1899-12-31")).has_value());

    const auto mar1 = converterDataSerialExcel(QStringLiteral("1900-03-01"));
    QVERIFY(mar1.has_value());
    QVERIFY(!mar1->temHora);
    QCOMPARE(mar1->serial, 61.0);

    const auto natalMeioDia = converterDataSerialExcel(QStringLiteral("2026-12-24 12:00:00"));
    QVERIFY(natalMeioDia.has_value());
    QVERIFY(natalMeioDia->temHora);
    QVERIFY(std::abs((natalMeioDia->serial - std::floor(natalMeioDia->serial)) - 0.5) < 1e-9);
}

void Fatia3Tests::escritaXlsxMultiplasAbasECancelamento() {
    QTemporaryDir tmp;
    QVERIFY(tmp.isValid());
    const QString caminhoSqlite = tmp.filePath(QStringLiteral("origem.sqlite"));
    QVERIFY(criarBancoSqliteAmostra(caminhoSqlite));

    CatalogoSqlite cat;
    QVERIFY(cat.abrir(caminhoSqlite));

    const QString destinoXlsx = tmp.filePath(QStringLiteral("saida.xlsx"));
    QString erro;
    QVERIFY2(exportarBancoXlsx(cat, destinoXlsx, {}, {}, &erro), qPrintable(erro));
    QVERIFY(QFileInfo::exists(destinoXlsx));
    QVERIFY(QFileInfo(destinoXlsx).size() > 500);

    const auto entradasZip = descompactarEntradasZip(destinoXlsx);
    QVERIFY(entradasZip.contains(QStringLiteral("[Content_Types].xml")));
    QVERIFY(entradasZip.contains(QStringLiteral("_rels/.rels")));
    QVERIFY(entradasZip.contains(QStringLiteral("xl/workbook.xml")));
    QVERIFY(entradasZip.contains(QStringLiteral("xl/styles.xml")));
    QVERIFY(entradasZip.contains(QStringLiteral("xl/worksheets/sheet1.xml")));
    QVERIFY(entradasZip.contains(QStringLiteral("xl/worksheets/sheet2.xml")));
    QVERIFY(entradasZip.contains(QStringLiteral("xl/worksheets/sheet3.xml")));
    // Three tables, three sheets: no orphan sheet4.xml.
    QVERIFY(!entradasZip.contains(QStringLiteral("xl/worksheets/sheet4.xml")));

    // Large ULongLong (> INT64_MAX), >2^53 LongLong, and emoji sheet name must succeed.
    PaginaDados pagGrandes;
    pagGrandes.colunas = {QStringLiteral("u64"), QStringLiteral("i64_grande"),
                          QStringLiteral("i64_exato")};
    pagGrandes.ehNumerica = {true, true, true};
    pagGrandes.linhas = {{QVariant::fromValue<qulonglong>(18446744073709551615ULL),
                          QVariant::fromValue<qlonglong>(9007199254740993LL),
                          QVariant::fromValue<qlonglong>(42LL)}};
    const char32_t cpEmoji = 0x1F600U;
    const QString abaEmoji = QStringLiteral("Aba_") + QString::fromUcs4(&cpEmoji, 1);
    const QString xlsxGrandes = tmp.filePath(QStringLiteral("grandes.xlsx"));
    QVERIFY2(exportarPaginaXlsx(abaEmoji, pagGrandes, xlsxGrandes, {}, &erro), qPrintable(erro));
    const auto zipGrandes = descompactarEntradasZip(xlsxGrandes);
    QVERIFY(zipGrandes.contains(QStringLiteral("xl/workbook.xml")));
    QVERIFY(zipGrandes.contains(QStringLiteral("xl/worksheets/sheet1.xml")));

    // Cancelled export must not create or overwrite destination file.
    const QString destinoCancelado = tmp.filePath(QStringLiteral("cancelado.xlsx"));
    TokenCancelamento tok = TokenCancelamento::criar();
    tok.cancelar();
    QVERIFY(!exportarBancoXlsx(cat, destinoCancelado, tok, {}, &erro));
    QVERIFY(!QFileInfo::exists(destinoCancelado));

    // A file that was there stays, also when the cancel comes after the last row.
    QFile antigo(destinoCancelado);
    QVERIFY(antigo.open(QIODevice::WriteOnly) && antigo.write("antigo") == 6);
    antigo.close();
    QVERIFY(!exportarBancoXlsx(cat, destinoCancelado, tok, {}, &erro));
    const TokenCancelamento tarde = TokenCancelamento::criar();
    testes::CursorCanceladoNoFim cursor(tarde);
    QVERIFY(!exportarCursorXlsx(QStringLiteral("t"), cursor, destinoCancelado, tarde, &erro));
    QCOMPARE(testes::lerArquivo(destinoCancelado), QByteArray("antigo"));
}

void Fatia3Tests::nomesSegurosEPastaCsvAtomica() {
    const QStringList nomes = nomesArquivosCsv(
        {QStringLiteral("CON"), QStringLiteral("con"), QStringLiteral("a/b:c"),
         QStringLiteral("a?b*c"), QStringLiteral("LPT1.log"), QStringLiteral("   ")});
    QCOMPARE(nomes.at(0), QStringLiteral("_CON.csv"));
    QCOMPARE(nomes.at(1), QStringLiteral("_con (2).csv"));
    QCOMPARE(nomes.at(2), QStringLiteral("a_b_c.csv"));
    QCOMPARE(nomes.at(3), QStringLiteral("a_b_c (2).csv"));
    QCOMPARE(nomes.at(4), QStringLiteral("_LPT1.log.csv"));
    QCOMPARE(nomes.at(5), QStringLiteral("_.csv"));

    QTemporaryDir tmp;
    QVERIFY(tmp.isValid());
    const QString caminhoSqlite = tmp.filePath(QStringLiteral("origem.sqlite"));
    QVERIFY(criarBancoSqliteAmostra(caminhoSqlite));

    CatalogoSqlite cat;
    QVERIFY(cat.abrir(caminhoSqlite));

    const QString pastaCsv = tmp.filePath(QStringLiteral("export_csvs"));
    QString erro;
    QVERIFY2(exportarBancoPastaCsv(cat, pastaCsv, QLatin1Char(','), true, {}, {}, &erro),
             qPrintable(erro));
    QVERIFY(QFileInfo::exists(QDir(pastaCsv).filePath(QStringLiteral("_CON.csv"))));
    QVERIFY(QFileInfo::exists(QDir(pastaCsv).filePath(QStringLiteral("sensores.csv"))));
    // Staging directory must have been cleaned up.
    const QStringList ocultos =
        QDir(pastaCsv).entryList(QDir::Dirs | QDir::Hidden | QDir::NoDotAndDotDot);
    QVERIFY(ocultos.isEmpty());
}

void Fatia3Tests::cicloCompletoDuckDbSomenteLeituraEPesquisaTermos() {
    const DuckDbApi& api = DuckDbApi::instancia();
    QVERIFY2(api.disponivel(), qPrintable(api.erroCarregamento()));

    QTemporaryDir tmp;
    QVERIFY(tmp.isValid());
    const QString caminhoSqlite = tmp.filePath(QStringLiteral("origem.sqlite"));
    QVERIFY(criarBancoSqliteAmostra(caminhoSqlite));

    CatalogoSqlite sqliteCat;
    QVERIFY(sqliteCat.abrir(caminhoSqlite));
    QCOMPARE(detectarFormatoArquivoBanco(caminhoSqlite), FormatoArquivoBanco::Sqlite);

    // 1. Export SQLite -> DuckDB
    const QString caminhoDuck = tmp.filePath(QStringLiteral("convertido.duckdb"));
    QString erro;
    QVERIFY2(exportarBancoDuckDb(sqliteCat, caminhoDuck, {}, {}, &erro), qPrintable(erro));
    QCOMPARE(detectarFormatoArquivoBanco(caminhoDuck), FormatoArquivoBanco::DuckDb);

    // 2. Open DuckDB read-only via CatalogoDuckDb
    CatalogoDuckDb duckCat;
    QVERIFY2(duckCat.abrir(caminhoDuck), qPrintable(duckCat.erro()));
    QCOMPARE(duckCat.nomeMotor(), QStringLiteral("DuckDB"));

    const auto entradas = duckCat.listarEntradas();
    QVERIFY(entradas.has_value());
    QCOMPARE(entradas->size(), 3);

    const ResultadoContagem cnt = duckCat.contarTabela(QStringLiteral("sensores"));
    QVERIFY2(cnt.ok, qPrintable(cnt.erro));
    QCOMPARE(cnt.linhas, 3);

    // Verify non-inlined strings (> 12 bytes), numeric values, and non-inlined BLOBs round-tripped intact.
    ConsultaPagina req;
    req.tabela = QStringLiteral("sensores");
    req.colunaOrdem = QStringLiteral("id");
    const auto pag = duckCat.paginaTabela(req);
    QVERIFY2(pag.has_value(), qPrintable(duckCat.erro()));
    QCOMPARE(pag->linhas.size(), 3);
    QCOMPARE(pag->linhas.at(0).at(1).toString(), QStringLiteral("PT-101"));
    QCOMPARE(pag->linhas.at(0).at(2).toDouble(), 1234.5);
    QCOMPARE(pag->linhas.at(0).at(3).toString(),
             QStringLiteral("Transmissor de pressao principal caldeira A"));
    const QByteArray blobEsperado = QByteArray::fromHex("0102ff00aabbccdd1122334455667788");
    QCOMPARE(pag->linhas.at(0).at(5).typeId(), QMetaType::QByteArray);
    QCOMPARE(pag->linhas.at(0).at(5).toByteArray(), blobEsperado);
    QVERIFY(pag->linhas.at(2).at(2).isNull());
    QVERIFY(pag->linhas.at(2).at(5).isNull());

    // Read-only SQL works; mutating SQL is blocked.
    const auto resSql = duckCat.executarSqlSomenteLeitura(
        QStringLiteral("SELECT tag, leitura FROM sensores WHERE id <= 2 ORDER BY id"), 100);
    QVERIFY2(resSql.has_value(), qPrintable(duckCat.erro()));
    QCOMPARE(resSql->linhas.size(), 2);

    QVERIFY(!duckCat.executarSqlSomenteLeitura(
        QStringLiteral("DELETE FROM sensores"), 100).has_value());
    QVERIFY(!duckCat.executarSqlSomenteLeitura(
        QStringLiteral("ATTACH 'outro.db' AS x"), 100).has_value());

    // Multi-step Advanced Search (accent-insensitive + numeric 1.234,5) works directly on DuckDB!
    EtapaPesquisaTermos e1;
    e1.texto = QStringList{QStringLiteral("1.234,5"), QStringLiteral("TT-202"),
                           QStringLiteral("inexistente")}
                   .join(QLatin1Char(char(0x0A)));
    e1.opcoes.contem = false;
    EtapaPesquisaTermos e2;
    e2.texto = QStringLiteral("caldeira");
    e2.opcoes.contem = true;
    const ResultadoPesquisaTermos resTermos = pesquisarEtapasTermos(duckCat, {e1, e2});
    QVERIFY(resTermos.avisos.isEmpty());
    QCOMPARE(resTermos.tabelas.size(), 1);
    QCOMPARE(resTermos.tabelas.first().pagina.linhas.size(), 1);
    QCOMPARE(resTermos.tabelas.first().pagina.linhas.first().at(1).toString(),
             QStringLiteral("PT-101"));
    QVERIFY(resTermos.naoEncontrados.contains(QStringLiteral("inexistente")));

    // 3. Round-trip DuckDB -> SQLite via salvarComoSqlite (preserves BLOBs)
    const QString voltaSqlite = tmp.filePath(QStringLiteral("volta.sqlite"));
    QVERIFY2(duckCat.salvarComoSqlite(voltaSqlite, {}, &erro), qPrintable(erro));
    CatalogoSqlite checkSqlite;
    QVERIFY(checkSqlite.abrir(voltaSqlite));
    QCOMPARE(checkSqlite.contarTabela(QStringLiteral("sensores")).linhas, 3);
    ConsultaPagina reqCheck;
    reqCheck.tabela = QStringLiteral("sensores");
    reqCheck.colunaOrdem = QStringLiteral("id");
    const auto pagCheck = checkSqlite.paginaTabela(reqCheck);
    QVERIFY(pagCheck.has_value());
    QCOMPARE(pagCheck->linhas.at(0).at(5).typeId(), QMetaType::QByteArray);
    QCOMPARE(pagCheck->linhas.at(0).at(5).toByteArray(), blobEsperado);
}

void Fatia3Tests::duckDbPragmaFiltrosNumericosBlobsETiposMistos() {
    QTemporaryDir tmp;
    QVERIFY(tmp.isValid());
    const QString caminhoSqlite = tmp.filePath(QStringLiteral("origem.sqlite"));
    QVERIFY(criarBancoSqliteAmostra(caminhoSqlite));
    {
        const QString connTmp = QStringLiteral("fatia3_datas_tmp");
        {
            QSqlDatabase db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), connTmp);
            db.setDatabaseName(caminhoSqlite);
            QVERIFY(db.open());
            QSqlQuery q(db);
            QVERIFY(q.exec(QStringLiteral(
                "CREATE TABLE datas (id INTEGER, dt DATETIME, dia DATE, hora TIME, "
                "dt_suja DATETIME)")));
            QVERIFY(q.exec(QStringLiteral(
                "INSERT INTO datas VALUES "
                "(1, '2018-10-06 00:00:00', '2018-10-06', '08:15:30', '2018-10-06 00:00:00'), "
                "(2, NULL, NULL, NULL, 'nao-e-data')")));
            db.close();
        }
        QSqlDatabase::removeDatabase(connTmp);
    }

    CatalogoSqlite sqliteCat;
    QVERIFY(sqliteCat.abrir(caminhoSqlite));
    const QString caminhoDuck = tmp.filePath(QStringLiteral("tipos.duckdb"));
    QString erro;
    QVERIFY2(exportarBancoDuckDb(sqliteCat, caminhoDuck, {}, {}, &erro), qPrintable(erro));

    CatalogoDuckDb duckCat;
    QVERIFY2(duckCat.abrir(caminhoDuck), qPrintable(duckCat.erro()));

    // P0 regression: read-only PRAGMA, DESCRIBE, and EXPLAIN must work on DuckDB.
    const auto pragmaVer = duckCat.executarSqlSomenteLeitura(QStringLiteral("PRAGMA version"), 10);
    QVERIFY2(pragmaVer.has_value(), qPrintable(duckCat.erro()));
    QVERIFY(!pragmaVer->linhas.isEmpty());

    const auto desc = duckCat.executarSqlSomenteLeitura(QStringLiteral("DESCRIBE sensores"), 50);
    QVERIFY2(desc.has_value(), qPrintable(duckCat.erro()));
    QCOMPARE(desc->linhas.size(), 6);

    const auto expl =
        duckCat.executarSqlSomenteLeitura(QStringLiteral("EXPLAIN SELECT 1"), 50);
    QVERIFY2(expl.has_value(), qPrintable(duckCat.erro()));

    // Leading-zero VARCHAR must NOT be misclassified as numeric in SQL tab.
    const auto tiposSql = duckCat.executarSqlSomenteLeitura(
        QStringLiteral("SELECT '00123' AS codigo, 42 AS qtd, CAST(12.50 AS DECIMAL(10,2)) AS preco"),
        10);
    QVERIFY2(tiposSql.has_value(), qPrintable(duckCat.erro()));
    QCOMPARE(tiposSql->ehNumerica, (QList<bool>{false, true, true}));
    QCOMPARE(tiposSql->linhas.at(0).at(0).toString(), QStringLiteral("00123"));
    QCOMPARE(tiposSql->linhas.at(0).at(1).toLongLong(), 42LL);
    QCOMPARE(tiposSql->linhas.at(0).at(2).toDouble(), 12.5);

    // P1 regression: typed value filter on DOUBLE 10.0 must match row 2 ('TT-202').
    ConsultaPagina reqFiltro;
    reqFiltro.tabela = QStringLiteral("sensores");
    FiltroValor fv;
    fv.coluna = QStringLiteral("leitura");
    fv.valor = QVariant(10.0);
    reqFiltro.filtros.append(fv);
    const auto pagFiltro = duckCat.paginaTabela(reqFiltro);
    QVERIFY2(pagFiltro.has_value(), qPrintable(duckCat.erro()));
    QCOMPARE(pagFiltro->linhas.size(), 1);
    QCOMPARE(pagFiltro->linhas.at(0).at(1).toString(), QStringLiteral("TT-202"));

    // P1 regression: mixed SQLite INTEGER column ('N/A') and POINT column never lose data to NULL.
    ConsultaPagina reqMisto;
    reqMisto.tabela = QStringLiteral("misto");
    reqMisto.colunaOrdem = QStringLiteral("id");
    const auto pagMisto = duckCat.paginaTabela(reqMisto);
    QVERIFY2(pagMisto.has_value(), qPrintable(duckCat.erro()));
    QCOMPARE(pagMisto->linhas.size(), 2);
    QCOMPARE(pagMisto->linhas.at(1).at(1).toString(), QStringLiteral("N/A"));
    QCOMPARE(pagMisto->linhas.at(0).at(2).toString(), QStringLiteral("10,20"));

    // Regression: DATETIME/DATE/TIME stay typed in DuckDB; malformed date widens to VARCHAR.
    const auto esqDatas = duckCat.esquemaTabela(QStringLiteral("datas"));
    QVERIFY(esqDatas.has_value());
    QCOMPARE(esqDatas->at(1).tipo, QStringLiteral("TIMESTAMP"));
    QCOMPARE(esqDatas->at(2).tipo, QStringLiteral("DATE"));
    QCOMPARE(esqDatas->at(3).tipo, QStringLiteral("TIME"));
    QCOMPARE(esqDatas->at(4).tipo, QStringLiteral("VARCHAR"));
    ConsultaPagina reqDatas;
    reqDatas.tabela = QStringLiteral("datas");
    reqDatas.colunaOrdem = QStringLiteral("id");
    const auto pagDatas = duckCat.paginaTabela(reqDatas);
    QVERIFY2(pagDatas.has_value(), qPrintable(duckCat.erro()));
    QCOMPARE(pagDatas->linhas.at(0).at(1).toString(), QStringLiteral("2018-10-06 00:00:00"));
    QCOMPARE(pagDatas->linhas.at(0).at(2).toString(), QStringLiteral("2018-10-06"));
    QCOMPARE(pagDatas->linhas.at(0).at(3).toString(), QStringLiteral("08:15:30"));
    QCOMPARE(pagDatas->linhas.at(1).at(4).toString(), QStringLiteral("nao-e-data"));
}

void Fatia3Tests::cancelamentoExportacaoEnfileirada() {
    QTemporaryDir tmp;
    QVERIFY(tmp.isValid());
    const QString caminhoSqlite = tmp.filePath(QStringLiteral("cancel_seed.sqlite"));
    QVERIFY(criarBancoSqliteAmostra(caminhoSqlite));

    ControladorBanco ctrl;
    QSignalSpy spyAberto(&ctrl, &ControladorBanco::bancoAberto);
    QSignalSpy spyExport(&ctrl, &ControladorBanco::exportacaoConcluida);

    ctrl.abrirBanco(caminhoSqlite);
    QVERIFY(spyAberto.wait(10000));

    // Queue export and cancel immediately before the worker processes it; must report cancelled.
    const QString destino = tmp.filePath(QStringLiteral("nao_criar.xlsx"));
    ctrl.exportarBancoArquivo(destino);
    ctrl.cancelarExportacao();
    QVERIFY(spyExport.wait(10000));
    QVERIFY(!spyExport.last().at(1).toBool());
    QVERIFY(!QFileInfo::exists(destino));
}

void Fatia3Tests::workerAbreDuckDbEExportaFormatos() {
    QTemporaryDir tmp;
    QVERIFY(tmp.isValid());
    const QString caminhoSqlite = tmp.filePath(QStringLiteral("seed.sqlite"));
    QVERIFY(criarBancoSqliteAmostra(caminhoSqlite));

    CatalogoSqlite seed;
    QVERIFY(seed.abrir(caminhoSqlite));
    const QString caminhoDuck = tmp.filePath(QStringLiteral("worker_test.duckdb"));
    QVERIFY(exportarBancoDuckDb(seed, caminhoDuck));
    seed.fechar();

    ControladorBanco ctrl;
    QSignalSpy spyMotor(&ctrl, &ControladorBanco::motorAberto);
    QSignalSpy spyAberto(&ctrl, &ControladorBanco::bancoAberto);
    QSignalSpy spyExport(&ctrl, &ControladorBanco::exportacaoConcluida);

    ctrl.abrirBanco(caminhoDuck);
    QVERIFY(spyAberto.wait(10000));
    QVERIFY(!spyMotor.isEmpty());
    QCOMPARE(spyMotor.last().first().toString(), QStringLiteral("DuckDB"));

    const QString xlsxOut = tmp.filePath(QStringLiteral("worker_full.xlsx"));
    ctrl.exportarBancoArquivo(xlsxOut);
    QVERIFY(spyExport.wait(10000));
    QVERIFY2(spyExport.last().at(1).toBool(), qPrintable(spyExport.last().at(2).toString()));
    QVERIFY(QFileInfo::exists(xlsxOut));
}

void Fatia3Tests::conexaoOdbcEFallbackAccess() {
    const QString connSimples = montarConexaoOdbcAccess(QStringLiteral("C:/dados/teste.accdb"));
    QVERIFY(connSimples.contains(QStringLiteral("ReadOnly=1;")));
    QVERIFY(!connSimples.contains(QStringLiteral("Dbq={")));

    const QString connEspecial =
        montarConexaoOdbcAccess(QStringLiteral("C:/pasta;especial/a}b.accdb"));
    QVERIFY(connEspecial.contains(QStringLiteral("Dbq={")));
    QVERIFY(connEspecial.contains(QStringLiteral("a}}b.accdb}")));

    // Real .mdb fixture conversion via converterAccessComFallback (ODBC or mdbtools).
    const QString amostraAccess =
        QStringLiteral(MDB2SQL_SOURCE_DIR "/tests/data/mdb2sql_test.mdb");
    QVERIFY2(QFileInfo::exists(amostraAccess), qPrintable(amostraAccess));
    QTemporaryDir tmp;
    QVERIFY(tmp.isValid());
    const QString saidaSqlite = tmp.filePath(QStringLiteral("access_conv.sqlite"));
    const ResultadoConversaoAccess conv = converterAccessComFallback(amostraAccess, saidaSqlite);
    QVERIFY2(conv.ok, qPrintable(conv.erro));
    QVERIFY(conv.backendUsado == QLatin1StringView("Access ODBC") || conv.backendUsado == QLatin1StringView("mdbtools"));
    if (driverOdbcAccessInstalado()) {
        const QString saidaOdbc = tmp.filePath(QStringLiteral("access_odbc_direto.sqlite"));
        const ResultadoConversaoAccess convOdbc =
            converterAccessViaOdbc(amostraAccess, saidaOdbc);
        QVERIFY2(convOdbc.ok, qPrintable(convOdbc.erro));
        QCOMPARE(convOdbc.backendUsado, QStringLiteral("Access ODBC"));
        QCOMPARE(conv.backendUsado, QStringLiteral("Access ODBC"));
    }
    QVERIFY(conv.tabelasConvertidas > 0);
}

void Fatia3Tests::validacaoSqlPrecisaoDuckDbESegurancaExport() {
    // 1. Read-only SQL guard: block quoted/side-effect functions, allow CTE replace() & dollar quotes.
    QString motivo;
    QVERIFY(!ehConsultaSomenteLeitura(QStringLiteral("SELECT \"sqlite_attach\"('a.db')"), &motivo,
                                       DialetoSql::DuckDb));
    QVERIFY(!ehConsultaSomenteLeitura(QStringLiteral("SELECT query('DROP TABLE x')"), &motivo,
                                       DialetoSql::DuckDb));
    QVERIFY(!ehConsultaSomenteLeitura(QStringLiteral("SELECT writefile('/tmp/x','a')"), &motivo,
                                       DialetoSql::Sqlite));
    QVERIFY(ehConsultaSomenteLeitura(
        QStringLiteral("WITH c AS (SELECT replace('ab','a','c') AS v) SELECT v FROM c"), &motivo,
        DialetoSql::Sqlite));
    QVERIFY(ehConsultaSomenteLeitura(
        QStringLiteral("WITH c AS (SELECT 1 AS call, 2 AS load, 3 AS set, 4 AS copy, 5 AS export, "
                       "6 AS import, 7 AS install) SELECT call, load, set, copy, export, import, "
                       "install FROM c"),
        &motivo, DialetoSql::DuckDb));
    QVERIFY(ehConsultaSomenteLeitura(
        QStringLiteral("WITH c(load, set) AS (SELECT 1, 2) SELECT load, set FROM c"), &motivo,
        DialetoSql::DuckDb));
    QVERIFY(!ehConsultaSomenteLeitura(
        QStringLiteral("WITH c AS (DELETE FROM t RETURNING *) SELECT * FROM c"), &motivo,
        DialetoSql::DuckDb));
    QVERIFY(!ehConsultaSomenteLeitura(
        QStringLiteral("WITH a AS (WITH b AS (SELECT 1) DELETE FROM t RETURNING *) SELECT * FROM a"),
        &motivo, DialetoSql::DuckDb));
    QVERIFY(!ehConsultaSomenteLeitura(
        QStringLiteral("WITH c AS (SELECT 1) DELETE FROM t"), &motivo, DialetoSql::DuckDb));
    QVERIFY(ehConsultaSomenteLeitura(QStringLiteral("SELECT $$;$$"), &motivo, DialetoSql::DuckDb));

    // 2. Same-path overwrite guard on catalog CSV helpers.
    QTemporaryDir tmp;
    QVERIFY(tmp.isValid());
    const QString caminhoSqlite = tmp.filePath(QStringLiteral("guard.sqlite"));
    QVERIFY(criarBancoSqliteAmostra(caminhoSqlite));
    CatalogoSqlite cat;
    QVERIFY(cat.abrir(caminhoSqlite));
    ConsultaPagina req;
    req.tabela = QStringLiteral("sensores");
    QString erroCsv;
    QVERIFY(!exportarConsultaCsv(cat, req, caminhoSqlite, QLatin1Char(','), true, &erroCsv));
    QVERIFY(!exportarSqlCsv(cat, QStringLiteral("SELECT 1"), caminhoSqlite, QLatin1Char(','), true,
                            &erroCsv));
    cat.fechar();

    // 3. Exact 128-bit/unsigned/decimal & nanosecond timestamp fidelity in DuckDB + SQLite export.
    const DuckDbApi& api = DuckDbApi::instancia();
    QVERIFY2(api.disponivel(), qPrintable(api.erroCarregamento()));
    const QString caminhoDuck = tmp.filePath(QStringLiteral("precisao.duckdb"));
    {
        duckdb_database_c db{};
        duckdb_connection_c conn{};
        QCOMPARE(api.open_ext(caminhoDuck.toUtf8().constData(), &db, {}, nullptr), DuckDBSuccessC);
        QCOMPARE(api.connect_db(db, &conn), DuckDBSuccessC);
        const char* ddl =
            "CREATE TABLE big (h HUGEINT, uh UHUGEINT, u UBIGINT, d DECIMAL(30,4), "
            "ts TIMESTAMP_NS, tz TIMESTAMPTZ, payload BLOB);"
            "INSERT INTO big VALUES (9007199254740993, 340282366920938463463374607431768211455, "
            "18446744073709551615, 12345678901234567890.1234, "
            "TIMESTAMP_NS '2026-12-24 12:34:56.123456789', "
            "TIMESTAMPTZ '2026-12-24 15:00:00+00', '\\xDE\\xAD\\xBE\\xEF'::BLOB), "
            "(1, 2, 3, 4.0000, TIMESTAMP_NS '2026-12-25 00:00:00', "
            "TIMESTAMPTZ '2026-12-25 18:00:00+00', NULL);"
            "CREATE VIEW v_big AS SELECT h, d FROM big;";
        duckdb_result_c r{};
        QCOMPARE(api.query(conn, ddl, &r), DuckDBSuccessC);
        api.destroy_result(&r);
        api.disconnect_db(&conn);
        api.close_db(&db);
    }
    CatalogoDuckDb duck;
    QVERIFY(duck.abrir(caminhoDuck));
    const auto pg =
        duck.executarSqlSomenteLeitura(QStringLiteral("SELECT h, uh, u, d, ts FROM big ORDER BY h DESC"));
    QVERIFY(pg.has_value());
    QCOMPARE(pg->linhas.size(), 2);
    QCOMPARE(pg->linhas.at(0).at(0).toString(), QStringLiteral("9007199254740993"));
    QCOMPARE(pg->linhas.at(0).at(1).toString(),
             QStringLiteral("340282366920938463463374607431768211455"));
    QCOMPARE(pg->linhas.at(0).at(2).toULongLong(), 18446744073709551615ULL);
    QCOMPARE(pg->linhas.at(0).at(3).toString(), QStringLiteral("12345678901234567890.1234"));
    QCOMPARE(pg->linhas.at(0).at(4).toString(), QStringLiteral("2026-12-24 12:34:56.123456789"));

    // Complex DuckDB types in SQL tab must render real text, never "<valor>".
    const auto complexSql = duck.executarSqlSomenteLeitura(QStringLiteral(
        "SELECT UUID '550e8400-e29b-41d4-a716-446655440000' AS u, INTERVAL 1 DAY AS iv, "
        "[1, 2, 3] AS lst, {'a': 7} AS st"));
    QVERIFY2(complexSql.has_value(), qPrintable(duck.erro()));
    QCOMPARE(complexSql->linhas.size(), 1);
    QCOMPARE(complexSql->linhas.at(0).at(0).toString(),
             QStringLiteral("550e8400-e29b-41d4-a716-446655440000"));
    QVERIFY(complexSql->linhas.at(0).at(1).toString().contains(QStringLiteral("day")));
    QCOMPARE(complexSql->linhas.at(0).at(2).toString(), QStringLiteral("[1, 2, 3]"));
    QVERIFY(complexSql->linhas.at(0).at(3).toString().contains(QStringLiteral("a")));
    for (int c = 0; c < 4; ++c) {
        QVERIFY(complexSql->linhas.at(0).at(c).toString() != QStringLiteral("<valor>"));
    }

    // TIMESTAMPTZ exact cell filter must match only 1 of the 2 rows (proves filter is active).
    ConsultaPagina reqTz;
    reqTz.tabela = QStringLiteral("big");
    reqTz.colunaOrdem = QStringLiteral("h");
    reqTz.ordemDesc = true;
    const auto pagTz0 = duck.paginaTabela(reqTz);
    QVERIFY(pagTz0.has_value());
    QCOMPARE(pagTz0->linhas.size(), 2);
    const QVariant valTz = pagTz0->linhas.at(0).at(5);
    reqTz.filtros.append(FiltroValor{QStringLiteral("tz"), valTz, valTz.toString(), false});
    const auto pagTzFilt = duck.paginaTabela(reqTz);
    QVERIFY2(pagTzFilt.has_value(), qPrintable(duck.erro()));
    QCOMPARE(pagTzFilt->linhas.size(), 1);
    QCOMPARE(pagTzFilt->linhas.at(0).at(0).toString(), QStringLiteral("9007199254740993"));

    // DuckDB -> DuckDB round-trip preserves exact HUGEINT/UHUGEINT/UBIGINT/DECIMAL + valid views.
    const QString duckOut = tmp.filePath(QStringLiteral("precisao_out.duckdb"));
    QString errExp;
    QVERIFY2(exportarBancoDuckDb(duck, duckOut, {}, {}, &errExp), qPrintable(errExp));
    {
        CatalogoDuckDb checkDuck;
        QVERIFY2(checkDuck.abrir(duckOut), qPrintable(checkDuck.erro()));
        const auto pgD = checkDuck.executarSqlSomenteLeitura(
            QStringLiteral("SELECT h, uh, u, d FROM big ORDER BY h DESC"));
        QVERIFY2(pgD.has_value(), qPrintable(checkDuck.erro()));
        QCOMPARE(pgD->linhas.at(0).at(0).toString(), QStringLiteral("9007199254740993"));
        QCOMPARE(pgD->linhas.at(0).at(1).toString(),
                 QStringLiteral("340282366920938463463374607431768211455"));
        QCOMPARE(pgD->linhas.at(0).at(2).toULongLong(), 18446744073709551615ULL);
        QCOMPARE(pgD->linhas.at(0).at(3).toString(), QStringLiteral("12345678901234567890.1234"));
        // Valid view v_big must have been materialized.
        QCOMPARE(checkDuck.contarTabela(QStringLiteral("v_big")).linhas, qint64(2));
    }

    // Cursor -> SQLite export must preserve BLOB, UBIGINT > INT64_MAX, HUGEINT exact; a DECIMAL is a number, ~15 digits.
    const QString curSqliteOut = tmp.filePath(QStringLiteral("cursor_precisao.sqlite"));
    {
        auto curBig = duck.abrirCursorSql(
            QStringLiteral("SELECT h, uh, u, d, payload FROM big ORDER BY h DESC"));
        QVERIFY(curBig != nullptr);
        QVERIFY2(exportarCursorFormato(QStringLiteral("big"), *curBig, curSqliteOut,
                                       QLatin1Char(','), true, TokenCancelamento::criar(EscolhaInteiro::Texto),
                                       &errExp),
                 qPrintable(errExp));
    }
    {
        CatalogoSqlite checkCur;
        QVERIFY(checkCur.abrir(curSqliteOut));
        const auto pgCur = checkCur.executarSqlSomenteLeitura(
            QStringLiteral("SELECT h, uh, u, d, typeof(payload), hex(payload) FROM big LIMIT 1"));
        QVERIFY(pgCur.has_value());
        QCOMPARE(pgCur->linhas.at(0).at(0).toString(), QStringLiteral("9007199254740993"));
        QCOMPARE(pgCur->linhas.at(0).at(1).toString(),
                 QStringLiteral("340282366920938463463374607431768211455"));
        QCOMPARE(pgCur->linhas.at(0).at(2).toString(), QStringLiteral("18446744073709551615"));
        QCOMPARE(pgCur->linhas.at(0).at(3).toString(), QStringLiteral("12345678901234567000.0000"));
        QCOMPARE(pgCur->linhas.at(0).at(4).toString(), QStringLiteral("blob"));
        QCOMPARE(pgCur->linhas.at(0).at(5).toString(), QStringLiteral("DEADBEEF"));
    }

    // SQLite cursor export with >64 Double rows followed by >2^53 exact int64 must not round row 70.
    {
        PaginaDados pag70;
        pag70.tabela = QStringLiteral("misto70");
        pag70.colunas = {QStringLiteral("v")};
        pag70.ehNumerica = {true};
        for (int i = 0; i < 69; ++i) {
            pag70.linhas.append({QVariant(1.5)});
        }
        pag70.linhas.append({QVariant::fromValue<qlonglong>(9007199254740993LL)});
        const QString sq70 = tmp.filePath(QStringLiteral("misto70.sqlite"));
        QVERIFY2(exportarPaginaFormato(QStringLiteral("misto70"), pag70, sq70, QLatin1Char(','),
                                       true, {}, &errExp),
                 qPrintable(errExp));
        CatalogoSqlite c70;
        QVERIFY(c70.abrir(sq70));
        const auto p70 = c70.executarSqlSomenteLeitura(
            QStringLiteral("SELECT typeof(v), v FROM misto70 WHERE rowid = 70"));
        QVERIFY(p70.has_value());
        QCOMPARE(p70->linhas.at(0).at(0).toString(), QStringLiteral("integer"));
        QCOMPARE(p70->linhas.at(0).at(1).toLongLong(), 9007199254740993LL);
    }

    const QString sqliteOut = tmp.filePath(QStringLiteral("precisao_out.sqlite"));
    QVERIFY2(duck.salvarComoSqlite(sqliteOut, TokenCancelamento::criar(EscolhaInteiro::Texto), &errExp),
             qPrintable(errExp));
    duck.fechar();

    CatalogoSqlite checkSq;
    QVERIFY(checkSq.abrir(sqliteOut));
    const auto pgSq = checkSq.executarSqlSomenteLeitura(
        QStringLiteral("SELECT h, u, d FROM big ORDER BY rowid"));
    QVERIFY(pgSq.has_value());
    QCOMPARE(pgSq->linhas.at(0).at(0).toString(), QStringLiteral("9007199254740993"));
    QCOMPARE(pgSq->linhas.at(0).at(1).toString(), QStringLiteral("18446744073709551615"));
    QCOMPARE(pgSq->linhas.at(0).at(2).toString(), QStringLiteral("12345678901234567000.0000"));
    // Valid view v_big also materialized in DuckDB -> SQLite snapshot.
    QCOMPARE(checkSq.contarTabela(QStringLiteral("v_big")).linhas, qint64(2));

    // SQLite SQL tab numeric alignment detects numeric columns even when row 0 is NULL.
    const auto pgNullFirst = checkSq.executarSqlSomenteLeitura(
        QStringLiteral("SELECT NULL AS n, 'a' AS t UNION ALL SELECT 42, 'b'"));
    QVERIFY(pgNullFirst.has_value());
    QCOMPARE(pgNullFirst->ehNumerica, (QList<bool>{true, false}));
    checkSq.fechar();

    // Multi-page export supports .xlsx, .duckdb, and .sqlite without dropping any table.
    PaginaDados pa;
    pa.tabela = QStringLiteral("t_a");
    pa.colunas = {QStringLiteral("id")};
    pa.ehNumerica = {true};
    pa.linhas = {{1}};
    PaginaDados pb;
    pb.tabela = QStringLiteral("t_b");
    pb.colunas = {QStringLiteral("nome")};
    pb.ehNumerica = {false};
    pb.linhas = {{QStringLiteral("ok")}};
    const QList<QPair<QString, PaginaDados>> abasMulti = {
        {QStringLiteral("t_a"), pa}, {QStringLiteral("t_b"), pb}};
    const QString multiSq = tmp.filePath(QStringLiteral("multi.sqlite"));
    const QString multiDuck = tmp.filePath(QStringLiteral("multi.duckdb"));
    QVERIFY2(exportarPaginasFormato(abasMulti, multiSq, {}, &errExp), qPrintable(errExp));
    QVERIFY2(exportarPaginasFormato(abasMulti, multiDuck, {}, &errExp), qPrintable(errExp));
    {
        CatalogoSqlite cMultiSq;
        QVERIFY(cMultiSq.abrir(multiSq));
        QCOMPARE(cMultiSq.contarTabela(QStringLiteral("t_a")).linhas, qint64(1));
        QCOMPARE(cMultiSq.contarTabela(QStringLiteral("t_b")).linhas, qint64(1));
        CatalogoDuckDb cMultiDuck;
        QVERIFY(cMultiDuck.abrir(multiDuck));
        QCOMPARE(cMultiDuck.contarTabela(QStringLiteral("t_a")).linhas, qint64(1));
        QCOMPARE(cMultiDuck.contarTabela(QStringLiteral("t_b")).linhas, qint64(1));
    }

    // 4. PesquisaTermos: empty input and combining-mark dedupe with kept blank lines.
    OpcoesTermos opManterVazias;
    opManterVazias.ignorarVazias = false;
    QCOMPARE(parsearListaTermos(QString(), opManterVazias).termosOriginais.size(), 0);
    const ListaTermosParseada marcaMaisVazio =
        parsearListaTermos(QString::fromUtf8("\xCC\x81\n"), opManterVazias);
    QCOMPARE(marcaMaisVazio.termosOriginais.size(), 2);

    // 5. Security: hostile SQLite declared type starting with DECIMAL( must never inject SQL into DuckDB export.
    {
        const QString sqHostil = tmp.filePath(QStringLiteral("hostil_tipo.sqlite"));
        const QString connHostil = QStringLiteral("hostil_tipo_conn");
        {
            QSqlDatabase db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), connHostil);
            db.setDatabaseName(sqHostil);
            QVERIFY(db.open());
            QSqlQuery q(db);
            QVERIFY(q.exec(QStringLiteral(
                "CREATE TABLE t_inj ("
                "a \"DECIMAL(5,2); CREATE TABLE pwned (x INT); --\", "
                "b DECIMAL(19, 4), "
                "c NUMERIC(12, 2))")));
            QVERIFY(q.exec(QStringLiteral(
                "INSERT INTO t_inj VALUES ('1.23', '950000000000000.1234', '123456.7891')")));
            db.close();
        }
        QSqlDatabase::removeDatabase(connHostil);

        CatalogoSqlite catHostil;
        QVERIFY(catHostil.abrir(sqHostil));
        const QString duckHostil = tmp.filePath(QStringLiteral("hostil_tipo.duckdb"));
        QVERIFY2(exportarBancoDuckDb(catHostil, duckHostil, {}, {}, &errExp), qPrintable(errExp));
        catHostil.fechar();

        CatalogoDuckDb checkDuckHostil;
        QVERIFY(checkDuckHostil.abrir(duckHostil));
        const auto tabsHostil = checkDuckHostil.listarEntradas();
        QVERIFY(tabsHostil.has_value());
        QCOMPARE(tabsHostil->size(), 1);
        QCOMPARE(tabsHostil->at(0).nome, QStringLiteral("t_inj"));
        const auto esqHostil = checkDuckHostil.esquemaTabela(QStringLiteral("t_inj"));
        QVERIFY(esqHostil.has_value());
        QCOMPARE(esqHostil->size(), 3);
        QCOMPARE(esqHostil->at(0).tipo, QStringLiteral("VARCHAR"));
        QCOMPARE(esqHostil->at(1).tipo, QStringLiteral("DECIMAL(19,4)"));
        QCOMPARE(esqHostil->at(2).tipo, QStringLiteral("VARCHAR"));
        checkDuckHostil.fechar();
    }
}

QTEST_MAIN(Fatia3Tests)
#include "Fatia3Tests.moc"
