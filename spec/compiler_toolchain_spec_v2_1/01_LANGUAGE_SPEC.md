# Language Specification v2.1 — Language v1.0 Frozen Subset

**Status:** Normative for language v1.0. This document is part of specification package v2.1; semantic changes require a language-design decision and conformance-test update.  
**Target:** 64-bit little-endian Linux x86-64.  
**Design:** Statically typed, expression-oriented systems language with explicit ownership and checked arithmetic.

The grammar below is normative. “Implementation-defined” behavior is not permitted unless this document explicitly names the implementation choice. Unsupported syntax must produce a diagnostic, never be silently accepted or reinterpreted.

---

## 1. Language principles

- Static typing, local bidirectional inference and no implicit numeric conversions.
- Immutable bindings by default; mutation uses `var`.
- Left-to-right evaluation of operands, arguments, aggregate fields and match scrutinees.
- Move semantics for non-`Copy` values; shared and exclusive references.
- Explicit unsafe boundary for raw-pointer operations, calls to unsafe functions and foreign-function calls; unsafe function bodies do not implicitly grant unsafe privileges.
- Checked integer arithmetic by default; explicit wrapping operations are separate.
- IEEE-754 `f32`/`f64` behavior; no implicit fast-math assumptions.
- Generic code is monomorphized; traits use static dispatch.
- Panic aborts; v1 has no exception unwinding.
- The language is deliberately smaller than Rust/C++; see exclusions in Section 18.

## 2. Lexical contract

### 2.1 Source encoding, identifiers and reserved words

- Source files are UTF-8. Invalid UTF-8 is a lexical error.
- Identifiers are ASCII in v1: `[A-Za-z_][A-Za-z0-9_]*`.
- Keywords are case-sensitive and reserved: `module`, `use`, `as`, `pub`, `extern`, `unsafe`, `fn`, `struct`, `enum`, `trait`, `impl`, `const`, `let`, `var`, `mut`, `self`, `return`, `break`, `continue`, `while`, `if`, `else`, `match`, `loop`, `move`, `true`, `false`, `null`.
- `Self`, `unit`, `never`, `bool`, `i8`, `i16`, `i32`, `i64`, `u8`, `u16`, `u32`, `u64`, `isize`, `usize`, `f32`, `f64`, `char` and `str` are reserved type names: they cannot be declared as user identifiers or module components. These built-in type names other than `Self` are lexed as `IDENT` and recognized by the type resolver. `Self` is a dedicated reserved token valid only in the contexts defined below. `Copy`, `Drop`, `Fn`, `FnMut` and `FnOnce` are reserved built-in trait/bound names and cannot be redeclared.
- The lexer emits the token classes `IDENT`, `LIFETIME`, `INTEGER`, `FLOAT`, `CHAR`, `STRING`, the reserved keyword tokens, punctuation/operator tokens and `EOF`. Multi-character operators (`::`, `->`, `=>`, `==`, `!=`, `<=`, `>=`, `<<`, `>>`, `&&`, `||`) are maximal-munch tokens.
- Unicode is permitted in comments and string/character literals.
- Identifier normalization and Unicode identifiers are deferred.

### 2.2 Whitespace and comments

- Whitespace: space, tab, carriage return and line feed.
- `//` starts a line comment.
- `/* ... */` starts a non-nesting block comment. A nested opener is ordinary comment text; an unterminated block comment is an error.
- Documentation comments are not semantically distinct in v1.
- The lexer returns parser-facing tokens plus a lossless trivia stream. Whitespace and comments are omitted from the parser token stream but retained with byte spans for diagnostics and formatting. Comments are never discarded by the source manager.

### 2.3 Literals

- Integer literals: decimal, hexadecimal (`0x`), binary (`0b`), with optional `_` separators and optional type suffix (`i8`…`u64`, `isize`, `usize`). No octal syntax. The lexer stores the unsigned magnitude in arbitrary precision; range checking occurs during type analysis, not in the lexer.
- Unsuffixed integer literals begin as an inference variable. If unconstrained, they default to `i32`; if not representable as `i32`, compilation fails and requires an explicit suffix/type context.
- Floating literals are decimal. They require a fractional part, an exponent, or an explicit `f32`/`f64` suffix; thus `1.0`, `1e3` and `1f32` are floating literals, while bare `1` is an integer literal. Unsuffixed floats default to `f64` when unconstrained.
- Character literals contain exactly one Unicode scalar value, or one valid escape from `\\`, `\'`, `\n`, `\r`, `\t`, `\0` or `\u{HEX}`. Surrogate code points and multi-scalar literals are invalid.
- A lifetime token is an apostrophe immediately followed by an identifier (`'a`, `'static`) with no closing apostrophe. The lexer first recognizes a complete valid character literal of the form apostrophe + one Unicode scalar/escape + closing apostrophe. If that complete form is absent and apostrophe + identifier is present, it emits `LIFETIME`. A quoted multi-character or malformed escape form is a lexical error, not a lifetime token.
- String literals are UTF-8 and support `\\`, `\"`, `\n`, `\r`, `\t`, `\0` and `\u{HEX}` escapes. Character literals support the same escapes except `\0` is permitted only when it denotes the single U+0000 scalar. Invalid Unicode scalar escapes are errors.
- Boolean literals are `true` and `false`.
- Token forms: `DEC_INT` is `DIGIT { (DIGIT | "_" DIGIT) }`; `HEX_INT` is `"0x" HEX_DIGIT { (HEX_DIGIT | "_" HEX_DIGIT) }`; `BIN_INT` is `"0b" BIN_DIGIT { (BIN_DIGIT | "_" BIN_DIGIT) }`. `INTEGER = (DEC_INT | HEX_INT | BIN_INT) [integer_suffix]`; `integer_suffix` is one of `i8/i16/i32/i64/u8/u16/u32/u64/isize/usize`. `FLOAT = DEC_INT float_suffix | DEC_INT "." DEC_INT [exponent] [float_suffix] | DEC_INT exponent [float_suffix]`, where `float_suffix` is `f32` or `f64`. The decimal-point form requires at least one digit on each side of the point. An exponent is `e|E`, optional sign, then one or more decimal digits. A bare `DEC_INT` without a floating suffix is always `INTEGER`. Signs are always separate unary operators. `DIGIT`, `HEX_DIGIT` and `BIN_DIGIT` have their conventional ASCII meanings. Underscores may occur only between digits, never at either end or consecutively. The lexer emits a single `INTEGER`/`FLOAT` token including any suffix; suffix recognition uses longest valid numeric-token match, so `1f32` is not an integer followed by an identifier.
- No raw strings, byte strings, interpolation or user-defined literal suffixes in v1.

### 2.4 Source positions

The source manager records byte offsets. Diagnostics display 1-based line and Unicode-scalar column numbers; tabs advance to the next four-column boundary. End positions are exclusive. Every token and AST node carries a source span or a synthetic-origin marker.

## 3. Normative EBNF grammar

The grammar is normative. `{ X }` means zero or more; `[ X ]` means optional; `|` means alternative. Whitespace and comments are absent from the parser-facing token stream but retained as source trivia with exact spans. The layered expression productions encode precedence and associativity directly; a Pratt parser may implement the same grammar.

