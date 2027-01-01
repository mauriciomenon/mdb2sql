// Pesquisa de termos (aba Termos): uma lista colada, um termo por linha, procurada em todas as colunas das tabelas
// !T: Runs in the engine, never row by row in the UI: the terms are a relation (VALUES, in pasted order) joined to
// each table. "Whole value" compares each cell, as trimmed lowercase text without accents, with the term (a hash join;
// "acao" finds "ação", as the Data tab, owner 16/12); "contains"
// looks for the term inside the lowercase text of the cells. No table is created, so the open file, its copy and the
// in-memory catalog stay as they are, and every query works on any connection of the pool and in the exporters.

package backend

import (
	"context"
	"errors"
	"fmt"
	"regexp"
	"slices"
	"strconv"
	"strings"
	"unicode"

	"golang.org/x/text/unicode/norm"

	"mdb2sql/i18n"
)

// TermHit: the rows of one table found by one term
type TermHit struct {
	Term  string `json:"term"`
	Table string `json:"table"`
	Rows  int    `json:"rows"`
}

// TermStep is one search of the stack of "In results": its terms (see CleanTerms) and its mode
type TermStep struct {
	Terms    []string `json:"terms"`
	Contains bool     `json:"contains"`
}

// TermsResult is the answer of a term search
type TermsResult struct {
	Terms    []string    `json:"terms"`            // the terms searched (no repeats), in pasted order
	Repeated int         `json:"repeated"`         // pasted lines that repeat an earlier term
	Hits     []TermHit   `json:"hits"`             // term x table with rows, in term order and then table list order
	Tables   []TableHits `json:"tables"`           // tables with rows found, in table list order (a row found by 2 terms counts once)
	NotFound []string    `json:"notFound"`         // terms that found nothing in their step, step by step, in pasted order, each once
	Before   []TermStep  `json:"before,omitempty"` // "In results": the earlier steps this one searched in, in order
	// ExportTerms: only these rows of each table (what MarkedRows takes) go into the report; none: every row found
	Marks map[string][]map[string]any `json:"marks,omitempty"`
}

// stepsOf puts the search of terms after the earlier steps it looks inside (none: a new search)
func stepsOf(before []TermStep, terms []string, contains bool) []TermStep {
	return append(slices.Clone(before), TermStep{terms, contains})
}

// Ignore: the lines that are not terms (Advanced Search preferences, standard 22): blank lines and lines with only "-"
// (" - " too; "TAG-1" stays). Off, such a line is a term: the empty term finds empty cells, "-" is a term like any other
type Ignore struct {
	Blank bool `json:"blank"`
	Dash  bool `json:"dash"`
}

// IgnoreBoth is the default: both kinds of lines are skipped
var IgnoreBoth = Ignore{Blank: true, Dash: true}

// CleanTerms turns the pasted lines into terms: spaces at the ends removed (the line is one term, spaces inside kept),
// the lines of ignore dropped, and a term already in the list (ignoring case and accents, as the search does) kept once;
// repeated = how many lines were such repeats
func CleanTerms(lines []string, ignore Ignore) (terms []string, repeated int) {
	seen := map[string]bool{}
	for _, line := range lines {
		term := strings.TrimSpace(line)
		if (ignore.Blank && term == "") || (ignore.Dash && term == "-") {
			continue
		}
		// a term that folds to nothing (only an accent mark) is its own key: it never repeats the blank line (PR 35 C)
		key := fold(term)
		if key == "" {
			key = term
		}
		if seen[key] {
			repeated++
		} else {
			seen[key] = true
			terms = append(terms, term)
		}
	}
	return terms, repeated
}

// fold is the term as the search compares it: lowercase without accents ("AÇÃO" -> "acao"), as strip_accents(lower())
func fold(s string) string {
	var b strings.Builder
	for _, r := range norm.NFD.String(strings.ToLower(s)) {
		if !unicode.Is(unicode.Mn, r) {
			b.WriteRune(r)
		}
	}
	return b.String()
}

