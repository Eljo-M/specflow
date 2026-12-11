#include "test_framework.hpp"

#include "specflow/ir.hpp"
#include "specflow/lexer.hpp"
#include "specflow/parser.hpp"
#include "specflow/source.hpp"
#include "specflow/typecheck.hpp"
#include "specflow/vm.hpp"

#include <fstream>
#include <sstream>
#include <string>

namespace {

struct RunBundle {
    bool compiled = false;
    specflow::OptStats opt_stats{};
    specflow::VMResult unopt_vm{};
    specflow::VMResult opt_vm{};
    specflow::VMResult tree_walk{};
};

RunBundle compile_and_run(const std::string& src,
                          specflow::VMConfig cfg = specflow::VMConfig{}) {
    RunBundle out;
    specflow::SourceFile file("test.sf", src);
    specflow::DiagnosticEngine diag;
    specflow::Lexer lexer(file, diag);
    auto tokens = lexer.tokenize();
    specflow::Parser parser(std::move(tokens), diag);
    auto prog = parser.parse_program();
    if (diag.has_errors()) return out;

    specflow::TypeChecker tc(diag);
    if (!tc.check(prog)) return out;
    out.compiled = true;

    specflow::TreeWalkInterpreter tw;
    out.tree_walk = tw.run(prog, tc, "main", cfg.gas_limit);

    specflow::IRLowerer lowerer;
    auto ir_unopt = lowerer.lower(prog, tc);
    auto ir_opt = ir_unopt;

    specflow::IROptimizer optimizer;
    out.opt_stats = optimizer.optimize(ir_opt);

    specflow::BytecodeCompiler bc;
    auto bc_unopt = bc.compile(ir_unopt);
    auto bc_opt = bc.compile(ir_opt);

    specflow::VirtualMachine vm;
    out.unopt_vm = vm.run(bc_unopt, "main", cfg);
    out.opt_vm = vm.run(bc_opt, "main", cfg);
    return out;
}

std::string read_file_str(const std::string& path) {
    std::ifstream ifs(path);
    std::ostringstream oss;
    oss << ifs.rdbuf();
    return oss.str();
}

} // namespace

SF_TEST(ir_constant_folding_and_dead_branch_elim) {
    const std::string src = R"(
        fn main() -> int {
            let a: int = (10 + 20) * 3 - 5;
            let b: int = a + 0;
            let c: int = b * 1;
            let dead_unused: int = 999 * 888;
            if (2 + 2 == 5) {
                return 9999;
            }
            return c;
        }
    )";
    auto r = compile_and_run(src);
    SF_EXPECT(r.compiled);
    SF_EXPECT_EQ(r.unopt_vm.status, specflow::VMStatus::Ok);
    SF_EXPECT_EQ(r.opt_vm.status, specflow::VMStatus::Ok);
    SF_EXPECT_EQ(r.unopt_vm.return_value.int_val, 85);
    SF_EXPECT_EQ(r.opt_vm.return_value.int_val, 85);
    SF_EXPECT_EQ(r.tree_walk.return_value.int_val, 85);
    SF_EXPECT(r.opt_stats.const_folded > 0);
    SF_EXPECT(r.opt_stats.dce_removed > 0);
    SF_EXPECT(r.opt_stats.unreachable_blocks_removed > 0);
    SF_EXPECT(r.opt_stats.insts_after < r.opt_stats.insts_before);
}

SF_TEST(ir_cse_and_algebraic_simplification) {
    const std::string src = R"(
        fn compute(x: int, y: int) -> int {
            let p1: int = (x * y) + 0;
            let p2: int = (y * x) * 1;
            let p3: int = (x * y) - 0;
            let z: int = x - x;
            return p1 + p2 + p3 + z;
        }
        fn main() -> int {
            return compute(7, 11);
        }
    )";
    auto r = compile_and_run(src);
    SF_EXPECT(r.compiled);
    SF_EXPECT_EQ(r.unopt_vm.return_value.int_val, 231);
    SF_EXPECT_EQ(r.opt_vm.return_value.int_val, 231);
    SF_EXPECT_EQ(r.tree_walk.return_value.int_val, 231);
    SF_EXPECT(r.opt_stats.cse_eliminated > 0);
    SF_EXPECT(r.opt_stats.alg_simplified > 0);
    SF_EXPECT(r.opt_vm.instructions_executed < r.unopt_vm.instructions_executed);
}

