#pragma once

#include <cstdlib>
#include <functional>
#include <iostream>
#include <string>
#include <vector>

namespace specflow_test {

struct TestCase {
    std::string name;
    std::function<void()> fn;
};

inline std::vector<TestCase>& registry() {
    static std::vector<TestCase> cases;
    return cases;
}

struct Registrar {
    Registrar(std::string name, std::function<void()> fn) {
        registry().push_back(TestCase{std::move(name), std::move(fn)});
    }
};

inline int g_failures = 0;

inline void expect_true(bool cond, const char* expr, const char* file, int line) {
    if (!cond) {
        std::cerr << "  FAIL [" << file << ":" << line << "]: " << expr << "\n";
        ++g_failures;
    }
}

template <typename A, typename B>
inline void expect_eq(const A& a, const B& b, const char* ea, const char* eb,
                      const char* file, int line) {
    if (!(a == b)) {
        std::cerr << "  FAIL [" << file << ":" << line << "]: " << ea
                  << " != " << eb << "\n";
        ++g_failures;
    }
}

inline int run_all(const char* suite_name) {
    int passed = 0;
    int total = static_cast<int>(registry().size());
    for (const auto& tc : registry()) {
        int before = g_failures;
        tc.fn();
        if (g_failures == before) {
            ++passed;
        } else {
            std::cerr << "  [FAILED TEST] " << tc.name << "\n";
        }
    }
    std::cout << "[" << suite_name << "] " << passed << "/" << total << " tests passed";
    if (g_failures > 0) {
        std::cout << " (" << g_failures << " assertion failures)";
    }
    std::cout << "\n";
    return g_failures == 0 ? 0 : 1;
}

} // namespace specflow_test

#define SF_TEST(name)                                                         \
    static void sf_test_##name();                                             \
    static specflow_test::Registrar sf_reg_##name(#name, sf_test_##name);     \
    static void sf_test_##name()

#define SF_EXPECT(cond)                                                       \
    specflow_test::expect_true((cond), #cond, __FILE__, __LINE__)

#define SF_EXPECT_EQ(a, b)                                                    \
    specflow_test::expect_eq((a), (b), #a, #b, __FILE__, __LINE__)
