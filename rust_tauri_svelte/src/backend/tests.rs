#[cfg(test)]
#[allow(clippy::module_inception)] // backend::tests::tests: the wrapper keeps the cfg(test) in this file
mod tests {
    use crate::backend::access::{self, Reader, choose_reader, parse_pg_schema, pg_to_duck};
    use crate::backend::converted;
    use crate::backend::db_manager::{DBManager, Filter, Step, lock, search_condition, where_clause};
    use serde_json::json;
    use crate::backend::export::{self, EXCEL_MAX_DATA_ROWS, SheetNamer, Source, Summary};
    use crate::backend::sqlite_io::{Wide, duck_type, lite_type};
    use std::fs::File;
    use std::path::{Path, PathBuf};
    use tempfile::tempdir;

    fn no_progress() -> impl FnMut(Step, usize, usize, &str) {
        |_, _, _, _| {}
    }

    fn ok_progress() -> impl FnMut(usize, usize, &str) -> Result<(), String> {
        |_, _, _| Ok(())
    }

    fn sources(tables: &[&str]) -> Vec<Source> {
        tables.iter().map(|table| Source::Table(table.to_string())).collect()
    }

    // uma pesquisa de termos de uma etapa, valor inteiro
    fn one_step(term: &str) -> Vec<crate::backend::terms::SearchStep> {
        vec![crate::backend::terms::SearchStep { terms: vec![term.to_string()], ignore: Default::default(), whole: true }]
    }

    // as conversoes do Access dos testes, uma por vez: o CSV do mdb-export de uma nao aparece na conferencia de outra
    static ACCESS: std::sync::Mutex<()> = std::sync::Mutex::new(());

    // os CSV do mdb-export deste processo na pasta temporaria do app ("<pid>-<n>-mdbtools.csv")
    fn own_mdbtools_csvs() -> Vec<String> {
        let prefix = format!("{}-", std::process::id());
        let names = std::fs::read_dir(&converted::temp_dirs(None)[0]).into_iter().flatten().flatten().map(|e| e.file_name().to_string_lossy().into_owned());
        names.filter(|name| name.starts_with(&prefix) && name.ends_with("-mdbtools.csv")).collect()
    }

    // Le de volta uma aba de um .xlsx (secao 19 f): o tar do Windows abre zip. Devolve, por linha, as celulas como
    // (referencia, tipo, valor): tipo "n" = numero (sem atributo t), "s"/"inlineStr"/"b" como no arquivo; valor da string
    // ja resolvido. E as larguras de <cols>
    #[cfg(windows)]
    fn xlsx_sheet(file: &Path, sheet: usize) -> (Vec<Vec<(String, String, String)>>, Vec<f64>) {
        let out = file.with_extension("unzipped");
        std::fs::create_dir_all(&out).unwrap();
        let tar = Path::new(&std::env::var("SystemRoot").unwrap()).join("System32").join("tar.exe");
        assert!(std::process::Command::new(tar).arg("-xf").arg(file).arg("-C").arg(&out).status().unwrap().success());
        let read = |p: &str| std::fs::read_to_string(out.join(p)).unwrap_or_default();
        let xml = read(&format!("xl/worksheets/sheet{sheet}.xml"));
        let shared: Vec<String> = read("xl/sharedStrings.xml").split("<si>").skip(1).map(|si| text_of(si, "<t", "</t>")).collect();
        let attr = |tag: &str, name: &str| tag.split(&format!(" {name}=\"")).nth(1).map(|v| v.split('"').next().unwrap().to_string());
        let rows = xml
            .split("<row ")
            .skip(1)
            .map(|row| {
                row.split("<c ")
                    .skip(1)
                    .map(|cell| {
                        let tag = &format!(" {}", cell.split('>').next().unwrap()); // r= vem logo depois de "<c "
                        let kind = attr(tag, "t").unwrap_or_else(|| "n".into());
                        let value = match kind.as_str() {
                            "s" => shared[text_of(cell, "<v", "</v>").parse::<usize>().unwrap()].clone(),
                            "inlineStr" | "str" => text_of(cell, "<t", "</t>"),
                            _ => text_of(cell, "<v", "</v>"),
                        };
                        (attr(tag, "r").unwrap(), kind, value)
                    })
                    .collect()
            })
            .collect();
        // <col min max width>: colunas vizinhas com a mesma largura vem num elemento so
        let widths = xml
            .split("<col ")
            .skip(1)
            .flat_map(|col| {
                let col = format!(" {col}");
                let n = |name: &str| attr(&col, name).unwrap().parse::<usize>().unwrap();
                std::iter::repeat_n(attr(&col, "width").unwrap().parse::<f64>().unwrap(), n("max") - n("min") + 1)
            })
            .collect();
        (rows, widths)
    }

    // texto entre <tag ...> e </tag> (o primeiro), com as entidades basicas do XML
    #[cfg(windows)]
    fn text_of(xml: &str, open: &str, close: &str) -> String {
        let Some(start) = xml.find(open).and_then(|i| xml[i..].find('>').map(|j| i + j + 1)) else { return String::new() };
        let end = xml[start..].find(close).map_or(start, |j| start + j);
        xml[start..end].replace("&lt;", "<").replace("&gt;", ">").replace("&quot;", "\"").replace("&amp;", "&")
    }

    // secao 19 c, f e g: no Excel, numero e celula numerica, data e data, NULL vazio, titulos iguais aos da tabela e a
    // largura de cada coluna pelo conteudo
    #[cfg(windows)]
    #[test]
    fn xlsx_keeps_types_titles_and_fits_columns() {
        let dir = tempdir().unwrap();
        let path = sample_duckdb(dir.path());
        duckdb::Connection::open(&path).unwrap().execute_batch("UPDATE points SET name = 'um texto bem comprido para a coluna crescer' WHERE id = 1").unwrap();
        let manager = DBManager::new();
        manager.connect(path.to_str().unwrap(), &mut no_progress()).unwrap();
        let conn = manager.export_connection(&mut ok_progress()).unwrap();
        let file = dir.path().join("points.xlsx");
        export::write_tables(&conn, &sources(&["points"]), "xlsx", None, &file, &mut ok_progress()).unwrap();
        let (rows, widths) = xlsx_sheet(&file, 1);
        let header: Vec<&str> = rows[0].iter().map(|c| c.2.as_str()).collect();
        assert_eq!(header, ["id", "name", "ts", "d", "t", "n", "u", "ok", "x"]);
        let kinds: Vec<(&str, &str)> = rows[1].iter().map(|c| (c.0.as_str(), c.1.as_str())).collect();
        // id, ts (data), d (data), n (decimal), u, x: numero; ok: booleano; name e t (hora): texto
        assert_eq!(kinds.iter().filter(|k| k.1 == "n").map(|k| k.0).collect::<Vec<_>>(), ["A2", "C2", "D2", "F2", "G2", "I2"]);
        assert_eq!(rows[1][0].2, "1");
        assert_eq!(rows[1][5].2, "12.3");
        // linha so com NULL: so o id tem celula
        assert_eq!(rows[2].iter().map(|c| c.0.as_str()).collect::<Vec<_>>(), ["A3"]);
        // largura pelo conteudo: o texto comprido alarga a coluna name; id fica estreita
        assert_eq!(widths.len(), 9);
        assert!(widths[1] >= 40.0 && widths[0] < 10.0, "{widths:?}");
    }

    // banco DuckDB pequeno com os tipos que importam (inteiro, texto com virgula/aspas, data, hora, decimal...)
    fn sample_duckdb(dir: &Path) -> PathBuf {
        let path = dir.join("real.duckdb");
        let conn = duckdb::Connection::open(&path).unwrap();
        conn.execute_batch(
            "CREATE TABLE points (id INTEGER, name VARCHAR, ts TIMESTAMP, d DATE, t TIME, n DECIMAL(10,2), u UINTEGER, ok BOOLEAN, x DOUBLE);
             INSERT INTO points VALUES
               (1, 'a, \"b\"', TIMESTAMP '2026-07-14 10:00:00', DATE '2024-02-29', TIME '23:59:58.5', 12.30, 7, true, 0.1),
               (2, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL);
             CREATE TABLE \"Other table\" AS SELECT range AS k FROM range(5);",
        )
        .unwrap();
        path
    }

    #[test]
    fn validate_database_path_rejects_bad_ext() {
        let manager = DBManager::new();
        let dir = tempdir().unwrap();
        let path = dir.path().join("file.txt");
        File::create(&path).unwrap();

        let err = manager.validate_database_path(path.to_str().unwrap());
        assert!(err.unwrap_err().contains("[[err.unsupported]] ."));
    }

    // BRIEF secao 14: arquivo que nao existe, pasta ou caminho relativo (nunca resolvido contra a pasta do exe): so
    // "Arquivo nao encontrado: {caminho}", sem o texto do sistema (GetFileAttributesEx, os error...)
    #[test]
    fn missing_file_gives_only_the_short_not_found_message() {
        let manager = DBManager::new();
        let dir = tempdir().unwrap();
        let missing = dir.path().join("nao_existe.sqlite").to_string_lossy().into_owned();
        let folder = dir.path().join("data");
        std::fs::create_dir(&folder).unwrap();
        let folder = folder.to_string_lossy().into_owned();
        for path in [missing.as_str(), folder.as_str(), "data", r"data\sample.duckdb"] {
            assert_eq!(manager.connect(path, &mut no_progress()).err(), Some(format!("[[err.badPath]] {path}")), "{path}");
        }
    }

    #[test]
    fn load_sample_duckdb_lists_tables_and_rows() {
        let manager = DBManager::new();
        let path = PathBuf::from("../data/sample.duckdb");
        if !path.exists() {
            eprintln!("sample.duckdb not found, skipping");
            return;
        }
        let path = path.canonicalize().unwrap(); // caminho relativo nao abre (secao 14)
        manager.connect(path.to_str().unwrap(), &mut no_progress()).expect("connect sample");
        let tables = manager.list_tables().expect("list tables");
        assert!(!tables.is_empty(), "expected tables in sample.duckdb, got none");
        let rows = manager.query_table(&tables[0], 2, &[], "").expect("query rows");
        assert!(!rows.is_empty());
        assert!(manager.get_row_count(&tables[0], &[], "").unwrap() >= rows.len() as i64);
    }

    // Nao depende de data/sample.duckdb (ignorado pelo git): cria o banco no teste
    #[test]
    fn connect_opens_real_file_read_only() {
        let dir = tempdir().unwrap();
        let path = sample_duckdb(dir.path());

        let manager = DBManager::new();
        let source = manager.connect(path.to_str().unwrap(), &mut no_progress()).expect("connect").source;
        assert_eq!(source, "DuckDB");
        assert_eq!(manager.list_tables().unwrap(), vec!["Other table", "points"]);
        assert_eq!(manager.get_row_count("points", &[], "").unwrap(), 2);
        // coluna Linhas da lista de tabelas (padrao item 6), na ordem da lista
        assert_eq!(manager.table_rows(&manager.list_tables().unwrap()).unwrap(), [Some(5), Some(2)]);

        let schema = manager.get_table_schema("points").unwrap();
        let names: Vec<&str> = schema.iter().map(|c| c.name.as_str()).collect();
        assert_eq!(names, ["id", "name", "ts", "d", "t", "n", "u", "ok", "x"]);

        let rows = manager.query_table("points", 10, &[], "").unwrap();
        assert_eq!(rows.len(), 2);
        assert_eq!(rows[0]["id"], 1);
        assert!(rows[1]["name"].is_null());
        // datas e horas saem como texto ISO, nao na forma de debug do Rust
        assert_eq!(rows[0]["ts"], "2026-07-14 10:00:00");
        assert_eq!(rows[0]["d"], "2024-02-29");
        assert_eq!(rows[0]["t"], "23:59:58.5");
        assert_eq!(rows[0]["n"], "12.30");
        assert_eq!(rows[0]["u"], 7);
        assert!(manager.query_table("missing", 10, &[], "").is_err());

        // somente leitura: o SQL livre nao consegue gravar no arquivo aberto (recusado antes de rodar)
        let insert = manager.run_sql("INSERT INTO points VALUES (3, 'x', NULL, NULL, NULL, NULL, NULL, NULL, NULL)", 10);
        assert_eq!(insert.unwrap_err(), "[[err.sqlReadOnly]]");
        let result = manager.run_sql("SELECT id, name FROM points ORDER BY id", 1).unwrap();
        assert_eq!(result.columns.len(), 2);
        assert_eq!(result.rows.len(), 1);
        assert!(result.truncated);
        // varios comandos de leitura (um modelo inserido depois do SQL que ja estava na caixa): o resultado e o do
        // ultimo, como no Python e no Go; uma escrita no meio recusa tudo
        let script = manager.run_sql("SELECT 1 AS one;\n\nSELECT count(*) AS n FROM points;", 10);
        assert_eq!(script.map(|r| r.columns.iter().map(|c| c.name.clone()).collect::<Vec<_>>()), Ok(vec!["n".to_string()]));
        assert_eq!(manager.run_sql("SELECT 1; DELETE FROM points; SELECT 2", 10).unwrap_err(), "[[err.sqlReadOnly]]");
    }

    // coluna Linhas: uma tabela que nao da para contar (view de um .duckdb sobre um CSV que sumiu) fica sem numero e o
    // arquivo abre mesmo assim; as outras tabelas tem o numero
    #[test]
    fn a_table_that_cannot_be_counted_does_not_stop_the_open() {
        let dir = tempdir().unwrap();
        let csv = dir.path().join("gone.csv");
        std::fs::write(&csv, "a\n1\n").unwrap();
        let path = dir.path().join("views.duckdb");
        let conn = duckdb::Connection::open(&path).unwrap();
        conn.execute_batch(&format!(
            "CREATE TABLE t AS SELECT range AS k FROM range(3); CREATE VIEW v AS SELECT * FROM read_csv('{}');",
            csv.to_string_lossy().replace('\'', "''")
        ))
        .unwrap();
        drop(conn);
        std::fs::remove_file(&csv).unwrap();
        let manager = DBManager::new();
        manager.connect(path.to_str().unwrap(), &mut no_progress()).unwrap();
        let tables = manager.list_tables().unwrap();
        assert_eq!(tables, ["t", "v"]);
        assert_eq!(manager.table_rows(&tables).unwrap(), [Some(3), None]);
    }

    fn filter(column: &str, value: serde_json::Value) -> Filter {
        Filter { column: column.to_string(), value }
    }

    // nome de coluna sempre citado (aspas dobradas), valor sempre por parametro, NULL vira IS NULL
    #[test]
    fn filter_sql_quotes_columns_and_binds_values() {
        use duckdb::types::Value as P;
        assert_eq!(where_clause(&[]).unwrap(), (String::new(), vec![]));
        let (sql, params) = where_clause(&[
            filter("si\"gla", json!("O'Brien \"x\"; DROP TABLE t --")),
            filter("gone", json!(null)),
            filter("id", json!(5)),
            filter("x", json!(0.5)),
            filter("ok", json!(true)),
        ])
        .unwrap();
        assert_eq!(sql, " WHERE \"si\"\"gla\" = ? AND \"gone\" IS NULL AND \"id\" = ? AND \"x\" = ? AND \"ok\" = ?");
        assert_eq!(
            params,
            vec![P::Text("O'Brien \"x\"; DROP TABLE t --".into()), P::BigInt(5), P::Text("0.5".into()), P::Boolean(true)]
        );
        assert!(where_clause(&[filter("id", json!([1]))]).is_err());
    }

    // os mesmos filtros num arquivo DuckDB e num SQLite: texto com aspas, inteiro, NULL e a soma (AND)
    #[test]
    fn filters_run_in_the_query_on_duckdb_and_sqlite() {
        let dir = tempdir().unwrap();
        let ddl = "CREATE TABLE t (id INTEGER, \"si\"\"gla\" VARCHAR, note VARCHAR);
                   INSERT INTO t VALUES (1, 'U9A', 'a'), (2, 'O''Brien \"x\"', 'b'), (3, NULL, 'c'), (4, 'U9A', NULL), (5, 'u9a', 'a');";
        let duck = dir.path().join("f.duckdb");
        duckdb::Connection::open(&duck).unwrap().execute_batch(ddl).unwrap();
        let lite = dir.path().join("f.sqlite");
        rusqlite::Connection::open(&lite).unwrap().execute_batch(ddl).unwrap();

        for path in [duck, lite] {
            let manager = DBManager::new();
            manager.connect(path.to_str().unwrap(), &mut no_progress()).unwrap();
            let ids = |filters: &[Filter]| -> Vec<i64> {
                let rows = manager.query_table("t", 100, filters, "").unwrap();
                assert_eq!(manager.get_row_count("t", filters, "").unwrap(), rows.len() as i64, "{path:?}");
                rows.iter().map(|r| r["id"].as_i64().unwrap()).collect()
            };
            assert_eq!(ids(&[filter("si\"gla", json!("U9A"))]), [1, 4], "{path:?}"); // exato: 'u9a' fica fora
            assert_eq!(ids(&[filter("si\"gla", json!("O'Brien \"x\""))]), [2]);
            assert_eq!(ids(&[filter("si\"gla", json!(null))]), [3]);
            assert_eq!(ids(&[filter("id", json!(4))]), [4]);
            assert_eq!(ids(&[filter("si\"gla", json!("U9A")), filter("note", json!(null))]), [4]);
            // valor que seria injecao se fosse concatenado: e so um texto que nenhuma linha tem
            assert_eq!(ids(&[filter("si\"gla", json!("' OR 1=1 --"))]), Vec::<i64>::new());
            assert_eq!(manager.get_row_count("t", &[], "").unwrap(), 5);
            assert_eq!(manager.table_rows(&["t".to_string()]).unwrap(), [Some(5)], "{path:?}");
            // o limite Rows continua valendo com filtro
            assert_eq!(manager.query_table("t", 1, &[filter("si\"gla", json!("U9A"))], "").unwrap().len(), 1);
            assert!(manager.query_table("t", 10, &[filter("missing", json!(1))], "").is_err());
        }
    }

    // o valor volta como a grade mostrou (texto para data, hora, decimal) e compara no tipo da coluna; 1.5.11: tambem num
    // FLOAT (Single do Access), em que 0.1 como DOUBLE nao achava a linha
    #[test]
    fn filter_by_the_value_the_grid_shows_matches_every_type() {
        let dir = tempdir().unwrap();
        let path = sample_duckdb(dir.path());
        duckdb::Connection::open(&path).unwrap().execute_batch("ALTER TABLE points ADD COLUMN f FLOAT; UPDATE points SET f = 0.1 WHERE id = 1").unwrap();
        let manager = DBManager::new();
        manager.connect(path.to_str().unwrap(), &mut no_progress()).unwrap();
        let first = manager.query_table("points", 1, &[], "").unwrap().remove(0);
        for (column, value) in first.as_object().unwrap() {
            let filters = [filter(column, value.clone())];
            assert_eq!(manager.get_row_count("points", &filters, "").unwrap(), 1, "{column} = {value}");
        }
    }

    #[test]
    fn temporal_values_format_as_iso_text() {
        use crate::backend::db_manager::{format_date, format_time, format_timestamp};
        assert_eq!(format_timestamp(0), "1970-01-01 00:00:00");
        assert_eq!(format_timestamp(-1), "1969-12-31 23:59:59.999999");
        assert_eq!(format_timestamp(951_782_400_000_000), "2000-02-29 00:00:00");
        assert_eq!(format_date(-719_162), "0001-01-01");
        assert_eq!(format_date(19_782), "2024-02-29");
        assert_eq!(format_time(3_661_000_000), "01:01:01");
    }

    // exporta para .sqlite e .duckdb e reabre cada um pelo caminho normal: mesmas tabelas, linhas e tipos
    #[test]
    fn export_to_sqlite_and_duckdb_round_trips() {
        let dir = tempdir().unwrap();
        let manager = DBManager::new();
        manager.connect(sample_duckdb(dir.path()).to_str().unwrap(), &mut no_progress()).unwrap();
        let conn = manager.export_connection(&mut ok_progress()).unwrap();

        for (format, label) in [("sqlite", "SQLite"), ("duckdb", "DuckDB")] {
            let out = dir.path().join(format!("out.{format}"));
            let summary = export::export_database(&conn, format, None, &out, &mut ok_progress()).unwrap();
            assert_eq!(summary, Summary { count: 2, ..Default::default() });
            assert!(!dir.path().join(format!("out.{format}.partial")).exists());

            let reopened = DBManager::new();
            assert_eq!(reopened.connect(out.to_str().unwrap(), &mut no_progress()).unwrap().source, label);
            assert_eq!(reopened.list_tables().unwrap(), vec!["Other table", "points"]);
            assert_eq!(reopened.get_row_count("Other table", &[], "").unwrap(), 5);
            let types: Vec<String> = reopened.get_table_schema("points").unwrap().into_iter().map(|c| c.col_type).collect();
            // pelo SQLite os inteiros voltam BIGINT (64 bits no SQLite), como nas outras 3
            let int = if format == "sqlite" { "BIGINT" } else { "INTEGER" };
            let uint = if format == "sqlite" { "BIGINT" } else { "UINTEGER" };
            assert_eq!(types, [int, "VARCHAR", "TIMESTAMP", "DATE", "TIME", "DECIMAL(10,2)", uint, "BOOLEAN", "DOUBLE"], "{format}");
            let rows = reopened.query_table("points", 10, &[], "").unwrap();
            assert_eq!(rows[0]["name"], "a, \"b\"");
            assert_eq!(rows[0]["ts"], "2026-07-14 10:00:00");
            assert_eq!(rows[0]["n"], "12.30");
            assert_eq!(rows[0]["ok"], true);
            assert_eq!(rows[0]["x"], 0.1);
            assert!(rows[1]["ts"].is_null());
        }
        // a exportacao nunca sobrescreve o banco aberto (o comando confere antes); um cancelamento apaga o .partial
        let out = dir.path().join("cancel.duckdb");
        let err = export::export_database(&conn, "duckdb", None, &out, &mut |_, _, _| Err("Export cancelled".into()));
        assert_eq!(err.unwrap_err(), "Export cancelled");
        assert!(!out.exists() && !dir.path().join("cancel.duckdb.partial").exists());
    }

    // tabela com ponto, aspas, espaco e outros sinais no nome, numa pasta com espaco e apostrofo: colunas, linhas,
    // contagem e exportacao como qualquer outra, no DuckDB e no SQLite gravado a partir dele
    #[test]
    fn odd_table_names_and_paths_work() {
        use crate::backend::db_manager::ident;
        let names = ["a.b", "we\"ird", "it's", "sp ace", "100%", "ção", "back\\slash", "[x]"];
        let dir = tempdir().unwrap();
        let folder = dir.path().join("odd dir's");
        std::fs::create_dir(&folder).unwrap();
        let duck = folder.join("the file.duckdb");
        let conn = duckdb::Connection::open(&duck).unwrap();
        for n in names {
            conn.execute_batch(&format!("CREATE TABLE {0} AS SELECT 1 AS {0}, 'x' AS v", ident(n))).unwrap();
        }
        drop(conn);
        for (round, file) in [duck, folder.join("out 0.sqlite")].iter().enumerate() {
            let manager = DBManager::new();
            manager.connect(file.to_str().unwrap(), &mut no_progress()).unwrap();
            for n in names {
                let schema = manager.get_table_schema(n).unwrap();
                assert_eq!((schema.len(), schema[0].name.as_str()), (2, n), "{round}");
                assert_eq!(manager.query_table(n, 10, &[], "x").unwrap().len(), 1, "{round} {n}");
                assert_eq!(manager.get_row_count(n, &[], "").unwrap(), 1, "{round} {n}");
            }
            let conn = manager.export_connection(&mut ok_progress()).unwrap();
            for format in ["xlsx", "sqlite"] {
                let out = folder.join(format!("out {round}.{format}")); // o SQLite da 1a volta e o arquivo da 2a
                assert_eq!(export::export_database(&conn, format, None, &out, &mut ok_progress()).unwrap().count, names.len(), "{round} {format}");
            }
        }
    }

    // .db com cabecalho de SQLite abre como SQLite
    #[test]
    fn db_extension_detects_sqlite_files() {
        let dir = tempdir().unwrap();
        let path = dir.path().join("legacy.db");
        let lite = rusqlite::Connection::open(&path).unwrap();
        lite.execute_batch("CREATE TABLE t (a INTEGER, b TEXT, c); INSERT INTO t VALUES (1, 'x', 'free'), (2, NULL, 3.5);")
            .unwrap();
        drop(lite);
        let manager = DBManager::new();
        assert_eq!(manager.connect(path.to_str().unwrap(), &mut no_progress()).unwrap().source, "SQLite");
        assert_eq!(manager.get_row_count("t", &[], "").unwrap(), 2);
    }

    // onda 2 (2.4): o SQLite abre so com a lista (na ordem que o DuckDB da depois da copia); cada tabela e lida do
    // arquivo na primeira vez que alguem a abre, e o SQL, a pesquisa e a exportacao copiam antes as que faltam. Coluna
    // gerada (fora do PRAGMA table_info) nao desloca os valores das outras
    #[test]
    fn sqlite_tables_load_on_demand() {
        use crate::backend::db_manager::list_tables;
        let dir = tempdir().unwrap();
        let path = dir.path().join("lazy.sqlite");
        let lite = rusqlite::Connection::open(&path).unwrap();
        lite.execute_batch(
            "CREATE TABLE b (k INTEGER); INSERT INTO b VALUES (1), (2);
             CREATE TABLE \"A\" (x INTEGER, g INTEGER GENERATED ALWAYS AS (x * 10), y TEXT); INSERT INTO \"A\" (x, y) VALUES (1, 'um');
             CREATE TABLE \"Ção\" (v TEXT); CREATE TABLE a_2 (v TEXT); CREATE TABLE \"Zeta\" (v TEXT);
             CREATE VIEW vb AS SELECT k FROM b WHERE k > 1;",
        )
        .unwrap();
        let manager = DBManager::new();
        assert_eq!(manager.connect(path.to_str().unwrap(), &mut no_progress()).unwrap().source, "SQLite");
        let listed = manager.list_tables().unwrap();
        assert_eq!(listed, ["A", "Zeta", "a_2", "b", "vb", "Ção"]);
        // b ainda nao foi lida: a linha gravada no arquivo depois da abertura aparece quando a tabela abre
        lite.execute_batch("INSERT INTO b VALUES (3)").unwrap();
        assert_eq!(manager.get_row_count("b", &[], "").unwrap(), 3);
        // ja copiada, ela e a copia: as identidades das linhas marcadas (rowid) nao mudam no meio da sessao
        lite.execute_batch("INSERT INTO b VALUES (4)").unwrap();
        assert_eq!(manager.get_row_count("b", &[], "").unwrap(), 3);
        let rows = manager.query_table("A", 10, &[], "").unwrap();
        assert_eq!((&rows[0]["x"], &rows[0]["y"], rows[0].get("g")), (&json!(1), &json!("um"), None));
        // o SQL ve qualquer tabela; a exportacao ve todas, na ordem da lista
        assert_eq!(manager.run_sql("SELECT count(*) AS n FROM \"Zeta\"", 10).unwrap().rows[0]["n"], json!(0));
        assert_eq!(list_tables(&manager.export_connection(&mut ok_progress()).unwrap()).unwrap(), listed);
        assert_eq!(manager.list_tables().unwrap(), listed);
        // 1.5.3: a view vb (b com k > 1: 2, 3, 4 no arquivo) e uma tabela como em Python, Go e Zig: contada, tipo declarado, pesquisa
        assert_eq!((manager.table_rows(&listed).unwrap()[4], manager.get_table_schema("vb").unwrap()[0].col_type.as_str()), (Some(3), "BIGINT"));
        assert_eq!(manager.search_tables("4", &|| false).unwrap().into_iter().map(|f| (f.table, f.count)).collect::<Vec<_>>(), [("vb".to_string(), 1)]);
    }

    // 412: a view sobre tabela apagada fica na lista e so ela da o erro; a pesquisa em todas as tabelas, a Pesquisa
    // Avancada e o SQL passam por ela, como Python, Go e Zig (PR 36); a exportacao do arquivo inteiro da o erro
    #[test]
    fn sqlite_view_over_a_dropped_table_does_not_stop_the_searches() {
        let dir = tempdir().unwrap();
        let path = dir.path().join("view.sqlite");
        rusqlite::Connection::open(&path)
            .unwrap()
            .execute_batch(
                "CREATE TABLE boa (id INTEGER); INSERT INTO boa VALUES (1); CREATE TABLE apagada (id INTEGER);
                 CREATE VIEW quebrada AS SELECT * FROM apagada; DROP TABLE apagada;",
            )
            .unwrap();
        let manager = DBManager::new();
        manager.connect(path.to_str().unwrap(), &mut no_progress()).unwrap();
        assert_eq!(manager.list_tables().unwrap(), ["boa", "quebrada"]);
        assert!(manager.query_table("quebrada", 10, &[], "").unwrap_err().contains("apagada"));
        assert_eq!(manager.search_tables("1", &|| false).unwrap().into_iter().map(|f| (f.table, f.count)).collect::<Vec<_>>(), [("boa".to_string(), 1)]);
        assert_eq!(manager.run_sql("SELECT count(*) AS n FROM boa", 10).unwrap().rows[0]["n"], json!(1));
        let conn = manager.export_connection_only(None, true, &mut ok_progress()).unwrap();
        let tables = manager.list_tables().unwrap();
        assert_eq!(manager.table_rows(&tables).unwrap(), [Some(1), None]); // a coluna Linhas vazia so na view (PR 36)
        let found = crate::backend::terms::search(&conn, &["1".to_string()], Default::default(), true, &tables, &mut ok_progress()).unwrap();
        assert_eq!(found.iter().map(|hit| hit.table.as_str()).collect::<Vec<_>>(), ["boa"]);
        assert!(manager.export_connection(&mut ok_progress()).unwrap_err().contains("apagada"));
        // 1.5.11: nem para a exportacao do SQL, da busca e do esquema do banco, que nao a leem (davam o erro dela)
        let state = crate::AppState::new(Default::default(), None);
        state.db_manager.connect(path.to_str().unwrap(), &mut no_progress()).unwrap();
        for mut request in [
            json!({ "scope": "sql", "sql": "SELECT * FROM boa", "format": "csv" }),
            json!({ "scope": "found", "search": "1", "format": "xlsx" }),
            json!({ "scope": "schema", "labels": ["Table", "Column", "Type", "Nullable", "Yes", "No"], "format": "csv" }),
        ] {
            request["path"] = json!(dir.path().join("out"));
            let done = crate::export_work(&state, &serde_json::from_value(request.clone()).unwrap(), &mut ok_progress());
            assert_eq!(done.map(|done| done.count), Ok(1), "{request}");
        }
    }

