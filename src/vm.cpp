#include "specflow/vm.hpp"

#include <algorithm>
#include <cmath>
#include <iomanip>
#include <limits>
#include <sstream>

namespace specflow {

namespace {

inline std::int64_t wrap_add_i(std::int64_t a, std::int64_t b) {
    return static_cast<std::int64_t>(static_cast<std::uint64_t>(a) +
                                     static_cast<std::uint64_t>(b));
}

inline std::int64_t wrap_sub_i(std::int64_t a, std::int64_t b) {
    return static_cast<std::int64_t>(static_cast<std::uint64_t>(a) -
                                     static_cast<std::uint64_t>(b));
}

inline std::int64_t wrap_mul_i(std::int64_t a, std::int64_t b) {
    return static_cast<std::int64_t>(static_cast<std::uint64_t>(a) *
                                     static_cast<std::uint64_t>(b));
}

inline std::int64_t wrap_neg_i(std::int64_t a) {
    return static_cast<std::int64_t>(0ULL - static_cast<std::uint64_t>(a));
}

inline std::int64_t safe_abs_i(std::int64_t a) {
    if (a == std::numeric_limits<std::int64_t>::min()) return a;
    return a < 0 ? -a : a;
}

inline bool value_lt(const Value& a, const Value& b) {
    if (a.kind == ValueKind::Int) return a.int_val < b.int_val;
    if (a.kind == ValueKind::Float) return a.float_val < b.float_val;
    return false;
}

inline bool value_le(const Value& a, const Value& b) {
    if (a.kind == ValueKind::Int) return a.int_val <= b.int_val;
    if (a.kind == ValueKind::Float) return a.float_val <= b.float_val;
    return false;
}

inline bool value_gt(const Value& a, const Value& b) {
    if (a.kind == ValueKind::Int) return a.int_val > b.int_val;
    if (a.kind == ValueKind::Float) return a.float_val > b.float_val;
    return false;
}

inline bool value_ge(const Value& a, const Value& b) {
    if (a.kind == ValueKind::Int) return a.int_val >= b.int_val;
    if (a.kind == ValueKind::Float) return a.float_val >= b.float_val;
    return false;
}

} // namespace

bool Value::equals(const Value& other) const {
    if (kind != other.kind) return false;
    switch (kind) {
        case ValueKind::Void:  return true;
        case ValueKind::Int:   return int_val == other.int_val;
        case ValueKind::Float:
            if (std::isnan(float_val) && std::isnan(other.float_val)) return true;
            return std::fabs(float_val - other.float_val) <= 1e-9 * std::max(1.0, std::max(std::fabs(float_val), std::fabs(other.float_val)));
        case ValueKind::Bool:  return bool_val == other.bool_val;
        case ValueKind::Str:   return str_val == other.str_val;
        case ValueKind::Struct:
            if (!struct_fields && !other.struct_fields) return true;
            if (!struct_fields || !other.struct_fields) return false;
            if (struct_fields->size() != other.struct_fields->size()) return false;
            for (std::size_t i = 0; i < struct_fields->size(); ++i) {
                if (!(*struct_fields)[i].equals((*other.struct_fields)[i])) return false;
            }
            return true;
    }
    return false;
}

std::string Value::to_string() const {
    std::ostringstream oss;
    switch (kind) {
        case ValueKind::Void:  return "void";
        case ValueKind::Int:   return std::to_string(int_val);
        case ValueKind::Float:
            oss << std::setprecision(10) << float_val;
            return oss.str();
        case ValueKind::Bool:  return bool_val ? "true" : "false";
        case ValueKind::Str:   return str_val;
        case ValueKind::Struct:
            oss << "{";
            if (struct_fields) {
                for (std::size_t i = 0; i < struct_fields->size(); ++i) {
                    if (i > 0) oss << ", ";
                    oss << (*struct_fields)[i].to_string();
                }
            }
            oss << "}";
            return oss.str();
    }
    return "<unknown>";
}

const char* opcode_name(OpCode op) {
    switch (op) {
        case OpCode::LoadConst:    return "LOAD_CONST";
        case OpCode::Mov:          return "MOV";
        case OpCode::LoadSlot:     return "LOAD_SLOT";
        case OpCode::StoreSlot:    return "STORE_SLOT";
        case OpCode::AddInt:       return "ADD_I";
        case OpCode::SubInt:       return "SUB_I";
        case OpCode::MulInt:       return "MUL_I";
        case OpCode::DivInt:       return "DIV_I";
        case OpCode::ModInt:       return "MOD_I";
        case OpCode::NegInt:       return "NEG_I";
        case OpCode::AddFloat:     return "ADD_F";
        case OpCode::SubFloat:     return "SUB_F";
        case OpCode::MulFloat:     return "MUL_F";
        case OpCode::DivFloat:     return "DIV_F";
        case OpCode::NegFloat:     return "NEG_F";
        case OpCode::ConcatStr:    return "CONCAT_S";
        case OpCode::NotBool:      return "NOT_B";
        case OpCode::AndBool:      return "AND_B";
        case OpCode::OrBool:       return "OR_B";
        case OpCode::CmpEq:        return "CMP_EQ";
        case OpCode::CmpNeq:       return "CMP_NEQ";
        case OpCode::CmpLt:        return "CMP_LT";
        case OpCode::CmpLe:        return "CMP_LE";
        case OpCode::CmpGt:        return "CMP_GT";
        case OpCode::CmpGe:        return "CMP_GE";
        case OpCode::ScaleInt:     return "SCALE_I";
        case OpCode::ScaleFloat:   return "SCALE_F";
        case OpCode::StructNew:    return "STRUCT_NEW";
        case OpCode::FieldGet:     return "FIELD_GET";
        case OpCode::FieldSetSlot: return "FIELD_SET";
        case OpCode::Call:         return "CALL";
        case OpCode::EmitPublic:   return "EMIT_PUBLIC";
        case OpCode::Redact:       return "REDACT";
        case OpCode::Assert:       return "ASSERT";
        case OpCode::AbsInt:       return "ABS_I";
        case OpCode::AbsFloat:     return "ABS_F";
        case OpCode::MinInt:       return "MIN_I";
        case OpCode::MaxInt:       return "MAX_I";
        case OpCode::MinFloat:     return "MIN_F";
        case OpCode::MaxFloat:     return "MAX_F";
        case OpCode::Jump:         return "JMP";
        case OpCode::JumpIfFalse:  return "JMP_IF_FALSE";
        case OpCode::Return:       return "RET";
        case OpCode::ReturnVoid:   return "RET_VOID";
    }
    return "UNKNOWN";
}

const char* vm_status_name(VMStatus s) {
    switch (s) {
        case VMStatus::Ok:              return "OK";
        case VMStatus::OutOfGas:        return "OUT_OF_GAS";
        case VMStatus::DivisionByZero:  return "DIVISION_BY_ZERO";
        case VMStatus::AssertionFailed: return "ASSERTION_FAILED";
        case VMStatus::StackOverflow:   return "STACK_OVERFLOW";
        case VMStatus::RuntimeError:    return "RUNTIME_ERROR";
    }
    return "UNKNOWN";
}

std::size_t BytecodeProgram::total_instructions() const {
    std::size_t n = 0;
    for (const auto& f : functions) {
        n += f.code.size();
    }
    return n;
}

std::string BytecodeProgram::disassemble() const {
    std::ostringstream oss;
    for (std::size_t fi = 0; fi < functions.size(); ++fi) {
        const auto& fn = functions[fi];
        oss << "fn #" << fi << " " << fn.name
            << " (params=" << fn.param_count
            << ", slots=" << fn.slot_count
            << ", regs=" << fn.reg_count << ")\n";
        for (std::size_t pc = 0; pc < fn.code.size(); ++pc) {
            const auto& ins = fn.code[pc];
            oss << "  " << std::setw(4) << pc << ": " << opcode_name(ins.op)
                << " dst=r" << ins.dst << " a=" << ins.a << " b=" << ins.b << "\n";
        }
    }
    return oss.str();
}

// ---------------- BytecodeCompiler ----------------

BytecodeProgram BytecodeCompiler::compile(const IRModule& module) {
    BytecodeProgram prog;
    prog.fn_indices = module.fn_indices;
    prog.functions.resize(module.functions.size());

    for (std::size_t fi = 0; fi < module.functions.size(); ++fi) {
        const auto& ir_fn = module.functions[fi];
        auto& bc_fn = prog.functions[fi];
        bc_fn.name = ir_fn.name;
        bc_fn.param_count = ir_fn.param_count;
        bc_fn.slot_count = ir_fn.slot_count;

        // Compact register numbering to 0..N-1
        std::unordered_map<RegId, std::uint32_t> reg_map;
        auto map_reg = [&](RegId r) -> std::uint32_t {
            if (r == kInvalidReg) return 0;
            auto it = reg_map.find(r);
            if (it != reg_map.end()) return it->second;
            std::uint32_t id = static_cast<std::uint32_t>(reg_map.size());
            reg_map[r] = id;
            return id;
        };

        auto add_const = [&](Value v) -> std::uint32_t {
            std::uint32_t idx = static_cast<std::uint32_t>(bc_fn.constants.size());
            bc_fn.constants.push_back(std::move(v));
            return idx;
        };

        std::unordered_map<BlockId, std::uint32_t> bb_start_pc;
        struct Patch {
            std::size_t pc;
            BlockId target_bb;
            bool patch_a;
        };
        std::vector<Patch> patches;

        for (std::size_t bi = 0; bi < ir_fn.blocks.size(); ++bi) {
            const auto& bb = ir_fn.blocks[bi];
            bb_start_pc[bb.id] = static_cast<std::uint32_t>(bc_fn.code.size());

            for (const auto& inst : bb.insts) {
                BytecodeInst bc;
                switch (inst.op) {
                    case IROp::ConstInt:
                        bc.op = OpCode::LoadConst;
                        bc.dst = map_reg(inst.dst);
                        bc.a = add_const(Value::make_int(inst.imm_int));
                        bc_fn.code.push_back(std::move(bc));
                        break;
                    case IROp::ConstFloat:
                        bc.op = OpCode::LoadConst;
                        bc.dst = map_reg(inst.dst);
                        bc.a = add_const(Value::make_float(inst.imm_float));
                        bc_fn.code.push_back(std::move(bc));
                        break;
                    case IROp::ConstBool:
                        bc.op = OpCode::LoadConst;
                        bc.dst = map_reg(inst.dst);
                        bc.a = add_const(Value::make_bool(inst.imm_bool));
                        bc_fn.code.push_back(std::move(bc));
                        break;
                    case IROp::ConstStr:
                        bc.op = OpCode::LoadConst;
                        bc.dst = map_reg(inst.dst);
                        bc.a = add_const(Value::make_str(inst.imm_str));
                        bc_fn.code.push_back(std::move(bc));
                        break;
                    case IROp::Copy:
                        bc.op = OpCode::Mov;
                        bc.dst = map_reg(inst.dst);
                        bc.a = map_reg(inst.lhs);
                        bc_fn.code.push_back(std::move(bc));
                        break;
                    case IROp::LoadSlot:
                        bc.op = OpCode::LoadSlot;
                        bc.dst = map_reg(inst.dst);
                        bc.a = inst.slot;
                        bc_fn.code.push_back(std::move(bc));
                        break;
                    case IROp::StoreSlot:
                        bc.op = OpCode::StoreSlot;
                        bc.dst = inst.slot;
                        bc.a = map_reg(inst.lhs);
                        bc_fn.code.push_back(std::move(bc));
                        break;
                    case IROp::AddInt:    bc.op = OpCode::AddInt; goto bin_op;
                    case IROp::SubInt:    bc.op = OpCode::SubInt; goto bin_op;
                    case IROp::MulInt:    bc.op = OpCode::MulInt; goto bin_op;
                    case IROp::DivInt:    bc.op = OpCode::DivInt; goto bin_op;
                    case IROp::ModInt:    bc.op = OpCode::ModInt; goto bin_op;
                    case IROp::AddFloat:  bc.op = OpCode::AddFloat; goto bin_op;
                    case IROp::SubFloat:  bc.op = OpCode::SubFloat; goto bin_op;
                    case IROp::MulFloat:  bc.op = OpCode::MulFloat; goto bin_op;
                    case IROp::DivFloat:  bc.op = OpCode::DivFloat; goto bin_op;
                    case IROp::ConcatStr: bc.op = OpCode::ConcatStr; goto bin_op;
                    case IROp::AndBool:   bc.op = OpCode::AndBool; goto bin_op;
                    case IROp::OrBool:    bc.op = OpCode::OrBool; goto bin_op;
                    case IROp::Eq:        bc.op = OpCode::CmpEq; goto bin_op;
                    case IROp::Neq:       bc.op = OpCode::CmpNeq; goto bin_op;
                    case IROp::Lt:        bc.op = OpCode::CmpLt; goto bin_op;
                    case IROp::Le:        bc.op = OpCode::CmpLe; goto bin_op;
                    case IROp::Gt:        bc.op = OpCode::CmpGt; goto bin_op;
                    case IROp::Ge:        bc.op = OpCode::CmpGe; goto bin_op;
                    case IROp::MinInt:    bc.op = OpCode::MinInt; goto bin_op;
                    case IROp::MaxInt:    bc.op = OpCode::MaxInt; goto bin_op;
                    case IROp::MinFloat:  bc.op = OpCode::MinFloat; goto bin_op;
                    case IROp::MaxFloat:  bc.op = OpCode::MaxFloat; goto bin_op;
                    bin_op:
                        bc.dst = map_reg(inst.dst);
                        bc.a = map_reg(inst.lhs);
                        bc.b = map_reg(inst.rhs);
                        bc_fn.code.push_back(std::move(bc));
                        break;

                    case IROp::NegInt:    bc.op = OpCode::NegInt; goto un_op;
                    case IROp::NegFloat:  bc.op = OpCode::NegFloat; goto un_op;
                    case IROp::NotBool:   bc.op = OpCode::NotBool; goto un_op;
                    case IROp::Redact:    bc.op = OpCode::Redact; goto un_op;
                    case IROp::AbsInt:    bc.op = OpCode::AbsInt; goto un_op;
                    case IROp::AbsFloat:  bc.op = OpCode::AbsFloat; goto un_op;
                    un_op:
                        bc.dst = map_reg(inst.dst);
                        bc.a = map_reg(inst.lhs);
                        bc_fn.code.push_back(std::move(bc));
                        break;

                    case IROp::ScaleInt:
                        bc.op = OpCode::ScaleInt;
                        bc.dst = map_reg(inst.dst);
                        bc.a = map_reg(inst.lhs);
                        bc.imm1 = inst.imm_int;
                        bc.imm2 = inst.imm_int2;
                        bc_fn.code.push_back(std::move(bc));
                        break;
                    case IROp::ScaleFloat:
                        bc.op = OpCode::ScaleFloat;
                        bc.dst = map_reg(inst.dst);
                        bc.a = map_reg(inst.lhs);
                        bc.imm_f = inst.imm_float;
                        bc_fn.code.push_back(std::move(bc));
                        break;
                    case IROp::StructNew:
                        bc.op = OpCode::StructNew;
                        bc.dst = map_reg(inst.dst);
                        for (RegId r : inst.args) {
                            bc.extra_regs.push_back(map_reg(r));
                        }
                        bc_fn.code.push_back(std::move(bc));
                        break;
                    case IROp::FieldGet:
                        bc.op = OpCode::FieldGet;
                        bc.dst = map_reg(inst.dst);
                        bc.a = map_reg(inst.lhs);
                        bc.b = static_cast<std::uint32_t>(inst.field_idx);
                        bc_fn.code.push_back(std::move(bc));
                        break;
                    case IROp::FieldSetSlot:
                        bc.op = OpCode::FieldSetSlot;
                        bc.dst = inst.slot;
                        bc.a = map_reg(inst.lhs);
                        bc.b = static_cast<std::uint32_t>(inst.field_idx);
                        bc_fn.code.push_back(std::move(bc));
                        break;
                    case IROp::Call:
                        bc.op = OpCode::Call;
                        bc.dst = (inst.dst != kInvalidReg) ? map_reg(inst.dst) : 0;
                        bc.a = module.fn_indices.at(inst.imm_str);
                        bc.b = (inst.dst != kInvalidReg) ? 1u : 0u;
                        for (RegId r : inst.args) {
                            bc.extra_regs.push_back(map_reg(r));
                        }
                        bc_fn.code.push_back(std::move(bc));
                        break;
                    case IROp::EmitPublic:
                        bc.op = OpCode::EmitPublic;
                        bc.a = map_reg(inst.lhs);
                        bc_fn.code.push_back(std::move(bc));
                        break;
                    case IROp::Assert:
                        bc.op = OpCode::Assert;
                        bc.a = map_reg(inst.lhs);
                        bc_fn.code.push_back(std::move(bc));
                        break;
                    case IROp::Jump: {
                        // Elide fallthrough jump to immediately following block
                        bool fallthrough = (bi + 1 < ir_fn.blocks.size() &&
                                            ir_fn.blocks[bi + 1].id == inst.target_true);
                        if (!fallthrough) {
                            bc.op = OpCode::Jump;
                            std::size_t patch_pc = bc_fn.code.size();
                            bc_fn.code.push_back(std::move(bc));
                            patches.push_back(Patch{patch_pc, inst.target_true, true});
                        }
                        break;
                    }
                    case IROp::BrCond: {
                        bc.op = OpCode::JumpIfFalse;
                        bc.a = map_reg(inst.lhs);
                        std::size_t jf_pc = bc_fn.code.size();
                        bc_fn.code.push_back(std::move(bc));
                        patches.push_back(Patch{jf_pc, inst.target_false, false});

                        bool fallthrough = (bi + 1 < ir_fn.blocks.size() &&
                                            ir_fn.blocks[bi + 1].id == inst.target_true);
                        if (!fallthrough) {
                            BytecodeInst j;
                            j.op = OpCode::Jump;
                            std::size_t j_pc = bc_fn.code.size();
                            bc_fn.code.push_back(std::move(j));
                            patches.push_back(Patch{j_pc, inst.target_true, true});
                        }
                        break;
                    }
                    case IROp::Return:
                        bc.op = OpCode::Return;
                        bc.a = map_reg(inst.lhs);
                        bc_fn.code.push_back(std::move(bc));
                        break;
                    case IROp::ReturnVoid:
                        bc.op = OpCode::ReturnVoid;
                        bc_fn.code.push_back(std::move(bc));
                        break;
                }
            }
        }

        for (const auto& p : patches) {
            std::uint32_t target_pc = bb_start_pc.at(p.target_bb);
            if (p.patch_a) {
                bc_fn.code[p.pc].a = target_pc;
            } else {
                bc_fn.code[p.pc].b = target_pc;
            }
        }

        bc_fn.reg_count = std::max<std::uint32_t>(1, static_cast<std::uint32_t>(reg_map.size()));
    }

    return prog;
}

// ---------------- VirtualMachine ----------------

VMResult VirtualMachine::run(const BytecodeProgram& program,
                             const std::string& entry_fn,
                             const VMConfig& config) {
    VMResult result;
    auto it = program.fn_indices.find(entry_fn);
    if (it == program.fn_indices.end()) {
        result.status = VMStatus::RuntimeError;
        result.error_message = "entry function '" + entry_fn + "' not found";
        return result;
    }

    struct CallFrame {
        std::uint32_t fn_idx = 0;
        std::uint32_t pc = 0;
        std::uint32_t caller_dst_reg = 0;
        bool has_return_dst = false;
        std::vector<Value> regs;
        std::vector<Value> slots;
    };

    std::vector<CallFrame> frames;
    frames.reserve(32);

    auto push_frame = [&](std::uint32_t fn_idx,
                          const std::vector<Value>& args,
                          std::uint32_t caller_dst,
                          bool has_dst) -> bool {
        if (frames.size() >= config.max_call_depth) {
            result.status = VMStatus::StackOverflow;
            result.error_message = "maximum call depth (" +
                                   std::to_string(config.max_call_depth) + ") exceeded";
            return false;
        }
        const auto& fn = program.functions[fn_idx];
        CallFrame frame;
        frame.fn_idx = fn_idx;
        frame.pc = 0;
        frame.caller_dst_reg = caller_dst;
        frame.has_return_dst = has_dst;
        frame.regs.resize(fn.reg_count);
        frame.slots.resize(fn.slot_count);
        for (std::size_t i = 0; i < args.size() && i < frame.slots.size(); ++i) {
            frame.slots[i] = args[i];
        }
        frames.push_back(std::move(frame));
        return true;
    };

    if (!push_frame(it->second, {}, 0, false)) {
        return result;
    }

    const bool metering = config.enable_gas_metering;
    const std::uint64_t gas_limit = config.gas_limit;
    const bool tracing = config.enable_trace;
    std::uint64_t gas = 0;
    std::uint64_t steps = 0;

    while (!frames.empty()) {
        CallFrame& frame = frames.back();
        const BytecodeFunction& fn = program.functions[frame.fn_idx];
        if (frame.pc >= fn.code.size()) {
            frames.pop_back();
            continue;
        }

        const std::uint32_t cur_pc = frame.pc;
        const BytecodeInst& ins = fn.code[frame.pc++];
        ++steps;

        if (metering) {
            const std::uint64_t cost = (ins.op == OpCode::Call) ? 2u : 1u;
            gas += cost;
            if (gas > gas_limit) {
                result.status = VMStatus::OutOfGas;
                result.gas_used = gas;
                result.instructions_executed = steps;
                result.error_message = "gas limit (" + std::to_string(gas_limit) +
                                       ") exceeded in function '" + fn.name +
                                       "' at pc=" + std::to_string(cur_pc);
                return result;
            }
        }

        auto& regs = frame.regs;
        auto& slots = frame.slots;
        bool record_dst = false;

        switch (ins.op) {
            case OpCode::LoadConst:
                regs[ins.dst] = fn.constants[ins.a];
                record_dst = true;
                break;
            case OpCode::Mov:
                regs[ins.dst] = regs[ins.a];
                record_dst = true;
                break;
            case OpCode::LoadSlot:
                regs[ins.dst] = slots[ins.a];
                record_dst = true;
                break;
            case OpCode::StoreSlot:
                slots[ins.dst] = regs[ins.a];
                break;
            case OpCode::AddInt:
                regs[ins.dst] = Value::make_int(wrap_add_i(regs[ins.a].int_val, regs[ins.b].int_val));
                record_dst = true;
                break;
            case OpCode::SubInt:
                regs[ins.dst] = Value::make_int(wrap_sub_i(regs[ins.a].int_val, regs[ins.b].int_val));
                record_dst = true;
                break;
            case OpCode::MulInt:
                regs[ins.dst] = Value::make_int(wrap_mul_i(regs[ins.a].int_val, regs[ins.b].int_val));
                record_dst = true;
                break;
            case OpCode::DivInt: {
                std::int64_t denom = regs[ins.b].int_val;
                if (denom == 0) {
                    result.status = VMStatus::DivisionByZero;
                    result.gas_used = gas;
                    result.instructions_executed = steps;
                    result.error_message = "integer division by zero in '" + fn.name + "'";
                    return result;
                }
                std::int64_t num = regs[ins.a].int_val;
                if (num == std::numeric_limits<std::int64_t>::min() && denom == -1) {
                    regs[ins.dst] = Value::make_int(num);
                } else {
                    regs[ins.dst] = Value::make_int(num / denom);
                }
                record_dst = true;
                break;
            }
            case OpCode::ModInt: {
                std::int64_t denom = regs[ins.b].int_val;
                if (denom == 0) {
                    result.status = VMStatus::DivisionByZero;
                    result.gas_used = gas;
                    result.instructions_executed = steps;
                    result.error_message = "integer modulo by zero in '" + fn.name + "'";
                    return result;
                }
                std::int64_t num = regs[ins.a].int_val;
                if (num == std::numeric_limits<std::int64_t>::min() && denom == -1) {
                    regs[ins.dst] = Value::make_int(0);
                } else {
                    regs[ins.dst] = Value::make_int(num % denom);
                }
                record_dst = true;
                break;
            }
            case OpCode::NegInt:
                regs[ins.dst] = Value::make_int(wrap_neg_i(regs[ins.a].int_val));
                record_dst = true;
                break;
            case OpCode::AddFloat:
                regs[ins.dst] = Value::make_float(regs[ins.a].float_val + regs[ins.b].float_val);
                record_dst = true;
                break;
            case OpCode::SubFloat:
                regs[ins.dst] = Value::make_float(regs[ins.a].float_val - regs[ins.b].float_val);
                record_dst = true;
                break;
            case OpCode::MulFloat:
                regs[ins.dst] = Value::make_float(regs[ins.a].float_val * regs[ins.b].float_val);
                record_dst = true;
                break;
            case OpCode::DivFloat:
                if (regs[ins.b].float_val == 0.0) {
                    result.status = VMStatus::DivisionByZero;
                    result.gas_used = gas;
                    result.instructions_executed = steps;
                    result.error_message = "float division by zero in '" + fn.name + "'";
                    return result;
                }
                regs[ins.dst] = Value::make_float(regs[ins.a].float_val / regs[ins.b].float_val);
                record_dst = true;
                break;
            case OpCode::NegFloat:
                regs[ins.dst] = Value::make_float(-regs[ins.a].float_val);
                record_dst = true;
                break;
            case OpCode::ConcatStr:
                regs[ins.dst] = Value::make_str(regs[ins.a].str_val + regs[ins.b].str_val);
                record_dst = true;
                break;
            case OpCode::NotBool:
                regs[ins.dst] = Value::make_bool(!regs[ins.a].bool_val);
                record_dst = true;
                break;
            case OpCode::AndBool:
                regs[ins.dst] = Value::make_bool(regs[ins.a].bool_val && regs[ins.b].bool_val);
                record_dst = true;
                break;
            case OpCode::OrBool:
                regs[ins.dst] = Value::make_bool(regs[ins.a].bool_val || regs[ins.b].bool_val);
                record_dst = true;
                break;
            case OpCode::CmpEq:
                regs[ins.dst] = Value::make_bool(regs[ins.a].equals(regs[ins.b]));
                record_dst = true;
                break;
            case OpCode::CmpNeq:
                regs[ins.dst] = Value::make_bool(!regs[ins.a].equals(regs[ins.b]));
                record_dst = true;
                break;
            case OpCode::CmpLt:
                regs[ins.dst] = Value::make_bool(value_lt(regs[ins.a], regs[ins.b]));
                record_dst = true;
                break;
            case OpCode::CmpLe:
                regs[ins.dst] = Value::make_bool(value_le(regs[ins.a], regs[ins.b]));
                record_dst = true;
                break;
            case OpCode::CmpGt:
                regs[ins.dst] = Value::make_bool(value_gt(regs[ins.a], regs[ins.b]));
                record_dst = true;
                break;
            case OpCode::CmpGe:
                regs[ins.dst] = Value::make_bool(value_ge(regs[ins.a], regs[ins.b]));
                record_dst = true;
                break;
            case OpCode::ScaleInt:
                regs[ins.dst] = Value::make_int(wrap_mul_i(regs[ins.a].int_val, ins.imm1) / ins.imm2);
                record_dst = true;
                break;
            case OpCode::ScaleFloat:
                regs[ins.dst] = Value::make_float(regs[ins.a].float_val * ins.imm_f);
                record_dst = true;
                break;
            case OpCode::StructNew: {
                std::vector<Value> fields;
                fields.reserve(ins.extra_regs.size());
                for (std::uint32_t r : ins.extra_regs) {
                    fields.push_back(regs[r]);
                }
                regs[ins.dst] = Value::make_struct(std::move(fields));
                record_dst = true;
                break;
            }
            case OpCode::FieldGet:
                regs[ins.dst] = (*regs[ins.a].struct_fields)[ins.b];
                record_dst = true;
                break;
            case OpCode::FieldSetSlot: {
                // Copy-on-write for clean value semantics
                auto copy = std::make_shared<std::vector<Value>>(*slots[ins.dst].struct_fields);
                (*copy)[ins.b] = regs[ins.a];
                slots[ins.dst].struct_fields = std::move(copy);
                break;
            }
            case OpCode::Call: {
                std::vector<Value> call_args;
                call_args.reserve(ins.extra_regs.size());
                for (std::uint32_t r : ins.extra_regs) {
                    call_args.push_back(regs[r]);
                }
                std::uint32_t callee_idx = ins.a;
                std::uint32_t ret_dst = ins.dst;
                bool has_dst = (ins.b != 0);
                if (tracing && result.trace.size() < config.max_trace_entries) {
                    result.trace.push_back(TraceEntry{steps, frame.fn_idx, cur_pc, ins.op, gas, ret_dst, Value::make_void()});
                }
                if (!push_frame(callee_idx, call_args, ret_dst, has_dst)) {
                    result.gas_used = gas;
                    result.instructions_executed = steps;
                    return result;
                }
                continue;
            }
            case OpCode::EmitPublic:
                result.public_outputs.push_back(regs[ins.a].to_string());
                break;
            case OpCode::Redact:
                regs[ins.dst] = Value::make_str("[REDACTED]");
                record_dst = true;
                break;
            case OpCode::Assert:
                if (!regs[ins.a].bool_val) {
                    result.status = VMStatus::AssertionFailed;
                    result.gas_used = gas;
                    result.instructions_executed = steps;
                    result.error_message = "assertion failed in '" + fn.name + "'";
                    return result;
                }
                break;
            case OpCode::AbsInt:
                regs[ins.dst] = Value::make_int(safe_abs_i(regs[ins.a].int_val));
                record_dst = true;
                break;
            case OpCode::AbsFloat:
                regs[ins.dst] = Value::make_float(std::fabs(regs[ins.a].float_val));
                record_dst = true;
                break;
            case OpCode::MinInt:
                regs[ins.dst] = Value::make_int(std::min(regs[ins.a].int_val, regs[ins.b].int_val));
                record_dst = true;
                break;
            case OpCode::MaxInt:
                regs[ins.dst] = Value::make_int(std::max(regs[ins.a].int_val, regs[ins.b].int_val));
                record_dst = true;
                break;
            case OpCode::MinFloat:
                regs[ins.dst] = Value::make_float(std::min(regs[ins.a].float_val, regs[ins.b].float_val));
                record_dst = true;
                break;
            case OpCode::MaxFloat:
                regs[ins.dst] = Value::make_float(std::max(regs[ins.a].float_val, regs[ins.b].float_val));
                record_dst = true;
                break;
            case OpCode::Jump:
                frame.pc = ins.a;
                break;
            case OpCode::JumpIfFalse:
                if (!regs[ins.a].bool_val) {
                    frame.pc = ins.b;
                }
                break;
            case OpCode::Return: {
                Value ret_val = regs[ins.a];
                std::uint32_t caller_dst = frame.caller_dst_reg;
                bool has_dst = frame.has_return_dst;
                if (tracing && result.trace.size() < config.max_trace_entries) {
                    result.trace.push_back(TraceEntry{steps, frame.fn_idx, cur_pc, ins.op, gas, 0, ret_val});
                }
                frames.pop_back();
                if (frames.empty()) {
                    result.return_value = std::move(ret_val);
                } else if (has_dst) {
                    frames.back().regs[caller_dst] = std::move(ret_val);
                }
                continue;
            }
            case OpCode::ReturnVoid:
                if (tracing && result.trace.size() < config.max_trace_entries) {
                    result.trace.push_back(TraceEntry{steps, frame.fn_idx, cur_pc, ins.op, gas, 0, Value::make_void()});
                }
                frames.pop_back();
                continue;
        }

        if (tracing && result.trace.size() < config.max_trace_entries) {
            result.trace.push_back(TraceEntry{
                steps,
                frame.fn_idx,
                cur_pc,
                ins.op,
                gas,
                ins.dst,
                record_dst ? regs[ins.dst] : Value::make_void(),
            });
        }
    }

    result.status = VMStatus::Ok;
    result.gas_used = gas;
    result.instructions_executed = steps;
    return result;
}

// ---------------- TreeWalkInterpreter ----------------

namespace {

struct EvalState {
    const Program& program;
    const TypeChecker& tc;
    std::unordered_map<std::string, const FnDecl*> fn_map;
    std::uint64_t max_steps = 10'000'000;
    std::uint64_t steps = 0;
    std::size_t depth = 0;
    VMResult result;

