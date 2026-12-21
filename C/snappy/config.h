/* (C) 2026 yjdyamv
 *
 * This file is part of 7-Zip ZS and is licensed under the GNU LGPL.
 * See COPYING in the repository root.
 */

#ifndef THIRD_PARTY_SNAPPY_OPENSOURCE_CMAKE_CONFIG_H_
#define THIRD_PARTY_SNAPPY_OPENSOURCE_CMAKE_CONFIG_H_

/* Portable configuration for building the Snappy library inside 7-Zip ZS.
   Compiler capabilities and available ISA optimizations are detected from
   predefined target macros, so the same source builds across all supported
   compilers while keeping optimizations enabled when the target allows. */

#if defined(_MSC_VER)
/* Upstream Snappy is built here together with 7-Zip's /W4 /WX flags. */
#pragma warning(disable : 4127) /* conditional expression is constant */
#pragma warning(disable : 4244) /* conversion possible loss of data */
#pragma warning(disable : 4245) /* signed/unsigned mismatch */
#pragma warning(disable : 4267) /* size_t conversion possible loss of data */
#endif

/* snappy.cc uses AVX2 intrinsics whenever __AVX__ is defined, but only
   includes <immintrin.h> for BMI2/SSE4.2 targets. Some toolchains enable
   AVX by default without those macros, so include it here explicitly. */
#if defined(__x86_64__) && defined(__AVX__)
#include <immintrin.h>
#endif

#if defined(__GNUC__) && !defined(__clang__)
/* Upstream Snappy uses __m128i as a std::pair/template argument when SSSE3
   is enabled; GCC warns about the vector type's attributes there. */
#pragma GCC diagnostic ignored "-Wignored-attributes"
#endif

#if defined(__GNUC__) || defined(__clang__)
#define HAVE_ATTRIBUTE_ALWAYS_INLINE 1
#define HAVE_BUILTIN_CTZ 1
#define HAVE_BUILTIN_EXPECT 1
#define HAVE_BUILTIN_PREFETCH 1
#else
#define HAVE_ATTRIBUTE_ALWAYS_INLINE 0
#define HAVE_BUILTIN_CTZ 0
#define HAVE_BUILTIN_EXPECT 0
#define HAVE_BUILTIN_PREFETCH 0
#endif

#define HAVE_FUNC_MMAP 0
#define HAVE_FUNC_SYSCONF 0
#define HAVE_LIBLZO2 0
#define HAVE_LIBZ 0
#define HAVE_LIBLZ4 0
#define HAVE_SYS_MMAN_H 0
#define HAVE_SYS_RESOURCE_H 0
#define HAVE_SYS_TIME_H 0
#define HAVE_SYS_UIO_H 0
#define HAVE_UNISTD_H 0
#define HAVE_WINDOWS_H 0

#if defined(__SSSE3__)
#define SNAPPY_HAVE_SSSE3 1
#else
#define SNAPPY_HAVE_SSSE3 0
#endif

#if defined(__ARM_NEON) && !defined(_MSC_VER)
#define SNAPPY_HAVE_NEON 1
#else
#define SNAPPY_HAVE_NEON 0
#endif

#define SNAPPY_RVV_1 0
#define SNAPPY_RVV_0_7 0

#if defined(__BYTE_ORDER__) && defined(__ORDER_BIG_ENDIAN__) && \
    __BYTE_ORDER__ == __ORDER_BIG_ENDIAN__
#define SNAPPY_IS_BIG_ENDIAN 1
#else
#define SNAPPY_IS_BIG_ENDIAN 0
#endif

/* SNAPPY_HAVE_BMI2, SNAPPY_HAVE_X86_CRC32 and SNAPPY_HAVE_NEON_CRC32 are
   detected by snappy.cc from the compiler's target macros (__BMI2__,
   __SSE4_2__, __ARM_FEATURE_CRC32, or MSVC __AVX2__). */

#endif  /* THIRD_PARTY_SNAPPY_OPENSOURCE_CMAKE_CONFIG_H_ */
