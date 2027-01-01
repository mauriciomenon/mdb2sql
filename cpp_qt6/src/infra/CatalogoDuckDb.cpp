#include "infra/CatalogoDuckDb.h"

#include "dominio/Arquivos.h"
#include "dominio/Formatacao.h"
#include "dominio/Idioma.h"
#include "dominio/ValidadorSql.h"
#include "infra/ClausulasSql.h"
#include "infra/LinhasMarcadas.h"
#include "infra/Exportador.h"

#include <QDir>
#include <QFileInfo>

#include <algorithm>
#include <limits>

namespace mdb2sql {

    namespace {

        constexpr int kMaxPalavraInicial = 8; // DESCRIBE, the longest first word checked

        struct MetaDecimalDuck {
            uint8_t width = 0;
            uint8_t scale = 0;
            duckdb_type_c interno = DUCKDB_TYPE_INVALID_C;
        };

        bool vincularParametroDuckDb(const DuckDbApi& api, duckdb_prepared_statement_c stmt,
                                     duckdb_idx_t idx1Based, const QVariant& val) {
            if (!val.isValid() || val.isNull()) {
                return api.bind_null(stmt, idx1Based) == DuckDBSuccessC;
            }
            switch (val.typeId()) {
                case QMetaType::Bool:
                    return api.bind_boolean(stmt, idx1Based, val.toBool()) == DuckDBSuccessC;
                case QMetaType::Int:
                case QMetaType::LongLong:
                    return api.bind_int64(stmt, idx1Based, val.toLongLong()) == DuckDBSuccessC;
                case QMetaType::UInt:
                case QMetaType::ULongLong:
                    return api.bind_uint64(stmt, idx1Based, val.toULongLong()) == DuckDBSuccessC;
                case QMetaType::Double:
                case QMetaType::Float:
                    return api.bind_double(stmt, idx1Based, val.toDouble()) == DuckDBSuccessC;
                case QMetaType::QByteArray: {
                    const QByteArray b = val.toByteArray();
                    return api.bind_blob(stmt, idx1Based, b.constData(),
                                         static_cast<duckdb_idx_t>(b.size())) == DuckDBSuccessC;
                }
                default: {
                    const QByteArray u = val.toString().toUtf8();
                    return api.bind_varchar_length(stmt, idx1Based, u.constData(),
                                                   static_cast<duckdb_idx_t>(u.size())) ==
                           DuckDBSuccessC;
                }
            }
        }

        bool executarComandoSimples(const DuckDbApi& api, duckdb_connection_c conn,
                                    const QString& sql, QString* erroOut = nullptr) {
            const QByteArray utf8 = sql.toUtf8();
            duckdb_result_c res{};
            const duckdb_state_c st = api.query(conn, utf8.constData(), &res);
            if (st != DuckDBSuccessC && erroOut) {
                const char* msg = api.result_error(&res);
                *erroOut = resumirErroMotor(msg ? QString::fromUtf8(msg)
                                                : t("error.duck_run"));
            }
            api.destroy_result(&res);
            return st == DuckDBSuccessC;
        }

        // DuckDB keeps "infinity" in the two ends of the number, and its library throws when asked for their date. Empty: a date.
        template <typename T>
        QString infinitoDuck(T valor) {
            constexpr T kInfinito = (std::numeric_limits<T>::max)();
            return valor == kInfinito    ? QStringLiteral("infinity")
                   : valor == -kInfinito ? QStringLiteral("-infinity")
                                         : QString();
        }

        QString formatarDataDuck(const duckdb_date_struct_c& d) {
            const bool antesDeCristo = d.year <= 0; // the year 0 is 1 BC
            return QStringLiteral("%1-%2-%3%4")
                .arg(antesDeCristo ? 1 - d.year : d.year, 4, 10, QLatin1Char('0'))
                .arg(static_cast<int>(d.month), 2, 10, QLatin1Char('0'))
                .arg(static_cast<int>(d.day), 2, 10, QLatin1Char('0'))
                .arg(antesDeCristo ? QStringLiteral(" (BC)") : QString());
        }

        QString formatarHoraDuck(const duckdb_time_struct_c& t) {
            QString base = QStringLiteral("%1:%2:%3")
                               .arg(static_cast<int>(t.hour), 2, 10, QLatin1Char('0'))
                               .arg(static_cast<int>(t.min), 2, 10, QLatin1Char('0'))
                               .arg(static_cast<int>(t.sec), 2, 10, QLatin1Char('0'));
            if (t.micros > 0) {
                QString frac = QStringLiteral("%1").arg(t.micros, 6, 10, QLatin1Char('0'));
                while (frac.endsWith(QLatin1Char('0'))) {
                    frac.chop(1);
                }
                base.append(QLatin1Char('.'));
                base.append(frac);
            }
            return base;
        }

        QString formatarTimestampDuck(const DuckDbApi& api, int64_t valor, int64_t microsPorUnidade) {
            if (const QString infinito = infinitoDuck(valor); !infinito.isEmpty()) {
                return infinito;
            }
            const duckdb_timestamp_struct_c ts = api.from_timestamp({valor * microsPorUnidade});
            return formatarDataDuck(ts.date) + QLatin1Char(' ') + formatarHoraDuck(ts.time);
        }

        QString formatarTimestampNsDuck(const DuckDbApi& api, int64_t ns) {
            if (const QString infinito = infinitoDuck(ns); !infinito.isEmpty()) {
                return infinito;
            }
            // Floor division toward -inf so negative pre-1970 timestamps keep positive sub-second ns.
            int64_t micros = ns / 1000LL;
            int64_t remNs = ns % 1000LL;
            if (remNs < 0) {
                --micros;
                remNs += 1000LL;
            }
            const duckdb_timestamp_struct_c ts = api.from_timestamp({micros});
            QString base = QStringLiteral("%1 %2:%3:%4")
                               .arg(formatarDataDuck(ts.date))
                               .arg(static_cast<int>(ts.time.hour), 2, 10, QLatin1Char('0'))
                               .arg(static_cast<int>(ts.time.min), 2, 10, QLatin1Char('0'))
                               .arg(static_cast<int>(ts.time.sec), 2, 10, QLatin1Char('0'));
            const qint64 totalNs = static_cast<qint64>(ts.time.micros) * 1000LL + remNs;
            if (totalNs > 0) {
                QString frac = QStringLiteral("%1").arg(totalNs, 9, 10, QLatin1Char('0'));
                while (frac.endsWith(QLatin1Char('0'))) {
                    frac.chop(1);
                }
                base.append(QLatin1Char('.'));
                base.append(frac);
            }
            return base;
        }

