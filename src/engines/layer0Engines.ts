import { OMNI_APPLETS } from '../data/omnivaultData';
import type { AppletSpec } from '../data/omnivaultData';

/* =========================================================================
 * 1. Binary Search over .rodata Applet Registry (omni_cli.c)
 * ========================================================================= */

export function binarySearchApplet(name: string): { applet: AppletSpec | null; steps: number } {
  let lo = 0;
  let hi = OMNI_APPLETS.length;
  let steps = 0;

  while (lo < hi) {
    steps++;
    const mid = lo + Math.floor((hi - lo) / 2);
    const cur = OMNI_APPLETS[mid];
    if (name === cur.name) {
      return { applet: cur, steps };
    }
    if (name < cur.name) {
      hi = mid;
    } else {
      lo = mid + 1;
    }
  }
  return { applet: null, steps };
}

/* =========================================================================
 * 2. Zero-Heap Chain Slicer (omni_parse_chain: `::` SEQ and `++` AND)
 * ========================================================================= */

export type ChainOp = 'END' | 'SEQ' | 'AND';

export interface ChainSegment {
  tokens: string[];
  appletName: string;
  args: string[];
  nextOp: ChainOp;
}

export function tokenizeCommandLine(input: string): string[] {
  const tokens: string[] = [];
  let current = '';
  let quote: '"' | "'" | null = null;

  for (let i = 0; i < input.length; i++) {
    const ch = input[i];
    if (quote) {
      if (ch === quote) {
        quote = null;
      } else if (ch === '\\' && quote === '"' && i + 1 < input.length) {
        current += input[++i];
      } else {
        current += ch;
      }
    } else if (ch === '"' || ch === "'") {
      quote = ch;
    } else if (/\s/.test(ch)) {
      if (current.length > 0) {
        tokens.push(current);
        current = '';
      }
    } else {
      current += ch;
    }
  }
  if (current.length > 0) tokens.push(current);
  return tokens;
}

export function parseCommandChain(input: string): ChainSegment[] {
  const tokens = tokenizeCommandLine(input);
  const segments: ChainSegment[] = [];
  let slice: string[] = [];

  for (let i = 0; i <= tokens.length; i++) {
    const tok = tokens[i];
    const isEnd = i === tokens.length;
    const op: ChainOp = tok === '::' ? 'SEQ' : tok === '++' ? 'AND' : 'END';

    if (isEnd || op !== 'END') {
      if (slice.length > 0) {
        const cleaned = slice[0] === 'omnivault' || slice[0] === 'omni' ? slice.slice(1) : slice;
        if (cleaned.length > 0) {
          segments.push({
            tokens: cleaned,
            appletName: cleaned[0],
            args: cleaned.slice(1),
            nextOp: op,
          });
        } else {
          segments.push({
            tokens: ['omnivault'],
            appletName: 'omnivault',
            args: [],
            nextOp: op,
          });
        }
      }
      slice = [];
    } else {
      slice.push(tok);
    }
  }

  return segments;
}

/* =========================================================================
 * 3. Layer 0 Gen 2: Lexer + Pratt Expression Evaluator (utility_lexer + utility_expr)
 * ========================================================================= */

export interface ExprToken {
  kind: 'NUMBER' | 'OP' | 'LPAREN' | 'RPAREN' | 'EOF';
  lexeme: string;
  pos: number;
  value?: number;
}

export interface ExprNode {
  kind: 'literal' | 'unary' | 'binary';
  op?: string;
  value?: number;
  operand?: ExprNode;
  left?: ExprNode;
  right?: ExprNode;
}

export interface ExprEvalResult {
  ok: boolean;
  value?: number;
  hex?: string;
  binary?: string;
  tokens: ExprToken[];
  ast?: ExprNode;
  error?: string;
}

const TWO_CHAR_OPS = new Set(['**', '<<', '>>', '<=', '>=', '==', '!=', '&&', '||']);
const ONE_CHAR_OPS = new Set(['+', '-', '*', '/', '%', '&', '|', '^', '~', '!', '<', '>']);

