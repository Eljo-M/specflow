#include "specflow/source.hpp"

#include <algorithm>
#include <sstream>

namespace specflow {

SourceFile::SourceFile(std::string name, std::string text)
    : filename(std::move(name)), content(std::move(text)) {
    line_starts.push_back(0);
    for (std::size_t i = 0; i < content.size(); ++i) {
        if (content[i] == '\n') {
            line_starts.push_back(i + 1);
        }
    }
}

std::string_view SourceFile::line_text(std::uint32_t line_1based) const {
    if (line_1based == 0 || line_1based > line_starts.size()) {
        return {};
    }
    std::size_t start = line_starts[line_1based - 1];
    std::size_t end = (line_1based < line_starts.size())
                          ? line_starts[line_1based]
                          : content.size();
    while (end > start && (content[end - 1] == '\n' || content[end - 1] == '\r')) {
        --end;
    }
    return std::string_view(content).substr(start, end - start);
}

std::uint32_t SourceFile::line_count() const {
    return static_cast<std::uint32_t>(line_starts.size());
}

void DiagnosticEngine::report(DiagSeverity severity, std::string code,
                              std::string message, SourceSpan span,
                              std::string hint) {
    diagnostics_.push_back(Diagnostic{
        severity,
        std::move(code),
        std::move(message),
        span,
        std::move(hint),
    });
}

void DiagnosticEngine::error(std::string code, std::string message,
                             SourceSpan span, std::string hint) {
    report(DiagSeverity::Error, std::move(code), std::move(message), span,
           std::move(hint));
}

void DiagnosticEngine::warning(std::string code, std::string message,
                               SourceSpan span, std::string hint) {
    report(DiagSeverity::Warning, std::move(code), std::move(message), span,
           std::move(hint));
}

bool DiagnosticEngine::has_errors() const {
    return error_count() > 0;
}

std::size_t DiagnosticEngine::error_count() const {
    std::size_t count = 0;
    for (const auto& d : diagnostics_) {
        if (d.severity == DiagSeverity::Error) {
            ++count;
        }
    }
    return count;
}

std::string DiagnosticEngine::format_one(const Diagnostic& diag,
                                         const SourceFile& file) {
    std::ostringstream oss;
    const char* sev_str = "error";
    if (diag.severity == DiagSeverity::Warning) {
        sev_str = "warning";
    } else if (diag.severity == DiagSeverity::Note) {
        sev_str = "note";
    }

    oss << file.filename << ":" << diag.span.line << ":" << diag.span.column
        << ": " << sev_str;
    if (!diag.code.empty()) {
        oss << "[" << diag.code << "]";
    }
    oss << ": " << diag.message << "\n";

    std::string_view line = file.line_text(diag.span.line);
    if (!line.empty() || diag.span.line <= file.line_count()) {
        std::string line_num = std::to_string(diag.span.line);
        std::string pad(line_num.size(), ' ');
        oss << pad << " |\n";
        oss << line_num << " | " << line << "\n";
        oss << pad << " | ";

        std::size_t col_0 = diag.span.column > 0 ? diag.span.column - 1 : 0;
        for (std::size_t i = 0; i < col_0; ++i) {
            if (i < line.size() && line[i] == '\t') {
                oss << '\t';
            } else {
                oss << ' ';
            }
        }
        std::size_t caret_len = std::max<std::size_t>(1, diag.span.length);
        if (col_0 < line.size()) {
            caret_len = std::min(caret_len, line.size() - col_0);
        }
        oss << '^';
        for (std::size_t i = 1; i < caret_len; ++i) {
            oss << '~';
        }
        oss << "\n";
    }

    if (!diag.hint.empty()) {
        oss << "  = hint: " << diag.hint << "\n";
    }
    return oss.str();
}

std::string DiagnosticEngine::format_all(const SourceFile& file) const {
    std::ostringstream oss;
    for (const auto& d : diagnostics_) {
        oss << format_one(d, file);
    }
    return oss.str();
}

} // namespace specflow
