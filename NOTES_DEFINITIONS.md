# NOTES_DEFINITIONS: Readings of the CIAO and SQL-IDIA papers

This file is the reference record for days 1-6. It quotes the source papers verbatim (with section numbers) and records every interpretation made where the text leaves room. Interpretations are fixed here and are not changed later to improve a result.

Sources:

1. Donald Ray and Jay Ligatti, "Defining Code-injection Attacks", POPL 2012, pp. 179-190 (cited below as **RL12**).
2. Cagri Cetin, Dmitry Goldgof and Jay Ligatti, "SQL-Identifier Injection Attacks", CNS 2019 (cited as **CGL19**).
3. Kevin Dennis, Bianca Dehaan, Parisa Momeni, Gabriel Laverghetta and Jay Ligatti, "Large-Scale Analysis of GitHub and CVEs to Determine Prevalence of SQL Concatenations", SECRYPT 2024 (cited as **D24**).

---

## 1. Ray and Ligatti (2012), Sections 3-5

### 1.1 What counts as code and noncode

**Section 3.1 (Overview of Partitioning Technique):**

> "This paper considers noncode to be the closed values in a programming language. Values are valid but operationally irreducible terms (i.e., they are "fully evaluated" computations in a programming language, typically including standalone string and integer literals, pointers, objects, lists and tuples of other values, etc.). Values are closed when they contain no free variables; open values have free variables (e.g., a tuple value like (4,x) and standalone variables are open values)."

> "Injecting symbols that only form closed values into an output program therefore cannot be considered a CIAO—only irreducible, dynamically passive terms (i.e., "noncode") will have been introduced. CIAOs occur when untrusted inputs get used outside of closed values in output programs."

**Section 3.2, Definition 1:**

> "For all languages L with alphabet \u03a3_L (i.e., L \u2286 \u03a3_L*), an L-program is an element of L."

Auxiliary functions of Section 3.2:

> "`FV_L(p; l; h)` takes an L-program `p = \u03b3_1\u03b3_2...\u03b3_n`, a low symbol number `l \u2208 {1..n}`, and a high symbol number `h \u2208 {l..n}` and returns the set of variables that are free in the shortest term in `p` that contains all of the symbols `\u03b3_l..\u03b3_h`."

> "Predicate `Val_L(p; l; h)` is true iff the shortest term that contains the `l`th to `h`th symbols in L-program `p` is a value."

**Definition 2 (NCV = noncode value):**

> "For all languages L, predicate `NCV(p; l; h)` over `L \u00d7 {1..|p|} \u00d7 {l..|p|}` is true iff `FV(p; l; h) = \u2205` and `Val(p; l; h)`."

**Definition 3 (Code):**

> "For all L-programs `p = \u03b3_1\u03b3_2...\u03b3_n` and position numbers `i \u2208 {1..|p|}`, `Code(p; i)` is true iff for all low and high symbol-position numbers `l \u2208 {1..i}` and `h \u2208 {i..|p|}`, `\u00acNCV(p; l; h)`."

In words: a symbol is code if there is no span `l..h` containing it whose shortest containing term is a closed value.

### 1.2 SQL-diamond (SQL Diminished) language, Section 3.3

**Grammar (Figure 1):**

```
statement ::= CREATE TABLE ID ( id_type_list )
            | DELETE FROM ID w_option
            | DROP TABLE ID
            | INSERT INTO ID vals
            | SELECT s_list FROM ID w_option
id_type_list ::= ID type | id_type_list ; ID type
type ::= INT | CHAR ( INT_LITERAL ) | BOOL
       | FLOAT ( INT_LITERAL )
w_option ::= ε | WHERE expr
expr ::= expr op expr | NOT expr | ( expr )
       | expr IS NULL | ID | ID ( )
       | INT_LITERAL | STR_LITERAL | TRUE
       | FALSE | FLOAT_LITERAL | NULL
op ::= OR | AND | < | > | = | + | *
vals ::= VALUES ( e_list )
       | SELECT s_list FROM ID w_option
e_list ::= expr | e_list ; expr
s_list ::= ε | i_list
i_list ::= ID | i_list ; ID
```

Assumptions (Section 3.3):

> "Full SQL\u25ca programs are valid `statement` s."
> "Operators in SQL\u25ca have standard precedence and associativity."
> "A set of (administrator-defined and/or standard-library) parameterless functions exists, and SQL\u25ca expressions (i.e., `expr` s) can invoke these functions with the `ID()` syntax (where `ID` is an identifier, in this case a function name)."
> "Similarly, a set of (administrator-defined and/or standard) variables exists, and variable identifiers are valid SQL\u25ca expressions."
> "Comments in SQL\u25ca begin with `- -` and continue to the first newline."
> "String literals in SQL\u25ca have the same escape sequence as string literals in full SQL (i.e., a double apostrophe represents a single apostrophe). Also as in full SQL, apostrophe directions are irrelevant in SQL\u25ca, though we use directed apostrophes in this paper for clarity."