```ebnf
program               = [ module_decl ] { use_decl } { item } EOF ;
module_decl           = "module" path ";" ;
use_decl              = "use" path [ "as" IDENT ] ";" ;
item                  = { attribute } visibility item_kind ;
visibility            = [ "pub" ] ;
attribute             = "#[" IDENT [ "(" attribute_args ")" ] "]" ;
attribute_args        = attribute_arg { "," attribute_arg } [ "," ] ;
attribute_arg         = IDENT | STRING | INTEGER ;
item_kind             = function_decl | struct_decl | enum_decl | trait_decl
                      | impl_decl | const_decl | extern_block ;

function_decl         = function_prefix "fn" IDENT [ function_generic_params ]
                        "(" [ parameter_list ] ")" [ "->" type ] function_end ;
function_prefix       = [ "unsafe" ] [ extern_abi ] ;
function_end          = block | ";" ;
extern_abi            = "extern" STRING ;
extern_block          = "extern" STRING "{" { foreign_function_decl } "}" ;
foreign_function_decl = [ "unsafe" ] "fn" IDENT "(" [ ffi_parameter_list ] ")"
                        [ "->" type ] ";" ;
parameter_list        = parameter { "," parameter } [ "," ] ;
parameter             = [ "mut" ] IDENT ":" type ;
ffi_parameter_list    = ffi_parameter { "," ffi_parameter } [ "," ] ;
ffi_parameter         = IDENT ":" type ;

struct_decl           = "struct" IDENT [ type_generic_params ] "{"
                        [ field_decl { "," field_decl } [ "," ] ] "}" ;
field_decl            = visibility IDENT ":" type ;
enum_decl             = "enum" IDENT [ type_generic_params ] "{"
                        variant_decl { "," variant_decl } [ "," ] "}" ;
variant_decl          = IDENT [ "(" type ")" ] ;
trait_decl            = "trait" IDENT [ type_generic_params ] "{"
                        { trait_method_decl } "}" ;
trait_method_decl     = [ "unsafe" ] "fn" IDENT [ function_generic_params ]
                        "(" [ method_parameter_list ] ")" [ "->" type ] ";" ;
impl_decl             = "impl" [ type_generic_params ] [ trait_ref "for" ] type
                        "{" { impl_method_decl } "}" ;
trait_ref             = path [ generic_args ] ;
impl_method_decl      = visibility [ "unsafe" ] "fn" IDENT [ function_generic_params ]
                        "(" [ method_parameter_list ] ")" [ "->" type ] block ;
method_parameter_list = receiver_parameter [ "," parameter_list ]
                      | parameter_list ;
receiver_parameter    = "self" | "&" [ LIFETIME ] [ "mut" ] "self" ;
const_decl            = "const" IDENT ":" type "=" expression ";" ;

type_generic_params   = "<" type_generic_param { "," type_generic_param } [ "," ] ">" ;
function_generic_params= "<" function_generic_param { "," function_generic_param } [ "," ] ">" ;
type_generic_param    = IDENT [ ":" trait_bound { "+" trait_bound } ] ;
function_generic_param= LIFETIME | type_generic_param ;
trait_bound           = path [ generic_args ] | callable_bound ;
callable_bound        = ( "Fn" | "FnMut" | "FnOnce" ) "("
                        [ type_list ] ")" "->" type ;
generic_args          = "<" type { "," type } [ "," ] ">" ;

block                 = "{" { statement } [ expression ] "}" ;
statement             = let_stmt | assignment_stmt | return_stmt | break_stmt
                      | continue_stmt | while_stmt | expression_stmt ;
let_stmt              = ( "let" | "var" ) IDENT [ ":" type ] "=" expression ";" ;
assignment_stmt       = place "=" expression ";" ;
return_stmt           = "return" [ expression ] ";" ;
break_stmt            = "break" ";" ;
continue_stmt         = "continue" ";" ;
while_stmt            = "while" expression block ;
expression_stmt       = expression ";" ;

expression            = logical_or_expr ;
logical_or_expr       = logical_and_expr { "||" logical_and_expr } ;
logical_and_expr      = bit_or_expr { "&&" bit_or_expr } ;
bit_or_expr           = bit_xor_expr { "|" bit_xor_expr } ;
bit_xor_expr          = bit_and_expr { "^" bit_and_expr } ;
bit_and_expr          = equality_expr { "&" equality_expr } ;
equality_expr         = relational_expr [ ( "==" | "!=" ) relational_expr ] ;
relational_expr       = shift_expr [ ( "<" | "<=" | ">" | ">=" ) shift_expr ] ;
shift_expr            = additive_expr { ( "<<" | ">>" ) additive_expr } ;
additive_expr         = multiplicative_expr { ( "+" | "-" ) multiplicative_expr } ;
multiplicative_expr   = unary_expr { ( "*" | "/" | "%" ) unary_expr } ;
unary_expr            = unary_op unary_expr | cast_expr ;
unary_op              = "-" | "!" | "~" | "&" [ "mut" ] | "*" ;
cast_expr             = postfix_expr { "as" type } ;
postfix_expr          = primary_expr { call_suffix | index_suffix | field_suffix } ;
call_suffix           = "(" [ argument_list ] ")" ;
argument_list         = expression { "," expression } [ "," ] ;
index_suffix          = "[" expression "]" ;
field_suffix          = "." ( IDENT | tuple_index ) ;

primary_expr          = literal | "self" | path | unit_expr | tuple_expr
                      | array_expr | struct_expr | block | if_expr | match_expr
                      | loop_expr | closure_expr | unsafe_expr | "(" expression ")" ;
unit_expr             = "(" ")" ;
tuple_expr            = "(" expression "," [ expression { "," expression } [ "," ] ] ")" ;
array_expr            = "[" [ expression { "," expression } [ "," ] ] "]"
                      | "[" expression ";" const_integer_expr "]" ;
struct_expr           = path "{" [ field_init { "," field_init } [ "," ] ] "}" ;
field_init            = IDENT ":" expression ;
if_expr               = "if" expression block [ "else" ( block | if_expr ) ] ;
match_expr            = "match" expression "{" match_arm { "," match_arm } [ "," ] "}" ;
match_arm             = pattern "=>" expression ;
loop_expr             = "loop" block ;
closure_expr          = [ "move" ] "|" [ closure_params ] "|"
                        [ "->" type ] ( expression | block ) ;
closure_params        = closure_param { "," closure_param } [ "," ] ;
closure_param         = IDENT [ ":" type ] ;
unsafe_expr           = "unsafe" block ;

place                 = place_prefix ;
place_prefix          = "*" place_prefix
                      | place_atom { place_projection }
                      | "(" place ")" { place_projection } ;
place_atom            = path | "self" ;
place_projection      = "." ( IDENT | tuple_index ) | "[" expression "]" ;
pattern               = "_" | literal_pattern | enum_pattern ;
literal_pattern      = INTEGER | FLOAT | CHAR | STRING | "true" | "false" ;
enum_pattern         = path | path "(" ( IDENT | "_" ) ")" ;
literal               = INTEGER | FLOAT | CHAR | STRING | "true" | "false" | "null" ;
path                  = path_segment { "::" path_segment } ;
path_segment          = IDENT | "Self" ;

type                  = "&" [ LIFETIME ] [ "mut" ] type
                      | "*" ( "const" | "mut" ) type
                      | type_atom ;
type_atom             = path [ generic_args ] | "Self" | "unit" | "never"
                      | "(" ")"
                      | "(" type "," [ type { "," type } [ "," ] ] ")"
                      | "[" type "]"
                      | "[" type ";" const_integer_expr "]"
                      | [ "unsafe" ] "fn" "(" [ type_list ] ")" "->" type ;
type_list             = type { "," type } [ "," ] ;
const_integer_expr    = INTEGER ;
tuple_index           = INTEGER ; (* parser requires an unsuffixed decimal token containing digits only *)
```

**Grammar and declaration notes:**

