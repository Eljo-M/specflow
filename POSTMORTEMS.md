# SpecFlow Engineering Postmortems

Three real compiler, static-analysis, and runtime bugs caught during the design, implementation, and differential fuzzing of SpecFlow, along with their root causes and permanent fixes.

---

## Postmortem 1: Implicit Control-Flow PII Leaks via Early Returns and Loop Side Effects

### Symptom
Early versions of the taint checker tracked explicit data-flow taint (`join(lhs.label, rhs.label)` on expressions and assignments) and rejected direct `emit_public(patient.ssn)`. However, a policy could still exfiltrate a `@pii bool` predicate bit-by-bit using control flow:

```text
fn leak_bit(secret: @pii bool) -> @public int {
    let out: @public int = 0;
    if (secret) {
        out = 1;           // Value '1' is @public, so naive data-flow taint missed this!
    }
    return out;
}
```

Similarly, placing `emit_public("tick")` inside `while (i < secret_n)` leaked the exact integer value of `@pii secret_n` through the number of emitted log lines.

### Root Cause
Data-flow taint alone only checks the label of the right-hand side value (`1` or `"tick"`), ignoring the security label of the control-flow predicate that decided whether the statement executes.

### Fix
Introduced a program-counter security label (`pc_taint_`) in `TypeChecker` (`src/typecheck.cpp`):
1. Entering `if (cond)` or `while (cond)` pushes `pc_taint_ = join_label(pc_taint_, cond_type.label)` and restores it on block exit.
2. Every variable initialization (`LetStmt`), assignment (`AssignStmt`), and return (`ReturnStmt`) computes `effective_taint = join_label(pc_taint_, value_type.label)` and rejects writes to `@public` targets (`E2202`) or returns from `@public` functions (`E2203`).
3. `emit_public(...)` explicitly rejects calls whenever `pc_taint_ == SecurityLabel::Pii` (`E2205`), closing both branch and loop side channels.

### Regression Tests
Added `reject_implicit_pii_branch_leak`, `reject_implicit_pii_while_emit_leak`, and `examples/pii_leak_rejected.sf`.

---

## Postmortem 2: Dimensional Cancellation vs. Scale Identity in Compound Clinical Units

### Symptom
In pediatric dosing, drug concentrations and weight-based dosing rates are expressed as `mg/kg`. When computing `Unit::divide(mg, kg)`:
- `mg` has mass exponent `+1` and scale `1/1000` (relative to `g`).
- `kg` has mass exponent `+1` and scale `1000/1`.
- Subtracting exponents yields `mass = 0`, which is dimensionally neutral.

An early unit check treated `dim.is_zero()` as equivalent to "unitless" (`float`), which accidentally allowed assigning `float<mg/kg>` directly to a plain `float` and failed to distinguish `mg/kg` (`scale = 1/1,000,000`) from `mcg/kg` (`scale = 1/1,000,000,000`) or dimensionless `1` (`scale = 1/1`).

### Root Cause
Conflating dimensional neutrality (`dim == {0,0,0,0}`) with unit identity (`dim == {0,0,0,0} && scale == 1/1`). In addition, computing rational scale multiplication without pre-reduction risked 64-bit integer overflow when multiplying/dividing compound units like `mg/kg/hr`.

### Fix
1. Defined `Unit::is_none()` strictly as `dim.is_zero() && scale.num == 1 && scale.den == 1`, while keeping `Unit::same_dimension()` as `dim == other.dim`.
2. Implemented `RationalScale::multiply` in `src/units.cpp` using cross-GCD pre-reduction (`g1 = gcd(|a.num|, |b.den|)`, `g2 = gcd(|b.num|, |a.den|)`) purely in standard C++20 `std::int64_t` (avoiding non-standard `__int128` extensions under `-Wpedantic`).
3. Verified that `(15.0<mg/kg>) * (20.0<kg>)` recovers exact `mg` (`dim = {1,0,0,0}, scale = 1/1000`) while `mg + mcg` and `mg == mcg` are rejected at compile time with diagnostic `E2101`.

### Regression Tests
Added `unit_dimensional_algebra`, `reject_mg_plus_mcg_without_conversion`, `reject_unit_comparison_mismatch`, and `accept_compound_unit_inference_and_convert`.

---

## Postmortem 3: Signed 64-Bit Overflow & Division-by-Zero Folding Divergence Under UBSan

### Symptom
During differential fuzzing of 1,000 randomized arithmetic programs under `-fsanitize=address,undefined`, two edge cases surfaced:
1. Randomized multiplications inside nested expressions overflowed signed 64-bit integers (`std::int64_t`), triggering UndefinedBehaviorSanitizer in both the IR constant folder and the VM/Tree-Walker.
2. Constant-folding `a / 0` or `INT64_MIN / -1` at compile time risked either a host `SIGFPE` crash during compilation or a semantic mismatch between the unoptimized VM (which traps with `VMStatus::DivisionByZero`) and the optimized VM.

### Root Cause
C++ treats signed integer overflow and `INT64_MIN / -1` as undefined behavior, whereas a deterministic VM must guarantee identical, well-defined semantics across constant folding, unoptimized bytecode, optimized bytecode, and the reference tree-walker.

### Fix
1. Standardized two's-complement wraparound arithmetic (`wrap_add`, `wrap_sub`, `wrap_mul`, `wrap_neg`) via unsigned `std::uint64_t` casts across `src/ir.cpp` (constant folder) and `src/vm.cpp` (both `VirtualMachine` and `TreeWalkInterpreter`).
2. Guarded `DivInt` and `ModInt` in the constant folder (`src/ir.cpp`) to skip folding whenever `rhs == 0` or `(lhs == INT64_MIN && rhs == -1)`, deferring traps to runtime so `TreeWalk == UnoptVM == OptVM` holds for every program.
3. Verified all 1,000 differential fuzz programs pass with zero UBSan or ASan findings.

### Regression Tests
`test_fuzzer` runs all 1,000 differential programs in CI under both `-O3` Release and `-fsanitize=address,undefined`.
