// Aba SQL so de leitura: cada comando e classificado pelo tipo que o DuckDB lhe da (nunca pelo texto) antes de rodar
// !T: Two guards: every statement must be a read by DuckDB's own statement type, and the query then runs inside a READ
// ONLY transaction that is always rolled back, so the open file, its converted copy and the in-memory catalog never
// change (not even through EXPLAIN ANALYZE of a write)

package backend

import (
	"context"
	"database/sql"
	"errors"
	"reflect"
	"regexp"
	"strings"
	"unicode"
	"unsafe"

	"github.com/duckdb/duckdb-go/v2"
	"github.com/duckdb/duckdb-go/v2/mapping"

	"mdb2sql/i18n"
)

// readTypes: what the SQL tab runs. DuckDB gives the type SELECT to every query (SELECT, WITH, FROM, VALUES, SHOW,
// DESCRIBE, SUMMARIZE and the PRAGMAs that only read, as table_info); MULTI is PIVOT. Everything else (INSERT, UPDATE,
// DELETE, CREATE, DROP, ALTER, COPY, SET, PRAGMA settings, ATTACH, CALL, transactions...) is refused.
var readTypes = map[duckdb.StmtType]bool{
	duckdb.STATEMENT_TYPE_SELECT:  true,
	duckdb.STATEMENT_TYPE_EXPLAIN: true,
	duckdb.STATEMENT_TYPE_MULTI:   true,
}

// checkReadOnly prepares every statement of query WITHOUT running any and refuses the query (err.sqlReadOnly) when one
// of them is not a read; a query the engine cannot parse or bind returns the engine's error
func checkReadOnly(conn *sql.Conn, query string) error {
	// duckdb-go's own Prepare runs every statement of a script but the last: the statements are prepared here, one by
	// one, on that same connection
	return onConnection(conn, func(raw mapping.Connection) error { return readOnlyOn(raw, query) })
}

// onConnection runs f with the C connection of conn, which duckdb-go keeps private
func onConnection(conn *sql.Conn, f func(raw mapping.Connection) error) error {
	return conn.Raw(func(driverConn any) error {
		field := reflect.ValueOf(driverConn).Elem().FieldByName("conn")
		if !field.IsValid() || field.Type() != reflect.TypeFor[mapping.Connection]() {
			return errors.New("cannot classify the SQL: the duckdb-go connection changed")
		}
		return f(*(*mapping.Connection)(unsafe.Pointer(field.UnsafeAddr())))
	})
}

// lastStatement is the text of the last statement of query, the one whose rows the SQL tab shows, without the ";" and the
// comments after it, so it fits in a subquery. The parser of the engine tells which ";" ends a statement: a ")" in its
// place is an error there, and is not inside a text, a quoted name or a comment
func lastStatement(conn *sql.Conn, query string) (last string, err error) {
	err = onConnection(conn, func(raw mapping.Connection) error {
		count := func(text string) mapping.IdxT { // 0 for an error or for comments only
			var stmts mapping.ExtractedStatements
			n := mapping.ExtractStatements(raw, text, &stmts)
			mapping.DestroyExtracted(&stmts)
			return n
		}
		last = query
		for i := strings.LastIndexByte(query, ';'); i >= 0; i = strings.LastIndexByte(query[:i], ';') {
			if count(query[:i]+")"+query[i+1:]) > 0 {
				continue
			}
			if count(last[i+1:]) > 0 {
				last = last[i+1:]
				return nil
			}
			last = query[:i]
		}
		return nil
	})
	return last, err
}

// explainPrefix: EXPLAIN [ANALYZE | ANALYSE | (options)] at the start of a query
var explainPrefix = regexp.MustCompile(`(?i)^\s*EXPLAIN\b\s*(?:(ANALYZE|ANALYSE)\b|(\()[\w\s,]*\))?`)

// explained: the statement an EXPLAIN explains (the text after its prefix); false when the options hold more than words
// and commas (the SQL tab refuses), as Tauri
func explained(query string) (string, bool) {
	m := explainPrefix.FindStringSubmatchIndex(query)
	if m == nil {
		return "", false
	}
	rest := strings.TrimLeft(query[m[1]:], " \t\r\n")
	return rest, !(strings.HasPrefix(rest, "(") && m[2] < 0 && m[4] < 0)
}

// readOnlyOn: the check of checkReadOnly on duckdb-go's C connection
func readOnlyOn(raw mapping.Connection, query string) error {
	var stmts mapping.ExtractedStatements
	n := mapping.ExtractStatements(raw, query, &stmts)
	defer mapping.DestroyExtracted(&stmts)
	if n == 0 {
		if msg := mapping.ExtractStatementsError(stmts); msg != "" {
			return errors.New(msg)
		}
		return errors.New("empty query")
	}
	explain := false
	for i := mapping.IdxT(0); i < n; i++ {
		var prep mapping.PreparedStatement
		state := mapping.PrepareExtractedStatement(raw, stmts, i, &prep)
		msg, typ := mapping.PrepareError(prep), duckdb.StmtType(mapping.PreparedStatementType(prep))
		mapping.DestroyPrepare(&prep)
		if state == mapping.StateError {
			return errors.New(msg)
		}
		if !readTypes[typ] {
			return errors.New(i18n.T("err.sqlReadOnly"))
		}
		explain = explain || typ == duckdb.STATEMENT_TYPE_EXPLAIN
	}
	if !explain {
		return nil
	}
	// EXPLAIN only of a query, alone and without a comment, as Tauri: EXPLAIN ANALYZE runs the statement it explains, and
	// a COPY ... TO wrote a file (audit 1.5.1: the read-only transaction does not stop it)
	inner, ok := explained(query)
	if n != 1 || !ok || strings.Contains(query, "--") || strings.Contains(query, "/*") {
		return errors.New(i18n.T("err.sqlReadOnly"))
	}
	var one mapping.ExtractedStatements
	count := mapping.ExtractStatements(raw, inner, &one)
	mapping.DestroyExtracted(&one)
	if count != 1 {
		return errors.New(i18n.T("err.sqlReadOnly"))
	}
	return readOnlyOn(raw, inner)
}