    // onda 2 (2.1): a coluna Linhas e contada depois da abertura, fora do lock: o SQLite no proprio arquivo (sem copiar
    // tabela), os outros na sessao. Abrir outro banco ou fechar este para a contagem que nao terminou; uma abertura que
    // falha nao para
    #[test]
    fn row_counts_run_after_the_open_and_stop_when_the_database_changes() {
        let dir = tempdir().unwrap();
        let lite = dir.path().join("rows.sqlite");
        let file = rusqlite::Connection::open(&lite).unwrap();
        file.execute_batch("CREATE TABLE a (k INTEGER); INSERT INTO a VALUES (1), (2), (3); CREATE TABLE b (k INTEGER); INSERT INTO b VALUES (1);")
            .unwrap();
        let manager = DBManager::new();
        manager.connect(lite.to_str().unwrap(), &mut no_progress()).unwrap();
        assert_eq!(manager.row_count().unwrap().run(), Some(vec![Some(3), Some(1)]));
        // contar nao copiou a tabela: a linha gravada depois aparece quando ela abre
        file.execute_batch("INSERT INTO a VALUES (4)").unwrap();
        assert_eq!(manager.get_row_count("a", &[], "").unwrap(), 4);

        let pending = manager.row_count().unwrap();
        let missing = dir.path().join("nao_existe.sqlite");
        assert!(manager.connect(missing.to_str().unwrap(), &mut no_progress()).is_err());
        assert_eq!(pending.run(), Some(vec![Some(4), Some(1)]), "a failed open keeps the database and its count");
        manager.connect(sample_duckdb(dir.path()).to_str().unwrap(), &mut no_progress()).unwrap();
        assert_eq!(pending.run(), None, "another database opened");

        let pending = manager.row_count().unwrap();
        assert_eq!(pending.run(), Some(vec![Some(5), Some(2)]));
        manager.close();
        assert_eq!(pending.run(), None, "closed");
        assert_eq!(manager.row_count().err().as_deref(), Some("[[err.noDatabase]]"));
    }

    // onda 3: o comando de abrir (load_database = open_database + titulo) lista as tabelas sem contar linhas: uma view que
    // leva segundos para contar nao segura a abertura; a contagem (table_rows = count_rows) roda depois e fora da trava
    // do banco aberto (abrir uma tabela ou fechar nao esperam por ela) e para quando o banco fecha
    #[test]
    fn open_lists_without_counting_and_the_count_runs_outside_the_lock() {
        use crate::{AppState, count_rows, open_database};
        use std::sync::atomic::{AtomicBool, Ordering};
        use std::time::{Duration, Instant};
        let dir = tempdir().unwrap();
        let path = dir.path().join("slow.duckdb");
        let conn = duckdb::Connection::open(&path).unwrap();
        conn.execute_batch("CREATE VIEW a_slow AS SELECT * FROM range(400000000) t(i) WHERE hash(i) % 7 = 0; CREATE TABLE b AS SELECT 1 AS k;")
            .unwrap();
        drop(conn);
        let state = AppState::new(Default::default(), None);
        let start = Instant::now();
        let opened = open_database(&state, path.to_string_lossy().into_owned(), None, &mut no_progress()).unwrap();
        let open_time = start.elapsed();
        assert_eq!(opened.tables, ["a_slow", "b"]);
        assert_eq!(opened.source, "DuckDB");
        let done = AtomicBool::new(false);
        std::thread::scope(|s| {
            let counting = s.spawn(|| {
                let start = Instant::now();
                let rows = count_rows(&state);
                done.store(true, Ordering::SeqCst);
                (rows, start.elapsed())
            });
            std::thread::sleep(Duration::from_millis(150)); // o comando ja pegou a trava e preparou a contagem
            let open = state.db_manager.open.lock().unwrap();
            assert!(!done.load(Ordering::SeqCst), "the count kept the database lock until it ended");
            drop(open);
            state.db_manager.close();
            let (rows, count_time) = counting.join().unwrap();
            eprintln!("open {open_time:?}, count {count_time:?}");
            assert_eq!(rows, Ok(None), "closed while counting: the count stops");
            assert!(open_time * 3 < count_time, "the open waited for the count: open {open_time:?}, count {count_time:?}");
        });
    }

    // onda 3: abertura que falha deixa o banco anterior, o convertido nao salvo e o resultado da pesquisa de termos como
    // estavam (o titulo do comando so muda depois do Ok); uma trava envenenada (um comando que entrou em panico) nao
    // derruba abrir nem contar
    #[test]
    fn a_failed_open_keeps_the_previous_database_and_a_poisoned_lock_does_not_stop_the_commands() {
        use crate::{AppState, count_rows, open_database};
        let dir = tempdir().unwrap();
        let path = sample_duckdb(dir.path());
        let state = AppState::new(Default::default(), None);
        open_database(&state, path.to_string_lossy().into_owned(), None, &mut no_progress()).unwrap();
        let before = state.db_manager.current_path();
        assert!(before.is_some());
        let temp = converted::new_temp_path("kept.sqlite", None).unwrap();
        std::fs::write(&temp, b"").unwrap();
        *state.converted.lock().unwrap() = Some(converted::Converted::new(temp.clone()));
        let terms = state.terms_run.load(std::sync::atomic::Ordering::SeqCst);
        let missing = dir.path().join("nao_existe.duckdb").to_string_lossy().into_owned();
        assert_eq!(open_database(&state, missing.clone(), None, &mut no_progress()).err(), Some(format!("[[err.badPath]] {missing}")));
        assert_eq!(state.db_manager.current_path(), before, "a failed open keeps the open database");
        assert!(state.converted.lock().unwrap().is_some() && temp.is_file(), "a failed open keeps the unsaved conversion");
        assert_eq!(state.terms_run.load(std::sync::atomic::Ordering::SeqCst), terms, "and the term search of the open database");
        let _ = std::thread::scope(|s| s.spawn(|| {
            let _guard = (state.db_manager.open.lock().unwrap(), state.switching.lock().unwrap());
            panic!("a command panicked holding the lock");
        }).join());
        assert!(state.db_manager.open.is_poisoned() && state.switching.is_poisoned());
        assert_eq!(count_rows(&state), Ok(Some(vec![Some(5), Some(2)])));
        let opened = open_database(&state, path.to_string_lossy().into_owned(), None, &mut no_progress()).unwrap();
        assert_eq!(opened.tables, ["Other table", "points"]);
        assert!(state.converted.lock().unwrap_or_else(std::sync::PoisonError::into_inner).is_none() && !temp.exists(), "the next file drops it");
        assert_eq!(state.terms_run.load(std::sync::atomic::Ordering::SeqCst), terms + 1, "the term search of the old file stops");
    }

    // X da janela e Alt+F4: o backend so segura o fechamento com exportacao em andamento ou convertido nao salvo, e nunca
    // depois de exit_app (a interface ja perguntou)
    #[test]
    fn closing_the_window_is_held_only_for_an_export_or_an_unsaved_conversion() {
        use crate::AppState;
        use std::sync::atomic::Ordering;
        let state = AppState::new(Default::default(), None);
        assert!(!state.holds_close());
        state.exporting.store(true, Ordering::SeqCst);
        assert!(state.holds_close());
        state.exporting.store(false, Ordering::SeqCst);
        let temp = converted::new_temp_path("hold.sqlite", None).unwrap();
        std::fs::write(&temp, b"").unwrap();
        *state.converted.lock().unwrap() = Some(converted::Converted::new(temp));
        assert!(state.holds_close());
        state.exiting.store(true, Ordering::SeqCst);
        assert!(!state.holds_close());
    }

    // F4: ROLLBACK que falha (a transacao ja acabou dentro de f) vira erro, nunca um Ok com a conexao sem a transacao
    // de leitura; o erro de f vem antes
    #[test]
    fn rolled_back_reports_a_failed_rollback() {
        use crate::backend::db_manager::rolled_back;
        let conn = duckdb::Connection::open_in_memory().unwrap();
        let one = |c: &duckdb::Connection| c.query_row("SELECT 1", [], |r| r.get::<_, i64>(0)).map_err(|e| e.to_string());
        assert_eq!(rolled_back(&conn, one), Ok(1));
        let ended = rolled_back(&conn, |c| c.execute_batch("COMMIT").map_err(|e| e.to_string()));
        assert!(ended.is_err(), "{ended:?}");
        assert_eq!(rolled_back(&conn, one), Ok(1));
        let both = rolled_back(&conn, |c| c.execute_batch("COMMIT").map_err(|e| e.to_string()).and(Err::<(), _>("f".to_string())));
        assert_eq!(both, Err("f".to_string()));
    }

    // coluna INTEGER com texto dentro (o SQLite deixa): a tabela entra inteira como texto
    #[test]
    fn sqlite_values_outside_declared_type_fall_back_to_text() {
        let dir = tempdir().unwrap();
        let path = dir.path().join("loose.sqlite");
        let lite = rusqlite::Connection::open(&path).unwrap();
        lite.execute_batch("CREATE TABLE t (a INTEGER); INSERT INTO t VALUES (1), ('abc');").unwrap();
        drop(lite);
        let manager = DBManager::new();
        manager.connect(path.to_str().unwrap(), &mut no_progress()).unwrap();
        let rows = manager.query_table("t", 10, &[], "").unwrap();
        assert_eq!((rows[0]["a"].clone(), rows[1]["a"].clone()), ("1".into(), "abc".into()));
    }

    // 1.5.11: fracao numa coluna INTEGER (o SQLite deixa): a copia arredondava sem aviso (1.5 virava 2); a tabela entra inteira
    // como texto, e o inteiro grande ao lado continua exato
    #[test]
    fn sqlite_fractions_in_an_integer_column_are_never_rounded() {
        let dir = tempdir().unwrap();
        let path = dir.path().join("fraction.sqlite");
        let ddl = "CREATE TABLE t (id INTEGER, n INTEGER); INSERT INTO t VALUES (9007199254740993, 2), (1, 1.5);";
        rusqlite::Connection::open(&path).unwrap().execute_batch(ddl).unwrap();
        let manager = DBManager::new();
        manager.connect(path.to_str().unwrap(), &mut no_progress()).unwrap();
        assert_eq!(manager.query_table("t", 10, &[], "").unwrap(), [json!({ "id": "9007199254740993", "n": "2" }), json!({ "id": "1", "n": "1.5" })]);
    }

    // 1.5.1 (REVISAO1 L): DECIMAL/BOOLEAN do SQLite so com o tipo declarado se todo valor guardado cabe nele (o SQLite
    // nao confere): 1.239 nao vira 1.24, 2 e -1 nao viram true, 1e6 em DECIMAL(5,2) nao derruba a tabela
    #[test]
    fn sqlite_decimal_and_boolean_keep_the_declared_type_only_when_every_value_fits() {
        use rusqlite::types::Value::{Integer as I, Null, Real as R};
        let dir = tempdir().unwrap();
        let path = dir.path().join("fit.sqlite");
        rusqlite::Connection::open(&path)
            .unwrap()
            .execute_batch(
                "CREATE TABLE t (id INTEGER, a DECIMAL(10,2), b DECIMAL(10,2), c DECIMAL(5,2), f BOOLEAN, g BOOLEAN);
                 INSERT INTO t VALUES (1, 1.5, 1.239, 1e6, 1, 2), (2, NULL, 2, 3, 0, -1);",
            )
            .unwrap();
        let manager = DBManager::new();
        manager.connect(path.to_str().unwrap(), &mut no_progress()).unwrap();
        let types = |m: &DBManager| -> Vec<String> { m.get_table_schema("t").unwrap().into_iter().map(|c| c.col_type).collect() };
        assert_eq!(types(&manager), ["BIGINT", "DECIMAL(10,2)", "DOUBLE", "DOUBLE", "BOOLEAN", "BIGINT"]);
        let rows = manager.query_table("t", 10, &[], "").unwrap();
        let shown = [&rows[0]["a"], &rows[0]["b"], &rows[0]["c"], &rows[0]["f"], &rows[0]["g"], &rows[1]["g"]];
        assert_eq!(shown, [&json!("1.50"), &json!(1.239), &json!(1000000.0), &json!(true), &json!(2), &json!(-1)]);
        let conn = manager.export_connection(&mut ok_progress()).unwrap();
        export::export_folder(&conn, &sources(&["t"]), dir.path(), &mut ok_progress()).unwrap();
        let csv = std::fs::read_to_string(dir.path().join("t.csv")).unwrap();
        assert_eq!(csv, "\u{FEFF}id,a,b,c,f,g\r\n1,1.50,1.239,1000000.0,true,2\r\n2,,2.0,3.0,false,-1\r\n");
        let (lite, duck) = (dir.path().join("saved.sqlite"), dir.path().join("saved.duckdb"));
        export::export_database(&conn, "sqlite", None, &lite, &mut ok_progress()).unwrap();
        export::export_database(&conn, "duckdb", None, &duck, &mut ok_progress()).unwrap();
        // a classe de cada celula vem com o valor (Integer, Real, Null = typeof)
        let stored = |file: &Path| -> Vec<Vec<rusqlite::types::Value>> {
            let db = rusqlite::Connection::open(file).unwrap();
            let mut stmt = db.prepare("SELECT id, a, b, c, f, g FROM t ORDER BY id").unwrap();
            stmt.query_map([], |r| (0..6).map(|i| r.get(i)).collect()).unwrap().collect::<Result<_, _>>().unwrap()
        };
        assert_eq!(stored(&path), [[I(1), R(1.5), R(1.239), I(1000000), I(1), I(2)], [I(2), Null, I(2), I(3), I(0), I(-1)]]);
        // Salvar como SQLite: id, a e f iguais ao arquivo; b e c o mesmo numero, REAL como todo DOUBLE; g o mesmo inteiro
        assert_eq!(stored(&lite), [[I(1), R(1.5), R(1.239), R(1e6), I(1), I(2)], [I(2), Null, R(2.0), R(3.0), I(0), I(-1)]]);
        // Salvar como DuckDB: os mesmos tipos e valores da tela
        let reopened = DBManager::new();
        reopened.connect(duck.to_str().unwrap(), &mut no_progress()).unwrap();
        assert_eq!((types(&reopened), reopened.query_table("t", 10, &[], "").unwrap()), (types(&manager), rows));
    }

    // 1.5.1 (REVISAO2 L2): DECIMAL com o menor inteiro do SQLite: a conferencia nao estoura (abs daria "integer
    // overflow") e a coluna, que nao cabe em DECIMAL(10,2), fica DOUBLE como a c do teste acima
    #[test]
    fn sqlite_decimal_holding_the_smallest_integer_keeps_the_table_readable() {
        let dir = tempdir().unwrap();
        let path = dir.path().join("min.sqlite");
        let ddl = "CREATE TABLE n (id INTEGER, d DECIMAL(10,2)); INSERT INTO n VALUES (1, -9223372036854775808);";
        rusqlite::Connection::open(&path).unwrap().execute_batch(ddl).unwrap();
        let manager = DBManager::new();
        manager.connect(path.to_str().unwrap(), &mut no_progress()).unwrap();
        let types: Vec<String> = manager.get_table_schema("n").unwrap().into_iter().map(|c| c.col_type).collect();
        assert_eq!((types, manager.query_table("n", 10, &[], "").unwrap().len()), (vec!["BIGINT".to_string(), "DOUBLE".to_string()], 1));
    }

    // 1.5.1 (REVISAO3 M): REAL com digitos demais para a conta em double (>= 2^50 / 10^s) nao cabe (o DuckDB mudaria
    // 90782541791057.33 para .32); INTEGER dentro do limite cabe sempre: vai exato para o DECIMAL
    #[test]
    fn sqlite_decimal_with_too_many_digits_for_a_double_reads_as_double() {
        let dir = tempdir().unwrap();
        let path = dir.path().join("m.sqlite");
        let ddl = "CREATE TABLE m (id INTEGER, a DECIMAL(18,2), b DECIMAL(16,1), c DECIMAL(18,2));
                   INSERT INTO m VALUES (1, 90782541791057.33, 999999999999999.9, 1.25), (2, NULL, NULL, 2.5);
                   CREATE TABLE big (id INTEGER, i DECIMAL(20,0)); INSERT INTO big VALUES (1, 9007199254740993);";
        rusqlite::Connection::open(&path).unwrap().execute_batch(ddl).unwrap();
        let manager = DBManager::new();
        manager.connect(path.to_str().unwrap(), &mut no_progress()).unwrap();
        let types = |table: &str| -> Vec<String> { manager.get_table_schema(table).unwrap().into_iter().map(|c| c.col_type).collect() };
        assert_eq!([types("m"), types("big")], [vec!["BIGINT", "DOUBLE", "DOUBLE", "DECIMAL(18,2)"], vec!["BIGINT", "DECIMAL(20,0)"]]);
        let rows = manager.query_table("m", 10, &[], "").unwrap();
        assert_eq!((rows[0]["a"].as_f64(), rows[0]["b"].as_f64()), (Some(90782541791057.33), Some(999999999999999.9)));
        let conn = manager.export_connection(&mut ok_progress()).unwrap();
        export::export_folder(&conn, &sources(&["m", "big"]), dir.path(), &mut ok_progress()).unwrap();
        let csv = |name: &str| std::fs::read_to_string(dir.path().join(name)).unwrap();
        assert_eq!(csv("m.csv"), "\u{FEFF}id,a,b,c\r\n1,90782541791057.33,999999999999999.9,1.25\r\n2,,,2.50\r\n");
        assert_eq!(csv("big.csv"), "\u{FEFF}id,i\r\n1,9007199254740993\r\n");
    }

    // 1.5.1 (REVISAO3 B): BOOLEAN com um REAL que nao e 0 nem 1 fica DOUBLE (em BIGINT o DuckDB arredondaria 0.5 para 0)
    #[test]
    fn sqlite_boolean_holding_a_fraction_reads_as_double() {
        let dir = tempdir().unwrap();
        let path = dir.path().join("h.sqlite");
        let ddl = "CREATE TABLE h (id INTEGER, x BOOLEAN); INSERT INTO h VALUES (1, 0.5), (2, 1);";
        rusqlite::Connection::open(&path).unwrap().execute_batch(ddl).unwrap();
        let manager = DBManager::new();
        manager.connect(path.to_str().unwrap(), &mut no_progress()).unwrap();
        let types: Vec<String> = manager.get_table_schema("h").unwrap().into_iter().map(|c| c.col_type).collect();
        let rows = manager.query_table("h", 10, &[], "").unwrap();
        assert_eq!((types, &rows[0]["x"], &rows[1]["x"]), (vec!["BIGINT".to_string(), "DOUBLE".to_string()], &json!(0.5), &json!(1.0)));
    }

    // 1.5.1 (REVISAO6 C): Salvar como SQLite grava o DECIMAL inteiro como INTEGER exato (em REAL 9007199254740993 virava
    // 9007199254740992)
    #[test]
    fn sqlite_save_writes_an_integral_decimal_exactly() {
        let dir = tempdir().unwrap();
        let (path, out) = (dir.path().join("big.sqlite"), dir.path().join("saved.sqlite"));
        let ddl = "CREATE TABLE big (id INTEGER, i DECIMAL(20,0)); INSERT INTO big VALUES (1, 9007199254740993);";
        rusqlite::Connection::open(&path).unwrap().execute_batch(ddl).unwrap();
        let manager = DBManager::new();
        manager.connect(path.to_str().unwrap(), &mut no_progress()).unwrap();
        export::export_database(&manager.export_connection(&mut ok_progress()).unwrap(), "sqlite", None, &out, &mut ok_progress()).unwrap();
        let lite = rusqlite::Connection::open(&out).unwrap();
        let saved: (String, rusqlite::types::Value) = lite.query_row("SELECT typeof(i), i FROM big", [], |r| Ok((r.get(0)?, r.get(1)?))).unwrap();
        assert_eq!(saved, ("integer".to_string(), rusqlite::types::Value::Integer(9007199254740993)));
    }

    // 1.5.1 (REVISAO6 P): DECIMAL declarado alem do DuckDB fica no maior que cabe, como nos outros tres (p ate 38, s ate p)
    #[test]
    fn sqlite_decimal_wider_than_duckdb_is_clamped_as_in_the_others() {
        let dir = tempdir().unwrap();
        let path = dir.path().join("w.sqlite");
        let ddl = "CREATE TABLE w (id INTEGER, a DECIMAL(60,2), b DECIMAL(5,7)); INSERT INTO w VALUES (1, 1.5, 0.5);";
        rusqlite::Connection::open(&path).unwrap().execute_batch(ddl).unwrap();
        let manager = DBManager::new();
        manager.connect(path.to_str().unwrap(), &mut no_progress()).unwrap();
        let types: Vec<String> = manager.get_table_schema("w").unwrap().into_iter().map(|c| c.col_type).collect();
        export::export_folder(&manager.export_connection(&mut ok_progress()).unwrap(), &sources(&["w"]), dir.path(), &mut ok_progress()).unwrap();
        let csv = std::fs::read_to_string(dir.path().join("w.csv")).unwrap();
        assert_eq!((types, csv.as_str()), (vec!["BIGINT".to_string(), "DECIMAL(38,2)".into(), "DECIMAL(5,5)".into()], "\u{FEFF}id,a,b\r\n1,1.50,0.50000\r\n"));
    }

    // 1.5.1 (auditoria A1): INTEGER e FLOAT do SQLite sao de 64 bits; lidos como BIGINT e DOUBLE, como nas outras 3
    // (antes INTEGER e FLOAT de 32 bits: um id acima de 2147483647 punha a tabela inteira como texto e o FLOAT perdia digitos)
    #[test]
    fn sqlite_integer_and_float_keep_64_bits() {
        let dir = tempdir().unwrap();
        let path = dir.path().join("w64.sqlite");
        let ddl = "CREATE TABLE w (id INTEGER, s SMALLINT, f FLOAT); INSERT INTO w VALUES (3000000000, 100000, 3.141592653589793);";
        rusqlite::Connection::open(&path).unwrap().execute_batch(ddl).unwrap();
        let manager = DBManager::new();
        manager.connect(path.to_str().unwrap(), &mut no_progress()).unwrap();
        let types: Vec<String> = manager.get_table_schema("w").unwrap().into_iter().map(|c| c.col_type).collect();
        let rows = manager.query_table("w", 10, &[], "").unwrap();
        assert_eq!((types, &rows[0]["id"], &rows[0]["s"], &rows[0]["f"]), (vec!["BIGINT".to_string(), "BIGINT".into(), "DOUBLE".into()], &json!(3000000000i64), &json!(100000), &json!(3.141592653589793)));
    }

    #[test]
    fn sqlite_declared_types_map_to_duckdb() {
        assert_eq!(duck_type("REAL_DECIMAL(19,4)"), "DECIMAL(19,4)");
        for (declared, duck) in [
            ("INTEGER", "BIGINT"),
            ("FLOAT", "DOUBLE"),
            ("SMALLINT", "BIGINT"),
            ("int(11)", "BIGINT"),
            ("NUMERIC(10, 0)", "DECIMAL(10,0)"),
            ("decimal(60,2)", "DECIMAL(38,2)"),
            ("decimal(5,7)", "DECIMAL(5,5)"),
            ("DECIMAL(60)", "DECIMAL(38,0)"),
            ("REAL", "DOUBLE"),
            ("TEXT", "VARCHAR"),
            ("", "VARCHAR"),
            ("DATETIME", "TIMESTAMP"),
            ("TIMESTAMP", "TIMESTAMP"),
            ("BOOLEAN", "BOOLEAN"),
            ("BLOB", "BLOB"),
            ("whatever", "VARCHAR"),
            ("UHUGEINT", "UHUGEINT"),
            ("TEXT_HUGE128", "HUGEINT"),
            ("TEXT_UBIG64", "UBIGINT"),
            ("TEXT_DECIMAL(38,10)", "DECIMAL(38,10)"),
        ] {
            assert_eq!(duck_type(declared), duck, "{declared}");
        }
    }

    #[test]
    fn a_new_sqlite_declares_the_type_names_of_the_other_versions() {
        let duck = ["BIGINT", "SMALLINT", "FLOAT", "DOUBLE", "DECIMAL(19,4)", "TIMESTAMP_NS", "DATE", "VARCHAR", "UUID", "INTERVAL", "INTEGER[]"];
        let lite = ["INTEGER", "SMALLINT", "REAL", "DOUBLE", "DECIMAL(19,4)", "DATETIME", "DATE", "TEXT", "TEXT", "TEXT", "TEXT"];
        assert_eq!(duck.map(lite_type), lite);
    }

    #[test]
    fn sheet_names_follow_excel_rules_and_never_repeat() {
        let mut namer = SheetNamer::default();
        assert_eq!(namer.name("RANGER_SOSTAT", 1), "RANGER_SOSTAT");
        assert_eq!(namer.name("RANGER_SOSTAT", 2), "RANGER_SOSTAT (2)");
        // repetido sem diferenciar maiusculas
        assert_eq!(namer.name("ranger_sostat", 1), "ranger_sostat~2");
        // caracteres proibidos e apostrofos nas pontas
        assert_eq!(namer.name("a/b:c*d?e[f]g\\h", 1), "a_b_c_d_e_f_g_h");
        assert_eq!(namer.name("'quoted'", 1), "quoted");
        assert_eq!(namer.name("", 1), "Sheet");
        assert_eq!(namer.name("History", 1), "History~2");
        // corte em 31 (contando UTF-16) e colisao depois do corte
        let long = "A_VERY_LONG_TABLE_NAME_THAT_GOES_ON_1";
        let first = namer.name(long, 1);
        assert_eq!(first, "A_VERY_LONG_TABLE_NAME_THAT_GOE");
        let second = namer.name("A_VERY_LONG_TABLE_NAME_THAT_GOES_ON_2", 1);
        assert_eq!(second, "A_VERY_LONG_TABLE_NAME_THAT_G~2");
        let part = namer.name(long, 12);
        assert_eq!(part, "A_VERY_LONG_TABLE_NAME_THA (12)");
        let emoji = namer.name(&"\u{1F600}".repeat(20), 1);
        assert_eq!(emoji.encode_utf16().count(), 30);
        for name in [first, second, part, emoji] {
            assert!(name.encode_utf16().count() <= 31, "{name}");
        }
    }

    // tabela maior que o limite continua em "<nome> (2)", ...; sem linhas fica so o cabecalho
    #[test]
    fn rows_past_the_limit_continue_in_new_sheets() {
        let conn = duckdb::Connection::open_in_memory().unwrap();
        conn.execute_batch("CREATE TABLE big AS SELECT range AS id FROM range(5); CREATE TABLE empty (id INTEGER);").unwrap();
        let mut wb = rust_xlsxwriter::Workbook::new();
        let mut namer = SheetNamer::default();
        let mut tick = || Ok(());
        let sheets = export::write_sheets(&mut wb, &mut namer, &conn, "big", "SELECT * FROM big", &[], 2, &mut tick).unwrap().0;
        assert_eq!(sheets, [("big".to_string(), 2), ("big (2)".to_string(), 2), ("big (3)".to_string(), 1)]);
        let sheets = export::write_sheets(&mut wb, &mut namer, &conn, "empty", "SELECT * FROM empty", &[], 2, &mut tick).unwrap().0;
        assert_eq!(sheets, [("empty".to_string(), 0)]);
        assert_eq!(EXCEL_MAX_DATA_ROWS, 1_048_575);
        let dir = tempdir().unwrap();
        wb.save(dir.path().join("parts.xlsx")).unwrap();
    }