        QString formatarUint128Decimal(uint64_t upper, uint64_t lower) {
            if (upper == 0) {
                return QString::number(static_cast<qulonglong>(lower));
            }
            // Repeatedly divide 128-bit unsigned (upper:lower) by 10^9 into base-10^9 chunks.
            constexpr uint64_t kBase = 1000000000ULL;
            uint32_t w[4] = {
                static_cast<uint32_t>(upper >> 32U),
                static_cast<uint32_t>(upper & 0xFFFFFFFFULL),
                static_cast<uint32_t>(lower >> 32U),
                static_cast<uint32_t>(lower & 0xFFFFFFFFULL),
            };
            QList<uint32_t> grupos;
            while (w[0] != 0 || w[1] != 0 || w[2] != 0 || w[3] != 0) {
                uint64_t rem = 0;
                for (uint32_t& parte : w) {
                    const uint64_t cur = (rem << 32U) | parte;
                    parte = static_cast<uint32_t>(cur / kBase);
                    rem = cur % kBase;
                }
                grupos.append(static_cast<uint32_t>(rem));
            }
            QString out = QString::number(grupos.last());
            for (qsizetype i = grupos.size() - 2; i >= 0; --i) {
                out.append(QStringLiteral("%1").arg(grupos.at(i), 9, 10, QLatin1Char('0')));
            }
            return out;
        }

        QString formatarHugeintDecimal(const duckdb_hugeint_c& h) {
            if (h.upper >= 0) {
                return formatarUint128Decimal(static_cast<uint64_t>(h.upper), h.lower);
            }
            // Two's complement negation of 128-bit signed integer without UB on INT128_MIN.
            const uint64_t invLower = ~h.lower + 1ULL;
            const uint64_t invUpper = ~static_cast<uint64_t>(h.upper) + (invLower == 0 ? 1ULL : 0ULL);
            return QLatin1Char('-') + formatarUint128Decimal(invUpper, invLower);
        }

        QString formatarDecimalExato(const duckdb_decimal_c& dec) {
            const bool neg = dec.value.upper < 0;
            QString digitos = formatarHugeintDecimal(dec.value);
            if (neg) {
                digitos.remove(0, 1);
            }
            if (dec.scale > 0) {
                const int esc = static_cast<int>(dec.scale);
                if (digitos.size() <= esc) {
                    digitos.prepend(QString(esc - digitos.size() + 1, QLatin1Char('0')));
                }
                digitos.insert(digitos.size() - esc, QLatin1Char('.'));
            }
            return neg ? (QLatin1Char('-') + digitos) : digitos;
        }

        duckdb_hugeint_c int64ParaHugeint(int64_t v) {
            duckdb_hugeint_c h{};
            h.lower = static_cast<uint64_t>(v);
            h.upper = (v < 0) ? -1 : 0;
            return h;
        }

        bool ehTipoInteiroDuckTexto(const QString& tipo) {
            const QString t = tipo.trimmed().toUpper();
            return t == QLatin1StringView("BIGINT") || t == QLatin1StringView("INTEGER") ||
                   t == QLatin1StringView("INT") || t == QLatin1StringView("SMALLINT") ||
                   t == QLatin1StringView("TINYINT") || t == QLatin1StringView("UBIGINT") ||
                   t == QLatin1StringView("UINTEGER") || t == QLatin1StringView("USMALLINT") ||
                   t == QLatin1StringView("UTINYINT");
        }

        bool ehTipoBlobDuckTexto(const QString& tipo) {
            const QString t = tipo.trimmed().toUpper();
            return t == QLatin1StringView("BLOB") || t == QLatin1StringView("BYTEA") ||
                   t == QLatin1StringView("BINARY") || t == QLatin1StringView("VARBINARY");
        }

        bool ehTipoNativoCursorDuck(const QString& tipo) {
            const QString t = tipo.trimmed().toUpper();
            if (ehTipoInteiroDuckTexto(t) || ehTipoBlobDuckTexto(t)) {
                return true;
            }
            if (t == QLatin1StringView("BOOLEAN") || t == QLatin1StringView("BOOL") ||
                t == QLatin1StringView("FLOAT") || t == QLatin1StringView("REAL") ||
                t == QLatin1StringView("DOUBLE") || t == QLatin1StringView("VARCHAR") ||
                t == QLatin1StringView("TEXT") || t == QLatin1StringView("STRING") ||
                t == QLatin1StringView("DATE") || t == QLatin1StringView("TIME") ||
                t == QLatin1StringView("TIMESTAMP") || t == QLatin1StringView("TIMESTAMP_S") ||
                t == QLatin1StringView("TIMESTAMP_MS") || t == QLatin1StringView("TIMESTAMP_NS") ||
                t == QLatin1StringView("HUGEINT") || t == QLatin1StringView("UHUGEINT")) {
                return true;
            }
            return t.startsWith(QLatin1StringView("DECIMAL(")) ||
                   t.startsWith(QLatin1StringView("NUMERIC(")) ||
                   t == QLatin1StringView("DECIMAL") || t == QLatin1StringView("NUMERIC");
        }

        QString montarProjecaoDuckDb(const QList<ColunaEsquema>& esquema) {
            if (esquema.isEmpty()) {
                return QStringLiteral("*");
            }
            QStringList itens;
            itens.reserve(esquema.size());
            for (const ColunaEsquema& col : esquema) {
                const QString citada = citarIdentificadorSql(col.nome);
                if (ehTipoNativoCursorDuck(col.tipo)) {
                    itens.append(citada);
                } else {
                    itens.append(QStringLiteral("CAST(%1 AS VARCHAR) AS %1").arg(citada));
                }
            }
            return itens.join(QStringLiteral(", "));
        }

        // The schema with the row number as one more column, for the marks.
        QList<ColunaEsquema> comNumeroDaLinha(QList<ColunaEsquema> esquema) {
            esquema.append({QStringLiteral("rowid"), QStringLiteral("BIGINT"), true});
            return esquema;
        }