// numericTypes are the column types whose cells are numbers: "Whole value" compares their value (standard 13a)
var numericTypes = map[string]bool{
	"TINYINT": true, "SMALLINT": true, "INTEGER": true, "BIGINT": true, "HUGEINT": true, "UTINYINT": true,
	"USMALLINT": true, "UINTEGER": true, "UBIGINT": true, "UHUGEINT": true, "FLOAT": true, "REAL": true,
	"DOUBLE": true, "DECIMAL": true, "NUMERIC": true,
}

func numericType(t string) bool {
	base, _, _ := strings.Cut(strings.ToUpper(t), "(")
	return numericTypes[strings.TrimSpace(base)]
}

// numKey is the key of one reading of a number (v, a DOUBLE expression): a mark no text has, then the number as text,
// so 216, 216.0 and "216,0" give one key; NULL when v is NULL
// shortcut: through DOUBLE, integers above 2^53 may meet a neighbor; exact keys if such values ever matter
func numKey(v string) string { return "chr(30) || CAST(" + v + " AS VARCHAR)" }

// numberLike: the texts that may read as a number (digits with "." or "," between them), a cheap filter before the
// readings
const numberLike = "'[+-]?[0-9]+([.,][0-9]+)*'"

// The two readings of a number-like text, by the owner's loose rule (standard 13a; the same as the Python,
// python_pyqt6\src\backend\terms.py): dot decimal with comma thousands, comma decimal with dot thousands; a thousands
// mark only between groups of 3 digits. So with both marks only the reading where the last is the decimal one fits
// (1.234,5 = 1,234.5 = 1234.5), one mark repeated is thousands (1.234.567), one mark alone reads both ways when they
// fit (1,234 = 1.234 or 1234; 216,0 = 216, never 2160; 0,1 = 0.1, never 1; 1234,567 = 1234.567 only)
const (
	dotNumber   = `[+-]?(?:\d+|\d{1,3}(?:,\d{3})+)(?:\.\d+)?`
	commaNumber = `[+-]?(?:\d+|\d{1,3}(?:\.\d{3})+)(?:,\d+)?`
)

// readings is the SQL list of the keys of the readings of the number-like term x (only the term is read so, standard
// 20); a reading that does not fit is NULL, which meets nothing
func readings(x string) string {
	return "[CASE WHEN regexp_full_match(" + x + ", '" + dotNumber + "') THEN " + numKey("TRY_CAST(replace("+x+", ',', '') AS DOUBLE)") +
		" END, CASE WHEN regexp_full_match(" + x + ", '" + commaNumber + "') THEN " +
		numKey("TRY_CAST(replace(replace("+x+", '.', ''), ',', '.') AS DOUBLE)") + " END]"
}

// numberTerm tells whether a term reads as a number (then the numeric keys are worth computing)
var numberTerm = regexp.MustCompile(`^[+-]?[0-9]+([.,][0-9]+)*$`)