1. `function_decl` ending in `;` is legal only when it carries `extern "C"`; otherwise a body is required. `foreign_function_decl` inherits the ABI from its enclosing `extern "C" { ... }` block. Foreign declarations have no body, generic parameters, receivers or mutable parameter bindings. A foreign function is unsafe to call even if `unsafe` is omitted on its declaration.
2. `impl Trait for Type` is a trait implementation; `impl Type` is inherent. `pub` is permitted on inherent methods only; visibility on trait-implementation methods and on an extern block is rejected. A receiver, if present, is the first method parameter. `self`, `&self` and `&mut self` are the only receiver forms. Inherent methods without a receiver are associated functions and are called as `Type::name(args)`; receiver methods are called with ordinary receiver syntax. Trait methods in v1 must have a receiver; receiver-less trait/trait-impl functions are rejected with `E0304`.
3. `Self` is a type only inside trait/inherent method declarations and implementations. `self` is an expression/place only inside a method body with a receiver.
4. Function calls infer generic type arguments from parameter and expected-result types. Explicit turbofish syntax is not supported in v1. Lifetime parameters may be declared only on functions/methods; they are inferred at call sites and are never supplied as generic arguments. Structs, enums, traits and impl blocks accept type parameters only. Reference and slice types cannot be supplied as generic type arguments in v1 (including function generic instantiations, trait arguments and nominal generic types); references may still appear directly in function/method parameters and returns. This restriction keeps generic values out of the reference-carrier/region lattice.
5. `Fn`, `FnMut` and `FnOnce` are built-in callable bounds accepted only in the `callable_bound` grammar production. A callable bound lists exact parameter and result types. Function types are private-language function types; first-class C function-pointer interop is excluded. Function-pointer types do not declare their own lifetime parameters; reference returns must satisfy the same elision rule or are rejected. `Self` as a path segment is legal only in an impl/trait method body and resolves to the implementing/self type; it cannot name a module or be imported.
6. `()` is the unit expression/type. A tuple requires at least one comma; `(x)` is grouping, `(x,)` is a one-element tuple. `Variant()` is never valid: a no-payload variant is written `Variant`, and a payload variant (including a `unit` payload) requires exactly one binding or `_` inside parentheses.
7. `str` and `[T]` are unsized and may appear only behind a reference. `&str` and `&[T]` are two-word fat references. Fixed arrays use `[T; N]`. `null` is a raw-pointer literal and requires an expected raw-pointer type; it has no standalone inferred type. An empty array literal `[]` also requires an expected fixed-array type such as `[i32; 0]`; it is not inferred as a slice or vector.
8. `place` is narrower than a general expression: only a path/self root, dereference prefixes, field projections and index projections are assignable or borrowable. Parentheses may group an existing place before further projections, so `(*p).field` and `(*p)[i]` are valid when their types and safety rules permit; parentheses do not turn an arbitrary expression into a place.
9. `extern_abi` accepts only the exact string literal `"C"`. In an extern block, declarations cannot have bodies, generic parameters, receivers or non-C types. FFI parameters/returns are restricted to `i8/i16/i32/i64`, `u8/u16/u32/u64`, `isize/usize`, `f32/f64`, `bool`, raw pointers to supported C-compatible types, `*const unit`/`*mut unit`, and `unit` returns (C `void`). `unit` parameters, references, `char`, `str`, slices, enums, closures, function pointers, generic types and by-value aggregates are rejected. `usize`/`isize` map to `size_t`/`intptr_t` on the selected 64-bit target.
10. `#[repr(C)]` is the only representation attribute. `#[test]` is supported by the test runner. Unknown attributes are errors.
11. Expression productions are parsed with the precedence and associativity rules in Section 4. Comparisons are non-associative. Assignment is a statement, not an expression. In `if`/`while`/`match` headers, the first top-level `{` after the condition/scrutinee begins the body/arms; a struct literal used there must be parenthesized. A path followed by `{` in ordinary expression position is a struct literal.
12. A block's final expression without a semicolon is its value. A block without a tail expression has type `unit`. `loop` is an expression of type `unit` and exits only through `break`; `break` carries no value. `while` is a statement whose body must have type `unit`.
13. The grammar excludes `for`, `while let`, `if let`, match guards, range/nested/OR/struct patterns, macros, labels, `?`, `await`, inline assembly, `where` clauses, const generics and variadic functions. Tuple projections use `.0`, `.1`, etc. The lexer emits the ordinary `INTEGER` token after `.`; the parser accepts it as a tuple index only when its original spelling is one or more ASCII decimal digits, with no base prefix, suffix or underscore. It then parses the value as an unsigned field index and reports an ordinary syntax/type diagnostic if the form is invalid or the field does not exist.
14. `use path [as alias];` imports one public item, never a module namespace. The final path segment is the item name; the longest preceding prefix that names a module identifies the declaring module. Module loading and path resolution are specified in §14. A path naming only a module is not an item import and is rejected.
15. A function declaration ending in `;` is a foreign import and is always unsafe to call, regardless of whether the optional `unsafe` keyword is written. This applies to both direct `extern "C" fn name(...);` declarations and declarations inside `extern "C" { ... }`. A function with an `extern "C"` prefix and a body is a language-defined C-exported function; its call safety is determined by the `unsafe` prefix. Both direct and block-form imports, and every C-exported definition, obey the same restricted C-compatible parameter/result type rules. A C-exported definition must be `pub` to make its symbol externally visible. A foreign import has no body and is always unsafe to call; an exported definition has a body and is safe to call from language code unless declared `unsafe`.
```

## 4. Operator precedence and associativity

From highest to lowest:

| Precedence | Operators/forms | Associativity |
|---:|---|---|
| 14 | call `(...)`, index `[...]`, field `.name`, tuple index `.0` | left/postfix |
| 13 | cast `as Type` | left |
| 12 | unary `- ! ~ * & &mut` | prefix/right |
| 11 | `* / %` | left |
| 10 | `+ -` | left |
| 9 | `<< >>` | left |
| 8 | `< <= > >=` | non-associative |
| 7 | `== !=` | non-associative |
| 6 | bitwise `&` | left |
| 5 | bitwise `^` | left |
| 4 | bitwise `|` | left |
| 3 | logical `&&` | left, short-circuit |
| 2 | logical `||` | left, short-circuit |
| 1 | assignment `=` | statement-only; not an expression |

Comparisons cannot be chained: `a < b < c` is a syntax error. Parentheses are required to express chained comparisons. `&&` and `||` short-circuit and evaluate left-to-right. Assignment is not an expression and is accepted only as an `assignment_stmt` to a valid mutable place.

## 5. Type system

### 5.1 Primitive types

`bool`, `i8/i16/i32/i64`, `u8/u16/u32/u64`, `isize/usize`, `f32/f64`, `char`, `unit`, `never`.

- `isize` and `usize` are 64-bit on the initial target; they are accepted in the C ABI subset as `intptr_t` and `uintptr_t`/`size_t` equivalents.
- Integers use two's-complement signed representation and fixed-width bit patterns.
- `char` is a 32-bit Unicode scalar value, not a byte or C `char`.
- `unit` has zero size and no address identity; it cannot be borrowed, placed in an array, tuple or struct field. It is permitted as an enum variant payload (for example `Result<(), E>`); such a payload has no stored bytes or SSA operand and may be bound as a zero-sized `unit` value.
- `never` has no values and no object layout.

### 5.2 Composite types

- Structs, enums, tuples and fixed arrays `[T; N]`. Array elements in `[e1, e2, ...]` are evaluated left-to-right; each is moved or copied according to its type. The repeat form `[e; N]` evaluates `e` exactly once (including when `N` is zero), requires the element type to be `Copy`, and initializes each of the `N` elements by copying that one value.
- References `&T`, `&mut T`, `&[T]`, `&mut [T]` and raw pointers `*const T`, `*mut T`.
- Function pointers and generic type parameters.
- `str` is an unsized UTF-8 string slice and may appear only behind `&str` in v1. `[T]` is an unsized slice and may appear only behind `&[T]` or `&mut [T]`. Mutable string-slice references are not part of v1.
- A slice reference is a two-word fat reference: data pointer followed by element count (`usize`). A string slice uses byte length. The data pointer is the first word at offset 0; the length is the second word at offset 8; layout is 16 bytes with 8-byte alignment. For `&[T]`/`&mut [T]`, the data-pointer component is typed `*const T`/`*mut T`; for `&str`, it is typed `*const u8` and the length is the UTF-8 byte count. A fat reference is one logical language reference and one borrow-checker carrier, not two independently movable source values. Its compile-time carrier/region metadata is not part of the 16-byte runtime descriptor.
- Borrowing a fixed array as a slice is an allowed, context-directed unsizing coercion: `&[T; N]` may coerce to `&[T]` and `&mut [T; N]` may coerce to `&mut [T]` when the expected type requires it. The coercion preserves the original borrow region, points at element zero (or a valid aligned zero-length address token when `N == 0`) and supplies length `N`. No by-value array-to-slice conversion exists.
- String literals have type `&'static str`. Their decoded contents are UTF-8 bytes stored in immutable static storage; the fat-reference length is the byte count, not the Unicode scalar count. No trailing NUL byte is included or promised. The implementation may pool literal storage; safe source semantics do not expose literal-storage identity.
- Reference values are excluded from every user-declared source aggregate component in v1: struct/enum fields, tuple components and array elements. Generic type parameters may not instantiate a reference-containing type in a stored aggregate. Compiler-generated closure environments and compiler-internal fat-reference descriptors are the only aggregate-storage exceptions. This keeps source aggregate lifetime tracking bounded.
- `String` and `Vec<T>` are standard-library owned types, not compiler primitives. `String` and `Vec<T>` expose slices only through their documented borrowing methods.

