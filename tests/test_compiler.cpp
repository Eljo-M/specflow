#include "test_framework.hpp"

#include "specflow/lexer.hpp"
#include "specflow/parser.hpp"
#include "specflow/source.hpp"
#include "specflow/typecheck.hpp"
#include "specflow/units.hpp"

#include <string>

namespace {

struct CheckOutcome {
    bool ok = false;
    std::string formatted_diags;
    std::vector<specflow::Diagnostic> diags;
};

CheckOutcome check_source(const std::string& src) {
    specflow::SourceFile file("test.sf", src);
    specflow::DiagnosticEngine diag;
    specflow::Lexer lexer(file, diag);
    auto tokens = lexer.tokenize();
    specflow::Parser parser(std::move(tokens), diag);
    auto prog = parser.parse_program();
    if (!diag.has_errors()) {
        specflow::TypeChecker tc(diag);
        tc.check(prog);
    }
    return CheckOutcome{!diag.has_errors(), diag.format_all(file), diag.diagnostics()};
}

bool has_error_code(const CheckOutcome& out, const std::string& code) {
    for (const auto& d : out.diags) {
        if (d.code == code) return true;
    }
    return false;
}

} // namespace

SF_TEST(unit_dimensional_algebra) {
    auto mg = *specflow::Unit::from_atomic("mg");
    auto mcg = *specflow::Unit::from_atomic("mcg");
    auto kg = *specflow::Unit::from_atomic("kg");
    auto ml = *specflow::Unit::from_atomic("mL");
    auto usd = *specflow::Unit::from_atomic("USD");
    auto cents = *specflow::Unit::from_atomic("cents");

    SF_EXPECT(mg.same_dimension(mcg));
    SF_EXPECT(!(mg == mcg));
    SF_EXPECT(usd.same_dimension(cents));
    SF_EXPECT(!mg.same_dimension(ml));

    auto mg_per_kg = mg.divide(kg);
    auto recovered_mg = mg_per_kg.multiply(kg);
    SF_EXPECT(recovered_mg == mg);

    auto ratio_mcg_to_mg = mcg.conversion_ratio_to(mg);
    SF_EXPECT_EQ(ratio_mcg_to_mg.num, 1);
    SF_EXPECT_EQ(ratio_mcg_to_mg.den, 1000);

    auto ratio_usd_to_cents = usd.conversion_ratio_to(cents);
    SF_EXPECT_EQ(ratio_usd_to_cents.num, 100);
    SF_EXPECT_EQ(ratio_usd_to_cents.den, 1);

    auto mg_per_ml = mg.divide(ml);
    auto vol = mg.divide(mg_per_ml);
    SF_EXPECT(vol == ml);
}

SF_TEST(lexer_tokens_and_comments) {
    const std::string src = R"(
        // line comment
        /* block
           comment */
        let x: @pii float<mg/kg> = 12.5<mg/kg>;
    )";
    specflow::SourceFile file("lex.sf", src);
    specflow::DiagnosticEngine diag;
    specflow::Lexer lexer(file, diag);
    auto toks = lexer.tokenize();
    SF_EXPECT(!diag.has_errors());
    SF_EXPECT(toks.size() > 10);
    SF_EXPECT_EQ(toks[0].kind, specflow::TokenKind::KwLet);
    SF_EXPECT_EQ(toks[3].kind, specflow::TokenKind::AtPii);
}

SF_TEST(lexer_rejects_unknown_annotation) {
    auto out = check_source("fn main() -> int { let x: @secret int = 1; return x; }");
    SF_EXPECT(!out.ok);
    SF_EXPECT(has_error_code(out, "E0004"));
    SF_EXPECT(out.formatted_diags.find("^~~~") != std::string::npos);
}

SF_TEST(parser_disambiguates_unit_lit_vs_less_than) {
    auto out = check_source(R"(
        fn main() -> int {
            let limit: int = 20;
            let a: bool = 10 < limit;
            let dose: float<mg> = 15.0<mg/kg> * 2.0<kg>;
            if (a && dose > 25.0<mg>) {
                return 1;
            }
            return 0;
        }
    )");
    SF_EXPECT(out.ok);
}

SF_TEST(reject_mg_plus_mcg_without_conversion) {
    auto out = check_source(R"(
        fn main() -> int {
            let a: float<mg> = 5.0<mg>;
            let b: float<mcg> = 500.0<mcg>;
            let c: float<mg> = a + b;
            return 0;
        }
    )");
    SF_EXPECT(!out.ok);
    SF_EXPECT(has_error_code(out, "E2101"));
}

