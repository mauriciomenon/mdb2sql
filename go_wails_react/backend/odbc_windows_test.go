//go:build windows

package backend

import (
	"context"
	"database/sql"
	"database/sql/driver"
	"math"
	"math/big"
	"os"
	"path/filepath"
	"reflect"
	"testing"

	"github.com/duckdb/duckdb-go/v2"
)

func TestParseScaledDecimalAndConvertValue(t *testing.T) {
	if got, ok := parseScaledDecimal("123456789012345.6789", 4); !ok || got != int64(1234567890123456789) {
		t.Fatalf("got (%v, %v), want (1234567890123456789, true)", got, ok)
	}
	if got, ok := parseScaledDecimal("1.235", 2); !ok || got != int64(124) {
		t.Fatalf("rounding got (%v, %v), want (124, true)", got, ok)
	}
	if got, ok := parseScaledDecimal("-1.235", 2); !ok || got != int64(-124) {
		t.Fatalf("negative halfway rounding got (%v, %v), want (-124, true)", got, ok)
	}
	if got, ok := parseScaledDecimal(".5", 0); !ok || got != int64(1) {
		t.Fatalf(".5 scale 0 got (%v, %v), want (1, true)", got, ok)
	}
	if got, ok := parseScaledDecimal("-.5", 0); !ok || got != int64(-1) {
		t.Fatalf("-.5 scale 0 got (%v, %v), want (-1, true)", got, ok)
	}
	for _, bad := range []string{"", ".", "-", "+"} {
		if _, ok := parseScaledDecimal(bad, 2); ok {
			t.Fatalf("expected %q to be rejected", bad)
		}
	}
	if _, ok := parseScaledDecimal("1.23", -1); ok {
		t.Fatal("negative scale must be rejected")
	}
}

func TestConvertValueScaledBoundaries(t *testing.T) {
	// int64 > 2^53 scaled at scale 0 must bypass float64 and stay exact
	if got := convertValue(int64(9007199254740993), kindScaled, 0); got != int64(9007199254740993) {
		t.Fatalf("int64 >2^53 scaled got %v", got)
	}
	if got := convertValue("19.99", kindScaled, 4); got != int64(199900) {
		t.Fatalf("string scaled got %v", got)
	}
	if got := convertValue([]byte("-0.05"), kindScaled, 2); got != int64(-5) {
		t.Fatalf("bytes scaled got %v", got)
	}
	if got := convertValue(-1.235, kindScaled, 2); got != int64(-124) {
		t.Fatalf("float64 negative halfway got %v", got)
	}
	// Values exceeding int64 that fit DECIMAL(19,4) must return *big.Int, never nil
	wantBig, _ := new(big.Int).SetString("9500000000000000000", 10)
	for name, in := range map[string]any{
		"string":  "950000000000000.0000",
		"bytes":   []byte("950000000000000.0000"),
		"int64":   int64(950000000000000),
		"float64": float64(950000000000000.0),
	} {
		got, ok := convertValue(in, kindScaled, 4).(*big.Int)
		if !ok || got.Cmp(wantBig) != 0 {
			t.Fatalf("%s >int64 DECIMAL(19,4): got %T %v, want %s", name, convertValue(in, kindScaled, 4), got, wantBig)
		}
	}
	// Scale-0 DECIMAL(19,0) > MaxInt64 via float64 must also return *big.Int instead of overflowing int64
	if got, ok := convertValue(float64(1e19), kindScaled, 0).(*big.Int); !ok || got.Sign() <= 0 {
		t.Fatalf("float64 DECIMAL(19,0) >MaxInt64: got %T %v", convertValue(float64(1e19), kindScaled, 0), got)
	}
	// Non-finite float64 must not panic and must not turn into nil
	if convertValue(math.NaN(), kindScaled, 4) == nil {
		t.Fatal("NaN must not silently become nil")
	}
	if convertValue(math.Inf(1), kindScaled, 4) == nil {
		t.Fatal("+Inf must not silently become nil")
	}
}

