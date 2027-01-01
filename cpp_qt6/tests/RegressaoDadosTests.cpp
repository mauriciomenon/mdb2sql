// Data-safety regressions: values, types and rows must never change, vanish or be swallowed silently.
#include "dominio/Arquivos.h"
#include "dominio/Idioma.h"
#include "dominio/ModelosSql.h"
#include "infra/CatalogoDuckDb.h"
#include "infra/CatalogoSqlite.h"
#include "infra/DuckDbApi.h"
#include "infra/EscritorXlsx.h"
#include "infra/Exportador.h"
#include "infra/GravadorSqlite.h"
#include "infra/LinhasMarcadas.h"
#include "infra/PastaTemporaria.h"
#include "infra/WorkerBanco.h"

#include "AuxiliarTestes.h"

#include <QDateTime>
#include <QElapsedTimer>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QScopeGuard>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

#include <memory>

#ifdef Q_OS_WIN
#include <windows.h>
#else
#include <utime.h>
#endif

using namespace mdb2sql;
using mdb2sql::testes::criarBancoDuck;
using mdb2sql::testes::criarBancoSql;
using mdb2sql::testes::lerArquivo;

namespace {

    constexpr int kEsperaMs = 15000;

    // Puts the date of a folder two days back (the library of MinGW cannot do it for a folder on Windows).
    bool envelhecerPasta(const QString& pasta) {
        const QDateTime antes = QDateTime::currentDateTime().addDays(-2);
#ifdef Q_OS_WIN
        const ULONGLONG cem = (static_cast<ULONGLONG>(antes.toSecsSinceEpoch()) + 11644473600ULL) * 10000000ULL; // 100 ns since 1601
        const FILETIME data{static_cast<DWORD>(cem & 0xFFFFFFFFU), static_cast<DWORD>(cem >> 32U)};
        const HANDLE aberta = CreateFileW(reinterpret_cast<LPCWSTR>(pasta.utf16()), FILE_WRITE_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE,
                                          nullptr, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, nullptr);
        const bool feito = aberta != INVALID_HANDLE_VALUE && SetFileTime(aberta, nullptr, nullptr, &data) != 0;
        if (aberta != INVALID_HANDLE_VALUE) {
            CloseHandle(aberta);
        }
        return feito;
#else
        const utimbuf data{antes.toSecsSinceEpoch(), antes.toSecsSinceEpoch()};
        return utime(QFile::encodeName(pasta).constData(), &data) == 0;
#endif
    }

    QStringList tiposDaTabela(IMotorBanco& motor, const QString& tabela) {
        QStringList tipos;
        if (const auto esquema = motor.esquemaTabela(tabela)) {
            for (const ColunaEsquema& c : *esquema) {
                tipos.append(c.tipo);
            }
        }
        return tipos;
    }

    QStringList colunaComoTexto(IMotorBanco& motor, const QString& sql) {
        QStringList valores;
        if (const auto pagina = motor.executarSqlSomenteLeitura(sql, 10000)) {
            for (const QVariantList& linha : pagina->linhas) {
                valores.append(linha.value(0).toString());
            }
        } else {
            valores.append(QStringLiteral("ERRO: ") + motor.erro());
        }
        return valores;
    }

    QStringList colunaDaPagina(const std::optional<PaginaDados>& pagina, int coluna) {
        QStringList valores;
        for (const QVariantList& linha : pagina.value_or(PaginaDados{}).linhas) {
            valores.append(linha.value(coluna).toString());
        }
        return valores;
    }

} // namespace

class RegressaoDadosTests : public QObject {
    Q_OBJECT

private slots:
    void init() {
        dir_ = std::make_unique<QTemporaryDir>();
        QVERIFY(dir_->isValid());
    }

    // The language of the screen is only of the screen: decimals, PRAGMA and the CSV folder do not change with it.
    void idiomaNaoMudaOsDados() {
        mdb2sql::Idioma::instancia().definir(mdb2sql::Lingua::En);
        const auto volta = qScopeGuard([] { mdb2sql::Idioma::instancia().definir(mdb2sql::Lingua::PtBr); });
        const QString origem = dir_->filePath(QStringLiteral("en.sqlite"));
        criarBancoSql(origem, {QStringLiteral("CREATE TABLE t (v DECIMAL(10,2))"), QStringLiteral("INSERT INTO t VALUES (5)")});
        CatalogoSqlite motor;
        QVERIFY(motor.abrir(origem));
        QCOMPARE(motor.paginaTabela({.tabela = QStringLiteral("t")})->linhas.constFirst().constFirst().toString(), QStringLiteral("5.00"));
        QVERIFY(motor.executarSqlSomenteLeitura(QStringLiteral("PRAGMA main.table_info(t)")).has_value());
        const QString pasta = dir_->filePath(QStringLiteral("nova"));
        QString erro;
        QVERIFY2(mdb2sql::exportarBancoPastaCsv(motor, pasta, QLatin1Char(','), true, {}, {}, &erro), qPrintable(erro));
        QCOMPARE(QDir(pasta).entryList(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden), QStringList{QStringLiteral("t.csv")});
    }

    // A column named "rowid" takes the name of the row number: each row still has its own key.
    void colunaChamadaRowidNaoMisturaAsMarcas() {
        const QString origem = dir_->filePath(QStringLiteral("rowid.sqlite"));
        criarBancoSql(origem, {QStringLiteral("CREATE TABLE t (rowid DECIMAL(10,2), x TEXT)"),
                               QStringLiteral("INSERT INTO t VALUES (5, 'a'), (5, 'b'), (7, 'c')")});
        CatalogoSqlite motor;
        QVERIFY(motor.abrir(origem));
        const auto pagina = motor.paginaTabela({.tabela = QStringLiteral("t")});
        QCOMPARE(pagina->chavesLinhas, (QList<qint64>{1, 2, 3}));
        const auto so = motor.paginaTabela({.tabela = QStringLiteral("t"), .marcadas = {2}, .soMarcadas = true});
        QCOMPARE(so->linhas, (QList<QVariantList>{{QStringLiteral("5.00"), QStringLiteral("b")}}));
    }

    // The key of a row without a number has the type and the size of each value; a result never repeats a column name.
    void linhasDeUmaViewENomesDeColunaNaoSeConfundem() {
        const QChar corte(0x1F);
        const auto chave = [](const QVariantList& linha) { return mdb2sql::chavePorConteudo(linha); };
        QVERIFY(chave({1}) != chave({QStringLiteral("1")}));
        QVERIFY(chave({QStringLiteral("a") + corte + QStringLiteral("b"), QStringLiteral("c")}) !=
                chave({QStringLiteral("a"), QStringLiteral("b") + corte + QStringLiteral("c")}));
        QVERIFY(chave({QVariant()}) != chave({QString(QChar(1))}));
        QCOMPARE(chave({1, QStringLiteral("x")}), chave({1, QStringLiteral("x")}));

        const QString sqlite = dir_->filePath(QStringLiteral("nomes.sqlite"));
        const QString duck = dir_->filePath(QStringLiteral("nomes.duckdb"));
        criarBancoSql(sqlite, {QStringLiteral("CREATE TABLE t (x INTEGER)")});
        criarBancoDuck(duck, QStringLiteral("CREATE TABLE t (x INTEGER)"));
        CatalogoSqlite motorSqlite;
        mdb2sql::CatalogoDuckDb motorDuck;
        QVERIFY(motorSqlite.abrir(sqlite) && motorDuck.abrir(duck));
        for (IMotorBanco* motor : {static_cast<IMotorBanco*>(&motorSqlite), static_cast<IMotorBanco*>(&motorDuck)}) {
            const auto pagina = motor->executarSqlSomenteLeitura(QStringLiteral("SELECT 1 AS x, 2 AS x, 3 AS y"), 10);
            QVERIFY2(pagina, qPrintable(motor->erro()));
            QCOMPARE(pagina->colunas, (QStringList{QStringLiteral("x"), QStringLiteral("x_2"), QStringLiteral("y")}));
        }
    }

