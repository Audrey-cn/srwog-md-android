// Package target describes the object-file ABI the generated ARM64 assembly is written for.
//
// The recompiler emits assembly source, so the ABI choice is visible in four places:
// the assembler section directives, the symbol names (Mach-O prefixes C symbols with an
// underscore, ELF does not), the page relocation syntax (@PAGE/@PAGEOFF versus :lo12:),
// and the linker script that keeps the guest section.
package target

import (
	"fmt"
	"strings"
)

// ABI is an object-file ABI for AArch64.
type ABI uint8

const (
	// DarwinARM64 is Apple Mach-O on Apple Silicon. The zero value keeps every existing
	// caller on the original macOS behaviour.
	DarwinARM64 ABI = iota
	// AndroidARM64 is ELF for aarch64-linux-android (Android NDK, API 26+).
	AndroidARM64
)

func (a ABI) String() string {
	switch a {
	case DarwinARM64:
		return "darwin"
	case AndroidARM64:
		return "android"
	default:
		return fmt.Sprintf("target(%d)", uint8(a))
	}
}

// IsELF reports whether a uses ELF object files and assembler syntax.
func (a ABI) IsELF() bool { return a == AndroidARM64 }

// ParseABI resolves the CLI spelling of a target. "macos", "darwin" and "macho" select the
// original Mach-O mode; "android", "elf" and "aarch64-linux-android" select Android ELF.
func ParseABI(s string) (ABI, error) {
	switch strings.ToLower(strings.TrimSpace(s)) {
	case "", "macos", "darwin", "macho", "mach-o":
		return DarwinARM64, nil
	case "android", "android-arm64", "elf", "linux", "aarch64-linux-android":
		return AndroidARM64, nil
	}
	return DarwinARM64, fmt.Errorf("unknown target %q (want darwin or android)", s)
}

// Symbol maps a C identifier to the assembler name of that global symbol. Mach-O prefixes
// every C symbol with an underscore; ELF uses the C name as written.
func (a ABI) Symbol(name string) string {
	if name == "" {
		return ""
	}
	if a.IsELF() {
		return name
	}
	return "_" + name
}

// FunctionSymbol is the assembler name of the recompiled function at addr.
func (a ABI) FunctionSymbol(addr uint64) string {
	return a.Symbol(fmt.Sprintf("fn_0x%x", addr))
}

// GuestSection is the full assembler directive that opens the guest code section. Every
// instruction that runs with the guest registers pinned in host registers lives here, so the
// signal handler can tell guest code from host code by PC.
func (a ABI) GuestSection() string {
	if a.IsELF() {
		return `.section .recomp_guest,"ax",@progbits`
	}
	return ".section __TEXT,__recomp_guest,regular,pure_instructions"
}

// GuestSectionName is the section name without assembler decoration.
func (a ABI) GuestSectionName() string {
	if a.IsELF() {
		return ".recomp_guest"
	}
	return "__TEXT,__recomp_guest"
}

// ConstSection opens a section for linker-visible constant arrays. On ELF these arrays contain
// absolute addresses (the resume points' host code), which a shared library can only relocate
// in writable data; .data.rel.ro is writable at load and made read-only afterwards (RELRO).
func (a ABI) ConstSection() string {
	if a.IsELF() {
		return `.section .data.rel.ro,"aw",@progbits`
	}
	return ".section __DATA,__const"
}

// PageBase returns the operand of an adrp that loads the page address of a symbol.
func (a ABI) PageBase(symbol string) string {
	if a.IsELF() {
		return symbol
	}
	return symbol + "@PAGE"
}

// PageOffset returns the operand of the add that completes an adrp into a full symbol address.
func (a ABI) PageOffset(symbol string) string {
	if a.IsELF() {
		return ":lo12:" + symbol
	}
	return symbol + "@PAGEOFF"
}
