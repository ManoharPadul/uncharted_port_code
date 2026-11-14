/* SPDX-License-Identifier: GPL-2.0-or-later
 * Signature and branch policy from Mindro's shadPS4 commit 8a6909b02. */
#ifndef UNCHARTED_GUEST_WORKER_BACKOFF_H
#define UNCHARTED_GUEST_WORKER_BACKOFF_H
#include <stddef.h>
#include <string.h>

static const unsigned char uncharted_worker_spin_signature[]={
    0x48,0x85,0xd2,0x0f,0x8e,0xa0,0xfd,0xff,0xff,0x4d,0x89,0xf0,0x4c,0x39,0xda,
    0x0f,0x86,0x94,0xfd,0xff,0xff,0x4c,0x89,0x5d,0xa0,0x49,0x8b,0x3f,0x4c,0x8b,
    0x87,0x00,0x01,0x00,0x00,
};

/* Zero or multiple matches leave the image unchanged. The replaced branch only
 * repeats idle spinning; falling through uses the game's existing event wait. */
static inline int uncharted_apply_worker_backoff(unsigned char *image,size_t size,size_t *offset) {
    const size_t length=sizeof(uncharted_worker_spin_signature);
    if (size<length) return 0;
    size_t matches=0,found=0;
    for (size_t i=0;i<=size-length;++i) {
        if (image[i]==uncharted_worker_spin_signature[0] &&
            !memcmp(image+i,uncharted_worker_spin_signature,length)) {
            found=i;
            ++matches;
        }
    }
    if (matches!=1) return 0;
    memset(image+found+15,0x90,6);
    *offset=found+15;
    return 1;
}
#endif