// termsWith is the WITH of a term search in one table, ending in hits(rn, ord, term): each row (rn = its rowid, or its
// position for a table without one, as base.mdb2sql_rn) and each term (ord = position in the pasted list) that finds
// it, once. Whole value: the trimmed lowercase text of every cell equal to the term; and, when a term reads as a
// number, the value of the numeric columns (by the schema) equal to a reading of the term.
// Contains: the cells of a row as one lowercase text, apart by a control character no term has, containing the term.
// Several steps ("In results"): each one looks only at the rows the one before it found (found1, found2...); its hits are
// hits1, hits2..., and the last ones hits. where: "" or the markedWhere of the only rows to search
func (m *DBManager) termsWith(table string, schema []ColumnSchema, rowID bool, steps []TermStep, where string) string {
	// base is read more than once: a position (no rowid) is numbered once, so every read sees the same numbers
	base, rn, all, from := "MATERIALIZED (", "row_number() OVER ()", "*", quoteIdent(table)
	if rowID {
		base = "("
		if from, rn = m.rowIDFrom(table); rn != "rowid" {
			all = "* EXCLUDE (mdb2sql_id)"
		}
	} else if where != "" {
		all, from = "* EXCLUDE (mdb2sql_text)", "("+withText("SELECT * FROM "+from)+")"
	}
	var texts, numbers []string
	for _, c := range schema {
		texts = append(texts, "CAST("+quoteIdent(c.Name)+" AS VARCHAR)")
		if numericType(c.Type) {
			numbers = append(numbers, numKey("CAST("+quoteIdent(c.Name)+" AS DOUBLE)"))
		}
	}
	with, rows := "WITH base AS "+base+"SELECT "+rn+" AS mdb2sql_rn, "+all+" FROM "+from+where+")", "base"
	for i, step := range steps {
		n := stepSuffix(i, steps)
		with += ", " + stepWith(rows, n, step, texts, numbers)
		if n != "" {
			with += ", found" + n + " AS (SELECT * FROM " + rows + " WHERE mdb2sql_rn IN (SELECT rn FROM hits" + n + "))"
			rows = "found" + n
		}
	}
	return with
}

// stepSuffix ends the names of step i in termsWith: 1, 2... and nothing for the last one
func stepSuffix(i int, steps []TermStep) string {
	if i == len(steps)-1 {
		return ""
	}
	return strconv.Itoa(i + 1)
}

// stepWith is the part of termsWith of one step, looking at the rows of from; its names end in n
func stepWith(from, n string, step TermStep, texts, numbers []string) string {
	numeric := false
	values := make([]string, len(step.Terms))
	for i, term := range step.Terms {
		values[i] = fmt.Sprintf("(%d, %s)", i, quoteLiteral(term))
		numeric = numeric || numberTerm.MatchString(term)
	}
	cells := make([]string, len(texts))
	for i, x := range texts {
		cells[i] = "trim(" + x + ")"
	}
	with := "v" + n + "(ord, term) AS (VALUES " + strings.Join(values, ", ") + "), "
	if step.Contains {
		key := "strip_accents(lower(concat_ws(chr(31), " + strings.Join(texts, ", ") + "))) AS key"
		found := "strip_accents(lower(t.term)) <> '' AND contains(k.key, strip_accents(lower(t.term)))"
		if slices.Contains(step.Terms, "") {
			// the empty term (a blank line kept by the preferences) finds the empty cells, as in Whole value, never every row
			key += ", [" + strings.Join(cells, ", ") + "] AS cells"
			found = "CASE WHEN t.term = '' THEN list_contains(k.cells, '') ELSE " + found + " END"
		}
		return with + "keys" + n + " AS (SELECT mdb2sql_rn AS rn, " + key + " FROM " + from + "), " +
			"hits" + n + " AS (SELECT DISTINCT k.rn, t.ord, t.term FROM keys" + n + " k JOIN v" + n + " t ON " + found + ")"
	}
	keys := []string{}
	if len(cells) > 0 {
		with += "cells" + n + " AS (SELECT mdb2sql_rn AS rn, unnest(list_distinct([" + strings.Join(cells, ", ") + "])) AS x FROM " + from + "), "
		keys = append(keys, "SELECT rn, strip_accents(lower(x)) AS key FROM cells"+n)
	}
	termKeys := "SELECT ord, term, strip_accents(lower(term)) AS key FROM v" + n
	// the readings of a number-like term meet the numeric columns of the schema by value; a text column is text
	// (standard 20: no number read inside a text cell)
	if numeric && len(numbers) > 0 {
		keys = append(keys, "SELECT mdb2sql_rn AS rn, unnest(["+strings.Join(numbers, ", ")+"]) AS key FROM "+from)
		termKeys += " UNION ALL SELECT ord, term, unnest(" + readings("term") + ") FROM v" + n + " WHERE regexp_full_match(term, " + numberLike + ")"
	}
	if len(keys) == 0 { // no column the terms can meet
		keys = append(keys, "SELECT NULL::BIGINT AS rn, NULL::VARCHAR AS key WHERE false")
	}
	return with + "keys" + n + " AS (" + strings.Join(keys, " UNION ALL ") + "), t" + n + " AS (" + termKeys + "), " +
		"hits" + n + " AS (SELECT DISTINCT k.rn, t.ord, t.term FROM keys" + n + " k JOIN t" + n + " t ON k.key = t.key)"
}

