// VYGO Engine — tests/vtest.hpp
// Micro-framework de testes próprio (sem dependências externas).
// Cada teste é uma função; falhas impressas com arquivo/linha.

#pragma once

#include <cstdio>
#include <functional>
#include <string>
#include <vector>

namespace vtest
{

struct TestCase
{
    std::string name;
    std::function<void()> fn;
};

inline std::vector<TestCase>& Registry()
{
    static std::vector<TestCase> r;
    return r;
}

inline int& FailureCount()
{
    static int c = 0;
    return c;
}

struct Registrar
{
    Registrar(std::string name, std::function<void()> fn)
    {
        Registry().push_back({std::move(name), std::move(fn)});
    }
};

#define VTEST(name)                                                             \
    static void test_##name();                                                  \
    static ::vtest::Registrar reg_##name(#name, test_##name);                   \
    static void test_##name()

#define VTEST_CHECK(cond)                                                       \
    do {                                                                        \
        if (!(cond)) {                                                          \
            std::printf("    FALHOU %s:%d: %s\n", __FILE__, __LINE__, #cond);   \
            ++::vtest::FailureCount();                                          \
        }                                                                       \
    } while (0)

#define VTEST_CHECK_EQ(a, b)                                                    \
    do {                                                                        \
        const auto& va_ = (a);                                                  \
        const auto& vb_ = (b);                                                  \
        if (!(va_ == vb_)) {                                                    \
            std::printf("    FALHOU %s:%d: %s != %s\n", __FILE__, __LINE__,     \
                        #a, #b);                                                \
            ++::vtest::FailureCount();                                          \
        }                                                                       \
    } while (0)

/// Executa todos os testes registados; devolve 0 se todos passarem.
inline int RunAll(const char* suiteName)
{
    std::printf("== VYGO testes: %s ==\n", suiteName);
    int passed = 0;
    for (const auto& t : Registry())
    {
        const int before = FailureCount();
        std::printf("  [.] %s\n", t.name.c_str());
        t.fn();
        if (FailureCount() == before) ++passed;
        else std::printf("  [x] %s\n", t.name.c_str());
    }
    std::printf("== %d/%d testes passaram ==\n", passed, static_cast<int>(Registry().size()));
    return (FailureCount() == 0) ? 0 : 1;
}

} // namespace vtest