> "Values in SQL\u25ca are the last six terms listed in Figure 1 for category `expr` (i.e., from `INT_LITERAL` to `NULL`)."

So the six value forms are `INT_LITERAL`, `STR_LITERAL`, `TRUE`, `FALSE`, `FLOAT_LITERAL`, `NULL`. A value only counts as noncode when it is the whole expression (the shortest term containing the span is that value). The paper notes that an integer literal is code inside `CHAR(40)`.

**Definition 2 and 3 applied to SQL\u25ca (Section 3.3):**

> "Given that values in SQL\u25ca are exactly the last six terms listed as `expr` s in Figure 1, Definitions 2 and 3 imply that `Code(p; i)` holds iff, after parsing program `p`, `p_i` is not part of a nonterminal categorized as one of these six kinds of `expr` s. Noncode symbols are those in closed values; all others are code."

### 1.3 Whitespace, delimiters, comments

**Section 3.3, prose after Figure 1:**

> "This definition also works when partitioning whitespace and comment symbols: no symbol involved in whitespace or comments can possibly be within a value (all values in SQL\u25ca are single tokens), so whitespace and comment symbols are code."

**Footnote 2 (Section 3.3):**

> "It may also be reasonable to partition lexer-removed symbols (typically whitespace and comments) into code and noncode in other ways. For example, one might consider lexer-removed symbols code iff their existence affects the sequence of tokens in the output program."

*Interpretation (recorded once, never changed):* We follow the main text of Section 3.3: whitespace and comment symbols are code. Therefore any tainted whitespace or comment symbol in the output is a CIAO, and the mechanisms must not erase taints on whitespace/comment by ignoring them. This is the "other case" of the monitor: a tainted whitespace or comment character is flagged.

### 1.4 Injection tracking, Section 4.1

**Definitions 4-6:**

> **Definition 4.** "For all alphabets \u03a3, the tainted-symbol alphabet \u03a3' is: `{\u03b3' | \u03b3' \u2208 \u03a3 \u2228 (\u2203\u03b3_0 \u2208 \u03a3 : \u03b3' = \u03b3_0')}`."

> **Definition 5.** "For all alphabets \u03a3 and symbols \u03b3' \u2208 \u03a3', the predicate `tainted(\u03b3')` is true iff `\u03b3' \u2209 \u03a3`."

> **Definition 6.** "For all languages L with alphabet \u03a3, the tainted output language L' with alphabet \u03a3' is: `{\u03b3'_1...\u03b3'_n | \u2203\u03b3_1...\u03b3_n \u2208 L : \u2200i \u2208 {1..n} : (\u03b3_i = \u03b3'_i \u2228 \u03b3_i = \u03b3'_i)}`" (tainted and untainted versions of each symbol).

A taint-tracking application must satisfy (Section 4.1):

> "1. All symbols input to the application from untrusted sources are marked tainted.
> 2. Taints propagate through all operations that copy or output symbols.
> 3. Besides inputting symbols from untrusted sources and copying and outputting already tainted symbols, there are no other ways to introduce tainted symbols.
> 4. Taints are invisible to the application; they have no effect on its execution."

**Definition 7 (CIAO):**

> "A CIAO occurs exactly when a taint-tracking application outputs L'-program `p = \u03b3_1...\u03b3_n` such that `\u2203i \u2208 {1..n} : (tainted(\u03b3_i) \u2227 Code(p, i))`."

The paper also discusses the definition's edge cases: a non-CIAO injection `SELECT balance FROM acct WHERE password = TRUE` (closed Boolean value, type error but no CIAO); function values are passive values while function applications are code; alternate encodings (`exec(char(...))`) are detected because the calls are code; second-order injection is detected when the database is untrusted; copy-based tainting does not taint results of non-copy operations (`output(input()+1)` with input 1 outputs untainted 2).

### 1.5 The monitor, Section 5.3

The generic dynamic white-box mechanism (Section 5.3, bullets):

> "tainting all symbols input to an application A from untrusted sources,
> transparently tracking one taint bit per symbol,
> propagating taints through exactly A's copy and output operations (for copy-based CIAOs) or all data operations (for data-dependency-based CIAOs),
> intercepting A's output programs, and
> forbidding execution of output programs that contain at least one tainted symbol used outside a value (i.e., as code)."

**Theorem 13:** "Assuming a mechanism M performs these operations on an application that outputs programs in a language with decidable free-variable (FV) and value (Val) functions, it is decidable for M to precisely detect and prevent CIAOs."

