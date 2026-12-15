package target

import "testing"

func TestParseABI(t *testing.T) {
	cases := []struct {
		in   string
		want ABI
	}{
		{"", DarwinARM64},
		{"darwin", DarwinARM64},
		{"macOS", DarwinARM64},
		{"macho", DarwinARM64},
		{"android", AndroidARM64},
		{"aarch64-linux-android", AndroidARM64},
		{"elf", AndroidARM64},
	}
	for _, c := range cases {
		got, err := ParseABI(c.in)
		if err != nil {
			t.Errorf("ParseABI(%q): %v", c.in, err)
			continue
		}
		if got != c.want {
			t.Errorf("ParseABI(%q) = %s, want %s", c.in, got, c.want)
		}
	}
	if _, err := ParseABI("windows"); err == nil {
		t.Fatal("ParseABI accepted an unknown target")
	}
}

func TestSymbolAndRelocations(t *testing.T) {
	if got := DarwinARM64.Symbol("fn_0x10"); got != "_fn_0x10" {
		t.Fatalf("Darwin Symbol = %q", got)
	}
	if got := AndroidARM64.Symbol("fn_0x10"); got != "fn_0x10" {
		t.Fatalf("Android Symbol = %q", got)
	}
	if got := DarwinARM64.PageOffset("_x"); got != "_x@PAGEOFF" {
		t.Fatalf("Darwin PageOffset = %q", got)
	}
	if got := AndroidARM64.PageOffset("x"); got != ":lo12:x" {
		t.Fatalf("Android PageOffset = %q", got)
	}
	if DarwinARM64.GuestSectionName() != "__TEXT,__recomp_guest" {
		t.Fatalf("Darwin section = %q", DarwinARM64.GuestSectionName())
	}
	if AndroidARM64.GuestSectionName() != ".recomp_guest" {
		t.Fatalf("Android section = %q", AndroidARM64.GuestSectionName())
	}
}