// termsSelect is the SELECT of the rows the steps leave in table: the columns of the table as they are (names, order
// and types; no Term column, standard 19d), each row once, in the order of the first term (of the last step) that finds
// it and then of the table. marks: only these rows (markedWhere; none: all of them). keyed: first what tells the
// row apart, the rowid or its text (key names it)
func (m *DBManager) termsSelect(table string, steps []TermStep, marks []map[string]any, keyed bool) (it exportItem, key string, err error) {
	where, args, rowID, err := m.markedWhere(table, marks) // also validates the table name
	if err != nil {
		return it, "", err
	}
	if slices.ContainsFunc(steps, func(s TermStep) bool { return len(s.Terms) == 0 }) {
		return it, "", fmt.Errorf("no term to search")
	}
	schema, err := m.tableSchema(table)
	if err != nil {
		return it, "", err
	}
	var cols []string
	if keyed && rowID {
		cols = append(cols, "h.rn")
	}
	for _, c := range schema {
		cols = append(cols, "c."+quoteIdent(c.Name))
	}
	query := m.termsWith(table, schema, rowID, steps, where) + " SELECT " + strings.Join(cols, ", ") +
		" FROM (SELECT rn, min(ord) AS ord FROM hits GROUP BY rn) h JOIN base c ON c.mdb2sql_rn = h.rn ORDER BY h.ord, h.rn"
	key = RowIDKey
	if !rowID {
		if key = RowTextKey; keyed {
			query = withText(query)
		}
	}
	return exportItem{name: table, query: query, args: args}, key, nil
}

// SearchTerms looks for the terms of lines (see CleanTerms) in every column of table, or with table "" of every
// table: per term and table, how many rows have it. progress gets each table as its search starts; ctx stops it.
// before ("In results"): the earlier steps; a row counts only when every step finds it.
func (m *DBManager) SearchTerms(ctx context.Context, lines []string, contains bool, table string, ignore Ignore, progress Progress, before ...TermStep) (TermsResult, error) {
	m.mu.RLock()
	defer m.mu.RUnlock()
	if m.conn == nil {
		return TermsResult{}, noDatabase()
	}
	terms, repeated := CleanTerms(lines, ignore)
	res := TermsResult{Terms: terms, Repeated: repeated, Hits: []TermHit{}, Tables: []TableHits{}, NotFound: []string{}, Before: before}
	if len(terms) == 0 {
		res.Terms = []string{}
		return res, nil
	}
	tables := m.tableList
	if table != "" {
		tables = []string{table}
	}
	if table == "" {
		m.allSchemas()
	}
	steps := stepsOf(before, terms, contains)
	last := len(steps) - 1
	// per term, its rows; per table, its rows found by any term, each once (the grid and the report show each row once)
	selects := make([]string, len(steps))
	for i := range steps {
		n := stepSuffix(i, steps)
		selects[i] = fmt.Sprintf("SELECT %d, ord, count(*), (SELECT count(DISTINCT rn) FROM hits%s) FROM hits%s GROUP BY ord", i, n, n)
	}
	counts := make([]map[int]int, len(tables)) // per table: position of the term of the last step -> rows
	found := map[[2]int]bool{}                 // step and position of its term: found in some table
	for i, tb := range tables {
		if err := ctx.Err(); err != nil {
			return TermsResult{}, err
		}
		progress(i+1, len(tables), tb)
		if _, ok := m.broken[tb]; ok { // the SQLite view over a dropped table has no columns: passed, as in Rust
			continue
		}
		schema, err := m.tableSchema(tb)
		if err != nil {
			return TermsResult{}, err
		}
		rowID, err := m.rowIDIn(tb, schema)
		if err != nil {
			return TermsResult{}, err
		}
		rows, err := m.conn.QueryContext(ctx, m.termsWith(tb, schema, rowID, steps, "")+" "+strings.Join(selects, " UNION ALL "))
		if err != nil {
			return TermsResult{}, fmt.Errorf("%s: %w", tb, err)
		}
		counts[i] = map[int]int{}
		total := 0
		for rows.Next() {
			var step, ord, n, distinct int
			if err := rows.Scan(&step, &ord, &n, &distinct); err != nil {
				rows.Close()
				return TermsResult{}, err
			}
			found[[2]int{step, ord}] = true
			if step == last {
				counts[i][ord], total = n, distinct
			}
		}
		rows.Close()
		if err := rows.Err(); err != nil {
			return TermsResult{}, fmt.Errorf("%s: %w", tb, err)
		}
		if total > 0 {
			res.Tables = append(res.Tables, TableHits{tb, total})
		}
	}
	for ord, term := range terms {
		for i, tb := range tables {
			if n := counts[i][ord]; n > 0 {
				res.Hits = append(res.Hits, TermHit{term, tb, n})
			}
		}
	}
	for i, step := range steps {
		for ord, term := range step.Terms {
			if !found[[2]int{i, ord}] {
				res.NotFound = append(res.NotFound, term)
			}
		}
	}
	if last > 0 && len(res.NotFound) > 0 {
		res.NotFound, _ = CleanTerms(res.NotFound, Ignore{}) // missing in two steps: once
	}
	return res, nil
}

