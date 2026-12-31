// Filename:    massive_test.go
// Description: CCC Grouped Lexing & Parsing Corpus — Go (ccc_go)
// LICENSE:     GPLv3

package ccccorpus

import (
	"fmt"
	"strings"
)

type LexerStats struct {
	Tokens  int
	Symbols int
}

type PassRunner interface {
	Run(input string) error
}

func (s *LexerStats) Summary(prefix string) string {
	return fmt.Sprintf("%s: %d tokens / %d syms", strings.TrimSpace(prefix), s.Tokens, s.Symbols)
}

func FoldSum(a int, b int, c int) int {
	return a + b + c
}
