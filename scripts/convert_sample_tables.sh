#!/bin/bash
# Converte tabelas de exemplo de um .accdb para data/sample.duckdb
# Uso: convert_sample_tables.sh [pasta_accdb] [tabela1 tabela2 ...]

set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
PROJECT_ROOT="$(dirname "$SCRIPT_DIR")"
# pasta com os .accdb: 1o argumento, ou data/importacao (fora do git)
IMPORT_DIR="${1:-$PROJECT_ROOT/data/importacao}"
DATA_DIR="$PROJECT_ROOT/data"

mkdir -p "$DATA_DIR"

LATEST_MDB=""
while IFS= read -r -d '' f; do
    if [ -z "$LATEST_MDB" ] || [ "$f" -nt "$LATEST_MDB" ]; then
        LATEST_MDB="$f"
    fi
done < <(find "$IMPORT_DIR" -maxdepth 1 -type f -name '*.accdb' -print0 2>/dev/null)

if [ -z "$LATEST_MDB" ]; then
    echo "Error: No .accdb files found" >&2
    exit 1
fi

echo "Source: $LATEST_MDB"

# Tabelas passadas como argumentos apos a pasta, ou as 3 primeiras do arquivo
if [ "$#" -gt 1 ]; then
    shift
    SAMPLE_TABLES=("$@")
else
    ALL_TABLES="$(mdb-tables -1 "$LATEST_MDB")"
    SAMPLE_TABLES=()
    while IFS= read -r tbl; do
        [ -n "$tbl" ] && SAMPLE_TABLES+=("$tbl")
        [ "${#SAMPLE_TABLES[@]}" -ge 3 ] && break
    done <<< "$ALL_TABLES"
fi

if [ "${#SAMPLE_TABLES[@]}" -eq 0 ]; then
    echo "Error: No tables found in $LATEST_MDB" >&2
    exit 1
fi

OUTPUT_DB="$DATA_DIR/sample.duckdb"
TMP_DB="$DATA_DIR/sample.duckdb.tmp.$$"
trap 'rm -f "$TMP_DB"' EXIT

echo "Output: $OUTPUT_DB"

CONVERTED=0
FAILED=()
for TABLE in "${SAMPLE_TABLES[@]}"; do
    echo "Converting $TABLE..."
    SAFE_IDENT="${TABLE//\"/\"\"}"
    if mdb-export "$LATEST_MDB" "$TABLE" | \
        duckdb "$TMP_DB" "CREATE TABLE IF NOT EXISTS \"$SAFE_IDENT\" AS SELECT * FROM read_csv_auto('/dev/stdin')"; then
        CONVERTED=$((CONVERTED + 1))
    else
        echo "  [WARN] failed to convert table: $TABLE" >&2
        FAILED+=("$TABLE")
        duckdb "$TMP_DB" "DROP TABLE IF EXISTS \"$SAFE_IDENT\"" || true
    fi
done

if [ "$CONVERTED" -eq 0 ]; then
    echo "Error: No tables were converted; keeping previous $OUTPUT_DB (if any)" >&2
    exit 1
fi

mv -f "$TMP_DB" "$OUTPUT_DB"
echo "Sample DB created: $OUTPUT_DB"

# Mostra estatisticas rapidas
duckdb "$OUTPUT_DB" -c "SHOW TABLES;"
for TABLE in "${SAMPLE_TABLES[@]}"; do
    [[ " ${FAILED[*]-} " == *" $TABLE "* ]] && continue
    SAFE_IDENT="${TABLE//\"/\"\"}"
    SAFE_STR="${TABLE//\'/\'\'}"
    duckdb "$OUTPUT_DB" -c "SELECT '$SAFE_STR' AS table_name, COUNT(*) AS rows FROM \"$SAFE_IDENT\";" || \
        echo "  [WARN] could not count rows for: $TABLE" >&2
done

if [[ "${#FAILED[@]}" -gt 0 ]]; then
    echo "Error: ${#FAILED[@]} table(s) left out: ${FAILED[*]}" >&2
    exit 1
fi
echo "Done!"