    // The search in all the tables says which one it could not read; the CSV folder of some pages is all or nothing.
    void buscaEPastaCsvNaoPerdemTabelaEmSilencio() {
        const QString origem = dir_->filePath(QStringLiteral("parcial.sqlite"));
        criarBancoSql(origem, {QStringLiteral("CREATE TABLE a (x TEXT)"), QStringLiteral("INSERT INTO a VALUES ('casa')"),
                               QStringLiteral("CREATE TABLE some (x TEXT)"), QStringLiteral("CREATE VIEW v AS SELECT * FROM some"),
                               QStringLiteral("DROP TABLE some")});
        ControladorBanco controlador;
        QSignalSpy aberto(&controlador, &ControladorBanco::bancoAberto);
        QSignalSpy achadas(&controlador, &ControladorBanco::tabelasAchadas);
        QSignalSpy naoLida(&controlador, &ControladorBanco::tabelaNaoLida);
        QSignalSpy exportado(&controlador, &ControladorBanco::exportacaoConcluida);
        controlador.abrirBanco(origem);
        QVERIFY(aberto.wait(5000));
        controlador.procurarEmTodas(QStringLiteral("casa"), {QStringLiteral("a"), QStringLiteral("v")});
        QVERIFY(achadas.wait(5000));
        QCOMPARE(achadas.at(0).at(0).value<QList<mdb2sql::EntradaCatalogo>>().size(), 1);
        QCOMPARE(naoLida.count(), 1);
        QCOMPARE(naoLida.at(0).at(0).toString(), QStringLiteral("v"));

        const QString pasta = dir_->filePath(QStringLiteral("csv"));
        QVERIFY(QDir().mkpath(pasta + QStringLiteral("/b.csv"))); // a folder where the second file would go
        QFile velho(pasta + QStringLiteral("/a.csv"));
        QVERIFY(velho.open(QIODevice::WriteOnly));
        velho.write("velho");
        velho.close();
        PaginaDados pagina;
        pagina.colunas = {QStringLiteral("x")};
        pagina.ehNumerica = {false};
        pagina.linhas = {{QStringLiteral("novo")}};
        controlador.exportarPaginasXlsx({{QStringLiteral("a"), pagina}, {QStringLiteral("b"), pagina}}, pasta);
        QVERIFY(exportado.wait(5000));
        QCOMPARE(exportado.at(0).at(1).toBool(), false);
        QCOMPARE(mdb2sql::testes::lerArquivo(velho.fileName()), QByteArray("velho"));
    }

    // The converted files of a run that crashed go away; the ones of a run that is alive, and other folders, stay.
    void pastaTemporariaDeQuemCaiuSai() {
        const QString lugar = dir_->path();
        const auto arquivo = [&lugar](const QString& nome, const QByteArray& texto) {
            QVERIFY(QDir(lugar).mkpath(QFileInfo(nome).path()));
            QFile f(QDir(lugar).filePath(nome));
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write(texto);
        };
        arquivo(QStringLiteral("mdb2sql-cpp-quecai/em-uso.lock"), "2147483646\nmdb2sql\n\n\n\n");
        arquivo(QStringLiteral("mdb2sql-cpp-quecai/conv-0.sqlite"), "x");
        arquivo(QStringLiteral("mdb2sql-cpp-quecai/.mdb2sql-odbc-7-0.tmp"), "x");
        arquivo(QStringLiteral("mdb2sql-cpp-outraa/conv-0.sqlite"), "x");
        QString meu;
        {
            mdb2sql::PastaTemporaria pasta({lugar + QStringLiteral("/nao existe/nunca"), lugar});
            meu = pasta.novoArquivo();
            QVERIFY(meu.startsWith(lugar) && pasta.novoArquivo() != meu);
            QVERIFY(QFile::copy(QDir(lugar).filePath(QStringLiteral("mdb2sql-cpp-outraa/conv-0.sqlite")), meu));
            QCOMPARE(mdb2sql::limparPastasAntigas(lugar), 1);
            QVERIFY(QFile::exists(meu));
        }
        QVERIFY(!QFile::exists(meu));
        QCOMPARE(QDir(lugar).entryList(QDir::Dirs | QDir::NoDotAndDotDot), QStringList{QStringLiteral("mdb2sql-cpp-outraa")});
        // Folders of the user with the same start of name, beside the Access file: the one with something else inside (also with a
        // file named as ours) and the one of an extracted package stay whole, however old.
        const QStringList doUsuario{QStringLiteral("mdb2sql-cpp-backup"), QStringLiteral("mdb2sql-cpp-qt6-1.5.11")};
        arquivo(QStringLiteral("mdb2sql-cpp-backup/conv-0.sqlite"), "x");
        arquivo(QStringLiteral("mdb2sql-cpp-backup/fotos/notas.txt"), "x");
        arquivo(QStringLiteral("mdb2sql-cpp-qt6-1.5.11/conv-0.sqlite"), "x");
        // Without the lock: a new one is being made by another program; one of two days ago is what a removal left.
        for (const QString& nome : doUsuario + QStringList{QStringLiteral("mdb2sql-cpp-outraa")}) {
            QVERIFY(envelhecerPasta(QDir(lugar).filePath(nome)));
        }
        QCOMPARE(mdb2sql::limparPastasAntigas(lugar), 1);
        QCOMPARE(QDir(lugar).entryList(QDir::Dirs | QDir::NoDotAndDotDot), doUsuario);
        QVERIFY(QFile::exists(QDir(lugar).filePath(QStringLiteral("mdb2sql-cpp-backup/conv-0.sqlite"))) &&
                QFile::exists(QDir(lugar).filePath(QStringLiteral("mdb2sql-cpp-backup/fotos/notas.txt"))) &&
                QFile::exists(QDir(lugar).filePath(QStringLiteral("mdb2sql-cpp-qt6-1.5.11/conv-0.sqlite"))));
        for (const QString& nome : doUsuario) {
            QVERIFY(QDir(QDir(lugar).filePath(nome)).removeRecursively());
        }
        QVERIFY(QDir(lugar).entryList(QDir::Dirs | QDir::NoDotAndDotDot).isEmpty());
    }

    // The seven templates run in both engines, with a table and a column whose names need quotes.
    void modelosDeSqlRodamNosDoisMotores() {
        const QStringList comandos = {QStringLiteral("CREATE TABLE \"a %1\" (\"c \"\"x\"\"\" INTEGER)"),
                                      QStringLiteral("INSERT INTO \"a %1\" VALUES (7), (7), (NULL)")};
        const QString sqlite = dir_->filePath(QStringLiteral("modelos.sqlite"));
        const QString duck = dir_->filePath(QStringLiteral("modelos.duckdb"));
        criarBancoSql(sqlite, comandos);
        criarBancoDuck(duck, comandos.join(QStringLiteral("; ")));
        CatalogoSqlite motorSqlite;
        mdb2sql::CatalogoDuckDb motorDuck;
        QVERIFY(motorSqlite.abrir(sqlite) && motorDuck.abrir(duck));
        const QList<qsizetype> linhas = {3, 0, 3, 2, 1, 2, 1};
        for (IMotorBanco* motor : {static_cast<IMotorBanco*>(&motorSqlite), static_cast<IMotorBanco*>(&motorDuck)}) {
            const auto dialeto = motor == &motorDuck ? mdb2sql::DialetoSql::DuckDb : mdb2sql::DialetoSql::Sqlite;
            const auto modelos = mdb2sql::modelosSql(QStringLiteral("a %1"), QStringLiteral("c \"x\""), dialeto);
            QCOMPARE(modelos.size(), linhas.size());
            for (qsizetype i = 0; i < modelos.size(); ++i) {
                const auto pagina = motor->executarSqlSomenteLeitura(modelos.at(i).sql, 100);
                QVERIFY2(pagina, qPrintable(modelos.at(i).sql + QStringLiteral(" | ") + motor->erro()));
                QCOMPARE(pagina->linhas.size(), linhas.at(i));
            }
        }
    }

    void instrucoesSeparadasSoPeloPontoEVirgulaDeFora() {
        QCOMPARE(mdb2sql::separarInstrucoes(QStringLiteral("SELECT ';' AS \"a;b\" -- c;d\n; /* ; */ ;\nSELECT 2 ; -- fim")),
                 (QStringList{QStringLiteral("SELECT ';' AS \"a;b\" -- c;d"), QStringLiteral("SELECT 2")}));
        QCOMPARE(mdb2sql::separarInstrucoes(QStringLiteral("SELECT 'aberto; SELECT 2")),
                 QStringList{QStringLiteral("SELECT 'aberto; SELECT 2")});
    }

