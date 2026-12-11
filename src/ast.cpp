#include "specflow/ast.hpp"

#include <sstream>

namespace specflow {

std::string Type::to_string() const {
    std::ostringstream oss;
    if (label == SecurityLabel::Pii) {
        oss << "@pii ";
    }
    switch (base) {
        case BaseType::Int:
            oss << "int";
            if (!unit.is_none()) {
                oss << "<" << unit.to_string() << ">";
            }
            break;
        case BaseType::Float:
            oss << "float";
            if (!unit.is_none()) {
                oss << "<" << unit.to_string() << ">";
            }
            break;
        case BaseType::Bool:
            oss << "bool";
            break;
        case BaseType::Str:
            oss << "str";
            break;
        case BaseType::Void:
            oss << "void";
            break;
        case BaseType::Struct:
            oss << struct_name;
            break;
        case BaseType::Error:
            oss << "<error>";
            break;
    }
    return oss.str();
}

const char* unary_op_str(UnaryOp op) {
    switch (op) {
        case UnaryOp::Neg: return "-";
        case UnaryOp::Not: return "!";
    }
    return "?";
}

const char* binary_op_str(BinaryOp op) {
    switch (op) {
        case BinaryOp::Add: return "+";
        case BinaryOp::Sub: return "-";
        case BinaryOp::Mul: return "*";
        case BinaryOp::Div: return "/";
        case BinaryOp::Mod: return "%";
        case BinaryOp::Eq:  return "==";
        case BinaryOp::Neq: return "!=";
        case BinaryOp::Lt:  return "<";
        case BinaryOp::Le:  return "<=";
        case BinaryOp::Gt:  return ">";
        case BinaryOp::Ge:  return ">=";
        case BinaryOp::And: return "&&";
        case BinaryOp::Or:  return "||";
    }
    return "?";
}

} // namespace specflow
