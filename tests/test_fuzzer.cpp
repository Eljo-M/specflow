#include "specflow/ir.hpp"
#include "specflow/lexer.hpp"
#include "specflow/parser.hpp"
#include "specflow/source.hpp"
#include "specflow/typecheck.hpp"
#include "specflow/vm.hpp"

#include <cstdint>
#include <iostream>
#include <random>
#include <sstream>
#include <string>
#include <vector>

namespace {

class RandomProgramGenerator {
public:
    explicit RandomProgramGenerator(std::uint64_t seed) : rng_(seed) {}

    std::string generate() {
        std::ostringstream oss;
        oss << "fn helper(a: int, b: int) -> int {\n";
        oss << "  let t1: int = (a + b) * 2 + 0;\n";
        oss << "  let t2: int = (b + a) * 2 * 1;\n";
        oss << "  let acc: int = t1 - t2 + a;\n";
        int branch_cmp = dist(1, 20);
        oss << "  if (a > " << branch_cmp << ") {\n";
        oss << "    acc = acc + " << dist(1, 15) << ";\n";
        oss << "  } else {\n";
        oss << "    acc = acc - " << dist(1, 15) << ";\n";
        oss << "  }\n";
        oss << "  return acc;\n";
        oss << "}\n\n";

        oss << "fn main() -> int {\n";
        int num_vars = dist(3, 6);
        for (int i = 0; i < num_vars; ++i) {
            oss << "  let v" << i << ": int = " << dist(-30, 30) << ";\n";
        }

        int num_stmts = dist(5, 12);
        for (int s = 0; s < num_stmts; ++s) {
            int target = dist(0, num_vars - 1);
            int kind = dist(0, 5);
            if (kind <= 2) {
                oss << "  v" << target << " = " << gen_expr(num_vars, 2) << ";\n";
            } else if (kind == 3) {
                oss << "  if (" << gen_cond(num_vars) << ") {\n";
                oss << "    v" << target << " = " << gen_expr(num_vars, 1) << ";\n";
                oss << "  } else {\n";
                oss << "    v" << target << " = " << gen_expr(num_vars, 1) << ";\n";
                oss << "  }\n";
            } else if (kind == 4) {
                int bound = dist(1, 8);
                oss << "  let k" << s << ": int = 0;\n";
                oss << "  while (k" << s << " < " << bound << ") {\n";
                oss << "    v" << target << " = v" << target << " + k" << s
                    << " * " << dist(1, 4) << ";\n";
                oss << "    k" << s << " = k" << s << " + 1;\n";
                oss << "  }\n";
            } else {
                int a = dist(0, num_vars - 1);
                int b = dist(0, num_vars - 1);
                oss << "  v" << target << " = helper(v" << a << ", v" << b << ");\n";
            }
        }

        oss << "  emit_public(v0);\n";
        oss << "  let res: int = ";
        for (int i = 0; i < num_vars; ++i) {
            if (i > 0) oss << " + ";
            oss << "v" << i;
        }
        oss << ";\n";
        oss << "  return res;\n";
        oss << "}\n";
        return oss.str();
    }

private:
    int dist(int lo, int hi) {
        std::uniform_int_distribution<int> d(lo, hi);
        return d(rng_);
    }

    std::string gen_atom(int num_vars) {
        std::ostringstream oss;
        if (dist(0, 2) == 0) {
            oss << dist(-20, 20);
        } else {
            oss << 'v' << dist(0, num_vars - 1);
        }
        return oss.str();
    }

    std::string gen_expr(int num_vars, int depth) {
        if (depth <= 0) {
            return gen_atom(num_vars);
        }
        int op = dist(0, 7);
        std::string l = gen_expr(num_vars, depth - 1);
        std::string r = gen_expr(num_vars, depth - 1);
        std::ostringstream oss;
        switch (op) {
            case 0: oss << '(' << l << " + " << r << ')'; break;
            case 1: oss << '(' << l << " - " << r << ')'; break;
            case 2: oss << '(' << l << " * " << dist(-5, 5) << ')'; break;
            case 3: oss << '(' << l << " / " << dist(1, 7) << ')'; break;
            case 4: oss << '(' << l << " % " << dist(1, 7) << ')'; break;
            case 5: oss << "min(" << l << ", " << r << ')'; break;
            case 6: oss << "max(" << l << ", " << r << ')'; break;
            default: oss << "abs(" << l << ')'; break;
        }
        return oss.str();
    }