    // The marked rows stay on top of every page, whatever the search, once each and in the order of the table; also in a
    // view, by its content. The export of the marked rows has only them.
    void linhasMarcadasFicamNoTopo_data() {
        QTest::addColumn<QString>("arquivo");
        QTest::addColumn<QString>("tabela");
        for (const QString& arquivo : {QStringLiteral("m.sqlite"), QStringLiteral("m.duckdb")}) {
            for (const QString& tabela : {QStringLiteral("t"), QStringLiteral("v")}) {
                QTest::newRow(qPrintable(arquivo + QLatin1Char(' ') + tabela)) << arquivo << tabela;
            }
        }
    }
    void linhasMarcadasFicamNoTopo() {
        QFETCH(const QString, arquivo);
        QFETCH(const QString, tabela);
        const QString origem = dir_->filePath(arquivo);
        const QStringList comandos = {QStringLiteral("CREATE TABLE t (n INTEGER, x VARCHAR)"),
                                      QStringLiteral("INSERT INTO t VALUES (1, 'a'), (2, 'b'), (3, 'a'), (4, 'b'), (5, 'a')"),
                                      QStringLiteral("CREATE VIEW v AS SELECT * FROM t")};
        const bool duck = arquivo.endsWith(QStringLiteral("duckdb"));
        duck ? criarBancoDuck(origem, comandos.join(QStringLiteral("; "))) : criarBancoSql(origem, comandos);
        std::unique_ptr<mdb2sql::IMotorBanco> motor;
        duck ? motor = std::make_unique<mdb2sql::CatalogoDuckDb>() : motor = std::make_unique<CatalogoSqlite>();
        QVERIFY2(motor->abrir(origem), qPrintable(motor->erro()));
        const auto numeros = [](const PaginaDados& p) {
            QList<int> n;
            for (const QVariantList& linha : p.linhas) {
                n.append(linha.constFirst().toInt());
            }
            return n;
        };
        mdb2sql::ConsultaPagina consulta{.tabela = tabela, .limite = 2};
        const auto inteira = motor->paginaTabela({.tabela = tabela});
        QVERIFY2(inteira, qPrintable(motor->erro()));
        QCOMPARE(inteira->colunas, (QStringList{QStringLiteral("n"), QStringLiteral("x")}));
        QCOMPARE(numeros(*inteira), (QList<int>{1, 2, 3, 4, 5}));
        consulta.marcadas = {inteira->chavesLinhas.at(3), inteira->chavesLinhas.at(0)}; // 4 and 1
        QCOMPARE(numeros(*motor->paginaTabela(consulta)), (QList<int>{1, 4, 2}));
        QCOMPARE(motor->paginaTabela(consulta)->linhasDaConsulta, 2);
        consulta.busca = QStringLiteral("a");
        consulta.deslocamento = 2;
        QCOMPARE(numeros(*motor->paginaTabela(consulta)), (QList<int>{1, 4, 5}));
        QCOMPARE(motor->contarEncontradas(consulta).linhas, 3);
        consulta.soMarcadas = true;
        QCOMPARE(numeros(*motor->paginaTabela(consulta)), (QList<int>{1, 4}));
        const auto cursor = motor->abrirCursorConsulta(consulta);
        QVERIFY(cursor && cursor->proximo() && cursor->proximo());
        QCOMPARE(cursor->valor(1).toString(), QStringLiteral("b"));
        QVERIFY(!cursor->proximo());
    }

    // DECIMAL(10,2) and BOOLEAN of a SQLite file read as in the other versions: grid, search box, value filter, SQL, CSV.
    void decimalEBooleanoDoSqliteSeguemOTipoDeclarado() {
        const QString origem = dir_->filePath(QStringLiteral("tipos.sqlite"));
        criarBancoSql(origem, {QStringLiteral("CREATE TABLE t (v DECIMAL(10,2), b BOOLEAN, n INTEGER, g DECIMAL(10,2) GENERATED ALWAYS AS (n * 2))"),
                               QStringLiteral("INSERT INTO t (v, b, n) VALUES (1.5, 1, 1), (5, 0, 2), (-0.25, 1, 3), (1.239, 0, 4), (NULL, NULL, 5)")});
        CatalogoSqlite motor;
        QVERIFY(motor.abrir(origem));
        const auto coluna = [](const std::optional<PaginaDados>& pagina, int c) {
            QStringList valores;
            for (const QVariantList& linha : pagina.value_or(PaginaDados{}).linhas) {
                valores.append(linha.value(c).toString());
            }
            return valores;
        };
        const QStringList decimais{QStringLiteral("1.50"), QStringLiteral("5.00"), QStringLiteral("-0.25"), QStringLiteral("1.239"), QString()};
        const QStringList booleanos{QStringLiteral("true"), QStringLiteral("false"), QStringLiteral("true"), QStringLiteral("false"), QString()};
        ConsultaPagina consulta;
        consulta.tabela = QStringLiteral("t");
        QCOMPARE(coluna(motor.paginaTabela(consulta), 0), decimais);
        QCOMPARE(coluna(motor.paginaTabela(consulta), 1), booleanos);
        QCOMPARE(coluna(motor.paginaTabela(consulta), 3).constFirst(), QStringLiteral("2.00"));
        consulta.colunaOrdem = QStringLiteral("g"); // a generated column is one of the table
        QCOMPARE(coluna(motor.paginaTabela(consulta), 2).constLast(), QStringLiteral("5"));
        consulta.colunaOrdem.clear();

        const auto sql = motor.executarSqlSomenteLeitura(QStringLiteral("SELECT v, b AS ligado, n + 1 AS n FROM t"), 10);
        QCOMPARE(coluna(sql, 0), decimais);
        QCOMPARE(coluna(sql, 1), booleanos);
        QCOMPARE(sql->ehNumerica, (QList<bool>{true, false, true}));

        for (const auto& [busca, linhas] : {std::pair{QStringLiteral("1.50"), 1}, {QStringLiteral("5.00"), 1}, {QStringLiteral("true"), 2}}) {
            consulta.busca = busca;
            QCOMPARE(coluna(motor.paginaTabela(consulta), 2).size(), linhas);
        }
        consulta.busca.clear();
        consulta.filtros = {{QStringLiteral("v"), QStringLiteral("5.00"), {}, false}, {QStringLiteral("b"), false, {}, false}};
        QCOMPARE(coluna(motor.paginaTabela(consulta), 2), QStringList{QStringLiteral("2")});
    }

    void textoDoDecimalNaoGanhaNemPerdeDigitos() {
        const QString origem = dir_->filePath(QStringLiteral("escala.sqlite"));
        criarBancoSql(origem, {QStringLiteral("CREATE TABLE t (longo DECIMAL(38,20), grande DECIMAL(20,2), curto DECIMAL(10,2))"),
                               QStringLiteral("INSERT INTO t VALUES (0.1, 12345678901234567, 1.239)")});
        CatalogoSqlite motor;
        QVERIFY(motor.abrir(origem));
        const QStringList vistos{QStringLiteral("0.10000000000000000000"), QStringLiteral("12345678901234567.00"), QStringLiteral("1.239")};
        ConsultaPagina consulta;
        consulta.tabela = QStringLiteral("t");
        const auto pagina = motor.paginaTabela(consulta);
        QVERIFY(pagina.has_value());
        for (int c = 0; c < 3; ++c) {
            QCOMPARE(pagina->linhas.at(0).at(c).toString(), vistos.at(c));
            consulta.busca = vistos.at(c); // the search box finds what the grid shows
            QCOMPARE(motor.paginaTabela(consulta).value_or(PaginaDados{}).totalFiltrado, 1);
        }
    }

    // An empty text in a DECIMAL column stopped the whole DuckDB export; MEDIUMINT and NUMERIC became TEXT in SQLite.
    void exportaTextoVazioEOsOutrosNomesNumericos() {
        const QString origem = dir_->filePath(QStringLiteral("nomes.sqlite"));
        criarBancoSql(origem, {QStringLiteral("CREATE TABLE t (v DECIMAL(10,2), n MEDIUMINT, m NUMERIC, f FLOAT8)"),
                               QStringLiteral("INSERT INTO t VALUES ('', 10, 2.5, 1.25), (1.5, 2, 3, 4)")});
        CatalogoSqlite motor;
        QVERIFY(motor.abrir(origem));
        QString erro;
        const QString duck = dir_->filePath(QStringLiteral("nomes.duckdb"));
        QVERIFY2(exportarBancoDuckDb(motor, duck, {}, {}, &erro), qPrintable(erro));
        CatalogoDuckDb lido;
        QVERIFY(lido.abrir(duck));
        QCOMPARE(colunaComoTexto(lido, QStringLiteral("SELECT v FROM t")).first(), QString());
        for (const auto& [tipo, esperado] : {std::pair{"MEDIUMINT", "INTEGER"}, {"INT UNSIGNED", "INTEGER"}, {"FLOAT8", "DOUBLE"},
                                             {"NUMERIC", "NUMERIC"}, {"STRUCT(a INTEGER)", "TEXT"}, {"INTEGER[]", "TEXT"}}) {
            QCOMPARE(tipoSqliteDeclarado(QString::fromLatin1(tipo)), QString::fromLatin1(esperado));
        }
    }