SF_TEST(vm_gas_metering_stops_infinite_loop) {
    const std::string src = R"(
        fn main() -> int {
            let i: int = 0;
            while (true) {
                i = i + 1;
            }
            return i;
        }
    )";
    specflow::VMConfig cfg;
    cfg.gas_limit = 500;
    cfg.enable_gas_metering = true;
    auto r = compile_and_run(src, cfg);
    SF_EXPECT(r.compiled);
    SF_EXPECT_EQ(r.opt_vm.status, specflow::VMStatus::OutOfGas);
    SF_EXPECT_EQ(r.unopt_vm.status, specflow::VMStatus::OutOfGas);
    SF_EXPECT(r.opt_vm.gas_used > 500);
}

SF_TEST(vm_time_travel_trace_records_steps) {
    const std::string src = R"(
        fn main() -> int {
            let x: int = 10;
            let y: int = 20;
            return x + y;
        }
    )";
    specflow::VMConfig cfg;
    cfg.enable_trace = true;
    auto r = compile_and_run(src, cfg);
    SF_EXPECT(r.compiled);
    SF_EXPECT_EQ(r.unopt_vm.status, specflow::VMStatus::Ok);
    SF_EXPECT(r.unopt_vm.trace.size() >= 3);
    SF_EXPECT_EQ(r.unopt_vm.trace.back().op, specflow::OpCode::Return);
    SF_EXPECT_EQ(r.unopt_vm.trace.back().dst_value.int_val, 30);
}

SF_TEST(struct_value_semantics_and_field_mutation) {
    const std::string src = R"(
        struct Box {
            a: int<USD>,
            b: int<cents>
        }
        fn main() -> int {
            let x: Box = Box { a: 10<USD>, b: 25<cents> };
            let y: Box = x;
            x.a = 99<USD>;
            let total: int<cents> = convert<cents>(y.a) + y.b;
            emit_public(total);
            return 0;
        }
    )";
    auto r = compile_and_run(src);
    SF_EXPECT(r.compiled);
    SF_EXPECT_EQ(r.opt_vm.status, specflow::VMStatus::Ok);
    SF_EXPECT_EQ(r.opt_vm.public_outputs.size(), 1u);
    SF_EXPECT_EQ(r.opt_vm.public_outputs[0], std::string("1025"));
    SF_EXPECT_EQ(r.tree_walk.public_outputs[0], std::string("1025"));
}

SF_TEST(recursion_fibonacci) {
    const std::string src = R"(
        fn fib(n: int) -> int {
            if (n <= 1) { return n; }
            return fib(n - 1) + fib(n - 2);
        }
        fn main() -> int {
            return fib(12);
        }
    )";
    auto r = compile_and_run(src);
    SF_EXPECT(r.compiled);
    SF_EXPECT_EQ(r.unopt_vm.return_value.int_val, 144);
    SF_EXPECT_EQ(r.opt_vm.return_value.int_val, 144);
    SF_EXPECT_EQ(r.tree_walk.return_value.int_val, 144);
}

SF_TEST(example_pediatric_dosing_passes_and_matches) {
    std::string src = read_file_str(std::string(SPECFLOW_SOURCE_DIR) + "/examples/pediatric_dosing.sf");
    SF_EXPECT(!src.empty());
    auto r = compile_and_run(src);
    SF_EXPECT(r.compiled);
    SF_EXPECT_EQ(r.opt_vm.status, specflow::VMStatus::Ok);
    SF_EXPECT_EQ(r.opt_vm.public_outputs.size(), 5u);
    SF_EXPECT_EQ(r.opt_vm.public_outputs[0], std::string("patient=[REDACTED]"));
    SF_EXPECT_EQ(r.opt_vm.public_outputs[1], std::string("mrn=[REDACTED]"));
    SF_EXPECT_EQ(r.opt_vm.public_outputs[2], std::string("337.5"));
    SF_EXPECT_EQ(r.opt_vm.public_outputs[3], std::string("337500"));
    SF_EXPECT(r.opt_vm.public_outputs == r.tree_walk.public_outputs);
}