        bool lerLinhas(ICursorDados& cursor, PaginaDados& pagina, QString& erroOut) {
            pagina.colunas = cursor.colunas();
            pagina.ehNumerica = cursor.colunasNumericas();
            pagina.tipos = cursor.tiposDeclarados();
            const int nCols = static_cast<int>(pagina.colunas.size());
            while (cursor.proximo()) {
                QVariantList linha;
                linha.reserve(nCols);
                for (int c = 0; c < nCols; ++c) {
                    linha.append(cursor.valor(c));
                }
                pagina.linhas.append(std::move(linha));
            }
            erroOut = cursor.erro().isEmpty() ? erroOut : cursor.erro();
            return cursor.erro().isEmpty();
        }

        // Twice: the interrupt of a canceled query may fall on the first one, and the next query would find a transaction open.
        void desfazerTransacao(const DuckDbApi& api, duckdb_connection_c conn) {
            const QString comando = QStringLiteral("ROLLBACK");
            if (!executarComandoSimples(api, conn, comando)) {
                executarComandoSimples(api, conn, comando);
            }
        }

        QString removerPontoEVirgulaFinalSql(const QString& sql) {
            QString s = sql.trimmed();
            while (s.endsWith(QLatin1Char(';'))) {
                s.chop(1);
                s = s.trimmed();
            }
            return s;
        }

        struct ConsultaLivreDuck {
            QString sql;
            QList<ColunaEsquema> esquema; // empty when DESCRIBE does not apply (PRAGMA, EXPLAIN, SHOW)
        };

        QList<ColunaEsquema> descreverConsultaDuckDb(const DuckDbApi& api, duckdb_connection_c conn,
                                                     const QString& sql);

        // Casts UUID, LIST, STRUCT, INTERVAL... to text. The columns go by position (c1, c2...), so
        // SELECT a.*, b.* with repeated names gets the casts too; the real names come back from `esquema`.
        ConsultaLivreDuck prepararConsultaLivreDuckDb(const DuckDbApi& api, duckdb_connection_c conn,
                                                      const QString& sqlOriginal) {
            const QString limpa = removerPontoEVirgulaFinalSql(sqlOriginal);
            ConsultaLivreDuck consulta{sqlOriginal, descreverConsultaDuckDb(api, conn, limpa)};
            QStringList posicoes;
            QStringList itens;
            bool precisaCast = false;
            for (qsizetype i = 0; i < consulta.esquema.size(); ++i) {
                const QString posicao = QStringLiteral("c%1").arg(i + 1);
                const bool nativo = ehTipoNativoCursorDuck(consulta.esquema.at(i).tipo);
                precisaCast = precisaCast || !nativo;
                posicoes.append(posicao);
                itens.append(nativo ? posicao : QStringLiteral("CAST(%1 AS VARCHAR)").arg(posicao));
            }
            if (precisaCast) {
                consulta.sql = QStringLiteral("SELECT %1 FROM (%2\n) AS mdb2sql_q(%3)")
                                   .arg(itens.join(QStringLiteral(", ")), limpa,
                                        posicoes.join(QStringLiteral(", ")));
            }
            return consulta;
        }

        // Streams native DuckDB vectors directly (constant memory, preserves BLOBs and exact numeric types).
        class CursorDuckDb final : public ICursorDados {
        public:
            CursorDuckDb(const DuckDbApi& api, duckdb_result_c resultado, QStringList colunas,
                         QList<bool> numericas, QStringList tiposDeclarados,
                         QList<duckdb_type_c> tiposFisicos, QList<MetaDecimalDuck> metaDecimais)
                : api_(api),
                  res_(resultado),
                  colunas_(std::move(colunas)),
                  numericas_(std::move(numericas)),
                  tiposDeclarados_(std::move(tiposDeclarados)),
                  tiposFisicos_(std::move(tiposFisicos)),
                  metaDecimais_(std::move(metaDecimais)) {}

            ~CursorDuckDb() override {
                destruirChunkAtual();
                api_.destroy_result(&res_);
            }

            QStringList colunas() const override { return colunas_; }
            QList<bool> colunasNumericas() const override { return numericas_; }
            QStringList tiposDeclarados() const override { return tiposDeclarados_; }
            QString erro() const override { return erro_; }

            bool proximo() override {
                if (!erro_.isEmpty()) {
                    return false;
                }
                ++indiceLinhaChunk_;
                while (chunkAtual_.internal_ptr == nullptr ||
                       static_cast<duckdb_idx_t>(indiceLinhaChunk_) >= tamanhoChunk_) {
                    destruirChunkAtual();
                    chunkAtual_ = api_.fetch_chunk(res_);
                    if (chunkAtual_.internal_ptr == nullptr) {
                        const char* msg = api_.result_error(&res_);
                        if (msg && *msg != '\0') {
                            erro_ = resumirErroMotor(QString::fromUtf8(msg));
                        }
                        return false;
                    }
                    tamanhoChunk_ = api_.data_chunk_get_size(chunkAtual_);
                    indiceLinhaChunk_ = 0;
                    if (tamanhoChunk_ == 0) {
                        destruirChunkAtual();
                        return false;
                    }
                }
                return true;
            }

