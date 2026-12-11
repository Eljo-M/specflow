# SpecFlow

**Zero-Dependency C++20 Bytecode Compiler, SSA Optimizer, Static PII-Taint & Physical-Unit Verifier, and Gas-Metered Virtual Machine**

Author: Eljo Mustafaj ([github.com/Eljo-M/specflow](https://github.com/Eljo-M/specflow))
License: MIT (2026)

---

SpecFlow is a statically verified policy language and execution engine written in pure C++20 with zero external dependencies. It is designed for high-stakes decision logic such as clinical medication dosing and financial aid disbursement, where two classes of bugs cause catastrophic real-world harm:

1. **Physical and financial unit confusion** (for example, adding `mg` and `mcg` or passing `USD` where `cents` is expected).
2. **Silent PII leakage** (for example, emitting patient identifiers to public logs or leaking sensitive boolean predicates through conditional branches).

SpecFlow eliminates both classes of errors at compile time with zero runtime overhead, lowers verified programs to a Three-Address / SSA-style IR, optimizes them across fixed-point passes, and executes compact register bytecode inside a deterministic, gas-metered virtual machine with step-by-step execution tracing.

## Architecture

```
Source (.sf)
   |
   v
[Lexer + Pratt/Recursive-Descent Parser]  -> SourceSpan caret diagnostics (file:line:col)
   |
   v
[Static Type, Dimensional-Unit & PII-Taint Checker]
   |-- Algebraic dimensional analysis (mg/kg * kg -> mg; rejects mg + mcg & USD vs cents)
   |-- Two-point security lattice (@public < @pii) with explicit + implicit (PC-label) flow tracking
   v
[Three-Address / SSA-Style IR + Fixed-Point Optimizer]
   |-- Store-to-Load Forwarding
   |-- Constant Folding, Constant Propagation & Copy Propagation
   |-- Algebraic Simplification (x+0, x*1, x*0, x-x, boolean identities)
   |-- Common Subexpression Elimination (CSE) with commutative normalization
   |-- Dead Code Elimination (DCE) & Unreachable Block Elimination
   v
[Register Bytecode Compiler + Gas-Metered VM]
   |-- Compact register-frame ISA with deterministic per-instruction gas accounting
   |-- Step-by-step execution trace recorder for time-travel inspection
   |-- Independent Tree-Walking Reference Interpreter for 1,000-program differential fuzzing
```

## Compile-Time Safety Examples

### 1. Blocking Medical Dosing and Currency Unit Mismatches

Running `specflow check examples/unit_mismatch_rejected.sf`:

```text
examples/unit_mismatch_rejected.sf:13:35: error[E2101]: unit mismatch in '+': cannot combine 'mg' and 'mcg'
   |
13 |     let unsafe_total: float<mg> = bolus + infusion;
   |                                   ^~~~~~~~~~~~~~~~
  = hint: use convert<mg>(...) to explicitly align units
examples/unit_mismatch_rejected.sf:17:44: error[E2101]: unit mismatch for argument 1 of 'charge_cents': expected 'int<cents>', got 'int<USD>'
   |
17 |     let charged: int<cents> = charge_cents(fee_usd);
   |                                            ^~~~~~~
```

### 2. Blocking Direct and Implicit PII Leaks

Running `specflow check examples/pii_leak_rejected.sf`:

```text
examples/pii_leak_rejected.sf:16:17: error[E2204]: PII leak blocked: cannot pass @pii value of type '@pii str' to @public sink 'emit_public'
   |
16 |     emit_public(rec.ssn);
   |                 ^~~~~~~
  = hint: wrap the value in redact(...) before emitting to a @public sink
examples/pii_leak_rejected.sf:21:9: error[E2202]: implicit PII flow violation: cannot assign to @public target 'risk_flag' inside @pii-tainted branch or loop
   |
21 |         risk_flag = 1;
   |         ^~~~~~~~~~~~~~
  = hint: control-flow dependency on @pii data would leak information
```

### 3. Verified Pediatric Dosing Policy

```text
$ ./build/specflow run examples/pediatric_dosing.sf --dump-ir
=== IR BEFORE OPTIMIZATION (69 instructions, 5 blocks) ===
...
=== IR AFTER OPTIMIZATION (48 instructions, 5 blocks, 30.4% reduction) ===
  store->load forwarded: 14, const folded: 0, alg simplified: 0, CSE: 0, DCE: 21, unreachable blocks: 0
...
[PUBLIC] patient=[REDACTED]
[PUBLIC] mrn=[REDACTED]
[PUBLIC] 337.5
[PUBLIC] 337500
[PUBLIC] 10.546875
exit=0 gas=48 insts=46
```

## Measured Benchmarks

Measured on Intel Xeon Platinum 8481C (`x86_64`), GCC 12.2.0 (`-std=c++20 -O3`), CMake 3.25.1. See [BENCHMARKS.md](BENCHMARKS.md) for full methodology and breakdown.

- **Full-Pipeline Compilation Throughput** (Lex + Parse + Type/Unit/Taint Check + IR Lower + SSA Optimize + Bytecode Compile): **382.6 KLOC/sec** (669.2 us per 256-line multi-function policy).
- **Gas-Metering Overhead**: **< 1%** (42.37 ms unmetered at 75.5 MIPS vs. 42.14 ms gas-metered at 75.9 MIPS on a 3.2M-instruction loop).

| Workload | IR Insts (Reduction) | Tree-Walk | Unopt VM | Opt VM | Opt vs. Unopt | Opt vs. Tree-Walk |
| :--- | :---: | :---: | :---: | :---: | :---: | :---: |
| Pediatric Dosing (50k) | 70 -> 42 (40.0%) | 44.90 ms | 24.89 ms | 11.21 ms | 2.22x | 4.01x |
| Aid Ledger (50k) | 54 -> 36 (33.3%) | 30.47 ms | 19.93 ms | 12.39 ms | 1.61x | 2.46x |
| Recursive Fib(24) | 25 -> 19 (24.0%) | 67.02 ms | 44.08 ms | 29.19 ms | 1.51x | 2.30x |

## Build, Test & Verify

Requirements: C++20 compiler (`g++ 12+`) and CMake `3.25+`. Zero external packages.

```bash
# Release build (-std=c++20 -O3 -Wall -Wextra -Wpedantic, 0 warnings) + CTest
make test

# AddressSanitizer + UndefinedBehaviorSanitizer build + full test suite
make asan

# Run benchmark suite
make bench

# Run CLI on included policies
./build/specflow run examples/pediatric_dosing.sf --dump-ir
./build/specflow run examples/aid_disbursement.sf --trace
./build/specflow check examples/pii_leak_rejected.sf
./build/specflow check examples/unit_mismatch_rejected.sf
```

## Verification Suite

- `test_compiler`: 16 unit tests covering dimensional algebra, lexer diagnostics, parser disambiguation (`10 < x` vs `10<kg>`), unit mismatch rejection, and direct/implicit PII taint rejection.
- `test_ir_vm`: 12 integration tests covering constant folding, CSE, algebraic simplification, dead branch elimination, gas-limit enforcement on infinite loops, execution tracing, struct value semantics, recursion, and all 4 example policies.
- `test_fuzzer`: 1,000-program differential fuzzer verifying exact output and status equivalence across **Tree-Walking Interpreter == Unoptimized VM == Optimized VM** (32.9% average IR instruction reduction across randomized control flow and arithmetic).
- All 3 CTest targets pass 100% under both Release (`-O3`) and `-fsanitize=address,undefined`.

## Repository Layout

- `include/specflow/` & `src/`: Core compiler, static verifier, SSA IR optimizer, bytecode compiler, gas-metered VM, reference tree-walker, and CLI driver.
- `examples/`: Real-world clinical dosing, financial aid disbursement, and compile-time rejected unsafe policies.
- `tests/`: Zero-dependency unit tests, integration tests, and 1,000-program differential fuzzer.
- `benchmarks/`: Reproducible benchmark binary (`specflow_bench`).
- `POSTMORTEMS.md`: Three engineering postmortems documenting real compiler, unit-system, and taint-analysis bugs caught and fixed during development.
