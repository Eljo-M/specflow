#include "specflow/parser.hpp"

namespace specflow {

Parser::Parser(std::vector<Token> tokens, DiagnosticEngine& diag)
    : tokens_(std::move(tokens)), diag_(diag) {}

const Token& Parser::peek(std::size_t ahead) const {
    std::size_t idx = pos_ + ahead;
    if (idx >= tokens_.size()) {
        return tokens_.back();
    }
    return tokens_[idx];
}

const Token& Parser::previous() const {
    return pos_ > 0 ? tokens_[pos_ - 1] : tokens_[0];
}

const Token& Parser::advance() {
    if (!is_eof()) {
        ++pos_;
    }
    return previous();
}

bool Parser::check(TokenKind kind) const {
    return peek().kind == kind;
}

bool Parser::match(TokenKind kind) {
    if (check(kind)) {
        advance();
        return true;
    }
    return false;
}

const Token& Parser::expect(TokenKind kind, const char* context) {
    if (check(kind)) {
        return advance();
    }
    diag_.error("E1001",
                std::string("expected ") + token_kind_name(kind) + " " + context +
                    ", found " + token_kind_name(peek().kind),
                peek().span);
    return peek();
}

bool Parser::is_eof() const {
    return peek().kind == TokenKind::Eof;
}

void Parser::synchronize_stmt() {
    while (!is_eof()) {
        if (previous().kind == TokenKind::Semicolon) {
            return;
        }
        switch (peek().kind) {
            case TokenKind::KwLet:
            case TokenKind::KwIf:
            case TokenKind::KwWhile:
            case TokenKind::KwReturn:
            case TokenKind::KwFn:
            case TokenKind::KwStruct:
            case TokenKind::RBrace:
                return;
            default:
                advance();
                break;
        }
    }
}

void Parser::synchronize_top() {
    while (!is_eof()) {
        if (check(TokenKind::KwFn) || check(TokenKind::KwStruct)) {
            return;
        }
        advance();
    }
}

Program Parser::parse_program() {
    Program prog;
    while (!is_eof()) {
        if (check(TokenKind::KwStruct)) {
            if (auto s = parse_struct_decl()) {
                prog.structs.push_back(std::move(*s));
            } else {
                synchronize_top();
            }
        } else if (check(TokenKind::KwFn)) {
            if (auto f = parse_fn_decl()) {
                prog.functions.push_back(std::move(*f));
            } else {
                synchronize_top();
            }
        } else {
            diag_.error("E1002",
                        std::string("unexpected top-level token ") +
                            token_kind_name(peek().kind),
                        peek().span, "expected 'struct' or 'fn' declaration");
            advance();
            synchronize_top();
        }
    }
    return prog;
}

std::optional<StructDecl> Parser::parse_struct_decl() {
    const Token& kw = expect(TokenKind::KwStruct, "at start of struct declaration");
    const Token& name = expect(TokenKind::Ident, "for struct name");
    if (name.kind != TokenKind::Ident) {
        return std::nullopt;
    }
    expect(TokenKind::LBrace, "after struct name");

    StructDecl decl;
    decl.name = name.text;

    while (!is_eof() && !check(TokenKind::RBrace)) {
        const Token& fname = expect(TokenKind::Ident, "for struct field name");
        if (fname.kind != TokenKind::Ident) {
            synchronize_stmt();
            break;
        }
        expect(TokenKind::Colon, "after struct field name");
        TypeSpec ftype = parse_type_spec();
        decl.fields.push_back(StructField{
            fname.text,
            ftype,
            SourceSpan::merge(fname.span, ftype.span),
        });
        if (!match(TokenKind::Comma)) {
            break;
        }
    }

    const Token& rbrace = expect(TokenKind::RBrace, "after struct fields");
    decl.span = SourceSpan::merge(kw.span, rbrace.span);
    return decl;
}

std::optional<FnDecl> Parser::parse_fn_decl() {
    const Token& kw = expect(TokenKind::KwFn, "at start of function declaration");
    const Token& name = expect(TokenKind::Ident, "for function name");
    if (name.kind != TokenKind::Ident) {
        return std::nullopt;
    }
    expect(TokenKind::LParen, "after function name");

    FnDecl decl;
    decl.name = name.text;

    if (!check(TokenKind::RParen)) {
        while (!is_eof()) {
            const Token& pname = expect(TokenKind::Ident, "for parameter name");
            if (pname.kind != TokenKind::Ident) {
                break;
            }
            expect(TokenKind::Colon, "after parameter name");
            TypeSpec ptype = parse_type_spec();
            decl.params.push_back(ParamDecl{
                pname.text,
                ptype,
                SourceSpan::merge(pname.span, ptype.span),
            });
            if (!match(TokenKind::Comma)) {
                break;
            }
        }
    }
    expect(TokenKind::RParen, "after parameter list");

    if (match(TokenKind::Arrow)) {
        decl.return_type = parse_type_spec();
    } else {
        decl.return_type = TypeSpec{Type::make_void(), previous().span};
    }

    decl.body = parse_block();
    decl.span = SourceSpan::merge(kw.span, previous().span);
    return decl;
}

Unit Parser::parse_unit_annotation() {
    expect(TokenKind::Lt, "at start of unit annotation");
    const Token& first = expect(TokenKind::Ident, "for physical unit name");
    Unit result = Unit::none();
    if (first.kind == TokenKind::Ident) {
        auto u = Unit::from_atomic(first.text);
        if (!u) {
            diag_.error("E1003", "unknown physical unit '" + first.text + "'",
                        first.span,
                        "valid units: mg, mcg, g, kg, mL, L, ms, sec, min, hr, cents, USD");
        } else {
            result = *u;
        }
    }

    while (check(TokenKind::Star) || check(TokenKind::Slash)) {
        bool is_mul = match(TokenKind::Star);
        if (!is_mul) {
            advance(); // '/'
        }
        const Token& rhs_tok = expect(TokenKind::Ident, "for unit factor");
        if (rhs_tok.kind == TokenKind::Ident) {
            auto u = Unit::from_atomic(rhs_tok.text);
            if (!u) {
                diag_.error("E1003", "unknown physical unit '" + rhs_tok.text + "'",
                            rhs_tok.span);
            } else {
                result = is_mul ? result.multiply(*u) : result.divide(*u);
            }
        }
    }

    expect(TokenKind::Gt, "at end of unit annotation");
    return result;
}

TypeSpec Parser::parse_type_spec() {
    SourceSpan start = peek().span;
    SecurityLabel label = SecurityLabel::Public;
    if (match(TokenKind::AtPii)) {
        label = SecurityLabel::Pii;
    } else if (match(TokenKind::AtPublic)) {
        label = SecurityLabel::Public;
    }

    Type t = Type::make_error();
    if (match(TokenKind::KwInt)) {
        Unit u = check(TokenKind::Lt) ? parse_unit_annotation() : Unit::none();
        t = Type::make_int(u, label);
    } else if (match(TokenKind::KwFloat)) {
        Unit u = check(TokenKind::Lt) ? parse_unit_annotation() : Unit::none();
        t = Type::make_float(u, label);
    } else if (match(TokenKind::KwBool)) {
        t = Type::make_bool(label);
    } else if (match(TokenKind::KwStr)) {
        t = Type::make_str(label);
    } else if (match(TokenKind::KwVoid)) {
        t = Type::make_void();
        t.label = label;
    } else if (check(TokenKind::Ident)) {
        const Token& st = advance();
        t = Type::make_struct(st.text, label);
    } else {
        diag_.error("E1004",
                    std::string("expected type name, found ") +
                        token_kind_name(peek().kind),
                    peek().span);
    }
    return TypeSpec{t, SourceSpan::merge(start, previous().span)};
}

std::vector<StmtPtr> Parser::parse_block() {
    expect(TokenKind::LBrace, "at start of block");
    std::vector<StmtPtr> stmts;
    while (!is_eof() && !check(TokenKind::RBrace)) {
        auto s = parse_stmt();
        if (s) {
            stmts.push_back(std::move(s));
        } else {
            synchronize_stmt();
        }
    }
    expect(TokenKind::RBrace, "at end of block");
    return stmts;
}

StmtPtr Parser::parse_stmt() {
    if (check(TokenKind::KwLet)) return parse_let_stmt();
    if (check(TokenKind::KwIf)) return parse_if_stmt();
    if (check(TokenKind::KwWhile)) return parse_while_stmt();
    if (check(TokenKind::KwReturn)) return parse_return_stmt();

    // Check assignment: ident = expr; OR ident.field = expr;
    if (check(TokenKind::Ident) && peek(1).kind == TokenKind::Assign) {
        const Token& var = advance();
        advance(); // '='
        ExprPtr val = parse_expr();
        const Token& semi = expect(TokenKind::Semicolon, "after assignment");
        auto stmt = std::make_unique<Stmt>();
        stmt->span = SourceSpan::merge(var.span, semi.span);
        stmt->node = AssignStmt{var.text, std::nullopt, -1, std::move(val)};
        return stmt;
    }
    if (check(TokenKind::Ident) && peek(1).kind == TokenKind::Dot &&
        peek(2).kind == TokenKind::Ident && peek(3).kind == TokenKind::Assign) {
        const Token& var = advance();
        advance(); // '.'
        const Token& field = advance();
        advance(); // '='
        ExprPtr val = parse_expr();
        const Token& semi = expect(TokenKind::Semicolon, "after field assignment");
        auto stmt = std::make_unique<Stmt>();
        stmt->span = SourceSpan::merge(var.span, semi.span);
        stmt->node = AssignStmt{var.text, field.text, -1, std::move(val)};
        return stmt;
    }

    SourceSpan start = peek().span;
    ExprPtr expr = parse_expr();
    if (!expr) {
        advance();
        return nullptr;
    }
    const Token& semi = expect(TokenKind::Semicolon, "after expression statement");
    auto stmt = std::make_unique<Stmt>();
    stmt->span = SourceSpan::merge(start, semi.span);
    stmt->node = ExprStmt{std::move(expr)};
    return stmt;
}

StmtPtr Parser::parse_let_stmt() {
    const Token& kw = expect(TokenKind::KwLet, "at start of let statement");
    const Token& name = expect(TokenKind::Ident, "for variable name");
    std::optional<TypeSpec> type_ann;
    if (match(TokenKind::Colon)) {
        type_ann = parse_type_spec();
    }
    expect(TokenKind::Assign, "in let binding");
    ExprPtr init = parse_expr();
    const Token& semi = expect(TokenKind::Semicolon, "after let statement");

    auto stmt = std::make_unique<Stmt>();
    stmt->span = SourceSpan::merge(kw.span, semi.span);
    stmt->node = LetStmt{name.text, type_ann, std::move(init), Type::make_error()};
    return stmt;
}

StmtPtr Parser::parse_if_stmt() {
    const Token& kw = expect(TokenKind::KwIf, "at start of if statement");
    expect(TokenKind::LParen, "after 'if'");
    ExprPtr cond = parse_expr();
    expect(TokenKind::RParen, "after if condition");
    auto then_body = parse_block();
    std::vector<StmtPtr> else_body;
    if (match(TokenKind::KwElse)) {
        if (check(TokenKind::KwIf)) {
            else_body.push_back(parse_if_stmt());
        } else {
            else_body = parse_block();
        }
    }
    auto stmt = std::make_unique<Stmt>();
    stmt->span = SourceSpan::merge(kw.span, previous().span);
    stmt->node = IfStmt{std::move(cond), std::move(then_body), std::move(else_body)};
    return stmt;
}

StmtPtr Parser::parse_while_stmt() {
    const Token& kw = expect(TokenKind::KwWhile, "at start of while statement");
    expect(TokenKind::LParen, "after 'while'");
    ExprPtr cond = parse_expr();
    expect(TokenKind::RParen, "after while condition");
    auto body = parse_block();

    auto stmt = std::make_unique<Stmt>();
    stmt->span = SourceSpan::merge(kw.span, previous().span);
    stmt->node = WhileStmt{std::move(cond), std::move(body)};
    return stmt;
}

StmtPtr Parser::parse_return_stmt() {
    const Token& kw = expect(TokenKind::KwReturn, "at start of return statement");
    ExprPtr val;
    if (!check(TokenKind::Semicolon)) {
        val = parse_expr();
    }
    const Token& semi = expect(TokenKind::Semicolon, "after return statement");

    auto stmt = std::make_unique<Stmt>();
    stmt->span = SourceSpan::merge(kw.span, semi.span);
    stmt->node = ReturnStmt{std::move(val)};
    return stmt;
}

int Parser::binary_precedence(TokenKind kind) {
    switch (kind) {
        case TokenKind::OrOr:   return 1;
        case TokenKind::AndAnd: return 2;
        case TokenKind::Eq:
        case TokenKind::Neq:    return 3;
        case TokenKind::Lt:
        case TokenKind::Le:
        case TokenKind::Gt:
        case TokenKind::Ge:     return 4;
        case TokenKind::Plus:
        case TokenKind::Minus:  return 5;
        case TokenKind::Star:
        case TokenKind::Slash:
        case TokenKind::Percent:return 6;
        default:                return -1;
    }
}

std::optional<BinaryOp> Parser::token_to_binary_op(TokenKind kind) {
    switch (kind) {
        case TokenKind::Plus:    return BinaryOp::Add;
        case TokenKind::Minus:   return BinaryOp::Sub;
        case TokenKind::Star:    return BinaryOp::Mul;
        case TokenKind::Slash:   return BinaryOp::Div;
        case TokenKind::Percent: return BinaryOp::Mod;
        case TokenKind::Eq:      return BinaryOp::Eq;
        case TokenKind::Neq:     return BinaryOp::Neq;
        case TokenKind::Lt:      return BinaryOp::Lt;
        case TokenKind::Le:      return BinaryOp::Le;
        case TokenKind::Gt:      return BinaryOp::Gt;
        case TokenKind::Ge:      return BinaryOp::Ge;
        case TokenKind::AndAnd:  return BinaryOp::And;
        case TokenKind::OrOr:    return BinaryOp::Or;
        default:                 return std::nullopt;
    }
}

ExprPtr Parser::parse_expr(int min_prec) {
    ExprPtr lhs = parse_prefix();
    if (!lhs) {
        return nullptr;
    }
    lhs = parse_postfix(std::move(lhs));

    while (true) {
        int prec = binary_precedence(peek().kind);
        if (prec < min_prec) {
            break;
        }
        const Token& op_tok = advance();
        auto op = token_to_binary_op(op_tok.kind);
        ExprPtr rhs = parse_expr(prec + 1);
        if (!rhs) {
            return lhs;
        }
        auto bin = std::make_unique<Expr>();
        bin->span = SourceSpan::merge(lhs->span, rhs->span);
        bin->node = BinaryExpr{*op, std::move(lhs), std::move(rhs)};
        lhs = std::move(bin);
    }
    return lhs;
}

ExprPtr Parser::parse_prefix() {
    if (check(TokenKind::IntLit)) {
        const Token& tok = advance();
        Unit u = Unit::none();
        SourceSpan end_span = tok.span;
        if (check(TokenKind::Lt) &&
            peek().span.offset == tok.span.offset + tok.span.length) {
            u = parse_unit_annotation();
            end_span = previous().span;
        }
        auto e = std::make_unique<Expr>();
        e->span = SourceSpan::merge(tok.span, end_span);
        e->node = IntLitExpr{tok.int_val, u};
        return e;
    }
    if (check(TokenKind::FloatLit)) {
        const Token& tok = advance();
        Unit u = Unit::none();
        SourceSpan end_span = tok.span;
        if (check(TokenKind::Lt) &&
            peek().span.offset == tok.span.offset + tok.span.length) {
            u = parse_unit_annotation();
            end_span = previous().span;
        }
        auto e = std::make_unique<Expr>();
        e->span = SourceSpan::merge(tok.span, end_span);
        e->node = FloatLitExpr{tok.float_val, u};
        return e;
    }
    if (check(TokenKind::KwTrue) || check(TokenKind::KwFalse)) {
        const Token& tok = advance();
        auto e = std::make_unique<Expr>();
        e->span = tok.span;
        e->node = BoolLitExpr{tok.kind == TokenKind::KwTrue};
        return e;
    }
    if (check(TokenKind::StringLit)) {
        const Token& tok = advance();
        auto e = std::make_unique<Expr>();
        e->span = tok.span;
        e->node = StringLitExpr{tok.text};
        return e;
    }
    if (check(TokenKind::KwConvert)) {
        const Token& kw = advance();
        return parse_convert_expr(kw);
    }
    if (check(TokenKind::Ident)) {
        const Token& tok = advance();
        if (check(TokenKind::LParen)) {
            return parse_call(tok);
        }
        if (check(TokenKind::LBrace)) {
            return parse_struct_lit(tok);
        }
        auto e = std::make_unique<Expr>();
        e->span = tok.span;
        e->node = VarExpr{tok.text};
        return e;
    }
    if (check(TokenKind::Minus) || check(TokenKind::Bang)) {
        const Token& op_tok = advance();
        UnaryOp op = (op_tok.kind == TokenKind::Minus) ? UnaryOp::Neg : UnaryOp::Not;
        ExprPtr operand = parse_expr(7);
        if (!operand) {
            return nullptr;
        }
        auto e = std::make_unique<Expr>();
        e->span = SourceSpan::merge(op_tok.span, operand->span);
        e->node = UnaryExpr{op, std::move(operand)};
        return e;
    }
    if (check(TokenKind::LParen)) {
        const Token& lp = advance();
        ExprPtr inner = parse_expr();
        const Token& rp = expect(TokenKind::RParen, "after parenthesized expression");
        if (inner) {
            inner->span = SourceSpan::merge(lp.span, rp.span);
        }
        return inner;
    }

    diag_.error("E1005",
                std::string("expected expression, found ") +
                    token_kind_name(peek().kind),
                peek().span);
    return nullptr;
}

ExprPtr Parser::parse_postfix(ExprPtr lhs) {
    while (match(TokenKind::Dot)) {
        const Token& field = expect(TokenKind::Ident, "for field name after '.'");
        auto access = std::make_unique<Expr>();
        access->span = SourceSpan::merge(lhs->span, field.span);
        access->node = FieldAccessExpr{std::move(lhs), field.text, -1};
        lhs = std::move(access);
    }
    return lhs;
}

ExprPtr Parser::parse_call(const Token& ident_tok) {
    expect(TokenKind::LParen, "at start of argument list");
    std::vector<ExprPtr> args;
    if (!check(TokenKind::RParen)) {
        while (!is_eof()) {
            ExprPtr arg = parse_expr();
            if (arg) {
                args.push_back(std::move(arg));
            }
            if (!match(TokenKind::Comma)) {
                break;
            }
        }
    }
    const Token& rp = expect(TokenKind::RParen, "after argument list");
    auto e = std::make_unique<Expr>();
    e->span = SourceSpan::merge(ident_tok.span, rp.span);
    e->node = CallExpr{ident_tok.text, std::move(args)};
    return e;
}

ExprPtr Parser::parse_struct_lit(const Token& name_tok) {
    expect(TokenKind::LBrace, "at start of struct literal");
    std::vector<FieldInit> fields;
    while (!is_eof() && !check(TokenKind::RBrace)) {
        const Token& fname = expect(TokenKind::Ident, "for struct literal field name");
        expect(TokenKind::Colon, "after field name in struct literal");
        ExprPtr fval = parse_expr();
        SourceSpan fspan = fval ? SourceSpan::merge(fname.span, fval->span) : fname.span;
        fields.push_back(FieldInit{fname.text, std::move(fval), fspan});
        if (!match(TokenKind::Comma)) {
            break;
        }
    }
    const Token& rb = expect(TokenKind::RBrace, "at end of struct literal");
    auto e = std::make_unique<Expr>();
    e->span = SourceSpan::merge(name_tok.span, rb.span);
    e->node = StructLitExpr{name_tok.text, std::move(fields)};
    return e;
}

ExprPtr Parser::parse_convert_expr(const Token& kw_tok) {
    Unit target = parse_unit_annotation();
    expect(TokenKind::LParen, "after convert<unit>");
    ExprPtr arg = parse_expr();
    const Token& rp = expect(TokenKind::RParen, "after convert argument");
    auto e = std::make_unique<Expr>();
    e->span = SourceSpan::merge(kw_tok.span, rp.span);
    e->node = ConvertExpr{target, std::move(arg), RationalScale(1, 1)};
    return e;
}

} // namespace specflow