    // CSV: BOM UTF-8, cabecalho, virgula/aspas entre aspas, NULL vazio; xlsx de uma tabela e do banco
    #[test]
    fn table_and_result_exports_write_csv_and_xlsx() {
        let dir = tempdir().unwrap();
        let manager = DBManager::new();
        manager.connect(sample_duckdb(dir.path()).to_str().unwrap(), &mut no_progress()).unwrap();
        let conn = manager.export_connection(&mut ok_progress()).unwrap();

        let csv = dir.path().join("points.csv");
        let table = Source::Table("points".into());
        assert_eq!(export::export_source(&conn, &table, "csv", &csv, &mut ok_progress()).unwrap(), Summary { count: 2, ..Default::default() });
        let text = std::fs::read_to_string(&csv).unwrap();
        let mut lines = text.split("\r\n");
        assert_eq!(lines.next().unwrap(), "\u{FEFF}id,name,ts,d,t,n,u,ok,x");
        assert_eq!(lines.next().unwrap(), "1,\"a, \"\"b\"\"\",2026-07-14 10:00:00,2024-02-29,23:59:58.5,12.30,7,true,0.1");
        assert_eq!(lines.next().unwrap(), "2,,,,,,,,");
        // uma coluna so com NULL: "", e nao a linha em branco, que quem le um CSV pula
        let sql = Source::Sql("SELECT unnest(['a', NULL, 'b']) AS x".into());
        assert_eq!(export::export_source(&conn, &sql, "csv", &csv, &mut ok_progress()).unwrap().count, 3);
        assert_eq!(std::fs::read_to_string(&csv).unwrap(), "\u{FEFF}x\r\na\r\n\"\"\r\nb\r\n");

        // padrao item 17: "so as N linhas encontradas" = as linhas da grade com a pesquisa e os filtros (mesma regra da
        // contagem); CSV e Excel
        let (cond, params) = manager.rows_where("points", &[], "B").unwrap();
        assert_eq!(manager.get_row_count("points", &[], "B").unwrap(), 1);
        let found = Source::Rows("points".into(), cond, params);
        let found_csv = dir.path().join("found.csv");
        assert_eq!(export::export_source(&conn, &found, "csv", &found_csv, &mut ok_progress()).unwrap(), Summary { count: 1, ..Default::default() });
        let text = std::fs::read_to_string(&found_csv).unwrap();
        assert_eq!(text.split("\r\n").filter(|l| !l.is_empty()).count(), 2, "header and the one row found: {text}");
        let found_xlsx = dir.path().join("found.xlsx");
        assert_eq!(export::export_source(&conn, &found, "xlsx", &found_xlsx, &mut ok_progress()).unwrap(), Summary { count: 1, ..Default::default() });
        let (cond, params) = manager.rows_where("points", &[filter("id", json!(2))], "").unwrap();
        let by_value = Source::Rows("points".into(), cond, params);
        assert_eq!(export::export_source(&conn, &by_value, "csv", &found_csv, &mut ok_progress()).unwrap(), Summary { count: 1, ..Default::default() });
        assert!(std::fs::read_to_string(&found_csv).unwrap().contains("\r\n2,,,,,,,,\r\n"));
        assert!(manager.rows_where("missing", &[], "x").is_err());

        let sql = Source::Sql("SELECT k FROM \"Other table\" WHERE k > 2;".into());
        let xlsx = dir.path().join("result.xlsx");
        assert_eq!(export::export_source(&conn, &sql, "xlsx", &xlsx, &mut ok_progress()).unwrap(), Summary { count: 2, ..Default::default() });
        let all = dir.path().join("all.xlsx");
        assert_eq!(export::export_database(&conn, "xlsx", None, &all, &mut ok_progress()).unwrap(), Summary { count: 2, ..Default::default() });
        assert!(xlsx.metadata().unwrap().len() > 0 && all.metadata().unwrap().len() > 0);
        #[cfg(windows)]
        assert!((1..=2).all(|sheet| !xlsx_sheet(&all, sheet).0.is_empty()) && xlsx_sheet(&all, 3).0.is_empty(), "one sheet per table");
    }

    // 1.5.11: Exportar em SQLite e DuckDB: a tabela atual, as linhas achadas e marcadas dela e o resultado do SQL num arquivo com
    // uma tabela so, com o total de linhas; o Banco inteiro nos 3 formatos, com o total de tabelas. Colunas repetidas do SQL com
    // os nomes da grade, e do SQL com varios comandos o ultimo; o que nao e uma consulta e recusado sem deixar arquivo
    #[test]
    fn one_table_and_whole_database_exports_write_sqlite_and_duckdb() {
        let dir = tempdir().unwrap();
        let path = dir.path().join("open.duckdb");
        duckdb::Connection::open(&path)
            .unwrap()
            .execute_batch(
                "CREATE TABLE \"T 1\" (id INTEGER, name VARCHAR, n DECIMAL(9,2)); INSERT INTO \"T 1\" VALUES (1, 'a', 1.5), (2, 'b', 2.25), (3, 'b', NULL);
                 CREATE VIEW v AS SELECT id, name FROM \"T 1\"; CREATE TABLE query (k VARCHAR, x INTEGER); INSERT INTO query VALUES ('p', 1), ('q', 2);",
            )
            .unwrap();
        let state = crate::AppState::new(Default::default(), None);
        state.db_manager.connect(path.to_str().unwrap(), &mut no_progress()).unwrap();
        let mark = state.db_manager.table_page("v", 10, 0, &[], "", &[], None).unwrap().ids[2].clone();
        // o arquivo lido de volta: cada tabela e as linhas dela, com os nomes das colunas
        let read = |format: &str, file: &Path| -> Vec<(String, serde_json::Value)> {
            let back = DBManager::new();
            back.connect(file.to_str().unwrap(), &mut no_progress()).unwrap_or_else(|e| panic!("{format}: {e}"));
            let rows = |table: &String| json!(back.table_page(table, 10, 0, &[], "", &[], None).unwrap().rows);
            back.list_tables().unwrap().iter().map(|table| (table.clone(), rows(table))).collect()
        };
        for format in ["sqlite", "duckdb", "xlsx"] {
            let out = dir.path().join(format!("out.{format}"));
            let export = |request: serde_json::Value| {
                let mut request = request;
                (request["format"], request["path"]) = (json!(format), json!(out));
                crate::export_work(&state, &serde_json::from_value(request).unwrap(), &mut ok_progress())
            };
            assert_eq!(export(json!({ "scope": "database" })).unwrap().count, 3, "tables");
            if format == "xlsx" {
                #[cfg(windows)] // o leitor da planilha usa o tar do Windows
                for (request, titles, last) in [
                    (json!({ "scope": "table", "table": "T 1" }), "id name n", "3 b"),
                    (json!({ "scope": "table", "table": "T 1", "search": "2.25" }), "id name n", "2 b 2.25"),
                    (json!({ "scope": "marked", "table": "v", "ids": [mark] }), "id name", "3 b"),
                    (json!({ "scope": "sql", "sql": "SELECT 1 AS a, 2 AS a, 3 AS A;" }), "a a A", "1 2 3"),
                ] {
                    let count = export(request.clone()).unwrap().count;
                    let rows = xlsx_sheet(&out, 1).0;
                    let text = |row: &Vec<(String, String, String)>| row.iter().map(|cell| cell.2.as_str()).collect::<Vec<_>>().join(" ").trim().to_string();
                    assert_eq!((rows.len(), text(&rows[0]).as_str(), text(rows.last().unwrap()).as_str()), (count as usize + 1, titles, last), "{request}");
                }
                continue;
            }
            assert_eq!(read(format, &out).iter().map(|t| t.0.as_str()).collect::<Vec<_>>(), ["T 1", "query", "v"]);
            let one = |table: &str, rows: serde_json::Value| vec![(table.to_string(), rows)];
            let b2 = json!({ "id": 2, "name": "b", "n": "2.25" });
            let cases = [
                (json!({ "scope": "table", "table": "T 1" }), 3, one("T 1", json!([{ "id": 1, "name": "a", "n": "1.50" }, b2, { "id": 3, "name": "b", "n": null }]))),
                (json!({ "scope": "table", "table": "T 1", "search": "2.25" }), 1, one("T 1", json!([b2]))),
                (json!({ "scope": "marked", "table": "T 1", "ids": [1] }), 1, one("T 1", json!([b2]))),
                (json!({ "scope": "marked", "table": "v", "ids": [mark] }), 1, one("v", json!([{"id":3,"name":"b"}]))),
                (json!({ "scope": "sql", "sql": "SELECT 1 AS a, 2 AS a, 3 AS A;" }), 1, one("query", json!([{"a":1,"a_2":2,"A_3":3}]))),
                (json!({ "scope": "sql", "sql": "FROM query ORDER BY k DESC -- all" }), 2, one("query", json!([{"k":"q","x":2},{"k":"p","x":1}]))),
                (json!({ "scope": "sql", "sql": "PIVOT query ON k USING max(x)" }), 1, one("query", json!([{ "p": 1, "q": 2 }]))),
                (json!({ "scope": "sql", "sql": "SELECT 1 AS x; SELECT ';' AS a, 2 AS n; -- fim; a" }), 1, one("query", json!([{ "a": ";", "n": 2 }]))),
                (json!({ "scope": "sql", "sql": "SELECT 1 AS a -- um; dois\n UNION ALL\nSELECT 2 ORDER BY 1" }), 2, one("query", json!([{ "a": 1 }, { "a": 2 }]))),
            ];
            for (request, count, tables) in cases {
                assert_eq!(export(request.clone()).unwrap_or_else(|e| panic!("{format} {request}: {e}")), Summary { count, ..Default::default() }, "{format} {request}");
                assert_eq!(read(format, &out), tables, "{format} {request}");
            }
            std::fs::remove_file(&out).unwrap();
            for sql in ["EXPLAIN SELECT 1", "DROP TABLE query"] {
                assert!(export(json!({ "scope": "sql", "sql": sql })).is_err(), "{format} {sql}");
                assert!(!out.exists(), "{format} {sql}");
            }
            let open = serde_json::from_value(json!({ "scope": "table", "table": "T 1", "format": format, "path": path })).unwrap();
            assert_eq!(crate::export_work(&state, &open, &mut ok_progress()).unwrap_err(), "[[err.sameFile]]");
        }
        // a grade da aba SQL da os mesmos nomes (antes, a coluna repetida mostrava o valor da ultima)
        let grid = state.db_manager.run_sql("SELECT 1 AS a, 2 AS a, 3 AS A", 10).unwrap();
        assert_eq!(grid.columns.iter().map(|c| c.name.as_str()).collect::<Vec<_>>(), ["a", "a_2", "A_3"]);
        assert_eq!(grid.rows, [json!({ "a": 1, "a_2": 2, "A_3": 3 })]);
    }

    // uma coluna do arquivo com o nome da coluna da identidade fica na grade, e a marca e a da linha
    #[test]
    fn a_column_named_as_the_row_key_stays() {
        let dir = tempdir().unwrap();
        let path = dir.path().join("key.duckdb");
        let sql = "CREATE TABLE t (\"mdb2sql id\" VARCHAR, n INTEGER); INSERT INTO t VALUES ('x', 1), ('y', 2)";
        duckdb::Connection::open(&path).unwrap().execute_batch(sql).unwrap();
        let db = DBManager::new();
        db.connect(path.to_str().unwrap(), &mut no_progress()).unwrap();
        let page = db.table_page("t", 10, 0, &[], "", &[json!(1)], None).unwrap();
        assert_eq!((page.ids, page.marked_ids), (vec![json!(0), json!(1)], vec![json!(1)]));
        assert_eq!(page.rows, [json!({ "mdb2sql id": "x", "n": 1 }), json!({ "mdb2sql id": "y", "n": 2 })]);
        assert_eq!(page.marked, [json!({ "mdb2sql id": "y", "n": 2 })]);
    }

    // 1.5.11: o texto que passa do limite de uma celula do Excel (32.767) e cortado, e a gravacao diz quantos foram; o que cabe
    // inteiro nao conta
    #[test]
    fn texts_cut_at_the_excel_cell_limit_are_counted() {
        let dir = tempdir().unwrap();
        let conn = duckdb::Connection::open_in_memory().unwrap();
        conn.execute_batch("CREATE TABLE a (txt VARCHAR, l VARCHAR[]); INSERT INTO a VALUES (repeat('x', 40000), [repeat('y', 40000)]), (repeat('x', 32767), NULL); CREATE TABLE b AS SELECT txt FROM a").unwrap();
        let out = dir.path().join("cut.xlsx");
        let table = Source::Table("a".into());
        assert_eq!(export::export_source(&conn, &table, "xlsx", &out, &mut ok_progress()).unwrap(), Summary { count: 2, cut: 2 });
        assert_eq!(export::export_database(&conn, "xlsx", None, &out, &mut ok_progress()).unwrap(), Summary { count: 2, cut: 3 });
        #[cfg(windows)]
        assert_eq!(xlsx_sheet(&out, 2).0[1][0].2.len(), 32_767);
        assert_eq!(export::export_source(&conn, &table, "csv", &out, &mut ok_progress()).unwrap().cut, 0);
    }

    // padrao dos dialogos 01/12 (decisao 8): destino preso por outro programa (o Excel com o arquivo aberto) e a frase do
    // catalogo na barra; o caminho e o texto do sistema vao na linha de baixo, so para o log. O destino fica como estava
    #[cfg(windows)]
    #[test]
    fn a_locked_target_gives_the_cannot_write_sentence_and_the_system_text_below() {
        use std::os::windows::fs::OpenOptionsExt;
        let dir = tempdir().unwrap();
        let out = dir.path().join("out.csv");
        std::fs::write(&out, "old").unwrap();
        let held = std::fs::OpenOptions::new().read(true).share_mode(0).open(&out).unwrap();
        let err = export::via_partial(&out, &mut ok_progress(), |partial, _| std::fs::write(partial, "new").map_err(|e| e.to_string())).unwrap_err();
        let (first, rest) = err.split_once('\n').unwrap_or((&err, ""));
        assert_eq!(first, "[[err.cannotWrite]]", "{err}");
        assert!(rest.starts_with(&out.display().to_string()) && rest.contains("os error"), "{err}");
        drop(held);
        assert_eq!(std::fs::read_to_string(&out).unwrap(), "old");
    }

    // 1.5.0: duas instancias extraindo o mdbtools no primeiro uso: a que chega depois (rename recusado, o exe da outra
    // em uso) usa o arquivo que ja esta la e apaga o seu temporario; com outro tamanho no lugar, o erro aparece
    #[cfg(windows)]
    #[test]
    fn an_extracted_tool_already_placed_by_another_instance_is_used() {
        use std::os::windows::fs::OpenOptionsExt;
        let dir = tempdir().unwrap();
        let (file, partial) = (dir.path().join("mdb-export.exe"), dir.path().join("mdb-export.exe.1.partial"));
        std::fs::write(&file, "tool").unwrap();
        std::fs::write(&partial, "tool").unwrap();
        let held = std::fs::OpenOptions::new().read(true).share_mode(0).open(&file).unwrap();
        assert!(access::place(&partial, &file, 5).is_err() && partial.exists());
        access::place(&partial, &file, 4).unwrap();
        assert!(!partial.exists());
        drop(held);
        std::fs::write(&partial, "tool2").unwrap();
        access::place(&partial, &file, 5).unwrap();
        assert_eq!(std::fs::read_to_string(&file).unwrap(), "tool2");
    }

    // TA-D7: o erro de abrir e o do motor, sem frase em ingles do app na frente (a interface poe "Nao foi possivel abrir o
    // arquivo:" no idioma da tela)
    #[test]
    fn open_errors_are_the_engine_text_without_english_app_wrappers() {
        let dir = tempdir().unwrap();
        for name in ["bad.sqlite", "bad.duckdb"] {
            let path = dir.path().join(name);
            std::fs::write(&path, [b'x'; 4096]).unwrap();
            let err = DBManager::new().connect(path.to_str().unwrap(), &mut no_progress()).err().unwrap();
            assert!(!err.contains("Failed to"), "{name}: {err}");
        }
    }

    #[test]
    fn access_reader_prefers_odbc_then_mdbtools() {
        // o mdbtools e preparado (extraido) so quando a escolha precisa dele
        let tools = || -> Result<PathBuf, String> { Ok(PathBuf::from("cache")) };
        let broken = || -> Result<PathBuf, String> { Err("disk full".into()) };
        let unused = || -> Result<PathBuf, String> { panic!("ODBC is the reader: the mdbtools must not be extracted") };
        assert_eq!(choose_reader(None, true, tools), Ok(Reader::Odbc));
        assert_eq!(choose_reader(None, true, unused), Ok(Reader::Odbc));
        assert_eq!(choose_reader(Some("odbc"), true, unused), Ok(Reader::Odbc));
        assert!(choose_reader(Some("odbc"), false, unused).unwrap_err().contains("[[err.noOdbc]]"));
        assert_eq!(choose_reader(None, false, tools), Ok(Reader::Mdbtools));
        assert_eq!(choose_reader(Some(""), false, tools), Ok(Reader::Mdbtools));
        assert_eq!(choose_reader(Some("MDBTOOLS"), true, tools), Ok(Reader::Mdbtools));
        assert_eq!(choose_reader(Some("odbc"), true, broken), Ok(Reader::Odbc));
        // sem nenhum: diz o que instalar, no idioma da tela (chaves do catalogo); o erro do mdbtools na linha de baixo
        let err = choose_reader(None, false, broken).unwrap_err();
        assert_eq!(err, "[[err.noReader]] [[err.installAccess]]\ndisk full");
        assert!(choose_reader(Some("odbc"), false, tools).unwrap_err().contains("[[err.noOdbc]] [[err.installAccess]]"));
        assert_eq!(choose_reader(Some("mdbtools"), true, broken).unwrap_err(), "MDB2SQL_ACCESS_READER=mdbtools: [[err.noMdbtools]]\ndisk full");
        assert_eq!(choose_reader(Some("jet"), true, tools).unwrap_err(), "MDB2SQL_ACCESS_READER=jet: [[err.readerVar]]");
        assert_eq!(Reader::Odbc.label(), "Access ODBC");
        assert_eq!(Reader::Mdbtools.label(), "mdbtools");
    }

    // uma foto de mais de 1 MB num campo OLE: o mdb-export a escreve em hexadecimal numa linha so do CSV, e a conversao pelo
    // mdbtools parava nos 2 MB que uma linha pode ter por padrao
    #[test]
    fn a_large_picture_does_not_stop_the_mdbtools_conversion() {
        let dir = tempdir().unwrap();
        let csv = dir.path().join("fotos.csv");
        std::fs::write(&csv, format!("id,foto\n1,\"{}\"\n2,\"FF\"\n", "A".repeat(3 << 20))).unwrap();
        let conn = duckdb::Connection::open_in_memory().unwrap();
        access::load_csv(&conn, &csv, "fotos", Some(&vec!["INTEGER".to_string(), "BLOB".to_string()])).unwrap();
        let sizes: (i64, i64) = conn
            .query_row("SELECT max(octet_length(foto)), count(*) FROM fotos", [], |r| Ok((r.get(0)?, r.get(1)?)))
            .unwrap();
        assert_eq!(sizes, (3 << 19, 2));
    }

    #[test]
    fn mdb_schema_types_map_to_duckdb() {
        let sql = "CREATE TABLE IF NOT EXISTS \"ranger_sostat\"\n (\n\t\"rtuno\"\t\t\tNUMERIC (10, 0), \n\t\"pntnam\"\t\t\tVARCHAR (48), \n\
                   \t\"intrat\"\t\t\tDOUBLE PRECISION, \n\t\"when\"\t\t\tTIMESTAMP WITHOUT TIME ZONE, \n\t\"pic\"\t\t\tBYTEA, \n\
                   \t\"ok\"\t\t\tBOOLEAN\n);\n\nCREATE TABLE IF NOT EXISTS \"other\"\n (\n\t\"memo\"\t\t\tTEXT\n);\n";
        let tables = parse_pg_schema(sql);
        // secao 19 a: Numeric(p,0) e inteiro (RTUNO), nunca texto; acima de 18 digitos, DECIMAL exato
        assert_eq!(tables["ranger_sostat"], ["BIGINT", "VARCHAR", "DOUBLE", "TIMESTAMP", "BLOB", "BOOLEAN"]);
        assert_eq!(pg_to_duck("NUMERIC (20, 0)"), "DECIMAL(20,0)");
        assert_eq!(tables["other"], ["VARCHAR"]);
        assert_eq!(pg_to_duck("REAL"), "FLOAT");
        assert_eq!(pg_to_duck("SERIAL"), "INTEGER");
        assert_eq!(pg_to_duck("NUMERIC (60, 2)"), "DOUBLE");
        // Moeda: o mdbtools declara NUMERIC(15,2) mas exporta 4 casas
        assert_eq!(pg_to_duck("NUMERIC(15,2)"), "DECIMAL(19,4)");
        assert_eq!(pg_to_duck("NUMERIC (15, 2)"), "DECIMAL(15,2)");
    }

    // Banco Access real (fora do git): MDB2SQL_TEST_ACCDB=<copia do .accdb> e MDB2SQL_TEST_DUCKDB=<conversao de
    // referencia .duckdb>; MDB2SQL_TEST_SQLITE=<referencia .sqlite> (opcional). Abre pelo mdbtools (e pelo ODBC se
    // o driver existir), confere tabelas e linhas do SQLite convertido contra as referencias, compara os leitores
    // celula a celula e testa a pesquisa na tabela inteira. Sem as variaveis o teste nao faz nada.
    #[test]
    fn real_access_file_converts_to_sqlite_like_the_reference() {
        let _access = lock(&ACCESS);
        let (Ok(accdb), Ok(reference)) = (std::env::var("MDB2SQL_TEST_ACCDB"), std::env::var("MDB2SQL_TEST_DUCKDB")) else {
            eprintln!("MDB2SQL_TEST_ACCDB/MDB2SQL_TEST_DUCKDB not set, skipping");
            return;
        };
        let reference_sqlite = std::env::var("MDB2SQL_TEST_SQLITE").ok();
        let conn = duckdb::Connection::open_in_memory().unwrap();
        conn.execute_batch(&format!("ATTACH '{reference}' AS ref (READ_ONLY)")).unwrap();
        let tables: Vec<String> = conn
            .prepare("SELECT table_name FROM duckdb_tables() WHERE database_name = 'ref' ORDER BY 1")
            .unwrap()
            .query_map([], |r| r.get(0))
            .unwrap()
            .collect::<Result<_, _>>()
            .unwrap();
        let q = |t: &str| format!("\"{}\"", t.replace('"', "\"\""));
        let count = |sql: String| -> i64 { conn.query_row(&sql, [], |r| r.get(0)).unwrap_or_else(|e| panic!("{sql}: {e}")) };
        let lite_count = |lite: &rusqlite::Connection, t: &str| -> i64 {
            lite.query_row(&format!("SELECT count(*) FROM {}", q(t)), [], |r| r.get(0)).unwrap_or_else(|e| panic!("{t}: {e}"))
        };
        let reference_lite = reference_sqlite.as_ref().map(|p| rusqlite::Connection::open(p).unwrap());

        let dir = tempdir().unwrap();
        let readers: Vec<&str> = if access::odbc_installed() { vec!["mdbtools", "odbc"] } else { vec!["mdbtools"] };
        for reader in &readers {
            let manager = DBManager::new();
            let started = std::time::Instant::now();
            // tempo de cada etapa (ler o Access, gravar o SQLite, carregar), para o README
            let mut step_started = (Step::Read, std::time::Instant::now());
            let opened = manager
                .connect_with(&accdb, Some(reader), &mut |step, _, _, _| {
                    if step != step_started.0 {
                        eprintln!("{reader} {:?}: {:?}", step_started.0, step_started.1.elapsed());
                        step_started = (step, std::time::Instant::now());
                    }
                })
                .unwrap();
            eprintln!("{reader} {:?}: {:?}", step_started.0, step_started.1.elapsed());
            let lite_path = opened.converted.as_ref().expect("Access opens through a converted SQLite").path().to_path_buf();
            let lite = rusqlite::Connection::open_with_flags(&lite_path, rusqlite::OpenFlags::SQLITE_OPEN_READ_ONLY).unwrap();
            let lite_tables: Vec<String> = lite
                .prepare("SELECT name FROM sqlite_master WHERE type = 'table' ORDER BY name")
                .unwrap()
                .query_map([], |r| r.get(0))
                .unwrap()
                .collect::<Result<_, _>>()
                .unwrap();
            assert_eq!(lite_tables, tables, "{reader}: tables of the converted SQLite");
            let mut rows = 0;
            for t in &tables {
                let expected = count(format!("SELECT count(*) FROM ref.{}", q(t)));
                assert_eq!(lite_count(&lite, t), expected, "{reader} {t}");
                if let Some(other) = &reference_lite {
                    assert_eq!(lite_count(other, t), expected, "reference .sqlite x .duckdb {t}");
                }
                assert_eq!(manager.get_row_count(t, &[], "").unwrap(), expected, "{reader} session {t}");
                rows += expected;
            }
            eprintln!(
                "{reader}: {}, {} tables, {rows} rows = reference, in {:?}",
                opened.source,
                tables.len(),
                started.elapsed()
            );
            drop(lite);
            let out = dir.path().join(format!("{reader}.duckdb"));
            export::export_database(&manager.export_connection(&mut ok_progress()).unwrap(), "duckdb", None, &out, &mut ok_progress()).unwrap();
            conn.execute_batch(&format!("ATTACH '{}' AS {reader} (READ_ONLY)", out.display())).unwrap();

            // pesquisa na tabela inteira: termo alem das 100 primeiras linhas, todas as palavras na mesma celula
            if *reader == "mdbtools" {
                let mut found = Vec::new();
                for t in &tables {
                    let hits = manager.get_row_count(t, &[], "tension de campo").unwrap();
                    if hits > 0 {
                        let first_page = manager.query_table(t, 100, &[], "").unwrap();
                        let in_first_page = first_page.iter().any(|row| {
                            row.as_object().unwrap().values().any(|v| v.as_str().is_some_and(|s| s.contains("TENSION DE CAMPO")))
                        });
                        assert_eq!(manager.query_table(t, 1000, &[], "campo TENSIÓN").unwrap().len() as i64, hits, "{t}");
                        found.push((t.clone(), hits, in_first_page));
                    }
                }
                eprintln!("search \"tension de campo\": {found:?}");
                assert!(found.iter().any(|(_, _, first)| !first), "a hit beyond the first 100 rows");
                // "Todas as tabelas" acha as mesmas tabelas com as mesmas contagens (o termo so existe em texto)
                let started = std::time::Instant::now();
                let mut everywhere: Vec<(String, i64)> =
                    manager.search_tables("tension de campo", &|| false).unwrap().into_iter().map(|f| (f.table, f.count)).collect();
                eprintln!("search in all {} tables: {:?}", tables.len(), started.elapsed());
                everywhere.sort();
                let mut expected: Vec<(String, i64)> = found.iter().map(|(t, n, _)| (t.clone(), *n)).collect();
                expected.sort();
                assert_eq!(everywhere, expected);
                // adendo: o ponto RTUNO 50 / PNTNO 9 (texto em espanhol) e achado por "tension de campo" e nao por
                // "tensao de campo" (portugues; sem busca aproximada). Outras linhas do DB4 tem TENSÃO em portugues.
                if tables.iter().any(|t| t == "RANGER_SOANLG") {
                    let point = [filter("RTUNO", json!(50)), filter("PNTNO", json!(9))];
                    let rows = manager.query_table("RANGER_SOANLG", 10, &point, "tension de campo").unwrap();
                    eprintln!("RANGER_SOANLG RTUNO 50 PNTNO 9: {rows:?}");
                    assert!(!rows.is_empty());
                    assert_eq!(manager.get_row_count("RANGER_SOANLG", &point, "tensao de campo").unwrap(), 0);
                }
            }
        }
        if readers.len() == 2 {
            let mut differences = Vec::new();
            for t in &tables {
                let t = q(t);
                let diff = count(format!(
                    "SELECT count(*) FROM ((SELECT * FROM odbc.{t} EXCEPT ALL SELECT * FROM mdbtools.{t}) \
                     UNION ALL (SELECT * FROM mdbtools.{t} EXCEPT ALL SELECT * FROM odbc.{t}))"
                ));
                if diff != 0 {
                    differences.push(format!("{t}: {diff}"));
                }
            }
            eprintln!("{} tables, readers differ in: {differences:?}", tables.len());
            assert!(differences.is_empty(), "{differences:?}");
        }
    }

    // decisao 5: o Cancelar da abertura para a conversao do Access na proxima tabela, na leitura ou na gravacao do
    // SQLite, com o erro do catalogo (sem o prefixo do leitor); o banco aberto antes continua aberto e a abertura
    // seguinte comeca sem o pedido antigo
    #[test]
    fn cancelling_stops_the_access_conversion_at_the_next_table_and_keeps_the_open_database() {
        let _access = lock(&ACCESS);
        let dir = tempdir().unwrap();
        let before = dir.path().join("before.duckdb");
        duckdb::Connection::open(&before).unwrap().execute_batch("CREATE TABLE kept (a INTEGER)").unwrap();
        let manager = DBManager::new();
        use std::sync::atomic::Ordering::SeqCst;
        // cada abertura tem um numero (a tela o da) e o Cancelar leva o da abertura que ele cancela
        let next = || manager.opening.fetch_add(1, SeqCst) + 1;
        let cancel = || manager.cancel_open.store(manager.opening.load(SeqCst), SeqCst);
        cancel(); // pedido antigo, de outra abertura: nao cancela esta
        next();
        manager.connect(before.to_str().unwrap(), &mut no_progress()).unwrap();
        let mdb = std::path::Path::new(env!("CARGO_MANIFEST_DIR")).join("tests").join("data").join("sample.mdb");
        for at in [Step::Read, Step::Convert] {
            let mut seen = Vec::new();
            next();
            let stopped = manager.connect_with(mdb.to_str().unwrap(), Some("mdbtools"), &mut |step, done, _, _| {
                seen.push((step, done));
                if step == at {
                    cancel();
                }
            });
            assert_eq!(stopped.err(), Some("[[err.openCancelled]]".to_string()), "{at:?}");
            assert_eq!(seen.last(), Some(&(at, 0)), "{at:?}: no table after the one it was cancelled at");
            assert_eq!(manager.list_tables().unwrap(), ["kept"]);
            // 1.5.1: os workers param no Cancelar: nenhum CSV do mdb-export fica na pasta temporaria
            assert_eq!(own_mdbtools_csvs(), Vec::<String>::new(), "{at:?}");
        }
        // o Cancelar que chega na ultima tabela (nenhuma conferencia vinha depois dela) tambem vale: nada abre (PR 28)
        next();
        let late = manager.connect_with(mdb.to_str().unwrap(), Some("mdbtools"), &mut |step, done, total, _| {
            if step == Step::Convert && done + 1 == total {
                cancel();
            }
        });
        assert_eq!(late.err(), Some("[[err.openCancelled]]".to_string()));
        assert_eq!(manager.list_tables().unwrap(), ["kept"]);
        // o Cancelar que chega antes de a abertura comecar (os primeiros milissegundos) tambem vale (1.5.1)
        next();
        cancel();
        let early = manager.connect(before.to_str().unwrap(), &mut no_progress());
        assert_eq!(early.err(), Some("[[err.openCancelled]]".to_string()));
        next();
        let opened = manager.connect_with(mdb.to_str().unwrap(), Some("mdbtools"), &mut no_progress());
        assert_eq!(opened.map(|o| o.source), Ok("mdbtools".to_string())); // 1.5.2: so o leitor; a tela diz "convertido"
    }