            QVariant valor(int indiceColuna) const override {
                if (chunkAtual_.internal_ptr == nullptr || indiceColuna < 0 ||
                    indiceColuna >= colunas_.size()) {
                    return {};
                }
                const auto colIdx = static_cast<duckdb_idx_t>(indiceColuna);
                const auto rowIdx = static_cast<duckdb_idx_t>(indiceLinhaChunk_);
                const duckdb_vector_c vec = api_.data_chunk_get_vector(chunkAtual_, colIdx);
                uint64_t* validade = api_.vector_get_validity(vec);
                if (!api_.validity_row_is_valid(validade, rowIdx)) {
                    return {};
                }
                const void* dados = api_.vector_get_data(vec);
                if (!dados) {
                    return {};
                }

                const duckdb_type_c tipo = tiposFisicos_.at(indiceColuna);
                switch (tipo) {
                    case DUCKDB_TYPE_BOOLEAN_C:
                        return static_cast<const bool*>(dados)[rowIdx];
                    case DUCKDB_TYPE_TINYINT_C:
                        return static_cast<qlonglong>(static_cast<const int8_t*>(dados)[rowIdx]);
                    case DUCKDB_TYPE_SMALLINT_C:
                        return static_cast<qlonglong>(static_cast<const int16_t*>(dados)[rowIdx]);
                    case DUCKDB_TYPE_INTEGER_C:
                        return static_cast<qlonglong>(static_cast<const int32_t*>(dados)[rowIdx]);
                    case DUCKDB_TYPE_BIGINT_C:
                        return static_cast<qlonglong>(static_cast<const int64_t*>(dados)[rowIdx]);
                    case DUCKDB_TYPE_UTINYINT_C:
                        return static_cast<qlonglong>(static_cast<const uint8_t*>(dados)[rowIdx]);
                    case DUCKDB_TYPE_USMALLINT_C:
                        return static_cast<qlonglong>(static_cast<const uint16_t*>(dados)[rowIdx]);
                    case DUCKDB_TYPE_UINTEGER_C:
                        return static_cast<qlonglong>(static_cast<const uint32_t*>(dados)[rowIdx]);
                    case DUCKDB_TYPE_UBIGINT_C: {
                        const uint64_t u = static_cast<const uint64_t*>(dados)[rowIdx];
                        if (u <= static_cast<uint64_t>((std::numeric_limits<qlonglong>::max)())) {
                            return static_cast<qlonglong>(u);
                        }
                        return static_cast<qulonglong>(u);
                    }
                    case DUCKDB_TYPE_FLOAT_C:
                        return static_cast<double>(static_cast<const float*>(dados)[rowIdx]);
                    case DUCKDB_TYPE_DOUBLE_C:
                        return static_cast<const double*>(dados)[rowIdx];
                    case DUCKDB_TYPE_VARCHAR_C: {
                        const auto* strs = static_cast<const duckdb_string_t_c*>(dados);
                        return DuckDbApi::decodificarString(strs[rowIdx]);
                    }
                    case DUCKDB_TYPE_BLOB_C: {
                        const auto* blobs = static_cast<const duckdb_string_t_c*>(dados);
                        return DuckDbApi::decodificarBlob(blobs[rowIdx]);
                    }
                    case DUCKDB_TYPE_DATE_C: {
                        const duckdb_date_c dia = static_cast<const duckdb_date_c*>(dados)[rowIdx];
                        const QString infinito = infinitoDuck(dia.days);
                        return infinito.isEmpty() ? formatarDataDuck(api_.from_date(dia)) : infinito;
                    }
                    case DUCKDB_TYPE_TIME_C: {
                        const auto* times = static_cast<const duckdb_time_c*>(dados);
                        return formatarHoraDuck(api_.from_time(times[rowIdx]));
                    }
                    case DUCKDB_TYPE_TIMESTAMP_C:
                    case DUCKDB_TYPE_TIMESTAMP_TZ_C:
                        return formatarTimestampDuck(api_, static_cast<const int64_t*>(dados)[rowIdx], 1);
                    case DUCKDB_TYPE_TIMESTAMP_S_C:
                        return formatarTimestampDuck(api_, static_cast<const int64_t*>(dados)[rowIdx], 1000000);
                    case DUCKDB_TYPE_TIMESTAMP_MS_C:
                        return formatarTimestampDuck(api_, static_cast<const int64_t*>(dados)[rowIdx], 1000);
                    case DUCKDB_TYPE_TIMESTAMP_NS_C: {
                        const int64_t ns = static_cast<const int64_t*>(dados)[rowIdx];
                        return formatarTimestampNsDuck(api_, ns);
                    }
                    case DUCKDB_TYPE_HUGEINT_C: {
                        const auto* h = static_cast<const duckdb_hugeint_c*>(dados);
                        return formatarHugeintDecimal(h[rowIdx]);
                    }
                    case DUCKDB_TYPE_UHUGEINT_C: {
                        const auto* u = static_cast<const duckdb_uhugeint_c*>(dados);
                        return formatarUint128Decimal(u[rowIdx].upper, u[rowIdx].lower);
                    }
                    case DUCKDB_TYPE_DECIMAL_C: {
                        const MetaDecimalDuck& md = metaDecimais_.at(indiceColuna);
                        duckdb_decimal_c dec{};
                        dec.width = md.width;
                        dec.scale = md.scale;
                        switch (md.interno) {
                            case DUCKDB_TYPE_SMALLINT_C:
                                dec.value =
                                    int64ParaHugeint(static_cast<const int16_t*>(dados)[rowIdx]);
                                break;
                            case DUCKDB_TYPE_INTEGER_C:
                                dec.value =
                                    int64ParaHugeint(static_cast<const int32_t*>(dados)[rowIdx]);
                                break;
                            case DUCKDB_TYPE_BIGINT_C:
                                dec.value =
                                    int64ParaHugeint(static_cast<const int64_t*>(dados)[rowIdx]);
                                break;
                            case DUCKDB_TYPE_HUGEINT_C:
                                dec.value = static_cast<const duckdb_hugeint_c*>(dados)[rowIdx];
                                break;
                            default:
                                return QStringLiteral("<decimal>");
                        }
                        return formatarDecimalExato(dec);
                    }
                    default:
                        return QStringLiteral("<valor>");
                }
            }

        private:
            void destruirChunkAtual() {
                if (chunkAtual_.internal_ptr != nullptr) {
                    api_.destroy_data_chunk(&chunkAtual_);
                    chunkAtual_.internal_ptr = nullptr;
                }
                tamanhoChunk_ = 0;
            }

            const DuckDbApi& api_;
            duckdb_result_c res_{};
            duckdb_data_chunk_c chunkAtual_{};
            duckdb_idx_t tamanhoChunk_ = 0;
            qint64 indiceLinhaChunk_ = -1;
            QStringList colunas_;
            QList<bool> numericas_;
            QStringList tiposDeclarados_;
            QList<duckdb_type_c> tiposFisicos_;
            QList<MetaDecimalDuck> metaDecimais_;
            QString erro_;
        };

