/* Deterministic short transfers and tracking faults through the actual file-read helper. */
#define _GNU_SOURCE
#include "../src/runtime.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <pthread.h>
#include <unistd.h>
#include <sys/stat.h>
#ifdef _WIN32
#include <windows.h>
#endif
static ssize_t scripted_read(int fd,void *buffer,size_t size);
static ssize_t scripted_pread(int fd,void *buffer,size_t size,int64_t offset);
#ifdef pread
#undef pread
#endif
#define read scripted_read
#define pread scripted_pread
#include "../src/runtime_file.c"
#undef read
#undef pread

static int32_t guest_errno;
int32_t *runtime_errno(void) { return &guest_errno; }
int32_t runtime_guest_errno(int e) { return e; }
uintptr_t runtime_lookup(const RuntimeExport *table,size_t n,const char *name) {
    for (size_t i=0;i<n;++i)
        if (!strcmp(table[i].name,name)) return (uintptr_t)table[i].function;
    return 0;
}

static const int *script;
static size_t calls,position;
static int64_t base_offset;
static ssize_t scripted_read(int fd,void *buffer,size_t size) {
    (void)fd;
    int result=script[calls++];
    if (result<0) { errno=-result; return -1; }
    assert((size_t)result<=size);
    for (int i=0;i<result;++i) ((unsigned char *)buffer)[i]=(unsigned char)(position+i);
    position+=(size_t)result;
    return result;
}
static ssize_t scripted_pread(int fd,void *buffer,size_t size,int64_t offset) {
    assert(offset==base_offset+(int64_t)position);
    return scripted_read(fd,buffer,size);
}
static void reset(const int *steps) { script=steps; calls=position=0; base_offset=123; }

int main(void) {
    unsigned char bytes[10]={0};
    reset((const int[]){3,2,5});
    assert(read_full(3,bytes,10,-1)==10 && calls==3);
    for (int i=0;i<10;++i) assert(bytes[i]==i);
    reset((const int[]){3,-EFAULT,2,-EINTR,5});
    assert(read_full(3,bytes,10,base_offset)==10 && calls==5);
    for (int i=0;i<10;++i) assert(bytes[i]==i);
    reset((const int[]){3,0});
    assert(read_full(3,bytes,10,-1)==3 && calls==2);
    reset((const int[]){-EIO});
    assert(read_full(3,bytes,10,-1)==-1 && errno==EIO && calls==1);
    reset((const int[]){3,-EIO});
    assert(read_full(3,bytes,10,-1)==3 && calls==2);
    reset((const int[]){-EAGAIN});
    assert(read_full(3,bytes,10,-1)==-1 && errno==EAGAIN && calls==1);
    reset((const int[]){-EFAULT,-EFAULT,-EFAULT,-EFAULT,-EFAULT,
                        -EFAULT,-EFAULT,-EFAULT,-EFAULT});
    assert(read_full(3,bytes,10,-1)==-1 && errno==EFAULT && calls==9);
    reset((const int[]){3,7});
    assert(read_full(0,bytes,10,-1)==3 && calls==1);
    reset((const int[]){-EIO});
    assert(read_full(3,bytes,0,-1)==0 && calls==0);
    assert(do_pread(0,bytes,10,-1)==-EINVAL && calls==0);
    assert(do_pread(0,bytes,10,INT64_MAX-1)==-EINVAL && calls==0);
    assert(do_read(0,bytes,UINT64_MAX)==-EINVAL && calls==0);
    puts("File read completion checks passed");
    return 0;
}