// TermRows returns the rows the terms find in table (see termsSelect), at most limit (0 = all), each with what
// tells it apart (termsSelect); marks: only these of them; before: the earlier steps
func (m *DBManager) TermRows(ctx context.Context, table string, terms []string, contains bool, limit int, marks []map[string]any, before ...TermStep) (QueryResult, error) {
	m.mu.RLock()
	defer m.mu.RUnlock()
	if m.conn == nil {
		return QueryResult{}, noDatabase()
	}
	it, key, err := m.termsSelect(table, stepsOf(before, terms, contains), marks, true)
	if err != nil {
		return QueryResult{}, err
	}
	return queryResult(ctx, m.conn, it.query, limit, key, it.args...)
}

// TermsSheets names the sheets of the Advanced Search report (also its tables and CSV files): one per table with rows
// found, or with Marks per table with marked rows, named as the table (standard 19d: no result sheet)
func TermsSheets(res TermsResult) []string {
	names := []string{}
	for _, t := range res.Tables {
		if res.Marks == nil || len(res.Marks[t.Table]) > 0 {
			names = append(names, t.Table)
		}
	}
	return names
}

// ExportTerms writes the report of a term search (res, as SearchTerms returned it): one sheet per table of TermsSheets,
// the rows as termsSelect gives them (the columns of the table, each row once; standard 19d). SQLite and DuckDB: the
// same, as tables with those names. CSV: out is a folder, one file per sheet.
func (m *DBManager) ExportTerms(ctx context.Context, res TermsResult, contains bool, format, out string, progress Progress, wide ...string) (Written, error) {
	m.mu.RLock()
	defer m.mu.RUnlock()
	if m.conn == nil {
		return Written{}, noDatabase()
	}
	tables := TermsSheets(res)
	if len(tables) == 0 {
		return Written{}, errors.New(i18n.T("terms.nothingToExport"))
	}
	items := make([]exportItem, len(tables))
	for i, table := range tables {
		it, _, err := m.termsSelect(table, stepsOf(res.Before, res.Terms, contains), res.Marks[table], false)
		if err != nil {
			return Written{}, err
		}
		items[i] = it
	}
	if format == "csv" {
		return m.writeCSVFolder(ctx, out, items, progress)
	}
	return m.writeTables(ctx, items, format, out, progress, wide)
}