    // .mdb pequeno versionado (tests/data/sample.mdb, scripts/make_test_mdb.ps1): pelo mdbtools vira um SQLite
    // com os tipos e os NULL preservados, e o app le dali. Roda em qualquer maquina com o mdbtools (embutido ou PATH).
    #[test]
    fn sample_mdb_converts_to_sqlite_with_types_and_nulls() {
        let _access = lock(&ACCESS);
        let manager = DBManager::new();
        // caminho completo: relativo nao abre (BRIEF secao 14)
        let mdb = std::path::Path::new(env!("CARGO_MANIFEST_DIR")).join("tests").join("data").join("sample.mdb");
        let opened = manager.connect_with(mdb.to_str().unwrap(), Some("mdbtools"), &mut no_progress()).unwrap();
        assert_eq!(opened.source, "mdbtools");
        assert_eq!(manager.list_tables().unwrap(), ["Empty", "Sample Types"]);
        assert_eq!(manager.get_row_count("Empty", &[], "").unwrap(), 0);

        let lite_path = opened.converted.as_ref().unwrap().path().to_path_buf();
        assert!(lite_path.starts_with(&converted::temp_dirs(None)[0]));
        let lite = rusqlite::Connection::open_with_flags(&lite_path, rusqlite::OpenFlags::SQLITE_OPEN_READ_ONLY).unwrap();
        let declared: Vec<(String, String)> = lite
            .prepare("SELECT name, type FROM pragma_table_info('Sample Types')")
            .unwrap()
            .query_map([], |r| Ok((r.get(0)?, r.get(1)?)))
            .unwrap()
            .collect::<Result<_, _>>()
            .unwrap();
        let declared: Vec<String> = declared.into_iter().map(|(n, t)| format!("{n} {t}")).collect();
        assert_eq!(
            declared,
            [
                "id INTEGER",
                "tiny SMALLINT",
                "small INTEGER",
                "price DECIMAL(19,4)",
                "exact DECIMAL(18,4)",
                "ratio DOUBLE",
                "name TEXT",
                "note TEXT",
                "happened DATETIME",
                "flag BOOLEAN",
                "raw BLOB"
            ]
        );
        // no arquivo: decimal como numero (REAL, ~15 digitos), NULL como NULL, binario como BLOB
        let (exact, raw, null_name): (f64, Vec<u8>, Option<String>) = lite
            .query_row(
                "SELECT exact, raw, (SELECT name FROM \"Sample Types\" WHERE id = 2) FROM \"Sample Types\" WHERE id = 1",
                [],
                |r| Ok((r.get(0)?, r.get(1)?, r.get(2)?)),
            )
            .unwrap();
        assert!((exact - 12345678901234.5683).abs() < 0.01, "{exact}");
        assert_eq!((raw, null_name), (vec![0, 1, 254, 255], None));
        // Moeda que cabe num DOUBLE vai como numero: o sqlite3 compara e soma como numero (nao como texto)
        let (price_type, over_20, total): (String, i64, f64) = lite
            .query_row(
                "SELECT (SELECT typeof(price) FROM \"Sample Types\" WHERE id = 1), count(*), sum(price) FROM \"Sample Types\" WHERE price > 20",
                [],
                |r| Ok((r.get(0)?, r.get(1)?, r.get(2)?)),
            )
            .unwrap();
        assert_eq!((price_type.as_str(), over_20, total), ("real", 1, 1234567.8912));
        // secoes 19 h e 20: o tipo e da coluna (o schema acima: DECIMAL(19,4), DECIMAL(18,4), DOUBLE...) e coluna numerica
        // tem numero: nenhum texto nas colunas numericas do SQLite convertido
        let text_in_numbers: i64 = lite
            .query_row(
                "SELECT count(*) FILTER (WHERE 'text' IN (typeof(id), typeof(tiny), typeof(small), typeof(price), typeof(exact), typeof(ratio))) FROM \"Sample Types\"",
                [],
                |r| r.get(0),
            )
            .unwrap();
        assert_eq!(text_in_numbers, 0);
        drop(lite);

        // o que o app mostra veio do SQLite e tem os tipos do Access
        let schema: Vec<String> = manager.get_table_schema("Sample Types").unwrap().into_iter().map(|c| c.col_type).collect();
        assert_eq!(
            schema,
            [
                "INTEGER", "SMALLINT", "INTEGER", "DECIMAL(19,4)", "DECIMAL(18,4)", "DOUBLE", "VARCHAR", "VARCHAR",
                "TIMESTAMP", "BOOLEAN", "BLOB"
            ]
        );
        let rows = manager.query_table("Sample Types", 10, &[], "").unwrap();
        assert_eq!(rows.len(), 3);
        let first = &rows[0];
        assert_eq!(first["id"], json!(1));
        assert_eq!(first["tiny"], json!(255));
        assert_eq!(first["price"], json!("1234567.8912"));
        // o decimal de 18 digitos passou por REAL no SQLite (secao 19 h): ~15 digitos certos
        assert!(first["exact"].as_str().unwrap().starts_with("12345678901234.56"), "{}", first["exact"]);
        assert_eq!(first["ratio"], json!(0.1));
        assert_eq!(first["name"], json!("Ação, \"aspas\""));
        assert_eq!(first["note"].as_str().unwrap().lines().collect::<Vec<_>>(), ["linha 1", "linha 2"]);
        assert_eq!(first["happened"], json!("2026-07-14 10:30:05"));
        assert_eq!(first["flag"], json!(true));
        // NULL do Access continua NULL (o Sim/Nao do Access nunca e nulo)
        let second = rows[1].as_object().unwrap();
        for (column, value) in second {
            match column.as_str() {
                "id" => assert_eq!(value, &json!(2)),
                "flag" => assert_eq!(value, &json!(false)),
                _ => assert_eq!(value, &json!(null), "{column}"),
            }
        }
        assert_eq!(rows[2]["happened"], json!("1899-12-30 00:00:00"));
        assert_eq!(rows[2]["price"], json!("-0.0001"));
        // shortcut: o mdbtools exporta texto vazio igual a NULL (limite do mdb-export); o ODBC le ""
        assert_eq!(rows[2]["name"], json!(null));

        // pesquisa no banco: palavras na mesma celula, sem acento e sem maiusculas
        assert_eq!(manager.get_row_count("Sample Types", &[], "acao ASPAS").unwrap(), 1);
        assert_eq!(manager.get_row_count("Sample Types", &[], "acao linha").unwrap(), 0);

        // o temporario some quando o Converted vai embora (Apagar, fechar ou sair)
        drop(opened);
        assert!(!lite_path.exists());
    }

    // Moeda/decimal no SQLite convertido: quem abre o arquivo no sqlite3 (ou outro programa) compara e soma como
    // numero, nao como texto. nwind.mdb do mdbtestdata (copia fora do git): MDB2SQL_TEST_NWIND=<copia>.
    // Esperado (Products.UnitPrice, Moeda): 37 linhas > 20, soma 1695.11, maiores 263.5, 123.79, 97.0
    #[test]
    fn currency_in_the_converted_sqlite_compares_as_a_number() {
        let _access = lock(&ACCESS);
        let Ok(nwind) = std::env::var("MDB2SQL_TEST_NWIND") else {
            eprintln!("MDB2SQL_TEST_NWIND not set, skipping");
            return;
        };
        let manager = DBManager::new();
        // Access 97: o driver ODBC, quando existe, recusa o arquivo e a abertura passa ao mdbtools
        let opened = manager.connect_with(&nwind, None, &mut no_progress()).unwrap();
        assert_eq!(opened.source, "mdbtools");
        let lite = rusqlite::Connection::open_with_flags(
            opened.converted.as_ref().unwrap().path(),
            rusqlite::OpenFlags::SQLITE_OPEN_READ_ONLY,
        )
        .unwrap();
        let declared: String =
            lite.query_row("SELECT type FROM pragma_table_info('Products') WHERE name = 'UnitPrice'", [], |r| r.get(0)).unwrap();
        let types: Vec<(String, i64)> = lite
            .prepare("SELECT typeof(UnitPrice), count(*) FROM Products GROUP BY 1 ORDER BY 1")
            .unwrap()
            .query_map([], |r| Ok((r.get(0)?, r.get(1)?)))
            .unwrap()
            .collect::<Result<_, _>>()
            .unwrap();
        let (count, sum): (i64, f64) =
            lite.query_row("SELECT count(*), sum(UnitPrice) FROM Products WHERE UnitPrice > 20", [], |r| Ok((r.get(0)?, r.get(1)?))).unwrap();
        let top: Vec<rusqlite::types::Value> = lite
            .prepare("SELECT UnitPrice FROM Products ORDER BY UnitPrice DESC LIMIT 3")
            .unwrap()
            .query_map([], |r| r.get(0))
            .unwrap()
            .collect::<Result<_, _>>()
            .unwrap();
        eprintln!("sqlite3: UnitPrice {declared}, typeof {types:?}, > 20: {count} rows, sum {sum:.2}, top {top:?}");
        // a mesma conta na aba SQL do app (DuckDB sobre o SQLite carregado)
        let app = manager
            .run_sql("SELECT count(*) AS n, sum(UnitPrice) AS s FROM Products WHERE UnitPrice > 20", 10)
            .unwrap();
        let app_top = manager.run_sql("SELECT UnitPrice FROM Products ORDER BY UnitPrice DESC LIMIT 3", 10).unwrap();
        eprintln!("app SQL tab: {:?} top {:?}", app.rows, app_top.rows);
        // o preco inteiro (42 linhas) vai como INTEGER exato desde a 1.5.1; nenhum como texto
        assert_eq!(types, [("integer".to_string(), 42), ("real".to_string(), 35)]);
        assert_eq!((count, format!("{sum:.2}")), (37, "1695.11".to_string()));
        use rusqlite::types::Value::{Integer, Real};
        assert_eq!(top, [Real(263.5), Real(123.79), Integer(97)]);
        assert_eq!(app.rows[0]["n"], json!(37));
        assert_eq!(app.rows[0]["s"], json!("1695.1100"));
        let app_top: Vec<&serde_json::Value> = app_top.rows.iter().map(|r| &r["UnitPrice"]).collect();
        assert_eq!(app_top, [&json!("263.5000"), &json!("123.7900"), &json!("97.0000")]);
    }

    // REGRA_DESEMPENHO: um caso por processo (o pico de memoria e do processo inteiro). Roda so com
    // MDB2SQL_BENCH_CASE = odbc | mdbtools | open | export_sqlite | export_duckdb e MDB2SQL_BENCH_PATH = arquivo;
    // MDB2SQL_BENCH_SAVE = onde copiar o SQLite convertido (para medir depois o "reabrir o SQLite salvo").
    // Imprime "BENCH caso a_lista=s b_tabela1=s c_contagens=s d_resto=s total=s pico_mb=N" na ordem do app (scripts de
    // medicao no tmp, nao no repo): a = lista na tela, b = 1a tabela com linhas, c = coluna Linhas preenchida,
    // d = o que a 1a pesquisa em todas as tabelas, o SQL ou a exportacao ainda esperam (export_connection)
    #[test]
    fn bench_open_protocol() {
        let _access = lock(&ACCESS);
        let (Ok(case), Ok(path)) = (std::env::var("MDB2SQL_BENCH_CASE"), std::env::var("MDB2SQL_BENCH_PATH")) else {
            return;
        };
        let started = std::time::Instant::now();
        let manager = DBManager::new();
        let reader = match case.as_str() {
            "odbc" | "mdbtools" => Some(case.as_str()),
            _ => None,
        };
        let opened = manager.connect_with(&path, reader, &mut no_progress()).unwrap();
        let tables = manager.list_tables().unwrap();
        let list = started.elapsed().as_secs_f64();
        // onda 4: terms_whole | terms_contains com MDB2SQL_BENCH_TERMS = arquivo dos termos: a pesquisa em todas as
        // tabelas, a grade da 1a tabela achada e o relatorio (as linhas de todas as achadas lidas inteiras)
        if let Some(mode) = case.strip_prefix("terms_") {
            use crate::backend::terms;
            let pasted = std::fs::read_to_string(std::env::var("MDB2SQL_BENCH_TERMS").unwrap()).unwrap();
            let terms: Vec<String> = pasted.lines().map(String::from).collect();
            let conn = manager.export_connection(&mut ok_progress()).unwrap();
            let t = std::time::Instant::now();
            let hits = terms::search(&conn, &terms, terms::Ignore { blank: true, dash: true }, mode == "whole", &tables, &mut ok_progress()).unwrap();
            let search = t.elapsed().as_secs_f64();
            let mut found: Vec<String> = hits.iter().map(|h| h.table.clone()).collect();
            found.dedup();
            let t = std::time::Instant::now();
            let grid = found.first().map_or(0, |table| terms::rows(&conn, table, 1000, &[]).unwrap().rows.len());
            let first = t.elapsed().as_secs_f64();
            let t = std::time::Instant::now();
            let rows: i64 = terms::report(&conn, &found, &Default::default()).unwrap().iter().map(|v| conn.query_row(&format!("SELECT count(*) FROM ({})", v.select()), [], |r| r.get::<_, i64>(0)).unwrap()).sum();
            let report = t.elapsed().as_secs_f64();
            println!("BENCH {case} busca={search:.2} grade1={first:.2} relatorio={report:.2} acertos={} tabelas={} linhas_grade={grid} linhas_relatorio={rows}", hits.len(), found.len());
            return;
        }
        // primeira tabela visivel: o que a tela pede ao abrir (esquema, 100 linhas, contagem)
        manager.get_table_schema(&tables[0]).unwrap();
        manager.query_table(&tables[0], 100, &[], "").unwrap();
        manager.get_row_count(&tables[0], &[], "").unwrap();
        let first = started.elapsed().as_secs_f64();
        // a coluna Linhas, pedida depois da 1a tabela (comando table_rows: row_count e run fora do lock)
        let rows = manager.row_count().unwrap().run().unwrap();
        let counted = started.elapsed().as_secs_f64();
        let t = std::time::Instant::now();
        drop(manager.export_connection(&mut ok_progress()).unwrap());
        let rest = t.elapsed().as_secs_f64();
        let mut total = first;
        if let Some(format) = case.strip_prefix("export_") {
            let out = tempdir().unwrap();
            let t = std::time::Instant::now();
            export::export_database(&manager.export_connection(&mut ok_progress()).unwrap(), format, None, &out.path().join(format!("x.{format}")), &mut ok_progress())
                .unwrap();
            total = t.elapsed().as_secs_f64(); // so a exportacao
        }
        if let (Ok(save), Some(lite)) = (std::env::var("MDB2SQL_BENCH_SAVE"), opened.converted.as_ref()) {
            std::fs::copy(lite.path(), save).unwrap();
        }
        let peak = if cfg!(windows) {
            let out = std::process::Command::new("powershell")
                .args(["-NoProfile", "-Command", &format!("(Get-Process -Id {}).PeakWorkingSet64", std::process::id())])
                .output()
                .unwrap();
            String::from_utf8_lossy(&out.stdout).trim().parse::<u64>().unwrap_or(0) / 1_048_576
        } else {
            0
        };
        let counted_rows: i64 = rows.iter().flatten().sum();
        println!(
            "BENCH {case} a_lista={list:.2} b_tabela1={first:.2} c_contagens={counted:.2} d_resto={rest:.2} total={total:.2} pico_mb={peak} tabelas={} linhas={counted_rows}",
            tables.len()
        );
    }

    // REGRA_X11: (ambiente, os-release, servidor X) -> (backend, aviso)
    #[test]
    fn linux_display_prefers_x11_and_warns_on_wayland_fallback() {
        use crate::backend::display::{BACKENDS, Decision, DisplayWarning, HELP_LINK, decide};
        let run = |vars: &[(&str, &str)], os: &str, x_alive: bool| {
            let vars: Vec<(String, String)> = vars.iter().map(|(k, v)| (k.to_string(), v.to_string())).collect();
            let env = move |name: &str| vars.iter().find(|(k, _)| k == name).map(|(_, v)| v.clone());
            decide(&env, os, &|socket| {
                assert_eq!(socket, "/tmp/.X11-unix/X0");
                x_alive
            })
        };
        let debian = "PRETTY_NAME=\"Debian GNU/Linux 13 (trixie)\"\nID=debian\n";
        let warning = |missing, display: &str, distro: &str, command| Decision::Use {
            backend: BACKENDS,
            warning: Some(DisplayWarning { missing, display: display.into(), distro: distro.into(), command, link: HELP_LINK }),
        };
        // escolha do usuario: respeitada, sem aviso
        assert_eq!(run(&[("GDK_BACKEND", "wayland")], debian, false), Decision::UserChoice);
        // X11 respondendo: x11 primeiro, sem aviso; DISPLAY remoto nao e testado
        assert_eq!(run(&[("DISPLAY", ":0")], debian, true), Decision::Use { backend: "x11,wayland", warning: None });
        assert_eq!(run(&[("DISPLAY", "host:10")], debian, false), Decision::Use { backend: BACKENDS, warning: None });
        // sem DISPLAY, com Wayland: reserva + aviso com o comando da distro
        let wayland = [("WAYLAND_DISPLAY", "wayland-0")];
        assert_eq!(
            run(&wayland, debian, true),
            warning("no_display", "", "Debian GNU/Linux 13 (trixie)", Some("sudo apt install xwayland"))
        );
        // DISPLAY definido mas sem servidor X
        assert_eq!(
            run(&[("DISPLAY", ":0.0"), ("WAYLAND_DISPLAY", "wayland-0")], debian, false),
            warning("no_server", ":0.0", "Debian GNU/Linux 13 (trixie)", Some("sudo apt install xwayland"))
        );
        let families = [
            ("PRETTY_NAME=\"Ubuntu 24.04 LTS\"\nID=ubuntu\nID_LIKE=debian\n", Some("sudo apt install xwayland")),
            ("PRETTY_NAME=\"Fedora Linux 43\"\nID=fedora\n", Some("sudo dnf install xorg-x11-server-Xwayland")),
            ("PRETTY_NAME=\"Rocky Linux 10\"\nID=\"rocky\"\nID_LIKE=\"rhel centos fedora\"\n", Some("sudo dnf install xorg-x11-server-Xwayland")),
            ("PRETTY_NAME=\"Arch Linux\"\nID=arch\n", Some("sudo pacman -S xorg-xwayland")),
            ("PRETTY_NAME=\"openSUSE Tumbleweed\"\nID=\"opensuse-tumbleweed\"\nID_LIKE=\"opensuse suse\"\n", Some("sudo zypper install xwayland")),
            ("PRETTY_NAME=\"NixOS 25.11\"\nID=nixos\n", None),
        ];
        for (os, command) in families {
            let Decision::Use { warning: Some(w), .. } = run(&wayland, os, true) else { panic!("{os}") };
            assert_eq!(w.command, command, "{os}");
            assert!(os.contains(&w.distro), "{os}");
        }
        assert_eq!(run(&wayland, "", true), warning("no_display", "", "Linux", None));
        // sem X11 e sem Wayland: erro (o processo sai com codigo 1)
        assert_eq!(run(&[], debian, false), Decision::NoDisplay);
        assert_eq!(run(&[("DISPLAY", ":0")], debian, false), Decision::NoDisplay);
    }

    // revisao do diff 1.4.1: a exportacao de um SQLite copia antes as tabelas que faltam (segundos); um Cancelar ou Sair
    // nessa copia vale (a janela ja segura o fechar) e a exportacao para em vez de gravar o arquivo inteiro
    #[test]
    fn a_cancel_during_the_sqlite_copy_stops_the_export() {
        use crate::{AppState, start_export};
        use std::sync::atomic::Ordering;
        let dir = tempdir().unwrap();
        let path = dir.path().join("many.sqlite");
        let ddl: String = (0..300).map(|i| format!("CREATE TABLE t{i} AS WITH RECURSIVE n(x) AS (SELECT 1 UNION ALL SELECT x + 1 FROM n WHERE x < 200) SELECT x, 'v' || x AS y FROM n;")).collect();
        rusqlite::Connection::open(&path).unwrap().execute_batch(&ddl).unwrap();
        let state = AppState::new(Default::default(), None);
        state.db_manager.connect(path.to_str().unwrap(), &mut no_progress()).unwrap();
        std::thread::scope(|scope| {
            let export = scope.spawn(|| start_export(&state, None, false, &mut ok_progress()).map(|_| ()));
            while !state.exporting.load(Ordering::SeqCst) && !export.is_finished() {
                std::thread::yield_now();
            }
            state.cancel_export.store(true, Ordering::SeqCst); // o Cancelar durante a copia
            assert_eq!(export.join().unwrap(), Err("[[err.exportCancelled]]".to_string()));
        });
        assert!(!state.exporting.load(Ordering::SeqCst));
    }

    // 1.5.11: o Cancelar que chega nas ultimas linhas ainda vale, em todo formato: o arquivo que ja estava no destino fica
    #[test]
    fn a_cancel_at_the_end_of_an_export_keeps_the_old_file() {
        let dir = tempdir().unwrap();
        let out = dir.path().join("t.csv");
        let conn = duckdb::Connection::open_in_memory().unwrap();
        conn.execute_batch("CREATE TABLE t AS SELECT 1 AS n").unwrap();
        for format in ["csv", "xlsx", "sqlite", "duckdb", "folder"] {
            std::fs::write(&out, "old").unwrap();
            let (table, mut calls) = (sources(&["t"]), 0);
            let progress = &mut |_: usize, _: usize, _: &str| {
                calls += 1;
                if calls > 1 { Err("Export cancelled".to_string()) } else { Ok(()) }
            };
            let done = match format {
                "folder" => export::export_folder(&conn, &table, dir.path(), progress),
                "csv" | "xlsx" => export::export_source(&conn, &table[0], format, &out, progress),
                _ => export::write_tables(&conn, &table, format, None, &out, progress),
            };
            assert_eq!((done, std::fs::read_to_string(&out).unwrap().as_str()), (Err("Export cancelled".to_string()), "old"), "{format}");
        }
    }

    // 1.5.11: o Cancelar para a consulta que a exportacao esta rodando, e nao so entre uma tabela e outra (a desta view leva
    // mais de um minuto)
    #[test]
    fn cancel_stops_the_query_an_export_is_running() {
        let dir = tempdir().unwrap();
        let path = dir.path().join("slow.duckdb");
        duckdb::Connection::open(&path).unwrap().execute_batch("CREATE VIEW slow AS SELECT sum(hash(i) % 7) AS n FROM range(4000000000) t(i)").unwrap();
        let state = crate::AppState::new(Default::default(), None);
        state.db_manager.connect(path.to_str().unwrap(), &mut no_progress()).unwrap();
        let request = serde_json::from_value(json!({ "scope": "table", "table": "slow", "format": "duckdb", "path": dir.path().join("out.duckdb") })).unwrap();
        std::thread::scope(|scope| {
            let export = scope.spawn(|| crate::export_work(&state, &request, &mut ok_progress()));
            while state.export_interrupt.lock().unwrap().is_none() && !export.is_finished() {
                std::thread::yield_now();
            }
            std::thread::sleep(std::time::Duration::from_millis(300)); // a consulta ja roda
            state.stop_export();
            assert_eq!(export.join().unwrap(), Err("[[err.exportCancelled]]".to_string()));
        });
    }

    // 1.4.2: a copia das tabelas que faltam (load(None)) manda progresso e confere o Cancelar entre uma tabela e outra
    #[test]
    fn the_sqlite_copy_reports_progress_and_stops_on_cancel() {
        let dir = tempdir().unwrap();
        let path = dir.path().join("many.sqlite");
        let ddl: String = (0..5).map(|i| format!("CREATE TABLE t{i} (x INTEGER);")).collect();
        rusqlite::Connection::open(&path).unwrap().execute_batch(&ddl).unwrap();
        let manager = DBManager::new();
        manager.connect(path.to_str().unwrap(), &mut no_progress()).unwrap();
        let mut steps = Vec::new();
        let stopped = manager.export_connection(&mut |done, total, item| {
            steps.push((done, total, item.to_string()));
            if done == 2 { Err("[[err.exportCancelled]]".to_string()) } else { Ok(()) }
        });
        assert_eq!(stopped.err().as_deref(), Some("[[err.exportCancelled]]"));
        assert_eq!(steps, [(0, 5, "t0".to_string()), (1, 5, "t1".to_string()), (2, 5, "t2".to_string())]);
        // a copia parou de verdade: a proxima conexao so copia as tres que faltam
        let mut rest = Vec::new();
        manager.export_connection(&mut |done, total, item| { rest.push((done, total, item.to_string())); Ok(()) }).unwrap();
        assert_eq!(rest, [(0, 3, "t2".to_string()), (1, 3, "t3".to_string()), (2, 3, "t4".to_string())]);
    }

    // 1.4.2: a Pesquisa Avancada num SQLite mostra a copia e, em "Tabela atual", copia so ela (as outras ficam para depois)
    #[test]
    fn the_terms_search_shows_the_sqlite_copy_too() {
        let dir = tempdir().unwrap();
        let path = dir.path().join("two.sqlite");
        rusqlite::Connection::open(&path).unwrap().execute_batch("CREATE TABLE a (x INTEGER); CREATE TABLE b (x INTEGER); INSERT INTO b VALUES (1);").unwrap();
        let state = crate::AppState::new(Default::default(), None);
        state.db_manager.connect(path.to_str().unwrap(), &mut no_progress()).unwrap();
        let mut steps = Vec::new();
        let mut shown = |done: usize, total: usize, item: &str| steps.push((done, total, item.to_string()));
        crate::terms_request(&state, &one_step("1"), Some("b".to_string()), &Default::default(), &mut shown).unwrap();
        assert_eq!(steps, [(0, 1, "b".to_string()), (0, 1, "b".to_string())]);
        // em todas as tabelas, copia so "a" (que faltava) e pesquisa as duas
        steps.clear();
        crate::terms_request(&state, &one_step("1"), None, &Default::default(), &mut |done, total, item| steps.push((done, total, item.to_string()))).unwrap();
        assert_eq!(steps, [(0, 1, "a".to_string()), (0, 2, "a".to_string()), (1, 2, "b".to_string())]);
    }

    // 1.4.2: exportar 1 tabela, marcadas, esquema de 1 tabela ou relatorio de termos de um SQLite nao copia as outras tabelas
    #[test]
    fn single_table_and_terms_exports_do_not_copy_the_rest_of_sqlite() {
        let dir = tempdir().unwrap();
        let path = dir.path().join("two.sqlite");
        rusqlite::Connection::open(&path).unwrap().execute_batch("CREATE TABLE a (x INTEGER); CREATE TABLE b (x INTEGER); INSERT INTO b VALUES (1);").unwrap();
        let state = crate::AppState::new(Default::default(), None);
        state.db_manager.connect(path.to_str().unwrap(), &mut no_progress()).unwrap();
        let req = |scope: &str, file: &str, table: Option<&str>| crate::ExportRequest {
            scope: scope.to_string(),
            format: "csv".to_string(),
            path: dir.path().join(file).to_string_lossy().into_owned(),
            table: table.map(str::to_string),
            labels: vec!["Table", "Column", "Type", "Nullable", "Yes", "No"].into_iter().map(str::to_string).collect(),
            ..Default::default()
        };
        crate::export_work(&state, &req("table", "b.csv", Some("b")), &mut ok_progress()).unwrap();
        crate::export_work(&state, &req("schema", "b_schema.csv", Some("b")), &mut ok_progress()).unwrap();
        let mut marked = req("marked", "b_marked.csv", Some("b"));
        marked.ids = vec![serde_json::json!(0)];
        crate::export_work(&state, &marked, &mut ok_progress()).unwrap();
        crate::terms_request(&state, &one_step("1"), Some("b".to_string()), &Default::default(), &mut |_, _, _| {}).unwrap();
        let terms_dir = dir.path().join("terms_out");
        std::fs::create_dir(&terms_dir).unwrap();
        crate::export_work(&state, &req("terms", "terms_out", None), &mut ok_progress()).unwrap();
        // "a" ainda nao foi copiada em nenhuma dessas operacoes
        let mut rest = Vec::new();
        state.db_manager.export_connection(&mut |done, total, item| { rest.push((done, total, item.to_string())); Ok(()) }).unwrap();
        assert_eq!(rest, [(0, 1, "a".to_string())]);
    }

