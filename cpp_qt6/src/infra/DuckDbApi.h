// Dynamic loader for DuckDB's pure C API (duckdb.dll / libduckdb.so / libduckdb.dylib).
// Avoids static-library ABI coupling between MSVC-built DuckDB releases and MinGW/Clang/MSVC Qt kits.
#pragma once

#include <QByteArray>
#include <QString>

#include <cstdint>

namespace mdb2sql {

    using duckdb_idx_t = uint64_t;

    enum duckdb_state_c : int {
        DuckDBSuccessC = 0,
        DuckDBErrorC = 1
    };

    enum duckdb_type_c : int {
        DUCKDB_TYPE_INVALID_C = 0,
        DUCKDB_TYPE_BOOLEAN_C = 1,
        DUCKDB_TYPE_TINYINT_C = 2,
        DUCKDB_TYPE_SMALLINT_C = 3,
        DUCKDB_TYPE_INTEGER_C = 4,
        DUCKDB_TYPE_BIGINT_C = 5,
        DUCKDB_TYPE_UTINYINT_C = 6,
        DUCKDB_TYPE_USMALLINT_C = 7,
        DUCKDB_TYPE_UINTEGER_C = 8,
        DUCKDB_TYPE_UBIGINT_C = 9,
        DUCKDB_TYPE_FLOAT_C = 10,
        DUCKDB_TYPE_DOUBLE_C = 11,
        DUCKDB_TYPE_TIMESTAMP_C = 12,
        DUCKDB_TYPE_DATE_C = 13,
        DUCKDB_TYPE_TIME_C = 14,
        DUCKDB_TYPE_INTERVAL_C = 15,
        DUCKDB_TYPE_HUGEINT_C = 16,
        DUCKDB_TYPE_VARCHAR_C = 17,
        DUCKDB_TYPE_BLOB_C = 18,
        DUCKDB_TYPE_DECIMAL_C = 19,
        DUCKDB_TYPE_TIMESTAMP_S_C = 20,
        DUCKDB_TYPE_TIMESTAMP_MS_C = 21,
        DUCKDB_TYPE_TIMESTAMP_NS_C = 22,
        DUCKDB_TYPE_TIMESTAMP_TZ_C = 31,
        DUCKDB_TYPE_UHUGEINT_C = 32
    };

    // Exact values from DuckDB C API duckdb.h (enum duckdb_statement_type).
    enum duckdb_statement_type_c : int {
        DUCKDB_STATEMENT_INVALID_C = 0,
        DUCKDB_STATEMENT_SELECT_C = 1,
        DUCKDB_STATEMENT_EXPLAIN_C = 4,
        DUCKDB_STATEMENT_PRAGMA_C = 17,
        DUCKDB_STATEMENT_RELATION_C = 22,
        DUCKDB_STATEMENT_MULTI_C = 27 // a PIVOT without the list of its values
    };

    struct duckdb_database_c {
        void* internal_ptr = nullptr;
    };
    struct duckdb_connection_c {
        void* internal_ptr = nullptr;
    };
    struct duckdb_config_c {
        void* internal_ptr = nullptr;
    };
    struct duckdb_prepared_statement_c {
        void* internal_ptr = nullptr;
    };
    struct duckdb_pending_result_c {
        void* internal_ptr = nullptr;
    };
    struct duckdb_data_chunk_c {
        void* internal_ptr = nullptr;
    };
    struct duckdb_vector_c {
        void* internal_ptr = nullptr;
    };
    struct duckdb_appender_c {
        void* internal_ptr = nullptr;
    };
    struct duckdb_logical_type_c {
        void* internal_ptr = nullptr;
    };