        std::unique_ptr<ICursorDados>
        executarConsultaStreaming(const DuckDbApi& api, duckdb_connection_c conn,
                                  const QString& sqlBase, const QVariantList& params,
                                  const QList<ColunaEsquema>* esquemaConhecido, QString& erroOut) {
            duckdb_prepared_statement_c stmt{};
            const QByteArray utf8 = sqlBase.toUtf8();
            if (api.prepare(conn, utf8.constData(), &stmt) != DuckDBSuccessC) {
                const char* msg = api.prepare_error(stmt);
                erroOut = resumirErroMotor(msg ? QString::fromUtf8(msg)
                                               : t("error.duck_prepare"));
                api.destroy_prepare(&stmt);
                return nullptr;
            }

            const duckdb_statement_type_c stType = api.prepared_statement_type(stmt);
            if (stType != DUCKDB_STATEMENT_SELECT_C && stType != DUCKDB_STATEMENT_EXPLAIN_C &&
                stType != DUCKDB_STATEMENT_PRAGMA_C && stType != DUCKDB_STATEMENT_RELATION_C &&
                stType != DUCKDB_STATEMENT_MULTI_C) {
                erroOut = t("error.duck_read_only");
                api.destroy_prepare(&stmt);
                return nullptr;
            }

            for (qsizetype i = 0; i < params.size(); ++i) {
                if (!vincularParametroDuckDb(api, stmt, static_cast<duckdb_idx_t>(i + 1),
                                             params.at(i))) {
                    const char* msg = api.prepare_error(stmt);
                    erroOut = resumirErroMotor(
                        msg ? QString::fromUtf8(msg)
                            : t("error.duck_bind"));
                    api.destroy_prepare(&stmt);
                    return nullptr;
                }
            }

            duckdb_pending_result_c pending{};
            duckdb_result_c res{};
            if (api.pending_prepared_streaming(stmt, &pending) == DuckDBSuccessC) {
                const duckdb_state_c execSt = api.execute_pending(pending, &res);
                if (execSt != DuckDBSuccessC) {
                    const char* msgRes = api.result_error(&res);
                    const char* msgPend = api.pending_error(pending);
                    const char* msg = (msgRes && *msgRes != '\0') ? msgRes : msgPend;
                    erroOut = resumirErroMotor(
                        msg ? QString::fromUtf8(msg)
                            : t("error.duck_run"));
                    api.destroy_pending(&pending);
                    api.destroy_result(&res);
                    api.destroy_prepare(&stmt);
                    return nullptr;
                }
                api.destroy_pending(&pending);
            } else {
                api.destroy_pending(&pending);
                if (api.execute_prepared(stmt, &res) != DuckDBSuccessC) {
                    const char* msg = api.result_error(&res);
                    erroOut = resumirErroMotor(
                        msg ? QString::fromUtf8(msg)
                            : t("error.duck_run"));
                    api.destroy_result(&res);
                    api.destroy_prepare(&stmt);
                    return nullptr;
                }
            }
            api.destroy_prepare(&stmt);

            const duckdb_idx_t nCols = api.column_count(&res);
            // The known schema follows the projection column by column.
            const bool temEsquema =
                esquemaConhecido && static_cast<duckdb_idx_t>(esquemaConhecido->size()) == nCols;
            QStringList nomes;
            QList<bool> numericas;
            QStringList tiposDeclarados;
            QList<duckdb_type_c> tiposFisicos;
            QList<MetaDecimalDuck> metaDecimais;
            nomes.reserve(static_cast<qsizetype>(nCols));
            numericas.reserve(static_cast<qsizetype>(nCols));
            tiposFisicos.reserve(static_cast<qsizetype>(nCols));
            metaDecimais.reserve(static_cast<qsizetype>(nCols));
            for (duckdb_idx_t c = 0; c < nCols; ++c) {
                const char* rawName = api.column_name(&res, c);
                nomes.append(rawName ? QString::fromUtf8(rawName)
                                     : QStringLiteral("col_%1").arg(c + 1));

                const duckdb_type_c tipoFis = api.column_type(&res, c);
                tiposFisicos.append(tipoFis);

                MetaDecimalDuck md{};
                if (tipoFis == DUCKDB_TYPE_DECIMAL_C) {
                    duckdb_logical_type_c lt = api.column_logical_type(&res, c);
                    if (lt.internal_ptr != nullptr) {
                        md.width = api.decimal_width(lt);
                        md.scale = api.decimal_scale(lt);
                        md.interno = api.decimal_internal_type(lt);
                        api.destroy_logical_type(&lt);
                    }
                }
                metaDecimais.append(md);

                numericas.append(DuckDbApi::ehTipoNumericoDuckDb(tipoFis));
                if (temEsquema) {
                    const ColunaEsquema& conhecida =
                        esquemaConhecido->at(static_cast<qsizetype>(c));
                    nomes.last() = conhecida.nome;
                    numericas.last() = conhecida.ehNumerica;
                    tiposDeclarados.append(conhecida.tipo);
                }
            }
            return std::make_unique<CursorDuckDb>(api, res, std::move(nomes), std::move(numericas),
                                                  std::move(tiposDeclarados), std::move(tiposFisicos),
                                                  std::move(metaDecimais));
        }

        QList<ColunaEsquema> lerDescribeDuckDb(ICursorDados& cursor) {
            QList<ColunaEsquema> colunas;
            while (cursor.proximo()) {
                ColunaEsquema col;
                col.nome = cursor.valor(0).toString();
                col.tipo = cursor.valor(1).toString();
                col.ehNumerica = ehTipoNumerico(col.tipo);
                col.naoNulo = (cursor.valor(2).toString().toUpper() == QLatin1StringView("NO"));
                col.chavePrimaria =
                    (cursor.valor(3).toString().toUpper() == QLatin1StringView("PRI")) ? 1 : 0;
                colunas.append(col);
            }
            return colunas;
        }

        QList<ColunaEsquema> descreverConsultaDuckDb(const DuckDbApi& api, duckdb_connection_c conn,
                                                     const QString& sql) {
            const QString inicio = sql.left(kMaxPalavraInicial).toUpper();
            for (const char* semDescribe : {"PRAGMA", "EXPLAIN", "DESCRIBE", "SHOW"}) {
                if (inicio.startsWith(QLatin1StringView(semDescribe))) {
                    return {};
                }
            }
            QString ignorado; // a syntax error shows up when the query itself runs
            const auto cursor = executarConsultaStreaming(
                api, conn, QStringLiteral("DESCRIBE (%1\n)").arg(sql), {}, nullptr, ignorado);
            return cursor ? lerDescribeDuckDb(*cursor) : QList<ColunaEsquema>{};
        }