    // SQLite does not enforce DECIMAL(10,2): a value with more digits must stay whole in the DuckDB export.
    void exportarDuckDbNaoArredondaDecimalDeclarado() {
        const QString origem = arquivo("origem.sqlite");
        criarBancoSql(origem, {QStringLiteral("CREATE TABLE t (cabe DECIMAL(10,2), sobra DECIMAL(10,2))"),
                               QStringLiteral("INSERT INTO t VALUES (1.5, 123.456), (20, 7.25)")});
        CatalogoSqlite sqlite;
        QVERIFY(sqlite.abrir(origem));
        const QString destino = arquivo("saida.duckdb");
        QString erro;
        QVERIFY2(exportarBancoDuckDb(sqlite, destino, {}, {}, &erro), qPrintable(erro));
        CatalogoDuckDb duck;
        QVERIFY(duck.abrir(destino));
        QCOMPARE(colunaComoTexto(duck, QStringLiteral("SELECT CAST(sobra AS VARCHAR) FROM t")),
                 (QStringList{QStringLiteral("123.456"), QStringLiteral("7.25")}));
        QCOMPARE(tiposDaTabela(duck, QStringLiteral("t")).at(0), QStringLiteral("DECIMAL(10,2)"));
    }

    // An INTEGER column that also holds a fraction must not push a >2^53 integer through DOUBLE.
    void exportarDuckDbMantemInteiroGrandeEmColunaMista() {
        const QString origem = arquivo("misto.sqlite");
        criarBancoSql(origem, {QStringLiteral("CREATE TABLE t (n INTEGER)"),
                               QStringLiteral("INSERT INTO t VALUES (9007199254740993), (1.5)")});
        CatalogoSqlite sqlite;
        QVERIFY(sqlite.abrir(origem));
        const QString destino = arquivo("misto.duckdb");
        QString erro;
        QVERIFY2(exportarBancoDuckDb(sqlite, destino, {}, {}, &erro), qPrintable(erro));
        CatalogoDuckDb duck;
        QVERIFY(duck.abrir(destino));
        QCOMPARE(colunaComoTexto(duck, QStringLiteral("SELECT CAST(n AS VARCHAR) FROM t")),
                 (QStringList{QStringLiteral("9007199254740993"), QStringLiteral("1.5")}));
    }

    // SELECT a.*, b.* repeats names: UUID, list and struct cells must still be the real text.
    void sqlDuckDbComNomesRepetidosMostraTiposComplexos() {
        const QString banco = arquivo("complexo.duckdb");
        criarBancoDuck(banco, QStringLiteral("CREATE TABLE t (i INTEGER)"));
        CatalogoDuckDb duck;
        QVERIFY(duck.abrir(banco));
        const QString sql = QStringLiteral(
            "SELECT UUID '550e8400-e29b-41d4-a716-446655440000' AS id, [1, 2] AS id, 7 AS id");
        const auto pagina = duck.executarSqlSomenteLeitura(sql, 10);
        QVERIFY2(pagina.has_value(), qPrintable(duck.erro()));
        QCOMPARE(pagina->colunas, (QStringList{QStringLiteral("id"), QStringLiteral("id_2"), QStringLiteral("id_3")}));
        QCOMPARE(pagina->linhas.at(0).at(0).toString(), QStringLiteral("550e8400-e29b-41d4-a716-446655440000"));
        QCOMPARE(pagina->linhas.at(0).at(1).toString(), QStringLiteral("[1, 2]"));
        QCOMPARE(pagina->linhas.at(0).at(2).toInt(), 7);

        const auto cursor = duck.abrirCursorSql(sql);
        QVERIFY2(cursor != nullptr, qPrintable(duck.erro()));
        const QString csv = arquivo("complexo.csv");
        QString erro;
        QVERIFY2(exportarCursorCsv(*cursor, csv, QLatin1Char(','), false, {}, &erro), qPrintable(erro));
        QVERIFY2(!lerArquivo(csv).contains("<valor>"), lerArquivo(csv).constData());
    }

    // A runtime error after some rows is an error, not a shorter result.
    void sqlSqliteQueFalhaNoMeioDaErro() {
        const QString banco = arquivo("falha.sqlite");
        criarBancoSql(banco, {QStringLiteral("CREATE TABLE t (n INTEGER)"),
                              QStringLiteral("INSERT INTO t VALUES (1), (2), (-9223372036854775808), (4)")});
        CatalogoSqlite sqlite;
        QVERIFY(sqlite.abrir(banco));
        QVERIFY(!sqlite.executarSqlSomenteLeitura(QStringLiteral("SELECT abs(n) FROM t")).has_value());
        QVERIFY(!sqlite.erro().isEmpty());
    }

    // Exporting the open table keeps the declared types in both database formats.
    void exportarTabelaMantemTipos() {
        const QString banco = arquivo("tipos.duckdb");
        criarBancoDuck(banco, QStringLiteral(
            "CREATE TABLE t (i INTEGER, d DATE, m DECIMAL(10,2), b BOOLEAN, ts TIMESTAMP, x DOUBLE, s VARCHAR);"
            "INSERT INTO t VALUES (1, DATE '2026-12-28', 12.50, true, TIMESTAMP '2026-12-28 10:20:30', 1.5, 'a'),"
            " (NULL, NULL, NULL, NULL, NULL, NULL, NULL)"));
        ControladorBanco controlador;
        QSignalSpy aberto(&controlador, &ControladorBanco::bancoAberto);
        QSignalSpy exportado(&controlador, &ControladorBanco::exportacaoConcluida);
        controlador.abrirBanco(banco);
        QTRY_COMPARE_WITH_TIMEOUT(aberto.size(), 1, kEsperaMs);
        ConsultaPagina consulta;
        consulta.tabela = QStringLiteral("t");
        const QString duckOut = arquivo("tabela.duckdb");
        const QString sqliteOut = arquivo("tabela.sqlite");
        controlador.exportarTabelaCsv(consulta, duckOut);
        controlador.exportarTabelaCsv(consulta, sqliteOut);
        QTRY_COMPARE_WITH_TIMEOUT(exportado.size(), 2, kEsperaMs);
        for (const QList<QVariant>& sinal : exportado) {
            QVERIFY2(sinal.at(1).toBool(), qPrintable(sinal.at(2).toString()));
        }
        CatalogoDuckDb duck;
        QVERIFY(duck.abrir(duckOut));
        QCOMPARE(tiposDaTabela(duck, QStringLiteral("t")),
                 (QStringList{QStringLiteral("BIGINT"), QStringLiteral("DATE"), QStringLiteral("DECIMAL(10,2)"),
                              QStringLiteral("BOOLEAN"), QStringLiteral("TIMESTAMP"), QStringLiteral("DOUBLE"),
                              QStringLiteral("VARCHAR")}));
        QCOMPARE(colunaComoTexto(duck, QStringLiteral("SELECT CAST(b AS VARCHAR) FROM t WHERE b IS NOT NULL")),
                 QStringList{QStringLiteral("true")});
        CatalogoSqlite sqlite;
        QVERIFY(sqlite.abrir(sqliteOut));
        QCOMPARE(tiposDaTabela(sqlite, QStringLiteral("t")),
                 (QStringList{QStringLiteral("INTEGER"), QStringLiteral("DATE"), QStringLiteral("DECIMAL(10,2)"),
                              QStringLiteral("BOOLEAN"), QStringLiteral("DATETIME"), QStringLiteral("DOUBLE"),
                              QStringLiteral("TEXT")}));
        QCOMPARE(colunaComoTexto(sqlite, QStringLiteral("SELECT m || '|' || b || '|' || d FROM t WHERE i = 1")),
                 QStringList{QStringLiteral("12.5|1|2026-12-28")});
    }

    // Data tab search, the rule of the other stacks: one cell holds every word, no case, no accents.
    void pesquisaExigeTodasAsPalavrasNaMesmaCelulaSemAcento() {
        const QStringList linhas = {
            QStringLiteral("CREATE TABLE t (id INTEGER, a VARCHAR, b VARCHAR)"),
            QStringLiteral("INSERT INTO t VALUES (1, 'Pressão da CALDEIRA', 'x'), (2, 'pressao', 'caldeira'),"
                           " (3, 'caldeira 100% [a] pressão', 'y'), (4, NULL, 'nada')")};
        const QString bancoSqlite = arquivo("busca.sqlite");
        criarBancoSql(bancoSqlite, linhas);
        const QString bancoDuck = arquivo("busca.duckdb");
        criarBancoDuck(bancoDuck, linhas.join(QLatin1Char(';')));
        CatalogoSqlite sqlite;
        QVERIFY(sqlite.abrir(bancoSqlite));
        CatalogoDuckDb duck;
        QVERIFY(duck.abrir(bancoDuck));
        const auto achados = [](IMotorBanco& motor, const QString& busca) {
            ConsultaPagina consulta;
            consulta.tabela = QStringLiteral("t");
            consulta.busca = busca;
            QStringList ids;
            if (const auto pagina = motor.paginaTabela(consulta)) {
                for (const QVariantList& linha : pagina->linhas) {
                    ids.append(linha.at(0).toString());
                }
            }
            return ids.join(QLatin1Char(','));
        };
        for (IMotorBanco* motor : {static_cast<IMotorBanco*>(&sqlite), static_cast<IMotorBanco*>(&duck)}) {
            QCOMPARE(achados(*motor, QStringLiteral("caldeira PRESSAO")), QStringLiteral("1,3"));
            QCOMPARE(achados(*motor, QStringLiteral("pressão")), QStringLiteral("1,2,3"));
            QCOMPARE(achados(*motor, QStringLiteral("100% [a]")), QStringLiteral("3"));
            QCOMPARE(achados(*motor, QStringLiteral("_")), QString());
        }
    }

