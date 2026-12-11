#include "specflow/ir.hpp"
#include "specflow/lexer.hpp"
#include "specflow/parser.hpp"
#include "specflow/source.hpp"
#include "specflow/typecheck.hpp"
#include "specflow/vm.hpp"

#include <cerrno>
#include <cstdlib>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <string>

namespace {

void print_usage() {
    std::cout
        << "SpecFlow - Statically Verified Policy Compiler & Gas-Metered VM\n"
        << "Usage:\n"
        << "  specflow check <file.sf>\n"
        << "  specflow run <file.sf> [options]\n\n"
        << "Options:\n"
        << "  --no-opt         Disable SSA IR optimization passes\n"
        << "  --dump-ir        Dump IR before and after optimization with instruction counts\n"
        << "  --dump-bc        Disassemble compiled bytecode\n"
        << "  --trace          Print step-by-step VM execution trace\n"
        << "  --tree-walk      Execute using reference tree-walking interpreter\n"
        << "  --gas-limit=N    Set VM gas limit (default: 10000000)\n";
}

bool read_file(const std::string& path, std::string& out) {
    std::ifstream ifs(path);
    if (!ifs) {
        return false;
    }
    std::ostringstream oss;
    oss << ifs.rdbuf();
    out = oss.str();
    return true;
}

} // namespace

int main(int argc, char** argv) {
    if (argc >= 2 && (std::string(argv[1]) == "--help" || std::string(argv[1]) == "-h")) {
        print_usage();
        return 0;
    }
    if (argc < 3) {
        print_usage();
        return 1;
    }

    std::string cmd = argv[1];
    std::string filepath = argv[2];
    if (cmd != "check" && cmd != "run") {
        std::cerr << "error: unknown command '" << cmd << "'\n";
        print_usage();
        return 1;
    }

    bool no_opt = false;
    bool dump_ir = false;
    bool dump_bc = false;
    bool trace = false;
    bool tree_walk = false;
    std::uint64_t gas_limit = 10'000'000;

    for (int i = 3; i < argc; ++i) {
        std::string arg = argv[i];
        if (arg == "--no-opt") {
            no_opt = true;
        } else if (arg == "--dump-ir") {
            dump_ir = true;
        } else if (arg == "--dump-bc") {
            dump_bc = true;
        } else if (arg == "--trace") {
            trace = true;
        } else if (arg == "--tree-walk") {
            tree_walk = true;
        } else if (arg.rfind("--gas-limit=", 0) == 0) {
            std::string val = arg.substr(12);
            if (val.empty() || val[0] == '-' || val[0] == '+') {
                std::cerr << "error: invalid --gas-limit value '" << val << "'\n";
                return 1;
            }
            errno = 0;
            char* end = nullptr;
            unsigned long long parsed = std::strtoull(val.c_str(), &end, 10);
            if (errno == ERANGE || end != val.c_str() + val.size()) {
                std::cerr << "error: invalid --gas-limit value '" << val << "'\n";
                return 1;
            }
            gas_limit = static_cast<std::uint64_t>(parsed);
        } else {
            std::cerr << "error: unknown option '" << arg << "'\n";
            return 1;
        }
    }

    std::string source_text;
    if (!read_file(filepath, source_text)) {
        std::cerr << "error: could not open file '" << filepath << "'\n";
        return 1;
    }

    specflow::SourceFile file(filepath, std::move(source_text));
    specflow::DiagnosticEngine diag;

    specflow::Lexer lexer(file, diag);
    auto tokens = lexer.tokenize();
    if (diag.has_errors()) {
        std::cerr << diag.format_all(file);
        return 1;
    }

    specflow::Parser parser(std::move(tokens), diag);
    auto program = parser.parse_program();
    if (diag.has_errors()) {
        std::cerr << diag.format_all(file);
        return 1;
    }

    specflow::TypeChecker tc(diag);
    if (!tc.check(program)) {
        std::cerr << diag.format_all(file);
        return 1;
    }

    if (cmd == "check") {
        std::cout << "OK: " << filepath << " passed type, unit, and PII-taint verification.\n";
        return 0;
    }

    if (tree_walk) {
        specflow::TreeWalkInterpreter interp;
        auto res = interp.run(program, tc, "main", gas_limit);
        for (const auto& line : res.public_outputs) {
            std::cout << "[PUBLIC] " << line << "\n";
        }
        if (res.status != specflow::VMStatus::Ok) {
            std::cerr << "runtime error (" << specflow::vm_status_name(res.status)
                      << "): " << res.error_message << "\n";
            return 2;
        }
        std::cout << "exit=" << res.return_value.to_string()
                  << " steps=" << res.instructions_executed << "\n";
        return 0;
    }

    specflow::IRLowerer lowerer;
    auto ir_mod = lowerer.lower(program, tc);

    if (dump_ir) {
        std::cout << "=== IR BEFORE OPTIMIZATION (" << ir_mod.total_instructions()
                  << " instructions, " << ir_mod.total_blocks() << " blocks) ===\n";
        std::cout << ir_mod.dump() << "\n";
    }

    if (!no_opt) {
        specflow::IROptimizer opt;
        auto stats = opt.optimize(ir_mod);
        if (dump_ir) {
            std::cout << "=== IR AFTER OPTIMIZATION (" << stats.insts_after
                      << " instructions, " << stats.blocks_after << " blocks, "
                      << std::fixed << std::setprecision(1)
                      << stats.instruction_reduction_pct() << "% reduction) ===\n";
            std::cout << "  store->load forwarded: " << stats.store_load_forwarded
                      << ", const folded: " << stats.const_folded
                      << ", alg simplified: " << stats.alg_simplified
                      << ", CSE: " << stats.cse_eliminated
                      << ", DCE: " << stats.dce_removed
                      << ", unreachable blocks: " << stats.unreachable_blocks_removed << "\n";
            std::cout << ir_mod.dump() << "\n";
        }
    }

    specflow::BytecodeCompiler bc_comp;
    auto bc_prog = bc_comp.compile(ir_mod);
    if (dump_bc) {
        std::cout << "=== BYTECODE (" << bc_prog.total_instructions() << " instructions) ===\n";
        std::cout << bc_prog.disassemble() << "\n";
    }

    specflow::VMConfig cfg;
    cfg.gas_limit = gas_limit;
    cfg.enable_gas_metering = true;
    cfg.enable_trace = trace;

    specflow::VirtualMachine vm;
    auto res = vm.run(bc_prog, "main", cfg);

    for (const auto& line : res.public_outputs) {
        std::cout << "[PUBLIC] " << line << "\n";
    }

    if (trace) {
        std::cout << "=== EXECUTION TRACE (" << res.trace.size() << " steps) ===\n";
        for (const auto& t : res.trace) {
            std::cout << "  step=" << std::setw(4) << t.step
                      << " fn#" << t.fn_idx
                      << " pc=" << std::setw(3) << t.pc
                      << " " << std::setw(12) << specflow::opcode_name(t.op)
                      << " gas=" << t.gas_used
                      << " val=" << t.dst_value.to_string() << "\n";
        }
    }

    if (res.status != specflow::VMStatus::Ok) {
        std::cerr << "runtime error (" << specflow::vm_status_name(res.status)
                  << "): " << res.error_message << "\n";
        return 2;
    }

    std::cout << "exit=" << res.return_value.to_string()
              << " gas=" << res.gas_used
              << " insts=" << res.instructions_executed << "\n";
    return 0;
}