    struct ScopeStack {
        std::vector<std::unordered_map<std::string, Value>> scopes;
        void push() { scopes.emplace_back(); }
        void pop() { scopes.pop_back(); }
        void define(const std::string& name, Value v) { scopes.back()[name] = std::move(v); }
        Value* lookup(const std::string& name) {
            for (auto it = scopes.rbegin(); it != scopes.rend(); ++it) {
                auto f = it->find(name);
                if (f != it->end()) return &f->second;
            }
            return nullptr;
        }
    };

    bool step_budget() {
        if (++steps > max_steps) {
            result.status = VMStatus::OutOfGas;
            result.error_message = "tree-walker step limit exceeded";
            return false;
        }
        return true;
    }

    bool ok() const { return result.status == VMStatus::Ok; }

    Value eval_fn(const FnDecl& fn, const std::vector<Value>& args) {
        if (++depth > 256) {
            result.status = VMStatus::StackOverflow;
            result.error_message = "tree-walker stack overflow";
            --depth;
            return Value::make_void();
        }
        ScopeStack env;
        env.push();
        for (std::size_t i = 0; i < fn.params.size() && i < args.size(); ++i) {
            env.define(fn.params[i].name, args[i]);
        }
        bool returned = false;
        Value ret_val = Value::make_void();
        eval_block(fn.body, env, returned, ret_val);
        env.pop();
        --depth;
        return ret_val;
    }