    // Sorting by a column full of ties: the pages together hold every row exactly once.
    void paginasOrdenadasNaoRepetemNemPulamLinhas() {
        const QString banco = arquivo("empates.duckdb");
        criarBancoDuck(banco, QStringLiteral("CREATE TABLE t AS SELECT range AS id, range % 3 AS g FROM range(300000)"));
        CatalogoDuckDb duck;
        QVERIFY(duck.abrir(banco));
        ConsultaPagina consulta;
        consulta.tabela = QStringLiteral("t");
        consulta.colunaOrdem = QStringLiteral("g");
        consulta.limite = 1000;
        QSet<qint64> vistos;
        qint64 anterior = -1;
        bool emOrdem = true;
        constexpr int kPaginas = 12;
        for (int p = 0; p < kPaginas; ++p) {
            consulta.deslocamento = qint64(p) * consulta.limite;
            const auto pagina = duck.paginaTabela(consulta);
            QVERIFY2(pagina.has_value(), qPrintable(duck.erro()));
            for (const QVariantList& linha : pagina->linhas) {
                const qint64 id = linha.at(0).toLongLong();
                emOrdem = emOrdem && id > anterior;
                anterior = id;
                vistos.insert(id);
            }
        }
        QCOMPARE(vistos.size(), qsizetype(kPaginas) * consulta.limite);
        QVERIFY2(emOrdem, "ties must follow the table order");
    }

    // A numeric column is a number in Excel, also when DuckDB hands an exact DECIMAL.
    void xlsxGravaDecimalComoNumero() {
        PaginaDados pagina;
        pagina.colunas = {QStringLiteral("preco"), QStringLiteral("codigo")};
        pagina.ehNumerica = {true, false};
        pagina.linhas = {{QStringLiteral("12.50"), QStringLiteral("0012")},
                         {QStringLiteral("12345678901234567890.1234"), QStringLiteral("7.5")}};
        QByteArray xml;
        int largura = 0;
        anexarCelulaXlsx(xml, 0, 2, pagina.linhas.at(0).at(0), {true, false}, largura);
        QVERIFY2(xml.contains("<v>12.5") && !xml.contains("inlineStr"), xml.constData());
        xml.clear();
        anexarCelulaXlsx(xml, 1, 2, pagina.linhas.at(0).at(1), {false, false}, largura);
        QVERIFY2(xml.contains("inlineStr") && xml.contains("0012"), xml.constData());
        // More digits than Excel keeps: exact text wins over a rounded number.
        xml.clear();
        anexarCelulaXlsx(xml, 0, 3, pagina.linhas.at(1).at(0), {true, false}, largura);
        QVERIFY2(xml.contains("12345678901234567890.1234"), xml.constData());
    }

    // The whole-file export stops at a view that cannot be read and says which one; nothing is left behind.
    void exportacaoInteiraParaNaViewQuebrada() {
        const QString banco = arquivo("view.sqlite");
        criarBancoSql(banco, {QStringLiteral("CREATE TABLE t (id INTEGER)"), QStringLiteral("INSERT INTO t VALUES (1)"),
                              QStringLiteral("CREATE TABLE apagada (id INTEGER)"),
                              QStringLiteral("CREATE VIEW v_ruim AS SELECT * FROM apagada"),
                              QStringLiteral("DROP TABLE apagada")});
        CatalogoSqlite sqlite;
        QVERIFY(sqlite.abrir(banco));
        for (const QString& nome : {QStringLiteral("v.xlsx"), QStringLiteral("v.duckdb")}) {
            const QString destino = arquivo(nome);
            QString erro;
            const bool ok = nome.endsWith(QStringLiteral("xlsx"))
                                ? exportarBancoXlsx(sqlite, destino, {}, {}, &erro)
                                : exportarBancoDuckDb(sqlite, destino, {}, {}, &erro);
            QVERIFY2(!ok, qPrintable(nome));
            QVERIFY2(erro.contains(QStringLiteral("v_ruim")), qPrintable(erro));
            QVERIFY(!QFileInfo::exists(destino));
        }
    }

    // A failed open keeps the previous file usable: its row counts still arrive.
    void aberturaQueFalhaMantemContagensDoBancoAnterior() {
        const QString bom = arquivo("bom.sqlite");
        QStringList comandos;
        constexpr int kTabelas = 60;
        for (int i = 0; i < kTabelas; ++i) {
            comandos.append(QStringLiteral("CREATE TABLE t%1 (id INTEGER)").arg(i));
        }
        criarBancoSql(bom, comandos);
        ControladorBanco controlador;
        QSignalSpy aberto(&controlador, &ControladorBanco::bancoAberto);
        QSignalSpy falha(&controlador, &ControladorBanco::erroBanco);
        QSignalSpy contagem(&controlador, &ControladorBanco::contagemAtualizada);
        controlador.abrirBanco(bom);
        QTRY_COMPARE_WITH_TIMEOUT(aberto.size(), 1, kEsperaMs);
        controlador.abrirBanco(arquivo("nao_existe.sqlite"));
        QTRY_COMPARE_WITH_TIMEOUT(falha.size(), 1, kEsperaMs);
        const auto tabelasContadas = [&contagem] {
            QSet<QString> nomes;
            for (const QList<QVariant>& sinal : contagem) {
                nomes.insert(sinal.at(0).toString());
            }
            return nomes.size();
        };
        QTRY_COMPARE_WITH_TIMEOUT(tabelasContadas(), qsizetype(kTabelas), kEsperaMs);
    }

    // Cancelling the term search must not stop an export that is running on the same engine.
    void cancelarPesquisaDeTermosNaoParaExportacao() {
        const QString banco = arquivo("grande.duckdb");
        criarBancoDuck(banco, QStringLiteral(
            "CREATE TABLE t AS SELECT range AS id, 'texto ' || range AS s FROM range(400000)"));
        ControladorBanco controlador;
        QSignalSpy aberto(&controlador, &ControladorBanco::bancoAberto);
        QSignalSpy exportado(&controlador, &ControladorBanco::exportacaoConcluida);
        controlador.abrirBanco(banco);
        QTRY_COMPARE_WITH_TIMEOUT(aberto.size(), 1, kEsperaMs);
        ConsultaPagina consulta;
        consulta.tabela = QStringLiteral("t");
        const QString destino = arquivo("grande.csv");
        controlador.exportarTabelaCsv(consulta, destino);
        QElapsedTimer relogio;
        relogio.start();
        while (exportado.isEmpty() && relogio.elapsed() < kEsperaMs) {
            controlador.cancelarPesquisaTermos();
            QTest::qWait(5);
        }
        QCOMPARE(exportado.size(), 1);
        QVERIFY2(exportado.at(0).at(1).toBool(), qPrintable(exportado.at(0).at(2).toString()));
    }

    // An integer beyond 64 bits stops the save without a file; then the largest value or exact text, as chosen.
    void inteiroLargoPerguntaEGravaAEscolha() {
        const QString banco = arquivo("largo.duckdb");
        criarBancoDuck(banco, QStringLiteral(
            "CREATE TABLE w (h HUGEINT, i HUGEINT, u UBIGINT);"
            "INSERT INTO w VALUES (100, 9007199254740993, 18446744073709551615), (20, 1, 7), (3, NULL, 9223372036854775808)"));
        CatalogoDuckDb duck;
        QVERIFY(duck.abrir(banco));
        const QString destino = arquivo("largo.sqlite");
        QString erro;
        const TokenCancelamento pergunta = TokenCancelamento::criar();
        QVERIFY(!duck.salvarComoSqlite(destino, pergunta, &erro));
        QVERIFY(!QFileInfo::exists(destino));
        const QList<InteiroLargo> largos = pergunta.inteirosLargos()->colunas;
        QCOMPARE(largos.size(), 1);
        QCOMPARE(largos.at(0).tabela + QLatin1Char('.') + largos.at(0).coluna, QStringLiteral("w.u"));
        QCOMPARE(largos.at(0).quantos, qint64(2));
        QCOMPARE(largos.at(0).valor, QStringLiteral("18446744073709551615"));
        const QString consulta = QStringLiteral(
            "SELECT typeof(h) || typeof(i) || '|' || coalesce(i, '') || '|' || typeof(u) || '|' || u FROM w ORDER BY h DESC");
        for (const auto& [escolha, primeira] :
             {std::pair{EscolhaInteiro::MaiorValor, "integerinteger|9007199254740993|integer|9223372036854775807"},
              std::pair{EscolhaInteiro::Texto, "integerinteger|9007199254740993|text|18446744073709551615"}}) {
            QVERIFY2(duck.salvarComoSqlite(destino, TokenCancelamento::criar(escolha), &erro), qPrintable(erro));
            CatalogoSqlite sqlite;
            QVERIFY(sqlite.abrir(destino));
            QCOMPARE(colunaComoTexto(sqlite, consulta).value(0), QString::fromLatin1(primeira));
        }
    }

