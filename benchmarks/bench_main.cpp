#include "specflow/ir.hpp"
#include "specflow/lexer.hpp"
#include "specflow/parser.hpp"
#include "specflow/source.hpp"
#include "specflow/typecheck.hpp"
#include "specflow/vm.hpp"

#include <chrono>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

namespace {

using Clock = std::chrono::steady_clock;

double elapsed_ms(Clock::time_point start, Clock::time_point end) {
    return std::chrono::duration<double, std::milli>(end - start).count();
}

std::string build_compile_throughput_program() {
    std::ostringstream oss;
    oss << "struct Patient {\n"
        << "  name: @pii str,\n"
        << "  mrn: @pii str,\n"
        << "  weight: float<kg>,\n"
        << "  age: int\n"
        << "}\n\n";
    for (int i = 0; i < 20; ++i) {
        oss << "fn policy_" << i << "(w: float<kg>, rate: float<mg/kg>, cap: float<mg>) -> float<mg> {\n"
            << "  let base: float<mg> = w * rate;\n"
            << "  let adj1: float<mg> = base + 0.0<mg>;\n"
            << "  let adj2: float<mg> = (w * rate) * 1.0;\n"
            << "  let bonus: float<mg> = convert<mg>(500.0<mcg>) + convert<mg>(500.0<mcg>);\n"
            << "  let total: float<mg> = (adj1 + adj2) / 2.0 + bonus;\n"
            << "  if (total > cap) {\n"
            << "    return cap;\n"
            << "  }\n"
            << "  return total;\n"
            << "}\n\n";
    }
    oss << "fn main() -> int {\n"
        << "  let p: Patient = Patient { name: \"Jane\", mrn: \"M1\", weight: 25.0<kg>, age: 8 };\n"
        << "  let r: float<mg> = policy_0(p.weight, 15.0<mg/kg>, 500.0<mg>);\n"
        << "  let s: @public str = redact(p.name);\n"
        << "  emit_public(s);\n"
        << "  emit_public(r);\n"
        << "  return 0;\n"
        << "}\n";
    return oss.str();
}

const char* kDosingBatchWorkload = R"(
fn main() -> int {
    let i: int = 0;
    let total_mg: float<mg> = 0.0<mg>;
    let rate: float<mg/kg> = 15.0<mg/kg>;
    let weight: float<kg> = 22.5<kg>;
    let max_cap: float<mg> = 500.0<mg>;
    while (i < 50000) {
        let d1: float<mg> = (weight * rate) + 0.0<mg>;
        let d2: float<mg> = (rate * weight) * 1.0;
        let d3: float<mg> = (weight * rate) - 0.0<mg>;
        let bonus: float<mg> = convert<mg>(250.0<mcg>) + convert<mg>(250.0<mcg>);
        let avg: float<mg> = (d1 + d2 + d3) / 3.0 + bonus;
        let clamped: float<mg> = min(avg, max_cap);
        total_mg = total_mg + clamped;
        i = i + 1;
    }
    if (total_mg > 0.0<mg>) {
        return 1;
    }
    return 0;
}
)";

const char* kAidLedgerWorkload = R"(
fn main() -> int {
    let i: int = 0;
    let acc: int<cents> = 0<cents>;
    let base: int<USD> = 1200<USD>;
    let dep: int<cents> = 25000<cents>;
    while (i < 50000) {
        let c1: int<cents> = convert<cents>(base) + 0<cents>;
        let c2: int<cents> = (dep * 2) * 1;
        let c3: int<cents> = (dep * 2) + 0<cents>;
        let grant: int<cents> = c1 + c2 + c3 - c2;
        acc = acc + (grant / 100);
        i = i + 1;
    }
    return convert<USD>(acc) / 1<USD>;
}
)";

const char* kFibWorkload = R"(
fn fib(n: int) -> int {
    let k: int = (n + 0) * 1;
    if (k <= 1) {
        return k;
    }
    return fib(k - 1) + fib(k - 2);
}

fn main() -> int {
    return fib(24);
}
)";

const char* kGasLoopWorkload = R"(
fn main() -> int {
    let i: int = 0;
    let acc: int = 0;
    while (i < 200000) {
        acc = acc + (i % 7) + 1;
        i = i + 1;
    }
    return acc;
}
)";

struct CompiledWork {
    specflow::Program prog;
    specflow::TypeChecker tc;
    specflow::OptStats stats;
    specflow::BytecodeProgram bc_unopt;
    specflow::BytecodeProgram bc_opt;