    // Salvar copia o SQLite convertido (gravacao segura de main.rs save_converted, o que o export "converted" roda); erro
    // deixa o temporario; Cancelar antes da copia nao grava; o temporario some quando o Converted vai embora (salvo,
    // fechar, abrir outro, sair); restos de processos mortos somem
    #[test]
    fn converted_sqlite_is_saved_discarded_and_cleaned() {
        use crate::{AppState, save_converted};
        let dir = tempdir().unwrap();
        let path = converted::new_temp_path("t.sqlite", None).unwrap();
        rusqlite::Connection::open(&path).unwrap().execute_batch("CREATE TABLE t (x)").unwrap();
        let state = AppState::new(Default::default(), None);
        let target = dir.path().join("saved.sqlite");
        assert_eq!(save_converted(&state, &target, &mut ok_progress()).err().as_deref(), Some("[[err.noConverted]]"));
        *state.converted.lock().unwrap() = Some(converted::Converted::new(path));
        let temp = state.converted.lock().unwrap().as_ref().unwrap().path().to_path_buf();
        let cancelled = save_converted(&state, &target, &mut |_, _, _| Err("[[err.exportCancelled]]".to_string()));
        assert_eq!(cancelled.err().as_deref(), Some("[[err.exportCancelled]]"));
        assert!(!target.exists());
        let mut steps = Vec::new();
        let copy = |target: &Path, steps: &mut Vec<(usize, usize, String)>| {
            save_converted(&state, target, &mut |done, total, item| {
                steps.push((done, total, item.to_string()));
                Ok(())
            })
        };
        assert_eq!(copy(&target, &mut steps), Ok(Summary { count: 1, ..Default::default() }));
        // "Salvando em <arquivo>" ja diz qual (decisao 10); a ultima chamada e a do Cancelar antes de trocar o arquivo
        assert_eq!(steps, [(0, 1, String::new()), (0, 1, String::new()), (1, 1, String::new())]); // antes, um bloco copiado, fim
        #[cfg(unix)] // 1.5.11: o arquivo salvo tem a permissao de um arquivo novo, nao a do temporario (0600)
        {
            use std::os::unix::fs::PermissionsExt;
            let mode = |path: &Path| std::fs::metadata(path).unwrap().permissions().mode();
            let fresh = dir.path().join("fresh");
            File::create(&fresh).unwrap();
            assert_eq!(mode(&target), mode(&fresh));
        }
        assert!(target.is_file() && temp.is_file());
        assert!(copy(&dir.path().join("missing folder").join("x.sqlite"), &mut steps).is_err());
        assert!(temp.is_file(), "a failed save keeps the temporary");
        drop(state.converted.lock().unwrap().take());
        assert!(!temp.exists());
        let saved = rusqlite::Connection::open(&target).unwrap();
        assert_eq!(saved.query_row("SELECT count(*) FROM t", [], |r| r.get::<_, i64>(0)).unwrap(), 0);

        // limpeza da proxima abertura: so arquivos "<pid>-..." de processo que nao existe mais; os deste ficam
        let stale = dir.path().join("4294967294-1-old.sqlite");
        let own = dir.path().join(format!("{}-1-mine.sqlite", std::process::id()));
        let other = dir.path().join("notes.txt");
        for f in [&stale, &own, &other] {
            File::create(f).unwrap();
        }
        assert_eq!(converted::clean_stale(dir.path()), 1);
        assert!(!stale.exists() && own.exists() && other.exists());
        converted::remove_own(dir.path());
        assert!(!own.exists() && other.exists());
    }

    // padrao item 22: a chave (caminho, tamanho, data) reconhece o mesmo arquivo sem mudanca entre execucoes; mudou o
    // conteudo ou a data, a chave muda e o Access e convertido de novo
    #[test]
    fn file_key_changes_when_the_file_changes() {
        let dir = tempdir().unwrap();
        let path = dir.path().join("Banco.accdb");
        std::fs::write(&path, b"abc").unwrap();
        let key = converted::file_key(&path).expect("key of an existing file");
        assert_eq!(converted::file_key(&path), Some(key.clone()), "same file, same key");
        // secao 19 b: a chave leva a versao do conversor (o lembrado por uma versao antiga converte de novo)
        assert!(key.ends_with(&format!("|converter {}", converted::CONVERTER_VERSION)) && converted::CONVERTER_VERSION >= 2, "{key}");
        // o mesmo arquivo por outro caminho (relativo, com ..) da a mesma chave
        let other_way = dir.path().join("sub").join("..").join("Banco.accdb");
        std::fs::create_dir(dir.path().join("sub")).unwrap();
        assert_eq!(converted::file_key(&other_way), Some(key.clone()));
        assert!(key.contains("|3|"), "{key}"); // tamanho em bytes
        if cfg!(windows) {
            assert_eq!(key, key.to_lowercase(), "Windows: path in lowercase");
        }
        std::fs::write(&path, b"abcd").unwrap();
        assert_ne!(converted::file_key(&path), Some(key), "changed file, new key");
        assert_eq!(converted::file_key(&dir.path().join("missing.accdb")), None);
        assert_eq!(converted::file_key(dir.path()), None, "a folder has no key");
    }

    // nomes de temporario reservados de forma exclusiva: chamadas seguidas nunca repetem nem reaproveitam arquivo
    #[test]
    fn temporary_names_are_reserved_exclusively() {
        let a = converted::new_temp_path("x.csv", None).unwrap();
        let b = converted::new_temp_path("x.csv", None).unwrap();
        assert_ne!(a, b);
        assert!(a.is_file() && b.is_file());
        std::fs::remove_file(a).unwrap();
        std::fs::remove_file(b).unwrap();
    }

    #[test]
    fn search_matches_all_words_in_one_cell_ignoring_case_and_accents() {
        let col = |name: &str, kind: &str| (name.to_string(), kind.to_string());
        assert!(search_condition(&[col("a", "VARCHAR")], "   ").is_none());
        let (sql, params) = search_condition(&[col("co\"l", "VARCHAR"), col("b", "INTEGER")], "1 2").unwrap();
        assert_eq!(params.len(), 4);
        assert!(sql.contains("CAST(\"co\"\"l\" AS VARCHAR)") && sql.contains(" OR ") && sql.contains(" AND "), "{sql}");
        // numero ja sai em minusculas e sem acento: sem lower(strip_accents()) na celula (so nas palavras)
        assert!(sql.contains("contains(lower(strip_accents(CAST(\"co\"\"l\" AS VARCHAR)))") && sql.contains("contains(CAST(\"b\" AS VARCHAR)"), "{sql}");
        // palavra com letra que numero, data e booleano nunca escrevem ("campo"): essas colunas ficam fora; sem coluna, FALSE
        let (sql, params) = search_condition(&[col("n", "INTEGER"), col("s", "VARCHAR")], "campo 7").unwrap();
        assert!(!sql.contains("\"n\"") && sql.contains("\"s\"") && params.len() == 2, "{sql}");
        assert_eq!(search_condition(&[col("n", "DATE")], "campo").unwrap().0, "FALSE");
        // cada tipo com os seus caracteres: "U9A" nao cabe em numero, data, hora nem booleano; "238" so nao cabe em booleano
        let kinds = ["INTEGER", "DECIMAL(10,0)", "DOUBLE", "DATE", "TIME", "TIMESTAMP", "BOOLEAN"].map(|kind| col(kind, kind));
        assert_eq!(search_condition(&kinds, "U9A").unwrap().0, "FALSE");
        let (sql, _) = search_condition(&kinds, "238").unwrap();
        assert!(!sql.contains("\"BOOLEAN\"") && sql.matches("CAST(").count() == 6, "{sql}");
        for (kind, word) in [("DOUBLE", "1E+20"), ("DOUBLE", "-inf"), ("BOOLEAN", "False"), ("TIMESTAMP", "10:00:00+00"), ("BOOLEAN", "fálse")] {
            assert!(search_condition(&[col("n", kind)], word).unwrap().0.contains("\"n\""), "{kind} {word}");
        }
        let dir = tempdir().unwrap();
        let path = dir.path().join("s.duckdb");
        duckdb::Connection::open(&path)
            .unwrap()
            .execute_batch(
                "CREATE TABLE t AS SELECT range AS id, CASE WHEN range = 500 THEN 'EXCITAÇÃO TENSÃO DE CAMPO' \
                 ELSE 'outro' END AS label, CASE WHEN range = 501 THEN 'campo' END AS a, \
                 CASE WHEN range = 501 THEN 'tensao' END AS b FROM range(1000)",
            )
            .unwrap();
        let manager = DBManager::new();
        manager.connect(path.to_str().unwrap(), &mut no_progress()).unwrap();
        // linha 500 nao esta nas 100 carregadas, mas a pesquisa roda na tabela inteira
        assert_eq!(manager.get_row_count("t", &[], "campo tensao").unwrap(), 1, "same cell only (501 splits the words)");
        assert_eq!(manager.query_table("t", 100, &[], "Tensão campo").unwrap()[0]["id"], json!(500));
        assert_eq!(manager.get_row_count("t", &[], "50").unwrap(), 20, "numbers match as text: 50, 150..950, 500..509");
        assert_eq!(manager.get_row_count("t", &[filter("label", json!("outro"))], "campo").unwrap(), 1);
        assert_eq!(manager.get_row_count("t", &[], "zzz").unwrap(), 0);
    }

    // "Todas as tabelas": mesma regra da pesquisa de uma tabela (todas as palavras numa celula, sem maiusculas nem
    // acentos), em todas as colunas (numeros como texto, como nas outras 3 versoes), na ordem da lista; DuckDB anexado e
    // SQLite copiado para a memoria
    #[test]
    fn search_in_all_tables_counts_matching_rows_per_table() {
        let dir = tempdir().unwrap();
        let path = dir.path().join("all.duckdb");
        duckdb::Connection::open(&path)
            .unwrap()
            .execute_batch(
                "CREATE TABLE b_points (id INTEGER, label VARCHAR, note VARCHAR);
                 INSERT INTO b_points VALUES (1, 'EXCITAÇÃO TENSÃO', NULL), (2, 'outro', 'tensao de campo'), (3, 'nada', NULL);
                 CREATE TABLE a_codes (code INTEGER, name VARCHAR);
                 INSERT INTO a_codes VALUES (7, 'Tensão'), (8, 'x');
                 CREATE TABLE c_numbers (tensao INTEGER, n INTEGER);
                 INSERT INTO c_numbers VALUES (1, 7);
                 CREATE TABLE d_kinds (x DOUBLE, b BOOLEAN, d DATE, ts TIMESTAMP);
                 INSERT INTO d_kinds VALUES (1e20, true, DATE '2024-01-02', TIMESTAMP '2024-03-04 05:06:08');",
            )
            .unwrap();
        let manager = DBManager::new();
        assert!(manager.search_tables("x", &|| false).unwrap_err().contains("[[err.noDatabase]]"));
        manager.connect(path.to_str().unwrap(), &mut no_progress()).unwrap();
        let found = |s: &str| -> Vec<(String, i64)> {
            manager.search_tables(s, &|| false).unwrap().into_iter().map(|f| (f.table, f.count)).collect()
        };
        assert_eq!(found("TENSAO"), [("a_codes".to_string(), 1), ("b_points".to_string(), 2)]);
        assert_eq!(found("campo tensão"), [("b_points".to_string(), 1)]);
        assert_eq!(found("  "), []);
        // numeros tambem: a_codes.code 7 e c_numbers.n 7 (b_points.id nao tem 7)
        assert_eq!(found("7"), [("a_codes".to_string(), 1), ("c_numbers".to_string(), 1)]);
        // abrir a tabela achada com a mesma pesquisa da a mesma contagem
        assert_eq!(manager.get_row_count("b_points", &[], "TENSAO").unwrap(), 2);
        assert_eq!(manager.get_row_count("c_numbers", &[], "7").unwrap(), 1);
        // tipos que nao passam por lower(strip_accents()): o texto deles ja e o dobrado (maiusculas da busca valem)
        for search in ["E+20", "TRUE", "trué", "2024-01-02", "05:06:08", "2024-03-04 05:06"] {
            assert_eq!(found(search), [("d_kinds".to_string(), 1)], "{search}");
        }

        let lite = dir.path().join("all.sqlite");
        let conn = rusqlite::Connection::open(&lite).unwrap();
        conn.execute_batch("CREATE TABLE t (id INTEGER, s TEXT); INSERT INTO t VALUES (1, 'Tensão'), (2, NULL);").unwrap();
        drop(conn);
        manager.connect(lite.to_str().unwrap(), &mut no_progress()).unwrap();
        assert_eq!(found("tensao"), [("t".to_string(), 1)]);
    }

    // decisao 4 (4 versoes): uma pesquisa nova para a antiga entre uma tabela e outra; falha ao contar sai com a frase
    // do catalogo ([[chave]], traduzida na tela) e o nome da tabela
    #[test]
    fn search_in_all_tables_stops_between_tables_and_reports_failures() {
        let dir = tempdir().unwrap();
        let path = dir.path().join("stop.duckdb");
        duckdb::Connection::open(&path)
            .unwrap()
            .execute_batch(
                "CREATE TABLE a (s VARCHAR); INSERT INTO a VALUES ('foo');
                 CREATE TABLE b (s VARCHAR); INSERT INTO b VALUES ('foo');
                 CREATE VIEW z AS SELECT CAST(error('test') AS VARCHAR) AS s;",
            )
            .unwrap();
        let manager = DBManager::new();
        manager.connect(path.to_str().unwrap(), &mut no_progress()).unwrap();
        // a pesquisa nova chega enquanto a tabela a e contada: b nao e contada
        let asked = std::cell::Cell::new(0);
        let stop = || {
            asked.set(asked.get() + 1);
            asked.get() > 1
        };
        assert_eq!(manager.search_tables("foo", &stop).unwrap_err(), "[[err.searchCancelled]]");
        assert_eq!(asked.get(), 2);
        let err = manager.search_tables("foo", &|| false).unwrap_err();
        assert!(err.starts_with("[[err.countRows]] z: ") && err.contains("test"), "{err}");
        assert!(!err.contains("Failed"), "{err}");
    }

    // auditoria 2: arquivo do usuario com o nome do temporario ("out.csv.partial") nao pode sumir, e o
    // destino anterior fica intacto se a exportacao falhar
    #[test]
    fn export_keeps_user_files_named_like_the_temporary() {
        let dir = tempdir().unwrap();
        let manager = DBManager::new();
        manager.connect(sample_duckdb(dir.path()).to_str().unwrap(), &mut no_progress()).unwrap();
        let conn = manager.export_connection(&mut ok_progress()).unwrap();
        let table = Source::Table("points".into());
        for format in ["csv", "duckdb"] {
            let out = dir.path().join(format!("out.{format}"));
            let user_files = [format!("out.{format}.partial"), format!("out.{format}.partial.wal")];
            // pasta do usuario com o nome que a exportacao tentaria primeiro: e pulada, nunca reaproveitada nem apagada
            let taken = dir.path().join(format!(".out.{format}.{}-0.partial", std::process::id()));
            std::fs::create_dir(&taken).unwrap();
            std::fs::write(taken.join("keep.txt"), "do usuario").unwrap();
            for name in &user_files {
                std::fs::write(dir.path().join(name), "do usuario").unwrap();
            }
            std::fs::write(&out, "anterior").unwrap();
            let failed = if format == "csv" {
                export::export_source(&conn, &table, "csv", &out, &mut |_, _, _| Err("Export cancelled".into()))
            } else {
                export::export_database(&conn, "duckdb", None, &out, &mut |_, _, _| Err("Export cancelled".into()))
            };
            assert!(failed.is_err());
            assert_eq!(std::fs::read_to_string(&out).unwrap(), "anterior", "{format}");
            let done = if format == "csv" {
                export::export_source(&conn, &table, "csv", &out, &mut ok_progress())
            } else {
                export::export_database(&conn, "duckdb", None, &out, &mut ok_progress())
            };
            done.unwrap();
            assert_ne!(std::fs::read(&out).unwrap(), b"anterior");
            for name in &user_files {
                assert_eq!(std::fs::read_to_string(dir.path().join(name)).unwrap(), "do usuario", "{name}");
            }
            // nenhum temporario da exportacao sobra na pasta
            let left: Vec<String> = std::fs::read_dir(dir.path())
                .unwrap()
                .map(|e| e.unwrap().file_name().to_string_lossy().into_owned())
                .filter(|n| n.trim_start_matches('.').starts_with(&format!("out.{format}")))
                .filter(|n| !user_files.contains(n) && *n != format!("out.{format}") && dir.path().join(n) != taken)
                .collect();
            assert!(left.is_empty(), "{left:?}");
            assert_eq!(std::fs::read_to_string(taken.join("keep.txt")).unwrap(), "do usuario");
        }
    }

    // secoes 19 h e 20 (substituem a auditoria 4): no SQLite salvo cada coluna tem o tipo do DuckDB no schema
    // (DECIMAL(p,s) continua DECIMAL(p,s)) e nada numerico vai como texto (o SQLite guarda o numero, ~15 digitos); os
    // tipos voltam iguais (menos d e money, REAL acima do M: DOUBLE com o mesmo REAL) e, no DuckDB salvo, DECIMAL exato
    #[test]
    fn sqlite_export_writes_every_number_as_a_number() {
        let dir = tempdir().unwrap();
        let src = dir.path().join("big.duckdb");
        duckdb::Connection::open(&src)
            .unwrap()
            .execute_batch(
                "CREATE TABLE big (d DECIMAL(38,10), h HUGEINT, u UBIGINT, uh UHUGEINT, small DECIMAL(10,2), whole DECIMAL(12,0), money DECIMAL(19,4));
                 INSERT INTO big VALUES
                   (1234567890123456789012345678.0123456789, 1000000000000000000000000000000, 10000000000000000000, 7, 12.30, 123456789012, 922337203685477.5807),
                   (-0.0000000001, -5, 1, 0, NULL, NULL, 1234567.8912);",
            )
            .unwrap();
        let manager = DBManager::new();
        manager.connect(src.to_str().unwrap(), &mut no_progress()).unwrap();
        let out = dir.path().join("big.sqlite");
        export::export_database(&manager.export_connection(&mut ok_progress()).unwrap(), "sqlite", Some(Wide::Text), &out, &mut ok_progress()).unwrap();

        let lite = rusqlite::Connection::open(&out).unwrap();
        // secao 20: o schema do SQLite tem o tipo de cada coluna; coluna numerica tem numero (nenhum texto)
        let schema: Vec<String> = lite
            .prepare("SELECT type FROM pragma_table_info('big')")
            .unwrap()
            .query_map([], |r| r.get(0))
            .unwrap()
            .collect::<Result<_, _>>()
            .unwrap();
        // dono 28/12: h e u tem um valor que nao cabe em 64 bits e vao como texto exato (Wide::Text); uh cabe: INTEGER, como as
        // outras versoes
        assert_eq!(schema, ["DECIMAL(38,10)", "TEXT", "TEXT", "INTEGER", "DECIMAL(10,2)", "DECIMAL(12,0)", "DECIMAL(19,4)"]);
        let wide: (String, String) = lite.query_row("SELECT h, u FROM big WHERE uh = 7", [], |r| Ok((r.get(0)?, r.get(1)?))).unwrap();
        assert_eq!(wide, ("1000000000000000000000000000000".to_string(), "10000000000000000000".to_string()));
        let text: i64 = lite
            .query_row(
                "SELECT count(*) FILTER (WHERE 'text' IN (typeof(d), typeof(uh), typeof(small), typeof(whole), typeof(money))) FROM big",
                [],
                |r| r.get(0),
            )
            .unwrap();
        assert_eq!(text, 0);
        let (sum, over): (f64, i64) = lite.query_row("SELECT sum(money), count(*) FROM big WHERE money > 2000000", [], |r| Ok((r.get(0)?, r.get(1)?))).unwrap();
        assert_eq!(over, 1, "money compares as a number");
        assert!(sum > 9.2e14, "{sum}");
        let stored: Vec<(f64, f64)> =
            lite.prepare("SELECT d, money FROM big").unwrap().query_map([], |r| Ok((r.get(0)?, r.get(1)?))).unwrap().collect::<Result<_, _>>().unwrap();
        drop(lite);

        let reopened = DBManager::new();
        reopened.connect(out.to_str().unwrap(), &mut no_progress()).unwrap();
        let types: Vec<String> = reopened.get_table_schema("big").unwrap().into_iter().map(|c| c.col_type).collect();
        // REVISAO3 M: d e money guardam REAL acima de 2^50 / 10^s: voltam DOUBLE, com o mesmo REAL do SQLite salvo
        assert_eq!(types, ["DOUBLE", "VARCHAR", "VARCHAR", "BIGINT", "DECIMAL(10,2)", "DECIMAL(12,0)", "DOUBLE"]);
        let rows = reopened.query_table("big", 10, &[], "").unwrap();
        let shown: Vec<(Option<f64>, Option<f64>)> = rows.iter().map(|r| (r["d"].as_f64(), r["money"].as_f64())).collect();
        assert_eq!(shown, stored.iter().map(|&(d, money)| (Some(d), Some(money))).collect::<Vec<_>>());
        assert_eq!(rows[0]["small"], "12.30");
        assert_eq!(rows[0]["whole"], "123456789012");
        assert_eq!(rows[1]["money"], 1234567.8912);
        assert_eq!(rows[1]["u"], "1");

        // DuckDB salvo: DECIMAL continua DECIMAL, exato
        let saved = dir.path().join("big_saved.duckdb");
        export::export_database(&manager.export_connection(&mut ok_progress()).unwrap(), "duckdb", None, &saved, &mut ok_progress()).unwrap();
        let duck = duckdb::Connection::open(&saved).unwrap();
        let (kind, d): (String, String) = duck
            .query_row("SELECT typeof(d), CAST(d AS VARCHAR) FROM big WHERE uh = 7", [], |r| Ok((r.get(0)?, r.get(1)?)))
            .unwrap();
        assert_eq!((kind.as_str(), d.as_str()), ("DECIMAL(38,10)", "1234567890123456789012345678.0123456789"));
    }

    // dono 28/12: inteiro que nao cabe nos 64 bits do SQLite: sem escolha a gravacao para com as colunas de todas as tabelas,
    // sem arquivo novo e com o de antes intacto; com ela, o maior valor aceito ou a coluna inteira como texto exato
    #[test]
    fn integers_beyond_sqlite_stop_the_save_until_a_choice() {
        let dir = tempdir().unwrap();
        let (src, out) = (dir.path().join("wide.duckdb"), dir.path().join("wide.sqlite"));
        duckdb::Connection::open(&src)
            .unwrap()
            .execute_batch(
                "CREATE TABLE a (h HUGEINT, big HUGEINT, u UBIGINT);
                 INSERT INTO a VALUES (100, 9007199254740993, 18446744073709551615), (20, 1, 7), (3, NULL, NULL);
                 CREATE TABLE b (low HUGEINT, uh UHUGEINT);
                 INSERT INTO b VALUES ('-170141183460469231731687303715884105728', '340282366920938463463374607431768211455'), ('-9223372036854775809', '9223372036854775808');",
            )
            .unwrap();
        let state = crate::AppState::new(Default::default(), None);
        state.db_manager.connect(src.to_str().unwrap(), &mut no_progress()).unwrap();
        // o pedido como a tela o manda
        let save = |scope: &str, wide: Option<&str>| {
            let request = serde_json::from_value(json!({ "scope": scope, "format": "sqlite", "path": out, "wide": wide })).unwrap();
            crate::export_work(&state, &request, &mut ok_progress())
        };
        std::fs::write(&out, "anterior").unwrap();
        let err = save("database", None).unwrap_err();
        let (title, found) = err.split_once('\n').unwrap();
        assert_eq!(title, "[[wide.title]]");
        assert_eq!(
            serde_json::from_str::<serde_json::Value>(found).unwrap(),
            json!([
                { "column": "a.u", "count": 1, "value": "18446744073709551615", "limit": "9223372036854775807" },
                { "column": "b.low", "count": 2, "value": "-170141183460469231731687303715884105728", "limit": "-9223372036854775808" },
                { "column": "b.uh", "count": 2, "value": "340282366920938463463374607431768211455", "limit": "9223372036854775807" },
            ])
        );
        assert_eq!(std::fs::read_to_string(&out).unwrap(), "anterior");
        assert!(std::fs::read_dir(dir.path()).unwrap().all(|e| !e.unwrap().file_name().to_string_lossy().contains("partial")));

        let read = |sql: &str| -> Vec<String> {
            let lite = rusqlite::Connection::open(&out).unwrap();
            let mut rows = lite.prepare(sql).unwrap();
            rows.query_map([], |r| r.get(0)).unwrap().collect::<Result<_, _>>().unwrap()
        };
        let types = "SELECT type FROM pragma_table_info('a') UNION ALL SELECT type FROM pragma_table_info('b')";
        let values = "SELECT concat_ws(' ', h, big, typeof(big), u, typeof(u)) FROM a UNION ALL SELECT concat_ws(' ', low, uh) FROM b";
        save("database", Some("limit")).unwrap();
        assert_eq!(read(types), ["INTEGER"; 5]);
        let limits = "-9223372036854775808 9223372036854775807";
        assert_eq!(read(values), ["100 9007199254740993 integer 9223372036854775807 integer", "20 1 integer 7 integer", "3 null null", limits, limits]);
        save("database", Some("text")).unwrap();
        assert_eq!(read(types), ["INTEGER", "INTEGER", "TEXT", "TEXT", "TEXT"]);
        let exact = ["-170141183460469231731687303715884105728 340282366920938463463374607431768211455", "-9223372036854775809 9223372036854775808"];
        assert_eq!(read(values), ["100 9007199254740993 integer 18446744073709551615 text", "20 1 integer 7 text", "3 null null", exact[0], exact[1]]);

        // o relatorio da Pesquisa Avancada pergunta do mesmo jeito
        crate::terms_request(&state, &one_step("100"), None, &Default::default(), &mut |_, _, _| {}).unwrap();
        assert!(save("terms", None).unwrap_err().contains("\"a.u\""));
        save("terms", Some("limit")).unwrap();
        assert_eq!(read("SELECT concat_ws(' ', h, u) FROM a"), ["100 9223372036854775807"]);
    }

    // auditoria 12: inteiro fora de Number.MAX_SAFE_INTEGER vai como texto (o JavaScript perderia digitos)
    #[test]
    fn integers_beyond_javascript_safe_range_go_as_text() {
        use crate::backend::db_manager::value_to_json;
        use duckdb::types::ValueRef as V;
        assert_eq!(value_to_json(V::BigInt(9_007_199_254_740_991)), json!(9_007_199_254_740_991_i64));
        assert_eq!(value_to_json(V::BigInt(-9_007_199_254_740_991)), json!(-9_007_199_254_740_991_i64));
        assert_eq!(value_to_json(V::BigInt(9_007_199_254_740_993)), json!("9007199254740993"));
        assert_eq!(value_to_json(V::BigInt(i64::MIN)), json!("-9223372036854775808"));
        assert_eq!(value_to_json(V::UBigInt(u64::MAX)), json!("18446744073709551615"));
        assert_eq!(value_to_json(V::UBigInt(7)), json!(7));
        assert_eq!(value_to_json(V::UHugeInt(u128::MAX)), json!("340282366920938463463374607431768211455"));
        // o filtro pelo texto mostrado acha a linha exata (nao a vizinha que o double confundiria)
        let dir = tempdir().unwrap();
        let path = dir.path().join("ids.duckdb");
        duckdb::Connection::open(&path)
            .unwrap()
            .execute_batch("CREATE TABLE t (id BIGINT); INSERT INTO t VALUES (9007199254740992), (9007199254740993);")
            .unwrap();
        let manager = DBManager::new();
        manager.connect(path.to_str().unwrap(), &mut no_progress()).unwrap();
        let rows = manager.query_table("t", 10, &[filter("id", json!("9007199254740993"))], "").unwrap();
        assert_eq!(rows, [json!({ "id": "9007199254740993" })]);
    }

    // Single do Access (FLOAT): 0,1 aparece e e gravado como 0.1, nao o f32 alargado (0.10000000149011612)
    #[test]
    fn single_values_keep_their_shortest_number() {
        let dir = tempdir().unwrap();
        let src = dir.path().join("single.duckdb");
        duckdb::Connection::open(&src).unwrap().execute_batch("CREATE TABLE t AS SELECT 0.1::FLOAT AS f").unwrap();
        let manager = DBManager::new();
        manager.connect(src.to_str().unwrap(), &mut no_progress()).unwrap();
        assert_eq!(manager.query_table("t", 10, &[], "").unwrap(), [json!({ "f": 0.1 })]);
        let out = dir.path().join("single.sqlite");
        export::export_database(&manager.export_connection(&mut ok_progress()).unwrap(), "sqlite", None, &out, &mut ok_progress()).unwrap();
        let stored: f64 = rusqlite::Connection::open(&out).unwrap().query_row("SELECT f FROM t", [], |r| r.get(0)).unwrap();
        assert_eq!(stored, 0.1);
    }