SF_TEST(reject_usd_passed_as_cents) {
    auto out = check_source(R"(
        fn pay(x: int<cents>) -> int<cents> { return x; }
        fn main() -> int {
            let d: int<USD> = 10<USD>;
            let r: int<cents> = pay(d);
            return 0;
        }
    )");
    SF_EXPECT(!out.ok);
    SF_EXPECT(has_error_code(out, "E2101"));
}

SF_TEST(reject_incompatible_dimension_convert) {
    auto out = check_source(R"(
        fn main() -> int {
            let t: float<sec> = 5.0<sec>;
            let m: float<mg> = convert<mg>(t);
            return 0;
        }
    )");
    SF_EXPECT(!out.ok);
    SF_EXPECT(has_error_code(out, "E2103"));
}

SF_TEST(reject_unit_comparison_mismatch) {
    auto out = check_source(R"(
        fn main() -> int {
            let a: float<mg> = 1.0<mg>;
            let b: float<mcg> = 1000.0<mcg>;
            if (a == b) { return 1; }
            return 0;
        }
    )");
    SF_EXPECT(!out.ok);
    SF_EXPECT(has_error_code(out, "E2101"));
}

SF_TEST(accept_compound_unit_inference_and_convert) {
    auto out = check_source(R"(
        fn main() -> int {
            let rate: float<mg/kg> = 15.0<mg/kg>;
            let wt: float<kg> = 20.0<kg>;
            let dose: float<mg> = rate * wt;
            let extra_mcg: float<mcg> = 500.0<mcg>;
            let total: float<mg> = dose + convert<mg>(extra_mcg);
            emit_public(total);
            return 0;
        }
    )");
    SF_EXPECT(out.ok);
}

SF_TEST(reject_direct_pii_emit) {
    auto out = check_source(R"(
        fn main() -> int {
            let ssn: @pii str = "123-45-6789";
            emit_public(ssn);
            return 0;
        }
    )");
    SF_EXPECT(!out.ok);
    SF_EXPECT(has_error_code(out, "E2204"));
}

SF_TEST(reject_pii_assignment_to_public) {
    auto out = check_source(R"(
        fn main() -> int {
            let secret: @pii int = 42;
            let pub_copy: @public int = secret;
            return pub_copy;
        }
    )");
    SF_EXPECT(!out.ok);
    SF_EXPECT(has_error_code(out, "E2201"));
}

SF_TEST(reject_implicit_pii_branch_leak) {
    auto out = check_source(R"(
        fn main() -> int {
            let is_positive: @pii bool = true;
            let leaked: @public int = 0;
            if (is_positive) {
                leaked = 1;
            }
            return leaked;
        }
    )");
    SF_EXPECT(!out.ok);
    SF_EXPECT(has_error_code(out, "E2202"));
}

SF_TEST(reject_implicit_pii_while_emit_leak) {
    auto out = check_source(R"(
        fn main() -> int {
            let secret_n: @pii int = 3;
            let i: @pii int = 0;
            while (i < secret_n) {
                emit_public("tick");
                i = i + 1;
            }
            return 0;
        }
    )");
    SF_EXPECT(!out.ok);
    SF_EXPECT(has_error_code(out, "E2205"));
}

SF_TEST(reject_pii_return_from_public_fn) {
    auto out = check_source(R"(
        fn leak(x: @pii int) -> @public int {
            return x;
        }
        fn main() -> int { return leak(7); }
    )");
    SF_EXPECT(!out.ok);
    SF_EXPECT(has_error_code(out, "E2203"));
}

SF_TEST(accept_pii_sanitized_via_redact) {
    auto out = check_source(R"(
        struct User {
            name: @pii str,
            balance: int<cents>
        }
        fn main() -> int {
            let u: User = User { name: "Alex", balance: 500<cents> };
            let safe_name: @public str = redact(u.name);
            emit_public(safe_name);
            emit_public(u.balance);
            return 0;
        }
    )");
    SF_EXPECT(out.ok);
}

SF_TEST(reject_pii_in_public_struct_field) {
    auto out = check_source(R"(
        struct PublicLog {
            msg: @public str
        }
        fn main() -> int {
            let ssn: @pii str = "999-00-1111";
            let log: PublicLog = PublicLog { msg: ssn };
            return 0;
        }
    )");
    SF_EXPECT(!out.ok);
    SF_EXPECT(has_error_code(out, "E2201"));
}

int main() {
    return specflow_test::run_all("test_compiler");
}