    CompiledWork(specflow::DiagnosticEngine& diag) : tc(diag) {}
};

void run_workload_bench(const std::string& name, const std::string& src) {
    specflow::SourceFile file(name + ".sf", src);
    specflow::DiagnosticEngine diag;
    specflow::Lexer lexer(file, diag);
    auto tokens = lexer.tokenize();
    specflow::Parser parser(std::move(tokens), diag);
    auto prog = parser.parse_program();
    specflow::TypeChecker tc(diag);
    if (!tc.check(prog)) {
        std::cerr << "Benchmark compile error in " << name << ":\n"
                  << diag.format_all(file);
        std::exit(1);
    }

    specflow::IRLowerer lowerer;
    auto ir_unopt = lowerer.lower(prog, tc);
    auto ir_opt = ir_unopt;
    specflow::IROptimizer opt;
    auto stats = opt.optimize(ir_opt);

    specflow::BytecodeCompiler bcc;
    auto bc_unopt = bcc.compile(ir_unopt);
    auto bc_opt = bcc.compile(ir_opt);

    specflow::VMConfig cfg;
    cfg.gas_limit = 50'000'000;
    cfg.enable_gas_metering = true;

    specflow::TreeWalkInterpreter tw;
    specflow::VirtualMachine vm;

    // Warmup
    auto r_tw = tw.run(prog, tc, "main", 50'000'000);
    auto r_unopt = vm.run(bc_unopt, "main", cfg);
    auto r_opt = vm.run(bc_opt, "main", cfg);

    if (!r_tw.return_value.equals(r_unopt.return_value) ||
        !r_tw.return_value.equals(r_opt.return_value)) {
        std::cerr << "Benchmark result mismatch in " << name << "!\n";
        std::exit(1);
    }

    constexpr int kRuns = 5;
    auto t0 = Clock::now();
    for (int i = 0; i < kRuns; ++i) {
        r_tw = tw.run(prog, tc, "main", 50'000'000);
    }
    auto t1 = Clock::now();
    for (int i = 0; i < kRuns; ++i) {
        r_unopt = vm.run(bc_unopt, "main", cfg);
    }
    auto t2 = Clock::now();
    for (int i = 0; i < kRuns; ++i) {
        r_opt = vm.run(bc_opt, "main", cfg);
    }
    auto t3 = Clock::now();

    double tw_ms = elapsed_ms(t0, t1) / kRuns;
    double unopt_ms = elapsed_ms(t1, t2) / kRuns;
    double opt_ms = elapsed_ms(t2, t3) / kRuns;

    std::cout << "| " << std::left << std::setw(22) << name
              << " | " << std::right << std::setw(4) << stats.insts_before << " -> "
              << std::setw(4) << stats.insts_after
              << " (" << std::fixed << std::setprecision(1) << std::setw(5)
              << stats.instruction_reduction_pct() << "%)"
              << " | " << std::setprecision(2) << std::setw(8) << tw_ms << " ms"
              << " | " << std::setw(8) << unopt_ms << " ms"
              << " | " << std::setw(8) << opt_ms << " ms"
              << " | " << std::setw(5) << (unopt_ms / opt_ms) << "x"
              << " | " << std::setw(5) << (tw_ms / opt_ms) << "x |\n";
}

} // namespace