    std::string gen_cond(int num_vars) {
        static const char* ops[] = {"<", "<=", ">", ">=", "==", "!="};
        std::ostringstream oss;
        oss << '(' << gen_atom(num_vars) << ' ' << ops[dist(0, 5)] << ' ' << gen_atom(num_vars) << ')';
        return oss.str();
    }

    std::mt19937_64 rng_;
};

} // namespace

int main() {
    constexpr int kNumPrograms = 1000;
    RandomProgramGenerator gen(0x5ECF1001ULL);

    int passed = 0;
    std::size_t total_insts_before = 0;
    std::size_t total_insts_after = 0;

    for (int i = 0; i < kNumPrograms; ++i) {
        std::string src = gen.generate();
        specflow::SourceFile file("fuzz_" + std::to_string(i) + ".sf", src);
        specflow::DiagnosticEngine diag;

        specflow::Lexer lexer(file, diag);
        auto tokens = lexer.tokenize();
        specflow::Parser parser(std::move(tokens), diag);
        auto prog = parser.parse_program();
        if (diag.has_errors()) {
            std::cerr << "FUZZ PARSE ERROR on program #" << i << ":\n"
                      << diag.format_all(file) << "\n" << src << "\n";
            return 1;
        }

        specflow::TypeChecker tc(diag);
        if (!tc.check(prog)) {
            std::cerr << "FUZZ TYPE ERROR on program #" << i << ":\n"
                      << diag.format_all(file) << "\n" << src << "\n";
            return 1;
        }

        specflow::TreeWalkInterpreter tw;
        auto r_tw = tw.run(prog, tc, "main", 500'000);

        specflow::IRLowerer lowerer;
        auto ir_unopt = lowerer.lower(prog, tc);
        auto ir_opt = ir_unopt;

        specflow::IROptimizer opt;
        auto stats = opt.optimize(ir_opt);
        total_insts_before += stats.insts_before;
        total_insts_after += stats.insts_after;

        specflow::BytecodeCompiler bc;
        auto bc_unopt = bc.compile(ir_unopt);
        auto bc_opt = bc.compile(ir_opt);

        specflow::VMConfig cfg;
        cfg.gas_limit = 500'000;

        specflow::VirtualMachine vm;
        auto r_unopt = vm.run(bc_unopt, "main", cfg);
        auto r_opt = vm.run(bc_opt, "main", cfg);

        bool match = (r_tw.status == r_unopt.status) &&
                     (r_tw.status == r_opt.status) &&
                     r_tw.return_value.equals(r_unopt.return_value) &&
                     r_tw.return_value.equals(r_opt.return_value) &&
                     (r_tw.public_outputs == r_unopt.public_outputs) &&
                     (r_tw.public_outputs == r_opt.public_outputs);

        if (!match) {
            std::cerr << "DIFFERENTIAL MISMATCH on program #" << i << "!\n"
                      << "  TreeWalk: status=" << specflow::vm_status_name(r_tw.status)
                      << " ret=" << r_tw.return_value.to_string() << "\n"
                      << "  UnoptVM:  status=" << specflow::vm_status_name(r_unopt.status)
                      << " ret=" << r_unopt.return_value.to_string() << "\n"
                      << "  OptVM:    status=" << specflow::vm_status_name(r_opt.status)
                      << " ret=" << r_opt.return_value.to_string() << "\n"
                      << "Source:\n" << src << "\n";
            return 1;
        }
        ++passed;
    }

    double reduction = 100.0 * static_cast<double>(total_insts_before - total_insts_after) /
                       static_cast<double>(total_insts_before);
    std::cout << "[test_fuzzer] " << passed << "/" << kNumPrograms
              << " differential fuzz programs matched 100% "
              << "(TreeWalk == UnoptVM == OptVM, avg IR reduction=" << reduction << "%)\n";
    return 0;
}