    // DuckDB stores NaN and infinity in DOUBLE: the export keeps them and the column type.
    void exportarDuckDbMantemNaNEInfinito() {
        const QString banco = arquivo("nan.duckdb");
        criarBancoDuck(banco, QStringLiteral("CREATE TABLE t (x DOUBLE);"
                                             "INSERT INTO t VALUES (1.5), ('nan'), ('inf'), ('-inf')"));
        CatalogoDuckDb origem;
        QVERIFY(origem.abrir(banco));
        const QString destino = arquivo("nan_saida.duckdb");
        QString erro;
        QVERIFY2(exportarBancoDuckDb(origem, destino, {}, {}, &erro), qPrintable(erro));
        CatalogoDuckDb duck;
        QVERIFY(duck.abrir(destino));
        QCOMPARE(tiposDaTabela(duck, QStringLiteral("t")), QStringList{QStringLiteral("DOUBLE")});
        QCOMPARE(colunaComoTexto(duck, QStringLiteral("SELECT CAST(x AS VARCHAR) FROM t")),
                 (QStringList{QStringLiteral("1.5"), QStringLiteral("nan"), QStringLiteral("inf"),
                              QStringLiteral("-inf")}));
    }

    // A DECIMAL stays a number in SQLite, with about 15 digits, and an integer of up to 64 bits stays exact.
    void decimalLongoContinuaNumeroNoSqlite() {
        const QString banco = arquivo("longo.duckdb");
        criarBancoDuck(banco, QStringLiteral("CREATE TABLE t (v DECIMAL(30,4), i DECIMAL(20,0));"
                                             "INSERT INTO t VALUES (12.5, 1), (NULL, 2), (922337203685477.5807, 12345678901234567), (3, 4)"));
        CatalogoDuckDb duck;
        QVERIFY(duck.abrir(banco));
        const QString destino = arquivo("longo.sqlite");
        QString erro;
        QVERIFY2(duck.salvarComoSqlite(destino, {}, &erro), qPrintable(erro));
        CatalogoSqlite sqlite;
        QVERIFY(sqlite.abrir(destino));
        QCOMPARE(colunaComoTexto(sqlite, QStringLiteral("SELECT v FROM t")),
                 (QStringList{QStringLiteral("12.5000"), QString(), QStringLiteral("922337203685477.6000"),
                              QStringLiteral("3.0000")}));
        QCOMPARE(colunaComoTexto(sqlite, QStringLiteral("SELECT typeof(v) || ' ' || typeof(i) || ' ' || i FROM t WHERE v > 13")),
                 QStringList{QStringLiteral("real integer 12345678901234567")});
        QCOMPARE(tiposDaTabela(sqlite, QStringLiteral("t")),
                 (QStringList{QStringLiteral("DECIMAL(30,4)"), QStringLiteral("DECIMAL(20,0)")}));
    }

    // A name that only looks like the internal ones of SQLite ("sqlite_") is a table of the user; the tables come in
    // alphabetical order whatever the case, in the two engines.
    void tabelasTodasEEmOrdemAlfabetica() {
        const QString sqlite = arquivo("ordem.sqlite");
        criarBancoSql(sqlite, {QStringLiteral("CREATE TABLE zeta (id INTEGER PRIMARY KEY AUTOINCREMENT)"), QStringLiteral("CREATE TABLE Beta (x)"),
                               QStringLiteral("CREATE TABLE sqlite3_dados (x)"), QStringLiteral("CREATE TABLE \"SQLite Config\" (x)"),
                               QStringLiteral("CREATE TABLE alfa (x)")});
        const QString duck = arquivo("ordem.duckdb");
        criarBancoDuck(duck, QStringLiteral("CREATE TABLE zeta (x INT); CREATE TABLE Beta (x INT); CREATE VIEW alfa AS SELECT 1 AS x"));
        CatalogoSqlite motorSqlite;
        CatalogoDuckDb motorDuck;
        QVERIFY(motorSqlite.abrir(sqlite) && motorDuck.abrir(duck));
        const auto nomes = [](IMotorBanco& motor) {
            QStringList lista;
            for (const EntradaCatalogo& entrada : motor.listarEntradas().value_or(QList<EntradaCatalogo>{})) {
                lista.append(entrada.nome);
            }
            return lista;
        };
        QCOMPARE(nomes(motorSqlite), (QStringList{QStringLiteral("alfa"), QStringLiteral("Beta"), QStringLiteral("SQLite Config"),
                                                  QStringLiteral("sqlite3_dados"), QStringLiteral("zeta")}));
        QCOMPARE(nomes(motorDuck), (QStringList{QStringLiteral("alfa"), QStringLiteral("Beta"), QStringLiteral("zeta")}));
    }

    // SELECT qtd AS ativo: the number stays, though the table also has a BOOLEAN with that name.
    void apelidoNaoPegaOTipoDeOutraColuna() {
        const QString banco = arquivo("apelido.sqlite");
        criarBancoSql(banco, {QStringLiteral("CREATE TABLE t (qtd INTEGER, ativo BOOLEAN, preco DECIMAL(10,2))"),
                              QStringLiteral("INSERT INTO t VALUES (1, 0, 3), (0, 1, 4), (2, 1, 5)")});
        CatalogoSqlite sqlite;
        QVERIFY(sqlite.abrir(banco));
        const QStringList quantidades{QStringLiteral("1"), QStringLiteral("0"), QStringLiteral("2")};
        QCOMPARE(colunaComoTexto(sqlite, QStringLiteral("SELECT qtd AS ativo FROM t")), quantidades);
        QCOMPARE(colunaComoTexto(sqlite, QStringLiteral("SELECT qtd AS preco FROM t")), quantidades);
        QCOMPARE(colunaComoTexto(sqlite, QStringLiteral("SELECT ativo FROM t")).constFirst(), QStringLiteral("false"));
        QCOMPARE(colunaComoTexto(sqlite, QStringLiteral("SELECT preco FROM t")).constFirst(), QStringLiteral("3.00"));
        const QString csv = arquivo("apelido.csv");
        QString erro;
        QVERIFY2(exportarSqlCsv(sqlite, QStringLiteral("SELECT qtd AS ativo FROM t"), csv, QLatin1Char(','), false, &erro), qPrintable(erro));
        QCOMPARE(lerArquivo(csv), QByteArray("ativo\r\n1\r\n0\r\n2\r\n"));
    }

    // The driver of Qt takes the quotes out of a column name: the grid, the file and the order use the real one and its type.
    void colunaComAspasTemNomeETipo() {
        const QString banco = arquivo("aspas.sqlite");
        criarBancoSql(banco, {QStringLiteral("CREATE TABLE t (\"no\"\"me\" DECIMAL(10,2), id INTEGER)"),
                              QStringLiteral("INSERT INTO t VALUES (2.5, 1), (1.5, 2)")});
        CatalogoSqlite sqlite;
        QVERIFY(sqlite.abrir(banco));
        ConsultaPagina consulta{.tabela = QStringLiteral("t")};
        const auto pagina = sqlite.paginaTabela(consulta);
        QVERIFY2(pagina, qPrintable(sqlite.erro()));
        QCOMPARE(pagina->colunas, (QStringList{QStringLiteral("no\"me"), QStringLiteral("id")}));
        consulta.colunaOrdem = pagina->colunas.constFirst(); // as a click on the title does
        QCOMPARE(colunaDaPagina(sqlite.paginaTabela(consulta), 0), (QStringList{QStringLiteral("1.50"), QStringLiteral("2.50")}));
        const auto sql = sqlite.executarSqlSomenteLeitura(QStringLiteral("SELECT \"no\"\"me\" FROM t"), 10);
        QCOMPARE(sql->colunas, QStringList{QStringLiteral("no\"me")});
        QCOMPARE(colunaDaPagina(sql, 0).constFirst(), QStringLiteral("2.50"));
        const QString csv = arquivo("aspas.csv");
        QString erro;
        QVERIFY2(exportarConsultaCsv(sqlite, consulta, csv, QLatin1Char(','), false, &erro), qPrintable(erro));
        QCOMPARE(lerArquivo(csv), QByteArray("\"no\"\"me\",id\r\n1.50,2\r\n2.50,1\r\n"));
    }