export function tokenizeExpression(source: string): { tokens: ExprToken[]; error?: string } {
  const tokens: ExprToken[] = [];
  let i = 0;

  while (i < source.length) {
    const ch = source[i];
    if (/\s/.test(ch)) {
      i++;
      continue;
    }
    if (ch === '(') {
      tokens.push({ kind: 'LPAREN', lexeme: '(', pos: i++ });
      continue;
    }
    if (ch === ')') {
      tokens.push({ kind: 'RPAREN', lexeme: ')', pos: i++ });
      continue;
    }

    if (/[0-9]/.test(ch)) {
      const start = i;
      if (ch === '0' && (source[i + 1] === 'x' || source[i + 1] === 'X')) {
        i += 2;
        while (i < source.length && /[0-9a-fA-F_]/.test(source[i])) i++;
        const raw = source.slice(start, i).replace(/_/g, '');
        const val = parseInt(raw, 16);
        if (Number.isNaN(val)) return { tokens, error: `Invalid hex literal at offset ${start}` };
        tokens.push({ kind: 'NUMBER', lexeme: raw, pos: start, value: val });
        continue;
      }
      if (ch === '0' && (source[i + 1] === 'b' || source[i + 1] === 'B')) {
        i += 2;
        while (i < source.length && /[01_]/.test(source[i])) i++;
        const raw = source.slice(start, i).replace(/_/g, '');
        const val = parseInt(raw.slice(2), 2);
        if (Number.isNaN(val)) return { tokens, error: `Invalid binary literal at offset ${start}` };
        tokens.push({ kind: 'NUMBER', lexeme: raw, pos: start, value: val });
        continue;
      }
      while (i < source.length && /[0-9.]/.test(source[i])) i++;
      const raw = source.slice(start, i);
      const val = Number(raw);
      if (Number.isNaN(val)) return { tokens, error: `Invalid numeric literal '${raw}' at offset ${start}` };
      tokens.push({ kind: 'NUMBER', lexeme: raw, pos: start, value: val });
      continue;
    }

    const pair = source.slice(i, i + 2);
    if (TWO_CHAR_OPS.has(pair)) {
      tokens.push({ kind: 'OP', lexeme: pair, pos: i });
      i += 2;
      continue;
    }
    if (ONE_CHAR_OPS.has(ch)) {
      tokens.push({ kind: 'OP', lexeme: ch, pos: i });
      i += 1;
      continue;
    }

    return { tokens, error: `Unexpected character '${ch}' at offset ${i}` };
  }

  tokens.push({ kind: 'EOF', lexeme: '', pos: i });
  return { tokens };
}

function infixPrecedence(op: string): [number, number] | null {
  switch (op) {
    case '||': return [1, 2];
    case '&&': return [3, 4];
    case '|': return [5, 6];
    case '^': return [7, 8];
    case '&': return [9, 10];
    case '==':
    case '!=': return [11, 12];
    case '<':
    case '<=':
    case '>':
    case '>=': return [13, 14];
    case '<<':
    case '>>': return [15, 16];
    case '+':
    case '-': return [17, 18];
    case '*':
    case '/':
    case '%': return [19, 20];
    case '**': return [22, 21]; // Right-associative
    default: return null;
  }
}