int main() {
    std::cout << "=== SpecFlow Benchmark Suite ===\n\n";

    // 1. Compilation throughput (KLOC/sec)
    {
        std::string src = build_compile_throughput_program();
        specflow::SourceFile probe("bench_compile.sf", src);
        std::uint32_t lines = probe.line_count();
        constexpr int kCompileIters = 200;

        auto t0 = Clock::now();
        std::size_t total_bc_insts = 0;
        for (int i = 0; i < kCompileIters; ++i) {
            specflow::SourceFile file("bench_compile.sf", src);
            specflow::DiagnosticEngine diag;
            specflow::Lexer lexer(file, diag);
            auto tokens = lexer.tokenize();
            specflow::Parser parser(std::move(tokens), diag);
            auto prog = parser.parse_program();
            specflow::TypeChecker tc(diag);
            tc.check(prog);
            specflow::IRLowerer lowerer;
            auto ir = lowerer.lower(prog, tc);
            specflow::IROptimizer opt;
            opt.optimize(ir);
            specflow::BytecodeCompiler bcc;
            auto bc = bcc.compile(ir);
            total_bc_insts += bc.total_instructions();
        }
        auto t1 = Clock::now();
        double ms = elapsed_ms(t0, t1);
        double total_lines = static_cast<double>(lines) * kCompileIters;
        double kloc_per_sec = (total_lines / 1000.0) / (ms / 1000.0);
        double us_per_compile = (ms * 1000.0) / kCompileIters;

        std::cout << "[1] Full Pipeline Compilation Throughput (Lex + Parse + Type/Unit/Taint + IR + SSA Opt + Bytecode)\n";
        std::cout << "    Program size: " << lines << " lines, iterations: " << kCompileIters
                  << " (sink=" << total_bc_insts << ")\n";
        std::cout << "    Avg latency:  " << std::fixed << std::setprecision(1) << us_per_compile << " us/compile\n";
        std::cout << "    Throughput:   " << std::fixed << std::setprecision(1) << kloc_per_sec << " KLOC/sec\n\n";
    }

    // 2. IR Optimization & VM Runtime Speedup
    std::cout << "[2] IR Optimization Reduction & Execution Speedup (5-run average)\n";
    std::cout << "| Workload               | IR Insts (Reduction)   | Tree-Walk   | Unopt VM    | Opt VM      | Opt/Unopt | Opt/TW  |\n";
    std::cout << "|------------------------|------------------------|-------------|-------------|-------------|-----------|---------|\n";
    run_workload_bench("Pediatric Dosing 50k", kDosingBatchWorkload);
    run_workload_bench("Aid Ledger 50k", kAidLedgerWorkload);
    run_workload_bench("Recursive Fib(24)", kFibWorkload);
    std::cout << "\n";

    // 3. Gas-Meter Overhead
    {
        specflow::SourceFile file("gas_loop.sf", kGasLoopWorkload);
        specflow::DiagnosticEngine diag;
        specflow::Lexer lexer(file, diag);
        auto tokens = lexer.tokenize();
        specflow::Parser parser(std::move(tokens), diag);
        auto prog = parser.parse_program();
        specflow::TypeChecker tc(diag);
        tc.check(prog);
        specflow::IRLowerer lowerer;
        auto ir = lowerer.lower(prog, tc);
        specflow::IROptimizer opt;
        opt.optimize(ir);
        specflow::BytecodeCompiler bcc;
        auto bc = bcc.compile(ir);

        specflow::VirtualMachine vm;
        specflow::VMConfig cfg_unmetered;
        cfg_unmetered.enable_gas_metering = false;
        specflow::VMConfig cfg_metered;
        cfg_metered.enable_gas_metering = true;
        cfg_metered.gas_limit = 50'000'000;

        // Warmup
        auto r0 = vm.run(bc, "main", cfg_unmetered);
        auto r1 = vm.run(bc, "main", cfg_metered);

        constexpr int kRuns = 10;
        auto t0 = Clock::now();
        for (int i = 0; i < kRuns; ++i) {
            r0 = vm.run(bc, "main", cfg_unmetered);
        }
        auto t1 = Clock::now();
        for (int i = 0; i < kRuns; ++i) {
            r1 = vm.run(bc, "main", cfg_metered);
        }
        auto t2 = Clock::now();

        double unmetered_ms = elapsed_ms(t0, t1) / kRuns;
        double metered_ms = elapsed_ms(t1, t2) / kRuns;
        double overhead_pct = 100.0 * (metered_ms - unmetered_ms) / unmetered_ms;
        double mips_unmetered = (static_cast<double>(r0.instructions_executed) / 1e6) / (unmetered_ms / 1000.0);
        double mips_metered = (static_cast<double>(r1.instructions_executed) / 1e6) / (metered_ms / 1000.0);

        std::cout << "[3] Gas-Metering Overhead (200,000-iteration loop, 10-run average)\n";
        std::cout << "    Instructions/run: " << r1.instructions_executed
                  << " (gas=" << r1.gas_used << ", ret=" << r1.return_value.int_val << ")\n";
        std::cout << "    Unmetered VM:     " << std::fixed << std::setprecision(2)
                  << unmetered_ms << " ms (" << std::setprecision(1) << mips_unmetered << " MIPS)\n";
        std::cout << "    Gas-Metered VM:   " << std::fixed << std::setprecision(2)
                  << metered_ms << " ms (" << std::setprecision(1) << mips_metered << " MIPS)\n";
        std::cout << "    Meter Overhead:   " << std::fixed << std::setprecision(2)
                  << overhead_pct << "%\n";
    }

    return 0;
}
