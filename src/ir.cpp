#include "specflow/ir.hpp"

#include <algorithm>
#include <bit>
#include <cmath>
#include <limits>
#include <queue>
#include <sstream>
#include <unordered_set>

namespace specflow {

namespace {

std::int64_t wrap_add(std::int64_t a, std::int64_t b) {
    return static_cast<std::int64_t>(static_cast<std::uint64_t>(a) +
                                     static_cast<std::uint64_t>(b));
}

std::int64_t wrap_sub(std::int64_t a, std::int64_t b) {
    return static_cast<std::int64_t>(static_cast<std::uint64_t>(a) -
                                     static_cast<std::uint64_t>(b));
}

std::int64_t wrap_mul(std::int64_t a, std::int64_t b) {
    return static_cast<std::int64_t>(static_cast<std::uint64_t>(a) *
                                     static_cast<std::uint64_t>(b));
}

std::int64_t wrap_neg(std::int64_t a) {
    return static_cast<std::int64_t>(0ULL - static_cast<std::uint64_t>(a));
}

bool float_equals(double a, double b) {
    if (std::isnan(a) && std::isnan(b)) return true;
    return std::fabs(a - b) <= 1e-9 * std::max(1.0, std::max(std::fabs(a), std::fabs(b)));
}

const char* ir_op_name(IROp op) {
    switch (op) {
        case IROp::ConstInt: return "const.i64";
        case IROp::ConstFloat: return "const.f64";
        case IROp::ConstBool: return "const.bool";
        case IROp::ConstStr: return "const.str";
        case IROp::Copy: return "copy";
        case IROp::LoadSlot: return "load.slot";
        case IROp::StoreSlot: return "store.slot";
        case IROp::AddInt: return "add.i64";
        case IROp::SubInt: return "sub.i64";
        case IROp::MulInt: return "mul.i64";
        case IROp::DivInt: return "div.i64";
        case IROp::ModInt: return "mod.i64";
        case IROp::NegInt: return "neg.i64";
        case IROp::AddFloat: return "add.f64";
        case IROp::SubFloat: return "sub.f64";
        case IROp::MulFloat: return "mul.f64";
        case IROp::DivFloat: return "div.f64";
        case IROp::NegFloat: return "neg.f64";
        case IROp::ConcatStr: return "concat.str";
        case IROp::NotBool: return "not.bool";
        case IROp::AndBool: return "and.bool";
        case IROp::OrBool: return "or.bool";
        case IROp::Eq: return "cmp.eq";
        case IROp::Neq: return "cmp.ne";
        case IROp::Lt: return "cmp.lt";
        case IROp::Le: return "cmp.le";
        case IROp::Gt: return "cmp.gt";
        case IROp::Ge: return "cmp.ge";
        case IROp::ScaleInt: return "scale.i64";
        case IROp::ScaleFloat: return "scale.f64";
        case IROp::StructNew: return "struct.new";
        case IROp::FieldGet: return "field.get";
        case IROp::FieldSetSlot: return "field.set";
        case IROp::Call: return "call";
        case IROp::EmitPublic: return "emit.public";
        case IROp::Redact: return "redact";
        case IROp::Assert: return "assert";
        case IROp::AbsInt: return "abs.i64";
        case IROp::AbsFloat: return "abs.f64";
        case IROp::MinInt: return "min.i64";
        case IROp::MaxInt: return "max.i64";
        case IROp::MinFloat: return "min.f64";
        case IROp::MaxFloat: return "max.f64";
        case IROp::Jump: return "br";
        case IROp::BrCond: return "br.cond";
        case IROp::Return: return "ret";
        case IROp::ReturnVoid: return "ret.void";
    }
    return "unknown";
}

bool is_commutative(IROp op) {
    return op == IROp::AddInt || op == IROp::MulInt ||
           op == IROp::AddFloat || op == IROp::MulFloat ||
           op == IROp::AndBool || op == IROp::OrBool ||
           op == IROp::Eq || op == IROp::Neq ||
           op == IROp::MinInt || op == IROp::MaxInt ||
           op == IROp::MinFloat || op == IROp::MaxFloat;
}

bool is_cse_eligible(IROp op) {
    switch (op) {
        case IROp::AddInt:
        case IROp::SubInt:
        case IROp::MulInt:
        case IROp::NegInt:
        case IROp::AddFloat:
        case IROp::SubFloat:
        case IROp::MulFloat:
        case IROp::DivFloat:
        case IROp::NegFloat:
        case IROp::ConcatStr:
        case IROp::NotBool:
        case IROp::AndBool:
        case IROp::OrBool:
        case IROp::Eq:
        case IROp::Neq:
        case IROp::Lt:
        case IROp::Le:
        case IROp::Gt:
        case IROp::Ge:
        case IROp::ScaleInt:
        case IROp::ScaleFloat:
        case IROp::AbsInt:
        case IROp::AbsFloat:
        case IROp::MinInt:
        case IROp::MaxInt:
        case IROp::MinFloat:
        case IROp::MaxFloat:
            return true;
        default:
            return false;
    }
}

void replace_reg_uses(IRInst& inst, const std::unordered_map<RegId, RegId>& map) {
    auto resolve = [&](RegId r) -> RegId {
        if (r == kInvalidReg) return r;
        RegId cur = r;
        int depth = 0;
        while (depth++ < 64) {
            auto it = map.find(cur);
            if (it == map.end() || it->second == cur) break;
            cur = it->second;
        }
        return cur;
    };
    inst.lhs = resolve(inst.lhs);
    inst.rhs = resolve(inst.rhs);
    for (auto& a : inst.args) {
        a = resolve(a);
    }
}

} // namespace

std::size_t IRFunction::instruction_count() const {
    std::size_t total = 0;
    for (const auto& bb : blocks) {
        total += bb.insts.size();
    }
    return total;
}

std::size_t IRModule::total_instructions() const {
    std::size_t total = 0;
    for (const auto& fn : functions) {
        total += fn.instruction_count();
    }
    return total;
}

std::size_t IRModule::total_blocks() const {
    std::size_t total = 0;
    for (const auto& fn : functions) {
        total += fn.blocks.size();
    }
    return total;
}

std::string IRModule::dump() const {
    std::ostringstream oss;
    for (const auto& fn : functions) {
        oss << "fn @" << fn.name << "(params=" << fn.param_count
            << ", slots=" << fn.slot_count << ") {\n";
        for (const auto& bb : fn.blocks) {
            oss << "  " << bb.label << ":\n";
            for (const auto& inst : bb.insts) {
                oss << "    ";
                if (inst.dst != kInvalidReg) {
                    oss << "%" << inst.dst << " = ";
                }
                oss << ir_op_name(inst.op);
                switch (inst.op) {
                    case IROp::ConstInt:
                        oss << " " << inst.imm_int;
                        break;
                    case IROp::ConstFloat:
                        oss << " " << inst.imm_float;
                        break;
                    case IROp::ConstBool:
                        oss << " " << (inst.imm_bool ? "true" : "false");
                        break;
                    case IROp::ConstStr:
                        oss << " \"" << inst.imm_str << "\"";
                        break;
                    case IROp::LoadSlot:
                        oss << " slot#" << inst.slot;
                        break;
                    case IROp::StoreSlot:
                        oss << " slot#" << inst.slot << ", %" << inst.lhs;
                        break;
                    case IROp::FieldGet:
                        oss << " %" << inst.lhs << "[" << inst.field_idx << "]";
                        break;
                    case IROp::FieldSetSlot:
                        oss << " slot#" << inst.slot << "[" << inst.field_idx
                            << "], %" << inst.lhs;
                        break;
                    case IROp::ScaleInt:
                        oss << " %" << inst.lhs << " * " << inst.imm_int
                            << "/" << inst.imm_int2;
                        break;
                    case IROp::ScaleFloat:
                        oss << " %" << inst.lhs << " * " << inst.imm_float;
                        break;
                    case IROp::Call:
                        oss << " @" << inst.imm_str << "(";
                        for (std::size_t i = 0; i < inst.args.size(); ++i) {
                            if (i > 0) oss << ", ";
                            oss << "%" << inst.args[i];
                        }
                        oss << ")";
                        break;
                    case IROp::StructNew:
                        oss << " {";
                        for (std::size_t i = 0; i < inst.args.size(); ++i) {
                            if (i > 0) oss << ", ";
                            oss << "%" << inst.args[i];
                        }
                        oss << "}";
                        break;
                    case IROp::Jump:
                        oss << " bb" << inst.target_true;
                        break;
                    case IROp::BrCond:
                        oss << " %" << inst.lhs << ", bb" << inst.target_true
                            << ", bb" << inst.target_false;
                        break;
                    case IROp::Return:
                        oss << " %" << inst.lhs;
                        break;
                    case IROp::ReturnVoid:
                        break;
                    default:
                        if (inst.lhs != kInvalidReg) {
                            oss << " %" << inst.lhs;
                        }
                        if (inst.rhs != kInvalidReg) {
                            oss << ", %" << inst.rhs;
                        }
                        break;
                }
                oss << "\n";
            }
        }
        oss << "}\n";
    }
    return oss.str();
}

// ---------------- IRLowerer ----------------

IRModule IRLowerer::lower(const Program& program, const TypeChecker& tc) {
    tc_ = &tc;
    IRModule mod;
    for (std::size_t i = 0; i < program.functions.size(); ++i) {
        mod.fn_indices[program.functions[i].name] = static_cast<std::uint32_t>(i);
    }
    mod.functions.resize(program.functions.size());
    for (std::size_t i = 0; i < program.functions.size(); ++i) {
        lower_function(program.functions[i], mod.functions[i]);
    }
    return mod;
}

RegId IRLowerer::alloc_reg() {
    return cur_fn_->next_reg++;
}

BlockId IRLowerer::new_block(const std::string& prefix) {
    BlockId id = static_cast<BlockId>(cur_fn_->blocks.size());
    cur_fn_->blocks.push_back(BasicBlock{id, prefix + std::to_string(id), {}});
    return id;
}

void IRLowerer::set_block(BlockId id) {
    cur_bb_ = id;
}

BasicBlock& IRLowerer::cur_block() {
    return cur_fn_->blocks[cur_bb_];
}

void IRLowerer::emit(IRInst inst) {
    if (!cur_block().insts.empty() && cur_block().insts.back().is_terminator()) {
        return;
    }
    cur_block().insts.push_back(std::move(inst));
}

void IRLowerer::push_scope() {
    var_scopes_.emplace_back();
}

void IRLowerer::pop_scope() {
    if (!var_scopes_.empty()) {
        var_scopes_.pop_back();
    }
}

SlotId IRLowerer::declare_slot(const std::string& name) {
    SlotId id = cur_fn_->slot_count++;
    cur_fn_->slot_names.push_back(name);
    var_scopes_.back()[name] = id;
    return id;
}

SlotId IRLowerer::lookup_slot(const std::string& name) const {
    for (auto it = var_scopes_.rbegin(); it != var_scopes_.rend(); ++it) {
        auto found = it->find(name);
        if (found != it->end()) {
            return found->second;
        }
    }
    return 0;
}

void IRLowerer::lower_function(const FnDecl& fn, IRFunction& out) {
    cur_fn_ = &out;
    out.name = fn.name;
    out.param_count = static_cast<std::uint32_t>(fn.params.size());
    out.slot_count = 0;
    out.next_reg = 0;
    var_scopes_.clear();

    BlockId entry = new_block("bb");
    set_block(entry);

    push_scope();
    for (const auto& p : fn.params) {
        declare_slot(p.name);
    }

    lower_block(fn.body);
    pop_scope();

    if (cur_block().insts.empty() || !cur_block().insts.back().is_terminator()) {
        IRInst ret;
        ret.op = IROp::ReturnVoid;
        emit(ret);
    }
}

void IRLowerer::lower_block(const std::vector<StmtPtr>& stmts) {
    push_scope();
    for (const auto& s : stmts) {
        if (s) {
            lower_stmt(*s);
        }
    }
    pop_scope();
}

void IRLowerer::lower_stmt(const Stmt& stmt) {
    if (auto* let_s = std::get_if<LetStmt>(&stmt.node)) {
        RegId val = lower_expr(*let_s->init);
        SlotId slot = declare_slot(let_s->name);
        IRInst st;
        st.op = IROp::StoreSlot;
        st.slot = slot;
        st.lhs = val;
        emit(st);
        return;
    }

    if (auto* assign_s = std::get_if<AssignStmt>(&stmt.node)) {
        RegId val = lower_expr(*assign_s->value);
        SlotId slot = lookup_slot(assign_s->target_var);
        if (assign_s->field_name.has_value()) {
            IRInst fs;
            fs.op = IROp::FieldSetSlot;
            fs.slot = slot;
            fs.field_idx = assign_s->resolved_field_idx;
            fs.lhs = val;
            emit(fs);
        } else {
            IRInst st;
            st.op = IROp::StoreSlot;
            st.slot = slot;
            st.lhs = val;
            emit(st);
        }
        return;
    }

    if (auto* if_s = std::get_if<IfStmt>(&stmt.node)) {
        RegId cond = lower_expr(*if_s->cond);
        BlockId then_bb = new_block("bb");
        BlockId else_bb = if_s->else_body.empty() ? 0 : new_block("bb");
        BlockId merge_bb = new_block("bb");
        if (if_s->else_body.empty()) {
            else_bb = merge_bb;
        }

        IRInst br;
        br.op = IROp::BrCond;
        br.lhs = cond;
        br.target_true = then_bb;
        br.target_false = else_bb;
        emit(br);

        set_block(then_bb);
        lower_block(if_s->then_body);
        if (cur_block().insts.empty() || !cur_block().insts.back().is_terminator()) {
            IRInst j;
            j.op = IROp::Jump;
            j.target_true = merge_bb;
            emit(j);
        }

        if (!if_s->else_body.empty()) {
            set_block(else_bb);
            lower_block(if_s->else_body);
            if (cur_block().insts.empty() || !cur_block().insts.back().is_terminator()) {
                IRInst j;
                j.op = IROp::Jump;
                j.target_true = merge_bb;
                emit(j);
            }
        }

        set_block(merge_bb);
        return;
    }

    if (auto* while_s = std::get_if<WhileStmt>(&stmt.node)) {
        BlockId cond_bb = new_block("bb");
        BlockId body_bb = new_block("bb");
        BlockId exit_bb = new_block("bb");

        IRInst j_cond;
        j_cond.op = IROp::Jump;
        j_cond.target_true = cond_bb;
        emit(j_cond);

        set_block(cond_bb);
        RegId cond = lower_expr(*while_s->cond);
        IRInst br;
        br.op = IROp::BrCond;
        br.lhs = cond;
        br.target_true = body_bb;
        br.target_false = exit_bb;
        emit(br);

        set_block(body_bb);
        lower_block(while_s->body);
        if (cur_block().insts.empty() || !cur_block().insts.back().is_terminator()) {
            IRInst j_back;
            j_back.op = IROp::Jump;
            j_back.target_true = cond_bb;
            emit(j_back);
        }

        set_block(exit_bb);
        return;
    }

    if (auto* ret_s = std::get_if<ReturnStmt>(&stmt.node)) {
        if (ret_s->value) {
            RegId v = lower_expr(*ret_s->value);
            IRInst ret;
            ret.op = IROp::Return;
            ret.lhs = v;
            emit(ret);
        } else {
            IRInst ret;
            ret.op = IROp::ReturnVoid;
            emit(ret);
        }
        return;
    }

    if (auto* expr_s = std::get_if<ExprStmt>(&stmt.node)) {
        if (expr_s->expr) {
            lower_expr(*expr_s->expr);
        }
        return;
    }
}

RegId IRLowerer::lower_expr(const Expr& expr) {
    if (auto* lit = std::get_if<IntLitExpr>(&expr.node)) {
        IRInst inst;
        inst.op = IROp::ConstInt;
        inst.dst = alloc_reg();
        inst.imm_int = lit->value;
        emit(inst);
        return inst.dst;
    }
    if (auto* lit = std::get_if<FloatLitExpr>(&expr.node)) {
        IRInst inst;
        inst.op = IROp::ConstFloat;
        inst.dst = alloc_reg();
        inst.imm_float = lit->value;
        emit(inst);
        return inst.dst;
    }
    if (auto* lit = std::get_if<BoolLitExpr>(&expr.node)) {
        IRInst inst;
        inst.op = IROp::ConstBool;
        inst.dst = alloc_reg();
        inst.imm_bool = lit->value;
        emit(inst);
        return inst.dst;
    }
    if (auto* lit = std::get_if<StringLitExpr>(&expr.node)) {
        IRInst inst;
        inst.op = IROp::ConstStr;
        inst.dst = alloc_reg();
        inst.imm_str = lit->value;
        emit(inst);
        return inst.dst;
    }
    if (auto* var = std::get_if<VarExpr>(&expr.node)) {
        IRInst inst;
        inst.op = IROp::LoadSlot;
        inst.dst = alloc_reg();
        inst.slot = lookup_slot(var->name);
        emit(inst);
        return inst.dst;
    }
    if (auto* un = std::get_if<UnaryExpr>(&expr.node)) {
        RegId operand = lower_expr(*un->operand);
        IRInst inst;
        inst.dst = alloc_reg();
        inst.lhs = operand;
        if (un->op == UnaryOp::Not) {
            inst.op = IROp::NotBool;
        } else if (expr.inferred_type.base == BaseType::Float) {
            inst.op = IROp::NegFloat;
        } else {
            inst.op = IROp::NegInt;
        }
        emit(inst);
        return inst.dst;
    }
    if (auto* bin = std::get_if<BinaryExpr>(&expr.node)) {
        RegId l = lower_expr(*bin->lhs);
        RegId r = lower_expr(*bin->rhs);
        IRInst inst;
        inst.dst = alloc_reg();
        inst.lhs = l;
        inst.rhs = r;
        bool is_float = (bin->lhs->inferred_type.base == BaseType::Float);
        bool is_str = (bin->lhs->inferred_type.base == BaseType::Str);

        switch (bin->op) {
            case BinaryOp::Add:
                inst.op = is_str ? IROp::ConcatStr : (is_float ? IROp::AddFloat : IROp::AddInt);
                break;
            case BinaryOp::Sub:
                inst.op = is_float ? IROp::SubFloat : IROp::SubInt;
                break;
            case BinaryOp::Mul:
                inst.op = is_float ? IROp::MulFloat : IROp::MulInt;
                break;
            case BinaryOp::Div:
                inst.op = is_float ? IROp::DivFloat : IROp::DivInt;
                break;
            case BinaryOp::Mod:
                inst.op = IROp::ModInt;
                break;
            case BinaryOp::Eq:  inst.op = IROp::Eq; break;
            case BinaryOp::Neq: inst.op = IROp::Neq; break;
            case BinaryOp::Lt:  inst.op = IROp::Lt; break;
            case BinaryOp::Le:  inst.op = IROp::Le; break;
            case BinaryOp::Gt:  inst.op = IROp::Gt; break;
            case BinaryOp::Ge:  inst.op = IROp::Ge; break;
            case BinaryOp::And: inst.op = IROp::AndBool; break;
            case BinaryOp::Or:  inst.op = IROp::OrBool; break;
        }
        emit(inst);
        return inst.dst;
    }
    if (auto* conv = std::get_if<ConvertExpr>(&expr.node)) {
        RegId a = lower_expr(*conv->arg);
        if (conv->resolved_ratio.num == 1 && conv->resolved_ratio.den == 1) {
            return a;
        }
        IRInst inst;
        inst.dst = alloc_reg();
        inst.lhs = a;
        if (expr.inferred_type.base == BaseType::Float) {
            inst.op = IROp::ScaleFloat;
            inst.imm_float = conv->resolved_ratio.to_double();
        } else {
            inst.op = IROp::ScaleInt;
            inst.imm_int = conv->resolved_ratio.num;
            inst.imm_int2 = conv->resolved_ratio.den;
        }
        emit(inst);
        return inst.dst;
    }
    if (auto* slit = std::get_if<StructLitExpr>(&expr.node)) {
        const auto& info = tc_->structs().at(slit->struct_name);
        std::vector<RegId> ordered(info.fields.size(), kInvalidReg);
        for (const auto& fi : slit->fields) {
            std::int32_t idx = info.field_indices.at(fi.name);
            ordered[static_cast<std::size_t>(idx)] = lower_expr(*fi.value);
        }
        IRInst inst;
        inst.op = IROp::StructNew;
        inst.dst = alloc_reg();
        inst.args = std::move(ordered);
        emit(inst);
        return inst.dst;
    }
    if (auto* fa = std::get_if<FieldAccessExpr>(&expr.node)) {
        RegId obj = lower_expr(*fa->object);
        IRInst inst;
        inst.op = IROp::FieldGet;
        inst.dst = alloc_reg();
        inst.lhs = obj;
        inst.field_idx = fa->resolved_field_idx;
        emit(inst);
        return inst.dst;
    }
    if (auto* call = std::get_if<CallExpr>(&expr.node)) {
        std::vector<RegId> arg_regs;
        arg_regs.reserve(call->args.size());
        for (const auto& a : call->args) {
            arg_regs.push_back(lower_expr(*a));
        }

        if (call->callee == "emit_public") {
            IRInst inst;
            inst.op = IROp::EmitPublic;
            inst.lhs = arg_regs[0];
            emit(inst);
            return kInvalidReg;
        }
        if (call->callee == "redact") {
            IRInst inst;
            inst.op = IROp::Redact;
            inst.dst = alloc_reg();
            inst.lhs = arg_regs[0];
            emit(inst);
            return inst.dst;
        }
        if (call->callee == "assert") {
            IRInst inst;
            inst.op = IROp::Assert;
            inst.lhs = arg_regs[0];
            emit(inst);
            return kInvalidReg;
        }
        if (call->callee == "abs") {
            IRInst inst;
            inst.op = (expr.inferred_type.base == BaseType::Float) ? IROp::AbsFloat : IROp::AbsInt;
            inst.dst = alloc_reg();
            inst.lhs = arg_regs[0];
            emit(inst);
            return inst.dst;
        }
        if (call->callee == "min" || call->callee == "max") {
            IRInst inst;
            bool is_f = (expr.inferred_type.base == BaseType::Float);
            if (call->callee == "min") {
                inst.op = is_f ? IROp::MinFloat : IROp::MinInt;
            } else {
                inst.op = is_f ? IROp::MaxFloat : IROp::MaxInt;
            }
            inst.dst = alloc_reg();
            inst.lhs = arg_regs[0];
            inst.rhs = arg_regs[1];
            emit(inst);
            return inst.dst;
        }

        IRInst inst;
        inst.op = IROp::Call;
        inst.imm_str = call->callee;
        inst.args = std::move(arg_regs);
        if (expr.inferred_type.base != BaseType::Void) {
            inst.dst = alloc_reg();
        }
        emit(inst);
        return inst.dst;
    }

    return kInvalidReg;
}

// ---------------- IROptimizer ----------------

OptStats IROptimizer::optimize(IRModule& module) {
    OptStats stats;
    stats.insts_before = module.total_instructions();
    stats.blocks_before = module.total_blocks();

    for (auto& fn : module.functions) {
        constexpr std::size_t kMaxIter = 8;
        for (std::size_t iter = 0; iter < kMaxIter; ++iter) {
            bool changed = false;
            changed |= run_store_load_forwarding(fn, stats);
            changed |= run_copy_and_const_prop(fn, stats);
            changed |= run_algebraic_simplification(fn, stats);
            changed |= run_cse(fn, stats);
            changed |= run_dce(fn, stats);
            changed |= run_unreachable_block_elim(fn, stats);
            ++stats.iterations;
            if (!changed) {
                break;
            }
        }
    }

    stats.insts_after = module.total_instructions();
    stats.blocks_after = module.total_blocks();
    return stats;
}

bool IROptimizer::run_store_load_forwarding(IRFunction& fn, OptStats& stats) {
    bool changed = false;
    for (auto& bb : fn.blocks) {
        std::unordered_map<SlotId, RegId> slot_val;
        for (auto& inst : bb.insts) {
            if (inst.op == IROp::StoreSlot) {
                slot_val[inst.slot] = inst.lhs;
            } else if (inst.op == IROp::FieldSetSlot) {
                slot_val.erase(inst.slot);
            } else if (inst.op == IROp::LoadSlot) {
                auto it = slot_val.find(inst.slot);
                if (it != slot_val.end()) {
                    inst.op = IROp::Copy;
                    inst.lhs = it->second;
                    ++stats.store_load_forwarded;
                    changed = true;
                } else {
                    slot_val[inst.slot] = inst.dst;
                }
            }
        }
    }
    return changed;
}

bool IROptimizer::run_copy_and_const_prop(IRFunction& fn, OptStats& stats) {
    bool changed = false;

    // Collect global register definitions (SSA-like: each RegId is defined once).
    struct ConstVal {
        enum Kind { Int, Float, Bool, Str } kind;
        std::int64_t i = 0;
        double f = 0.0;
        bool b = false;
        std::string s;
    };

    std::unordered_map<RegId, RegId> copy_map;
    std::unordered_map<RegId, ConstVal> const_map;

    for (const auto& bb : fn.blocks) {
        for (const auto& inst : bb.insts) {
            if (inst.dst == kInvalidReg) continue;
            if (inst.op == IROp::Copy) {
                copy_map[inst.dst] = inst.lhs;
            } else if (inst.op == IROp::ConstInt) {
                const_map[inst.dst] = ConstVal{ConstVal::Int, inst.imm_int, 0.0, false, ""};
            } else if (inst.op == IROp::ConstFloat) {
                const_map[inst.dst] = ConstVal{ConstVal::Float, 0, inst.imm_float, false, ""};
            } else if (inst.op == IROp::ConstBool) {
                const_map[inst.dst] = ConstVal{ConstVal::Bool, 0, 0.0, inst.imm_bool, ""};
            } else if (inst.op == IROp::ConstStr) {
                const_map[inst.dst] = ConstVal{ConstVal::Str, 0, 0.0, false, inst.imm_str};
            }
        }
    }

    for (auto& bb : fn.blocks) {
        for (auto& inst : bb.insts) {
            RegId old_l = inst.lhs;
            RegId old_r = inst.rhs;
            std::vector<RegId> old_args = inst.args;
            replace_reg_uses(inst, copy_map);
            if (inst.lhs != old_l || inst.rhs != old_r || inst.args != old_args) {
                ++stats.copy_propagated;
                changed = true;
            }

            // Constant branch folding
            if (inst.op == IROp::BrCond) {
                auto it = const_map.find(inst.lhs);
                if (it != const_map.end() && it->second.kind == ConstVal::Bool) {
                    inst.op = IROp::Jump;
                    inst.target_true = it->second.b ? inst.target_true : inst.target_false;
                    inst.lhs = kInvalidReg;
                    ++stats.const_folded;
                    changed = true;
                }
                continue;
            }

            auto lit = const_map.find(inst.lhs);
            auto rit = const_map.find(inst.rhs);

            // Unary constant folding
            if (lit != const_map.end()) {
                if (inst.op == IROp::NegInt && lit->second.kind == ConstVal::Int) {
                    inst.op = IROp::ConstInt;
                    inst.imm_int = wrap_neg(lit->second.i);
                    inst.lhs = kInvalidReg;
                    const_map[inst.dst] = ConstVal{ConstVal::Int, inst.imm_int, 0.0, false, ""};
                    ++stats.const_folded;
                    changed = true;
                    continue;
                }
                if (inst.op == IROp::NegFloat && lit->second.kind == ConstVal::Float) {
                    inst.op = IROp::ConstFloat;
                    inst.imm_float = -lit->second.f;
                    inst.lhs = kInvalidReg;
                    const_map[inst.dst] = ConstVal{ConstVal::Float, 0, inst.imm_float, false, ""};
                    ++stats.const_folded;
                    changed = true;
                    continue;
                }
                if (inst.op == IROp::NotBool && lit->second.kind == ConstVal::Bool) {
                    inst.op = IROp::ConstBool;
                    inst.imm_bool = !lit->second.b;
                    inst.lhs = kInvalidReg;
                    const_map[inst.dst] = ConstVal{ConstVal::Bool, 0, 0.0, inst.imm_bool, ""};
                    ++stats.const_folded;
                    changed = true;
                    continue;
                }
                if (inst.op == IROp::ScaleInt && lit->second.kind == ConstVal::Int && inst.imm_int2 != 0) {
                    std::int64_t scaled = wrap_mul(lit->second.i, inst.imm_int) / inst.imm_int2;
                    inst.op = IROp::ConstInt;
                    inst.imm_int = scaled;
                    inst.lhs = kInvalidReg;
                    const_map[inst.dst] = ConstVal{ConstVal::Int, scaled, 0.0, false, ""};
                    ++stats.const_folded;
                    changed = true;
                    continue;
                }
                if (inst.op == IROp::ScaleFloat && lit->second.kind == ConstVal::Float) {
                    double scaled = lit->second.f * inst.imm_float;
                    inst.op = IROp::ConstFloat;
                    inst.imm_float = scaled;
                    inst.lhs = kInvalidReg;
                    const_map[inst.dst] = ConstVal{ConstVal::Float, 0, scaled, false, ""};
                    ++stats.const_folded;
                    changed = true;
                    continue;
                }
                if (inst.op == IROp::AbsInt && lit->second.kind == ConstVal::Int &&
                    lit->second.i != std::numeric_limits<std::int64_t>::min()) {
                    std::int64_t v = lit->second.i < 0 ? -lit->second.i : lit->second.i;
                    inst.op = IROp::ConstInt;
                    inst.imm_int = v;
                    inst.lhs = kInvalidReg;
                    const_map[inst.dst] = ConstVal{ConstVal::Int, v, 0.0, false, ""};
                    ++stats.const_folded;
                    changed = true;
                    continue;
                }
                if (inst.op == IROp::AbsFloat && lit->second.kind == ConstVal::Float) {
                    double v = std::fabs(lit->second.f);
                    inst.op = IROp::ConstFloat;
                    inst.imm_float = v;
                    inst.lhs = kInvalidReg;
                    const_map[inst.dst] = ConstVal{ConstVal::Float, 0, v, false, ""};
                    ++stats.const_folded;
                    changed = true;
                    continue;
                }
            }

            // Binary constant folding
            if (lit != const_map.end() && rit != const_map.end() &&
                lit->second.kind == rit->second.kind) {
                const auto& lc = lit->second;
                const auto& rc = rit->second;

                if (lc.kind == ConstVal::Int) {
                    bool folded_i = false;
                    bool folded_b = false;
                    std::int64_t out_i = 0;
                    bool out_b = false;
                    switch (inst.op) {
                        case IROp::AddInt: out_i = wrap_add(lc.i, rc.i); folded_i = true; break;
                        case IROp::SubInt: out_i = wrap_sub(lc.i, rc.i); folded_i = true; break;
                        case IROp::MulInt: out_i = wrap_mul(lc.i, rc.i); folded_i = true; break;
                        case IROp::DivInt:
                            if (rc.i != 0 && !(lc.i == std::numeric_limits<std::int64_t>::min() && rc.i == -1)) {
                                out_i = lc.i / rc.i;
                                folded_i = true;
                            }
                            break;
                        case IROp::ModInt:
                            if (rc.i != 0 && !(lc.i == std::numeric_limits<std::int64_t>::min() && rc.i == -1)) {
                                out_i = lc.i % rc.i;
                                folded_i = true;
                            }
                            break;
                        case IROp::MinInt: out_i = std::min(lc.i, rc.i); folded_i = true; break;
                        case IROp::MaxInt: out_i = std::max(lc.i, rc.i); folded_i = true; break;
                        case IROp::Eq:  out_b = (lc.i == rc.i); folded_b = true; break;
                        case IROp::Neq: out_b = (lc.i != rc.i); folded_b = true; break;
                        case IROp::Lt:  out_b = (lc.i < rc.i); folded_b = true; break;
                        case IROp::Le:  out_b = (lc.i <= rc.i); folded_b = true; break;
                        case IROp::Gt:  out_b = (lc.i > rc.i); folded_b = true; break;
                        case IROp::Ge:  out_b = (lc.i >= rc.i); folded_b = true; break;
                        default: break;
                    }
                    if (folded_i) {
                        inst.op = IROp::ConstInt;
                        inst.imm_int = out_i;
                        inst.lhs = kInvalidReg;
                        inst.rhs = kInvalidReg;
                        const_map[inst.dst] = ConstVal{ConstVal::Int, out_i, 0.0, false, ""};
                        ++stats.const_folded;
                        changed = true;
                    } else if (folded_b) {
                        inst.op = IROp::ConstBool;
                        inst.imm_bool = out_b;
                        inst.lhs = kInvalidReg;
                        inst.rhs = kInvalidReg;
                        const_map[inst.dst] = ConstVal{ConstVal::Bool, 0, 0.0, out_b, ""};
                        ++stats.const_folded;
                        changed = true;
                    }
                } else if (lc.kind == ConstVal::Float) {
                    bool folded_f = false;
                    bool folded_b = false;
                    double out_f = 0.0;
                    bool out_b = false;
                    switch (inst.op) {
                        case IROp::AddFloat: out_f = lc.f + rc.f; folded_f = true; break;
                        case IROp::SubFloat: out_f = lc.f - rc.f; folded_f = true; break;
                        case IROp::MulFloat: out_f = lc.f * rc.f; folded_f = true; break;
                        case IROp::DivFloat:
                            if (rc.f != 0.0) {
                                out_f = lc.f / rc.f;
                                folded_f = true;
                            }
                            break;
                        case IROp::MinFloat: out_f = std::min(lc.f, rc.f); folded_f = true; break;
                        case IROp::MaxFloat: out_f = std::max(lc.f, rc.f); folded_f = true; break;
                        case IROp::Eq:  out_b = float_equals(lc.f, rc.f); folded_b = true; break;
                        case IROp::Neq: out_b = !float_equals(lc.f, rc.f); folded_b = true; break;
                        case IROp::Lt:  out_b = (lc.f < rc.f); folded_b = true; break;
                        case IROp::Le:  out_b = (lc.f <= rc.f); folded_b = true; break;
                        case IROp::Gt:  out_b = (lc.f > rc.f); folded_b = true; break;
                        case IROp::Ge:  out_b = (lc.f >= rc.f); folded_b = true; break;
                        default: break;
                    }
                    if (folded_f) {
                        inst.op = IROp::ConstFloat;
                        inst.imm_float = out_f;
                        inst.lhs = kInvalidReg;
                        inst.rhs = kInvalidReg;
                        const_map[inst.dst] = ConstVal{ConstVal::Float, 0, out_f, false, ""};
                        ++stats.const_folded;
                        changed = true;
                    } else if (folded_b) {
                        inst.op = IROp::ConstBool;
                        inst.imm_bool = out_b;
                        inst.lhs = kInvalidReg;
                        inst.rhs = kInvalidReg;
                        const_map[inst.dst] = ConstVal{ConstVal::Bool, 0, 0.0, out_b, ""};
                        ++stats.const_folded;
                        changed = true;
                    }
                } else if (lc.kind == ConstVal::Bool) {
                    bool folded_b = false;
                    bool out_b = false;
                    switch (inst.op) {
                        case IROp::AndBool: out_b = (lc.b && rc.b); folded_b = true; break;
                        case IROp::OrBool:  out_b = (lc.b || rc.b); folded_b = true; break;
                        case IROp::Eq:      out_b = (lc.b == rc.b); folded_b = true; break;
                        case IROp::Neq:     out_b = (lc.b != rc.b); folded_b = true; break;
                        default: break;
                    }
                    if (folded_b) {
                        inst.op = IROp::ConstBool;
                        inst.imm_bool = out_b;
                        inst.lhs = kInvalidReg;
                        inst.rhs = kInvalidReg;
                        const_map[inst.dst] = ConstVal{ConstVal::Bool, 0, 0.0, out_b, ""};
                        ++stats.const_folded;
                        changed = true;
                    }
                } else if (lc.kind == ConstVal::Str && inst.op == IROp::ConcatStr) {
                    inst.op = IROp::ConstStr;
                    inst.imm_str = lc.s + rc.s;
                    inst.lhs = kInvalidReg;
                    inst.rhs = kInvalidReg;
                    const_map[inst.dst] = ConstVal{ConstVal::Str, 0, 0.0, false, inst.imm_str};
                    ++stats.const_folded;
                    changed = true;
                }
            }
        }
    }
    return changed;
}

bool IROptimizer::run_algebraic_simplification(IRFunction& fn, OptStats& stats) {
    bool changed = false;

    std::unordered_map<RegId, std::int64_t> int_consts;
    std::unordered_map<RegId, double> float_consts;
    std::unordered_map<RegId, bool> bool_consts;

    for (const auto& bb : fn.blocks) {
        for (const auto& inst : bb.insts) {
            if (inst.dst == kInvalidReg) continue;
            if (inst.op == IROp::ConstInt) int_consts[inst.dst] = inst.imm_int;
            if (inst.op == IROp::ConstFloat) float_consts[inst.dst] = inst.imm_float;
            if (inst.op == IROp::ConstBool) bool_consts[inst.dst] = inst.imm_bool;
        }
    }

    auto make_copy = [&](IRInst& inst, RegId src) {
        inst.op = IROp::Copy;
        inst.lhs = src;
        inst.rhs = kInvalidReg;
        ++stats.alg_simplified;
        changed = true;
    };

    for (auto& bb : fn.blocks) {
        for (auto& inst : bb.insts) {
            auto li = int_consts.find(inst.lhs);
            auto ri = int_consts.find(inst.rhs);

            if (inst.op == IROp::AddInt) {
                if (ri != int_consts.end() && ri->second == 0) {
                    make_copy(inst, inst.lhs);
                } else if (li != int_consts.end() && li->second == 0) {
                    make_copy(inst, inst.rhs);
                }
            } else if (inst.op == IROp::SubInt) {
                if (ri != int_consts.end() && ri->second == 0) {
                    make_copy(inst, inst.lhs);
                } else if (inst.lhs == inst.rhs) {
                    inst.op = IROp::ConstInt;
                    inst.imm_int = 0;
                    inst.lhs = kInvalidReg;
                    inst.rhs = kInvalidReg;
                    ++stats.alg_simplified;
                    changed = true;
                }
            } else if (inst.op == IROp::MulInt) {
                if (ri != int_consts.end() && ri->second == 1) {
                    make_copy(inst, inst.lhs);
                } else if (li != int_consts.end() && li->second == 1) {
                    make_copy(inst, inst.rhs);
                } else if ((ri != int_consts.end() && ri->second == 0) ||
                           (li != int_consts.end() && li->second == 0)) {
                    inst.op = IROp::ConstInt;
                    inst.imm_int = 0;
                    inst.lhs = kInvalidReg;
                    inst.rhs = kInvalidReg;
                    ++stats.alg_simplified;
                    changed = true;
                }
            } else if (inst.op == IROp::DivInt) {
                if (ri != int_consts.end() && ri->second == 1) {
                    make_copy(inst, inst.lhs);
                }
            } else if (inst.op == IROp::AddFloat) {
                auto lf = float_consts.find(inst.lhs);
                auto rf = float_consts.find(inst.rhs);
                if (rf != float_consts.end() && rf->second == 0.0) {
                    make_copy(inst, inst.lhs);
                } else if (lf != float_consts.end() && lf->second == 0.0) {
                    make_copy(inst, inst.rhs);
                }
            } else if (inst.op == IROp::SubFloat) {
                auto rf = float_consts.find(inst.rhs);
                if (rf != float_consts.end() && rf->second == 0.0) {
                    make_copy(inst, inst.lhs);
                }
            } else if (inst.op == IROp::MulFloat) {
                auto lf = float_consts.find(inst.lhs);
                auto rf = float_consts.find(inst.rhs);
                if (rf != float_consts.end() && rf->second == 1.0) {
                    make_copy(inst, inst.lhs);
                } else if (lf != float_consts.end() && lf->second == 1.0) {
                    make_copy(inst, inst.rhs);
                }
            } else if (inst.op == IROp::DivFloat) {
                auto rf = float_consts.find(inst.rhs);
                if (rf != float_consts.end() && rf->second == 1.0) {
                    make_copy(inst, inst.lhs);
                }
            } else if (inst.op == IROp::AndBool) {
                auto lb = bool_consts.find(inst.lhs);
                auto rb = bool_consts.find(inst.rhs);
                if (rb != bool_consts.end() && rb->second) {
                    make_copy(inst, inst.lhs);
                } else if (lb != bool_consts.end() && lb->second) {
                    make_copy(inst, inst.rhs);
                } else if ((rb != bool_consts.end() && !rb->second) ||
                           (lb != bool_consts.end() && !lb->second)) {
                    inst.op = IROp::ConstBool;
                    inst.imm_bool = false;
                    inst.lhs = kInvalidReg;
                    inst.rhs = kInvalidReg;
                    ++stats.alg_simplified;
                    changed = true;
                }
            } else if (inst.op == IROp::OrBool) {
                auto lb = bool_consts.find(inst.lhs);
                auto rb = bool_consts.find(inst.rhs);
                if (rb != bool_consts.end() && !rb->second) {
                    make_copy(inst, inst.lhs);
                } else if (lb != bool_consts.end() && !lb->second) {
                    make_copy(inst, inst.rhs);
                } else if ((rb != bool_consts.end() && rb->second) ||
                           (lb != bool_consts.end() && lb->second)) {
                    inst.op = IROp::ConstBool;
                    inst.imm_bool = true;
                    inst.lhs = kInvalidReg;
                    inst.rhs = kInvalidReg;
                    ++stats.alg_simplified;
                    changed = true;
                }
            }
        }
    }
    return changed;
}

bool IROptimizer::run_cse(IRFunction& fn, OptStats& stats) {
    bool changed = false;

    struct ExprKey {
        IROp op;
        RegId lhs;
        RegId rhs;
        std::int64_t imm_int;
        std::int64_t imm_int2;

        bool operator==(const ExprKey&) const = default;
    };

    struct ExprKeyHash {
        std::size_t operator()(const ExprKey& k) const {
            std::size_t h = static_cast<std::size_t>(k.op);
            h = h * 1315423911u ^ static_cast<std::size_t>(k.lhs);
            h = h * 1315423911u ^ static_cast<std::size_t>(k.rhs);
            h = h * 1315423911u ^ static_cast<std::size_t>(k.imm_int);
            h = h * 1315423911u ^ static_cast<std::size_t>(k.imm_int2);
            return h;
        }
    };

    for (auto& bb : fn.blocks) {
        std::unordered_map<ExprKey, RegId, ExprKeyHash> table;
        for (auto& inst : bb.insts) {
            if (!is_cse_eligible(inst.op) || inst.dst == kInvalidReg) {
                continue;
            }
            RegId l = inst.lhs;
            RegId r = inst.rhs;
            if (is_commutative(inst.op) && l > r) {
                std::swap(l, r);
            }
            std::int64_t extra1 = (inst.op == IROp::ScaleInt) ? inst.imm_int : 0;
            std::int64_t extra2 = (inst.op == IROp::ScaleInt) ? inst.imm_int2 : 0;
            if (inst.op == IROp::ScaleFloat) {
                // Skip float bit-keying if NaN, otherwise use exact IEEE-754 bits
                if (std::isnan(inst.imm_float)) continue;
                double norm = (inst.imm_float == 0.0) ? 0.0 : inst.imm_float;
                extra1 = std::bit_cast<std::int64_t>(norm);
            }
            ExprKey key{inst.op, l, r, extra1, extra2};
            auto it = table.find(key);
            if (it != table.end()) {
                inst.op = IROp::Copy;
                inst.lhs = it->second;
                inst.rhs = kInvalidReg;
                ++stats.cse_eliminated;
                changed = true;
            } else {
                table.emplace(key, inst.dst);
            }
        }
    }
    return changed;
}

bool IROptimizer::run_dce(IRFunction& fn, OptStats& stats) {
    bool changed = false;

    std::unordered_map<RegId, std::size_t> reg_uses;
    std::unordered_map<SlotId, std::size_t> slot_reads;

    for (const auto& bb : fn.blocks) {
        for (const auto& inst : bb.insts) {
            if (inst.lhs != kInvalidReg) ++reg_uses[inst.lhs];
            if (inst.rhs != kInvalidReg) ++reg_uses[inst.rhs];
            for (RegId a : inst.args) {
                if (a != kInvalidReg) ++reg_uses[a];
            }
            if (inst.op == IROp::LoadSlot || inst.op == IROp::FieldSetSlot) {
                ++slot_reads[inst.slot];
            }
        }
    }

    for (auto& bb : fn.blocks) {
        std::vector<IRInst> kept;
        kept.reserve(bb.insts.size());
        for (auto& inst : bb.insts) {
            if (inst.op == IROp::StoreSlot && slot_reads[inst.slot] == 0) {
                ++stats.dce_removed;
                changed = true;
                continue;
            }
            if (!inst.has_side_effects() && inst.dst != kInvalidReg &&
                reg_uses[inst.dst] == 0) {
                ++stats.dce_removed;
                changed = true;
                continue;
            }
            kept.push_back(std::move(inst));
        }
        bb.insts = std::move(kept);
    }
    return changed;
}

bool IROptimizer::run_unreachable_block_elim(IRFunction& fn, OptStats& stats) {
    if (fn.blocks.empty()) return false;

    std::unordered_map<BlockId, std::size_t> id_to_idx;
    for (std::size_t i = 0; i < fn.blocks.size(); ++i) {
        id_to_idx[fn.blocks[i].id] = i;
    }

    std::unordered_set<BlockId> visited;
    std::queue<BlockId> q;
    visited.insert(fn.blocks[0].id);
    q.push(fn.blocks[0].id);

    while (!q.empty()) {
        BlockId cur = q.front();
        q.pop();
        auto it = id_to_idx.find(cur);
        if (it == id_to_idx.end()) continue;
        const auto& bb = fn.blocks[it->second];
        for (const auto& inst : bb.insts) {
            if (inst.op == IROp::Jump) {
                if (visited.insert(inst.target_true).second) {
                    q.push(inst.target_true);
                }
            } else if (inst.op == IROp::BrCond) {
                if (visited.insert(inst.target_true).second) {
                    q.push(inst.target_true);
                }
                if (visited.insert(inst.target_false).second) {
                    q.push(inst.target_false);
                }
            }
        }
    }

    if (visited.size() == fn.blocks.size()) {
        return false;
    }

    std::vector<BasicBlock> live;
    live.reserve(visited.size());
    for (auto& bb : fn.blocks) {
        if (visited.count(bb.id)) {
            live.push_back(std::move(bb));
        } else {
            ++stats.unreachable_blocks_removed;
        }
    }
    fn.blocks = std::move(live);
    return true;
}

} // namespace specflow