### 5.2.1 Built-in operator typing

- `+`, `-`, `*`, `/` accept equal-typed integer operands or equal-typed floating operands; `%` accepts equal-typed integer operands only. Integer operations use checked semantics; floating operations use strict IEEE semantics.
- `==` and `!=` accept equal-typed integer, floating, `bool`, `char` and raw-pointer operands. Raw pointers must have identical pointee and qualifier types. Floating comparisons use IEEE unordered semantics. References, aggregates, strings and user-defined types do not support equality operators in v1.
- `<`, `<=`, `>`, `>=` accept equal-typed integer, floating or `char` operands only. Boolean and pointer ordering is rejected.
- `&&` and `||` require `bool`; `!` requires `bool`; `~` requires an integer; bitwise `&`, `|`, `^` require equal-typed integer operands. `&` in prefix position creates a shared reference; `&mut` creates an exclusive reference; `*` dereferences a reference or raw pointer subject to the unsafe rules.
- Casts are only those explicitly enumerated in Sections 10 and 11. There is no operator overloading and no implicit trait-based operator resolution.

### 5.3 Typing and inference

- Every `pub` function or inherent-method definition with a body must write an explicit result annotation, including `-> unit`. Every trait method signature in a trait declaration and every corresponding trait-method implementation definition must write an explicit result annotation. Every externally visible `extern "C"` definition must also write an explicit result annotation. Private non-trait functions/methods may omit `-> type` only when their return type can be inferred from a non-recursive body; a body with no tail expression infers `unit`. Recursive functions with an omitted result annotation are rejected. A foreign import declaration (a function declaration ending in `;`, either direct or in an extern block) that omits `-> type` has the C `void` result, mapped to `unit`; it does not infer a result. The sole special source-level exception is the built-in `Drop::drop` implementation: its exact required form omits `-> unit` and has an implicit unit result as specified in §5.4.
- Local bindings may use local bidirectional inference with unification. This is not unrestricted Hindley–Milner inference.
- Generic type parameters are explicit; no implicit generic parameter creation.
- Numeric literal inference follows Section 2.3. No implicit numeric conversions exist. Numeric operands to arithmetic/comparison operators must have the same type, except shift counts which must be `u32`. Float `%` is rejected.
- Every `if` and `while` condition must have type `bool`. An `if condition { then_block } else { else_block }` expression has the common type of its two blocks; their types must unify, with `never` coercing to the other branch type. An `if` without `else` is permitted only when its then-block has type `unit`, and the whole expression has type `unit`. An `else if` follows the same rules recursively. `while condition { body }` is a statement: its condition must be `bool` and its body must have type `unit`. `loop { ... }` has type `unit` and exits only through `break`; `break` carries no value. `match` arms must unify to one result type; `never` coerces to any expected type.
- Type errors must prevent code generation for the affected function/module.

### 5.4 Generics and traits

- Generic parameters are types; const generics and arbitrary generic lifetime positions are deferred.
- Function and struct/enum type generics are supported. Generic lifetime parameters are permitted only on functions in v1.
- Traits have methods and generic bounds, but no associated types, specialization or dynamic trait objects.
- Static dispatch and monomorphization are used.
- Coherence/orphan rule: an implementation is allowed only if the trait or the outermost nominal self type is defined in the current package. An implementation may not overlap another applicable implementation. Blanket impls are allowed only when the overlap checker can prove non-overlap. A trait implementation must define every declared trait method exactly once and may define no additional methods. Each implementation method must match the trait method name, parameter and result types after substituting `Self` and impl type parameters, receiver form, generic parameter/bound structure and `unsafe` qualification. Visibility modifiers are rejected on trait-implementation methods. Mismatch or missing/extra methods is a trait-implementation diagnostic (`E0304`).
- Method resolution order: inherent methods first; otherwise exactly one in-scope trait implementation must satisfy the receiver and argument types. Ambiguity is an error; there is no implicit preference between traits.
- Built-in `Copy` and `Drop` are reserved compiler traits. `Copy` is derived structurally, never written by the user: primitives, `unit`, raw pointers, function pointers, shared references, arrays/tuples and nominal structs/enums are `Copy` exactly when all stored fields/payloads are `Copy` and the type has no `Drop`; `&mut T`, capturing closures, `String` and `Vec<T>` are never `Copy` in v1; non-capturing closures are `Copy` because their environment has no captured state. Generic `Copy` status is resolved after monomorphization. User-written `Copy` implementations are forbidden.
- A user destructor is declared only as `impl Drop for LocalNominalType { fn drop(&mut self) { ... } }`. `Drop` is a built-in reserved trait and cannot be declared by source code. There may be at most one applicable implementation per concrete type under the coherence rules. The method has exactly the receiver `&mut self`, no explicit parameters, no generic parameters, and an implicit `unit` result; it is not an ordinary callable method and source code may not invoke it directly. The compiler invokes it only from generated drop glue. Its body may read and mutate fields but may not move `self`, move any field out of `self`, or call the destructor recursively. A type with `Drop` is never `Copy`; `Copy` and `Drop` are mutually exclusive. `Drop` may be implemented only for a nominal struct or enum type local to the current package; built-in, primitive, tuple, array, reference and pointer types cannot receive user `Drop` implementations. The implementation must use the exact safe `fn drop(&mut self)` method form with no other parameters, generics or explicit result type. This method is not in ordinary method lookup and cannot be invoked directly. The borrow checker rejects moving `self` or any field out of `self`; assignment to a field remains legal and obeys normal assignment/drop rules. An indirect recursive destruction chain caused by constructing/dropping another value is ordinary runtime recursion and is not promised to be statically detected. These rules also apply to generic nominal types after monomorphization.

### 5.5 Constant declarations and compile-time evaluation

A `const` item is a named, immutable, statically stored value with a stable item identity. It is not a mutable variable. Taking `&CONST` is permitted for an addressable, sized, non-`unit` value and produces a shared reference with lifetime `'static`; `&mut CONST` and assignment to a constant are rejected. Each distinct constant item has distinct storage identity, and repeated references to the same item designate the same object. The compiler may inline a constant only when doing so does not change observable address identity.

The declared constant type must be `Copy`, have `needs_drop(T) == false`, and contain no references, raw pointers, function pointers, closures, unsized components, `String` or `Vec`. This permits primitive values and recursively `Copy` fixed arrays, tuples, structs and enums. `unit` constants are permitted as values but are not addressable.

A constant initializer is evaluated by the bounded compile-time evaluator. Its permitted expression subset is: literals other than `null` and string literals; references to other `const` items; supported unary/binary operators; explicit casts defined by Sections 10–11; fixed-array, tuple, struct and enum constructors; `if` expressions; and exhaustive `match` expressions. The condition/scrutinee and only the selected branch/arm are evaluated. Every component must itself be a constant expression. Blocks in constant expressions may contain only a tail constant expression and no statements.

Function or method calls, closures, assignments, `while`, `loop`, `break`, `continue`, references, raw pointers, `unsafe`, FFI, allocation, I/O and any operation requiring `Drop` are forbidden in constant initializers. There is no `const fn` in v1. A constant dependency cycle, non-constant operation or operation that would trap under the ordinary language semantics is a compile-time error `E0305`; resource-budget exhaustion is `E0703`. Constant evaluation uses exactly the same overflow, conversion, floating-point and short-circuit rules as runtime evaluation.

Array lengths remain integer literals in v1 (`const_integer_expr = INTEGER`); named constants and expressions are not permitted in type-level array lengths. This is separate from ordinary `const` value evaluation and does not introduce const generics.