    // 1.5.11: infinito e NaN com o texto do DuckDB e do Python (viravam NULL na grade e vazio nos arquivos); o filtro por essa
    // celula acha a linha
    #[test]
    fn infinity_and_nan_show_as_text_and_filter() {
        let dir = tempdir().unwrap();
        let (src, out) = (dir.path().join("inf.duckdb"), dir.path().join("inf.csv"));
        duckdb::Connection::open(&src).unwrap().execute_batch("CREATE TABLE t AS SELECT x::DOUBLE AS d, x::FLOAT AS f FROM (SELECT unnest(['inf', '-inf', 'nan']) AS x)").unwrap();
        let manager = DBManager::new();
        manager.connect(src.to_str().unwrap(), &mut no_progress()).unwrap();
        let texts = ["inf", "-inf", "nan"];
        assert_eq!(manager.query_table("t", 10, &[], "").unwrap(), texts.map(|x| json!({ "d": x, "f": x })));
        for (column, text) in ["d", "f"].into_iter().flat_map(|column| texts.map(|text| (column, text))) {
            assert_eq!(manager.get_row_count("t", &[filter(column, json!(text))], "").unwrap(), 1, "{column} {text}");
        }
        let conn = manager.export_connection(&mut ok_progress()).unwrap();
        export::export_source(&conn, &Source::Table("t".into()), "csv", &out, &mut ok_progress()).unwrap();
        assert_eq!(std::fs::read_to_string(&out).unwrap(), "\u{FEFF}d,f\r\ninf,inf\r\n-inf,-inf\r\nnan,nan\r\n");
        #[cfg(windows)]
        {
            let out = dir.path().join("inf.xlsx");
            export::export_source(&conn, &Source::Table("t".into()), "xlsx", &out, &mut ok_progress()).unwrap();
            assert_eq!(xlsx_sheet(&out, 1).0[1..].iter().map(|row| row[0].2.as_str()).collect::<Vec<_>>(), texts);
        }
    }

    // ENUM, lista, struct, mapa e intervalo com o texto do proprio DuckDB, e o binario como no Go (legivel, ou hexadecimal):
    // saia a forma interna da biblioteca ("Blob([1, 2])") na grade, no CSV, no Excel e no SQLite
    #[test]
    fn nested_values_and_binaries_show_as_text() {
        let dir = tempdir().unwrap();
        let (src, out) = (dir.path().join("n.duckdb"), dir.path().join("n.csv"));
        let ddl = "CREATE TABLE t AS SELECT 'b'::ENUM('a', 'b') AS e, [1, NULL, 3] AS l, {'k': 1, 'v': [true]} AS s, MAP {1: 'x'} AS m,
                   INTERVAL '14 months 1 day 90 seconds' AS i, INTERVAL '-90 seconds' AS n, [1.5, 2.25]::DECIMAL(4,2)[2] AS a, INTERVAL 0 DAY AS z,
                   ['a', '', 'a,b', 'NULL', NULL, ' b', 'it''s', 'c:\\d'] AS q, {'k e': 'x, y', 'o''k': ['']} AS r,
                   MAP {'a=1': TIME '10:00:00'} AS u, [INTERVAL 90 MINUTE, INTERVAL 1 DAY] AS w;
                   CREATE TABLE b AS SELECT '\\x01\\xAB'::BLOB AS raw, 'PT-1'::BLOB AS readable;";
        duckdb::Connection::open(&src).unwrap().execute_batch(ddl).unwrap();
        let manager = DBManager::new();
        manager.connect(src.to_str().unwrap(), &mut no_progress()).unwrap();
        let shown = manager.query_table("t", 10, &[], "").unwrap();
        let duck = duckdb::Connection::open_with_flags(&src, duckdb::Config::default().access_mode(duckdb::AccessMode::ReadOnly).unwrap()).unwrap();
        for column in ["e", "l", "s", "m", "i", "n", "a", "z", "q", "r", "u", "w"] {
            let text: String = duck.query_row(&format!("SELECT CAST({column} AS VARCHAR) FROM t"), [], |r| r.get(0)).unwrap();
            assert_eq!(shown[0][column], text, "{column}");
        }
        let conn = manager.export_connection(&mut ok_progress()).unwrap();
        export::export_source(&conn, &Source::Query("b".into(), "SELECT * FROM b".into()), "csv", &out, &mut ok_progress()).unwrap();
        assert_eq!(std::fs::read_to_string(&out).unwrap(), "\u{FEFF}raw,readable\r\n01AB,PT-1\r\n");
    }

    // 1.5.11: no Linux o temporario (o banco do Access convertido, em /tmp) e so do usuario, tambem depois de o SQLite gravar
    // nele: com a permissao padrao qualquer usuario da maquina lia o banco
    #[cfg(unix)]
    #[test]
    fn temporary_files_are_readable_only_by_the_user() {
        use std::os::unix::fs::PermissionsExt;
        let dir = tempdir().unwrap();
        let mode = |path: &Path| std::fs::metadata(path).unwrap().permissions().mode() & 0o777;
        let file = converted::new_temp_in(&[dir.path().to_path_buf()], "x.sqlite").unwrap();
        assert_eq!(mode(&file), 0o600);
        let conn = duckdb::Connection::open_in_memory().unwrap();
        conn.execute_batch("CREATE TABLE t AS SELECT 1 AS n").unwrap();
        crate::backend::sqlite_io::export(&conn, &sources(&["t"]), &file, None, &mut ok_progress()).unwrap();
        assert!(file.metadata().unwrap().len() > 0);
        assert_eq!(mode(&file), 0o600);
    }

    // item 29: o SQLite convertido vai para a primeira pasta em que der para criar arquivo: a temporaria do usuario, a
    // do sistema, a do original (subpasta propria em todas); sobras de processos mortos somem ao iniciar, tambem ao
    // lado de originais (so a subpasta do app)
    #[test]
    fn temp_folder_falls_back_to_the_next_one() {
        let dir = tempdir().unwrap();
        let blocked = dir.path().join("a file");
        std::fs::write(&blocked, "x").unwrap();
        // pasta "dentro" de um arquivo nao da para criar: vai para a seguinte
        let dirs = [blocked.join("sub"), dir.path().join("second"), dir.path().join("third")];
        let file = converted::new_temp_in(&dirs, "x.sqlite").unwrap();
        assert_eq!(file.parent().unwrap(), dirs[1]);
        assert!(file.file_name().unwrap().to_string_lossy().starts_with(&format!("{}-", std::process::id())));
        assert!(converted::new_temp_in(&dirs[..1], "x.sqlite").is_err(), "no folder left");
        let beside = dir.path().join("orig");
        let all = converted::temp_dirs(Some(&beside));
        assert_eq!(all[0], std::env::temp_dir().join("mdb2sql-rust-tauri-svelte"));
        assert_eq!(all.last().unwrap(), &beside.join("mdb2sql-rust-tauri-svelte"));
        if cfg!(windows) {
            let system = PathBuf::from(std::env::var_os("SystemRoot").unwrap()).join("Temp").join("mdb2sql-rust-tauri-svelte");
            assert_eq!(all, [all[0].clone(), system, beside.join("mdb2sql-rust-tauri-svelte")]);
        } else {
            // revisao 1.4.1: $TMPDIR ou /tmp, depois /tmp, como Python, Go e Zig (antes ~/.cache, so no Tauri)
            let tmp = PathBuf::from("/tmp").join("mdb2sql-rust-tauri-svelte");
            assert_eq!(all, [all[0].clone(), tmp, beside.join("mdb2sql-rust-tauri-svelte")]);
        }
        // ao lado do original: Converted::beside diz a pasta (a interface guarda para a limpeza)
        let lite = converted::Converted::new(converted::new_temp_in(&all[2..], "y.sqlite").unwrap());
        assert_eq!(lite.beside(), Some(all[2].as_path()));
        drop(lite);
        assert!(!all[2].exists(), "the empty subfolder beside the original goes too");
        // limpeza ao iniciar: a sobra ao lado do original (pasta guardada pela interface) some com a subpasta; pasta que
        // nao e a subpasta do app nao e tocada
        std::fs::create_dir_all(&all[2]).unwrap();
        let stale = all[2].join("4294967294-1-old.sqlite");
        let other = dir.path().join("second").join("4294967294-1-other.sqlite");
        File::create(&stale).unwrap();
        File::create(&other).unwrap();
        let removed = converted::clean_all(&[all[2].to_string_lossy().into_owned(), dirs[1].to_string_lossy().into_owned()]);
        assert!(removed >= 1 && !stale.exists() && !all[2].exists() && other.exists(), "{removed}");
    }

    // 1.4.2: a pasta antiga do temporario no Linux ($XDG_CACHE_HOME ou ~/.cache, da 1.4.0) e limpa na abertura como as
    // de hoje; o que nao e do app fica, e a pasta com ele
    #[test]
    fn the_old_linux_cache_folder_is_cleaned_at_startup() {
        let dir = tempdir().unwrap();
        let base = dir.path().as_os_str().to_owned();
        let old = converted::old_cache_dir(|name| (name == "XDG_CACHE_HOME").then(|| base.clone())).unwrap();
        assert_eq!(old, dir.path().join("mdb2sql-rust-tauri-svelte"));
        assert_eq!(converted::old_cache_dir(|name| (name == "HOME").then(|| base.clone())), Some(dir.path().join(".cache").join("mdb2sql-rust-tauri-svelte")));
        assert_eq!(converted::old_cache_dir(|_| None), None);
        // XDG_CACHE_HOME relativo nao vale (XDG): nunca uma pasta dentro da pasta atual
        assert_eq!(converted::old_cache_dir(|name| (name == "XDG_CACHE_HOME").then(|| "cache".into())), None);
        std::fs::create_dir(&old).unwrap();
        let stale = old.join("4294967294-1-old.sqlite");
        let other = old.join("notes.txt");
        File::create(&stale).unwrap();
        File::create(&other).unwrap();
        assert_eq!(converted::clean_dir(&old), 1);
        assert!(!stale.exists() && other.exists());
        std::fs::remove_file(&other).unwrap();
        assert_eq!(converted::clean_dir(&old), 0);
        assert!(!old.exists());
    }

    // item 33: a aba SQL roda so comandos de leitura (tipo do comando pelo DuckDB); os outros sao recusados antes de
    // rodar e o banco, a copia e a memoria nunca mudam (EXPLAIN ANALYZE de escrita tambem nao)
    #[test]
    fn sql_tab_runs_only_read_statements() {
        let dir = tempdir().unwrap();
        let lite = dir.path().join("ro.sqlite");
        rusqlite::Connection::open(&lite).unwrap().execute_batch("CREATE TABLE t (id INTEGER, s TEXT); INSERT INTO t VALUES (1, 'a'), (2, 'b');").unwrap();
        let copy = dir.path().join("copy.csv");
        let copy_sql = copy.to_string_lossy().replace('\'', "''");
        for path in [lite.clone(), sample_duckdb(dir.path())] {
            let manager = DBManager::new();
            manager.connect(path.to_str().unwrap(), &mut no_progress()).unwrap();
            let table = if path == lite { "t" } else { "points" };
            let reads = [
                format!("SELECT * FROM {table}"),
                format!("WITH x AS (SELECT * FROM {table}) SELECT count(*) FROM x"),
                format!("FROM {table}"),
                "VALUES (1, 2)".to_string(),
                "SHOW TABLES".to_string(),
                format!("DESCRIBE {table}"),
                format!("SUMMARIZE {table}"),
                format!("PRAGMA table_info('{table}')"),
                "PRAGMA show_tables".to_string(),
                format!("EXPLAIN SELECT * FROM {table}"),
                format!("EXPLAIN ANALYZE SELECT * FROM {table}"),
                format!("  explain   analyze FROM {table};"),
                format!("EXPLAIN (ANALYZE) SELECT * FROM {table}"),
                format!("SELECT 1; SELECT count(*) FROM {table}"),
                // auditoria 1.5.1: o PIVOT sem a lista de valores (tipo MULTI) roda, como no Go e no Python
                format!("PIVOT {table} ON id USING count(*)"),
            ];
            for sql in &reads {
                assert!(manager.run_sql(sql, 10).is_ok(), "{sql}: {:?}", manager.run_sql(sql, 10).err());
            }
            let writes = [
                format!("INSERT INTO {table} (id) VALUES (3)"),
                format!("UPDATE {table} SET id = 9"),
                format!("DELETE FROM {table}"),
                "CREATE TABLE u (x INTEGER)".to_string(),
                "CREATE TEMP TABLE u AS SELECT 1".to_string(),
                "CREATE VIEW v AS SELECT 1".to_string(),
                format!("DROP TABLE {table}"),
                format!("ALTER TABLE {table} ADD COLUMN z INTEGER"),
                "ATTACH ':memory:' AS other".to_string(),
                format!("COPY {table} TO '{copy_sql}'"),
                "SET threads = 1".to_string(),
                "PRAGMA threads = 1".to_string(),
                "CALL pragma_version()".to_string(),
                "USE memory".to_string(),
                "BEGIN TRANSACTION".to_string(),
                "CHECKPOINT".to_string(),
                "INSTALL json".to_string(),
                "LOAD json".to_string(),
                format!("EXPORT DATABASE '{}'", dir.path().join("exp").to_string_lossy().replace('\'', "''")),
                format!("SELECT 1; DROP TABLE {table}"),
                // EXPLAIN ANALYZE roda o comando que explica: so vale com uma consulta (COPY ... TO gravaria o arquivo
                // mesmo na transacao so de leitura)
                format!("EXPLAIN ANALYZE INSERT INTO {table} (id) VALUES (3)"),
                format!("explain analyse DELETE FROM {table}"),
                format!("EXPLAIN (ANALYZE) DELETE FROM {table}"),
                "EXPLAIN ANALYZE CREATE TABLE u AS SELECT 1".to_string(),
                format!("EXPLAIN ANALYZE COPY {table} TO '{copy_sql}'"),
                format!("/* x */ EXPLAIN -- y\n ANALYZE /* z */ COPY {table} TO '{copy_sql}';"),
                format!("EXPLAIN COPY {table} TO '{copy_sql}'"),
                format!("EXPLAIN SELECT 1; EXPLAIN ANALYZE COPY {table} TO '{copy_sql}'"),
                // o DuckDB aninha /* */: comentario num EXPLAIN e recusado (revisao: estes passavam como SELECT 1)
                format!("EXPLAIN ANALYZE /* /* */ SELECT 1 -- */ COPY {table} TO '{copy_sql}'"),
                format!("EXPLAIN (ANALYZE /* ) SELECT 1 -- */) COPY {table} TO '{copy_sql}'"),
                format!("EXPLAIN (ANALYZE /* ) -- */) COPY {table} TO '{copy_sql}'"),
                format!("EXPLAIN ANALYZE (FORMAT JSON) COPY {table} TO '{copy_sql}'"), // 1.5.1
                format!("-- c\n explain /* c */ analyze FROM {table};"),
            ];
            for sql in &writes {
                assert_eq!(manager.run_sql(sql, 10).err().as_deref(), Some("[[err.sqlReadOnly]]"), "{sql}");
            }
            // um CREATE ... AS PIVOT tambem e MULTI: o motor recusa a tabela, e a temporaria some no ROLLBACK
            assert!(manager.run_sql(&format!("CREATE TABLE u AS PIVOT {table} ON id USING count(*)"), 10).is_err());
            let _ = manager.run_sql(&format!("CREATE TEMP TABLE {table} AS PIVOT {table} ON id USING count(*)"), 10);
            assert_eq!(manager.run_sql(&format!("SELECT count(*) AS n FROM {table}"), 10).unwrap().rows[0]["n"], json!(2));
            assert!(manager.run_sql("SELECT * FROM u", 10).is_err()); // o CREATE TABLE u recusado nao deixou a tabela
            assert_eq!(manager.get_row_count(table, &[], "").unwrap(), 2, "{table}");
            assert_eq!(manager.list_tables().unwrap().len(), if path == lite { 1 } else { 2 });
            assert!(!copy.exists(), "EXPLAIN ANALYZE COPY wrote a file");
            // erro do banco: o texto do DuckDB, nao a recusa
            let typo = manager.run_sql("SELEC 1", 10).unwrap_err();
            assert!(typo.contains("syntax error") && !typo.contains("sqlReadOnly"), "{typo}");
            assert!(manager.run_sql("SELECT * FROM missing_table", 10).unwrap_err().contains("missing_table"));
            // a exportacao do resultado usa a mesma recusa (main.rs export "sql")
            assert_eq!(manager.check_read_only(&format!("DELETE FROM {table}")).err().as_deref(), Some("[[err.sqlReadOnly]]"));
            assert!(manager.check_read_only(&format!("SELECT * FROM {table}")).is_ok());
        }
    }

    // item 31: identidade da linha marcada = rowid do DuckDB (tabela do .duckdb, SQLite e Access copiados para a
    // memoria); view sem rowid: todos os valores (linhas identicas marcam juntas). As marcadas voltam inteiras, na ordem
    // da tabela, qualquer que seja a pesquisa, e a exportacao delas leva so elas
    #[test]
    fn marked_rows_come_back_by_rowid_or_by_all_values() {
        let dir = tempdir().unwrap();
        let path = dir.path().join("marks.duckdb");
        duckdb::Connection::open(&path)
            .unwrap()
            .execute_batch(
                "CREATE TABLE p AS SELECT range AS id, 'kkk' || range AS s FROM range(5);
                 CREATE TABLE d (s VARCHAR, n INTEGER); INSERT INTO d VALUES ('x', 1), ('x', 1), ('y', 2);
                 CREATE VIEW dv AS SELECT * FROM d;",
            )
            .unwrap();
        let lite = dir.path().join("marks.sqlite");
        rusqlite::Connection::open(&lite).unwrap().execute_batch("CREATE TABLE p (id INTEGER, s TEXT); INSERT INTO p VALUES (0, 'kkk0'), (1, 'kkk1'), (2, 'kkk2'), (3, 'kkk3'), (4, 'kkk4');").unwrap();
        for file in [&path, &lite] {
            let manager = DBManager::new();
            manager.connect(file.to_str().unwrap(), &mut no_progress()).unwrap();
            let page = manager.table_page("p", 2, 0, &[], "", &[], None).unwrap();
            assert_eq!(page.ids, [json!(0), json!(1)], "rowid");
            assert!(page.rows[0].get("mdb2sql id").is_none(), "the id is not a column");
            // marca as linhas 4 e 2 (fora da pagina); outra pesquisa: elas voltam na ordem da tabela, alem da pagina
            let marked = [json!(4), json!(2)];
            let page = manager.table_page("p", 2, 0, &[], "kkk1", &marked, None).unwrap();
            assert_eq!(page.rows, [json!({ "id": 1, "s": "kkk1" })]);
            assert_eq!(page.marked_ids, [json!(2), json!(4)]);
            assert_eq!(page.marked, [json!({ "id": 2, "s": "kkk2" }), json!({ "id": 4, "s": "kkk4" })]);
            let (filter, params) = manager.marked_where("p", &marked).unwrap();
            let out = dir.path().join("p_marcadas.csv");
            let conn = manager.export_connection(&mut ok_progress()).unwrap();
            let done = export::export_source(&conn, &Source::Rows("p".into(), filter, params), "csv", &out, &mut ok_progress()).unwrap();
            assert_eq!(done.count, 2);
            assert_eq!(std::fs::read_to_string(&out).unwrap(), "\u{FEFF}id,s\r\n2,kkk2\r\n4,kkk4\r\n");
            assert!(manager.marked_where("p", &[]).is_err());
        }
        // view: identidade = todos os valores; as duas linhas ('x', 1) marcam juntas
        let manager = DBManager::new();
        manager.connect(path.to_str().unwrap(), &mut no_progress()).unwrap();
        let page = manager.table_page("dv", 10, 0, &[], "", &[], None).unwrap();
        assert!(page.ids.iter().all(|id| id.is_string()));
        assert_eq!(page.ids[0], page.ids[1]);
        assert_ne!(page.ids[0], page.ids[2]);
        let page = manager.table_page("dv", 10, 0, &[], "y", &[page.ids[0].clone()], None).unwrap();
        assert_eq!(page.rows.len(), 1);
        assert_eq!(page.marked, [json!({ "s": "x", "n": 1 }), json!({ "s": "x", "n": 1 })]);
    }

    // item 32: pesquisa de termos em todas as colunas (numeros e datas como texto). Valor inteiro: celula sem espacos nas
    // pontas igual ao termo, sem maiusculas; Contem: a celula contem o termo. Acertos na ordem da lista colada, depois da
    // tabela; linha achada por 2 termos aparece 1 vez (secao 19 d); nao encontrados ficam de fora. Relatorio em xlsx,
    // SQLite, DuckDB e CSV: uma aba por tabela com acerto, com as colunas da tabela
    #[test]
    fn term_search_finds_whole_values_and_contained_text() {
        use crate::backend::terms::{self, TermHit};
        let dir = tempdir().unwrap();
        let path = dir.path().join("terms.duckdb");
        duckdb::Connection::open(&path)
            .unwrap()
            .execute_batch(
                "CREATE TABLE a_pts (rtu INTEGER, pnt INTEGER, name VARCHAR);
                 INSERT INTO a_pts VALUES (50, 300, 'GENERADOR X'), (50, 238, 'Generador X'), (50, 242, '  generador y  '), (51, 1, 'OTRO');
                 CREATE TABLE b_other (code VARCHAR, n DOUBLE, d DATE);
                 INSERT INTO b_other VALUES ('GENERADOR Y', 1.5, DATE '2024-01-02'), (NULL, NULL, NULL);
                 CREATE TABLE c_empty (z VARCHAR);",
            )
            .unwrap();
        let manager = DBManager::new();
        manager.connect(path.to_str().unwrap(), &mut no_progress()).unwrap();
        let tables = manager.list_tables().unwrap();
        // a interface manda os termos sem repetidos e sem espacos nas pontas, na ordem colada
        let terms: Vec<String> = ["PNTNAM", "generador x", "GENERADOR Y", "238", "2024-01-02", "Y"].map(String::from).to_vec();
        let hit = |ord: usize, table: &str, count: i64| TermHit { ord, table: table.to_string(), count };

        let conn = manager.export_connection(&mut ok_progress()).unwrap();
        let whole = terms::search(&conn, &terms, Default::default(), true, &tables, &mut ok_progress()).unwrap();
        // secao 19 d: cada linha conta uma vez, no primeiro termo que a achou; "238" so achou a linha de "generador x" (0)
        // e "2024-01-02" a de "GENERADOR Y" (0): os dois foram encontrados
        assert_eq!(whole, [hit(1, "a_pts", 2), hit(2, "a_pts", 1), hit(3, "a_pts", 0), hit(2, "b_other", 1), hit(4, "b_other", 0)]);
        let rows = terms::rows(&conn, "a_pts", usize::MAX, &[]).unwrap();
        // so as colunas da tabela, com os titulos e os tipos dela (sem coluna Termo)
        let names: Vec<(&str, &str)> = rows.columns.iter().map(|c| (c.name.as_str(), c.col_type.as_str())).collect();
        assert_eq!(names, [("rtu", "INTEGER"), ("pnt", "INTEGER"), ("name", "VARCHAR")]);
        // ordem: o primeiro termo que achou a linha (na ordem colada), depois a ordem da tabela; cada linha uma vez
        let found: Vec<i64> = rows.rows.iter().map(|r| r["pnt"].as_i64().unwrap()).collect();
        assert_eq!(found, [300, 238, 242]);
        assert_eq!(terms::rows(&conn, "a_pts", 2, &[]).unwrap().rows.len(), 2, "the grid limit");

        // Contem: "Y" acha as linhas de GENERADOR Y, ja contadas pelo termo dele (0)
        let conn = manager.export_connection(&mut ok_progress()).unwrap();
        let contains = terms::search(&conn, &terms, Default::default(), false, &tables, &mut ok_progress()).unwrap();
        assert_eq!(
            contains,
            [hit(1, "a_pts", 2), hit(2, "a_pts", 1), hit(3, "a_pts", 0), hit(5, "a_pts", 0), hit(2, "b_other", 1), hit(4, "b_other", 0), hit(5, "b_other", 0)]
        );
        // so esta tabela
        let conn = manager.export_connection(&mut ok_progress()).unwrap();
        assert_eq!(terms::search(&conn, &terms, Default::default(), true, &["b_other".to_string()], &mut ok_progress()).unwrap(), [hit(2, "b_other", 1), hit(4, "b_other", 0)]);
        // Cancelar (o progresso devolve erro) para a pesquisa
        let conn = manager.export_connection(&mut ok_progress()).unwrap();
        assert!(terms::search(&conn, &terms, Default::default(), true, &tables, &mut |_, _, _| Err("[[err.searchCancelled]]".into())).is_err());

        // relatorio da pesquisa por inteiro (secao 19 d): so uma aba (tabela, arquivo CSV) por tabela com acerto, com o nome
        // dela, as linhas achadas uma vez e as colunas originais; sem "Resultado Filtro" nem coluna Termo
        let conn = manager.export_connection(&mut ok_progress()).unwrap();
        terms::search(&conn, &terms, Default::default(), true, &tables, &mut ok_progress()).unwrap();
        let with_hits = ["a_pts".to_string(), "b_other".to_string()];
        let report = terms::report(&conn, &with_hits, &Default::default()).unwrap();
        let names: Vec<&str> = report.iter().map(Source::name).collect();
        assert_eq!(names, with_hits);
        let out = dir.path().join("rel.sqlite");
        export::write_tables(&conn, &report, "sqlite", None, &out, &mut ok_progress()).unwrap();
        let rel = rusqlite::Connection::open(&out).unwrap();
        let cols: Vec<(String, String)> = rel
            .prepare("SELECT name, type FROM pragma_table_info('a_pts')")
            .unwrap()
            .query_map([], |r| Ok((r.get(0)?, r.get(1)?)))
            .unwrap()
            .collect::<Result<_, _>>()
            .unwrap();
        let col = |n: &str, t: &str| (n.to_string(), t.to_string());
        assert_eq!(cols, [col("rtu", "INTEGER"), col("pnt", "INTEGER"), col("name", "TEXT")]);
        assert_eq!(rel.query_row("SELECT count(*) FROM a_pts", [], |r| r.get::<_, i64>(0)).unwrap(), 3);
        assert_eq!(rel.query_row("SELECT count(*) FROM b_other", [], |r| r.get::<_, i64>(0)).unwrap(), 1);
        let tables_out: i64 = rel.query_row("SELECT count(*) FROM sqlite_master WHERE type = 'table'", [], |r| r.get(0)).unwrap();
        assert_eq!(tables_out, 2);
        drop(rel);
        for format in ["duckdb", "xlsx"] {
            let file = dir.path().join(format!("rel.{format}"));
            let done = export::write_tables(&conn, &report, format, None, &file, &mut ok_progress()).unwrap();
            assert_eq!(done.count, 2);
            assert!(file.is_file());
        }
        // secao 19 f: o relatorio em xlsx lido de volta: 1a aba = a_pts, titulos da tabela, rtu e pnt celulas numericas
        #[cfg(windows)]
        {
            let (rows, _) = xlsx_sheet(&dir.path().join("rel.xlsx"), 1);
            assert_eq!(rows[0].iter().map(|c| c.2.as_str()).collect::<Vec<_>>(), ["rtu", "pnt", "name"]);
            assert_eq!(rows[1][..2].iter().map(|c| (c.1.as_str(), c.2.as_str())).collect::<Vec<_>>(), [("n", "50"), ("n", "300")]);
            assert_eq!(rows[1][2].2, "GENERADOR X");
            assert_eq!(rows.len(), 4, "header + 3 rows, each once");
        }
        let folder = dir.path().join("csv");
        std::fs::create_dir(&folder).unwrap();
        export::export_folder(&conn, &report, &folder, &mut ok_progress()).unwrap();
        let a_csv = std::fs::read_to_string(folder.join("a_pts.csv")).unwrap();
        assert_eq!(a_csv, "\u{FEFF}rtu,pnt,name\r\n50,300,GENERADOR X\r\n50,238,Generador X\r\n50,242,  generador y  \r\n");
        assert_eq!(export::csv_files(&folder, &with_hits).iter().filter(|f| f.exists()).count(), 2);
        // a tabela de verdade nao mudou
        assert_eq!(manager.get_row_count("a_pts", &[], "").unwrap(), 4);
        assert_eq!(manager.get_table_schema("a_pts").unwrap().len(), 3);
    }

    // onda 4: a pesquisa de termos nao cria nem apaga uma tabela temporaria por tabela (antes "mdb2sql hit <tabela>" para
    // cada uma do escopo, 287 no DB3, e DROP das sem acerto): uma consulta por tabela; a grade e o relatorio refazem a
    // consulta da tabela achada
    #[test]
    fn term_search_makes_no_temporary_table_per_table() {
        use crate::backend::terms;
        let dir = tempdir().unwrap();
        let manager = DBManager::new();
        manager.connect(sample_duckdb(dir.path()).to_str().unwrap(), &mut no_progress()).unwrap();
        let tables = manager.list_tables().unwrap();
        for whole in [true, false] {
            let conn = manager.export_connection(&mut ok_progress()).unwrap();
            let hits = terms::search(&conn, &["1".to_string()], Default::default(), whole, &tables, &mut ok_progress()).unwrap();
            assert_eq!(hits.iter().map(|h| h.table.as_str()).collect::<Vec<_>>(), ["Other table", "points"], "whole {whole}");
            let per_table: i64 =
                conn.query_row("SELECT count(*) FROM duckdb_tables() WHERE temporary AND table_name LIKE 'mdb2sql hit%'", [], |r| r.get(0)).unwrap();
            assert_eq!(per_table, 0, "whole {whole}: a temporary table per searched table");
            assert_eq!(terms::rows(&conn, "points", usize::MAX, &[]).unwrap().rows.len(), 1, "the grid still reads the hit row");
        }
    }

