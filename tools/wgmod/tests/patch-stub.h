/* patch.h for the host tests that include a feature's sources but never install it. */
#ifndef PATCH_STUB_H
#define PATCH_STUB_H
#define __unused_stub __attribute__((unused))
static __unused_stub int hook(u32 at, const u8 *expect, u32 n, void *to, void *next)
{ (void)at; (void)expect; (void)n; (void)to; (void)next; return 0; }
static __unused_stub int hook_replace(u32 at, const u8 *expect, u32 n, void *to, void *next) { return hook(at,expect,n,to,next); }
static __unused_stub int hook_slot(u32 at, u32 native, void *to, void *next)
{ (void)at; (void)native; (void)to; (void)next; return 0; }
static __unused_stub int hook_slot_replace(u32 at, u32 native, void *to, void *next) { return hook_slot(at,native,to,next); }
static __unused_stub void patch_refuse(void) {}
static __unused_stub void patch_bytes(u32 at, const u8 *bytes, u32 n) { (void)at; (void)bytes; (void)n; }
static __unused_stub void patch_u32(u32 at, u32 value) { (void)at; (void)value; }
static __unused_stub void patch_call(u32 at, void *to) { (void)at; (void)to; }
static __unused_stub int bytes_match(u32 at, const u8 *expect, u32 n) { (void)at; (void)expect; (void)n; return 1; }
static __unused_stub u32 original_u32(u32 at) { (void)at; return 0; }
typedef struct wg_fingerprint { u32 at, n, hash; } wg_fingerprint;
static __unused_stub int images_match(const wg_fingerprint *guards, u32 n) { (void)guards; (void)n; return 1; }
#endif
