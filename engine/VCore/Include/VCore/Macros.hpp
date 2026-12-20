// VYGO Engine — VCore/Macros.hpp
// Macros utilitárias partilhadas (asserts, não-copiável, movível).

#pragma once

#include <cstdio>
#include <cstdlib>

#if defined(NDEBUG)
    #define VYGO_ASSERT(cond, msg) ((void)0)
#else
    #define VYGO_ASSERT(cond, msg)                                                \
        do {                                                                      \
            if (!(cond)) {                                                        \
                std::fprintf(stderr, "[VYGO][ASSERT] %s:%d: %s — %s\n",           \
                             __FILE__, __LINE__, #cond, (msg));                   \
                std::abort();                                                     \
            }                                                                     \
        } while (0)
#endif

#define VYGO_NON_COPYABLE(ClassName)                                              \
    ClassName(const ClassName&)            = delete;                              \
    ClassName& operator=(const ClassName&) = delete;

#define VYGO_MOVABLE(ClassName)                                                   \
    ClassName(ClassName&&)            noexcept = default;                         \
    ClassName& operator=(ClassName&&) noexcept = default;

#define VYGO_DISALLOW_HEAP()                                                      \
    static void* operator new(usize)   = delete;                                  \
    static void* operator new[](usize) = delete;
