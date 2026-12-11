#pragma once

#include "specflow/ast.hpp"
#include "specflow/ir.hpp"
#include "specflow/typecheck.hpp"

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

namespace specflow {

enum class ValueKind : std::uint8_t {
    Void,
    Int,
    Float,
    Bool,
    Str,
    Struct,
};

struct Value {
    ValueKind kind = ValueKind::Void;
    std::int64_t int_val = 0;
    double float_val = 0.0;
    bool bool_val = false;
    std::string str_val;
    std::shared_ptr<std::vector<Value>> struct_fields;

    static Value make_void() { return Value{}; }
    static Value make_int(std::int64_t v) {
        Value x;
        x.kind = ValueKind::Int;
        x.int_val = v;
        return x;
    }
    static Value make_float(double v) {
        Value x;
        x.kind = ValueKind::Float;
        x.float_val = v;
        return x;
    }
    static Value make_bool(bool v) {
        Value x;
        x.kind = ValueKind::Bool;
        x.bool_val = v;
        return x;
    }
    static Value make_str(std::string v) {
        Value x;
        x.kind = ValueKind::Str;
        x.str_val = std::move(v);
        return x;
    }
    static Value make_struct(std::vector<Value> fields) {
        Value x;
        x.kind = ValueKind::Struct;
        x.struct_fields = std::make_shared<std::vector<Value>>(std::move(fields));
        return x;
    }

    bool equals(const Value& other) const;
    std::string to_string() const;
};

enum class OpCode : std::uint8_t {
    LoadConst,
    Mov,
    LoadSlot,
    StoreSlot,

    AddInt,
    SubInt,
    MulInt,
    DivInt,
    ModInt,
    NegInt,

    AddFloat,
    SubFloat,
    MulFloat,
    DivFloat,
    NegFloat,

    ConcatStr,
    NotBool,
    AndBool,
    OrBool,

    CmpEq,
    CmpNeq,
    CmpLt,
    CmpLe,
    CmpGt,
    CmpGe,

    ScaleInt,
    ScaleFloat,

    StructNew,
    FieldGet,
    FieldSetSlot,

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

    Jump,
    JumpIfFalse,
    Return,
    ReturnVoid,
};

const char* opcode_name(OpCode op);

struct BytecodeInst {
    OpCode op = OpCode::ReturnVoid;
    std::uint32_t dst = 0;
    std::uint32_t a = 0;
    std::uint32_t b = 0;
    std::int64_t imm1 = 0;
    std::int64_t imm2 = 0;
    double imm_f = 0.0;
    std::vector<std::uint32_t> extra_regs; // for Call args, StructNew fields
};

struct BytecodeFunction {
    std::string name;
    std::uint32_t param_count = 0;
    std::uint32_t slot_count = 0;
    std::uint32_t reg_count = 0;
    std::vector<Value> constants;
    std::vector<BytecodeInst> code;
};

struct BytecodeProgram {
    std::vector<BytecodeFunction> functions;
    std::unordered_map<std::string, std::uint32_t> fn_indices;

    std::size_t total_instructions() const;
    std::string disassemble() const;
};

class BytecodeCompiler {
public:
    BytecodeProgram compile(const IRModule& module);
};

enum class VMStatus : std::uint8_t {
    Ok,
    OutOfGas,
    DivisionByZero,
    AssertionFailed,
    StackOverflow,
    RuntimeError,
};

const char* vm_status_name(VMStatus s);

struct TraceEntry {
    std::uint64_t step = 0;
    std::uint32_t fn_idx = 0;
    std::uint32_t pc = 0;
    OpCode op = OpCode::ReturnVoid;
    std::uint64_t gas_used = 0;
    std::uint32_t dst_reg = 0;
    Value dst_value{};
};

struct VMConfig {
    std::uint64_t gas_limit = 10'000'000;
    bool enable_gas_metering = true;
    bool enable_trace = false;
    std::size_t max_trace_entries = 100'000;
    std::size_t max_call_depth = 256;
};

struct VMResult {
    VMStatus status = VMStatus::Ok;
    Value return_value = Value::make_void();
    std::uint64_t gas_used = 0;
    std::uint64_t instructions_executed = 0;
    std::vector<std::string> public_outputs;
    std::string error_message;
    std::vector<TraceEntry> trace;
};

class VirtualMachine {
public:
    VMResult run(const BytecodeProgram& program,
                 const std::string& entry_fn = "main",
                 const VMConfig& config = VMConfig{});
};

// Reference Tree-Walking Interpreter for differential verification
class TreeWalkInterpreter {
public:
    VMResult run(const Program& program,
                 const TypeChecker& tc,
                 const std::string& entry_fn = "main",
                 std::uint64_t max_steps = 10'000'000);
};

} // namespace specflow