    struct duckdb_date_c {
        int32_t days = 0;
    };
    struct duckdb_date_struct_c {
        int32_t year = 0;
        int8_t month = 0;
        int8_t day = 0;
    };
    struct duckdb_time_c {
        int64_t micros = 0;
    };
    struct duckdb_time_struct_c {
        int8_t hour = 0;
        int8_t min = 0;
        int8_t sec = 0;
        int32_t micros = 0;
    };
    struct duckdb_timestamp_c {
        int64_t micros = 0;
    };
    struct duckdb_timestamp_struct_c {
        duckdb_date_struct_c date;
        duckdb_time_struct_c time;
    };
    struct duckdb_hugeint_c {
        uint64_t lower = 0;
        int64_t upper = 0;
    };
    struct duckdb_uhugeint_c {
        uint64_t lower = 0;
        uint64_t upper = 0;
    };
    struct duckdb_decimal_c {
        uint8_t width = 0;
        uint8_t scale = 0;
        duckdb_hugeint_c value;
    };

    struct duckdb_result_c {
        duckdb_idx_t deprecated_column_count = 0;
        duckdb_idx_t deprecated_row_count = 0;
        duckdb_idx_t deprecated_rows_changed = 0;
        void* deprecated_columns = nullptr;
        char* deprecated_error_message = nullptr;
        void* internal_data = nullptr;
    };

    struct duckdb_string_t_c {
        union {
            struct {
                uint32_t length;
                char prefix[4];
                const char* ptr;
            } pointer;
            struct {
                uint32_t length;
                char inlined[12];
            } inlined;
        } value;
    };

    class DuckDbApi {
    public:
        static const DuckDbApi& instancia();

        [[nodiscard]] bool disponivel() const { return carregada_; }
        [[nodiscard]] const QString& caminhoBiblioteca() const { return caminho_; }
        [[nodiscard]] const QString& erroCarregamento() const { return erro_; }
        [[nodiscard]] QString versao() const;

        // C API function pointers (exact signatures from duckdb.h)
        const char* (*library_version)() = nullptr;
        void (*free_mem)(void*) = nullptr;

        duckdb_state_c (*create_config)(duckdb_config_c*) = nullptr;
        duckdb_state_c (*set_config)(duckdb_config_c, const char*, const char*) = nullptr;
        void (*destroy_config)(duckdb_config_c*) = nullptr;

        duckdb_state_c (*open_ext)(const char*, duckdb_database_c*, duckdb_config_c, char**) = nullptr;
        void (*close_db)(duckdb_database_c*) = nullptr;
        duckdb_state_c (*connect_db)(duckdb_database_c, duckdb_connection_c*) = nullptr;
        void (*disconnect_db)(duckdb_connection_c*) = nullptr;
        void (*interrupt)(duckdb_connection_c) = nullptr;

        duckdb_state_c (*query)(duckdb_connection_c, const char*, duckdb_result_c*) = nullptr;
        void (*destroy_result)(duckdb_result_c*) = nullptr;
        const char* (*result_error)(duckdb_result_c*) = nullptr;
        duckdb_idx_t (*column_count)(duckdb_result_c*) = nullptr;
        const char* (*column_name)(duckdb_result_c*, duckdb_idx_t) = nullptr;
        duckdb_type_c (*column_type)(duckdb_result_c*, duckdb_idx_t) = nullptr;
        duckdb_logical_type_c (*column_logical_type)(duckdb_result_c*, duckdb_idx_t) = nullptr;
        uint8_t (*decimal_width)(duckdb_logical_type_c) = nullptr;
        uint8_t (*decimal_scale)(duckdb_logical_type_c) = nullptr;
        duckdb_type_c (*decimal_internal_type)(duckdb_logical_type_c) = nullptr;
        void (*destroy_logical_type)(duckdb_logical_type_c*) = nullptr;

        duckdb_date_struct_c (*from_date)(duckdb_date_c) = nullptr;
        duckdb_time_struct_c (*from_time)(duckdb_time_c) = nullptr;
        duckdb_timestamp_struct_c (*from_timestamp)(duckdb_timestamp_c) = nullptr;
        double (*hugeint_to_double)(duckdb_hugeint_c) = nullptr;
        double (*uhugeint_to_double)(duckdb_uhugeint_c) = nullptr;
        double (*decimal_to_double)(duckdb_decimal_c) = nullptr;