    // onda 4 (item 2): a pesquisa em todas as tabelas segura a trava do banco aberto so ate a conexao propria; a
    // varredura roda sem ela (antes a trava ficava presa ate a ultima tabela: abrir uma tabela esperava) e para quando
    // outro banco abre
    #[test]
    fn search_all_tables_scans_outside_the_lock_and_stops_when_the_database_changes() {
        use std::sync::atomic::{AtomicBool, Ordering};
        use std::time::{Duration, Instant};
        let dir = tempdir().unwrap();
        let path = dir.path().join("slow_scan.duckdb");
        let conn = duckdb::Connection::open(&path).unwrap();
        conn.execute_batch("CREATE VIEW a_slow AS SELECT i::VARCHAR AS v FROM range(400000000) t(i) WHERE hash(i) % 7 = 0; CREATE TABLE b AS SELECT 'x' AS v;")
            .unwrap();
        drop(conn);
        let manager = DBManager::new();
        manager.connect(path.to_str().unwrap(), &mut no_progress()).unwrap();
        let done = AtomicBool::new(false);
        std::thread::scope(|s| {
            let scanning = s.spawn(|| {
                let found = manager.search_tables("zzz", &|| false);
                done.store(true, Ordering::SeqCst);
                found
            });
            std::thread::sleep(Duration::from_millis(300)); // a varredura ja comecou (a_slow leva segundos)
            let t = Instant::now();
            assert_eq!(manager.get_row_count("b", &[], "").unwrap(), 1);
            assert!(!done.load(Ordering::SeqCst), "the scan ended before the count: the test proves nothing");
            assert!(t.elapsed() < Duration::from_secs(1), "the count waited for the scan: {:?}", t.elapsed());
            manager.close();
            let found = scanning.join().unwrap();
            assert_eq!(found.err().as_deref(), Some("[[err.searchCancelled]]"), "closed while scanning: the scan stops");
        });
    }

    // 1.5.11: um SQL demorado (segundos) tambem roda sem a trava: a tabela clicada enquanto isso abre
    #[test]
    fn a_long_sql_does_not_hold_the_open_database() {
        let dir = tempdir().unwrap();
        let path = dir.path().join("sql.duckdb");
        let ddl = "CREATE VIEW slow AS SELECT count(*) AS n FROM range(400000000) t(i) WHERE hash(i) % 7 = 0; CREATE TABLE b AS SELECT 'x' AS v;";
        duckdb::Connection::open(&path).unwrap().execute_batch(ddl).unwrap();
        let manager = DBManager::new();
        manager.connect(path.to_str().unwrap(), &mut no_progress()).unwrap();
        std::thread::scope(|scope| {
            let sql = scope.spawn(|| manager.run_sql("SELECT * FROM slow", 10).map(|result| result.rows.len()));
            std::thread::sleep(std::time::Duration::from_millis(300)); // o SQL ja roda
            assert_eq!(manager.get_row_count("b", &[], "").unwrap(), 1);
            assert!(!sql.is_finished(), "the table waited for the SQL");
            assert_eq!(sql.join().unwrap(), Ok(1));
        });
    }

    // onda 4 (item 2, revisao das travas): um panic dentro da transacao so de leitura da aba SQL desfaz a transacao antes
    // de seguir (antes a conexao do banco aberto ficava presa nela e o proximo SQL falhava)
    #[test]
    fn a_panic_inside_rolled_back_leaves_no_open_transaction() {
        use crate::backend::db_manager::rolled_back;
        let conn = duckdb::Connection::open_in_memory().unwrap();
        let panicked = std::panic::catch_unwind(std::panic::AssertUnwindSafe(|| rolled_back(&conn, |_| -> Result<(), String> { panic!("query panicked") })));
        assert!(panicked.is_err());
        let one = |c: &duckdb::Connection| c.query_row("SELECT 1", [], |r| r.get::<_, i64>(0)).map_err(|e| e.to_string());
        assert_eq!(rolled_back(&conn, one), Ok(1), "the next read-only transaction starts");
    }

    // BRIEF secoes 13 a e 20: Valor inteiro com numeros, regra frouxa SO no termo (formato EUA ou BR/Europa), comparado
    // com as colunas NUMERICAS do schema pelo valor: 216 acha 216.0; 0,1 acha 0.1; 1,234 acha 1234. Coluna de texto e
    // texto: "216" acha a celula "216", mas "216,0" e "1.234,5" numa coluna de texto nao sao lidos como numero
    #[test]
    fn term_whole_value_reads_numbers_loosely() {
        use crate::backend::terms::{self, TermHit};
        let dir = tempdir().unwrap();
        let path = dir.path().join("numbers.duckdb");
        duckdb::Connection::open(&path)
            .unwrap()
            .execute_batch(
                "CREATE TABLE n (i INTEGER, d DOUBLE, m DECIMAL(10,2), s VARCHAR);
                 INSERT INTO n VALUES (216, 0.1, 1234.50, '216,0'), (2160, 216.5, 7.00, '1.234,5'), (NULL, NULL, 1.23, 'abc'),
                   (1234, NULL, NULL, '1,234.567'), (NULL, NULL, NULL, '216'),
                   (NULL, NULL, NULL, '12,34,567'), (NULL, NULL, NULL, '1234,567');",
            )
            .unwrap();
        let manager = DBManager::new();
        manager.connect(path.to_str().unwrap(), &mut no_progress()).unwrap();
        let hit = |ord: usize, count: i64| TermHit { ord, table: "n".to_string(), count };
        let search = |terms: &[&str]| {
            let terms: Vec<String> = terms.iter().map(|t| t.to_string()).collect();
            terms::search(&manager.export_connection(&mut ok_progress()).unwrap(), &terms, Default::default(), true, &["n".to_string()], &mut ok_progress()).unwrap()
        };
        // "216": linha 1 (i 216) e linha 5 (o texto "216"); nunca 2160 nem 216.5 (linha 2) nem o texto "216,0"
        // "0,1": d 0.1 (linha 1); "1234.5": m 1234.50 (linha 1; o texto "1.234,5" da linha 2 nao); "1,234": i 1234 (linha
        // 4) e m 1.23 nao; "1234567": nada (os textos nao sao lidos); "abc": texto; "216.50": d 216.5 (linha 2); "2.160":
        // i 2160 (linha 2); "1": nunca 0.1 nem 1.23
        let hits = search(&["216", "0,1", "1234.5", "1,234", "1234567", "abc", "216.50", "2.160", "1"]);
        // secao 19 d: cada linha conta uma vez, no primeiro termo que a achou (0 = achou so linhas ja contadas)
        assert_eq!(hits, [hit(0, 2), hit(1, 0), hit(2, 0), hit(3, 1), hit(5, 1), hit(6, 1), hit(7, 0)]);
        // sem termo numerico, so o texto (o caminho de antes)
        assert_eq!(search(&["ABC", "zzz"]), [hit(0, 1)]);
    }

    // revisao do Python (B1): funcao de tabela que anexa ou grava nao passa pela aba SQL so leitura. Aqui as extensoes
    // nao carregam sozinhas (sqlite_attach nem existe) e o resto roda numa transacao so de leitura: nada e criado
    #[test]
    fn sql_tab_table_functions_never_attach_or_write() {
        let dir = tempdir().unwrap();
        let manager = DBManager::new();
        manager.connect(sample_duckdb(dir.path()).to_str().unwrap(), &mut no_progress()).unwrap();
        let other = dir.path().join("outro.sqlite");
        let file = other.to_string_lossy().replace('\'', "''");
        for sql in [
            format!("SELECT * FROM sqlite_attach('{file}', overwrite=true)"),
            format!("SELECT * FROM sqlite_attach('{file}')"),
            format!("SELECT * FROM query('COPY points TO ''{file}''')"),
            format!("SELECT * FROM query('ATTACH ''{file}'' AS x')"),
        ] {
            assert!(manager.run_sql(&sql, 10).is_err(), "{sql}");
            assert!(!other.exists(), "{sql}");
        }
        assert_eq!(manager.list_tables().unwrap(), ["Other table", "points"]);
        // e o motor segue sem nenhum banco anexado alem do aberto
        let attached = manager.run_sql("SELECT database_name FROM duckdb_databases() WHERE NOT internal ORDER BY 1", 10).unwrap();
        assert_eq!(attached.rows, [json!({ "database_name": "memory" }), json!({ "database_name": "src" })]);
    }

    // revisao do Python (B2) e secao 19 d: a grade e a copia da Pesquisa Avancada tem so as colunas da tabela, com os
    // titulos dela (uma tabela com colunas "Termo" e "Termo_" fica igual; nada de coluna a mais)
    #[test]
    fn term_column_never_collides_with_a_table_column() {
        use crate::backend::terms;
        let dir = tempdir().unwrap();
        let path = dir.path().join("cols.duckdb");
        duckdb::Connection::open(&path)
            .unwrap()
            .execute_batch("CREATE TABLE t (\"Termo\" VARCHAR, \"Termo_\" VARCHAR, v INTEGER); INSERT INTO t VALUES ('a', 'b', 1);")
            .unwrap();
        let manager = DBManager::new();
        manager.connect(path.to_str().unwrap(), &mut no_progress()).unwrap();
        let conn = manager.export_connection(&mut ok_progress()).unwrap();
        terms::search(&conn, &["A".to_string()], Default::default(), true, &["t".to_string()], &mut ok_progress()).unwrap();
        let rows = terms::rows(&conn, "t", usize::MAX, &[]).unwrap();
        let names: Vec<&str> = rows.columns.iter().map(|c| c.name.as_str()).collect();
        assert_eq!(names, ["Termo", "Termo_", "v"]);
        assert_eq!(rows.rows, [json!({ "Termo": "a", "Termo_": "b", "v": 1 })]);
    }

    // 1.5.11: pesquisa em etapas como o Python (test_terms.py test_search_steps_filter_on_filter_and_step_missing): a linha
    // passa em todas as etapas, tambem numa view (sem rowid); o ord segue de uma etapa para a outra (o termo de uma anterior
    // vem com 0 linhas; o que falta nao foi encontrado); a grade e as tabelas do relatorio sao as da ultima; sem a do meio
    // voltam as linhas que ela tirava. Cancelar deixa o resultado de antes
    #[test]
    fn search_steps_filter_the_rows_already_found_and_a_cancel_keeps_the_last_result() {
        use crate::backend::terms::{self, SearchStep, TermHit};
        let dir = tempdir().unwrap();
        let path = dir.path().join("steps.duckdb");
        let points = "INSERT INTO pts VALUES (50, 238, 'U9A', ' GENERADOR CGS '), (50, 242, 'U9A', 'turbina cgi'), (52, 8, 'u9a', NULL)";
        duckdb::Connection::open(&path)
            .unwrap()
            .execute_batch(&format!("CREATE TABLE pts (rtu INTEGER, pnt INTEGER, sub VARCHAR, name VARCHAR); {points}; CREATE VIEW pts_v AS SELECT * FROM pts; CREATE TABLE other (txt VARCHAR); INSERT INTO other VALUES ('U9A')"))
            .unwrap();
        let state = crate::AppState::new(Default::default(), None);
        state.db_manager.connect(path.to_str().unwrap(), &mut no_progress()).unwrap();
        let step = |terms: [&str; 2], whole: bool| SearchStep { terms: terms.map(String::from).to_vec(), ignore: Default::default(), whole };
        let last = [step(["50", "MISSING_3"], true)];
        let search = |before: &[SearchStep], shown: &mut dyn FnMut(usize, usize, &str)| crate::terms_request(&state, &[before, &last].concat(), None, &Default::default(), shown);
        let grid = || {
            let slot = state.terms.lock().unwrap();
            let run = slot.as_ref().unwrap();
            let found = |table: &String| (table.clone(), terms::rows(&run.conn.lock().unwrap(), table, usize::MAX, &[]).unwrap().rows.iter().map(|r| r["pnt"].as_i64().unwrap()).collect::<Vec<_>>());
            run.tables.iter().map(found).collect::<Vec<_>>()
        };
        let hits = |list: &[(usize, &str, i64)]| list.iter().map(|&(ord, table, count)| TermHit { ord, table: table.to_string(), count }).collect::<Vec<_>>();
        let rows = |pnt: &[i64]| ["pts", "pts_v"].map(|table| (table.to_string(), pnt.to_vec()));

        let three = [step(["U9A", "MISSING_1"], true), step(["generador", "MISSING_2"], false)];
        let found = search(&three, &mut |_, _, _| {}).unwrap();
        assert_eq!(found, hits(&[(0, "other", 0), (0, "pts", 0), (2, "pts", 0), (4, "pts", 1), (0, "pts_v", 0), (2, "pts_v", 0), (4, "pts_v", 1)]));
        assert_eq!(grid(), rows(&[238]));
        let two = [step(["U9A", "MISSING_1"], true)];
        let found = search(&two, &mut |_, _, _| {}).unwrap();
        assert_eq!(found, hits(&[(0, "other", 0), (0, "pts", 0), (2, "pts", 2), (0, "pts_v", 0), (2, "pts_v", 2)]));
        assert_eq!(grid(), rows(&[238, 242]));

        let cancelled = search(&three, &mut |_, _, _| _ = state.stop_terms());
        assert_eq!(cancelled.err().as_deref(), Some("[[err.searchCancelled]]"));
        assert_eq!(grid(), rows(&[238, 242]), "the last result stays");
        state.drop_terms(); // another file
        assert!(state.terms.lock().unwrap().is_none());
    }

    // 1.5.11: marcas da Pesquisa Avancada: a identidade da linha e a da aba Dados (rowid; numa view, os valores dela), a grade
    // so das marcadas traz as que ficaram alem do limite, outra etapa guarda as das linhas que continuam no resultado
    // (cancelada, as de antes), pesquisa sem marcas nao guarda nenhuma e o relatorio leva so as marcadas, das tabelas que
    // tem alguma
    #[test]
    fn marks_of_the_found_rows_follow_the_steps_the_grid_and_the_report() {
        use crate::backend::terms::{self, Marks};
        let dir = tempdir().unwrap();
        let path = dir.path().join("marks.duckdb");
        duckdb::Connection::open(&path)
            .unwrap()
            .execute_batch(
                "CREATE TABLE pts (pnt INTEGER, sub VARCHAR); INSERT INTO pts VALUES (1, 'x'), (2, 'U9A'), (3, 'U9A gen'), (4, 'U9A gen');
                 CREATE VIEW v AS SELECT pnt AS rid, sub AS ord FROM pts; CREATE TABLE z (sub VARCHAR); INSERT INTO z VALUES ('U9A');",
            )
            .unwrap();
        let state = crate::AppState::new(Default::default(), None);
        state.db_manager.connect(path.to_str().unwrap(), &mut no_progress()).unwrap();
        let data_ids = |table: &str| state.db_manager.table_page(table, 100, 0, &[], "", &[], None).unwrap().ids;
        let (pts, view) = (data_ids("pts"), data_ids("v"));
        let contains = |term: &str| terms::SearchStep { whole: false, ..one_step(term).remove(0) };
        let search = |terms: &[&str], marks: &Marks, shown: &mut dyn FnMut(usize, usize, &str)| {
            let steps: Vec<_> = terms.iter().map(|term| contains(term)).collect();
            crate::terms_request(&state, &steps, None, marks, shown).map(|_| ())
        };
        let kept = || state.terms.lock().unwrap().as_ref().unwrap().marks.clone();
        let grid = |table: &str, limit: usize, marked: &[serde_json::Value]| crate::found_rows(&state, table, limit, marked).unwrap();

        search(&["U9A"], &Marks::new(), &mut |_, _, _| {}).unwrap();
        assert!(kept().is_empty());
        assert_eq!((grid("pts", 9, &[]).ids, grid("v", 9, &[]).ids), (pts[1..].to_vec(), view[1..].to_vec()), "the ids of the Data tab");
        let one = grid("pts", 1, &pts[3..]);
        assert_eq!((one.rows, one.ids), (vec![json!({ "pnt": 4, "sub": "U9A gen" })], pts[3..].to_vec()), "marked beyond the limit");
        assert_eq!(grid("v", 9, &view[2..3]).rows, [json!({ "rid": 3, "ord": "U9A gen" })]);

        let marks = Marks::from([("pts".to_string(), vec![pts[3].clone(), pts[1].clone()]), ("v".to_string(), vec![view[1].clone()]), ("z".to_string(), data_ids("z"))]);
        search(&["U9A", "gen"], &marks, &mut |_, _, _| {}).unwrap();
        assert_eq!(kept(), Marks::from([("pts".to_string(), vec![pts[3].clone()])]));
        assert!(search(&["U9A"], &marks, &mut |_, _, _| _ = state.stop_terms()).is_err());
        assert_eq!(kept().len(), 1, "a cancelled search keeps the last result");
        search(&["U9A"], &marks, &mut |_, _, _| {}).unwrap();
        assert_eq!(kept(), marks);

        // o pedido como a tela o manda: "Todas as encontradas" e "So as N marcadas"
        // a marca da view e de outra linha que as da tabela que ela le: com a mesma, o relatorio que perdia a da view passava
        let some = json!({ "pts": [pts[3], pts[1]], "v": [view[2]] });
        let export = |format: &str, file: &str, marks: Option<&serde_json::Value>| {
            let mut request = json!({ "scope": "terms", "format": format, "path": dir.path().join(file) });
            if let Some(marks) = marks {
                request["marks"] = marks.clone();
            }
            crate::export_work(&state, &serde_json::from_value(request).unwrap(), &mut ok_progress()).unwrap().count
        };
        let read = |file: &str| {
            let lite = rusqlite::Connection::open(dir.path().join(file)).unwrap();
            let count = |table: &String| lite.query_row(&format!("SELECT count(*) FROM {table}"), [], |r| r.get::<_, i64>(0)).unwrap();
            let names: Vec<String> = lite.prepare("SELECT name FROM sqlite_master ORDER BY name").unwrap().query_map([], |r| r.get(0)).unwrap().map(Result::unwrap).collect();
            names.iter().map(|table| (table.clone(), count(table))).collect::<Vec<_>>()
        };
        let sizes = |list: &[(&str, i64)]| list.iter().map(|(table, n)| (table.to_string(), *n)).collect::<Vec<_>>();
        assert_eq!((export("sqlite", "all.sqlite", None), read("all.sqlite")), (3, sizes(&[("pts", 3), ("v", 3), ("z", 1)])));
        assert_eq!((export("sqlite", "some.sqlite", Some(&some)), read("some.sqlite")), (2, sizes(&[("pts", 2), ("v", 1)])));
        assert_eq!((export("xlsx", "some.xlsx", Some(&some)), export("duckdb", "some.duckdb", Some(&some))), (2, 2));
        std::fs::create_dir(dir.path().join("csv")).unwrap();
        assert_eq!(export("csv", "csv", Some(&some)), 2);
        assert_eq!(std::fs::read_to_string(dir.path().join("csv/pts.csv")).unwrap(), "\u{FEFF}pnt,sub\r\n2,U9A\r\n4,U9A gen\r\n");
        assert_eq!(std::fs::read_to_string(dir.path().join("csv/v.csv")).unwrap(), "\u{FEFF}rid,ord\r\n3,U9A gen\r\n");
        assert!(!dir.path().join("csv/z.csv").exists());
    }

    // 1.5.11: a view do arquivo que le uma tabela do relatorio le a tabela inteira, no arquivo e depois na grade: a view
    // temporaria que o relatorio criava, com o nome da tabela, a escondia (aqui, 4 linhas viravam 2)
    #[test]
    fn a_view_in_the_report_reads_the_whole_table_under_it() {
        let dir = tempdir().unwrap();
        let (path, out) = (dir.path().join("under.duckdb"), dir.path().join("report.duckdb"));
        let ddl = "CREATE TABLE t AS SELECT unnest(['U9A', 'U9A', 'U9A gen', 'x']) AS sub; CREATE VIEW total AS SELECT 'U9A' AS sub, count(*) AS n FROM t;";
        duckdb::Connection::open(&path).unwrap().execute_batch(ddl).unwrap();
        let state = crate::AppState::new(Default::default(), None);
        state.db_manager.connect(path.to_str().unwrap(), &mut no_progress()).unwrap();
        crate::terms_request(&state, &one_step("U9A"), None, &Default::default(), &mut |_, _, _| {}).unwrap();
        let request = serde_json::from_value(json!({ "scope": "terms", "format": "duckdb", "path": out })).unwrap();
        assert_eq!(crate::export_work(&state, &request, &mut ok_progress()).unwrap().count, 2);
        let saved: i64 = duckdb::Connection::open(&out).unwrap().query_row("SELECT n FROM total", [], |r| r.get(0)).unwrap();
        assert_eq!((saved, crate::found_rows(&state, "total", 0, &[]).unwrap().rows), (4, vec![json!({ "sub": "U9A", "n": 4 })]));
    }

    // 1.5.11: a grade ou o Copiar que ainda le o resultado nao segura a trava dele (outra pesquisa o troca), e sair, fechar ou
    // abrir outro arquivo para a consulta em vez de esperar (a janela congelava)
    #[test]
    fn leaving_stops_the_rows_of_the_advanced_search_being_read() {
        use std::sync::{Arc, Mutex};
        let dir = tempdir().unwrap();
        let path = dir.path().join("slow_rows.duckdb");
        duckdb::Connection::open(&path).unwrap().execute_batch("CREATE VIEW slow AS SELECT 'x' AS v, sum(hash(i) % 7) AS n FROM range(4000000000) t(i)").unwrap();
        let state = crate::AppState::new(Default::default(), None);
        state.db_manager.connect(path.to_str().unwrap(), &mut no_progress()).unwrap();
        // o resultado posto a mao: a pesquisa levaria o mesmo tempo que ler as linhas
        let conn = state.db_manager.export_connection(&mut ok_progress()).unwrap();
        crate::backend::terms::add_step(&conn, &["x".to_string()], Default::default(), true).unwrap();
        *state.terms.lock().unwrap() = Some(crate::TermsRun { stop: conn.interrupt_handle(), conn: Arc::new(Mutex::new(conn)), tables: vec!["slow".into()], marks: Default::default() });
        std::thread::scope(|scope| {
            let reading = scope.spawn(|| crate::found_rows(&state, "slow", 0, &[]).map(|found| found.rows.len()));
            std::thread::sleep(std::time::Duration::from_millis(300)); // a consulta ja roda
            assert!(state.terms.try_lock().is_ok(), "the reading holds the result");
            state.drop_terms();
            assert_eq!(reading.join().unwrap(), Err("[[err.searchCancelled]]".to_string()));
        });
    }

    // secao 22: com as Preferencias mantendo a linha em branco, o termo vazio acha as celulas vazias (sem espacos nas
    // pontas), nunca todas as linhas, nos 2 modos; "-" e um termo comum (Contem tambem acha "CGS-1")
    #[test]
    fn empty_and_dash_terms_find_empty_and_dash_cells() {
        use crate::backend::terms;
        let dir = tempdir().unwrap();
        let path = dir.path().join("blank.duckdb");
        duckdb::Connection::open(&path)
            .unwrap()
            .execute_batch("CREATE TABLE b (id INTEGER, txt VARCHAR); INSERT INTO b VALUES (1, ''), (2, '  '), (3, '-'), (4, 'CGS-1'), (5, NULL), (6, 'x');")
            .unwrap();
        let manager = DBManager::new();
        manager.connect(path.to_str().unwrap(), &mut no_progress()).unwrap();
        for (whole, want) in [(true, vec![1, 2, 3]), (false, vec![1, 2, 3, 4])] {
            let conn = manager.export_connection(&mut ok_progress()).unwrap(); // uma conexao por pesquisa, como o app
            terms::search(&conn, &[String::new(), "-".to_string()], Default::default(), whole, &["b".to_string()], &mut ok_progress()).unwrap();
            let mut ids: Vec<i64> = terms::rows(&conn, "b", usize::MAX, &[]).unwrap().rows.iter().map(|r| r["id"].as_i64().unwrap()).collect();
            ids.sort();
            assert_eq!(ids, want, "whole {whole}");
        }
    }

    // revisao 30/11 (3.3): o backend limpa as linhas como o Go (CleanTerms) e o Zig (parse): pontas sem espacos, repetido
    // (maiusculas e minusculas Unicode) uma vez, na posicao da primeira linha; em branco e "-" saem so com a Preferencia
    #[test]
    fn search_cleans_and_dedups_terms_like_go_and_zig() {
        use crate::backend::terms::{self, Ignore, TermHit};
        let lines: Vec<String> = ["  Tensão ", "TENSÃO", "", " - ", "tensão", "x"].map(String::from).to_vec();
        let both = Ignore { blank: true, dash: true };
        assert_eq!(terms::clean(&lines, both), [(0, "Tensão"), (5, "x")]);
        assert_eq!(terms::clean(&lines, Ignore::default()), [(0, "Tensão"), (2, ""), (3, "-"), (5, "x")]);
        assert_eq!(terms::clean(&lines, Ignore { blank: true, dash: false }), [(0, "Tensão"), (3, "-"), (5, "x")]);
        let dir = tempdir().unwrap();
        let path = dir.path().join("clean.duckdb");
        duckdb::Connection::open(&path)
            .unwrap()
            .execute_batch("CREATE TABLE c (id INTEGER, txt VARCHAR); INSERT INTO c VALUES (1, 'tensão'), (2, ''), (3, 'x');")
            .unwrap();
        let manager = DBManager::new();
        manager.connect(path.to_str().unwrap(), &mut no_progress()).unwrap();
        let hit = |ord: usize, count: i64| TermHit { ord, table: "c".to_string(), count };
        for whole in [true, false] {
            let conn = manager.export_connection(&mut ok_progress()).unwrap();
            // a linha repetida nao vira um segundo termo (antes: ord 1 e 4 tambem, com 0 linhas)
            assert_eq!(terms::search(&conn, &lines, both, whole, &["c".to_string()], &mut ok_progress()).unwrap(), [hit(0, 1), hit(5, 1)], "whole {whole}");
        }
        let conn = manager.export_connection(&mut ok_progress()).unwrap();
        assert_eq!(terms::search(&conn, &lines, Ignore::default(), true, &["c".to_string()], &mut ok_progress()).unwrap(), [hit(0, 1), hit(2, 1), hit(5, 1)]);
    }

    // dono 16/12 (pedido 98): a Pesquisa Avancada ignora acentos como a aba Dados; "AÇÃO" depois de "acao" e repetido
    #[test]
    fn terms_ignore_accents_as_the_data_tab() {
        use crate::backend::terms::{self, Ignore, TermHit};
        let dir = tempdir().unwrap();
        let path = dir.path().join("acentos.duckdb");
        duckdb::Connection::open(&path)
            .unwrap()
            .execute_batch("CREATE TABLE t (id INTEGER, txt VARCHAR); INSERT INTO t VALUES (1, 'Ação'), (2, ' AÇÃO '), (3, 'reação x'), (4, 'outra');")
            .unwrap();
        let manager = DBManager::new();
        manager.connect(path.to_str().unwrap(), &mut no_progress()).unwrap();
        let lines: Vec<String> = ["acao", "AÇÃO"].map(String::from).to_vec();
        for (whole, rows) in [(true, 2), (false, 3)] {
            let conn = manager.export_connection(&mut ok_progress()).unwrap();
            let hits = terms::search(&conn, &lines, Ignore { blank: true, dash: true }, whole, &["t".to_string()], &mut ok_progress()).unwrap();
            assert_eq!(hits, [TermHit { ord: 0, table: "t".to_string(), count: rows }], "whole {whole}");
        }
        // PR 35: um acento solto fica vazio sem acentos: o Contem nao acha nada, nunca toda linha
        let conn = manager.export_connection(&mut ok_progress()).unwrap();
        assert_eq!(terms::search(&conn, &["\u{301}".to_string()], Ignore { blank: true, dash: true }, false, &["t".to_string()], &mut ok_progress()).unwrap(), []);
    }

    // revisao do Python (P1): as marcadas voltam na ordem da tabela (ORDER BY rowid) tambem numa tabela grande, lida em
    // paralelo
    #[test]
    fn marked_rows_of_a_big_table_come_in_table_order() {
        let dir = tempdir().unwrap();
        let path = dir.path().join("big.duckdb");
        duckdb::Connection::open(&path).unwrap().execute_batch("CREATE TABLE b AS SELECT range AS id FROM range(1000000)").unwrap();
        let manager = DBManager::new();
        manager.connect(path.to_str().unwrap(), &mut no_progress()).unwrap();
        let marked = [json!(999_000), json!(5), json!(500_000), json!(130_000)];
        let page = manager.table_page("b", 1, 0, &[], "", &marked, None).unwrap();
        assert_eq!(page.marked_ids, [json!(5), json!(130_000), json!(500_000), json!(999_000)]);
        let (filter, _) = manager.marked_where("b", &marked).unwrap();
        assert!(filter.ends_with(" ORDER BY rowid"), "{filter}");
    }

    // BRIEF secao 13 h: paginas da aba Dados (o tamanho e a lista Linhas): tabela com mais de 1000 linhas, a ultima
    // pagina incompleta; a pesquisa vale para todas as paginas; as marcadas vem em toda pagina
    #[test]
    fn data_pages_walk_the_whole_table_and_the_search() {
        let dir = tempdir().unwrap();
        let path = dir.path().join("pages.duckdb");
        duckdb::Connection::open(&path)
            .unwrap()
            .execute_batch("CREATE TABLE p AS SELECT range AS id, CASE WHEN range % 2 = 0 THEN 'even' ELSE 'odd' END AS s FROM range(2500)")
            .unwrap();
        let manager = DBManager::new();
        manager.connect(path.to_str().unwrap(), &mut no_progress()).unwrap();
        let ids = |rows: &[serde_json::Value]| rows.iter().map(|r| r["id"].as_i64().unwrap()).collect::<Vec<_>>();
        let first = manager.table_page("p", 1000, 0, &[], "", &[], None).unwrap();
        assert_eq!((first.rows.len(), ids(&first.rows)[0]), (1000, 0));
        let last = manager.table_page("p", 1000, 2000, &[], "", &[json!(7)], None).unwrap();
        assert_eq!(last.rows.len(), 500, "the last page is incomplete");
        assert_eq!((ids(&last.rows)[0], ids(&last.rows)[499]), (2000, 2499));
        assert_eq!(last.marked_ids, [json!(7)]);
        // "even": 1250 linhas encontradas; a 2a pagina de 1000 tem as 250 ultimas, todas pares
        let found = manager.table_page("p", 1000, 1000, &[], "even", &[], None).unwrap();
        assert_eq!(found.rows.len(), 250);
        assert!(ids(&found.rows).iter().all(|id| id % 2 == 0) && ids(&found.rows)[0] == 2000);
        assert_eq!(manager.get_row_count("p", &[], "even").unwrap(), 1250);
        assert!(manager.table_page("p", 100, 2500, &[], "", &[], None).unwrap().rows.is_empty());
    }

