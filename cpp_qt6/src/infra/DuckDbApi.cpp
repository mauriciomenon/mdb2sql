#include "infra/DuckDbApi.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QLibrary>
#include <QStringList>

namespace mdb2sql {

    namespace {

        constexpr uint32_t kTamanhoInlineDuckDb = 12;

        QStringList candidatosBibliotecaDuckDb() {
            QStringList lista;
            const QString envPath = qEnvironmentVariable("MDB2SQL_DUCKDB_DLL").trimmed();
            if (!envPath.isEmpty()) {
                lista.append(envPath);
            }
            const QString appDir = QCoreApplication::applicationDirPath();
            if (!appDir.isEmpty()) {
#if defined(Q_OS_WIN)
                lista.append(QDir(appDir).filePath(QStringLiteral("duckdb.dll")));
                lista.append(QDir(appDir).filePath(QStringLiteral("libduckdb.dll")));
#elif defined(Q_OS_MACOS)
                lista.append(QDir(appDir).filePath(QStringLiteral("libduckdb.dylib")));
                lista.append(QDir(appDir).filePath(QStringLiteral("../Frameworks/libduckdb.dylib")));
#else
                lista.append(QDir(appDir).filePath(QStringLiteral("libduckdb.so")));
                lista.append(QDir(appDir).filePath(QStringLiteral("libduckdb.so.1")));
                lista.append(QDir(appDir).filePath(QStringLiteral("libduckdb.so.0")));
                lista.append(QDir(appDir).filePath(QStringLiteral("../lib/libduckdb.so")));
                lista.append(QDir(appDir).filePath(QStringLiteral("../lib/libduckdb.so.1")));
                lista.append(QDir(appDir).filePath(QStringLiteral("../lib/libduckdb.so.0")));
#endif
            }
#if !defined(Q_OS_WIN)
            lista.append(QStringLiteral("duckdb"));
#if !defined(Q_OS_MACOS)
            lista.append(QStringLiteral("libduckdb.so.1"));
            lista.append(QStringLiteral("libduckdb.so.0"));
#endif
#endif
            return lista;
        }

        template <typename Fn>
        bool resolverSimbolo(QLibrary& lib, const char* nome, Fn& destino, QString& erroOut) {
            QFunctionPointer ptr = lib.resolve(nome);
            if (!ptr) {
                erroOut = QStringLiteral("Simbolo '%1' ausente na biblioteca DuckDB (%2)")
                              .arg(QLatin1StringView(nome), lib.fileName());
                return false;
            }
            destino = reinterpret_cast<Fn>(ptr);
            return true;
        }

    } // namespace

    const DuckDbApi& DuckDbApi::instancia() {
        static const DuckDbApi api;
        return api;
    }

