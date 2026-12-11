#pragma once

#include "specflow/source.hpp"
#include "specflow/units.hpp"

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <variant>
#include <vector>

namespace specflow {

enum class SecurityLabel : std::uint8_t {
    Public = 0,
    Pii = 1,
};

inline SecurityLabel join_label(SecurityLabel a, SecurityLabel b) {
    return (a == SecurityLabel::Pii || b == SecurityLabel::Pii)
               ? SecurityLabel::Pii
               : SecurityLabel::Public;
}

inline const char* label_to_string(SecurityLabel l) {
    return l == SecurityLabel::Pii ? "@pii" : "@public";
}

enum class BaseType : std::uint8_t {
    Int,
    Float,
    Bool,
    Str,
    Void,
    Struct,
    Error,
};

struct Type {
    BaseType base = BaseType::Void;
    std::string struct_name;
    Unit unit = Unit::none();
    SecurityLabel label = SecurityLabel::Public;

    bool is_numeric() const { return base == BaseType::Int || base == BaseType::Float; }
    bool is_error() const { return base == BaseType::Error; }

    bool same_value_type(const Type& other) const {
        if (base != other.base) return false;
        if (base == BaseType::Struct && struct_name != other.struct_name) return false;
        if (is_numeric() && unit != other.unit) return false;
        return true;
    }

    static Type make_int(Unit u = Unit::none(), SecurityLabel l = SecurityLabel::Public) {
        return Type{BaseType::Int, "", u, l};
    }
    static Type make_float(Unit u = Unit::none(), SecurityLabel l = SecurityLabel::Public) {
        return Type{BaseType::Float, "", u, l};
    }
    static Type make_bool(SecurityLabel l = SecurityLabel::Public) {
        return Type{BaseType::Bool, "", Unit::none(), l};
    }
    static Type make_str(SecurityLabel l = SecurityLabel::Public) {
        return Type{BaseType::Str, "", Unit::none(), l};
    }
    static Type make_void() {
        return Type{BaseType::Void, "", Unit::none(), SecurityLabel::Public};
    }
    static Type make_struct(std::string name, SecurityLabel l = SecurityLabel::Public) {
        return Type{BaseType::Struct, std::move(name), Unit::none(), l};
    }
    static Type make_error() {
        return Type{BaseType::Error, "", Unit::none(), SecurityLabel::Public};
    }

    std::string to_string() const;
};

struct TypeSpec {
    Type resolved{};
    SourceSpan span{};
};

enum class UnaryOp : std::uint8_t {
    Neg,
    Not,
};

enum class BinaryOp : std::uint8_t {
    Add,
    Sub,
    Mul,
    Div,
    Mod,
    Eq,
    Neq,
    Lt,
    Le,
    Gt,
    Ge,
    And,
    Or,
};

const char* unary_op_str(UnaryOp op);
const char* binary_op_str(BinaryOp op);

struct Expr;
using ExprPtr = std::unique_ptr<Expr>;

struct IntLitExpr {
    std::int64_t value = 0;
    Unit unit = Unit::none();
};

struct FloatLitExpr {
    double value = 0.0;
    Unit unit = Unit::none();
};

struct BoolLitExpr {
    bool value = false;
};

struct StringLitExpr {
    std::string value;
};

struct VarExpr {
    std::string name;
};

struct UnaryExpr {
    UnaryOp op = UnaryOp::Neg;
    ExprPtr operand;
};

struct BinaryExpr {
    BinaryOp op = BinaryOp::Add;
    ExprPtr lhs;
    ExprPtr rhs;
};

struct CallExpr {
    std::string callee;
    std::vector<ExprPtr> args;
};

struct ConvertExpr {
    Unit target_unit = Unit::none();
    ExprPtr arg;
    RationalScale resolved_ratio{1, 1};
};

struct FieldInit {
    std::string name;
    ExprPtr value;
    SourceSpan span{};
};

struct StructLitExpr {
    std::string struct_name;
    std::vector<FieldInit> fields;
};

struct FieldAccessExpr {
    ExprPtr object;
    std::string field_name;
    std::int32_t resolved_field_idx = -1;
};

using ExprNode = std::variant<
    IntLitExpr,
    FloatLitExpr,
    BoolLitExpr,
    StringLitExpr,
    VarExpr,
    UnaryExpr,
    BinaryExpr,
    CallExpr,
    ConvertExpr,
    StructLitExpr,
    FieldAccessExpr
>;

struct Expr {
    ExprNode node;
    SourceSpan span{};
    Type inferred_type = Type::make_error();
};

struct Stmt;
using StmtPtr = std::unique_ptr<Stmt>;

struct LetStmt {
    std::string name;
    std::optional<TypeSpec> type_ann;
    ExprPtr init;
    Type resolved_type = Type::make_error();
};

struct AssignStmt {
    std::string target_var;
    std::optional<std::string> field_name;
    std::int32_t resolved_field_idx = -1;
    ExprPtr value;
};

struct IfStmt {
    ExprPtr cond;
    std::vector<StmtPtr> then_body;
    std::vector<StmtPtr> else_body;
};

struct WhileStmt {
    ExprPtr cond;
    std::vector<StmtPtr> body;
};

struct ReturnStmt {
    ExprPtr value; // nullable for void return
};

struct ExprStmt {
    ExprPtr expr;
};

using StmtNode = std::variant<
    LetStmt,
    AssignStmt,
    IfStmt,
    WhileStmt,
    ReturnStmt,
    ExprStmt
>;

struct Stmt {
    StmtNode node;
    SourceSpan span{};
};

struct StructField {
    std::string name;
    TypeSpec type;
    SourceSpan span{};
};

struct StructDecl {
    std::string name;
    std::vector<StructField> fields;
    SourceSpan span{};
};

struct ParamDecl {
    std::string name;
    TypeSpec type;
    SourceSpan span{};
};

struct FnDecl {
    std::string name;
    std::vector<ParamDecl> params;
    TypeSpec return_type;
    std::vector<StmtPtr> body;
    SourceSpan span{};
};

struct Program {
    std::vector<StructDecl> structs;
    std::vector<FnDecl> functions;
};

} // namespace specflow
