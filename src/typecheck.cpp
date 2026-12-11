#include "specflow/typecheck.hpp"

#include <unordered_set>

namespace specflow {

TypeChecker::TypeChecker(DiagnosticEngine& diag) : diag_(diag) {}

bool TypeChecker::check(Program& program) {
    structs_.clear();
    functions_.clear();
    scopes_.clear();

    register_structs(program);
    register_functions(program);

    for (auto& fn : program.functions) {
        check_function(fn);
    }

    return !diag_.has_errors();
}

void TypeChecker::register_structs(const Program& program) {
    for (const auto& s : program.structs) {
        if (structs_.count(s.name)) {
            diag_.error("E2001", "duplicate struct declaration '" + s.name + "'", s.span);
            continue;
        }
        StructInfo info;
        info.name = s.name;
        for (std::size_t i = 0; i < s.fields.size(); ++i) {
            const auto& f = s.fields[i];
            if (info.field_indices.count(f.name)) {
                diag_.error("E2002",
                            "duplicate field '" + f.name + "' in struct '" + s.name + "'",
                            f.span);
                continue;
            }
            info.field_indices[f.name] = static_cast<std::int32_t>(i);
            info.fields.push_back(f);
        }
        structs_.emplace(s.name, std::move(info));
    }

    // Validate all struct field types
    for (const auto& s : program.structs) {
        for (const auto& f : s.fields) {
            validate_type(f.type.resolved, f.type.span);
        }
    }
}

void TypeChecker::register_functions(const Program& program) {
    static const std::unordered_set<std::string> builtins = {
        "emit_public", "redact", "assert", "abs", "min", "max"
    };

    for (const auto& fn : program.functions) {
        if (builtins.count(fn.name)) {
            diag_.error("E2003", "cannot redefine built-in function '" + fn.name + "'", fn.span);
            continue;
        }
        if (functions_.count(fn.name)) {
            diag_.error("E2004", "duplicate function declaration '" + fn.name + "'", fn.span);
            continue;
        }
        FnSig sig;
        sig.name = fn.name;
        for (const auto& p : fn.params) {
            validate_type(p.type.resolved, p.type.span);
            sig.param_types.push_back(p.type.resolved);
        }
        validate_type(fn.return_type.resolved, fn.return_type.span);
        sig.return_type = fn.return_type.resolved;
        functions_.emplace(fn.name, std::move(sig));
    }
}

bool TypeChecker::validate_type(const Type& t, SourceSpan span) {
    if (t.is_error()) {
        return false;
    }
    if (t.base == BaseType::Struct && !structs_.count(t.struct_name)) {
        diag_.error("E2005", "unknown struct type '" + t.struct_name + "'", span);
        return false;
    }
    return true;
}

void TypeChecker::push_scope() {
    scopes_.emplace_back();
}

void TypeChecker::pop_scope() {
    if (!scopes_.empty()) {
        scopes_.pop_back();
    }
}

bool TypeChecker::declare_var(const std::string& name, const Type& type, SourceSpan span) {
    if (scopes_.empty()) {
        return false;
    }
    auto& top = scopes_.back();
    if (top.count(name)) {
        diag_.error("E2006", "redeclaration of variable '" + name + "' in same scope", span);
        return false;
    }
    top.emplace(name, type);
    return true;
}

Type* TypeChecker::lookup_var(const std::string& name) {
    for (auto it = scopes_.rbegin(); it != scopes_.rend(); ++it) {
        auto found = it->find(name);
        if (found != it->end()) {
            return &found->second;
        }
    }
    return nullptr;
}

void TypeChecker::check_function(FnDecl& fn) {
    current_fn_name_ = fn.name;
    current_fn_return_ = fn.return_type.resolved;
    pc_taint_ = SecurityLabel::Public;

    push_scope();
    for (const auto& p : fn.params) {
        declare_var(p.name, p.type.resolved, p.span);
    }
    check_block(fn.body);
    pop_scope();
}

void TypeChecker::check_block(std::vector<StmtPtr>& stmts) {
    push_scope();
    for (auto& s : stmts) {
        if (s) {
            check_stmt(*s);
        }
    }
    pop_scope();
}

void TypeChecker::check_stmt(Stmt& stmt) {
    if (auto* let_s = std::get_if<LetStmt>(&stmt.node)) {
        Type init_t = let_s->init ? check_expr(*let_s->init) : Type::make_error();
        SecurityLabel eff_taint = join_label(pc_taint_, init_t.label);

        if (let_s->type_ann.has_value()) {
            Type decl_t = let_s->type_ann->resolved;
            validate_type(decl_t, let_s->type_ann->span);
            if (!init_t.is_error() && !decl_t.is_error()) {
                if (!decl_t.same_value_type(init_t)) {
                    if (decl_t.is_numeric() && init_t.is_numeric() &&
                        decl_t.base == init_t.base && decl_t.unit != init_t.unit) {
                        std::string hint = decl_t.unit.same_dimension(init_t.unit)
                            ? ("use convert<" + decl_t.unit.to_string() + ">(...) for explicit unit conversion")
                            : "physical dimensions are incompatible";
                        diag_.error("E2101",
                                    "unit mismatch in 'let " + let_s->name + "': expected '" +
                                        decl_t.to_string() + "', got '" + init_t.to_string() + "'",
                                    stmt.span, std::move(hint));
                    } else {
                        diag_.error("E2010",
                                    "type mismatch in 'let " + let_s->name + "': expected '" +
                                        decl_t.to_string() + "', got '" + init_t.to_string() + "'",
                                    stmt.span);
                    }
                }
                if (decl_t.label == SecurityLabel::Public && eff_taint == SecurityLabel::Pii) {
                    if (init_t.label == SecurityLabel::Pii) {
                        diag_.error("E2201",
                                    "PII taint violation: cannot assign @pii value to @public variable '" +
                                        let_s->name + "'",
                                    stmt.span,
                                    "annotate '" + let_s->name + "' as @pii or sanitize with redact(...)");
                    } else {
                        diag_.error("E2202",
                                    "implicit PII flow violation: cannot initialize @public variable '" +
                                        let_s->name + "' inside @pii-tainted control flow",
                                    stmt.span,
                                    "annotate '" + let_s->name + "' as @pii to contain control-flow taint");
                    }
                }
            }
            let_s->resolved_type = decl_t;
            declare_var(let_s->name, decl_t, stmt.span);
        } else {
            Type inferred = init_t;
            inferred.label = eff_taint;
            let_s->resolved_type = inferred;
            declare_var(let_s->name, inferred, stmt.span);
        }
        return;
    }

    if (auto* assign_s = std::get_if<AssignStmt>(&stmt.node)) {
        Type* var_t = lookup_var(assign_s->target_var);
        Type val_t = assign_s->value ? check_expr(*assign_s->value) : Type::make_error();
        if (!var_t) {
            diag_.error("E2007", "undefined variable '" + assign_s->target_var + "'", stmt.span);
            return;
        }
        if (var_t->is_error() || val_t.is_error()) {
            return;
        }

        Type target_t = *var_t;
        std::string target_desc = assign_s->target_var;

        if (assign_s->field_name.has_value()) {
            if (var_t->base != BaseType::Struct) {
                diag_.error("E2011",
                            "cannot assign field '" + *assign_s->field_name +
                                "' on non-struct variable '" + assign_s->target_var + "'",
                            stmt.span);
                return;
            }
            auto sit = structs_.find(var_t->struct_name);
            if (sit == structs_.end()) {
                return;
            }
            auto fit = sit->second.field_indices.find(*assign_s->field_name);
            if (fit == sit->second.field_indices.end()) {
                diag_.error("E2012",
                            "struct '" + var_t->struct_name + "' has no field '" +
                                *assign_s->field_name + "'",
                            stmt.span);
                return;
            }
            assign_s->resolved_field_idx = fit->second;
            target_t = sit->second.fields[static_cast<std::size_t>(fit->second)].type.resolved;
            target_t.label = join_label(var_t->label, target_t.label);
            target_desc = assign_s->target_var + "." + *assign_s->field_name;
        }

        if (!target_t.same_value_type(val_t)) {
            if (target_t.is_numeric() && val_t.is_numeric() &&
                target_t.base == val_t.base && target_t.unit != val_t.unit) {
                std::string hint = target_t.unit.same_dimension(val_t.unit)
                    ? ("use convert<" + target_t.unit.to_string() + ">(...) for explicit unit conversion")
                    : "physical dimensions are incompatible";
                diag_.error("E2101",
                            "unit mismatch in assignment to '" + target_desc + "': expected '" +
                                target_t.to_string() + "', got '" + val_t.to_string() + "'",
                            stmt.span, std::move(hint));
            } else {
                diag_.error("E2010",
                            "type mismatch in assignment to '" + target_desc + "': expected '" +
                                target_t.to_string() + "', got '" + val_t.to_string() + "'",
                            stmt.span);
            }
        }

        SecurityLabel eff_taint = join_label(pc_taint_, val_t.label);
        if (target_t.label == SecurityLabel::Public && eff_taint == SecurityLabel::Pii) {
            if (val_t.label == SecurityLabel::Pii) {
                diag_.error("E2201",
                            "PII taint violation: cannot assign @pii value to @public target '" +
                                target_desc + "'",
                            stmt.span,
                            "use redact(...) before assigning to @public state");
            } else {
                diag_.error("E2202",
                            "implicit PII flow violation: cannot assign to @public target '" +
                                target_desc + "' inside @pii-tainted branch or loop",
                            stmt.span,
                            "control-flow dependency on @pii data would leak information");
            }
        }
        return;
    }

    if (auto* if_s = std::get_if<IfStmt>(&stmt.node)) {
        Type cond_t = if_s->cond ? check_expr(*if_s->cond) : Type::make_error();
        if (!cond_t.is_error() && cond_t.base != BaseType::Bool) {
            diag_.error("E2013",
                        "if condition must be 'bool', got '" + cond_t.to_string() + "'",
                        if_s->cond->span);
        }
        SecurityLabel saved_pc = pc_taint_;
        pc_taint_ = join_label(pc_taint_, cond_t.label);
        check_block(if_s->then_body);
        if (!if_s->else_body.empty()) {
            check_block(if_s->else_body);
        }
        pc_taint_ = saved_pc;
        return;
    }

    if (auto* while_s = std::get_if<WhileStmt>(&stmt.node)) {
        Type cond_t = while_s->cond ? check_expr(*while_s->cond) : Type::make_error();
        if (!cond_t.is_error() && cond_t.base != BaseType::Bool) {
            diag_.error("E2014",
                        "while condition must be 'bool', got '" + cond_t.to_string() + "'",
                        while_s->cond->span);
        }
        SecurityLabel saved_pc = pc_taint_;
        pc_taint_ = join_label(pc_taint_, cond_t.label);
        check_block(while_s->body);
        pc_taint_ = saved_pc;
        return;
    }

    if (auto* ret_s = std::get_if<ReturnStmt>(&stmt.node)) {
        if (!ret_s->value) {
            if (current_fn_return_.base != BaseType::Void && !current_fn_return_.is_error()) {
                diag_.error("E2015",
                            "function '" + current_fn_name_ + "' expects return type '" +
                                current_fn_return_.to_string() + "', found bare 'return'",
                            stmt.span);
            }
            if (current_fn_return_.label == SecurityLabel::Public &&
                pc_taint_ == SecurityLabel::Pii) {
                diag_.error("E2203",
                            "implicit PII flow violation: early return inside @pii branch in @public function '" +
                                current_fn_name_ + "'",
                            stmt.span);
            }
            return;
        }

        Type val_t = check_expr(*ret_s->value);
        if (!val_t.is_error() && !current_fn_return_.is_error()) {
            if (!current_fn_return_.same_value_type(val_t)) {
                diag_.error("E2015",
                            "return type mismatch in function '" + current_fn_name_ +
                                "': expected '" + current_fn_return_.to_string() +
                                "', got '" + val_t.to_string() + "'",
                            stmt.span);
            }
            SecurityLabel eff_taint = join_label(pc_taint_, val_t.label);
            if (current_fn_return_.label == SecurityLabel::Public &&
                eff_taint == SecurityLabel::Pii) {
                diag_.error("E2203",
                            "PII taint violation: cannot return @pii value from @public function '" +
                                current_fn_name_ + "'",
                            stmt.span,
                            "annotate function return type as @pii or sanitize with redact(...)");
            }
        }
        return;
    }

    if (auto* expr_s = std::get_if<ExprStmt>(&stmt.node)) {
        if (expr_s->expr) {
            check_expr(*expr_s->expr);
        }
        return;
    }
}

Type TypeChecker::check_expr(Expr& expr) {
    Type result = Type::make_error();

    if (auto* lit = std::get_if<IntLitExpr>(&expr.node)) {
        result = Type::make_int(lit->unit, SecurityLabel::Public);
    } else if (auto* lit = std::get_if<FloatLitExpr>(&expr.node)) {
        result = Type::make_float(lit->unit, SecurityLabel::Public);
    } else if (std::holds_alternative<BoolLitExpr>(expr.node)) {
        result = Type::make_bool(SecurityLabel::Public);
    } else if (std::holds_alternative<StringLitExpr>(expr.node)) {
        result = Type::make_str(SecurityLabel::Public);
    } else if (auto* var = std::get_if<VarExpr>(&expr.node)) {
        Type* found = lookup_var(var->name);
        if (!found) {
            diag_.error("E2007", "undefined variable '" + var->name + "'", expr.span);
            result = Type::make_error();
        } else {
            result = *found;
        }
    } else if (auto* un = std::get_if<UnaryExpr>(&expr.node)) {
        Type op_t = check_expr(*un->operand);
        if (op_t.is_error()) {
            result = Type::make_error();
        } else if (un->op == UnaryOp::Neg) {
            if (!op_t.is_numeric()) {
                diag_.error("E2020",
                            "unary '-' requires numeric operand, got '" + op_t.to_string() + "'",
                            expr.span);
                result = Type::make_error();
            } else {
                result = op_t;
            }
        } else {
            if (op_t.base != BaseType::Bool) {
                diag_.error("E2020",
                            "unary '!' requires 'bool' operand, got '" + op_t.to_string() + "'",
                            expr.span);
                result = Type::make_error();
            } else {
                result = op_t;
            }
        }
    } else if (auto* bin = std::get_if<BinaryExpr>(&expr.node)) {
        Type lt = check_expr(*bin->lhs);
        Type rt = check_expr(*bin->rhs);
        if (lt.is_error() || rt.is_error()) {
            result = Type::make_error();
        } else {
            SecurityLabel joined = join_label(lt.label, rt.label);
            switch (bin->op) {
                case BinaryOp::Add:
                case BinaryOp::Sub:
                    if (bin->op == BinaryOp::Add && lt.base == BaseType::Str &&
                        rt.base == BaseType::Str) {
                        result = Type::make_str(joined);
                    } else if (!lt.is_numeric() || lt.base != rt.base) {
                        diag_.error("E2021",
                                    std::string("operator '") + binary_op_str(bin->op) +
                                        "' requires matching numeric operands, got '" +
                                        lt.to_string() + "' and '" + rt.to_string() + "'",
                                    expr.span);
                    } else if (lt.unit != rt.unit) {
                        std::string hint = lt.unit.same_dimension(rt.unit)
                            ? ("use convert<" + lt.unit.to_string() + ">(...) to explicitly align units")
                            : "cannot combine quantities of different physical dimensions";
                        diag_.error("E2101",
                                    std::string("unit mismatch in '") + binary_op_str(bin->op) +
                                        "': cannot combine '" + lt.unit.to_string() + "' and '" +
                                        rt.unit.to_string() + "'",
                                    expr.span, std::move(hint));
                    } else {
                        result = Type{lt.base, "", lt.unit, joined};
                    }
                    break;

                case BinaryOp::Mul:
                case BinaryOp::Div:
                    if (!lt.is_numeric() || lt.base != rt.base) {
                        diag_.error("E2021",
                                    std::string("operator '") + binary_op_str(bin->op) +
                                        "' requires matching numeric operands, got '" +
                                        lt.to_string() + "' and '" + rt.to_string() + "'",
                                    expr.span);
                    } else {
                        Unit out_u = (bin->op == BinaryOp::Mul)
                                         ? lt.unit.multiply(rt.unit)
                                         : lt.unit.divide(rt.unit);
                        result = Type{lt.base, "", out_u, joined};
                    }
                    break;

                case BinaryOp::Mod:
                    if (lt.base != BaseType::Int || rt.base != BaseType::Int) {
                        diag_.error("E2021",
                                    "operator '%' requires 'int' operands, got '" +
                                        lt.to_string() + "' and '" + rt.to_string() + "'",
                                    expr.span);
                    } else if (lt.unit != rt.unit && !rt.unit.is_none()) {
                        diag_.error("E2101",
                                    "unit mismatch in '%': '" + lt.unit.to_string() +
                                        "' and '" + rt.unit.to_string() + "'",
                                    expr.span);
                    } else {
                        result = Type::make_int(lt.unit, joined);
                    }
                    break;

                case BinaryOp::Lt:
                case BinaryOp::Le:
                case BinaryOp::Gt:
                case BinaryOp::Ge:
                    if (!lt.is_numeric() || lt.base != rt.base) {
                        diag_.error("E2022",
                                    std::string("comparison '") + binary_op_str(bin->op) +
                                        "' requires matching numeric types, got '" +
                                        lt.to_string() + "' and '" + rt.to_string() + "'",
                                    expr.span);
                    } else if (lt.unit != rt.unit) {
                        std::string hint = lt.unit.same_dimension(rt.unit)
                            ? ("use convert<" + lt.unit.to_string() + ">(...) before comparing")
                            : "cannot compare quantities of different physical dimensions";
                        diag_.error("E2101",
                                    std::string("unit mismatch in comparison '") +
                                        binary_op_str(bin->op) + "': '" + lt.unit.to_string() +
                                        "' vs '" + rt.unit.to_string() + "'",
                                    expr.span, std::move(hint));
                    } else {
                        result = Type::make_bool(joined);
                    }
                    break;

                case BinaryOp::Eq:
                case BinaryOp::Neq:
                    if (!lt.same_value_type(rt)) {
                        if (lt.is_numeric() && rt.is_numeric() && lt.base == rt.base &&
                            lt.unit != rt.unit) {
                            diag_.error("E2101",
                                        "unit mismatch in equality comparison: '" +
                                            lt.unit.to_string() + "' vs '" + rt.unit.to_string() + "'",
                                        expr.span);
                        } else {
                            diag_.error("E2022",
                                        "equality comparison requires matching types, got '" +
                                            lt.to_string() + "' and '" + rt.to_string() + "'",
                                        expr.span);
                        }
                    } else {
                        result = Type::make_bool(joined);
                    }
                    break;

                case BinaryOp::And:
                case BinaryOp::Or:
                    if (lt.base != BaseType::Bool || rt.base != BaseType::Bool) {
                        diag_.error("E2023",
                                    std::string("logical '") + binary_op_str(bin->op) +
                                        "' requires 'bool' operands, got '" + lt.to_string() +
                                        "' and '" + rt.to_string() + "'",
                                    expr.span);
                    } else {
                        result = Type::make_bool(joined);
                    }
                    break;
            }
        }
    } else if (auto* call = std::get_if<CallExpr>(&expr.node)) {
        result = check_call(*call, expr.span);
    } else if (auto* conv = std::get_if<ConvertExpr>(&expr.node)) {
        Type arg_t = conv->arg ? check_expr(*conv->arg) : Type::make_error();
        if (!arg_t.is_error()) {
            if (!arg_t.is_numeric()) {
                diag_.error("E2103",
                            "convert<...> requires a numeric operand, got '" + arg_t.to_string() + "'",
                            expr.span);
            } else if (!arg_t.unit.same_dimension(conv->target_unit)) {
                diag_.error("E2103",
                            "cannot convert from '" + arg_t.unit.to_string() + "' to '" +
                                conv->target_unit.to_string() + "': incompatible physical dimensions",
                            expr.span);
            } else {
                conv->resolved_ratio = arg_t.unit.conversion_ratio_to(conv->target_unit);
                result = Type{arg_t.base, "", conv->target_unit, arg_t.label};
            }
        }
    } else if (auto* slit = std::get_if<StructLitExpr>(&expr.node)) {
        auto sit = structs_.find(slit->struct_name);
        if (sit == structs_.end()) {
            diag_.error("E2005", "unknown struct '" + slit->struct_name + "'", expr.span);
        } else {
            const StructInfo& info = sit->second;
            std::vector<bool> seen(info.fields.size(), false);
            for (auto& fi : slit->fields) {
                Type vt = fi.value ? check_expr(*fi.value) : Type::make_error();
                auto fit = info.field_indices.find(fi.name);
                if (fit == info.field_indices.end()) {
                    diag_.error("E2012",
                                "struct '" + info.name + "' has no field '" + fi.name + "'",
                                fi.span);
                    continue;
                }
                std::size_t idx = static_cast<std::size_t>(fit->second);
                if (seen[idx]) {
                    diag_.error("E2016",
                                "duplicate field '" + fi.name + "' in struct literal '" +
                                    info.name + "'",
                                fi.span);
                }
                seen[idx] = true;
                const Type& expected = info.fields[idx].type.resolved;
                if (!vt.is_error() && !expected.is_error()) {
                    if (!expected.same_value_type(vt)) {
                        diag_.error("E2010",
                                    "field '" + fi.name + "' expects '" + expected.to_string() +
                                        "', got '" + vt.to_string() + "'",
                                    fi.span);
                    }
                    if (expected.label == SecurityLabel::Public &&
                        vt.label == SecurityLabel::Pii) {
                        diag_.error("E2201",
                                    "PII taint violation: cannot store @pii value in @public field '" +
                                        info.name + "." + fi.name + "'",
                                    fi.span);
                    }
                }
            }
            for (std::size_t i = 0; i < info.fields.size(); ++i) {
                if (!seen[i]) {
                    diag_.error("E2017",
                                "missing field '" + info.fields[i].name +
                                    "' in struct literal '" + info.name + "'",
                                expr.span);
                }
            }
            result = Type::make_struct(info.name, SecurityLabel::Public);
        }
    } else if (auto* fa = std::get_if<FieldAccessExpr>(&expr.node)) {
        Type obj_t = fa->object ? check_expr(*fa->object) : Type::make_error();
        if (!obj_t.is_error()) {
            if (obj_t.base != BaseType::Struct) {
                diag_.error("E2011",
                            "cannot access field '" + fa->field_name +
                                "' on non-struct type '" + obj_t.to_string() + "'",
                            expr.span);
            } else {
                auto sit = structs_.find(obj_t.struct_name);
                if (sit != structs_.end()) {
                    auto fit = sit->second.field_indices.find(fa->field_name);
                    if (fit == sit->second.field_indices.end()) {
                        diag_.error("E2012",
                                    "struct '" + obj_t.struct_name + "' has no field '" +
                                        fa->field_name + "'",
                                    expr.span);
                    } else {
                        fa->resolved_field_idx = fit->second;
                        Type ft = sit->second.fields[static_cast<std::size_t>(fit->second)].type.resolved;
                        ft.label = join_label(obj_t.label, ft.label);
                        result = ft;
                    }
                }
            }
        }
    }

    expr.inferred_type = result;
    return result;
}

Type TypeChecker::check_call(CallExpr& call, SourceSpan span) {
    std::vector<Type> arg_types;
    arg_types.reserve(call.args.size());
    for (auto& a : call.args) {
        arg_types.push_back(a ? check_expr(*a) : Type::make_error());
    }

    // Built-in: emit_public(val)
    if (call.callee == "emit_public") {
        if (call.args.size() != 1) {
            diag_.error("E2030", "emit_public expects exactly 1 argument", span);
            return Type::make_void();
        }
        if (pc_taint_ == SecurityLabel::Pii) {
            diag_.error("E2205",
                        "implicit PII flow violation: cannot call emit_public(...) inside @pii-tainted branch or loop",
                        span,
                        "emitting to a @public sink conditionally on @pii data leaks information");
        }
        if (!arg_types[0].is_error()) {
            if (arg_types[0].base == BaseType::Void || arg_types[0].base == BaseType::Struct) {
                diag_.error("E2031",
                            "emit_public does not accept type '" + arg_types[0].to_string() + "'",
                            span);
            } else if (arg_types[0].label == SecurityLabel::Pii) {
                diag_.error("E2204",
                            "PII leak blocked: cannot pass @pii value of type '" +
                                arg_types[0].to_string() + "' to @public sink 'emit_public'",
                            call.args[0]->span,
                            "wrap the value in redact(...) before emitting to a @public sink");
            }
        }
        return Type::make_void();
    }

    // Built-in: redact(val) -> @public str
    if (call.callee == "redact") {
        if (call.args.size() != 1) {
            diag_.error("E2030", "redact expects exactly 1 argument", span);
            return Type::make_str(SecurityLabel::Public);
        }
        if (!arg_types[0].is_error() && arg_types[0].base == BaseType::Void) {
            diag_.error("E2031", "redact cannot be applied to void", span);
        }
        return Type::make_str(SecurityLabel::Public);
    }

    // Built-in: assert(cond)
    if (call.callee == "assert") {
        if (call.args.size() != 1) {
            diag_.error("E2030", "assert expects exactly 1 argument", span);
            return Type::make_void();
        }
        if (!arg_types[0].is_error() && arg_types[0].base != BaseType::Bool) {
            diag_.error("E2031",
                        "assert requires 'bool', got '" + arg_types[0].to_string() + "'",
                        call.args[0]->span);
        }
        return Type::make_void();
    }

    // Built-in: abs(x)
    if (call.callee == "abs") {
        if (call.args.size() != 1) {
            diag_.error("E2030", "abs expects exactly 1 argument", span);
            return Type::make_error();
        }
        if (arg_types[0].is_error()) return Type::make_error();
        if (!arg_types[0].is_numeric()) {
            diag_.error("E2031", "abs requires numeric argument, got '" + arg_types[0].to_string() + "'", span);
            return Type::make_error();
        }
        return arg_types[0];
    }

    // Built-in: min(a, b) / max(a, b)
    if (call.callee == "min" || call.callee == "max") {
        if (call.args.size() != 2) {
            diag_.error("E2030", call.callee + " expects exactly 2 arguments", span);
            return Type::make_error();
        }
        if (arg_types[0].is_error() || arg_types[1].is_error()) return Type::make_error();
        if (!arg_types[0].is_numeric() || arg_types[0].base != arg_types[1].base) {
            diag_.error("E2031", call.callee + " requires matching numeric types", span);
            return Type::make_error();
        }
        if (arg_types[0].unit != arg_types[1].unit) {
            diag_.error("E2101",
                        "unit mismatch in " + call.callee + ": '" +
                            arg_types[0].unit.to_string() + "' vs '" +
                            arg_types[1].unit.to_string() + "'",
                        span);
            return Type::make_error();
        }
        Type out = arg_types[0];
        out.label = join_label(arg_types[0].label, arg_types[1].label);
        return out;
    }

    // User-defined function
    auto fit = functions_.find(call.callee);
    if (fit == functions_.end()) {
        diag_.error("E2008", "undefined function '" + call.callee + "'", span);
        return Type::make_error();
    }

    const FnSig& sig = fit->second;
    if (arg_types.size() != sig.param_types.size()) {
        diag_.error("E2030",
                    "function '" + sig.name + "' expects " +
                        std::to_string(sig.param_types.size()) + " argument(s), got " +
                        std::to_string(arg_types.size()),
                    span);
        return sig.return_type;
    }

    for (std::size_t i = 0; i < arg_types.size(); ++i) {
        if (arg_types[i].is_error() || sig.param_types[i].is_error()) {
            continue;
        }
        if (!sig.param_types[i].same_value_type(arg_types[i])) {
            if (sig.param_types[i].is_numeric() && arg_types[i].is_numeric() &&
                sig.param_types[i].base == arg_types[i].base &&
                sig.param_types[i].unit != arg_types[i].unit) {
                diag_.error("E2101",
                            "unit mismatch for argument " + std::to_string(i + 1) +
                                " of '" + sig.name + "': expected '" +
                                sig.param_types[i].to_string() + "', got '" +
                                arg_types[i].to_string() + "'",
                            call.args[i]->span);
            } else {
                diag_.error("E2010",
                            "type mismatch for argument " + std::to_string(i + 1) +
                                " of '" + sig.name + "': expected '" +
                                sig.param_types[i].to_string() + "', got '" +
                                arg_types[i].to_string() + "'",
                            call.args[i]->span);
            }
        }
        if (sig.param_types[i].label == SecurityLabel::Public &&
            arg_types[i].label == SecurityLabel::Pii) {
            diag_.error("E2201",
                        "PII taint violation: cannot pass @pii argument to @public parameter " +
                            std::to_string(i + 1) + " of '" + sig.name + "'",
                        call.args[i]->span,
                        "annotate parameter as @pii or sanitize with redact(...)");
        }
    }

    return sig.return_type;
}

} // namespace specflow