SF_TEST(example_aid_disbursement_passes_and_matches) {
    std::string src = read_file_str(std::string(SPECFLOW_SOURCE_DIR) + "/examples/aid_disbursement.sf");
    SF_EXPECT(!src.empty());
    auto r = compile_and_run(src);
    SF_EXPECT(r.compiled);
    SF_EXPECT_EQ(r.opt_vm.status, specflow::VMStatus::Ok);
    SF_EXPECT_EQ(r.opt_vm.public_outputs.size(), 3u);
    SF_EXPECT_EQ(r.opt_vm.public_outputs[0], std::string("beneficiary_tax_id=[REDACTED]"));
    SF_EXPECT_EQ(r.opt_vm.public_outputs[2], std::string("195000"));
    SF_EXPECT(r.opt_vm.public_outputs == r.tree_walk.public_outputs);
}

SF_TEST(example_rejected_policies_fail_compile) {
    for (const char* name : {"pii_leak_rejected.sf", "unit_mismatch_rejected.sf"}) {
        std::string src = read_file_str(std::string(SPECFLOW_SOURCE_DIR) + "/examples/" + name);
        SF_EXPECT(!src.empty());
        auto r = compile_and_run(src);
        SF_EXPECT(!r.compiled);
    }
}

SF_TEST(ir_cse_scale_float_distinct_ratios) {
    const std::string src = R"(
        fn convert_pair(x: float<kg/ms>) -> float {
            let a: float<mcg/hr> = convert<mcg/hr>(x);
            let b: float<mg/hr> = convert<mg/hr>(x);
            return a / 1.0<mcg/hr> + b / 1.0<mg/hr>;
        }
        fn main() -> int {
            let r: float = convert_pair(1.0<kg/ms>);
            if (r > 3600000000000000.0) {
                return 1;
            }
            return 0;
        }
    )";
    auto r = compile_and_run(src);
    SF_EXPECT(r.compiled);
    SF_EXPECT_EQ(r.unopt_vm.status, specflow::VMStatus::Ok);
    SF_EXPECT_EQ(r.opt_vm.status, specflow::VMStatus::Ok);
    SF_EXPECT_EQ(r.opt_vm.return_value.int_val, 1);
    SF_EXPECT_EQ(r.unopt_vm.return_value.int_val, 1);
    SF_EXPECT_EQ(r.tree_walk.return_value.int_val, 1);
}

SF_TEST(ir_const_fold_float_equality_matches_vm) {
    const std::string src = R"(
        fn main() -> int {
            if (0.1 + 0.2 == 0.3) {
                return 1;
            }
            return 0;
        }
    )";
    auto r = compile_and_run(src);
    SF_EXPECT(r.compiled);
    SF_EXPECT_EQ(r.tree_walk.return_value.int_val, 1);
    SF_EXPECT_EQ(r.unopt_vm.return_value.int_val, 1);
    SF_EXPECT_EQ(r.opt_vm.return_value.int_val, 1);
}

SF_TEST(ir_dce_preserves_dead_float_div_by_zero) {
    const std::string src = R"(
        fn main() -> int {
            let dead: float = 1.0 / 0.0;
            return 0;
        }
    )";
    auto r = compile_and_run(src);
    SF_EXPECT(r.compiled);
    SF_EXPECT_EQ(r.tree_walk.status, specflow::VMStatus::DivisionByZero);
    SF_EXPECT_EQ(r.unopt_vm.status, specflow::VMStatus::DivisionByZero);
    SF_EXPECT_EQ(r.opt_vm.status, specflow::VMStatus::DivisionByZero);
}

int main() {
    return specflow_test::run_all("test_ir_vm");
}