    DuckDbApi::DuckDbApi() {
        auto* lib = new QLibrary();
        // Prevent symbol interposition (e.g. DuckDB's bundled ICU/zstd colliding with Qt6's system libs on ELF).
        lib->setLoadHints(QLibrary::DeepBindHint | QLibrary::PreventUnloadHint);
        bool abriu = false;
        QString ultimoErro;
        for (const QString& cand : candidatosBibliotecaDuckDb()) {
            lib->setFileName(cand);
            if (lib->load()) {
                abriu = true;
                caminho_ = lib->fileName();
                break;
            }
            ultimoErro = lib->errorString();
        }
        if (!abriu) {
            erro_ = QStringLiteral("Biblioteca dinamica DuckDB nao encontrada (%1)")
                        .arg(ultimoErro.isEmpty() ? QStringLiteral("duckdb.dll") : ultimoErro);
            delete lib;
            return;
        }

        const bool ok =
            resolverSimbolo(*lib, "duckdb_library_version", library_version, erro_) &&
            resolverSimbolo(*lib, "duckdb_free", free_mem, erro_) &&
            resolverSimbolo(*lib, "duckdb_create_config", create_config, erro_) &&
            resolverSimbolo(*lib, "duckdb_set_config", set_config, erro_) &&
            resolverSimbolo(*lib, "duckdb_destroy_config", destroy_config, erro_) &&
            resolverSimbolo(*lib, "duckdb_open_ext", open_ext, erro_) &&
            resolverSimbolo(*lib, "duckdb_close", close_db, erro_) &&
            resolverSimbolo(*lib, "duckdb_connect", connect_db, erro_) &&
            resolverSimbolo(*lib, "duckdb_disconnect", disconnect_db, erro_) &&
            resolverSimbolo(*lib, "duckdb_interrupt", interrupt, erro_) &&
            resolverSimbolo(*lib, "duckdb_query", query, erro_) &&
            resolverSimbolo(*lib, "duckdb_destroy_result", destroy_result, erro_) &&
            resolverSimbolo(*lib, "duckdb_result_error", result_error, erro_) &&
            resolverSimbolo(*lib, "duckdb_column_count", column_count, erro_) &&
            resolverSimbolo(*lib, "duckdb_column_name", column_name, erro_) &&
            resolverSimbolo(*lib, "duckdb_column_type", column_type, erro_) &&
            resolverSimbolo(*lib, "duckdb_column_logical_type", column_logical_type, erro_) &&
            resolverSimbolo(*lib, "duckdb_decimal_width", decimal_width, erro_) &&
            resolverSimbolo(*lib, "duckdb_decimal_scale", decimal_scale, erro_) &&
            resolverSimbolo(*lib, "duckdb_decimal_internal_type", decimal_internal_type, erro_) &&
            resolverSimbolo(*lib, "duckdb_destroy_logical_type", destroy_logical_type, erro_) &&
            resolverSimbolo(*lib, "duckdb_from_date", from_date, erro_) &&
            resolverSimbolo(*lib, "duckdb_from_time", from_time, erro_) &&
            resolverSimbolo(*lib, "duckdb_from_timestamp", from_timestamp, erro_) &&
            resolverSimbolo(*lib, "duckdb_hugeint_to_double", hugeint_to_double, erro_) &&
            resolverSimbolo(*lib, "duckdb_uhugeint_to_double", uhugeint_to_double, erro_) &&
            resolverSimbolo(*lib, "duckdb_decimal_to_double", decimal_to_double, erro_) &&
            resolverSimbolo(*lib, "duckdb_fetch_chunk", fetch_chunk, erro_) &&
            resolverSimbolo(*lib, "duckdb_destroy_data_chunk", destroy_data_chunk, erro_) &&
            resolverSimbolo(*lib, "duckdb_data_chunk_get_size", data_chunk_get_size, erro_) &&
            resolverSimbolo(*lib, "duckdb_data_chunk_get_vector", data_chunk_get_vector, erro_) &&
            resolverSimbolo(*lib, "duckdb_vector_get_data", vector_get_data, erro_) &&
            resolverSimbolo(*lib, "duckdb_vector_get_validity", vector_get_validity, erro_) &&
            resolverSimbolo(*lib, "duckdb_validity_row_is_valid", validity_row_is_valid, erro_) &&
            resolverSimbolo(*lib, "duckdb_prepare", prepare, erro_) &&
            resolverSimbolo(*lib, "duckdb_destroy_prepare", destroy_prepare, erro_) &&
            resolverSimbolo(*lib, "duckdb_prepare_error", prepare_error, erro_) &&
            resolverSimbolo(*lib, "duckdb_prepared_statement_type", prepared_statement_type, erro_) &&
            resolverSimbolo(*lib, "duckdb_bind_boolean", bind_boolean, erro_) &&
            resolverSimbolo(*lib, "duckdb_bind_varchar_length", bind_varchar_length, erro_) &&
            resolverSimbolo(*lib, "duckdb_bind_int64", bind_int64, erro_) &&
            resolverSimbolo(*lib, "duckdb_bind_uint64", bind_uint64, erro_) &&
            resolverSimbolo(*lib, "duckdb_bind_double", bind_double, erro_) &&
            resolverSimbolo(*lib, "duckdb_bind_blob", bind_blob, erro_) &&
            resolverSimbolo(*lib, "duckdb_bind_null", bind_null, erro_) &&
            resolverSimbolo(*lib, "duckdb_execute_prepared", execute_prepared, erro_) &&
            resolverSimbolo(*lib, "duckdb_pending_prepared_streaming", pending_prepared_streaming, erro_) &&
            resolverSimbolo(*lib, "duckdb_destroy_pending", destroy_pending, erro_) &&
            resolverSimbolo(*lib, "duckdb_pending_error", pending_error, erro_) &&
            resolverSimbolo(*lib, "duckdb_execute_pending", execute_pending, erro_) &&
            resolverSimbolo(*lib, "duckdb_appender_create", appender_create, erro_) &&
            resolverSimbolo(*lib, "duckdb_appender_flush", appender_flush, erro_) &&
            resolverSimbolo(*lib, "duckdb_appender_destroy", appender_destroy, erro_) &&
            resolverSimbolo(*lib, "duckdb_appender_end_row", appender_end_row, erro_) &&
            resolverSimbolo(*lib, "duckdb_appender_error", appender_error, erro_) &&
            resolverSimbolo(*lib, "duckdb_append_null", append_null, erro_) &&
            resolverSimbolo(*lib, "duckdb_append_bool", append_bool, erro_) &&
            resolverSimbolo(*lib, "duckdb_append_int64", append_int64, erro_) &&
            resolverSimbolo(*lib, "duckdb_append_uint64", append_uint64, erro_) &&
            resolverSimbolo(*lib, "duckdb_append_double", append_double, erro_) &&
            resolverSimbolo(*lib, "duckdb_append_varchar_length", append_varchar_length, erro_) &&
            resolverSimbolo(*lib, "duckdb_append_blob", append_blob, erro_);

        if (!ok) {
            lib->unload();
            delete lib;
            return;
        }
        // Intentionally leaked process-lifetime QLibrary so DuckDB background cleanup stays valid until exit.
        carregada_ = true;
    }