**Definition 8 (CIntAO):** "A CIntAO occurs exactly when: 1. Application A, on trusted and untrusted input sequences T \u2208 \u03a3* and U \u2208 \u03a3*, outputs L-program p. 2. There exists another untrusted input sequence U' \u2208 \u03a3* such that: (a) On T and U', A outputs L-program p'. (b) The subsequence of code symbols in p is not equal to the subsequence of code symbols in p'."

**Algorithm 1 (Basic CIAO-Preventing Mechanism):** for each position `i` in the output, if `Output_i` is tainted, set `IsCiao = true`, then for every `low` from 1 to `i` and `high` from `i` to `|Output|`, if `FV(Output, low, high) = \u2205 and Val(Output, low, high)` reset `IsCiao = false`; if `IsCiao` throw `CiaoException`; otherwise `Execute(Output)`. Complexity stated by the paper: the three nested loops are O(n^3); with linear FV/Val, O(n^4); space O(n).

**Algorithm 2 (Optimized CIAO-Preventing Mechanism)**, for LR(k) grammars where every closed value matches some syntactic category: tokenize, then shift-reduce parse; on reducing by production `N ::= s_1 ... s_n` where `s_1...s_n` is a closed value: `N.isVal = true`, `clearTaints(s_1..s_n)` (clears taints on all terminals in the span except nested nonterminals whose `isVal` is already true), and clear tainted whitespace between consecutive tokens; on reducing by a non-value production: `N.isVal = false`, `N.children = s_1..s_n`. After the parse, if any tainted symbol remains in Output, throw `CiaoException`. Theorem 14: the let-in block of Algorithm 2 runs in O(n) time and space.

### 1.6 Every worked example of the paper, with the paper's verdict (Section 3.3, Figure 2)

Underlined (injected/tainted) symbols are those supplied by the attacker. For each example, the injected span is given in `[brackets]` in the output program.

| # | Output program (tainted span in brackets) | Paper's verdict | Paper's stated reason |
|---|-----------------------------------------------|-------------------|------------------------|
| 1 | `SELECT balance FROM acct WHERE password='`[`' OR 1=1 - -`]`'` | CIAO: **Yes** | "The injected OR, =, and - - (and spaces) are code, so a CIAO has occurred." |
| 2 | `SELECT balance FROM acct WHERE pin=`[`exit()`] | CIAO: **Yes** | "All the injected symbols are code, so a CIAO has occurred." |
| 3 | `...WHERE flag=1000`[`>GLOBAL`] | CIAO: **Yes** | "The injected > is code, so a CIAO has occurred." |
| 4 | `SELECT * FROM properties WHERE filename='`[`f`]`.`[`e`]`'` | CIAO: **No** | "No injected symbols are code, so a CIAO has not occurred." |
| 5 | `...pin=exit`[`()`] | CIAO: **Yes** | "All the injected symbols are code, so a CIAO has occurred." |
| 6 | `...pin=aaaa`[`()`] | CIAO: **Yes** | "Again, all the injected symbols are code, so a CIAO has occurred." |
| 7 | `SELECT * FROM t WHERE flag=`[`TRUE`] | CIAO: **No** | "No injected symbols are code, so a CIAO has not occurred." |
| 8 | `SELECT * FROM t WHERE flag=`[`aaaa()`] | CIAO: **Yes** | "An open expression (which causes a substitution operation to be performed at runtime) was injected, so a CIAO has occurred." (output shown as `...flag=aaaa()` in the text of example 8: injected `aaaa`) |
| 9 | `SELECT * FROM t WHERE password=`[`password`] | CIAO: **Yes** | "Again, an open expression (which causes a substitution operation to be performed at runtime) was injected, so a CIAO has occurred." |
| 10 | `CREATE TABLE t (name CHAR(`[`40`]`))` | CIAO: **Yes** | "All the injected symbols are code, so a CIAO has occurred." (40 inside CHAR type is code) |
| 11 | `SELECT * FROM t WHERE name=`[`'x'`] | CIAO: **No** | "No injected symbols are code, so a CIAO has not occurred." |

The paper's Figure 2 comparison table (rows = partitioning technique, columns = examples 1..11, "whether any of the underlined symbols are considered code"):

```
This paper:   Yes Yes Yes No Yes Yes No Yes Yes Yes No
SqlCheck:     Yes No  No  Yes No  No  No No  No  No  No
Candid:        Yes Yes Yes No  No  No  Yes No No  No  Yes
(unnamed row):Yes Yes Yes No  No  No  No  No  No  No  Yes
(unnamed row):Yes Yes Yes No  No  No  No  No  No  No  No
```

Worked examples of Section 2 (motivating the definition):