        duckdb_data_chunk_c (*fetch_chunk)(duckdb_result_c) = nullptr;
        void (*destroy_data_chunk)(duckdb_data_chunk_c*) = nullptr;
        duckdb_idx_t (*data_chunk_get_size)(duckdb_data_chunk_c) = nullptr;
        duckdb_vector_c (*data_chunk_get_vector)(duckdb_data_chunk_c, duckdb_idx_t) = nullptr;
        void* (*vector_get_data)(duckdb_vector_c) = nullptr;
        uint64_t* (*vector_get_validity)(duckdb_vector_c) = nullptr;
        bool (*validity_row_is_valid)(uint64_t*, duckdb_idx_t) = nullptr;

        duckdb_state_c (*prepare)(duckdb_connection_c, const char*, duckdb_prepared_statement_c*) = nullptr;
        void (*destroy_prepare)(duckdb_prepared_statement_c*) = nullptr;
        const char* (*prepare_error)(duckdb_prepared_statement_c) = nullptr;
        duckdb_statement_type_c (*prepared_statement_type)(duckdb_prepared_statement_c) = nullptr;
        duckdb_state_c (*bind_boolean)(duckdb_prepared_statement_c, duckdb_idx_t, bool) = nullptr;
        duckdb_state_c (*bind_varchar_length)(duckdb_prepared_statement_c, duckdb_idx_t, const char*, duckdb_idx_t) = nullptr;
        duckdb_state_c (*bind_int64)(duckdb_prepared_statement_c, duckdb_idx_t, int64_t) = nullptr;
        duckdb_state_c (*bind_uint64)(duckdb_prepared_statement_c, duckdb_idx_t, uint64_t) = nullptr;
        duckdb_state_c (*bind_double)(duckdb_prepared_statement_c, duckdb_idx_t, double) = nullptr;
        duckdb_state_c (*bind_blob)(duckdb_prepared_statement_c, duckdb_idx_t, const void*, duckdb_idx_t) = nullptr;
        duckdb_state_c (*bind_null)(duckdb_prepared_statement_c, duckdb_idx_t) = nullptr;
        duckdb_state_c (*execute_prepared)(duckdb_prepared_statement_c, duckdb_result_c*) = nullptr;
        duckdb_state_c (*pending_prepared_streaming)(duckdb_prepared_statement_c, duckdb_pending_result_c*) = nullptr;
        void (*destroy_pending)(duckdb_pending_result_c*) = nullptr;
        const char* (*pending_error)(duckdb_pending_result_c) = nullptr;
        duckdb_state_c (*execute_pending)(duckdb_pending_result_c, duckdb_result_c*) = nullptr;

        duckdb_state_c (*appender_create)(duckdb_connection_c, const char*, const char*, duckdb_appender_c*) = nullptr;
        duckdb_state_c (*appender_flush)(duckdb_appender_c) = nullptr;
        duckdb_state_c (*appender_destroy)(duckdb_appender_c*) = nullptr;
        duckdb_state_c (*appender_end_row)(duckdb_appender_c) = nullptr;
        const char* (*appender_error)(duckdb_appender_c) = nullptr;
        duckdb_state_c (*append_null)(duckdb_appender_c) = nullptr;
        duckdb_state_c (*append_bool)(duckdb_appender_c, bool) = nullptr;
        duckdb_state_c (*append_int64)(duckdb_appender_c, int64_t) = nullptr;
        duckdb_state_c (*append_uint64)(duckdb_appender_c, uint64_t) = nullptr;
        duckdb_state_c (*append_double)(duckdb_appender_c, double) = nullptr;
        duckdb_state_c (*append_varchar_length)(duckdb_appender_c, const char*, duckdb_idx_t) = nullptr;
        duckdb_state_c (*append_blob)(duckdb_appender_c, const void*, duckdb_idx_t) = nullptr;

        static QString decodificarString(const duckdb_string_t_c& str);
        static QByteArray decodificarBlob(const duckdb_string_t_c& str);
        static bool ehTipoNumericoDuckDb(duckdb_type_c tipo);

    private:
        DuckDbApi();

        bool carregada_ = false;
        QString caminho_;
        QString erro_;
    };

} // namespace mdb2sql