// writingFunction: a table function that attaches a database or writes a file inside a SELECT (review 26/11:
// sqlite_attach('x.sqlite', overwrite=true) replaces views; checkpoint writes the database file)
func writingFunction(name string) bool {
	name = strings.ToLower(name)
	return strings.HasSuffix(name, "_attach") || name == "checkpoint" || name == "force_checkpoint"
}

// calledFunctions lists the names the query calls: a name (plain or "quoted") followed by "(", outside string
// literals and comments. Checked before DuckDB prepares anything: binding an unknown function makes it try to install
// an extension from the network (seen: sqlite_attach on a DuckDB file waited minutes)
func calledFunctions(query string) []string {
	var names []string
	q := []rune(query)
	nameChar := func(r rune) bool { return r == '_' || unicode.IsLetter(r) || unicode.IsDigit(r) }
	for i := 0; i < len(q); {
		switch {
		case q[i] == '\'': // a string: up to the closing quote ('' inside is a quote; in E'...' a backslash escapes)
			escaped := i > 0 && (q[i-1] == 'E' || q[i-1] == 'e') && (i < 2 || !nameChar(q[i-2]))
			for i++; i < len(q) && !(q[i] == '\'' && (i+1 == len(q) || q[i+1] != '\'')); i++ {
				if q[i] == '\'' || (escaped && q[i] == '\\') {
					i++
				}
			}
			i++
		case q[i] == '$' && (i == 0 || !(nameChar(q[i-1]) || q[i-1] == '$')) && dollarTag(q[i:]) > 0:
			// $$...$$ or $tag$...$tag$ (a $ right after a name is part of it: a$$)
			n := dollarTag(q[i:])
			tag := string(q[i : i+n])
			for i += n; i < len(q) && !(i+n <= len(q) && string(q[i:i+n]) == tag); i++ {
			}
			i += n
		case q[i] == '-' && i+1 < len(q) && q[i+1] == '-':
			for i < len(q) && q[i] != '\n' {
				i++
			}
		case q[i] == '/' && i+1 < len(q) && q[i+1] == '*': // DuckDB nests /* */: each /* opens a level
			for depth := 0; i < len(q); {
				if i+1 < len(q) && q[i] == '/' && q[i+1] == '*' {
					depth, i = depth+1, i+2
				} else if i+1 < len(q) && q[i] == '*' && q[i+1] == '/' {
					depth, i = depth-1, i+2
					if depth == 0 {
						break
					}
				} else {
					i++
				}
			}
		case q[i] == '"' || q[i] == '_' || unicode.IsLetter(q[i]):
			start := i
			if q[i] == '"' {
				for i++; i < len(q) && q[i] != '"'; i++ {
				}
				i++
			} else {
				for i < len(q) && (q[i] == '_' || unicode.IsLetter(q[i]) || unicode.IsDigit(q[i])) {
					i++
				}
			}
			name := strings.Trim(string(q[start:min(i, len(q))]), `"`)
			j := i
			for j < len(q) && unicode.IsSpace(q[j]) {
				j++
			}
			if j < len(q) && q[j] == '(' {
				names = append(names, name)
			}
		default:
			i++
		}
	}
	return names
}

// dollarTag: the length of the "$$" or "$name$" that starts q (what opens a dollar-quoted text); 0 for none ($1)
func dollarTag(q []rune) int {
	end := 1
	for end < len(q) && (q[end] == '_' || unicode.IsLetter(q[end]) || unicode.IsDigit(q[end])) {
		end++
	}
	if end < len(q) && q[end] == '$' {
		return end + 1
	}
	return 0
}

// checkFunctions refuses (err.sqlReadOnly) a query that calls a writing table function
func checkFunctions(query string) error {
	for _, name := range calledFunctions(query) {
		if writingFunction(name) {
			return errors.New(i18n.T("err.sqlReadOnly"))
		}
	}
	return nil
}

// readOnlyConn gives the connection that runs a SQL tab query: the query was checked (checkFunctions, checkReadOnly)
// and the connection is inside a READ ONLY transaction; done rolls it back and frees the connection
func (m *DBManager) readOnlyConn(ctx context.Context, query string) (*sql.Conn, func(), error) {
	if err := checkFunctions(query); err != nil {
		return nil, nil, err
	}
	conn, err := m.conn.Conn(ctx)
	if err != nil {
		return nil, nil, err
	}
	err = checkReadOnly(conn, query)
	if err == nil {
		_, err = conn.ExecContext(ctx, "BEGIN TRANSACTION READ ONLY")
	}
	if err != nil {
		conn.Close()
		return nil, nil, err
	}
	return conn, func() {
		conn.ExecContext(context.Background(), "ROLLBACK")
		conn.Close()
	}, nil
}
