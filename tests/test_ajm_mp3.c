/* Actual AJM batch-path regression using an ffmpeg-generated MP3 sine fixture. */
#include <assert.h>
#include <math.h>
#include "../src/runtime_ajm.c"

uintptr_t runtime_lookup(const RuntimeExport *table, size_t count, const char *name) {
    for (size_t i=0;i<count;++i) if (!strcmp(table[i].name,name)) return (uintptr_t)table[i].function;
    return 0;
}

typedef struct {
    SidebandResult result;
    SidebandStream stream;
    SidebandFormat format;
    uint32_t multi[2];
    Mp3Info codec;
} Results;
_Static_assert(sizeof(Results)==72,"test sideband layout");

static Results run(uint32_t ctx, uint32_t instance, const void *input, size_t size,
                    void *output, size_t room) {
    _Alignas(8) unsigned char batch[256];
    Results side={0};
    uint64_t flags=(UINT64_C(1)<<12)|(UINT64_C(1)<<47)|(UINT64_C(1)<<46)|(UINT64_C(1)<<11);
    void *end=job_run(batch,instance,flags,(void *)input,size,output,room,&side,sizeof(side),NULL);
    uint32_t id=0;
    assert(ajm_batch_start(ctx,batch,(uint32_t)((unsigned char *)end-batch),0,NULL,&id)==0);
    assert(ajm_batch_wait(ctx,id,0,NULL)==0);
    return side;
}

static void reset(uint32_t ctx, uint32_t instance) {
    _Alignas(8) unsigned char batch[256];
    SidebandResult result={0};
    void *end=job_control(batch,instance,UINT64_C(1)<<13,NULL,0,&result,sizeof(result),NULL);
    uint32_t id=0;
    assert(ajm_batch_start(ctx,batch,(uint32_t)((unsigned char *)end-batch),0,NULL,&id)==0);
    assert(ajm_batch_wait(ctx,id,0,NULL)==0 && result.result==0);
}

int main(int argc, char **argv) {
#ifdef _WIN32
    _set_error_mode(_OUT_TO_STDERR);
#endif
    assert(argc==2);
    FILE *file=fopen(argv[1],"rb"); assert(file);
    assert(!fseek(file,0,SEEK_END)); long length=ftell(file); assert(length>4);
    rewind(file);
    unsigned char *mp3=malloc((size_t)length); assert(mp3);
    assert(fread(mp3,1,(size_t)length,file)==(size_t)length); fclose(file);
    size_t last_frame=0;
    for (size_t at=0;at<(size_t)length;) {
        Mp3Frame frame={0};
        assert(!mp3_parse_frame(mp3+at,(uint32_t)(length-at),0,&frame));
        assert(frame.frame_size && frame.frame_size<=(size_t)length-at);
        last_frame=at; at+=(size_t)frame.frame_size;
    }
    uint32_t ctx=0;
    assert(ajm_initialize(0,&ctx)==0 && ajm_module_register(ctx,0,0)==0);
    unsigned char output[256*1024], retry[256*1024];
    for (unsigned format=0;format<=2;++format) {
        uint32_t instance=0;
        assert(ajm_instance_create(ctx,0,1|((uint64_t)format<<7),&instance)==0);
        Results side=run(ctx,instance,mp3,(size_t)length,output,sizeof(output));
        assert(side.result.result==0 && side.stream.input_consumed==length);
        assert(side.stream.output_written>0 && side.stream.total_decoded_samples>0);
        assert(side.format.channels==2 && side.format.sample_rate==44100 && side.format.encoding==format);
        assert(side.format.bitrate==128000 && side.multi[0]>1);
        assert(!memcmp(&side.codec.header,mp3+last_frame,4));
        double energy=0;
        if (format==FORMAT_S16) {
            for (int i=0;i<side.stream.output_written/2;++i) { int16_t v; memcpy(&v,output+i*2,2); energy+=fabs((double)v); }
        } else if (format==FORMAT_S32) {
            for (int i=0;i<side.stream.output_written/4;++i) { int32_t v; memcpy(&v,output+i*4,4); energy+=fabs((double)v); }
        } else {
            for (int i=0;i<side.stream.output_written/4;++i) { float v; memcpy(&v,output+i*4,4); assert(isfinite(v)); energy+=fabs(v); }
        }
        assert(energy>0);
        reset(ctx,instance);
        Results again=run(ctx,instance,mp3,(size_t)length,retry,sizeof(retry));
        assert(again.result.result==0 && again.stream.output_written==side.stream.output_written);
        assert(!memcmp(output,retry,(size_t)side.stream.output_written));
        reset(ctx,instance);
        Results small=run(ctx,instance,mp3,(size_t)length,retry,1);
        assert(small.result.result==RESULT_NOT_ENOUGH_ROOM && small.stream.input_consumed==0);
        Results partial=run(ctx,instance,mp3,3,retry,sizeof(retry));
        assert(partial.result.result==RESULT_PARTIAL_INPUT && partial.stream.input_consumed==0);
        const unsigned char bad[4]={0};
        Results malformed=run(ctx,instance,bad,sizeof(bad),retry,sizeof(retry));
        assert(malformed.result.result==RESULT_CODEC_ERROR && malformed.stream.input_consumed==0);
        Results recovered=run(ctx,instance,mp3,(size_t)length,retry,sizeof(retry));
        assert(recovered.result.result==0);
        assert(ajm_instance_destroy(ctx,instance)==0);
    }
    uint32_t unsupported=0;
    assert(ajm_instance_create(ctx,2,1,&unsupported)==ERR_INVALID_PARAMETER);
    assert(ajm_finalize(ctx)==0);
    free(mp3);
    puts("AJM MP3: PASS (real PCM S16/S32/float, ABI, reset, partial/malformed input, output retry)");
}