## 6. Structs, enums and pattern matching

### 6.1 Enum shape

Each enum variant is either a unit variant (no payload) or has exactly one unnamed payload type. The payload type may be `unit`, enabling `Result<(), E>`; a unit payload is distinct from a no-payload variant at the type level but requires no stored payload bytes. Struct-like and multi-field tuple variants are excluded. Variant discriminants are compiler-assigned consecutive integers beginning at zero; source code cannot assign explicit discriminants in v1.

### 6.2 Pattern semantics

Supported patterns are:

- `_` wildcard.
- Integer, floating, character, string and boolean literal patterns.
- Unit enum variant `Path::Variant`.
- Single-payload enum variant `Path::Variant(binding)` or `Path::Variant(_)`.

No bindings outside enum payload patterns, no nested patterns, no struct/tuple destructuring, no `|` alternatives, no `@` patterns and no guards in v1. A payload binding must be a simple identifier or `_`.

`match` evaluates its scrutinee exactly once, left-to-right, into a temporary. A non-`Copy` scrutinee is moved into the temporary; a `Copy` scrutinee is copied. Variant testing reads the discriminant without extracting the payload. For a payload pattern `Variant(binding)`, the payload is copied when its own type is `Copy`; otherwise it is moved as a whole into the binding, but only when the enum type has no user-defined `Drop`. A moved non-`Copy` payload transfers ownership to the binding, clears the temporary's logical drop flag and suppresses generated active-payload destruction of that temporary. The binding is then dropped at arm exit unless moved onward. Pattern bindings are dropped in reverse binding-creation order before any retained scrutinee temporary is dropped. For a payload wildcard `Variant(_)`, no payload is extracted: the temporary remains the owner and is dropped after the arm expression when `needs_drop` is true. For a unit payload, `Variant(binding)` binds the unique zero-sized `unit` value and creates no storage/drop obligation; the temporary remains the owner and is dropped normally if required. A no-payload variant is matched only as `Variant` and cannot take parentheses. An enum with a user-defined `Drop` may be matched only without extracting a payload: `Variant` for unit variants and `Variant(_)` for payload variants. In that case the complete temporary remains initialized and its user destructor runs after the arm expression, followed by active-payload drop glue. No other partial move is permitted.

### 6.3 Exhaustiveness and unreachable arms

- For enums, the match must cover every declared variant exactly once, or include `_`. A wildcard makes later arms unreachable.
- For `bool`, both `true` and `false` must be covered, or `_` must appear.
- For integer, floating, character and string types, `_` is mandatory. A string literal pattern matches a `&str` scrutinee by exact UTF-8 byte sequence; owned `String` scrutinees are not pattern-matchable in v1.
- Duplicate literal/variant arms and any arm after an unconditional wildcard are errors.
- Floating literal patterns use IEEE equality. A NaN scrutinee matches no floating literal pattern, so a wildcard is required to cover that case.
- The initial exhaustiveness checker uses a finite-constructor matrix for enums/booleans and requires wildcard for open/infinite domains. It must explain missing enum variants or bool cases in diagnostics.

## 7. Ownership, borrowing and destruction

Normative algorithms are in `02_OWNERSHIP_AND_BORROW_CHECKER.md`.

- `let` is immutable; `var` is mutable.
- Non-`Copy` assignment/parameter passing moves. Copy-eligible values copy.
- General partial moves from aggregates are rejected in v1. The sole exception is the complete active-payload transfer from a non-`Drop` enum into `Variant(binding)` during `match`, as specified in §6.2; this does not permit arbitrary place projections or field moves.
- `&T` is shared; `&mut T` is exclusive.
- Reborrows suspend conflicting parent access for the child borrow's active region.
- References cannot outlive referents.
- Borrow checking is place-sensitive and control-flow-sensitive, with non-lexical lifetimes for the documented subset.
- User-defined `Drop` runs before recursively dropping fields in reverse declaration order.
- Assignment to an initialized place drops the old value before installing the new value.
- By-value parameters are owned by the callee and dropped on normal exit unless moved onward.
- Panic/trap aborts the process; no pending destructors run during panic.

## 8. Lifetimes

### 8.1 Syntax

Lifetimes use `'name`; `'static` denotes data valid for the entire process. Lifetime parameters may appear on function declarations and reference types in function parameters/returns. They are not first-class values.

### 8.2 Elision

The following deterministic rules apply:

1. Every elided reference parameter receives a distinct fresh input lifetime.
2. If exactly one distinct input lifetime appears among all reference parameters, an elided reference return receives that lifetime.
3. If the function is an inherent/trait method with receiver `&self` or `&mut self`, an elided reference return receives the receiver lifetime, provided no explicit output lifetime is written. A by-value `self` receiver does not supply an output lifetime.
4. Otherwise an elided reference return is an error and must name its source lifetime explicitly.
5. No lifetime is inferred to be `'static` except for static data and string literals.
6. Explicit lifetime arguments at call sites are inferred; explicit turbofish lifetime arguments are not required in v1.

Examples:

```text
fn identity<'a>(x: &'a i32) -> &'a i32 { x }
fn first(x: &i32) -> &i32 { x }       // valid: one input reference lifetime
fn choose(x: &i32, y: &i32) -> &i32  // invalid: ambiguous output lifetime
```

### 8.3 Lifetime restrictions

- References may be local variables, function parameters, function returns and closure captures under the closure rules. A fat reference's data pointer and length form one indivisible reference carrier with one region/loan identity.
- Reference-typed values may be stored only as standalone locals, function parameters/returns and explicitly permitted closure captures. They are forbidden as field, element or component types/values of source structs, enums, tuples and arrays in v1; this restriction also excludes reference elements in `String`, `Vec` or other library aggregates. Compiler-generated closure environments are the sole aggregate-storage exception.
- Reference values cannot be stored in global storage or heap-allocated user aggregates.
- A function may return a reference only if its explicit/elided lifetime contract ties it to an input reference or `'static` data.

## 9. Evaluation and control-flow semantics

- All subexpressions, function arguments and aggregate fields evaluate left-to-right.
- `if` and `match` are expressions. `while` and `loop` produce `unit`; `break` and `continue` affect the innermost loop.
- `&&` and `||` short-circuit.
- Assignment evaluates the place address once, then the RHS, then performs the assignment/drop semantics. An array list literal evaluates each element left-to-right; `[e; N]` evaluates `e` once even when `N == 0`, requires a `Copy` element type, then copies the value into each element (or discards it for zero length).
- Function calls evaluate the callee expression first, then arguments left-to-right.
- Built-in indexing is defined only for a fixed-array place (including through a shared/mutable reference to that array) and a slice reference `&[T]`/`&mut [T]`. It is not defined for `str`, `String`, `Vec<T>`, raw pointers or arbitrary user types; use `as_bytes`, `as_slice`, `as_mut_slice`, `get` or `get_mut` as applicable. The base expression is evaluated once before the index expression; the index expression is evaluated once and must have type `usize` (an unsuffixed integer literal may infer as `usize` from this context). A runtime bounds check proves `index < array_length` or `index < slice_length` before element address formation. Indexing denotes an element place. A `Copy` element read copies; a by-value read of a non-`Copy` element is rejected as an unsupported partial move (`E0403`). Borrowing an element and assigning through a mutable array/slice place are permitted subject to ordinary mutability and borrow rules. `str` has no direct index operation because UTF-8 byte indexing would not in general produce a Unicode scalar boundary; use `as_bytes()[i]` for byte access.
- `panic` and runtime traps abort. No unwinding or destructor execution on panic.
- Function return executes all required normal-exit drops in reverse declaration/scope order.

## 10. Integer and conversion semantics

### 10.1 Integer arithmetic and casts