    QString DuckDbApi::versao() const {
        if (!carregada_ || !library_version) {
            return {};
        }
        const char* v = library_version();
        return v ? QString::fromUtf8(v) : QString();
    }

    QString DuckDbApi::decodificarString(const duckdb_string_t_c& str) {
        const uint32_t len = str.value.inlined.length;
        const char* dados =
            (len <= kTamanhoInlineDuckDb) ? str.value.inlined.inlined : str.value.pointer.ptr;
        return QString::fromUtf8(dados, static_cast<qsizetype>(len));
    }

    QByteArray DuckDbApi::decodificarBlob(const duckdb_string_t_c& str) {
        const uint32_t len = str.value.inlined.length;
        const char* dados =
            (len <= kTamanhoInlineDuckDb) ? str.value.inlined.inlined : str.value.pointer.ptr;
        return QByteArray(dados, static_cast<qsizetype>(len));
    }

    bool DuckDbApi::ehTipoNumericoDuckDb(duckdb_type_c tipo) {
        switch (tipo) {
            case DUCKDB_TYPE_TINYINT_C:
            case DUCKDB_TYPE_SMALLINT_C:
            case DUCKDB_TYPE_INTEGER_C:
            case DUCKDB_TYPE_BIGINT_C:
            case DUCKDB_TYPE_UTINYINT_C:
            case DUCKDB_TYPE_USMALLINT_C:
            case DUCKDB_TYPE_UINTEGER_C:
            case DUCKDB_TYPE_UBIGINT_C:
            case DUCKDB_TYPE_FLOAT_C:
            case DUCKDB_TYPE_DOUBLE_C:
            case DUCKDB_TYPE_DECIMAL_C:
            case DUCKDB_TYPE_HUGEINT_C:
            case DUCKDB_TYPE_UHUGEINT_C:
                return true;
            default:
                return false;
        }
    }

} // namespace mdb2sql