        // Rows with the same sort value follow the table order, so the pages never repeat or skip a
        // row and a file has the order of the grid: rowid in a table, the other columns in a view.
        QString desempateDuckDb(const DuckDbApi& api, duckdb_connection_c conn, const QString& tabela,
                                const QList<ColunaEsquema>& esquema, const QString& colunaOrdem) {
            if (colunaOrdem.isEmpty()) {
                return {};
            }
            if (executarComandoSimples(
                    api, conn,
                    QStringLiteral("SELECT rowid FROM %1 LIMIT 0").arg(citarIdentificadorSql(tabela)))) {
                return QStringLiteral(", rowid");
            }
            QString outras;
            for (const ColunaEsquema& col : esquema) {
                if (col.nome != colunaOrdem) {
                    outras += QStringLiteral(", %1.%2").arg(citarIdentificadorSql(tabela), citarIdentificadorSql(col.nome));
                }
            }
            return outras;
        }

    } // namespace

    CatalogoDuckDb::CatalogoDuckDb() = default;

    CatalogoDuckDb::~CatalogoDuckDb() {
        fechar();
    }

    bool CatalogoDuckDb::abrir(const QString& caminho) {
        erro_.clear();
        const DuckDbApi& api = DuckDbApi::instancia();
        if (!api.disponivel()) {
            erro_ = api.erroCarregamento();
            return false;
        }
        const QFileInfo info(caminho);
        if (!info.exists() || !info.isFile()) {
            erro_ = t("status.not_found").arg(caminho);
            return false;
        }

        duckdb_config_c cfg{};
        if (api.create_config(&cfg) != DuckDBSuccessC) {
            erro_ = t("error.duck_config");
            return false;
        }
        if (api.set_config(cfg, "access_mode", "READ_ONLY") != DuckDBSuccessC ||
            api.set_config(cfg, "autoinstall_known_extensions", "false") != DuckDBSuccessC ||
            api.set_config(cfg, "autoload_known_extensions", "false") != DuckDBSuccessC) {
            api.destroy_config(&cfg);
            erro_ = t("error.duck_config_read");
            return false;
        }

        const QByteArray pathUtf8 = QDir::toNativeSeparators(info.absoluteFilePath()).toUtf8();
        duckdb_database_c novoDb{};
        char* rawErr = nullptr;
        const duckdb_state_c stOpen = api.open_ext(pathUtf8.constData(), &novoDb, cfg, &rawErr);
        api.destroy_config(&cfg);
        if (stOpen != DuckDBSuccessC) {
            erro_ = resumirErroMotor(rawErr ? QString::fromUtf8(rawErr)
                                            : t("error.duck_open"));
            if (rawErr) {
                api.free_mem(rawErr);
            }
            return false;
        }
        if (rawErr) {
            api.free_mem(rawErr);
        }

        duckdb_connection_c novaConn{};
        if (api.connect_db(novoDb, &novaConn) != DuckDBSuccessC) {
            api.close_db(&novoDb);
            erro_ = t("error.duck_connect");
            return false;
        }

        QString erroProbe;
        if (!executarComandoSimples(api, novaConn, QStringLiteral("SELECT 1"), &erroProbe)) {
            api.disconnect_db(&novaConn);
            api.close_db(&novoDb);
            erro_ = erroProbe;
            return false;
        }

        fechar();
        {
            QMutexLocker lock(&mutexConn_);
            db_ = novoDb;
            conn_ = novaConn;
        }
        caminho_ = caminho;
        return true;
    }

    void CatalogoDuckDb::interromper() {
        const DuckDbApi& api = DuckDbApi::instancia();
        if (!api.disponivel() || !api.interrupt) {
            return;
        }
        QMutexLocker lock(&mutexConn_);
        if (conn_.internal_ptr != nullptr) {
            api.interrupt(conn_);
        }
    }

    void CatalogoDuckDb::fechar() {
        const DuckDbApi& api = DuckDbApi::instancia();
        duckdb_connection_c cLocal{};
        duckdb_database_c dLocal{};
        {
            QMutexLocker lock(&mutexConn_);
            cLocal = conn_;
            dLocal = db_;
            conn_.internal_ptr = nullptr;
            db_.internal_ptr = nullptr;
        }
        if (cLocal.internal_ptr != nullptr && api.disponivel()) {
            api.disconnect_db(&cLocal);
        }
        if (dLocal.internal_ptr != nullptr && api.disponivel()) {
            api.close_db(&dLocal);
        }
        caminho_.clear();
    }

    std::optional<QList<EntradaCatalogo>> CatalogoDuckDb::listarEntradas() {
        if (!aberto()) {
            erro_ = t("status.empty");
            return std::nullopt;
        }
        const DuckDbApi& api = DuckDbApi::instancia();
        const QString sql = QStringLiteral(
            "SELECT table_name, table_type FROM information_schema.tables "
            "WHERE table_schema = current_schema() AND table_type IN ('BASE TABLE', 'VIEW')");
        auto cursor = executarConsultaStreaming(api, conn_, sql, {}, nullptr, erro_);
        if (!cursor) {
            return std::nullopt;
        }
        QList<EntradaCatalogo> lista;
        while (cursor->proximo()) {
            EntradaCatalogo item;
            item.nome = cursor->valor(0).toString();
            item.visao = (cursor->valor(1).toString().toUpper() == QLatin1StringView("VIEW"));
            item.estado = EstadoContagem::Pendente;
            lista.append(item);
        }
        if (!cursor->erro().isEmpty()) {
            erro_ = cursor->erro();
            return std::nullopt;
        }
        ordenarPorNome(lista);
        return lista;
    }