- Signed and unsigned integer binary `+`, `-`, `*`, `/` and `%` are checked; overflow traps. Division by zero and signed minimum divided by `-1` trap. Unary `-` is defined only for signed integers and floating-point values; applying it to an unsigned integer is a type error. The signed minimum literal is accepted when a unary minus is directly applied to the corresponding positive magnitude (for example `-128i8`); the compiler must form the negative constant before range-checking that special literal. A positive out-of-range literal remains an error.
- Every integer type exposes compiler-known, non-overridable methods `wrapping_add(self, rhs: Self) -> Self`, `wrapping_sub(self, rhs: Self) -> Self`, `wrapping_mul(self, rhs: Self) -> Self` and `wrapping_neg(self) -> Self`. They perform modulo-2^N bit-vector arithmetic. These methods do not allocate, trap or invoke user code; the compiler lowers them directly to the corresponding wrapping SSA opcodes. The methods are available for signed and unsigned integer types.
- Bitwise `& | ^ ~` operate on fixed-width integer bit patterns.
- Shift operators require an integer left operand and an exactly `u32` right operand (an unsuffixed literal may infer as `u32` from this context). The count must be in `[0, bit_width)` or the operation traps; the full `u32` count is checked before any narrowing or machine shift. Left shift discards shifted-out bits. Signed right shift is arithmetic; unsigned right shift is logical.
- Signed division truncates toward zero; remainder has the sign of the dividend.
- An explicit integer-to-integer cast `x as T` is always permitted between integer types. Widening sign-extends signed sources and zero-extends unsigned sources. Narrowing retains the low destination-width bits. Equal-width signedness conversion preserves the bit pattern. These casts do not trap.

### 10.2 Floating-point conversions

- Float-to-integer casts truncate toward zero and trap if the truncated result is not representable; NaN and infinities trap. The destination signedness controls the representable range.
- Integer-to-float and `f32`/`f64` conversion follow IEEE-754 round-to-nearest, ties-to-even behavior. These conversions do not trap.

### 10.3 Character conversions

- An explicit integer-to-`char` cast `x as char` is checked. It succeeds only when the mathematical integer value is in `[0, 0x10FFFF]` and is not in the surrogate range `[0xD800, 0xDFFF]`; otherwise it traps with `InvalidChar`. This rule applies to signed and unsigned integer sources.
- An explicit `char as u32` cast returns the Unicode scalar value and is lossless. No other `char`-to-integer cast is defined in v1.

### 10.4 Function-item-to-function-pointer casts

- A named internal function item may be converted to a private-language function pointer only by an explicit cast, for example `let p: fn(i32) -> i32 = increment as fn(i32) -> i32;`.
- The target function-pointer signature must exactly match the function's monomorphic parameter and result types, including `unsafe` qualification. A safe function item may cast only to a safe function-pointer type; an unsafe function item may cast only to an unsafe function-pointer type. Calling an unsafe function pointer requires an `unsafe` block.
- A generic function item is monomorphized by inference from the target function-pointer type; explicit generic arguments/turbofish are not supported. Ambiguous or underconstrained casts are rejected.
- Extern `"C"` function items, closures (including non-capturing closures), and function pointers cannot be converted between private-language and C calling conventions. Function-pointer casts do not reinterpret, change calling convention or otherwise adapt a signature.

### 10.5 Raw-pointer conversions

The only source-level pointer/reference conversions in v1 are the following explicit `as` conversions. Raw pointers cannot be converted into references; references may be exposed as raw pointers only through the safe conversions listed below.

- For a sized data type `T`, `&T as *const T` and `&mut T as *mut T` are safe reference-to-raw conversions. `&mut T as *const T` is also safe because it only weakens access capability. These operations preserve the referent address and do not extend the source reference's validity; the resulting raw pointer may not be used after the source borrow's validity ends unless a separate unsafe contract establishes validity. Fat references `&str`, `&[T]` and `&mut [T]` cannot be cast to raw pointers in v1 because raw fat-pointer types are not supported.
- For a sized data type `T`, `*mut T as *const T` is a safe qualifier weakening when the pointee type is unchanged. It lowers through `ptr.qualify`. No other raw-pointer qualifier change is safe.
- A raw-pointer cast that changes the pointee type, removes `const`, or otherwise changes the pointer qualifier is permitted only inside `unsafe { ... }`. This includes casts between `*const unit`/`*mut unit` and typed raw pointers. The only supported opaque-void-pointer pointee is `unit`; all other raw-pointer pointees must be sized data types with a defined v1 layout. Raw pointers to `str`, `[T]`, `never` or function types are not supported. Such casts preserve the pointer bit pattern but establish no alignment, allocation, initialization, aliasing, lifetime or dereference validity. Those preconditions remain the unsafe caller's responsibility.
- A raw pointer may be converted to `usize`, and `usize` may be converted to a raw pointer, only by an explicit `as` cast inside `unsafe { ... }`. The conversion preserves the 64-bit address bit pattern. Integer-to-pointer conversion creates no compiler-proven allocation provenance; pointer-to-integer-to-pointer round trips do not promise to recover provenance or make dereference valid. Other integer types cannot be cast directly to or from pointers in v1.
- `null` may be used where an expected raw-pointer type is available; it is not a numeric zero cast. Function pointers and data pointers cannot be converted to one another. Pointer casts never change a function calling convention.

`ref.to.raw` implements the safe reference-to-raw cases; `ptr.qualify` implements only `*mut T` to `*const T` with identical `T`; `ptr.reinterpret.unsafe` implements the unsafe raw-pointer reinterpretations; `ptr.to.int.unsafe` and `int.to.ptr.unsafe` implement only pointer/`usize` conversions. Constant evaluation uses exactly the same integer, floating-point and character conversion rules; pointer casts are not permitted in compile-time evaluation. Any cast not explicitly defined in §§10–11 is rejected.

## 11. Floating-point semantics

- `f32` and `f64` use IEEE-754 formats and round-to-nearest, ties-to-even in the supported default environment.
- NaNs, infinities and signed zero are observable. `==` is false for NaN; `!=` is true; ordered comparisons are false when either operand is NaN.
- No reassociation, no assumption that NaNs/infinities are absent, no signed-zero elimination and no FMA contraction if any changes observable results.
- Dynamic rounding-mode changes, observable FP status flags and explicit fast-math are excluded in v1.

## 12. Memory, pointers and layout

### 12.1 Pointer safety and unsafe contexts

- Safe references are non-null, aligned, initialized and valid for their complete borrow region. Thin references are one machine word; slice/string references are the two-word fat references defined in §5.2.
- The language is safe by default. An unsafe operation is permitted only lexically inside an `unsafe { ... }` block. The block establishes unsafe context for its contained statements and tail expression only; it does not change types, lifetime rules, ownership rules or the required validity preconditions. The v1 unsafe-operation set is exhaustive: calling an `unsafe fn` or unsafe function pointer; calling any foreign import; dereferencing a raw pointer; performing raw-pointer offset arithmetic; performing a raw-pointer cast that changes pointee type or qualifier, except the safe `*mut T` to `*const T` weakening; converting a raw pointer to or from `usize`; and invoking a standard-library/intrinsic operation explicitly declared unsafe. Safe raw-pointer operations are limited to construction of `null`, copying/assignment, and equality/inequality comparison of exactly compatible pointer types. Any future unsafe operation must be added to this list and its conformance matrix before implementation. An unsafe operation outside an `unsafe { ... }` block reports `E0410`.
- Declaring a function `unsafe fn` marks calls to that function as unsafe; it does not implicitly make the function body an unsafe context. Unsafe operations inside an unsafe function body must still appear in an explicit `unsafe { ... }` block. This avoids silently granting unsafe privileges to every statement in the body.
- Every unsafe operation documents its caller-side preconditions. For raw-pointer dereference these include non-nullness, correct alignment, a live allocation, initialized readable bytes for a read, writable storage for a write, and a valid in-bounds object location. For pointer offset, the result must remain within the same allocation or one-past; dereferencing one-past is invalid. Violating these preconditions is undefined behavior, not a language-defined trap. The compiler must not infer validity from pointer bits alone.
- Raw pointers may be null. There is no pointer `+`/`-` operator in the source language; the core library exposes explicit unsafe `ptr_offset` helpers. Ordering unrelated pointers is undefined and rejected in safe code. `*const unit` and `*mut unit` are opaque FFI void pointers only: they may be null, passed to/received from C and compared for equality, but cannot be dereferenced or offset. Converting one to a typed data pointer requires an explicit unsafe cast and caller-supplied validity preconditions.
- Direct foreign imports (`extern "C" fn ...;`) and declarations inside `extern "C" { ... }` are always unsafe to call, even if their declaration omits the optional `unsafe` keyword. A C-exported language function with a body has the call safety declared by its `unsafe` prefix. The C caller is outside the language's static safety guarantee. `unsafe` on a foreign-import declaration is redundant documentation only; it does not make a foreign function safe to call when omitted, nor does it relax the explicit-block requirement.
- Safe code cannot perform unaligned access. No unions, packed structs, bitfields, volatile operations, atomics or inline assembly in v1.