export function evaluatePrattExpression(source: string): ExprEvalResult {
  const { tokens, error } = tokenizeExpression(source);
  if (error) return { ok: false, tokens, error };

  let cursor = 0;
  const peek = () => tokens[cursor];
  const consume = () => tokens[cursor++];

  function parseExpr(minBp: number): ExprNode {
    const tok = consume();
    let lhs: ExprNode;

    if (tok.kind === 'NUMBER') {
      lhs = { kind: 'literal', value: tok.value ?? 0 };
    } else if (tok.kind === 'OP' && (tok.lexeme === '+' || tok.lexeme === '-' || tok.lexeme === '~' || tok.lexeme === '!')) {
      const rhs = parseExpr(23);
      lhs = { kind: 'unary', op: tok.lexeme, operand: rhs };
    } else if (tok.kind === 'LPAREN') {
      lhs = parseExpr(0);
      if (peek().kind !== 'RPAREN') {
        throw new Error(`Expected ')' at offset ${peek().pos}`);
      }
      consume();
    } else {
      throw new Error(`Unexpected token '${tok.lexeme || 'EOF'}' at offset ${tok.pos}`);
    }

    while (true) {
      const next = peek();
      if (next.kind !== 'OP') break;
      const prec = infixPrecedence(next.lexeme);
      if (!prec) break;
      const [lBp, rBp] = prec;
      if (lBp < minBp) break;
      consume();
      const rhs = parseExpr(rBp);
      lhs = { kind: 'binary', op: next.lexeme, left: lhs, right: rhs };
    }

    return lhs;
  }

  function evalNode(node: ExprNode): number {
    if (node.kind === 'literal') return node.value ?? 0;
    if (node.kind === 'unary') {
      const v = evalNode(node.operand!);
      switch (node.op) {
        case '+': return +v;
        case '-': return -v;
        case '~': return ~(v | 0);
        case '!': return v === 0 ? 1 : 0;
        default: throw new Error(`Unknown unary op ${node.op}`);
      }
    }
    const l = evalNode(node.left!);
    const r = evalNode(node.right!);
    switch (node.op) {
      case '+': return l + r;
      case '-': return l - r;
      case '*': return l * r;
      case '/':
        if (r === 0) throw new Error('Division by zero');
        return l / r;
      case '%':
        if (r === 0) throw new Error('Modulo by zero');
        return l % r;
      case '**': return Math.pow(l, r);
      case '<<': return (l | 0) << (r | 0);
      case '>>': return (l | 0) >> (r | 0);
      case '&': return (l | 0) & (r | 0);
      case '|': return (l | 0) | (r | 0);
      case '^': return (l | 0) ^ (r | 0);
      case '==': return l === r ? 1 : 0;
      case '!=': return l !== r ? 1 : 0;
      case '<': return l < r ? 1 : 0;
      case '<=': return l <= r ? 1 : 0;
      case '>': return l > r ? 1 : 0;
      case '>=': return l >= r ? 1 : 0;
      case '&&': return l !== 0 && r !== 0 ? 1 : 0;
      case '||': return l !== 0 || r !== 0 ? 1 : 0;
      default: throw new Error(`Unknown operator ${node.op}`);
    }
  }

  try {
    const ast = parseExpr(0);
    if (peek().kind !== 'EOF') {
      return { ok: false, tokens, error: `Trailing token '${peek().lexeme}' at offset ${peek().pos}` };
    }
    const value = evalNode(ast);
    const isInt = Number.isInteger(value) && Number.isSafeInteger(value);
    return {
      ok: true,
      value,
      hex: isInt ? '0x' + (value >>> 0).toString(16).toUpperCase() : undefined,
      binary: isInt ? '0b' + (value >>> 0).toString(2) : undefined,
      tokens,
      ast,
    };
  } catch (err) {
    return {
      ok: false,
      tokens,
      error: err instanceof Error ? err.message : String(err),
    };
  }
}

export function formatAst(node: ExprNode, indent = 0): string {
  const pad = '  '.repeat(indent);
  if (node.kind === 'literal') return `${pad}Literal(${node.value})`;
  if (node.kind === 'unary') {
    return `${pad}Unary(${node.op})\n${formatAst(node.operand!, indent + 1)}`;
  }
  return `${pad}Binary(${node.op})\n${formatAst(node.left!, indent + 1)}\n${formatAst(node.right!, indent + 1)}`;
}

/* =========================================================================
 * 4. Layer 0 Gen 2: Bounded Myers Line Diff (utility_diff)
 * ========================================================================= */

export interface DiffLine {
  type: 'equal' | 'insert' | 'delete';
  oldLine: number | null;
  newLine: number | null;
  text: string;
}

export interface MyersDiffResult {
  lines: DiffLine[];
  additions: number;
  deletions: number;
  unchanged: number;
  editDistance: number;
  unified: string;
}

