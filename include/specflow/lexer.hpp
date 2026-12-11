#pragma once

#include "specflow/source.hpp"

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace specflow {

enum class TokenKind {
    // End of file & error
    Eof,
    Invalid,

    // Literals & identifiers
    Ident,
    IntLit,
    FloatLit,
    StringLit,

    // Keywords
    KwFn,
    KwStruct,
    KwLet,
    KwIf,
    KwElse,
    KwWhile,
    KwReturn,
    KwTrue,
    KwFalse,
    KwInt,
    KwFloat,
    KwBool,
    KwStr,
    KwVoid,
    KwConvert,

    // Security annotations
    AtPii,
    AtPublic,

    // Punctuation
    LParen,
    RParen,
    LBrace,
    RBrace,
    Comma,
    Semicolon,
    Colon,
    Dot,
    Arrow, // ->

    // Operators
    Plus,
    Minus,
    Star,
    Slash,
    Percent,
    Assign,
    Eq,
    Neq,
    Lt,
    Le,
    Gt,
    Ge,
    AndAnd,
    OrOr,
    Bang,
};

struct Token {
    TokenKind kind = TokenKind::Eof;
    std::string text;
    SourceSpan span{};
    std::int64_t int_val = 0;
    double float_val = 0.0;
};

const char* token_kind_name(TokenKind kind);

class Lexer {
public:
    Lexer(const SourceFile& file, DiagnosticEngine& diag);

    std::vector<Token> tokenize();

private:
    char peek(std::size_t ahead = 0) const;
    char advance();
    bool is_eof() const;
    void skip_whitespace_and_comments();

    Token lex_number();
    Token lex_ident_or_keyword();
    Token lex_string();
    Token lex_annotation();

    const SourceFile& file_;
    DiagnosticEngine& diag_;
    std::size_t pos_ = 0;
    std::uint32_t line_ = 1;
    std::uint32_t col_ = 1;
};

} // namespace specflow