    // ENUM, INTERVAL and list cells are shown as text, but their order is the one of the values.
    void ordenaEnumEIntervaloPeloValor() {
        const QString banco = arquivo("valores.duckdb");
        criarBancoDuck(banco, QStringLiteral(
            "CREATE TYPE nivel AS ENUM ('baixo', 'medio', 'alto');"
            "CREATE TABLE t (id INTEGER, dur INTERVAL, niv nivel, lst INTEGER[]);"
            "INSERT INTO t VALUES (1, INTERVAL 10 DAY, 'medio', [10]), (2, INTERVAL 2 DAY, 'baixo', [2]), (3, INTERVAL 30 DAY, 'alto', [30]);"
            "CREATE VIEW v AS SELECT * FROM t"));
        CatalogoDuckDb duck;
        QVERIFY(duck.abrir(banco));
        const QStringList certos{QStringLiteral("2"), QStringLiteral("1"), QStringLiteral("3")};
        for (const QString& tabela : {QStringLiteral("t"), QStringLiteral("v")}) {
            for (const QString& coluna : {QStringLiteral("dur"), QStringLiteral("niv"), QStringLiteral("lst")}) {
                const ConsultaPagina consulta{.tabela = tabela, .colunaOrdem = coluna};
                QCOMPARE(colunaDaPagina(duck.paginaTabela(consulta), 0), certos);
                const auto cursor = duck.abrirCursorConsulta(consulta);
                QVERIFY(cursor && cursor->proximo());
                QCOMPARE(cursor->valor(0).toInt(), 2);
            }
        }
    }

    // Canceled after the last row, before the file takes its place: the file that was there stays and nothing is left over.
    void cancelarNoFimMantemOArquivoAntigo() {
        const QString pasta = arquivo("saidas");
        QVERIFY(QDir().mkpath(pasta));
        const QStringList nomes{QStringLiteral("a.csv"), QStringLiteral("a.xlsx"), QStringLiteral("a.duckdb"), QStringLiteral("a.sqlite")};
        for (const QString& nome : nomes) {
            QFile antigo(QDir(pasta).filePath(nome));
            QVERIFY(antigo.open(QIODevice::WriteOnly) && antigo.write("antigo") == 6);
        }
        QString erro;
        for (const QString& nome : nomes) {
            const TokenCancelamento token = TokenCancelamento::criar();
            mdb2sql::testes::CursorCanceladoNoFim cursor(token);
            QVERIFY2(!exportarCursorFormato(QStringLiteral("a"), cursor, QDir(pasta).filePath(nome), QLatin1Char(','), true, token, &erro),
                     qPrintable(nome));
            QCOMPARE(erro, mdb2sql::t("error.export_cancelled"));
        }
        const QString banco = arquivo("aberto.sqlite");
        criarBancoSql(banco, {QStringLiteral("CREATE TABLE a (x TEXT)")});
        CatalogoSqlite sqlite;
        QVERIFY(sqlite.abrir(banco));
        const TokenCancelamento token = TokenCancelamento::criar();
        const auto abrir = [&token](IMotorBanco&, const QString&) { return std::make_unique<mdb2sql::testes::CursorCanceladoNoFim>(token); };
        QVERIFY(!exportarConjunto(sqlite, {QStringLiteral("a")}, abrir, pasta, token, {}, &erro)); // a folder of CSV
        for (const QString& nome : nomes) {
            QCOMPARE(lerArquivo(QDir(pasta).filePath(nome)), QByteArray("antigo"));
        }
        QCOMPARE(QDir(pasta).entryList(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden).size(), nomes.size());
    }

    // A view that cannot be read is left out of the schema of the whole file, and the window is told which one.
    void schemaDoBancoSaiSemAViewQuebrada() {
        const QString banco = arquivo("schema.sqlite");
        criarBancoSql(banco, {QStringLiteral("CREATE TABLE t (id INTEGER)"), QStringLiteral("CREATE TABLE apagada (id INTEGER)"),
                              QStringLiteral("CREATE VIEW v_ruim AS SELECT * FROM apagada"), QStringLiteral("DROP TABLE apagada")});
        ControladorBanco controlador;
        QSignalSpy aberto(&controlador, &ControladorBanco::bancoAberto);
        QSignalSpy naoLida(&controlador, &ControladorBanco::tabelaNaoLida);
        QSignalSpy exportado(&controlador, &ControladorBanco::exportacaoConcluida);
        controlador.abrirBanco(banco);
        QVERIFY(aberto.wait(kEsperaMs));
        const QString csv = arquivo("schema.csv");
        controlador.exportarEsquemaDoBanco({QStringLiteral("t"), QStringLiteral("v_ruim")}, QStringLiteral("x"), csv);
        QVERIFY(exportado.wait(kEsperaMs));
        QVERIFY2(exportado.at(0).at(1).toBool(), qPrintable(exportado.at(0).at(2).toString()));
        QCOMPARE(lerArquivo(csv), QByteArray("\xEF\xBB\xBF" "Tabela,Coluna,Tipo,Aceita nulo\r\nt,id,INTEGER,Sim\r\n"));
        QCOMPARE(naoLida.size(), 1);
        QCOMPARE(naoLida.at(0).at(0).toString(), QStringLiteral("v_ruim"));
    }

    // Every query that only reads runs in DuckDB, whatever its first word; the functions that write or change the engine do not,
    // also inside a list.
    void duckDbAceitaAsOutrasLeituras() {
        const QString banco = arquivo("leituras.duckdb");
        criarBancoDuck(banco, QStringLiteral("CREATE TABLE t (x INTEGER, g VARCHAR); INSERT INTO t VALUES (1, 'a'), (2, 'b')"));
        CatalogoDuckDb duck;
        QVERIFY(duck.abrir(banco));
        for (const char* sql : {"FROM t", "SUMMARIZE t", "VALUES (1), (2)", "TABLE t", "(SELECT 1) UNION ALL (SELECT 2)",
                                "PIVOT t ON g USING count(*)", "SELECT [[1, 2], [3, 4]] AS l, 'a]b' AS c", "EXPLAIN FROM t"}) {
            const auto pagina = duck.executarSqlSomenteLeitura(QLatin1StringView(sql), 10);
            QVERIFY2(pagina && !pagina->linhas.isEmpty(), qPrintable(QLatin1StringView(sql) + QStringLiteral(": ") + duck.erro()));
            const auto cursor = duck.abrirCursorSql(QLatin1StringView(sql));
            QVERIFY2(cursor && cursor->proximo(), qPrintable(QLatin1StringView(sql) + QStringLiteral(": ") + duck.erro()));
        }
        for (const char* sql : {"SELECT [query('SELECT 1')]", "FROM query('SELECT 1')", "SELECT * FROM checkpoint()", "FROM force_checkpoint()",
                                "SELECT * FROM enable_logging(storage='stdout')", "FROM disable_profiling()", "FROM truncate_duckdb_logs()",
                                "(DROP TABLE t)", "((SELECT 1); DROP TABLE t)", "FROM t; DROP TABLE t", "INSERT INTO t VALUES (3, 'c')",
                                "VALUES (1); DELETE FROM t", "CALL enable_logging()", "COPY t TO 'x.csv'"}) {
            QVERIFY2(!mdb2sql::ehConsultaSomenteLeitura(QLatin1StringView(sql), nullptr, mdb2sql::DialetoSql::DuckDb), sql);
        }
        QCOMPARE(mdb2sql::separarInstrucoes(QStringLiteral("SELECT [[1, 2]] AS l; SELECT ['a;]']"), mdb2sql::DialetoSql::DuckDb),
                 (QStringList{QStringLiteral("SELECT [[1, 2]] AS l"), QStringLiteral("SELECT ['a;]']")}));
    }