### 12.2 Layout on initial target

- Little-endian, 64-bit pointers.
- `bool`: size/alignment 1/1; valid values 0 and 1.
- `iN/uN`: size `N/8`, alignment `N/8` for N in {8,16,32,64}; `isize/usize`: 8/8.
- `f32`: 4/4; `f64`: 8/8; `char`: 4/4.
- Raw thin pointers and references to sized types: 8/8. Slice/string references: 16/8.
- `unit`: size 0/alignment 1; not addressable. `*const unit`/`*mut unit` are ordinary 8-byte opaque pointers and do not create a `unit` object. `never`: no layout.
- Struct fields use declaration order, natural alignment and padding; struct alignment is maximum field alignment, size rounded up to that alignment. An empty language struct has size 0 and alignment 1; it remains a distinct non-`unit` type and receives a non-null, suitably aligned address token when borrowing, ABI passing or `Drop` requires one. The language does not guarantee distinct physical addresses for distinct zero-sized values; raw-pointer equality therefore does not establish logical object identity for zero-sized pointees. Borrow checking tracks logical places/loans, not pointer-bit uniqueness. No byte load/store is permitted for a zero-sized object. Empty structs are not eligible for `#[repr(C)]`.
- Arrays are contiguous, size is `N * sizeof(T)`, alignment is `alignof(T)`. Element types with size zero (including `unit`) are rejected; a zero-length array `[T; 0]` is permitted for non-zero-sized `T` and has zero size/alignment `alignof(T)`, with no element drop calls.
- Tuple layout is the layout of an anonymous struct in field order.
- Enum layout: 32-bit discriminant at offset zero; payload begins at the next offset satisfying max payload alignment; payload storage is sized/aligned for the largest payload; total size rounded to enum alignment. No niche optimization is guaranteed.
- `repr(C)` is valid only on non-generic, non-empty structs. Its fields may be supported C-compatible scalar types, raw pointers, fixed arrays of C-compatible fields or nested `repr(C)` structs; `unit`, `never`, `char`, references, slices, enums and non-C-compatible fields are rejected. Layout follows the selected target C ABI. It does not imply C-compatible by-value passing; FFI structs are passed by pointer only in v1.
- Layout is deterministic and versioned. Compiler layout dumps expose size, alignment and field offsets.

## 13. Functions, closures and generics

- Functions, recursion, private-ABI function pointers, structs/enums and module privacy are supported. C function-pointer values are not supported.
- Generic functions and nominal types use monomorphization, with cycle detection, recursion-depth and code-size limits.
- Trait method dispatch is static.
- Non-capturing closures and explicit `move` closures are supported; any closure that references an outer local must use `move`, otherwise the compiler diagnoses implicit capture. Captures are ordered by first lexical use in the closure body. A `move` closure captures every referenced outer local by value (copying `Copy` values and moving non-`Copy` values). Capturing `&mut T` is rejected in v1; capturing a shared reference is allowed only while its referent lifetime remains valid.
- Closure capability is inferred from its body: `Fn` when captures are only read, `FnMut` when captured state is mutated through the environment (only a captured `var` may be mutated), and `FnOnce` when a non-`Copy` capture is moved out. Calling `Fn` shared-borrows the environment; `FnMut` exclusively borrows it and requires a mutable closure binding; `FnOnce` consumes it. The generated environment is an address-only aggregate.
- Closure invocation syntax is ordinary call syntax. Closure types may be passed to generic functions under matching callable bounds but may not be stored in user aggregates/collections or returned in v1. Closure lifetime/ownership follows captured values.
- `for`, async/await, dynamic dispatch and async runtime are excluded.

## 14. Modules and compilation

### 14.1 Module identity and file loading

- The root source file is supplied explicitly to `langc`. If it has no `module` header, its module identity is the package root module `crate`. If it declares `module a::b;`, that exact path is its module identity; the root file is still the explicitly supplied root and is not required to reside under `--module-root`.
- Every non-root source file loaded as a module must begin with `module a::b;`. Its declared path must exactly match the path used to locate it under `--module-root`: `a::b` maps to `a/b.lang`. A missing header or mismatched path is `E0204`.
- Module files are loaded on demand from external-module prefixes in `use` declarations. For `use a::b::Item`, the module path is exactly all segments except the final segment (`a::b`) and the final segment is always an item name; the compiler resolves/loads that exact module path from bundled modules or `--module-root`, validates the module header and recursively visits its imports. It never reinterprets the final item segment as a module to resolve an ambiguous import. This produces a package module graph before body-level name resolution.
- The compiler must not search the process working directory, source-file directory or ambient include paths as fallbacks. The only search root for non-bundled modules is the explicit `--module-root`; the root source itself is the one exception because it is named directly. `--module-root` is optional when the package imports only the root module and bundled standard-library modules. If a non-bundled module is imported and `--module-root` is absent, the module file is unresolved and the compiler reports `E0204`.
- Duplicate module identities, missing module files, module-header mismatch and import cycles are errors. Function recursion is permitted. The module graph is deterministic and traversed depth-first in lexicographic import-path order for diagnostics and build inputs.

### 14.2 Import and qualified-name resolution

- `use path [as alias];` imports exactly one public declaration (function, const, struct, enum or trait) from another module into the current module's unqualified import namespace. It never imports a module namespace. The path must contain at least one module segment followed by exactly one final item segment. The final segment is always the item name; every preceding segment is the exact module path. Importing a module alone is rejected with `E0201`. `use core::Result;` therefore imports the public `Result` enum declared in bundled module `core`.
- The exact module prefix must resolve to a loaded/bundled module and the final segment must name one declaration in that module. A non-bundled module file that cannot be located or loaded is `E0204`; once the module is loaded, a missing final declaration/item is `E0201`. Importing a private declaration from another module is `E0203`. For qualified paths outside `use`, the resolver uses the longest loaded module prefix followed by a declaration/associated variant as described below.
- The local name is the alias when present, otherwise the imported item's final segment. A duplicate local binding, two imports that resolve to the same local name, or an import that conflicts with a declaration in the same module is `E0202`. There are no glob imports, `self`/`super` imports, re-exports or module aliases in v1.
- Unqualified name resolution order is: innermost local/parameter scope, current-module declarations, then explicit imports. A local/parameter may shadow an imported item; a declaration/import collision in the module namespace is an error. `Self` and `self` retain the special method meanings in §3 grammar notes.
- A qualified path in a type, expression, trait or pattern position is resolved in this order. First, the resolver selects the longest prefix that is an exact loaded/bundled module path; the next segment names a declaration in that module, and an optional final segment may name an enum variant or an inherent associated function. A cross-module declaration must be `pub`; same-module private access is permitted. If no module prefix applies, the first segment is resolved through local/parameter scope, current-module declarations and explicit imports; when it names an enum type, the next and final segment may name one of that enum's variants. Thus `use core::Result;` permits `Result::Ok(value)`, while `core::Result::Ok(value)` uses the module-qualified form. Enum patterns and constructors must name the enum and variant (`Result::Ok`, `Result::Err(value)`); bare variant names are not imported or implicitly resolved. In expression-call position, `Type::name(args)` may resolve to a receiver-less inherent associated function; a receiver method cannot be invoked with type-qualified syntax in v1. Qualified access does not create an import binding. The `use` statements are what cause non-bundled modules to be loaded.
- Top-level functions are not overloaded: two functions with the same name in one module are a duplicate declaration (`E0202`), regardless of signature.