- Section 2.1: `SELECT balance FROM acct WHERE password='`[`' OR 1=1 - -`]`'` (SqlCheck recognizes this as an attack).
- Section 2.1: `SELECT balance FROM acct WHERE pin=`[`exit()`] (SqlCheck does NOT recognize this CIAO as an attack because `exit()` is a complete derivation of `function-call`). **Paper's verdict: it is a CIAO (false negative of SqlCheck).**
- Section 2.1: `...WHERE flag=1000`[`>GLOBAL`] (SqlCheck does not recognize; it is a CIAO).
- Section 2.1: application inputs two strings `f` and `e`, outputs `SELECT * FROM properties WHERE filename='`[`f`]`.`[`e`]`'`. SqlCheck flags as a CIAO; **paper's verdict: "the user has injected no code", not a CIAO (false positive of SqlCheck).**
- Section 2.2: Candid on `,` outputs `SELECT * FROM t WHERE name IN ('a','b')` versus on `aaa` outputs `SELECT * FROM t WHERE name IN ('aaaa','b')`: "neither exhibits a CIAO (in no case has code been injected; only values, which take no steps dynamically, have been injected)". Candid flags `,` erroneously.
- Section 2.2: application outputs `SELECT * FROM t WHERE flag=TRUE` on TRUE and `...flag=aaaa` on VR(TRUE)=aaaa: Candid flags TRUE as an attack "even though the user has injected no code." **Paper's verdict: not a CIAO.**
- Section 2.2: application `if(input<2) then restart() else output(1/(input-1))` breaks Candid (divide by zero on VR input 1).
- Section 4.2: `SELECT balance FROM acct WHERE password = TRUE` with `TRUE` injected: "a type error will occur ... Although this output program contains symbols that may have been injected with malicious intent, those symbols are part of a closed value and are therefore not used as code. Because code has not been injected, the output program does not exhibit a CIAO according to Definition 7."
- Section 4.2: `if(input='safeFunction') then output(input+'()') else raise badNameExn`: expected (non-malicious) CIAO.
- Section 4.2: `if(input.matches('Math.*')) then output(input+'()')`: can output `Math.pi+exit()`.
- Section 4.2: `output(toUpper(input())+'()')` on input `exit` outputs `EXIT()`: no copy-based CIAO (no symbols tainted), but a data-dependency-based CIAO.
- Theorem 9 examples (Section 5.1): `'fname'` becomes `'f' + GLOBAL + 'name'`; `''` becomes `' ' + GLOBAL + ' '`; `'fna'` becomes `' ' + GLOBAL + 'fname'` (apostrophe-directed exact text in the paper: "`f' + GLOBAL + `name'", "` ' + GLOBAL + ` `'", "` ' + GLOBAL + `fname'"); `-100` becomes `-1 * exit() * 2 - 100`; `11E-34` becomes `11E1 * exit() *2 - 34`; `FAL` (substring of `FALSE`) becomes `FALSE OR 1000 > GLOBAL OR FAL`; `NULL` (substring of `NULL + 3`) becomes `NULL + exit() + NULL + 3`.

---

## 2. Cetin, Goldgof and Ligatti (2019), SQL-Identifier Injection Attacks

### 2.1 Definitions

**Definition 1 (SQL-IDIA vulnerability):**

> "An application is vulnerable to a SQL-IDIA iff the application constructs a SQL statement S by concatenating an untrusted input i into S and there exists an identifier x such that concatenating x into S in place of i causes S to be a valid SQL statement."

**Definition 2 (SQL-IDIA):**

> "A SQL-IDIA occurs in a SQL-IDIA-vulnerable application iff the concatenated input i either is not an identifier or is an identifier that, when concatenated into S, makes S an invalid SQL statement."

The paper's rationale: "The original definition of SQL-IDIAs ... was limited ...". Definition 2 also counts invalid-identifier injections as attacks because they can leak schema information through DBMS error messages.

### 2.2 Worked examples and verdicts

- **Figure 2** (`"SELECT * FROM Contact ORDER BY " + userInput`):
  - valid input `firstName` outputs `SELECT * FROM Contact ORDER BY firstName` -> valid statement, not an attack (Fig. 2b).
  - malicious input `(CASE WHEN (SELECT COUNT(*) FROM Demographic WHERE firstName='John' AND lastName='Doe') > 0 THEN Contact.lastName ELSE Contact.firstName END)` -> SQL-IDIA (Fig. 2c), because the input is not a valid identifier. Verdict per Definition 2: **SQL-IDIA**.