    ResultadoContagem CatalogoDuckDb::contarTabela(const QString& nome) {
        ResultadoContagem res;
        if (!aberto()) {
            res.erro = t("status.empty");
            return res;
        }
        const DuckDbApi& api = DuckDbApi::instancia();
        QString erroLocal;
        auto cursor = executarConsultaStreaming(
            api, conn_, QStringLiteral("SELECT COUNT(*) FROM %1").arg(citarIdentificadorSql(nome)),
            {}, nullptr, erroLocal);
        if (!cursor || !cursor->proximo()) {
            res.erro = cursor && !cursor->erro().isEmpty() ? cursor->erro() : erroLocal;
            return res;
        }
        res.ok = true;
        res.linhas = cursor->valor(0).toLongLong();
        return res;
    }

    std::optional<QList<ColunaEsquema>> CatalogoDuckDb::esquemaTabela(const QString& nome) {
        if (!aberto()) {
            erro_ = t("status.empty");
            return std::nullopt;
        }
        const DuckDbApi& api = DuckDbApi::instancia();
        auto cursor = executarConsultaStreaming(
            api, conn_, QStringLiteral("DESCRIBE %1").arg(citarIdentificadorSql(nome)), {}, nullptr,
            erro_);
        if (!cursor) {
            return std::nullopt;
        }
        QList<ColunaEsquema> colunas = lerDescribeDuckDb(*cursor);
        if (!cursor->erro().isEmpty()) {
            erro_ = cursor->erro();
            return std::nullopt;
        }
        return colunas;
    }

    std::optional<qint64> CatalogoDuckDb::contarFiltradas(const QString& tabela, const ClausulasTabela& clausulas) {
        const auto cursor = executarConsultaStreaming(
            DuckDbApi::instancia(), conn_,
            QStringLiteral("SELECT COUNT(*) FROM %1%2").arg(citarIdentificadorSql(tabela), clausulas.whereSql),
            clausulas.parametros, nullptr, erro_);
        if (cursor && cursor->proximo()) {
            return cursor->valor(0).toLongLong();
        }
        if (cursor && !cursor->erro().isEmpty()) {
            erro_ = cursor->erro();
        }
        return std::nullopt;
    }

    std::optional<PaginaDados> CatalogoDuckDb::paginaTabela(const ConsultaPagina& req) {
        if (!aberto()) {
            erro_ = t("status.empty");
            return std::nullopt;
        }
        const auto esquema = esquemaTabela(req.tabela);
        if (!esquema) {
            return std::nullopt;
        }
        ClausulasTabela clausulas;
        if (!montarClausulasTabela(req, *esquema, true, clausulas, erro_)) {
            return std::nullopt;
        }

        const DuckDbApi& api = DuckDbApi::instancia();
        const bool temNumero = temNumeroDaLinha(req.tabela, *esquema);
        std::optional<PaginaDados> marcadas;
        if (!req.marcadas.isEmpty() || req.soMarcadas) {
            marcadas = linhasMarcadas(req.tabela, temNumero, *esquema, req.marcadas);
            if (!marcadas || req.soMarcadas) {
                return marcadas;
            }
        }
        const QList<ColunaEsquema> lidas = temNumero ? comNumeroDaLinha(*esquema) : *esquema;
        clausulas.orderSql += desempateDuckDb(api, conn_, req.tabela, *esquema, req.colunaOrdem);
        const std::optional<qint64> totalFiltrado = contarFiltradas(req.tabela, clausulas);
        if (!totalFiltrado) {
            return std::nullopt;
        }

        const int limite = limitarTamanhoPagina(req.limite, kLimitePaginaPadrao);
        const qint64 deslocamento = std::max<qint64>(0, req.deslocamento);
        QVariantList paramsPagina = clausulas.parametros;
        paramsPagina.append(static_cast<qlonglong>(limite));
        paramsPagina.append(static_cast<qlonglong>(deslocamento));

        auto cursor = executarConsultaStreaming(
            api, conn_,
            QStringLiteral("SELECT %1 FROM %2%3%4 LIMIT ? OFFSET ?")
                .arg(montarProjecaoDuckDb(lidas), citarIdentificadorSql(req.tabela),
                     clausulas.whereSql, clausulas.orderSql),
            paramsPagina, &lidas, erro_);
        if (!cursor) {
            return std::nullopt;
        }

        PaginaDados pagina;
        pagina.tabela = req.tabela;
        pagina.totalFiltrado = *totalFiltrado;
        pagina.deslocamento = deslocamento;
        if (!lerLinhas(*cursor, pagina, erro_)) {
            return std::nullopt;
        }
        preencherChaves(pagina, temNumero);
        pagina.linhasDaConsulta = pagina.linhas.size();
        if (marcadas) {
            porMarcadasNoTopo(pagina, *marcadas);
        }
        return pagina;
    }

    // Tables have rowid; views do not, and a column with that name hides it.
    bool CatalogoDuckDb::temNumeroDaLinha(const QString& tabela, const QList<ColunaEsquema>& esquema) const {
        const bool ocupado = std::ranges::any_of(
            esquema, [](const ColunaEsquema& c) { return c.nome.compare(QLatin1StringView("rowid"), Qt::CaseInsensitive) == 0; });
        return !ocupado && executarComandoSimples(DuckDbApi::instancia(), conn_,
                                                  QStringLiteral("SELECT rowid FROM %1 LIMIT 0").arg(citarIdentificadorSql(tabela)));
    }

    std::optional<PaginaDados> CatalogoDuckDb::linhasMarcadas(const QString& tabela, bool temNumero,
                                                              const QList<ColunaEsquema>& esquema, const QSet<qint64>& chaves) {
        std::optional<PaginaDados> pagina;
        if (!temNumero) {
            pagina = marcadasPorConteudo(*this, tabela, chaves, erro_);
        } else {
            const QList<ColunaEsquema> lidas = comNumeroDaLinha(esquema);
            const auto cursor = executarConsultaStreaming(
                DuckDbApi::instancia(), conn_,
                QStringLiteral("SELECT %1 FROM %2 WHERE rowid IN (%3) ORDER BY rowid")
                    .arg(montarProjecaoDuckDb(lidas), citarIdentificadorSql(tabela),
                         chaves.isEmpty() ? QStringLiteral("NULL") : listaDeChaves(chaves)),
                {}, &lidas, erro_);
            pagina.emplace();
            pagina->tabela = tabela;
            if (!cursor || !lerLinhas(*cursor, *pagina, erro_)) {
                return std::nullopt;
            }
            preencherChaves(*pagina, true);
        }
        if (pagina) {
            pagina->linhasDaConsulta = pagina->totalFiltrado = pagina->linhas.size();
        }
        return pagina;
    }

