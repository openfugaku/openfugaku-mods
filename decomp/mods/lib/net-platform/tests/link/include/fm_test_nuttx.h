/* The pinned NuttX ARM sources need the fast integer types and limits that
 * the freestanding libc headers omit.  This test-only shim supplies them; the
 * library source and ARM configuration remain unchanged.
 *
 * The link build forces this header into every translation unit, including
 * the preprocessed assembly in the target mods, so assembly sees a no-op. */
#ifndef FM_TEST_NUTTX_H
#define FM_TEST_NUTTX_H

#ifndef __ASSEMBLER__

typedef __INT_FAST32_TYPE__ int_fast32_t;
typedef __UINT_FAST32_TYPE__ uint_fast32_t;
typedef __INT_FAST64_TYPE__ int_fast64_t;
typedef __UINT_FAST64_TYPE__ uint_fast64_t;

#define INT_FAST32_MAX __INT_FAST32_MAX__
#define INT_FAST32_MIN (-INT_FAST32_MAX - 1)
#define UINT_FAST32_MAX __UINT_FAST32_MAX__
#define INT_FAST64_MAX __INT_FAST64_MAX__
#define INT_FAST64_MIN (-INT_FAST64_MAX - 1)
#define UINT_FAST64_MAX __UINT_FAST64_MAX__

#endif /* !__ASSEMBLER__ */

#endif /* FM_TEST_NUTTX_H */
