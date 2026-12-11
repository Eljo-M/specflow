#pragma once

#include "specflow/ast.hpp"
#include "specflow/source.hpp"

#include <string>
#include <unordered_map>
#include <vector>

namespace specflow {

struct StructInfo {
    std::string name;
    std::vector<StructField> fields;
    std::unordered_map<std::string, std::int32_t> field_indices;
};

struct FnSig {
    std::string name;
    std::vector<Type> param_types;
    Type return_type;
};

class TypeChecker {
public:
    explicit TypeChecker(DiagnosticEngine& diag);

    bool check(Program& program);

    const std::unordered_map<std::string, StructInfo>& structs() const { return structs_; }
    const std::unordered_map<std::string, FnSig>& functions() const { return functions_; }

private:
    void register_structs(const Program& program);
    void register_functions(const Program& program);
    bool validate_type(const Type& t, SourceSpan span);

    void check_function(FnDecl& fn);
    void check_block(std::vector<StmtPtr>& stmts);
    void check_stmt(Stmt& stmt);
    Type check_expr(Expr& expr);
    Type check_call(CallExpr& call, SourceSpan span);

    void push_scope();
    void pop_scope();
    bool declare_var(const std::string& name, const Type& type, SourceSpan span);
    Type* lookup_var(const std::string& name);

    DiagnosticEngine& diag_;
    std::unordered_map<std::string, StructInfo> structs_;
    std::unordered_map<std::string, FnSig> functions_;
    std::vector<std::unordered_map<std::string, Type>> scopes_;

    Type current_fn_return_ = Type::make_void();
    std::string current_fn_name_;
    SecurityLabel pc_taint_ = SecurityLabel::Public;
};

} // namespace specflow
