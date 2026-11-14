/* Exercise the actual backing-view reader with synthetic VM metadata. No game,
 * reserved guest address range, Vulkan device or GPU memory is required. */
#include "../src/runtime_memory.c"
#include <assert.h>

uintptr_t runtime_lookup(const RuntimeExport *table, size_t count, const char *name) {
    (void)table; (void)count; (void)name; abort();
}
#ifdef _WIN32
void compat_sleep_ns(uint64_t ns) { (void)ns; abort(); }
#endif

int main(void) {
    unsigned char backing[64];
    for (unsigned i=0;i<sizeof(backing);++i) backing[i]=(unsigned char)i;
    backing_base=backing;
    Vma test_vmas[2];
    vmas=test_vmas;
    vma_count=2;
    vmas[0]=(Vma){.start=0x1000,.end=0x1010,.kind=KIND_DIRECT,.phys=16};
    vmas[1]=(Vma){.start=0x1010,.end=0x1020,.kind=KIND_DIRECT,.phys=0};
    unsigned char output[32]={0};
    assert(runtime_memory_read_backing(0x1008,output,16));
    assert(!memcmp(output,backing+24,8));
    assert(!memcmp(output+8,backing,8));
    vmas[1].kind=KIND_RESERVED;
    assert(!runtime_memory_read_backing(0x1010,output,1));
    assert(!runtime_memory_read_backing(0x2000,output,1));
    assert(!runtime_memory_read_backing(UINTPTR_MAX-1,output,4));
    assert(!runtime_memory_read_backing(0x1000,NULL,1));
    assert(runtime_memory_read_backing(0,NULL,0));
    unsigned char original[64],incoming[16];
    memcpy(original,backing,sizeof(backing));
    memset(incoming,0xee,sizeof(incoming));
    assert(!runtime_memory_write_backing(0x1008,incoming,sizeof(incoming)));
    assert(!memcmp(original,backing,sizeof(backing))); /* no prefix before reserved VMA */
    assert(!runtime_memory_write_backing(UINTPTR_MAX-1,incoming,4));
    assert(!runtime_memory_write_backing(0x1000,NULL,1));
    assert(runtime_memory_write_backing(0,NULL,0));
    vmas[1].kind=KIND_DIRECT;
    assert(runtime_memory_write_backing(0x1008,incoming,sizeof(incoming)));
    assert(!memcmp(backing+24,incoming,8) && !memcmp(backing,incoming+8,8));
    puts("Backing-view read/aliases/bounds: PASS");
    /* The actual region cache must retain a working set larger than eight maps,
     * yet reject cached entries after any VMA-table generation change. */
    Vma cache_vmas[64];
    write_lock();
    vmas=cache_vmas; vma_count=64;
    for (unsigned i=0;i<64;++i) {
        uintptr_t at=0x40000000u+(uintptr_t)i*0x10000;
        vmas[i]=(Vma){.start=at,.end=at+0x4000,.kind=KIND_DIRECT};
    }
    write_unlock();
    for (unsigned i=0;i<64;++i) assert(runtime_memory_clamp(vmas[i].start+8,16)==16);
    for (unsigned i=0;i<64;++i) assert(cached_region(vmas[i].start+8));
    uintptr_t changed=vmas[7].start;
    write_lock(); vmas[7].kind=KIND_RESERVED; write_unlock();
    assert(!cached_region(changed+8));
    assert(runtime_memory_clamp(changed+8,16)==0);
    assert(!runtime_memory_is_mapped(changed+8,16));
    write_lock();
    vma_count=2;
    vmas[0]=(Vma){.start=0x1000,.end=0x1010,.kind=KIND_DIRECT};
    vmas[1]=(Vma){.start=0x1010,.end=0x1020,.kind=KIND_DIRECT};
    write_unlock();
    assert(runtime_memory_clamp(0x1008,4)==4);
    assert(runtime_memory_clamp(0x1008,24)==24); /* span adjacent mappings */
    assert(runtime_memory_clamp(0x1008,32)==24); /* stop at final boundary */
    write_lock(); vmas[1].start=0x1018; write_unlock();
    assert(runtime_memory_clamp(0x1008,24)==8); /* do not bridge a hole */
    runtime_disabled_optimizations=1;
    assert(runtime_memory_clamp(0x1008,24)==8);
    runtime_disabled_optimizations=0;
    puts("Region cache working-set/generation/reserved/adjacency/hole checks: PASS");
    return 0;
}