    void eval_block(const std::vector<StmtPtr>& stmts, ScopeStack& env,
                    bool& returned, Value& ret_val) {
        env.push();
        for (const auto& s : stmts) {
            if (!ok() || returned) break;
            if (!step_budget()) break;
            eval_stmt(*s, env, returned, ret_val);
        }
        env.pop();
    }

    void eval_stmt(const Stmt& stmt, ScopeStack& env,
                   bool& returned, Value& ret_val) {
        if (auto* let_s = std::get_if<LetStmt>(&stmt.node)) {
            Value v = eval_expr(*let_s->init, env);
            if (!ok()) return;
            env.define(let_s->name, std::move(v));
        } else if (auto* assign_s = std::get_if<AssignStmt>(&stmt.node)) {
            Value v = eval_expr(*assign_s->value, env);
            if (!ok()) return;
            Value* slot = env.lookup(assign_s->target_var);
            if (!slot) return;
            if (assign_s->field_name.has_value()) {
                auto copy = std::make_shared<std::vector<Value>>(*slot->struct_fields);
                (*copy)[static_cast<std::size_t>(assign_s->resolved_field_idx)] = std::move(v);
                slot->struct_fields = std::move(copy);
            } else {
                *slot = std::move(v);
            }
        } else if (auto* if_s = std::get_if<IfStmt>(&stmt.node)) {
            Value c = eval_expr(*if_s->cond, env);
            if (!ok()) return;
            if (c.bool_val) {
                eval_block(if_s->then_body, env, returned, ret_val);
            } else if (!if_s->else_body.empty()) {
                eval_block(if_s->else_body, env, returned, ret_val);
            }
        } else if (auto* while_s = std::get_if<WhileStmt>(&stmt.node)) {
            while (ok() && !returned) {
                if (!step_budget()) break;
                Value c = eval_expr(*while_s->cond, env);
                if (!ok() || !c.bool_val) break;
                eval_block(while_s->body, env, returned, ret_val);
            }
        } else if (auto* ret_s = std::get_if<ReturnStmt>(&stmt.node)) {
            if (ret_s->value) {
                ret_val = eval_expr(*ret_s->value, env);
            } else {
                ret_val = Value::make_void();
            }
            returned = true;
        } else if (auto* expr_s = std::get_if<ExprStmt>(&stmt.node)) {
            eval_expr(*expr_s->expr, env);
        }
    }

