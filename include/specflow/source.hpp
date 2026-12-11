#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace specflow {

struct SourceSpan {
    std::uint32_t offset = 0;
    std::uint32_t length = 0;
    std::uint32_t line = 1;
    std::uint32_t column = 1;

    static SourceSpan merge(const SourceSpan& start, const SourceSpan& end) {
        if (end.offset < start.offset) {
            return start;
        }
        SourceSpan out = start;
        out.length = (end.offset + end.length) - start.offset;
        return out;
    }
};

struct SourceFile {
    std::string filename;
    std::string content;
    std::vector<std::size_t> line_starts;

    SourceFile() = default;
    SourceFile(std::string name, std::string text);

    std::string_view line_text(std::uint32_t line_1based) const;
    std::uint32_t line_count() const;
};

enum class DiagSeverity {
    Error,
    Warning,
    Note,
};

struct Diagnostic {
    DiagSeverity severity = DiagSeverity::Error;
    std::string code;
    std::string message;
    SourceSpan span;
    std::string hint;
};

class DiagnosticEngine {
public:
    void report(DiagSeverity severity, std::string code, std::string message,
                SourceSpan span, std::string hint = "");

    void error(std::string code, std::string message, SourceSpan span,
               std::string hint = "");
    void warning(std::string code, std::string message, SourceSpan span,
                 std::string hint = "");

    bool has_errors() const;
    std::size_t error_count() const;
    const std::vector<Diagnostic>& diagnostics() const { return diagnostics_; }
    void clear() { diagnostics_.clear(); }

    std::string format_all(const SourceFile& file) const;
    static std::string format_one(const Diagnostic& diag, const SourceFile& file);

private:
    std::vector<Diagnostic> diagnostics_;
};

} // namespace specflow
