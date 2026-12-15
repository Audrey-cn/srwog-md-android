package emitter

import (
	"fmt"
	"regexp"
	"strings"

	"ps4-recomp/pkg/target"
)

// The ELF spelling of the split-lock word. The Mach-O trampoline ends with a .zerofill line,
// which GNU as does not understand; ELF reserves the same 64-byte cache-line-aligned object in
// .bss instead.
const elfSplitLock = `.section .bss
.p2align 6
.globl recomp_split_lock
.type recomp_split_lock, %object
.size recomp_split_lock, 64
recomp_split_lock:
.space 64`

var (
	pageOffRe = regexp.MustCompile(`([^\s,]+)@PAGEOFF`)
	pageRe    = regexp.MustCompile(`([^\s,]+)@PAGE`)
	globalRe  = regexp.MustCompile(`(?m)^\.globl ([^\s]+)$`)
)

// trampolineAsmFor returns the ARM64 bridge for the target ABI. The Mach-O text is the
// original constant; the ELF text is derived from it mechanically and then checked, so the
// two bridges cannot drift apart instruction by instruction.
func trampolineAsmFor(abi target.ABI) (string, error) {
	if !abi.IsELF() {
		return trampolineAsm, nil
	}
	return elfishTrampoline(trampolineAsm)
}

// elfishTrampoline rewrites the Mach-O trampoline into GNU/ELF assembler syntax:
//   - the guest section becomes .recomp_guest with SHF_ALLOC|SHF_EXECINSTR ("ax"),@progbits;
//   - adrp/add relocations use :lo12: instead of @PAGE/@PAGEOFF;
//   - C symbols lose the Mach-O leading underscore;
//   - the .zerofill object becomes a .bss object.
//
// It fails when a Mach-O-only construct is left behind, so a later edit of the trampoline
// cannot silently produce an unassemblable ELF file.
func elfishTrampoline(src string) (string, error) {
	s := strings.ReplaceAll(src,
		".section __TEXT,__recomp_guest,regular,pure_instructions",
		`.section .recomp_guest,"ax",@progbits`)
	s = strings.ReplaceAll(s,
		".zerofill __DATA,__bss,_recomp_split_lock,64,6",
		elfSplitLock)

	// @PAGEOFF first: its text starts with the @PAGE token.
	s = pageOffRe.ReplaceAllString(s, ":lo12:$1")
	s = pageRe.ReplaceAllString(s, "$1")

	s = strings.ReplaceAll(s, "_g_dispatch_l1", "g_dispatch_l1")
	s = strings.ReplaceAll(s, "_recomp_", "recomp_")

	// A shared library can only use adrp/add on a local (non-preemptible) definition. Every
	// global in this file is internal to libmain.so, so mark them hidden.
	s = globalRe.ReplaceAllString(s, "$0\n.hidden $1")

	leftover := []string{"@PAGE", "@PAGEOFF", "__TEXT,__recomp_guest", ".zerofill __DATA"}
	for _, token := range leftover {
		if strings.Contains(s, token) {
			return "", fmt.Errorf("ELF trampoline still contains Mach-O construct %q", token)
		}
	}
	return s, nil
}
