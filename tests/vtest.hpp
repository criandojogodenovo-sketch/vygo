// VYGO Engine — tests/vtest.hpp
// Micro-framework de testes próprio (sem dependências externas).
// Cada teste é uma função; falhas impressas com arquivo/linha.

#pragma once

#include <cstdio>
#include <cstdlib>
#include <exception>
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

// ETAPA 4: teste NÃO EXECUTADO no ambiente corrente (exige GPU real,
// telemóvel, ou outro dispositivo). Imprime NOT TESTED e NUNCA conta
// como PASS — o relatório de testes distingue "passou" de "não
// verificado aqui" (requisito: testes saltados aparecem como NOT
// TESTED, não como PASS). SkipCount() já está no namespace vtest.
inline int& SkipCount()
{
    static int c = 0;
    return c;
}

#define VTEST_SKIP(reason)                                                     \
    do {                                                                        \
        std::printf("    NOT TESTED: %s\n", reason);                            \
        ++::vtest::SkipCount();                                                 \
        return;                                                                 \
    } while (0)

/// Executa todos os testes registados; devolve 0 se todos passarem.
inline int RunAll(const char* suiteName)
{
    // CI Linux (ETAPA 4): stdout é PIPE-bufferizado no CTest — num
    // SEGFAULT o buffer perde-se e o teste morre SEM output (foi o que
    // aconteceu com a suite platform no job gcc: SegFault 0.64s sem
    // uma linha). Sem buffer, a última linha impressa marca o sítio
    // exacto do crash. (O MSVC já o fazia pelo 0xC0000409; agora em
    // todas as plataformas.)
    setvbuf(stdout, nullptr, _IONBF, 0);
#if defined(_MSC_VER)
    // FASE1/F2 (diagnóstico do crash 0xC0000409 na suite assets): stdout
    // SEM buffer em todas as suites — num fail-fast (abort/invalid-
    // parameter) o UCRT mata o processo sem flush e TODO o output de uma
    // stream bufferizada se perde. Sem buffer, a última linha impressa
    // marca o sítio exacto do crash. (Causa-raiz real corrigida em
    // test_assets.cpp: setvbuf(_IOLBF, size=0) é parâmetro inválido no
    // UCRT; ver o comentário ahí e o RELATORIO_FASE1_WINDOWS_CRASH.)
    setvbuf(stdout, nullptr, _IONBF, 0);
    // std::terminate (excepção não apanhada, incl. em std::thread) corre
    // ANTES do abort→fastfail: imprimir aqui revela a causa sem esconder
    // o crash (o abort continua a acontecer).
    std::set_terminate([]()
    {
        std::fputs("[diag] std::terminate chamado (excepção não apanhada)\n", stderr);
        std::fflush(stderr);
        std::abort();
    });
#endif
    std::printf("== VYGO testes: %s ==\n", suiteName);
    int passed = 0;
    for (const auto& t : Registry())
    {
        const int before = FailureCount();
        std::printf("  [.] %s\n", t.name.c_str());
        const int skipsBefore = SkipCount();
#if defined(_MSC_VER)
        // DIAG: excepção a escapar do teste => FAIL impresso em vez de
        // fastfail opaco. Linux/Android mantêm o comportamento anterior.
        try { t.fn(); }
        catch (const std::exception& e)
        {
            std::printf("    EXCECAO no teste: %s\n", e.what());
            ++::vtest::FailureCount();
        }
#else
        t.fn();
#endif
        // ETAPA 4: saltado (VTEST_SKIP) NÃO conta como passado — sai
        // como NOT TESTED no relatório; só passa quem correu sem falhas
        if (FailureCount() == before && SkipCount() == skipsBefore) ++passed;
        else if (SkipCount() > skipsBefore)
            std::printf("  [-] NOT TESTED: %s\n", t.name.c_str());
        else std::printf("  [x] %s\n", t.name.c_str());
    }
    std::printf("== %d/%d testes passaram, %d NOT TESTED ==\n",
                passed, static_cast<int>(Registry().size()), SkipCount());
    return (FailureCount() == 0) ? 0 : 1;
}

} // namespace vtest