    ResultadoContagem CatalogoDuckDb::contarEncontradas(const ConsultaPagina& consulta) {
        ResultadoContagem res;
        const auto esquema = esquemaTabela(consulta.tabela);
        ClausulasTabela clausulas;
        if (esquema && montarClausulasTabela(consulta, *esquema, true, clausulas, erro_)) {
            if (const std::optional<qint64> linhas = contarFiltradas(consulta.tabela, clausulas)) {
                res.ok = true;
                res.linhas = *linhas;
                return res;
            }
        }
        res.erro = erro_;
        return res;
    }

    std::optional<PaginaDados> CatalogoDuckDb::executarSqlSomenteLeitura(const QString& sql,
                                                                         int limite) {
        if (!aberto()) {
            erro_ = t("status.empty");
            return std::nullopt;
        }
        QString motivo;
        if (!ehConsultaSomenteLeitura(sql, &motivo, DialetoSql::DuckDb)) {
            erro_ = motivo;
            return std::nullopt;
        }

        const DuckDbApi& api = DuckDbApi::instancia();
        if (!executarComandoSimples(api, conn_, QStringLiteral("BEGIN TRANSACTION READ ONLY"),
                                    &erro_)) {
            return std::nullopt;
        }
        const int maxLinhas = limitarTamanhoPagina(limite, kLimiteLinhasPadrao);

        const ConsultaLivreDuck consulta = prepararConsultaLivreDuckDb(api, conn_, sql);
        auto cursor =
            executarConsultaStreaming(api, conn_, consulta.sql, {}, &consulta.esquema, erro_);
        if (!cursor) {
            desfazerTransacao(api, conn_);
            return std::nullopt;
        }

        PaginaDados pagina;
        pagina.colunas = nomesUnicosColunas(cursor->colunas());
        pagina.ehNumerica = cursor->colunasNumericas();
        const int nCols = pagina.colunas.size();
        int lidas = 0;
        while (cursor->proximo()) {
            if (lidas >= maxLinhas) {
                pagina.truncado = true;
                break;
            }
            QVariantList linha;
            linha.reserve(nCols);
            for (int c = 0; c < nCols; ++c) {
                linha.append(cursor->valor(c));
            }
            pagina.linhas.append(std::move(linha));
            ++lidas;
        }
        const QString erroCur = cursor->erro();
        cursor.reset();
        desfazerTransacao(api, conn_);
        if (!erroCur.isEmpty()) {
            erro_ = erroCur;
            return std::nullopt;
        }
        pagina.totalFiltrado = pagina.linhas.size();
        return pagina;
    }

    std::unique_ptr<ICursorDados>
    CatalogoDuckDb::abrirCursorConsulta(const ConsultaPagina& consulta) {
        if (!aberto()) {
            erro_ = t("status.empty");
            return nullptr;
        }
        const auto esquema = esquemaTabela(consulta.tabela);
        if (!esquema) {
            return nullptr;
        }
        if (consulta.soMarcadas) {
            auto marcadas = linhasMarcadas(consulta.tabela, temNumeroDaLinha(consulta.tabela, *esquema), *esquema, consulta.marcadas);
            return marcadas ? cursorDaPagina(std::move(*marcadas)) : nullptr;
        }
        ClausulasTabela clausulas;
        if (!montarClausulasTabela(consulta, *esquema, true, clausulas, erro_)) {
            return nullptr;
        }
        const DuckDbApi& api = DuckDbApi::instancia();
        clausulas.orderSql += desempateDuckDb(api, conn_, consulta.tabela, *esquema, consulta.colunaOrdem);
        return executarConsultaStreaming(
            api, conn_,
            QStringLiteral("SELECT %1 FROM %2%3%4")
                .arg(montarProjecaoDuckDb(*esquema), citarIdentificadorSql(consulta.tabela),
                     clausulas.whereSql, clausulas.orderSql),
            clausulas.parametros, &(*esquema), erro_);
    }

    std::unique_ptr<ICursorDados> CatalogoDuckDb::abrirCursorSql(const QString& sql) {
        if (!aberto()) {
            erro_ = t("status.empty");
            return nullptr;
        }
        QString motivo;
        if (!ehConsultaSomenteLeitura(sql, &motivo, DialetoSql::DuckDb)) {
            erro_ = motivo;
            return nullptr;
        }
        const DuckDbApi& api = DuckDbApi::instancia();
        const ConsultaLivreDuck consulta = prepararConsultaLivreDuckDb(api, conn_, sql);
        return executarConsultaStreaming(api, conn_, consulta.sql, {}, &consulta.esquema, erro_);
    }

    std::unique_ptr<ICursorDados>
    CatalogoDuckDb::abrirCursorVarredura(const QString& tabela, QList<ColunaEsquema>* esquemaOut) {
        if (!aberto()) {
            erro_ = t("status.empty");
            return nullptr;
        }
        const auto esquema = esquemaTabela(tabela);
        if (!esquema) {
            return nullptr;
        }
        if (esquemaOut) {
            *esquemaOut = *esquema;
        }
        return executarConsultaStreaming(
            DuckDbApi::instancia(), conn_,
            QStringLiteral("SELECT %1 FROM %2")
                .arg(montarProjecaoDuckDb(*esquema), citarIdentificadorSql(tabela)),
            {}, &(*esquema), erro_);
    }

    bool CatalogoDuckDb::salvarComoSqlite(const QString& destino, const TokenCancelamento& token,
                                          QString* erroOut) const {
        if (!aberto()) {
            if (erroOut) {
                *erroOut = t("status.empty");
            }
            return false;
        }
        if (mesmoCaminho(caminho_, destino)) {
            if (erroOut) {
                *erroOut =
                    t("error.save_open");
            }
            return false;
        }
        if (token.cancelado()) {
            if (erroOut) {
                *erroOut = t("error.export_cancelled");
            }
            return false;
        }
        return gravarBancoEmSqlite(const_cast<CatalogoDuckDb&>(*this), destino, token, {}, erroOut);
    }

} // namespace mdb2sql