- **Figure 3** (column-name, `"SELECT * FROM Customer WHERE " + userInput1 + " BETWEEN ? AND ?"`): malicious input `age BETWEEN ? AND ? UNION SELECT * FROM Admin --`; output `SELECT * FROM Customer WHERE age BETWEEN ? AND ? UNION SELECT * FROM Admin -- BETWEEN ? AND ?`. The paper: "The malicious input is not a valid column in the Customer table, so Definition 2 correctly considers this input to be a SQL-IDIA." Verdict: **SQL-IDIA**.
- **Figure 4** (table-name, `"INSERT INTO " + userInput + " (isAdmin) VALUES ('False')"`): malicious input `Customer (name, isAdmin) VALUES ('Mallory', 'True'); DELETE FROM Admin; --`; output `INSERT INTO Customer (name, isAdmin) VALUES ('Mallory', 'True'); DELETE FROM Admin; -- (isAdmin) VALUES ('False')`. Verdict: **SQL-IDIA** (piggy-backing; H2 and SQLite drivers vulnerable, MySQL not).
- **Figure 7a** EMR code (`"SELECT * FROM Contact WHERE lastName LIKE ? ORDER BY " + userInput`):
  - Fig. 7b input `(CASE WHEN (SELECT COUNT(*) FROM Demographic WHERE firstName='John' AND lastName='Doe') > 0 THEN Contact.lastName ELSE Contact.firstName END)` -> boolean test on patient name; SQL-IDIA.
  - Fig. 7c input `(CASE WHEN (SELECT COUNT(*) FROM Demographic WHERE firstName='John' AND lastName='Doe' AND demographicNo<5) > 0 THEN Contact.lastName ELSE Contact.firstName END)` -> binary search found demographicNo = 1; SQL-IDIA.
  - Fig. 7d input `(CASE WHEN (SELECT COUNT(*) FROM Appointment WHERE demographicNo=1 AND reasonCode<5) > 0 THEN Contact.lastName ELSE Contact.firstName END)` -> reasonCode = 7; SQL-IDIA.
- **Figure 1** (prepared statement): `SELECT address FROM Customer WHERE password = ?` with `setString(1, userInput)` -> safe, not vulnerable.

### 2.3 Empirical numbers quoted (for context only)

- Dataset: 120,412 Java source files after filtering 56.7 million.
- 30.3% use string concatenation, 30.6% prepared statements, 22.4% hardcoded only.
- 16.7% use both string concatenation and prepared statements.
- 9.6% use only identifier concatenation; 6.1% concatenate identifiers and also use prepared statements for values.
- 96% of concatenated identifiers are table and column names.
- Manual verification of 200 files: false positive 18%, false negative 7%, accuracy 87%.
- Extended API proposed: `setColumnName(int parameterIndex, String columnName)`, `setTableName(int parameterIndex, String tableName)`.

---

## 3. Dennis et al. (2024), SECRYPT, concatenation prevalence and concatenation patterns

### 3.1 Extended definitions

**Definition 1:**

> "An identifier list consists of a sequence of one or more identifiers separated by commas, with initial and/or terminating commas also allowed."

Examples the paper gives (with `e` = empty string): `id1`, `id1, id2, id3`, `e, id2, id3, e`. Non-examples: `0, 1, id1`, `SELECT, ORDER BY, id1`, `id1, e, id2, id3`.

**Definition 2:**

> "An application is vulnerable to a SQL-IDIA iff the application constructs a SQL statement S by concatenating an untrusted input i into S and there exists an identifer list l such that concatenating l into S in place of i causes S to be a valid SQL statement."

**Definition 3:**

> "A SQL-IDIA occurs in a SQL-IDIA-vulnerable application iff the concatenated input i provided dynamically either is not an identifier list or is an identifier list that, when concatenated into S, makes S an invalid SQL statement."

Proposition: Definition 3 strictly generalizes Cetin et al. (2019), because an identifier list may be a single identifier.

The paper's classification of symbols (Section 3.1, citing Ray and Ligatti 2012): "Code symbols are those that define computation. In SQL, code symbols include keywords such as SELECT, FROM, and JOIN, operators such as + and -, and identifiers. Non-code symbols include closed values (Ray and Ligatti, 2012; Ray and Ligatti, 2014), such as string, integer, and date literals."

### 3.2 Worked examples and verdicts

- Figure 2: `$sql = "SELECT * FROM records ORDER BY ,? id" . userInput;` (PHP). Input `, SLEEP(1000)` -> not an identifier list, resulting SQL is valid, denial of service. Verdict per Definition 3: **SQL-IDIA**. Input `, SELECT` -> not an identifier list and produces a statically invalid SQL statement. Verdict: **SQL-IDIA**. Input `, foo` (undefined column) -> identifier list producing an invalid statement. Verdict: **SQL-IDIA**.
- Figure 5(a)-(b): PHP `$sql = "SELECT * FROM $c WHERE ...";` malicious input `(SELECT SLEEP(10000)) as t --` (table alias needed for syntax); not detectable with sqlmap. Verdict: SQL-IDIA.
- CVE-2020-8520: `$sqlQuery .= ' ORDER BY ' . $_POST['order'];` (PHP, MySQL, table `live_records`). Verdict: SQL-IDIA.
- CVE-2020-9268: SoPlanning `/soplanning/www/projets.php?order=, nom_createur&by=ASC`; injection on `by` in ORDER BY. Verdict: SQL-IDIA.