    Value eval_expr(const Expr& expr, ScopeStack& env) {
        if (!ok()) return Value::make_void();
        if (auto* lit = std::get_if<IntLitExpr>(&expr.node)) {
            return Value::make_int(lit->value);
        }
        if (auto* lit = std::get_if<FloatLitExpr>(&expr.node)) {
            return Value::make_float(lit->value);
        }
        if (auto* lit = std::get_if<BoolLitExpr>(&expr.node)) {
            return Value::make_bool(lit->value);
        }
        if (auto* lit = std::get_if<StringLitExpr>(&expr.node)) {
            return Value::make_str(lit->value);
        }
        if (auto* var = std::get_if<VarExpr>(&expr.node)) {
            Value* v = env.lookup(var->name);
            return v ? *v : Value::make_void();
        }
        if (auto* un = std::get_if<UnaryExpr>(&expr.node)) {
            Value v = eval_expr(*un->operand, env);
            if (!ok()) return Value::make_void();
            if (un->op == UnaryOp::Not) return Value::make_bool(!v.bool_val);
            if (v.kind == ValueKind::Float) return Value::make_float(-v.float_val);
            return Value::make_int(wrap_neg_i(v.int_val));
        }
        if (auto* bin = std::get_if<BinaryExpr>(&expr.node)) {
            Value l = eval_expr(*bin->lhs, env);
            if (!ok()) return Value::make_void();
            Value r = eval_expr(*bin->rhs, env);
            if (!ok()) return Value::make_void();

            switch (bin->op) {
                case BinaryOp::Add:
                    if (l.kind == ValueKind::Str) return Value::make_str(l.str_val + r.str_val);
                    if (l.kind == ValueKind::Float) return Value::make_float(l.float_val + r.float_val);
                    return Value::make_int(wrap_add_i(l.int_val, r.int_val));
                case BinaryOp::Sub:
                    if (l.kind == ValueKind::Float) return Value::make_float(l.float_val - r.float_val);
                    return Value::make_int(wrap_sub_i(l.int_val, r.int_val));
                case BinaryOp::Mul:
                    if (l.kind == ValueKind::Float) return Value::make_float(l.float_val * r.float_val);
                    return Value::make_int(wrap_mul_i(l.int_val, r.int_val));
                case BinaryOp::Div:
                    if (l.kind == ValueKind::Float) {
                        if (r.float_val == 0.0) {
                            result.status = VMStatus::DivisionByZero;
                            result.error_message = "float division by zero";
                            return Value::make_void();
                        }
                        return Value::make_float(l.float_val / r.float_val);
                    }
                    if (r.int_val == 0) {
                        result.status = VMStatus::DivisionByZero;
                        result.error_message = "integer division by zero";
                        return Value::make_void();
                    }
                    if (l.int_val == std::numeric_limits<std::int64_t>::min() && r.int_val == -1) {
                        return Value::make_int(l.int_val);
                    }
                    return Value::make_int(l.int_val / r.int_val);
                case BinaryOp::Mod:
                    if (r.int_val == 0) {
                        result.status = VMStatus::DivisionByZero;
                        result.error_message = "integer modulo by zero";
                        return Value::make_void();
                    }
                    if (l.int_val == std::numeric_limits<std::int64_t>::min() && r.int_val == -1) {
                        return Value::make_int(0);
                    }
                    return Value::make_int(l.int_val % r.int_val);
                case BinaryOp::Eq:  return Value::make_bool(l.equals(r));
                case BinaryOp::Neq: return Value::make_bool(!l.equals(r));
                case BinaryOp::Lt:  return Value::make_bool(value_lt(l, r));
                case BinaryOp::Le:  return Value::make_bool(value_le(l, r));
                case BinaryOp::Gt:  return Value::make_bool(value_gt(l, r));
                case BinaryOp::Ge:  return Value::make_bool(value_ge(l, r));
                case BinaryOp::And: return Value::make_bool(l.bool_val && r.bool_val);
                case BinaryOp::Or:  return Value::make_bool(l.bool_val || r.bool_val);
            }
        }
        if (auto* conv = std::get_if<ConvertExpr>(&expr.node)) {
            Value v = eval_expr(*conv->arg, env);
            if (!ok()) return Value::make_void();
            if (v.kind == ValueKind::Float) {
                return Value::make_float(v.float_val * conv->resolved_ratio.to_double());
            }
            return Value::make_int(wrap_mul_i(v.int_val, conv->resolved_ratio.num) /
                                   conv->resolved_ratio.den);
        }
        if (auto* slit = std::get_if<StructLitExpr>(&expr.node)) {
            const auto& info = tc.structs().at(slit->struct_name);
            std::vector<Value> fields(info.fields.size());
            for (const auto& fi : slit->fields) {
                std::int32_t idx = info.field_indices.at(fi.name);
                fields[static_cast<std::size_t>(idx)] = eval_expr(*fi.value, env);
                if (!ok()) return Value::make_void();
            }
            return Value::make_struct(std::move(fields));
        }
        if (auto* fa = std::get_if<FieldAccessExpr>(&expr.node)) {
            Value obj = eval_expr(*fa->object, env);
            if (!ok()) return Value::make_void();
            return (*obj.struct_fields)[static_cast<std::size_t>(fa->resolved_field_idx)];
        }
        if (auto* call = std::get_if<CallExpr>(&expr.node)) {
            std::vector<Value> args;
            args.reserve(call->args.size());
            for (const auto& a : call->args) {
                args.push_back(eval_expr(*a, env));
                if (!ok()) return Value::make_void();
            }
            if (call->callee == "emit_public") {
                result.public_outputs.push_back(args[0].to_string());
                return Value::make_void();
            }
            if (call->callee == "redact") {
                return Value::make_str("[REDACTED]");
            }
            if (call->callee == "assert") {
                if (!args[0].bool_val) {
                    result.status = VMStatus::AssertionFailed;
                    result.error_message = "assertion failed";
                }
                return Value::make_void();
            }
            if (call->callee == "abs") {
                if (args[0].kind == ValueKind::Float) {
                    return Value::make_float(std::fabs(args[0].float_val));
                }
                return Value::make_int(safe_abs_i(args[0].int_val));
            }
            if (call->callee == "min") {
                if (args[0].kind == ValueKind::Float) {
                    return Value::make_float(std::min(args[0].float_val, args[1].float_val));
                }
                return Value::make_int(std::min(args[0].int_val, args[1].int_val));
            }
            if (call->callee == "max") {
                if (args[0].kind == ValueKind::Float) {
                    return Value::make_float(std::max(args[0].float_val, args[1].float_val));
                }
                return Value::make_int(std::max(args[0].int_val, args[1].int_val));
            }
            auto it = fn_map.find(call->callee);
            if (it != fn_map.end()) {
                return eval_fn(*it->second, args);
            }
        }
        return Value::make_void();
    }
};

} // namespace

VMResult TreeWalkInterpreter::run(const Program& program,
                                  const TypeChecker& tc,
                                  const std::string& entry_fn,
                                  std::uint64_t max_steps) {
    EvalState state{program, tc, {}, max_steps, 0, 0, VMResult{}};
    for (const auto& fn : program.functions) {
        state.fn_map[fn.name] = &fn;
    }
    auto it = state.fn_map.find(entry_fn);
    if (it == state.fn_map.end()) {
        state.result.status = VMStatus::RuntimeError;
        state.result.error_message = "entry function '" + entry_fn + "' not found";
        return state.result;
    }
    Value ret = state.eval_fn(*it->second, {});
    if (state.result.status == VMStatus::Ok) {
        state.result.return_value = std::move(ret);
    }
    state.result.instructions_executed = state.steps;
    return state.result;
}

} // namespace specflow
