#pragma once

#include "specflow/ast.hpp"
#include "specflow/typecheck.hpp"

#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

namespace specflow {

using RegId = std::uint32_t;
using BlockId = std::uint32_t;
using SlotId = std::uint32_t;

inline constexpr RegId kInvalidReg = 0xFFFFFFFFu;

enum class IROp : std::uint8_t {
    // Constants & Moves
    ConstInt,
    ConstFloat,
    ConstBool,
    ConstStr,
    Copy,

    // Local Variable Slots
    LoadSlot,
    StoreSlot,

    // Arithmetic (Integer)
    AddInt,
    SubInt,
    MulInt,
    DivInt,
    ModInt,
    NegInt,

    // Arithmetic (Float)
    AddFloat,
    SubFloat,
    MulFloat,
    DivFloat,
    NegFloat,

    // String
    ConcatStr,

    // Logic & Comparisons
    NotBool,
    AndBool,
    OrBool,
    Eq,
    Neq,
    Lt,
    Le,
    Gt,
    Ge,

    // Unit conversion (compile-time resolved ratio)
    ScaleInt,
    ScaleFloat,

    // Struct operations
    StructNew,
    FieldGet,
    FieldSetSlot,

    // Calls & Builtins
    Call,
    EmitPublic,
    Redact,
    Assert,
    AbsInt,
    AbsFloat,
    MinInt,
    MaxInt,
    MinFloat,
    MaxFloat,

    // Terminators
    Jump,
    BrCond,
    Return,
    ReturnVoid,
};

struct IRInst {
    IROp op = IROp::Copy;
    RegId dst = kInvalidReg;
    RegId lhs = kInvalidReg;
    RegId rhs = kInvalidReg;

    std::int64_t imm_int = 0;
    std::int64_t imm_int2 = 1; // denominator for ScaleInt
    double imm_float = 0.0;
    bool imm_bool = false;
    std::string imm_str;

    SlotId slot = 0;
    std::int32_t field_idx = 0;
    BlockId target_true = 0;
    BlockId target_false = 0;
    std::vector<RegId> args; // for Call, StructNew

    bool is_terminator() const {
        return op == IROp::Jump || op == IROp::BrCond ||
               op == IROp::Return || op == IROp::ReturnVoid;
    }

    bool has_side_effects() const {
        return op == IROp::StoreSlot || op == IROp::FieldSetSlot ||
               op == IROp::Call || op == IROp::EmitPublic ||
               op == IROp::Assert || is_terminator() ||
               op == IROp::DivInt || op == IROp::ModInt || op == IROp::DivFloat;
    }
};

struct BasicBlock {
    BlockId id = 0;
    std::string label;
    std::vector<IRInst> insts;
};

struct IRFunction {
    std::string name;
    std::uint32_t param_count = 0;
    std::uint32_t slot_count = 0;
    std::uint32_t next_reg = 0;
    std::vector<std::string> slot_names;
    std::vector<BasicBlock> blocks;

    std::size_t instruction_count() const;
};

struct IRModule {
    std::vector<IRFunction> functions;
    std::unordered_map<std::string, std::uint32_t> fn_indices;

    std::size_t total_instructions() const;
    std::size_t total_blocks() const;
    std::string dump() const;
};

struct OptStats {
    std::size_t insts_before = 0;
    std::size_t insts_after = 0;
    std::size_t blocks_before = 0;
    std::size_t blocks_after = 0;
    std::size_t store_load_forwarded = 0;
    std::size_t const_folded = 0;
    std::size_t alg_simplified = 0;
    std::size_t cse_eliminated = 0;
    std::size_t copy_propagated = 0;
    std::size_t dce_removed = 0;
    std::size_t unreachable_blocks_removed = 0;
    std::size_t iterations = 0;

    double instruction_reduction_pct() const {
        if (insts_before == 0) return 0.0;
        return 100.0 * static_cast<double>(insts_before - insts_after) /
               static_cast<double>(insts_before);
    }
};

class IRLowerer {
public:
    IRModule lower(const Program& program, const TypeChecker& tc);

private:
    void lower_function(const FnDecl& fn, IRFunction& out);
    void lower_block(const std::vector<StmtPtr>& stmts);
    void lower_stmt(const Stmt& stmt);
    RegId lower_expr(const Expr& expr);

    RegId alloc_reg();
    BlockId new_block(const std::string& prefix);
    void set_block(BlockId id);
    BasicBlock& cur_block();
    void emit(IRInst inst);

    void push_scope();
    void pop_scope();
    SlotId declare_slot(const std::string& name);
    SlotId lookup_slot(const std::string& name) const;

    const TypeChecker* tc_ = nullptr;
    IRFunction* cur_fn_ = nullptr;
    BlockId cur_bb_ = 0;
    std::vector<std::unordered_map<std::string, SlotId>> var_scopes_;
};

class IROptimizer {
public:
    OptStats optimize(IRModule& module);

private:
    bool run_store_load_forwarding(IRFunction& fn, OptStats& stats);
    bool run_copy_and_const_prop(IRFunction& fn, OptStats& stats);
    bool run_algebraic_simplification(IRFunction& fn, OptStats& stats);
    bool run_cse(IRFunction& fn, OptStats& stats);
    bool run_dce(IRFunction& fn, OptStats& stats);
    bool run_unreachable_block_elim(IRFunction& fn, OptStats& stats);
};

} // namespace specflow