    // Rows with the same sort value, and the ones a filter finds through an index, come in the order of the table: in the
    // grid and in the exported file.
    void desempatePelaLinhaNosDoisMotores() {
        const QString sqlite = arquivo("indice.sqlite");
        criarBancoSql(sqlite, {QStringLiteral("CREATE TABLE t (id INTEGER, a TEXT, b TEXT)"), QStringLiteral("CREATE INDEX i ON t (a, b)"),
                               QStringLiteral("INSERT INTO t VALUES (1, 'x', 'z'), (2, 'x', 'm'), (3, 'x', 'a'), (4, 'y', 'b')")});
        CatalogoSqlite motorSqlite;
        QVERIFY(motorSqlite.abrir(sqlite));
        ConsultaPagina filtrada{.tabela = QStringLiteral("t"), .filtros = {FiltroValor{QStringLiteral("a"), QStringLiteral("x"), {}, false}}};
        const QStringList daTabela{QStringLiteral("1"), QStringLiteral("2"), QStringLiteral("3")};
        for (const QString& ordem : {QString(), QStringLiteral("a")}) {
            filtrada.colunaOrdem = ordem;
            QCOMPARE(colunaDaPagina(motorSqlite.paginaTabela(filtrada), 0), daTabela);
            const auto cursor = motorSqlite.abrirCursorConsulta(filtrada);
            QVERIFY(cursor && cursor->proximo());
            QCOMPARE(cursor->valor(0).toInt(), 1);
        }

        const QString duck = arquivo("empates_arquivo.duckdb");
        criarBancoDuck(duck, QStringLiteral("CREATE TABLE t AS SELECT range AS id, range % 3 AS g FROM range(300000)"));
        CatalogoDuckDb motorDuck;
        QVERIFY(motorDuck.abrir(duck));
        const auto cursor = motorDuck.abrirCursorConsulta({.tabela = QStringLiteral("t"), .colunaOrdem = QStringLiteral("g")});
        QVERIFY(cursor);
        int foraDaOrdem = 0;
        for (qint64 antes = -1, grupo = 0; cursor->proximo(); antes = cursor->valor(0).toLongLong(), grupo = cursor->valor(1).toLongLong()) {
            foraDaOrdem += cursor->valor(1).toLongLong() == grupo && cursor->valor(0).toLongLong() < antes ? 1 : 0;
        }
        QCOMPARE(foraDaOrdem, 0);
    }

    // The line break of Windows stays whole in Excel (a raw CR is lost by whoever reads the XML), and an empty binary is not NULL.
    void quebraDeLinhaNoExcelEBinarioVazio() {
        QByteArray xml;
        int largura = 0;
        anexarCelulaXlsx(xml, 0, 2, QStringLiteral("a\r\nb\u0001"), {}, largura);
        QVERIFY2(xml.contains("a_x000D_\nb_x0001_"), xml.constData());

        const QString banco = arquivo("vazio.sqlite");
        criarBancoSql(banco, {QStringLiteral("CREATE TABLE t (id INTEGER, b BLOB)"), QStringLiteral("INSERT INTO t VALUES (1, X''), (2, NULL)")});
        CatalogoSqlite sqlite;
        QVERIFY(sqlite.abrir(banco));
        const auto pagina = sqlite.paginaTabela({.tabela = QStringLiteral("t")});
        const FiltroValor vazio{QStringLiteral("b"), pagina->linhas.at(0).at(1), {}, false};
        QCOMPARE(colunaDaPagina(sqlite.paginaTabela({.tabela = QStringLiteral("t"), .filtros = {vazio}}), 0), QStringList{QStringLiteral("1")});
        const QString destino = arquivo("vazio_saida.sqlite");
        QString erro;
        QVERIFY2(exportarPaginaFormato(QStringLiteral("t"), *pagina, destino, QLatin1Char(','), true, {}, &erro), qPrintable(erro));
        CatalogoSqlite lido;
        QVERIFY(lido.abrir(destino));
        QCOMPARE(colunaComoTexto(lido, QStringLiteral("SELECT typeof(b) FROM t ORDER BY id")), (QStringList{QStringLiteral("blob"), QStringLiteral("null")}));
    }

    // A file with an extension of no format is SQLite, what Save writes with it: in every export.
    void extensaoDesconhecidaEIgualEmTodoLugar() {
        QVERIFY(mdb2sql::formatoDaExtensao(QStringLiteral("DB3")) == mdb2sql::FormatoArquivo::Sqlite); // the open window lists it
        const QString banco = arquivo("ext.sqlite");
        criarBancoSql(banco, {QStringLiteral("CREATE TABLE t (x TEXT)"), QStringLiteral("INSERT INTO t VALUES ('a')")});
        CatalogoSqlite sqlite;
        QVERIFY(sqlite.abrir(banco));
        const auto pagina = sqlite.paginaTabela({.tabela = QStringLiteral("t")});
        const auto inteira = [](IMotorBanco& motor, const QString& tabela) { return motor.abrirCursorVarredura(tabela, nullptr); };
        QString erro;
        QVERIFY2(exportarPaginaFormato(QStringLiteral("t"), *pagina, arquivo("um.bak"), QLatin1Char(','), true, {}, &erro), qPrintable(erro));
        QVERIFY2(exportarPaginasFormato({{QStringLiteral("t"), *pagina}}, arquivo("dois.bak"), {}, &erro), qPrintable(erro));
        QVERIFY2(exportarConjunto(sqlite, {QStringLiteral("t")}, inteira, arquivo("tres.bak"), {}, {}, &erro), qPrintable(erro));
        for (const char* nome : {"um.bak", "dois.bak", "tres.bak"}) {
            QVERIFY2(lerArquivo(arquivo(nome)).startsWith("SQLite format 3"), nome);
        }
    }

    // Both ends of the calendar ("infinity") and the years before Christ: the text of DuckDB, in the grid, in the SQL tab, in the
    // value filter and in the files, and the column keeps its type. The library throws on the ends and the program closed.
    void extremosDeDataDoDuckDb() {
        const QString banco = arquivo("extremos.duckdb");
        criarBancoDuck(banco, QStringLiteral(
            "CREATE TABLE t (i INTEGER, d DATE, ts TIMESTAMP, s TIMESTAMP_S, ms TIMESTAMP_MS, ns TIMESTAMP_NS, tz TIMESTAMPTZ);"
            "INSERT INTO t VALUES (1, 'infinity', 'infinity', 'infinity', 'infinity', 'infinity', 'infinity'),"
            " (2, '-infinity', '-infinity', '-infinity', '-infinity', '-infinity', '-infinity'),"
            " (3, '0044-03-15 (BC)', '0044-03-15 (BC) 01:02:03', '0001-01-01 (BC)', '290309-12-22 (BC)', NULL, '0044-03-15 (BC)'),"
            " (4, '2020-01-02', '2020-01-02 03:04:05.5', '2020-01-02 03:04:05', '2020-01-02 03:04:05.25', '2020-01-02 03:04:05.123456789', '2020-01-02'),"
            " (5, '12000-02-03', '294247-01-10 04:00:54.775806', '12000-02-03', '12000-02-03', NULL, '12000-02-03');"
            "CREATE TABLE e AS SELECT i, d, ts FROM t WHERE i < 5"));
        CatalogoDuckDb duck;
        QVERIFY(duck.abrir(banco));
        const auto grade = duck.paginaTabela({.tabela = QStringLiteral("t")});
        const auto sql = duck.executarSqlSomenteLeitura(QStringLiteral("SELECT * FROM t"), 10);
        QVERIFY(grade && sql);
        for (int c = 1; c < grade->colunas.size(); ++c) {
            const QStringList esperados =
                colunaComoTexto(duck, QStringLiteral("SELECT CAST(%1 AS VARCHAR) FROM t ORDER BY i").arg(grade->colunas.at(c)));
            QCOMPARE(esperados.mid(0, 2), (QStringList{QStringLiteral("infinity"), QStringLiteral("-infinity")}));
            QCOMPARE(colunaDaPagina(grade, c), esperados);
            QCOMPARE(colunaDaPagina(sql, c), esperados);
            const FiltroValor filtro{grade->colunas.at(c), grade->linhas.at(1).at(c), {}, false};
            QCOMPARE(colunaDaPagina(duck.paginaTabela({.tabela = QStringLiteral("t"), .filtros = {filtro}}), 0), QStringList{QStringLiteral("2")});
        }
        const QString saida = arquivo("extremos_saida.duckdb");
        QString erro;
        QVERIFY2(exportarBancoDuckDb(duck, saida, {}, {}, &erro), qPrintable(erro));
        CatalogoDuckDb lido;
        QVERIFY(lido.abrir(saida));
        QCOMPARE(tiposDaTabela(lido, QStringLiteral("e")).mid(1), (QStringList{QStringLiteral("DATE"), QStringLiteral("TIMESTAMP")}));
        const auto deVolta = lido.paginaTabela({.tabela = QStringLiteral("e")});
        QCOMPARE(colunaDaPagina(deVolta, 1), colunaDaPagina(grade, 1).mid(0, 4));
        QCOMPARE(colunaDaPagina(deVolta, 2), colunaDaPagina(grade, 2).mid(0, 4));
        const QString csv = arquivo("extremos.csv");
        QVERIFY2(exportarPaginaFormato(QStringLiteral("t"), *grade, csv, QLatin1Char(','), false, {}, &erro), qPrintable(erro));
        QVERIFY2(lerArquivo(csv).contains("1,infinity,infinity,infinity,infinity,infinity,infinity\r\n"), lerArquivo(csv).constData());
    }

private:
    [[nodiscard]] QString arquivo(const QString& nome) const { return dir_->filePath(nome); }
    [[nodiscard]] QString arquivo(const char* nome) const { return dir_->filePath(QLatin1StringView(nome)); }

    std::unique_ptr<QTemporaryDir> dir_;
};

QTEST_MAIN(RegressaoDadosTests)
#include "RegressaoDadosTests.moc"
