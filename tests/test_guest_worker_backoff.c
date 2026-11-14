/* SPDX-License-Identifier: GPL-2.0-or-later */
#include <assert.h>
#include <stdio.h>
#include "../src/guest_worker_backoff.h"

int main(void) {
    unsigned char image[128]={0},before[128];
    const size_t n=sizeof(uncharted_worker_spin_signature);
    size_t offset=0;
    assert(!uncharted_apply_worker_backoff(image,sizeof(image),&offset));
    memcpy(image+7,uncharted_worker_spin_signature,n);
    memcpy(before,image,sizeof(image));
    assert(uncharted_apply_worker_backoff(image,sizeof(image),&offset) && offset==22);
    for (size_t i=0;i<sizeof(image);++i)
        assert(image[i]==(i>=22 && i<28 ? 0x90 : before[i]));
    memcpy(image,before,sizeof(image));
    memcpy(image+70,uncharted_worker_spin_signature,n);
    memcpy(before,image,sizeof(image));
    assert(!uncharted_apply_worker_backoff(image,sizeof(image),&offset));
    assert(!memcmp(image,before,sizeof(image)));
    assert(!uncharted_apply_worker_backoff(image,n-1,&offset));
    puts("Guest worker backoff signature checks passed");
}