    // revisao 30/11 (paridade com Zig, Python e Go): o cabecalho da aba Dados ordena a tabela inteira no motor, NULL no
    // fim, empates na ordem da tabela, pagina por pagina; coluna que nao existe e erro, nao consulta
    #[test]
    fn data_header_sorts_the_whole_table() {
        use crate::backend::db_manager::Sort;
        let dir = tempdir().unwrap();
        let path = dir.path().join("sort.duckdb");
        duckdb::Connection::open(&path)
            .unwrap()
            .execute_batch("CREATE TABLE s (i INTEGER, n VARCHAR); INSERT INTO s VALUES (1, 'b'), (2, NULL), (3, 'a'), (4, 'b'), (5, 'c');")
            .unwrap();
        let manager = DBManager::new();
        manager.connect(path.to_str().unwrap(), &mut no_progress()).unwrap();
        let ids = |sort: Option<&Sort>| {
            let mut all = Vec::new();
            for offset in [0, 3] {
                let page = manager.table_page("s", 3, offset, &[], "", &[], sort).unwrap();
                all.extend(page.rows.iter().map(|r| r["i"].as_i64().unwrap()));
            }
            all
        };
        assert_eq!(ids(None), [1, 2, 3, 4, 5]);
        assert_eq!(ids(Some(&Sort { column: "n".into(), desc: false })), [3, 1, 4, 5, 2]);
        assert_eq!(ids(Some(&Sort { column: "n".into(), desc: true })), [5, 1, 4, 3, 2]);
        assert!(manager.table_page("s", 3, 0, &[], "", &[], Some(&Sort { column: "nope".into(), desc: false })).is_err());
    }

    // 1.5.11: sem rowid (view) o empate e pela identidade da linha: as paginas repetiam linhas e pulavam outras
    #[test]
    fn sorted_pages_of_a_view_show_every_row_once() {
        use crate::backend::db_manager::Sort;
        let dir = tempdir().unwrap();
        let path = dir.path().join("view_pages.duckdb");
        duckdb::Connection::open(&path).unwrap().execute_batch("CREATE TABLE t AS SELECT range AS id, range % 3 AS g FROM range(1000); CREATE VIEW v AS SELECT * FROM t;").unwrap();
        let manager = DBManager::new();
        manager.connect(path.to_str().unwrap(), &mut no_progress()).unwrap();
        let by_group = Sort { column: "g".into(), desc: false };
        let page = |offset: i64| manager.table_page("v", 100, offset, &[], "", &[], Some(&by_group)).unwrap().ids;
        let ids: std::collections::HashSet<serde_json::Value> = (0..10).flat_map(|n| page(n * 100)).collect();
        assert_eq!(ids.len(), 1000);
    }

    // 1.5.11 (dono 31/12): Exportar > Tabela atual sai na ordem da grade (coluna, direcao, NULL no fim, empates na ordem da
    // tabela), inteira ou so as encontradas, nos 4 formatos e tambem de uma view; sem ordem escolhida, a da tabela
    #[test]
    fn the_current_table_is_exported_in_the_order_of_the_grid() {
        let dir = tempdir().unwrap();
        let path = dir.path().join("open.duckdb");
        let sql = "CREATE TABLE s (i INTEGER, n VARCHAR); INSERT INTO s VALUES (1, 'b'), (2, NULL), (3, 'a'), (4, 'b'), (5, 'c'); CREATE VIEW v AS SELECT * FROM s";
        duckdb::Connection::open(&path).unwrap().execute_batch(sql).unwrap();
        let state = crate::AppState::new(Default::default(), None);
        state.db_manager.connect(path.to_str().unwrap(), &mut no_progress()).unwrap();
        for format in ["csv", "sqlite", "duckdb", "xlsx"] {
            let out = dir.path().join(format!("out.{format}"));
            // os `i` do arquivo gravado, na ordem dele
            let exported = |table: &str, sort: serde_json::Value, search: &str| -> String {
                let request = json!({ "scope": "table", "table": table, "sort": sort, "search": search, "format": format, "path": out });
                crate::export_work(&state, &serde_json::from_value(request).unwrap(), &mut ok_progress()).unwrap();
                let ids: Vec<String> = match format {
                    "csv" => std::fs::read_to_string(&out).unwrap().lines().skip(1).map(|line| line.split(',').next().unwrap().to_string()).collect(),
                    #[cfg(windows)]
                    "xlsx" => xlsx_sheet(&out, 1).0[1..].iter().map(|row| row[0].2.clone()).collect(),
                    _ => {
                        let back = DBManager::new();
                        back.connect(out.to_str().unwrap(), &mut no_progress()).unwrap();
                        back.query_table(table, 10, &[], "").unwrap().iter().map(|row| row["i"].to_string()).collect()
                    }
                };
                ids.join(" ")
            };
            if format == "xlsx" && !cfg!(windows) {
                continue; // o leitor da planilha usa o tar do Windows
            }
            let by = |column: &str, desc: bool| json!({ "column": column, "desc": desc });
            assert_eq!(exported("s", json!(null), ""), "1 2 3 4 5", "{format}");
            assert_eq!(exported("s", by("n", false), ""), "3 1 4 5 2", "{format}");
            assert_eq!(exported("s", by("n", true), ""), "5 1 4 3 2", "{format}");
            assert_eq!(exported("s", by("i", true), "b"), "4 1", "{format}");
            let sort = serde_json::from_value(by("n", true)).unwrap();
            let grid = state.db_manager.table_page("v", 10, 0, &[], "", &[], Some(&sort)).unwrap().rows;
            assert_eq!(exported("v", by("n", true), ""), grid.iter().map(|row| row["i"].to_string()).collect::<Vec<_>>().join(" "), "{format}");
        }
    }

    // 1.5.11 (dono 31/12): o Log diz quanto cada SQL levou, medido em volta da consulta
    #[test]
    fn the_sql_result_says_how_long_the_query_took() {
        let dir = tempdir().unwrap();
        let manager = DBManager::new();
        manager.connect(sample_duckdb(dir.path()).to_str().unwrap(), &mut no_progress()).unwrap();
        let start = std::time::Instant::now();
        let ms = manager.run_sql("SELECT sum(sqrt(range)) FROM range(20000000)", 10).unwrap().ms;
        assert!(ms > 0 && u128::from(ms) <= start.elapsed().as_millis(), "{ms}");
    }

    // 1.5.11 (dono 31/12): a chave primaria na aba Schema e em Exportar > Schema da tabela atual: a posicao da coluna nela no
    // SQLite, 1 no DuckDB; 0 (vazio no arquivo) nas outras e na tabela sem chave
    #[test]
    fn the_schema_shows_the_primary_key() {
        let dir = tempdir().unwrap();
        let ddl = "CREATE TABLE t (a INTEGER, b VARCHAR(9), c INTEGER, PRIMARY KEY (c, a)); CREATE TABLE u (a INTEGER); CREATE VIEW v AS SELECT * FROM t;";
        let (lite, duck) = (dir.path().join("k.sqlite"), dir.path().join("k.duckdb"));
        rusqlite::Connection::open(&lite).unwrap().execute_batch(ddl).unwrap();
        duckdb::Connection::open(&duck).unwrap().execute_batch(ddl).unwrap();
        for (path, keys, text) in [
            (lite, [2, 0, 1], "a,INTEGER,Yes,2\r\nb,VARCHAR(9),Yes,\r\nc,INTEGER,Yes,1\r\n"),
            (duck, [1, 0, 1], "a,INTEGER,No,1\r\nb,VARCHAR,Yes,\r\nc,INTEGER,No,1\r\n"),
        ] {
            let state = crate::AppState::new(Default::default(), None);
            state.db_manager.connect(path.to_str().unwrap(), &mut no_progress()).unwrap();
            let shown = |table: &str| state.db_manager.shown_schema(table).unwrap().iter().map(|c| c.key).collect::<Vec<_>>();
            assert_eq!((shown("t"), shown("u"), shown("v")), (keys.to_vec(), vec![0], vec![0; 3]), "{path:?}");
            let out = dir.path().join("k.csv");
            let labels = ["Table", "Column", "Type", "Nullable", "Yes", "No", "Primary key"];
            let request = json!({ "scope": "schema", "table": "t", "labels": labels, "format": "csv", "path": out });
            crate::export_work(&state, &serde_json::from_value(request).unwrap(), &mut ok_progress()).unwrap();
            assert_eq!(std::fs::read_to_string(&out).unwrap(), format!("\u{FEFF}Column,Type,Nullable,Primary key\r\n{text}"), "{path:?}");
        }
    }

    // Exportar > Esquema da tabela atual / do banco: Coluna, Tipo, Aceita nulo traduzidos (e Tabela na frente no do banco);
    // Todas as tabelas em CSV: um arquivo por tabela na pasta
    #[test]
    fn schema_and_all_tables_exports() {
        let dir = tempdir().unwrap();
        let manager = DBManager::new();
        manager.connect(sample_duckdb(dir.path()).to_str().unwrap(), &mut no_progress()).unwrap();
        let conn = manager.export_connection(&mut ok_progress()).unwrap();
        let labels: Vec<String> = ["Tabela", "Coluna", "Tipo", "Aceita nulo", "Sim", "Não"].map(String::from).to_vec();
        let out = dir.path().join("points_schema.csv");
        let select = manager.schema_select(Some("points"), &labels).unwrap();
        export::export_source(&conn, &Source::Query("points_schema".into(), select), "csv", &out, &mut ok_progress()).unwrap();
        let text = std::fs::read_to_string(&out).unwrap();
        assert!(text.starts_with("\u{FEFF}Coluna,Tipo,Aceita nulo\r\nid,INTEGER,Sim\r\nname,VARCHAR,Sim\r\n"), "{text}");
        assert_eq!(text.lines().count(), 10);
        let out = dir.path().join("real_schema.csv");
        let select = manager.schema_select(None, &labels).unwrap();
        export::export_source(&conn, &Source::Query("real_schema".into(), select), "csv", &out, &mut ok_progress()).unwrap();
        let text = std::fs::read_to_string(&out).unwrap();
        assert!(text.starts_with("\u{FEFF}Tabela,Coluna,Tipo,Aceita nulo\r\nOther table,k,BIGINT,Sim\r\npoints,id,INTEGER,Sim\r\n"), "{text}");
        assert!(manager.schema_select(None, &labels[..5]).is_err());
        let folder = dir.path().join("all");
        std::fs::create_dir(&folder).unwrap();
        let tables = export::all_tables(&conn).unwrap();
        assert_eq!(export::export_folder(&conn, &tables, &folder, &mut ok_progress()).unwrap().count, 2);
        assert_eq!(std::fs::read_to_string(folder.join("Other table.csv")).unwrap(), "\u{FEFF}k\r\n0\r\n1\r\n2\r\n3\r\n4\r\n");
        assert!(folder.join("points.csv").is_file());
        // 1.5.1: cancelada na 2a tabela, a exportacao da pasta nao deixa a 1a nem troca o arquivo que ja estava la
        // (como no Go); nada temporario fica
        let part = dir.path().join("part");
        std::fs::create_dir(&part).unwrap();
        std::fs::write(part.join("points.csv"), "old").unwrap();
        let stop = &mut |i: usize, _: usize, _: &str| if i == 1 { Err("Export cancelled".to_string()) } else { Ok(()) };
        let err = export::export_folder(&conn, &tables, &part, stop).unwrap_err();
        let left: Vec<String> = std::fs::read_dir(&part).unwrap().map(|e| e.unwrap().file_name().to_string_lossy().into_owned()).collect();
        assert_eq!((err.as_str(), left.join(" "), std::fs::read_to_string(part.join("points.csv")).unwrap()), ("Export cancelled", "points.csv".to_string(), "old".to_string()));
    }

    // dono 29/12: o Schema e a exportacao dele mostram o tipo e o NOT NULL do arquivo SQLite, nao os do DuckDB (BIGINT,
    // VARCHAR, e DOUBLE num DECIMAL com um valor que nao cabe)
    #[test]
    fn the_schema_shows_the_types_of_the_sqlite_file() {
        let dir = tempdir().unwrap();
        let (src, out) = (dir.path().join("s.sqlite"), dir.path().join("s.csv"));
        let ddl = "CREATE TABLE t (id INTEGER NOT NULL, nome TEXT, price DECIMAL(10,2), [at] DATETIME, x);
                   INSERT INTO t VALUES (1, 'a', 1.239, '2020-01-02 03:04:05', 1); CREATE VIEW o AS SELECT id FROM t;";
        rusqlite::Connection::open(&src).unwrap().execute_batch(ddl).unwrap();
        let manager = DBManager::new();
        manager.connect(src.to_str().unwrap(), &mut no_progress()).unwrap();
        let shown: Vec<String> = manager.shown_schema("t").unwrap().iter().map(|c| format!("{} {} {}", c.name, c.col_type, c.null)).collect();
        assert_eq!(shown, ["id INTEGER NO", "nome TEXT YES", "price DECIMAL(10,2) YES", "at DATETIME YES", "x  YES"]);
        assert_eq!(manager.get_table_schema("t").unwrap()[2].col_type, "DOUBLE");
        let labels: Vec<String> = ["Table", "Column", "Type", "Nullable", "Yes", "No"].map(String::from).to_vec();
        let select = manager.schema_select(None, &labels).unwrap();
        let conn = manager.export_connection(&mut ok_progress()).unwrap();
        export::export_source(&conn, &Source::Query("s".into(), select), "csv", &out, &mut ok_progress()).unwrap();
        let text = std::fs::read_to_string(&out).unwrap();
        assert!(text.starts_with("\u{FEFF}Table,Column,Type,Nullable\r\no,id,INTEGER,Yes\r\nt,id,INTEGER,No\r\nt,nome,TEXT,Yes\r\nt,price,\"DECIMAL(10,2)\",Yes\r\n"), "{text}");
    }

    // 1.5.1: duas tabelas que dariam o mesmo CSV (caractere que um nome de arquivo nao aceita, ou so maiusculas) ganham
    // cada uma o seu arquivo, com os nomes do Go (CSVNames); no DuckDB x e a mesma tabela X (nome sem maiusculas)
    #[test]
    fn csv_folder_names_follow_go_and_never_overwrite_another_table() {
        let conn = duckdb::Connection::open_in_memory().unwrap();
        conn.execute_batch(r#"CREATE TABLE "a/b" AS SELECT 1 AS n; CREATE TABLE "a:b" AS SELECT 2 AS n; CREATE TABLE "X" AS SELECT 3 AS n"#).unwrap();
        let dir = tempdir().unwrap();
        let tables = sources(&["a/b", "a:b", "X", "x"]);
        assert_eq!(export::export_folder(&conn, &tables, dir.path(), &mut ok_progress()).unwrap().count, 4);
        let read = |name: &str| std::fs::read_to_string(dir.path().join(name)).unwrap();
        let rows = |n: u8| format!("\u{FEFF}n\r\n{n}\r\n");
        assert_eq!([read("a_b.csv"), read("a_b (2).csv"), read("X.csv"), read("x (2).csv")], [rows(1), rows(2), rows(3), rows(3)]);
        assert_eq!(std::fs::read_dir(dir.path()).unwrap().count(), 4);
        let names = ["a/b", "A_B", "CON", "x.", "q:\"*?<>|\\"].map(String::from);
        let files: Vec<String> = export::csv_files(Path::new(""), &names).iter().map(|f| f.to_string_lossy().into_owned()).collect();
        assert_eq!(files, ["a_b.csv", "A_B (2).csv", "_CON.csv", "x.csv", "q________.csv"]);
        // so U+0000-U+001F viram "_" (a regra do Python); U+007F fica no nome
        assert_eq!(export::csv_files(Path::new(""), &["a\tb", "a\u{7f}b"].map(String::from)), [PathBuf::from("a_b.csv"), PathBuf::from("a\u{7f}b.csv")]);
    }

    // 1.5.1: um CSV da pasta preso por outro programa (o Excel com b.csv aberto): a exportacao falha antes de trocar
    // qualquer arquivo; a.csv e b.csv ficam como estavam e nada temporario sobra
    #[cfg(windows)]
    #[test]
    fn csv_folder_with_a_locked_file_stays_as_it_was() {
        use std::os::windows::fs::OpenOptionsExt;
        let conn = duckdb::Connection::open_in_memory().unwrap();
        conn.execute_batch("CREATE TABLE a AS SELECT 1 AS n; CREATE TABLE b AS SELECT 2 AS n").unwrap();
        let dir = tempdir().unwrap();
        for name in ["a.csv", "b.csv"] {
            std::fs::write(dir.path().join(name), "old").unwrap();
        }
        let held = std::fs::OpenOptions::new().read(true).share_mode(0).open(dir.path().join("b.csv")).unwrap();
        let err = export::export_folder(&conn, &sources(&["a", "b"]), dir.path(), &mut ok_progress()).unwrap_err();
        drop(held);
        assert!(err.starts_with("[[err.cannotWrite]]\n"), "{err}");
        let read = |name: &str| std::fs::read_to_string(dir.path().join(name)).unwrap();
        let left: Vec<String> = std::fs::read_dir(dir.path()).unwrap().map(|e| e.unwrap().file_name().to_string_lossy().into_owned()).collect();
        assert_eq!((left.join(" "), read("a.csv"), read("b.csv")), ("a.csv b.csv".to_string(), "old".to_string(), "old".to_string()));
    }

    // 1.5.1: o desfazer que nao consegue devolver um arquivo antigo (o novo a.csv virou pasta: nao sai e o antigo nao
    // volta) tenta os outros e deixa a pasta temporaria, com o antigo dentro; o erro diz onde ela esta
    #[test]
    fn csv_folder_undo_that_fails_keeps_the_temporary_folder_with_the_old_file() {
        let conn = duckdb::Connection::open_in_memory().unwrap();
        conn.execute_batch("CREATE TABLE a AS SELECT 1 AS n; CREATE TABLE b AS SELECT 2 AS n; CREATE TABLE c AS SELECT 3 AS n").unwrap();
        let dir = tempdir().unwrap();
        std::fs::write(dir.path().join("a.csv"), "old").unwrap();
        std::fs::create_dir(dir.path().join("b.csv")).unwrap(); // pasta com o nome do CSV: o novo b.csv nao entra
        std::fs::write(dir.path().join("c.csv"), "old").unwrap();
        let tmp = dir.path().join(format!(".csv.{}-0.partial", std::process::id()));
        let staged = tmp.join("a.csv");
        let swap = &mut |i: usize, _: usize, _: &str| -> Result<(), String> {
            if i == 2 && staged.is_file() {
                std::fs::remove_file(&staged).unwrap();
                std::fs::create_dir(&staged).unwrap();
            }
            Ok(())
        };
        let err = export::export_folder(&conn, &sources(&["a", "b", "c"]), dir.path(), swap).unwrap_err();
        let read = |file: PathBuf| std::fs::read_to_string(file).unwrap();
        assert_eq!((read(dir.path().join("c.csv")), read(tmp.join("a.csv.old"))), ("old".to_string(), "old".to_string()));
        assert_eq!(err.lines().nth(1), Some(format!("[[err.oldFilesKept]] {}", tmp.display()).as_str()), "{err}");
    }

    // Aceitacao do BRIEF (secao 7) e tempos com o DB3 do dono (copias fora do git): MDB2SQL_TEST_DB3_DIR = pasta com
    // DB3.sqlite, DB3.duckdb (e DB3.accdb, opcional: conversao demora) e termos_dono.txt. Imprime os tempos da busca em
    // todas as tabelas (so colunas de texto, como o dev 2f17599, x todas as colunas) e da pesquisa de termos
    #[test]
    fn db3_acceptance_and_times() {
        use crate::backend::db_manager::{ident, search_condition};
        use crate::backend::terms;
        let _access = lock(&ACCESS);
        let Ok(folder) = std::env::var("MDB2SQL_TEST_DB3_DIR") else {
            eprintln!("MDB2SQL_TEST_DB3_DIR not set, skipping");
            return;
        };
        let folder = PathBuf::from(folder);
        let pasted = std::fs::read_to_string(folder.join("termos_dono.txt")).unwrap();
        // como a interface (parseTerms): linhas nao vazias, sem espacos nas pontas, sem repetidos
        let mut terms: Vec<String> = Vec::new();
        for line in pasted.lines().map(str::trim).filter(|l| !l.is_empty()) {
            if !terms.iter().any(|t| t.eq_ignore_ascii_case(line)) {
                terms.push(line.to_string());
            }
        }
        let files: Vec<PathBuf> = ["DB3.sqlite", "DB3.duckdb", "DB3.accdb"].iter().map(|f| folder.join(f)).filter(|f| f.is_file()).collect();
        for file in files {
            let file_is_access = file.extension().is_some_and(|e| e == "accdb");
            let manager = DBManager::new();
            let started = std::time::Instant::now();
            manager.connect(file.to_str().unwrap(), &mut no_progress()).unwrap();
            let tables = manager.list_tables().unwrap();
            eprintln!("DB3 {}: opened in {:?}, {} tables", file.display(), started.elapsed(), tables.len());
            let conn = manager.export_connection(&mut ok_progress()).unwrap();
            if file_is_access {
                // secao 19 a: o Access convertido com os tipos do mdb-schema do DB3: 1.681 Numeric(p,0) inteiras, 5.816 Double,
                // 2.861 texto (2.858 VARCHAR + 3 memo) e 6 datas (o BRIEF diz 2.867 texto: e texto + datas)
                let count = |kinds: &str| -> i64 {
                    let sql = format!("SELECT count(*) FROM duckdb_columns() WHERE database_name = current_database() AND data_type IN ({kinds})");
                    conn.query_row(&sql, [], |r| r.get(0)).unwrap()
                };
                let counts = [count("'TINYINT', 'SMALLINT', 'INTEGER', 'BIGINT'"), count("'DOUBLE', 'FLOAT'"), count("'VARCHAR'"), count("'TIMESTAMP'")];
                eprintln!("DB3 accdb column types (integer, double, text, timestamp): {counts:?}");
                assert_eq!(counts, [1681, 5816, 2861, 6]);
                let sostat: Vec<String> = ["RTUNO", "PNTNO"].iter().map(|c| manager.get_table_schema("RANGER_SOSTAT").unwrap().into_iter().find(|s| s.name == *c).unwrap().col_type).collect();
                assert_eq!(sostat, ["BIGINT", "BIGINT"]);
            }
            // busca em todas as tabelas: antes (dev 2f17599: so colunas VARCHAR), todas as colunas dobrando toda celula
            // (o commit wip) e agora (todas as colunas, numeros e datas sem dobrar): as duas ultimas acham o mesmo
            let columns = crate::backend::db_manager::all_columns(&conn).unwrap();
            let pick = |only_text: bool| -> Vec<(String, Vec<(String, String)>)> {
                let as_text = |cols: &Vec<(String, String)>| cols.iter().filter(|c| !only_text || c.1 == "VARCHAR").map(|c| (c.0.clone(), "VARCHAR".to_string())).collect();
                tables.iter().map(|t| (t.clone(), columns.get(t).map(as_text).unwrap_or_default())).collect()
            };
            let count_all = |list: &[(String, Vec<(String, String)>)], search: &str| -> Vec<(String, i64)> {
                let mut found = Vec::new();
                for (table, cols) in list {
                    if let Some((cond, params)) = search_condition(cols, search) {
                        let n: i64 = conn.query_row(&format!("SELECT count(*) FROM {} WHERE {cond}", ident(table)), duckdb::params_from_iter(params), |r| r.get(0)).unwrap();
                        if n > 0 {
                            found.push((table.clone(), n));
                        }
                    }
                }
                found
            };
            let (text_only, all_folded) = (pick(true), pick(false));
            // a maquina e dividida com outros builds: o menor de 3 tempos de cada jeito
            let best = |run: &dyn Fn() -> Vec<(String, i64)>| {
                let mut times = Vec::new();
                let mut found = Vec::new();
                for _ in 0..3 {
                    let t = std::time::Instant::now();
                    found = run();
                    times.push(t.elapsed());
                }
                (found, times.into_iter().min().unwrap())
            };
            for search in ["tension", "tension de campo", "238", "U9A", "2190"] {
                let (before, before_time) = best(&|| count_all(&text_only, search));
                let (folded, folded_time) = best(&|| count_all(&all_folded, search));
                let (now, now_time) = best(&|| manager.search_tables(search, &|| false).unwrap().into_iter().map(|f| (f.table, f.count)).collect());
                eprintln!(
                    "DB3 search all tables \"{search}\": text columns {} tables in {before_time:?}; all columns folded {} tables in {folded_time:?}; all columns now {} tables in {now_time:?}",
                    before.len(),
                    folded.len(),
                    now.len()
                );
                assert_eq!(now, folded, "{search}");
            }
            for whole in [true, false] {
                let conn = manager.export_connection(&mut ok_progress()).unwrap();
                let t = std::time::Instant::now();
                let hits = terms::search(&conn, &terms, Default::default(), whole, &tables, &mut ok_progress()).unwrap();
                let time = t.elapsed();
                let mut with_hits: Vec<String> = hits.iter().map(|h| h.table.clone()).collect();
                with_hits.dedup();
                let missing: Vec<&String> = terms.iter().enumerate().filter(|(i, _)| !hits.iter().any(|h| h.ord == *i)).map(|(_, t)| t).collect();
                eprintln!("DB3 terms whole={whole}: {} terms, all tables in {time:?}; tables {with_hits:?}; not found {missing:?}", terms.len());
                let sostat = terms::rows(&conn, "RANGER_SOSTAT", usize::MAX, &[]).unwrap();
                // RTUNO e PNTNO sao texto num banco e numero em outro: compara o texto da grade
                let text = |v: &serde_json::Value| crate::backend::db_manager::json_text(v);
                let points: Vec<(String, String, String)> = sostat.rows.iter().map(|r| (text(&r["RTUNO"]), text(&r["PNTNO"]), text(&r["SUBNAM"]))).collect();
                eprintln!("DB3 RANGER_SOSTAT: {points:?}");
                assert_eq!(points.iter().map(|p| p.1.as_str()).collect::<Vec<_>>(), ["238", "242", "254", "256", "260", "304", "308", "2190"]);
                assert!(points.iter().all(|p| p.0 == "50"));
                assert_eq!(points[7].2, "U9A");
                // Contem acha PNTNAM tambem nas mensagens de RANGER_SOTEXT ("SOSTAT.SUBNAM+PNTNAM"); por inteiro, nao
                if whole {
                    assert_eq!(missing, [&"PNTNAM".to_string()]);
                    // secao 19 f: o relatorio em xlsx lido de volta: uma aba por tabela, titulos da tabela, sem Termo;
                    // no Access convertido RTUNO e PNTNO sao celulas numericas
                    #[cfg(windows)]
                    {
                        let names = terms::report(&conn, &with_hits, &Default::default()).unwrap();
                        let file = std::env::temp_dir().join(format!("mdb2sql-db3-{}.xlsx", std::process::id()));
                        export::write_tables(&conn, &names, "xlsx", None, &file, &mut ok_progress()).unwrap();
                        let sheet = with_hits.iter().position(|t| t == "RANGER_SOSTAT").unwrap() + 1;
                        let (rows, widths) = xlsx_sheet(&file, sheet);
                        let header: Vec<String> = rows[0].iter().map(|c| c.2.clone()).collect();
                        let columns: Vec<String> = manager.get_table_schema("RANGER_SOSTAT").unwrap().into_iter().map(|c| c.name).collect();
                        assert_eq!(header, columns);
                        assert_eq!(rows.len(), 9);
                        if file_is_access {
                            assert_eq!((rows[1][0].1.as_str(), rows[1][1].1.as_str()), ("n", "n"), "RTUNO, PNTNO");
                        }
                        assert_eq!(widths.len(), columns.len());
                        // so a limpeza do %TEMP% depois das verificacoes: um arquivo preso (antivirus lendo o xlsx
                        // recem-gravado) nao muda o resultado do teste
                        let _ = std::fs::remove_file(&file);
                        let _ = std::fs::remove_dir_all(file.with_extension("unzipped"));
                    }
                } else {
                    assert!(missing.is_empty() && with_hits.contains(&"RANGER_SOTEXT".to_string()), "{missing:?}");
                }
            }
            // secao 13 a: com termos numericos o valor inteiro le tambem os numeros das celulas de texto (o custo novo)
            let numbers: Vec<String> = ["238", "2190", "50", "0,1", "216,0", "U9A"].map(String::from).to_vec();
            let conn = manager.export_connection(&mut ok_progress()).unwrap();
            let t = std::time::Instant::now();
            let hits = terms::search(&conn, &numbers, Default::default(), true, &tables, &mut ok_progress()).unwrap();
            eprintln!("DB3 numeric terms whole=true: {} terms, all tables in {:?}; {} term x table hits", numbers.len(), t.elapsed(), hits.len());
        }
    }
}