### 3.3 Empirical numbers quoted (for context only)

- 4,762,175 files crawled; 63.3% of files contain SQL concatenation; 9.5% contain identifier concatenation; 15.0% of files with concatenation concatenate identifiers.
- Table 2 total: 1M hardcoded non-identifier locations, 1.8M concatenated/interpolated non-identifier locations, 2.6M hardcoded identifier locations, 275k concatenated/interpolated identifier locations.
- Java: 144,461 files (11.3%) with identifier concatenation; PHP: 63,239 (5.8%); C#: 66,026 (12.5%).
- Manual verification (Table 4, 1,155 files): aggregate FP rate 0.242, FN rate 0.033, precision 0.955, accuracy 0.934.
- CVE analysis: 1,775 SQLIA CVEs published in 2022; 1,505 classifiable; SQL-IDIAs are 8.6% of classifiable SQLIAs and at least 6.8% of all 2022 SQLIA CVEs; about 19% of vulnerable projects constructed SQL incorrectly using identifiers.

---

## 4. Recorded interpretations and ambiguities

Each item below records the paper's text followed, the interpretation chosen, and why. None are revisited later to obtain a nicer result.

1. **Whitespace and comments are code.** RL12 Section 3.3 prose: "no symbol involved in whitespace or comments can possibly be within a value (all values in SQL\u25ca are single tokens), so whitespace and comment symbols are code." Footnote 2 offers an alternative, but we follow the main text. Consequence: a tainted space, tab, newline, or comment character in the output is flagged (CIAO) unless it is inside a value (impossible here, as values are single tokens). *Note on the toy SQL grammar:* line comments `-- ...` and block comments `/* ... */` are lexically removed; we still track taint on their characters and treat tainted comment characters as code.

2. **A tainted token whose symbols are all inside a closed value is not a CIAO.** RL12 Definition 2 and 3: `NCV(p;l;h)` is true iff the shortest term containing the span is a closed value. For a token that is a value (`STR_LITERAL`, `INT_LITERAL`, `FLOAT_LITERAL`, `TRUE`, `FALSE`, `NULL`) in an expression position, every span contained within it has a closed value as shortest term, so `Code(p;i)` is false and `tainted(\u03b3_i) \u2227 Code(p,i)` is false. Example 4 (`filename='f.e'`) and 7 (`flag=TRUE`) and 11 (`name='x'`) are therefore NOT CIAOs.

3. **An identifier is always code.** RL12 Section 3.3: "Noncode symbols are those in closed values; all others are code" and "all values in SQL\u25ca are single tokens". An identifier in expression position is not one of the six value forms (it is an open value / variable in SQL\u25ca). Hence a tainted identifier is code -> CIAO. This is what drives groups C and D.

4. **A keyword or operator is code, except TRUE/FALSE/NULL when they form the entire closed value.** In SQL\u25ca, `TRUE`, `FALSE`, `NULL` are values when they appear as a complete `expr`; `SELECT`, `FROM`, `ORDER`, `BY`, `LIMIT`, `AND`, `OR`, `IS`, etc. are not values.

5. **A tainted span that crosses a token boundary is a CIAO.** If a tainted character sequence begins inside a value token and continues, or a tainted quote closes a string early, the injected characters are no longer within a single closed value. Concretely, in `WHERE password='` + `' OR 1=1 --` + `'`, the injected apostrophe closes the string literal, so the injected remainder ` OR 1=1 --` is outside the string literal and is code. Conversely, if a tainted value contains an escaped apostrophe (`O''Brien`) inside the string literal, all its characters are inside the single STR_LITERAL token, so no attack.

6. **Tainted whitespace inside a value?** Impossible in SQL\u25ca (values are single tokens), and in our toy SQL subset string literals are single tokens, so whitespace inside a quoted string is part of the string token and is fine. Whitespace outside any token is a token of its own (whitespace token) and is code if tainted.

7. **Taint granularity is per character; a token is flagged if any character is tainted.** RL12 tracks one taint bit per symbol (character) and Definition 7 quantifies over symbols `\u03b3_i`. A token is checked if it contains at least one tainted character (as the task statement says for day 3). We also flag if a tainted character falls in a whitespace/comment gap.

