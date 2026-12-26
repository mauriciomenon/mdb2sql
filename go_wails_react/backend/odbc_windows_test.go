//go:build windows

package backend

import "testing"

func TestParseScaledDecimalAndConvertValue(t *testing.T) {
	if got, ok := parseScaledDecimal("123456789012345.6789", 4); !ok || got != 1234567890123456789 {
		t.Fatalf("got (%d, %v), want (1234567890123456789, true)", got, ok)
	}
	if got, ok := parseScaledDecimal("1.235", 2); !ok || got != 124 {
		t.Fatalf("rounding got (%d, %v), want (124, true)", got, ok)
	}
	if got, ok := parseScaledDecimal(".5", 0); !ok || got != 1 {
		t.Fatalf(".5 scale 0 got (%d, %v), want (1, true)", got, ok)
	}
	for _, bad := range []string{"", ".", "-", "+"} {
		if _, ok := parseScaledDecimal(bad, 2); ok {
			t.Fatalf("expected %q to be rejected", bad)
		}
	}
	if _, ok := parseScaledDecimal("1.23", -1); ok {
		t.Fatal("negative scale must be rejected")
	}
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
}
