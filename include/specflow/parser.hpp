#pragma once

#include "specflow/ast.hpp"
#include "specflow/lexer.hpp"

#include <optional>
#include <vector>

namespace specflow {

class Parser {
public:
    Parser(std::vector<Token> tokens, DiagnosticEngine& diag);

    Program parse_program();

private:
    const Token& peek(std::size_t ahead = 0) const;
    const Token& previous() const;
    const Token& advance();
    bool check(TokenKind kind) const;
    bool match(TokenKind kind);
    const Token& expect(TokenKind kind, const char* context);
    bool is_eof() const;
    void synchronize_stmt();
    void synchronize_top();

    // Declarations
    std::optional<StructDecl> parse_struct_decl();
    std::optional<FnDecl> parse_fn_decl();

    // Types & Units
    TypeSpec parse_type_spec();
    Unit parse_unit_annotation();

    // Statements
    std::vector<StmtPtr> parse_block();
    StmtPtr parse_stmt();
    StmtPtr parse_let_stmt();
    StmtPtr parse_if_stmt();
    StmtPtr parse_while_stmt();
    StmtPtr parse_return_stmt();

    // Pratt Expression Parser
    ExprPtr parse_expr(int min_prec = 0);
    ExprPtr parse_prefix();
    ExprPtr parse_postfix(ExprPtr lhs);
    ExprPtr parse_call(const Token& ident_tok);
    ExprPtr parse_struct_lit(const Token& name_tok);
    ExprPtr parse_convert_expr(const Token& kw_tok);

    static int binary_precedence(TokenKind kind);
    static std::optional<BinaryOp> token_to_binary_op(TokenKind kind);

    std::vector<Token> tokens_;
    DiagnosticEngine& diag_;
    std::size_t pos_ = 0;
};

} // namespace specflow
