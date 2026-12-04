// BO3_FAST_MEM (x86): guest loads / stores are plain accesses, so the compiler keeps values in registers, forwards spills and drops dead
// stores. tools/ppc_plain_mem.py renames the loads inside short loops to PPC_LOADV_* (volatile: spin locks must keep reading memory).
// sync / lwsync / eieio become compiler barriers (x86 is TSO, the hardware needs nothing).
#pragma once
#include <stdint.h>
typedef uint16_t __attribute__((may_alias, aligned(1))) ppc_u16a;
typedef uint32_t __attribute__((may_alias, aligned(1))) ppc_u32a;
typedef uint64_t __attribute__((may_alias, aligned(1))) ppc_u64a;
#define PPC_FENCE_SYNC() __asm__ __volatile__("" ::: "memory")
#define PPC_FENCE_LWSYNC() __asm__ __volatile__("" ::: "memory")
#define PPC_FENCE_EIEIO() __asm__ __volatile__("" ::: "memory")
#define PPC_LOADV_U8(x) (*(volatile uint8_t*)(base + (x)))
#define PPC_LOADV_U16(x) __builtin_bswap16(*(volatile ppc_u16a*)(base + (x)))
#define PPC_LOADV_U32(x) __builtin_bswap32(*(volatile ppc_u32a*)(base + (x)))
#define PPC_LOADV_U64(x) __builtin_bswap64(*(volatile ppc_u64a*)(base + (x)))
#define PPC_LOAD_U8(x) (*(uint8_t*)(base + (x)))
#define PPC_LOAD_U16(x) __builtin_bswap16(*(ppc_u16a*)(base + (x)))
#define PPC_LOAD_U32(x) __builtin_bswap32(*(ppc_u32a*)(base + (x)))
#define PPC_LOAD_U64(x) __builtin_bswap64(*(ppc_u64a*)(base + (x)))
#define PPC_STORE_U8(x, y) (*(uint8_t*)(base + (x)) = (y))
#define PPC_STORE_U16(x, y) (*(ppc_u16a*)(base + (x)) = __builtin_bswap16(y))
#define PPC_STORE_U32(x, y) (*(ppc_u32a*)(base + (x)) = __builtin_bswap32(y))
#define PPC_STORE_U64(x, y) (*(ppc_u64a*)(base + (x)) = __builtin_bswap64(y))