### 14.3 Package boundary

A package is compiled in one compiler invocation for v1. Generic definitions are available to the monomorphizer. Separate compilation and stable generic binary interfaces are deferred. `pub` declarations are externally visible to imported modules; unmarked declarations are module-private. Fields are private unless `pub`.

## 15. Standard-library boundary

The bundled module map is fixed and there is no implicit prelude:

- `core`: `Option`, `Result`, `Eq`, `Ord`, `panic`, `assert`, pointer-offset intrinsics.
- `alloc`: public items `AllocError`, `String` and `Vec`; `Allocator` is an internal, non-importable implementation detail.
- `io`: public items `IoError`, `File`, `stdout_write` and `stderr_write`.
- `fmt`: primitive formatting interfaces/functions.
- `math`: the documented scalar math wrappers.

Import examples: `use core::Result;`, `use alloc::Vec;`, `use io::File;`. The bundled module paths `core`, `alloc`, `io`, `fmt` and `math` are reserved and cannot be redefined or shadowed by package modules. An `as Alias` clause renames only the imported final item in the current module; it does not rename a module path. Public symbol names remain ordinary item names and follow the import collision rules in §14.2.

Required core facilities: `Option<T>`, `Result<T,E>`, `String`, `str`, `Vec<T>`, the internal allocator interface, basic formatting, assertions, stdout/stderr and basic file I/O. `Vec<T>` requires a non-zero-sized element type in v1; `Result<(), E>` and other enum unit payloads are supported. The platform shim is implemented in C++20 and exports a stable `extern "C"` ABI. Hash maps, networking, threading and broad math libraries are not release blockers.

## 16. Hosted program entry point

A hosted executable requires exactly one source-level entry function in the root module. This is the only source entry-point contract; no implicit `main` synthesis or imported-module entry-point lookup is permitted:

```text
fn main() -> unit { ... }
// or
fn main() -> i32 { ... }
```

The entry function must be a non-generic, non-`extern`, safe function named exactly `main`, declared in the root source module, with no parameters and result exactly `unit` or `i32`. It may be private or `pub`; it is not overloadable. An imported module's `main`, an unsafe function, a generic function, a function with parameters, or a function with any other result type does not satisfy the entry-point contract. The function is an ordinary language function with the private language ABI; it is not itself the platform process entry symbol.

For `build --emit=exe` and `run`, the compiler emits a C ABI `int main(int argc, char** argv)` wrapper that calls the mangled language entry function. `argc`/`argv` are not exposed to the language in v1. If the language function returns `unit`, the wrapper returns zero; if it returns `i32`, the wrapper returns that value. Linux process status is the low eight bits of the returned integer, as defined by the host process interface. The wrapper is emitted only for executable output; `--emit=obj`, `--emit=asm` and IR output do not require or synthesize it. The `test` command emits its own test-dispatch process entry and does not require a source `main`. When executable output is requested but no eligible root entry function exists, or the root `main` has an ineligible signature, report `E0604`. Duplicate declarations remain `E0202`.

## 17. Reference evaluator

Implement a tree-walking evaluator over typed HIR for the deterministic v1 core. It is a correctness oracle, not a production execution backend. It must implement integer, FP, evaluation order, ownership-visible move behavior, matching, control flow, panic and `Drop` semantics consistently. If an operation is unsupported by the evaluator, reject it in evaluator mode; do not approximate.

## 18. Explicit exclusions

No macros, operator overloading, top-level function overloading, const functions (`const fn`), user-defined literal suffixes, default arguments, variadic functions, exceptions/unwinding, destructors during panic, GC, atomics, language threading, async/await, `for`, match guards, nested/OR/range patterns, struct patterns, general partial moves (the active-payload transfer in §6.2 is the sole exception), user-defined `Copy`, reference-bearing source aggregates (structs, enums, tuples and arrays; compiler-generated closure environments are the sole exception), dynamic trait objects, associated types, specialization, const generics, unions, packed structs, volatile, inline assembly, SIMD language types or multi-target support in v1.

## 19. Language conformance suite

Every grammar production and semantic rule must have:

- At least one accepted positive program.
- At least one rejected negative program where applicable.
- Integer casts across every signedness/width pair, float conversion boundaries, `int as char` at zero, maximum scalar, surrogate boundaries and out-of-range values, `char as u32`, function-item-to-function-pointer casts including `unsafe` mismatch and extern-C rejection, safe reference/raw-pointer conversions and qualifier weakening, unsafe pointer reinterpretation across pointee/qualifier combinations, `*const unit`/`*mut unit` conversions, `usize`/pointer bit conversions, and rejection of non-`usize` integer/pointer casts or function/data-pointer casts.
- Numeric lexical cases include `1f32`, `1f64`, `1.0`, `1e3`, `1.0e3`, and rejection of malformed suffixes/separators; match scrutinee evaluation exactly once; `Copy` payload copy; non-`Copy` payload move; wildcard payload retention/drop; unit payload binding without storage; user-`Drop` enum wildcard matching with exactly one destructor call; and rejection of user-`Drop` payload extraction.
- Unsafe-context matrix: raw dereference, pointer offset/reinterpretation, integer-pointer conversion, unsafe function calls and direct/block FFI imports are rejected outside `unsafe { ... }` with `E0410`; the same operations are accepted inside an unsafe block when their types are valid. An `unsafe fn` body does not itself authorize unsafe operations; an explicit nested unsafe block is required.
- String/slice matrix: string literals have `&'static str` type, UTF-8 byte length, immutable non-NUL-terminated storage and static lifetime; string literal pooling does not create a source identity guarantee. Test `&[T; N]` → `&[T]` and `&mut [T; N]` → `&mut [T]` context-directed coercions, 16-byte fat-reference layout, pair preservation through locals/branches/calls/returns, and empty-slice length zero.
- Indexing matrix: array/slice base and index evaluate once in order; index type is `usize`; bounds failure traps before address formation; Copy element reads copy; non-Copy by-value element reads fail with `E0403`; mutable element assignment and shared/exclusive element borrows are checked. `str`, `String`, `Vec<T>` and raw-pointer indexing are rejected.
- Module/import matrix: module header/file-path agreement, longest-prefix module resolution, item-only imports, public/private import behavior, aliases, duplicate aliases, qualified names, missing modules, module-only imports and import cycles.
- Return annotation matrix: public functions, trait methods and externally visible C-export definitions require explicit result annotations; private non-recursive functions may infer; recursive inference is rejected; body-less C imports default to `unit` when `->` is absent; the built-in Drop method retains its exact implicit-unit special form.
- Formatter trivia tests preserve every comment's text and source order, including leading, trailing, block and end-of-file comments; tuple projection tests verify that the parser consumes the ordinary `INTEGER` token only when it is an unsuffixed decimal digit sequence.
- Hosted root `main` acceptance/rejection matrix and `unit`/`i32` process-status mapping.
- Constant-evaluation positive/negative tests: dependency order, repeated references preserving item identity, addressable non-`unit` constants, non-addressable `unit` constants, rejected calls/allocations/references, cycle detection, non-constant branches, and compile-time traps.
- Array construction tests: list elements evaluate left-to-right; `[e; N]` evaluates `e` exactly once for both positive and zero `N`, copies exactly `N` values, and rejects non-`Copy` element types. Include side-effect counters to prove the `N == 0` evaluation rule.
- Empty-struct layout and address-token tests: size 0/alignment 1, distinct from `unit`, with and without `Drop`; reject `#[repr(C)]` on an empty struct.
- Duplicate top-level function declarations with differing signatures are rejected as `E0202`; there is no overload resolution.
- A golden diagnostic for expected errors.
- Reference-evaluator expected output or expected trap behavior.
- Cross-backend test once a backend supports the feature.

Required semantic fixtures include integer boundaries, all checked-overflow operations, wrapping operations, shift boundaries, division edge cases, cast boundaries, NaN/signed-zero comparisons, evaluation order, short-circuiting, pattern exhaustiveness, move/use-after-move, aliasing borrows, reborrows, loop NLL, destructor order, generic monomorphization and closure move captures.