func TestDecimalAppenderWideAndOverflow(t *testing.T) {
	db, err := sql.Open("duckdb", "")
	if err != nil {
		t.Fatal(err)
	}
	defer db.Close()
	if _, err := db.Exec("CREATE TABLE amounts (v DECIMAL(19,4))"); err != nil {
		t.Fatal(err)
	}
	conn, err := db.Conn(context.Background())
	if err != nil {
		t.Fatal(err)
	}
	defer conn.Close()
	ti, err := appenderType("DECIMAL(19,4)")
	if err != nil {
		t.Fatal(err)
	}
	err = conn.Raw(func(dc any) error {
		app, err := duckdb.NewQueryAppender(dc.(driver.Conn), "INSERT INTO amounts SELECT c0 FROM appended_data", "", []duckdb.TypeInfo{ti}, []string{"c0"})
		if err != nil {
			return err
		}
		for _, in := range []any{"950000000000000.0000", float64(950000000000000.0), int64(950000000000000), "-1.2350"} {
			if err := app.AppendRow(convertValue(in, kindScaled, 4)); err != nil {
				app.Close()
				return err
			}
		}
		return app.Close()
	})
	if err != nil {
		t.Fatalf("append wide DECIMAL(19,4): %v", err)
	}
	rows, err := db.Query("SELECT CAST(v AS VARCHAR) FROM amounts")
	if err != nil {
		t.Fatal(err)
	}
	defer rows.Close()
	want := []string{"950000000000000.0000", "950000000000000.0000", "950000000000000.0000", "-1.2350"}
	var got []string
	for rows.Next() {
		var s string
		if err := rows.Scan(&s); err != nil {
			t.Fatal(err)
		}
		got = append(got, s)
	}
	if len(got) != len(want) {
		t.Fatalf("got %v, want %v", got, want)
	}
	for i := range want {
		if got[i] != want[i] {
			t.Fatalf("row %d: got %q, want %q", i, got[i], want[i])
		}
	}
}

func TestDecimalAppenderNarrowOverflow(t *testing.T) {
	db, err := sql.Open("duckdb", "")
	if err != nil {
		t.Fatal(err)
	}
	defer db.Close()
	// Overflowing a narrower DECIMAL(10,2) must return an error, never silently insert NULL
	if _, err := db.Exec("CREATE TABLE narrow (v DECIMAL(10,2))"); err != nil {
		t.Fatal(err)
	}
	conn, err := db.Conn(context.Background())
	if err != nil {
		t.Fatal(err)
	}
	defer conn.Close()
	narrowTi, err := appenderType("DECIMAL(10,2)")
	if err != nil {
		t.Fatal(err)
	}
	err = conn.Raw(func(dc any) error {
		app, err := duckdb.NewQueryAppender(dc.(driver.Conn), "INSERT INTO narrow SELECT c0 FROM appended_data", "", []duckdb.TypeInfo{narrowTi}, []string{"c0"})
		if err != nil {
			return err
		}
		if err := app.AppendRow(convertValue("95000000000000000.00", kindScaled, 2)); err != nil {
			app.Close()
			return err
		}
		return app.Close()
	})
	if err == nil {
		t.Fatal("expected error appending >int64 into DECIMAL(10,2), got nil")
	}
}

// a real Access file: the default Decimal field (18,0) came as float64 and 123456789012345678 was saved as ...680; a wide
// Decimal keeps its type, as the mdbtools reader and the other stacks give it
func TestODBCLongWholeDecimalsAreExact(t *testing.T) {
	skipShort(t)
	if !odbcInstalled() || !hasAsset(sqliteExtensionAsset) {
		t.Skip("no Access ODBC driver or no embedded sqlite extension on this machine")
	}
	data, err := os.ReadFile(typesMDB)
	if err != nil {
		t.Fatal(err)
	}
	path := filepath.Join(t.TempDir(), "decimals.mdb")
	if err := os.WriteFile(path, data, 0o600); err != nil {
		t.Fatal(err)
	}
	src, err := sql.Open("odbc", "Driver={"+AccessODBCDriver+"};Dbq="+path+";ReadOnly=0;ExtendedAnsiSQL=1;")
	if err != nil {
		t.Fatal(err)
	}
	for _, q := range []string{"CREATE TABLE [Num] (id LONG, d18 DECIMAL(18,0), d286 DECIMAL(28,6))",
		"INSERT INTO [Num] VALUES (1, 123456789012345678, 1.5)", "INSERT INTO [Num] VALUES (2, -7, NULL)", "INSERT INTO [Num] (id) VALUES (3)"} {
		if _, err := src.Exec(q); err != nil {
			t.Fatal(q, err)
		}
	}
	src.Close()
	t.Setenv("MDB2SQL_ACCESS_READER", "odbc")
	m := NewDBManager()
	defer m.Close()
	if err := m.Connect(path); err != nil {
		t.Fatal(err)
	}
	got := queryText(t, m, `SELECT CAST(d18 AS VARCHAR), CAST(d286 AS VARCHAR), typeof(d286) FROM "Num" ORDER BY id`)
	want := [][]string{{"123456789012345678", "1.500000", "DECIMAL(28,6)"}, {"-7", "NULL", "DECIMAL(28,6)"}, {"NULL", "NULL", "DECIMAL(28,6)"}}
	if !reflect.DeepEqual(got, want) {
		t.Fatalf("got %q, want %q", got, want)
	}
}
