#!/bin/bash
# NIVEL BASICO: Script para converter apenas 3 tabelas de exemplo
# Para testes rapidos sem esperar conversao completa

set -e

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
PROJECT_ROOT="$(dirname "$SCRIPT_DIR")"
# pasta com os .accdb: 1o argumento, ou data/importacao (fora do git)
IMPORT_DIR="${1:-$PROJECT_ROOT/data/importacao}"
DATA_DIR="$PROJECT_ROOT/data"

mkdir -p "$DATA_DIR"

LATEST_MDB=$(ls -t "$IMPORT_DIR"/*.accdb 2>/dev/null | head -1)

if [ -z "$LATEST_MDB" ]; then
    echo "Error: No .accdb files found"
    exit 1
fi

echo "Source: $LATEST_MDB"

OUTPUT_DB="$DATA_DIR/sample.duckdb"
rm -f "$OUTPUT_DB"

echo "Output: $OUTPUT_DB"

# Converte ate 3 tabelas de exemplo (passadas como argumentos apos a pasta, ou as 3 primeiras do arquivo)
if [ "$#" -gt 1 ]; then
    shift
    SAMPLE_TABLES=("$@")
else
    mapfile -t SAMPLE_TABLES < <(mdb-tables -1 "$LATEST_MDB" | head -3)
fi

if [ "${#SAMPLE_TABLES[@]}" -eq 0 ]; then
    echo "Error: No tables found in $LATEST_MDB"
    exit 1
fi

for TABLE in "${SAMPLE_TABLES[@]}"; do
    echo "Converting $TABLE..."
    mdb-export "$LATEST_MDB" "$TABLE" 2>/dev/null | \
        duckdb "$OUTPUT_DB" "CREATE TABLE IF NOT EXISTS \"$TABLE\" AS SELECT * FROM read_csv_auto('/dev/stdin')" || echo "  (table may be empty or not exist)"
done

echo "Sample DB created: $OUTPUT_DB"

# Mostra estatisticas rapidas
duckdb "$OUTPUT_DB" -c "SHOW TABLES;"
for TABLE in "${SAMPLE_TABLES[@]}"; do
    duckdb "$OUTPUT_DB" -c "SELECT '$TABLE' AS table_name, COUNT(*) AS rows FROM \"$TABLE\";" || true
done

echo "Done!"
