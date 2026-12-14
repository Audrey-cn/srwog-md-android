package emitter

import (
	"bytes"
	"os"
	"path/filepath"
	"strings"
	"testing"

	"ps4-recomp/pkg/target"
)

// The ELF mode must emit the section directive the Android linker script keeps, not the Mach-O
// "segment,section" spelling.
func TestGuestSectionELF(t *testing.T) {
	e := &AsmEmitter{Target: target.AndroidARM64}
	if got := e.guestSection(); got != `.section .recomp_guest,"ax",@progbits` {
		t.Fatalf("ELF guest section = %q", got)
	}

	e = &AsmEmitter{Target: target.DarwinARM64}
	if got := e.guestSection(); got != guestTextSection {
		t.Fatalf("Mach-O guest section = %q", got)
	}
}

// ELF shim stubs use the C symbol name (no leading underscore) and :lo12: page relocations.
func TestShimStubELF(t *testing.T) {
	var buf bytes.Buffer
	writeShimStubFor(&buf, target.AndroidARM64, "fn_0x1234", "shim_sceVideoOutSubmitFlip", 0x1234)
	got := buf.String()
	for _, want := range []string{
		".globl fn_0x1234\n.hidden fn_0x1234\nfn_0x1234:", "adrp x0, shim_sceVideoOutSubmitFlip",
		"add  x0, x0, :lo12:shim_sceVideoOutSubmitFlip",
		"b    recomp_call_shim",
	} {
		if !strings.Contains(got, want) {
			t.Errorf("ELF shim stub lacks %q:\n%s", want, got)
		}
	}
	for _, bad := range []string{"_fn_0x", "_shim_", "@PAGE", "@PAGEOFF"} {
		if strings.Contains(got, bad) {
			t.Errorf("ELF shim stub contains Mach-O token %q:\n%s", bad, got)
		}
	}
}

// The default (Mach-O) stub must keep the original spelling, so existing macOS builds are
// byte-for-byte unchanged.
func TestShimStubMachO(t *testing.T) {
	var buf bytes.Buffer
	writeShimStub(&buf, "_fn_0x1234", "shim_foo", 0x1234)
	got := buf.String()
	for _, want := range []string{
		".globl _fn_0x1234\n_fn_0x1234:",
		"adrp x0, _shim_foo@PAGE",
		"add  x0, x0, _shim_foo@PAGEOFF",
		"b    _recomp_call_shim",
	} {
		if !strings.Contains(got, want) {
			t.Errorf("Mach-O shim stub lacks %q:\n%s", want, got)
		}
	}
}

// The resume table is an ordinary C array in ELF: no underscore, and a read-only section rather
// than Mach-O's __DATA,__const.
func TestResumeTableELF(t *testing.T) {
	var buf bytes.Buffer
	writeResumeTable(&buf, 3, []resumePoint{{guest: 0x1000, fn: 0x2000}}, target.AndroidARM64)
	got := buf.String()
	for _, want := range []string{
		`.section .data.rel.ro,"aw",@progbits`,
		".globl recomp_resume_chunk_3",
		".hidden recomp_resume_chunk_3",
		"recomp_resume_chunk_3:",
		"L_fn_0x2000_loc_0x1000",
	} {
		if !strings.Contains(got, want) {
			t.Errorf("ELF resume table lacks %q:\n%s", want, got)
		}
	}
	if strings.Contains(got, "_recomp_resume_chunk") || strings.Contains(got, "__DATA") {
		t.Errorf("ELF resume table contains Mach-O spelling:\n%s", got)
	}
}

// The trampoline is rewritten into GNU/ELF syntax, and the rewrite rejects leftover Mach-O
// constructs.
func TestTrampolineELF(t *testing.T) {
	asm, err := trampolineAsmFor(target.AndroidARM64)
	if err != nil {
		t.Fatalf("trampolineAsmFor(android): %v", err)
	}
	for _, want := range []string{
		`.section .recomp_guest,"ax",@progbits`,
		".globl recomp_enter_guest",
		"recomp_enter_guest:",
		"adrp x16, g_dispatch_l1",
		"add  x16, x16, :lo12:g_dispatch_l1",
		".globl recomp_call_shim",
		".section .bss\n.p2align 6\n.globl recomp_split_lock",
		".space 64",
	} {
		if !strings.Contains(asm, want) {
			t.Errorf("ELF trampoline lacks %q", want)
		}
	}
	for _, bad := range []string{"@PAGE", "@PAGEOFF", "__TEXT,__recomp_guest", ".zerofill __DATA", "_recomp_enter_guest", "_g_dispatch_l1"} {
		if strings.Contains(asm, bad) {
			t.Errorf("ELF trampoline contains Mach-O token %q", bad)
		}
	}

	// The Mach-O trampoline is untouched.
	darwin, err := trampolineAsmFor(target.DarwinARM64)
	if err != nil {
		t.Fatalf("trampolineAsmFor(darwin): %v", err)
	}
	if darwin != trampolineAsm {
		t.Fatal("Darwin trampoline was rewritten")
	}
	if !strings.Contains(darwin, ".section __TEXT,__recomp_guest,regular,pure_instructions") {
		t.Fatal("Darwin trampoline lost its section directive")
	}
}

// EmitTrampoline writes the ELF text when the emitter target is Android; EmitLinkerScript
// writes a script that KEEPs the guest section and exposes its bounds.
func TestEmitELFArtifacts(t *testing.T) {
	dir := t.TempDir()
	e := &AsmEmitter{Target: target.AndroidARM64}

	tramp := filepath.Join(dir, "trampoline_arm64.s")
	if err := e.EmitTrampoline(tramp); err != nil {
		t.Fatalf("EmitTrampoline: %v", err)
	}
	data, err := os.ReadFile(tramp)
	if err != nil {
		t.Fatal(err)
	}
	if !strings.Contains(string(data), `.section .recomp_guest,"ax",@progbits`) {
		t.Fatalf("emitted trampoline is not ELF:\n%.200s", data)
	}

	link := filepath.Join(dir, "recomp_guest.ld")
	if err := e.EmitLinkerScript(link); err != nil {
		t.Fatalf("EmitLinkerScript: %v", err)
	}
	script, err := os.ReadFile(link)
	if err != nil {
		t.Fatal(err)
	}
	for _, want := range []string{
		"PROVIDE_HIDDEN(__recomp_guest_start = .);",
		"KEEP(*(.recomp_guest))",
		"PROVIDE_HIDDEN(__recomp_guest_end = .);",
		"INSERT AFTER .text;",
	} {
		if !strings.Contains(string(script), want) {
			t.Errorf("linker script lacks %q:\n%s", want, script)
		}
	}

	// A Mach-O emitter refuses to write an ELF linker script.
	if _, err := (&AsmEmitter{}).LinkerScript(); err == nil {
		t.Fatal("LinkerScript accepted a Mach-O target")
	}
}
