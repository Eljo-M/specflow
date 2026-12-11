#include "specflow/lexer.hpp"

#include <cctype>
#include <cstdlib>

namespace specflow {

const char* token_kind_name(TokenKind kind) {
    switch (kind) {
        case TokenKind::Eof: return "end of file";
        case TokenKind::Invalid: return "invalid token";
        case TokenKind::Ident: return "identifier";
        case TokenKind::IntLit: return "integer literal";
        case TokenKind::FloatLit: return "float literal";
        case TokenKind::StringLit: return "string literal";
        case TokenKind::KwFn: return "'fn'";
        case TokenKind::KwStruct: return "'struct'";
        case TokenKind::KwLet: return "'let'";
        case TokenKind::KwIf: return "'if'";
        case TokenKind::KwElse: return "'else'";
        case TokenKind::KwWhile: return "'while'";
        case TokenKind::KwReturn: return "'return'";
        case TokenKind::KwTrue: return "'true'";
        case TokenKind::KwFalse: return "'false'";
        case TokenKind::KwInt: return "'int'";
        case TokenKind::KwFloat: return "'float'";
        case TokenKind::KwBool: return "'bool'";
        case TokenKind::KwStr: return "'str'";
        case TokenKind::KwVoid: return "'void'";
        case TokenKind::KwConvert: return "'convert'";
        case TokenKind::AtPii: return "'@pii'";
        case TokenKind::AtPublic: return "'@public'";
        case TokenKind::LParen: return "'('";
        case TokenKind::RParen: return "')'";
        case TokenKind::LBrace: return "'{'";
        case TokenKind::RBrace: return "'}'";
        case TokenKind::Comma: return "','";
        case TokenKind::Semicolon: return "';'";
        case TokenKind::Colon: return "':'";
        case TokenKind::Dot: return "'.'";
        case TokenKind::Arrow: return "'->'";
        case TokenKind::Plus: return "'+'";
        case TokenKind::Minus: return "'-'";
        case TokenKind::Star: return "'*'";
        case TokenKind::Slash: return "'/'";
        case TokenKind::Percent: return "'%'";
        case TokenKind::Assign: return "'='";
        case TokenKind::Eq: return "'=='";
        case TokenKind::Neq: return "'!='";
        case TokenKind::Lt: return "'<'";
        case TokenKind::Le: return "'<='";
        case TokenKind::Gt: return "'>'";
        case TokenKind::Ge: return "'>='";
        case TokenKind::AndAnd: return "'&&'";
        case TokenKind::OrOr: return "'||'";
        case TokenKind::Bang: return "'!'";
    }
    return "unknown";
}

Lexer::Lexer(const SourceFile& file, DiagnosticEngine& diag)
    : file_(file), diag_(diag) {}

char Lexer::peek(std::size_t ahead) const {
    if (pos_ + ahead >= file_.content.size()) {
        return '\0';
    }
    return file_.content[pos_ + ahead];
}

char Lexer::advance() {
    if (pos_ >= file_.content.size()) {
        return '\0';
    }
    char c = file_.content[pos_++];
    if (c == '\n') {
        ++line_;
        col_ = 1;
    } else {
        ++col_;
    }
    return c;
}

bool Lexer::is_eof() const {
    return pos_ >= file_.content.size();
}

void Lexer::skip_whitespace_and_comments() {
    while (!is_eof()) {
        char c = peek();
        if (c == ' ' || c == '\t' || c == '\r' || c == '\n') {
            advance();
        } else if (c == '/' && peek(1) == '/') {
            while (!is_eof() && peek() != '\n') {
                advance();
            }
        } else if (c == '/' && peek(1) == '*') {
            std::uint32_t start_off = static_cast<std::uint32_t>(pos_);
            std::uint32_t start_line = line_;
            std::uint32_t start_col = col_;
            advance();
            advance();
            bool closed = false;
            while (!is_eof()) {
                if (peek() == '*' && peek(1) == '/') {
                    advance();
                    advance();
                    closed = true;
                    break;
                }
                advance();
            }
            if (!closed) {
                diag_.error("E0001", "unterminated block comment",
                            SourceSpan{start_off, 2, start_line, start_col});
            }
        } else {
            break;
        }
    }
}

Token Lexer::lex_number() {
    std::uint32_t start_off = static_cast<std::uint32_t>(pos_);
    std::uint32_t start_line = line_;
    std::uint32_t start_col = col_;

    bool is_float = false;
    while (!is_eof() && std::isdigit(static_cast<unsigned char>(peek()))) {
        advance();
    }
    if (peek() == '.' && std::isdigit(static_cast<unsigned char>(peek(1)))) {
        is_float = true;
        advance(); // '.'
        while (!is_eof() && std::isdigit(static_cast<unsigned char>(peek()))) {
            advance();
        }
    }

    std::size_t len = pos_ - start_off;
    std::string text = file_.content.substr(start_off, len);
    Token tok;
    tok.text = text;
    tok.span = SourceSpan{start_off, static_cast<std::uint32_t>(len), start_line, start_col};
    if (is_float) {
        tok.kind = TokenKind::FloatLit;
        tok.float_val = std::strtod(text.c_str(), nullptr);
    } else {
        tok.kind = TokenKind::IntLit;
        tok.int_val = std::strtoll(text.c_str(), nullptr, 10);
    }
    return tok;
}

Token Lexer::lex_ident_or_keyword() {
    std::uint32_t start_off = static_cast<std::uint32_t>(pos_);
    std::uint32_t start_line = line_;
    std::uint32_t start_col = col_;

    while (!is_eof()) {
        unsigned char c = static_cast<unsigned char>(peek());
        if (std::isalnum(c) || c == '_') {
            advance();
        } else {
            break;
        }
    }

    std::size_t len = pos_ - start_off;
    std::string text = file_.content.substr(start_off, len);
    TokenKind kind = TokenKind::Ident;

    if (text == "fn") kind = TokenKind::KwFn;
    else if (text == "struct") kind = TokenKind::KwStruct;
    else if (text == "let") kind = TokenKind::KwLet;
    else if (text == "if") kind = TokenKind::KwIf;
    else if (text == "else") kind = TokenKind::KwElse;
    else if (text == "while") kind = TokenKind::KwWhile;
    else if (text == "return") kind = TokenKind::KwReturn;
    else if (text == "true") kind = TokenKind::KwTrue;
    else if (text == "false") kind = TokenKind::KwFalse;
    else if (text == "int") kind = TokenKind::KwInt;
    else if (text == "float") kind = TokenKind::KwFloat;
    else if (text == "bool") kind = TokenKind::KwBool;
    else if (text == "str") kind = TokenKind::KwStr;
    else if (text == "void") kind = TokenKind::KwVoid;
    else if (text == "convert") kind = TokenKind::KwConvert;

    return Token{kind, std::move(text),
                 SourceSpan{start_off, static_cast<std::uint32_t>(len), start_line, start_col},
                 0, 0.0};
}

Token Lexer::lex_string() {
    std::uint32_t start_off = static_cast<std::uint32_t>(pos_);
    std::uint32_t start_line = line_;
    std::uint32_t start_col = col_;

    advance(); // opening '"'
    std::string value;
    bool closed = false;
    while (!is_eof()) {
        char c = advance();
        if (c == '"') {
            closed = true;
            break;
        }
        if (c == '\\' && !is_eof()) {
            char esc = advance();
            switch (esc) {
                case 'n': value.push_back('\n'); break;
                case 't': value.push_back('\t'); break;
                case 'r': value.push_back('\r'); break;
                case '"': value.push_back('"'); break;
                case '\\': value.push_back('\\'); break;
                default:
                    diag_.error("E0002", std::string("unknown escape sequence '\\") + esc + "'",
                                SourceSpan{static_cast<std::uint32_t>(pos_ - 2), 2, line_, col_ > 2 ? col_ - 2 : 1});
                    value.push_back(esc);
                    break;
            }
        } else if (c == '\n') {
            break;
        } else {
            value.push_back(c);
        }
    }

    std::uint32_t len = static_cast<std::uint32_t>(pos_ - start_off);
    SourceSpan span{start_off, len, start_line, start_col};
    if (!closed) {
        diag_.error("E0003", "unterminated string literal", span);
    }
    return Token{TokenKind::StringLit, std::move(value), span, 0, 0.0};
}

Token Lexer::lex_annotation() {
    std::uint32_t start_off = static_cast<std::uint32_t>(pos_);
    std::uint32_t start_line = line_;
    std::uint32_t start_col = col_;

    advance(); // '@'
    while (!is_eof()) {
        unsigned char c = static_cast<unsigned char>(peek());
        if (std::isalnum(c) || c == '_') {
            advance();
        } else {
            break;
        }
    }

    std::size_t len = pos_ - start_off;
    std::string text = file_.content.substr(start_off, len);
    SourceSpan span{start_off, static_cast<std::uint32_t>(len), start_line, start_col};

    if (text == "@pii") {
        return Token{TokenKind::AtPii, std::move(text), span, 0, 0.0};
    }
    if (text == "@public") {
        return Token{TokenKind::AtPublic, std::move(text), span, 0, 0.0};
    }
    diag_.error("E0004", "unknown security label '" + text + "'", span,
                "supported security labels are '@pii' and '@public'");
    return Token{TokenKind::Invalid, std::move(text), span, 0, 0.0};
}

std::vector<Token> Lexer::tokenize() {
    std::vector<Token> tokens;
    while (true) {
        skip_whitespace_and_comments();
        if (is_eof()) {
            tokens.push_back(Token{TokenKind::Eof, "",
                                   SourceSpan{static_cast<std::uint32_t>(pos_), 0, line_, col_},
                                   0, 0.0});
            break;
        }

        char c = peek();
        if (std::isdigit(static_cast<unsigned char>(c))) {
            tokens.push_back(lex_number());
            continue;
        }
        if (std::isalpha(static_cast<unsigned char>(c)) || c == '_') {
            tokens.push_back(lex_ident_or_keyword());
            continue;
        }
        if (c == '"') {
            tokens.push_back(lex_string());
            continue;
        }
        if (c == '@') {
            tokens.push_back(lex_annotation());
            continue;
        }

        std::uint32_t start_off = static_cast<std::uint32_t>(pos_);
        std::uint32_t start_line = line_;
        std::uint32_t start_col = col_;
        advance();

        auto make_tok = [&](TokenKind k, std::string txt) {
            return Token{k, std::move(txt),
                         SourceSpan{start_off, static_cast<std::uint32_t>(pos_ - start_off),
                                    start_line, start_col},
                         0, 0.0};
        };

        switch (c) {
            case '(': tokens.push_back(make_tok(TokenKind::LParen, "(")); break;
            case ')': tokens.push_back(make_tok(TokenKind::RParen, ")")); break;
            case '{': tokens.push_back(make_tok(TokenKind::LBrace, "{")); break;
            case '}': tokens.push_back(make_tok(TokenKind::RBrace, "}")); break;
            case ',': tokens.push_back(make_tok(TokenKind::Comma, ",")); break;
            case ';': tokens.push_back(make_tok(TokenKind::Semicolon, ";")); break;
            case ':': tokens.push_back(make_tok(TokenKind::Colon, ":")); break;
            case '.': tokens.push_back(make_tok(TokenKind::Dot, ".")); break;
            case '+': tokens.push_back(make_tok(TokenKind::Plus, "+")); break;
            case '*': tokens.push_back(make_tok(TokenKind::Star, "*")); break;
            case '/': tokens.push_back(make_tok(TokenKind::Slash, "/")); break;
            case '%': tokens.push_back(make_tok(TokenKind::Percent, "%")); break;
            case '-':
                if (peek() == '>') {
                    advance();
                    tokens.push_back(make_tok(TokenKind::Arrow, "->"));
                } else {
                    tokens.push_back(make_tok(TokenKind::Minus, "-"));
                }
                break;
            case '=':
                if (peek() == '=') {
                    advance();
                    tokens.push_back(make_tok(TokenKind::Eq, "=="));
                } else {
                    tokens.push_back(make_tok(TokenKind::Assign, "="));
                }
                break;
            case '!':
                if (peek() == '=') {
                    advance();
                    tokens.push_back(make_tok(TokenKind::Neq, "!="));
                } else {
                    tokens.push_back(make_tok(TokenKind::Bang, "!"));
                }
                break;
            case '<':
                if (peek() == '=') {
                    advance();
                    tokens.push_back(make_tok(TokenKind::Le, "<="));
                } else {
                    tokens.push_back(make_tok(TokenKind::Lt, "<"));
                }
                break;
            case '>':
                if (peek() == '=') {
                    advance();
                    tokens.push_back(make_tok(TokenKind::Ge, ">="));
                } else {
                    tokens.push_back(make_tok(TokenKind::Gt, ">"));
                }
                break;
            case '&':
                if (peek() == '&') {
                    advance();
                    tokens.push_back(make_tok(TokenKind::AndAnd, "&&"));
                } else {
                    SourceSpan sp{start_off, 1, start_line, start_col};
                    diag_.error("E0005", "unexpected character '&'", sp, "did you mean '&&'?");
                    tokens.push_back(make_tok(TokenKind::Invalid, "&"));
                }
                break;
            case '|':
                if (peek() == '|') {
                    advance();
                    tokens.push_back(make_tok(TokenKind::OrOr, "||"));
                } else {
                    SourceSpan sp{start_off, 1, start_line, start_col};
                    diag_.error("E0005", "unexpected character '|'", sp, "did you mean '||'?");
                    tokens.push_back(make_tok(TokenKind::Invalid, "|"));
                }
                break;
            default: {
                SourceSpan sp{start_off, 1, start_line, start_col};
                diag_.error("E0005", std::string("unexpected character '") + c + "'", sp);
                tokens.push_back(make_tok(TokenKind::Invalid, std::string(1, c)));
                break;
            }
        }
    }
    return tokens;
}

} // namespace specflow