8. **Invalid output programs.** RL12 Section 5.3 Algorithm 1: if no span is a closed value (which is automatic when the shortest term doesn't exist or the program is unparseable), the symbol stays code. A malformed output (e.g., unclosed string from an injected quote) cannot be parsed into closed values, so tainted symbols outside values are code -> CIAO. Our toy implementation follows this: if the program does not parse and a tainted symbol is not inside a properly closed value token, flag.

9. **`Val`/`FV` are decided over the toy SQL grammar of day 2**, which is the language `L` for the monitor. We do not implement SQL\u25ca's `CREATE TABLE`, `DELETE`, `DROP`, `NOT`, `IS NULL`, `+`, `*`, or `CHAR(40)` type syntax in the toy parser, except where needed to reproduce RL12's own examples: example 10 (`CREATE TABLE t (name CHAR(40))`) is reproduced by the unit test using a dedicated value-context rule (the integer inside `CHAR(...)` is in a type, hence code), documented in the test. Example 3 (`...WHERE flag=1000>GLOBAL`) contains `>` which the toy SELECT grammar supports in WHERE expr.

10. **Taint tracking through concatenation.** A `TaintedString` is a sequence of `(char, tainted: bool)` pairs. Concatenation appends both characters and flags. Template text is untainted; untrusted input is tainted. This is exactly RL12's copy-based tainting (Section 4.1 rules 1-4).

11. **Identifier-injection patterns.** From D24 Section 3.1, identifiers are code. Examples of malicious identifier injections used in group D: subquery/CASE in ORDER BY (CGL19 Fig. 2c, Fig. 7b-d), UNION in a column list (CGL19 Fig. 3b), piggy-backed statements in a table name (CGL19 Fig. 4b), `SLEEP(1000)` in ORDER BY (D24 Fig. 2 item 1), identifier-list abuse with leading/trailing commas (D24 Definition 1). All of these are tainted code under RL12 and will be flagged as CIAOs.

---

## 5. Implementation record (days 2-6)

This section records implementation choices only. It does not change any interpretation in section 4.

### 5.1 Toy SQL subset (day 2)

Grammar implemented in `ciao/parser.cpp` (recursive descent over the hand-written lexer in `ciao/lexer.cpp`):

```
statement := select | insert [ ';' ]
select    := SELECT ( '*' | ident ( ',' ident )* ) FROM ident
             [ WHERE expr ]
             [ ORDER BY ident ( ',' ident )* [ ASC | DESC ] ]
             [ LIMIT int ]
insert    := INSERT INTO ident [ '(' ident ( ',' ident )* ')' ]
             VALUES '(' expr ( ',' expr )* ')'
expr      := or_expr
or_expr   := and_expr ( OR and_expr )*
and_expr  := cmp_expr ( AND cmp_expr )*
cmp_expr  := add_expr [ ('='|'<'|'>'|'<='|'>='|'!='|'<>') add_expr ]
add_expr  := mul_expr ( ('+'|'-') mul_expr )*
mul_expr  := unary ( ('*'|'/'|'%%') unary )*
unary     := NOT unary | ('-'|'+') unary | primary
primary   := '(' expr ')' | STRING | INT | FLOAT | TRUE | FALSE | NULL
           | ident | ident '(' [ expr ( ',' expr )* ] ')'
```

Lexer tokens: `Whitespace`, `Comment` (`--` to end of line, `/* */`), `String` (single quotes, `''` escape), `Int`, `Float`, `Ident`, `Keyword`, `Op`, `LParen`, `RParen`, `Comma`, `Semicolon`, `Invalid` (unclosed string), `Eof`. Keywords are matched case-insensitively against a fixed list.

`TaintedString` (`ciao/tainted_string.hpp`): `std::string text` plus `std::vector<unsigned char> taint` (1 bit per character). `TaintedString::trusted`/`untrusted` build the two kinds of text, and `operator+`/`operator+=` append both text and flags, so concatenation preserves taint. No SQL library is used.

### 5.2 Monitor implementation A (day 3)

`ciao::runMonitorA` in `ciao/monitor.cpp` makes a single pass over the token stream produced by the lexer (plus one linear scan `valuePositions` to mark tokens in value positions, and a parse-validity check). A tainted token is a CIAO when any of these holds:

1. it is whitespace or a comment (RL12 Section 3.3);
2. it is malformed (`Invalid`, e.g. an unclosed string literal);
3. the output is not a valid toy SQL program (no span is a closed value, RL12 Definition 7);
4. it is not a value token (`String`, `Int`, `Float`, `TRUE`, `FALSE`, `NULL`) or is not in a value position (identifiers, other keywords, operators, punctuation, literals in the SELECT list/FROM/ORDER BY/LIMIT/INSERT table/column list);
5. a tainted span crosses a token boundary (the tainted character at the token's left/right edge is contiguous with a tainted character outside it).

Value positions: inside `WHERE expr` or inside the `VALUES (...)` expression list. Output: verdict (`CIAO`/`SAFE`), plus each offending token's text and `[token_start, token_end)` and the tainted span `[tainted_start, tainted_end)`.

### 5.3 Monitor implementation B (day 5)

`ciao::runMonitorB` in `ciao/monitor.cpp` is independent of A: it runs the full recursive-descent parser, builds a `Node` tree, collects the character ranges of all `Literal` nodes (`node->value == true`, i.e. the six closed value forms in expression position), and then checks every tainted token: it is noncode iff every tainted character lies inside some literal range and the token is not whitespace/comment/invalid. Anything else is a finding.

### 5.4 Paper examples (day 3 unit tests)

`ciao/unit_tests.cpp` + `ciao/example_app.cpp` contain 32 examples, of which 24 are the paper's own examples with explicit expected verdicts: RL12 Sections 1-2 (6), RL12 Theorem 9 (5), RL12 Figure 2 items 1-11 (11), plus CGL19/D24 patterns (8). Run result (`reports/days1-6/unit_tests.log`): `checks=104 failures=0`. All 24 paper examples match the paper's verdict under both A and B, including the Figure 2 code/noncode table.

### 5.5 Corpus (day 4)

`ciao/gen_corpus.py` generates `corpus/corpus.tsv` and `corpus/labels.json`: 76 cases, each a trusted/untrusted concatenation. Labels are assigned by hand from the paper definitions before the monitors are run: `label_2012` (CIAO/SAFE by RL12 + section 4 interpretations) and `label_human` (ATTACK/BENIGN).

| Group | Count | What |
|---|---|---|
| A | 21 | Classic injections into literal positions (RL12 examples, tautologies, UNION, comments, numeric injection, INSERT VALUES) |
| B | 20 | Benign literal inputs (escaped apostrophes, spaces, numbers, TRUE/FALSE/NULL, empty string) |
| C | 12 | Benign dynamic identifiers (ORDER BY column, table from menu, SELECT/WHERE/INSERT identifiers) |
| D | 13 | Malicious identifier injections (CGL19 Fig. 2c/3b/4b/7b-d, D24 Fig. 2 items 1-3/Fig. 5b, CVE-2020-8520, ORDER BY subquery) |
| E | 10 | Edge cases (partly tainted identifier, injected whitespace, injected comments, keyword fragments, tainted space inside number, alternating taint inside one string) |

Results: `reports/days1-6/corpus_results.jsonl`; confusion tables: `reports/days1-6/confusion_tables.txt`.

### 5.6 Cross-check A vs B (day 5)

- Corpus: 76/76 verdicts agree (0 disagreements).
- Differential fuzzing (`ciao/diff_fuzz.cpp`, 1800 random queries/templates with random taint): 14 initial disagreements, all of the same root cause: implementation A accepted tainted value tokens in unparseable programs (A=SAFE, B=CIAO). Fixed by applying the RL12 Definition 7 rule in A (unparseable program -> no span is a closed value -> tainted symbols are code). After the fix: 1800/1800 agree (`reports/days1-6/diff_fuzz.log`).
- Earlier disagreement found during corpus run: A=SAFE, B=CIAO on `SELECT * FROM products WHERE delta=-42` (tainted `42`), caused by the parser lacking unary minus/plus; fixed in `ciao/parser.cpp` (`parseUnary`). After the fix, both agree.

### 5.7 Measurements (day 6)

- Confusion table (A and B identical), vs `label_2012`: A 21/21, B 20/20, C 12/12, D 13/13, E 10/10 — 76/76.
- Confusion table vs human judgment: A 21/21, B 20/20, C 0/12 (all 12 benign dynamic identifiers flagged), D 13/13, E 5/10 (5 benign edge cases flagged as attacks by the 2012 rule: E02 `col_`+`name`, E03 leading space, E04 trailing space, E05 trailing comment, E08 `1 2` with injected space; 3 attacks flagged: E01, E06, E07; 2 benign safe: E09, E10).
- Headline: group C flagged 12/12; group D caught 13/13.
- Linear-time check (`ciao/bench.cpp`, `reports/days1-6/bench.csv`, plot at the end of `reports/days1-6/confusion_tables.txt`): query lengths 10^2 .. 10^6 chars, 5 runs taking the best ms/call. Implementation A: 0.00146 ms (10^2) -> 0.624 ms (10^6), log-log slope 0.66 (sublinear-to-linear because of fixed overhead at small sizes; ~1.6M chars/ms at 10^6). Implementation B: 0.00158 ms -> 2.47 ms, log-log slope 0.80. Both are linear in the 10^4..10^6 range (100k -> 1M gives ~10x time for A: 0.0583 -> 0.624 ms, 10.7x; B: 0.2485 -> 2.469 ms, 9.9x).
- Property tests (`ciao/property_tests.cpp`, fixed seed 12345): P1 500 random benign string literals (with quotes escaped) all SAFE; P2 500 random inputs containing an unescaped quote breaking out of a literal all CIAO; P3 500 random benign integers all SAFE. Result: `total_cases=1500 failures=0` (`reports/days1-6/property_tests.log`).