export function computeMyersDiff(oldText: string, newText: string): MyersDiffResult {
  const a = oldText.length === 0 ? [] : oldText.split('\n');
  const b = newText.length === 0 ? [] : newText.split('\n');
  const n = a.length;
  const m = b.length;
  const max = n + m;
  const offset = max;

  const v = new Int32Array(2 * max + 1);
  const trace: Int32Array[] = [];

  let foundD = max;
  outer: for (let d = 0; d <= max; d++) {
    trace.push(v.slice());
    for (let k = -d; k <= d; k += 2) {
      let x: number;
      if (k === -d || (k !== d && v[offset + k - 1] < v[offset + k + 1])) {
        x = v[offset + k + 1];
      } else {
        x = v[offset + k - 1] + 1;
      }
      let y = x - k;
      while (x < n && y < m && a[x] === b[y]) {
        x++;
        y++;
      }
      v[offset + k] = x;
      if (x >= n && y >= m) {
        foundD = d;
        break outer;
      }
    }
  }

  // Backtrack edit script
  const reversed: DiffLine[] = [];
  let x = n;
  let y = m;

  for (let d = foundD; d >= 0; d--) {
    const vPrev = trace[d];
    const k = x - y;
    let prevK: number;
    if (k === -d || (k !== d && vPrev[offset + k - 1] < vPrev[offset + k + 1])) {
      prevK = k + 1;
    } else {
      prevK = k - 1;
    }
    const prevX = vPrev[offset + prevK];
    const prevY = prevX - prevK;

    while (x > prevX && y > prevY) {
      reversed.push({ type: 'equal', oldLine: x, newLine: y, text: a[x - 1] });
      x--;
      y--;
    }

    if (d > 0) {
      if (x === prevX) {
        reversed.push({ type: 'insert', oldLine: null, newLine: y, text: b[y - 1] });
        y--;
      } else {
        reversed.push({ type: 'delete', oldLine: x, newLine: null, text: a[x - 1] });
        x--;
      }
    }
  }

  const lines = reversed.reverse();
  let additions = 0;
  let deletions = 0;
  let unchanged = 0;

  for (const line of lines) {
    if (line.type === 'insert') additions++;
    else if (line.type === 'delete') deletions++;
    else unchanged++;
  }

  const unifiedLines = [
    '--- a/buffer.orig',
    '+++ b/buffer.next',
    `@@ -1,${n} +1,${m} @@`,
    ...lines.map((l) => (l.type === 'insert' ? `+${l.text}` : l.type === 'delete' ? `-${l.text}` : ` ${l.text}`)),
  ];

  return {
    lines,
    additions,
    deletions,
    unchanged,
    editDistance: foundD,
    unified: unifiedLines.join('\n'),
  };
}

/* =========================================================================
 * 5. Layer 0 Gen 2: Regex Matcher (utility_regex)
 * ========================================================================= */

export interface RegexMatchHit {
  line: number;
  column: number;
  match: string;
  groups: string[];
  lineText: string;
}

export interface RegexRunResult {
  ok: boolean;
  hits: RegexMatchHit[];
  matchedLines: number;
  totalLines: number;
  replacedText?: string;
  error?: string;
}

export function runRegexSearch(
  pattern: string,
  text: string,
  options: { ignoreCase: boolean; replacement?: string }
): RegexRunResult {
  if (!pattern) {
    return { ok: true, hits: [], matchedLines: 0, totalLines: text.split('\n').length };
  }

  // Guard against obviously catastrophic nested quantifiers in JS engine
  if (/\([^)]*[+*][^)]*\)[+*]/.test(pattern)) {
    return {
      ok: false,
      hits: [],
      matchedLines: 0,
      totalLines: text.split('\n').length,
      error: 'Nested quantifier rejected by linear-time safety guard (use atomic/non-nested expression).',
    };
  }

  try {
    const flags = options.ignoreCase ? 'gi' : 'g';
    const re = new RegExp(pattern, flags);
    const lines = text.split('\n');
    const hits: RegexMatchHit[] = [];
    let matchedLines = 0;

    for (let idx = 0; idx < lines.length; idx++) {
      const lineText = lines[idx];
      re.lastIndex = 0;
      let lineMatched = false;
      let m: RegExpExecArray | null;
      let safety = 0;

      while ((m = re.exec(lineText)) !== null && safety < 200) {
        safety++;
        lineMatched = true;
        hits.push({
          line: idx + 1,
          column: m.index + 1,
          match: m[0],
          groups: m.slice(1).map((g) => g ?? ''),
          lineText,
        });
        if (m[0].length === 0) re.lastIndex++;
      }
      if (lineMatched) matchedLines++;
    }

    let replacedText: string | undefined;
    if (options.replacement !== undefined && options.replacement.length > 0) {
      replacedText = text.replace(new RegExp(pattern, flags), options.replacement);
    }

    return {
      ok: true,
      hits,
      matchedLines,
      totalLines: lines.length,
      replacedText,
    };
  } catch (err) {
    return {
      ok: false,
      hits: [],
      matchedLines: 0,
      totalLines: text.split('\n').length,
      error: err instanceof Error ? err.message : String(err),
    };
  }
}
