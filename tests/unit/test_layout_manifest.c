// Requirements: FLS-T-009
#include "unity.h"
#include "shared/data/layout_manifest.h"
#include "shared/comm/crc24.h"
#include <string.h>

static uint8_t bytes[8192];
static irr_media_t media;
static irr_layout_store_t store;
static irr_layout_workspace_t ws;
static irr_layout_region_t regions[2]={{2,0,2048,512,1},{1,IRR_LAYOUT_ESSENTIAL,1024,512,1}};
static uint64_t gen;
void setUp(void) {
    memset(bytes,0xff,sizeof(bytes)); irr_media_init(&media,IRR_MEDIA_FRAM,bytes,sizeof(bytes),1);
    TEST_ASSERT_EQUAL_INT(0,irr_layout_store_init(&store,&media,0,512)); gen=0;
}
void tearDown(void) {}
static void provision(void) {
    TEST_ASSERT_EQUAL_INT(IRR_LAYOUT_EMPTY,irr_layout_recover(&store,&ws));
    TEST_ASSERT_EQUAL_INT(0,irr_layout_provision(&store,regions,2,&ws,&gen));
}
static void crc(uint8_t *p) {
    uint32_t v=irr_crc24(p,509); p[509]=(uint8_t)(v>>16); p[510]=(uint8_t)(v>>8); p[511]=(uint8_t)v;
}
static void test_basic(void) {
    irr_layout_region_t r; irr_layout_readiness_t ready;
    provision(); TEST_ASSERT_EQUAL_UINT64(1,gen); TEST_ASSERT_EQUAL_UINT16(1,store.snapshot.regions[0].id);
    TEST_ASSERT_TRUE(irr_layout_find(&store.snapshot,2,&r)); TEST_ASSERT_EQUAL_UINT32(2048,r.offset);
    TEST_ASSERT_EQUAL_INT(0,irr_layout_readiness(&store.snapshot,2,&ready));
    TEST_ASSERT_FALSE(ready.essential_ready); TEST_ASSERT_TRUE(ready.optional_ready);
    TEST_ASSERT_EQUAL_UINT8(1,ready.missing_essential);
    TEST_ASSERT_EQUAL_INT(IRR_LAYOUT_ERR_ARG,irr_layout_readiness(&store.snapshot,4,&ready));
    TEST_ASSERT_EQUAL_INT(IRR_LAYOUT_ERR_CAS,irr_layout_refresh(&store,2,&ws,&gen));
    TEST_ASSERT_EQUAL_INT(0,irr_layout_refresh(&store,1,&ws,&gen)); TEST_ASSERT_EQUAL_UINT64(2,gen);
    TEST_ASSERT_EQUAL_INT(0,irr_layout_recover(&store,&ws)); TEST_ASSERT_EQUAL_UINT64(2,store.snapshot.generation);
    TEST_ASSERT_EQUAL_INT(IRR_LAYOUT_ERR_STATE,irr_layout_provision(&store,regions,2,&ws,&gen));
}
static void test_refresh_tears(void) {
    unsigned i; for (i=0;i<512;i++) {
        setUp(); provision(); media.fault.tear_write_after=i;
        TEST_ASSERT_EQUAL_INT(IRR_LAYOUT_ERR_IO,irr_layout_refresh(&store,1,&ws,&gen));
        TEST_ASSERT_FALSE(store.snapshot.ready); TEST_ASSERT_TRUE(store.snapshot.valid);
        TEST_ASSERT_EQUAL_INT(IRR_LAYOUT_ERR_STATE,irr_layout_refresh(&store,1,&ws,&gen));
        irr_fault_reset(&media.fault); TEST_ASSERT_EQUAL_INT(0,irr_layout_recover(&store,&ws));
        TEST_ASSERT_EQUAL_UINT64(1,store.snapshot.generation);
    }
}
static void test_first_tears(void) {
    unsigned i; for (i=0;i<512;i++) {
        setUp(); TEST_ASSERT_EQUAL_INT(IRR_LAYOUT_EMPTY,irr_layout_recover(&store,&ws));
        media.fault.tear_write_after=i;
        TEST_ASSERT_EQUAL_INT(IRR_LAYOUT_ERR_IO,irr_layout_provision(&store,regions,2,&ws,&gen));
        irr_fault_reset(&media.fault);
        if (i==0) TEST_ASSERT_EQUAL_INT(IRR_LAYOUT_EMPTY,irr_layout_recover(&store,&ws));
        else TEST_ASSERT_EQUAL_INT(IRR_LAYOUT_ERR_INCOMPATIBLE,irr_layout_recover(&store,&ws));
    }
}
static void test_bad_and_conflicting(void) {
    provision(); TEST_ASSERT_EQUAL_INT(0,irr_layout_refresh(&store,1,&ws,&gen));
    bytes[4]=2; crc(bytes); TEST_ASSERT_EQUAL_INT(IRR_LAYOUT_ERR_INCOMPATIBLE,irr_layout_recover(&store,&ws));
    TEST_ASSERT_TRUE(store.snapshot.valid); TEST_ASSERT_FALSE(store.snapshot.ready);
    bytes[4]=1; crc(bytes); bytes[512+44]++; crc(bytes+512);
    TEST_ASSERT_EQUAL_INT(IRR_LAYOUT_ERR_INCOMPATIBLE,irr_layout_recover(&store,&ws));
}
static void test_geometry_and_validation(void) {
    irr_layout_region_t r=regions[0];
    TEST_ASSERT_EQUAL_INT(IRR_LAYOUT_EMPTY,irr_layout_recover(&store,&ws));
    r.offset=512; TEST_ASSERT_EQUAL_INT(IRR_LAYOUT_ERR_ARG,irr_layout_provision(&store,&r,1,&ws,&gen));
    r=regions[0]; r.flags=4; TEST_ASSERT_EQUAL_INT(IRR_LAYOUT_ERR_ARG,irr_layout_provision(&store,&r,1,&ws,&gen));
    r=regions[0]; r.unit_size=3; TEST_ASSERT_EQUAL_INT(IRR_LAYOUT_ERR_ARG,irr_layout_provision(&store,&r,1,&ws,&gen));
    TEST_ASSERT_EQUAL_INT(IRR_LAYOUT_ERR_ARG,irr_layout_store_init(&store,&media,0,256));
    media.erase_size=4096; TEST_ASSERT_EQUAL_INT(IRR_LAYOUT_ERR_ARG,irr_layout_store_init(&store,&media,0,512));
}
static void test_io_fences(void) {
    provision(); media.fault.fail_read_off=512;
    TEST_ASSERT_EQUAL_INT(IRR_LAYOUT_ERR_IO,irr_layout_recover(&store,&ws)); TEST_ASSERT_FALSE(store.snapshot.ready);
    irr_fault_reset(&media.fault); TEST_ASSERT_EQUAL_INT(0,irr_layout_recover(&store,&ws));
    media.fault.fail_erase_off=512; TEST_ASSERT_EQUAL_INT(IRR_LAYOUT_ERR_IO,irr_layout_refresh(&store,1,&ws,&gen));
    TEST_ASSERT_TRUE(store.write_fenced); irr_fault_reset(&media.fault);
    TEST_ASSERT_EQUAL_INT(0,irr_layout_recover(&store,&ws));
    media.fault.fail_sync=true; TEST_ASSERT_EQUAL_INT(IRR_LAYOUT_ERR_IO,irr_layout_refresh(&store,1,&ws,&gen));
}
static void test_sd(void) {
    irr_layout_region_t r={1,0,1024,512,512};
    irr_media_init(&media,IRR_MEDIA_SD,bytes,sizeof(bytes),512);
    TEST_ASSERT_EQUAL_INT(0,irr_layout_store_init(&store,&media,0,512));
    TEST_ASSERT_EQUAL_INT(IRR_LAYOUT_EMPTY,irr_layout_recover(&store,&ws));
    TEST_ASSERT_EQUAL_INT(0,irr_layout_provision(&store,&r,1,&ws,&gen));
    TEST_ASSERT_EQUAL_INT(0,irr_layout_refresh(&store,1,&ws,&gen));
}
static void test_capacity_and_roles(void) {
    irr_layout_region_t r[8]; unsigned i; irr_layout_readiness_t result;
    for (i=0;i<8;i++) { r[i].id=(uint16_t)(8-i); r[i].flags=0; r[i].offset=1024+512*i; r[i].length=512; r[i].unit_size=1; }
    TEST_ASSERT_EQUAL_INT(IRR_LAYOUT_EMPTY,irr_layout_recover(&store,&ws));
    r[1].id=r[0].id; TEST_ASSERT_EQUAL_INT(IRR_LAYOUT_ERR_ARG,irr_layout_provision(&store,r,8,&ws,&gen));
    r[1].id=7; r[1].offset=r[0].offset; TEST_ASSERT_EQUAL_INT(IRR_LAYOUT_ERR_ARG,irr_layout_provision(&store,r,8,&ws,&gen));
    r[1].offset=1536; TEST_ASSERT_EQUAL_INT(0,irr_layout_provision(&store,r,8,&ws,&gen));
    TEST_ASSERT_EQUAL_UINT8(8,store.snapshot.count); TEST_ASSERT_EQUAL_UINT16(1,store.snapshot.regions[0].id);
    TEST_ASSERT_EQUAL_INT(0,irr_layout_readiness(&store.snapshot,0,&result));
    TEST_ASSERT_TRUE(result.essential_ready); TEST_ASSERT_FALSE(result.optional_ready); TEST_ASSERT_EQUAL_UINT8(255,result.missing_optional);
}
static void test_generation_and_identity(void) {
    uint64_t old_epoch; provision();
    memset(bytes+8,0xff,8); bytes[8]=0xfe; crc(bytes);
    TEST_ASSERT_EQUAL_INT(0,irr_layout_recover(&store,&ws)); TEST_ASSERT_EQUAL_UINT64(UINT64_MAX-1,store.snapshot.generation);
    old_epoch=store.verification_epoch; gen=99;
    TEST_ASSERT_EQUAL_INT(IRR_LAYOUT_ERR_EXHAUSTED,irr_layout_refresh(&store,UINT64_MAX-1,&ws,&gen));
    TEST_ASSERT_EQUAL_UINT64(99,gen); TEST_ASSERT_EQUAL_UINT64(old_epoch,store.verification_epoch);
    media.backing=bytes+1; TEST_ASSERT_FALSE(irr_layout_store_ready(&store));
    TEST_ASSERT_EQUAL_INT(IRR_LAYOUT_ERR_INCOMPATIBLE,irr_layout_recover(&store,&ws));
    TEST_ASSERT_FALSE(store.snapshot.ready); TEST_ASSERT_TRUE(store.snapshot.valid);
}
typedef struct {
    unsigned reads, syncs;
    unsigned fail_read, corrupt_read, fail_sync;
} backend_t;
static backend_t backend;
static int backend_read(void *ctx, uint32_t off, uint8_t *out, uint32_t len) {
    backend_t *b=ctx;
    if (++b->reads==b->fail_read) return IRR_MEDIA_ERR_FAULT;
    memcpy(out,bytes+off,len);
    if (b->reads==b->corrupt_read && len) out[0]^=1;
    return IRR_MEDIA_OK;
}
static int backend_write(void *ctx, uint32_t off, const uint8_t *data, uint32_t len) {
    (void)ctx; memcpy(bytes+off,data,len); return IRR_MEDIA_OK;
}
static int backend_erase(void *ctx, uint32_t off, uint32_t len) {
    (void)ctx; memset(bytes+off,0xff,len); return IRR_MEDIA_OK;
}
static int backend_sync(void *ctx) {
    backend_t *b=ctx;
    return ++b->syncs==b->fail_sync ? IRR_MEDIA_ERR_FAULT : IRR_MEDIA_OK;
}
static const irr_media_ops_t backend_ops={backend_read,backend_write,backend_erase,backend_sync};

static void test_post_write_ambiguity_does_not_erase_confirmed_copy_on_retry(void) {
    for (unsigned fault=0;fault<3;fault++) {
        setUp(); memset(&backend,0,sizeof(backend));
        TEST_ASSERT_EQUAL_INT(IRR_MEDIA_OK,
            irr_media_init_backend(&media,IRR_MEDIA_FRAM,&backend_ops,&backend,sizeof(bytes),1));
        TEST_ASSERT_EQUAL_INT(IRR_LAYOUT_OK,irr_layout_store_init(&store,&media,0,512));
        provision();
        uint8_t confirmed[512]; memcpy(confirmed,bytes,sizeof(confirmed));
        if (fault==0) backend.fail_sync=backend.syncs+2; /* after complete write */
        if (fault==1) backend.fail_read=backend.reads+3; /* after both metadata checks */
        if (fault==2) backend.corrupt_read=backend.reads+3;
        gen=99;
        TEST_ASSERT_EQUAL_INT(IRR_LAYOUT_ERR_IO,irr_layout_refresh(&store,1,&ws,&gen));
        TEST_ASSERT_EQUAL_UINT64(99,gen);
        TEST_ASSERT_FALSE(irr_layout_store_ready(&store));
        TEST_ASSERT_TRUE(store.snapshot.valid);
        TEST_ASSERT_EQUAL_UINT64(1,store.snapshot.generation);
        TEST_ASSERT_EQUAL_MEMORY(confirmed,bytes,sizeof(confirmed));
        unsigned reads=backend.reads, syncs=backend.syncs;
        TEST_ASSERT_EQUAL_INT(IRR_LAYOUT_ERR_STATE,irr_layout_refresh(&store,1,&ws,&gen));
        TEST_ASSERT_EQUAL_UINT(reads,backend.reads); TEST_ASSERT_EQUAL_UINT(syncs,backend.syncs);
        TEST_ASSERT_EQUAL_MEMORY(confirmed,bytes,sizeof(confirmed));
        TEST_ASSERT_EQUAL_INT(IRR_LAYOUT_OK,irr_layout_recover(&store,&ws));
        TEST_ASSERT_EQUAL_UINT64(2,store.snapshot.generation); /* durable despite failed acknowledgement */
    }
}

static void test_crc_valid_malformed_newer_slots_never_fall_back(void) {
    for (unsigned field=0;field<20;field++) {
        setUp(); provision();
        TEST_ASSERT_EQUAL_INT(IRR_LAYOUT_OK,irr_layout_refresh(&store,1,&ws,&gen));
        uint8_t *p=bytes+512;
        switch (field) {
        case 0:p[0]^=1;break;
        case 1:p[4]=2;break;
        case 2:p[5]=41;break;
        case 3:p[6]=9;break;
        case 4:p[7]=1;break;
        case 5:p[36]=1;break;
        case 6:p[200]=1;break;
        case 7:memset(p+8,0,8);break;
        case 8:memset(p+8,0xff,8);break;
        case 9:p[16]=IRR_MEDIA_SD;break;
        case 10:p[20]^=1;break;
        case 11:memset(p+24,0,4);break;
        case 12:p[28]=1;break;
        case 13:p[32]=1;break;
        case 14:p[56]=p[40];p[57]=p[41];break;
        case 15:p[42]=4;break;
        case 16:memset(p+44,0,4);p[45]=2;break; /* overlaps metadata */
        case 17:memset(p+48,0,4);break;
        case 18:memset(p+52,0,4);break;
        default:p[8]=3;break; /* impossible generation gap */
        }
        crc(p);
        TEST_ASSERT_EQUAL_INT(IRR_LAYOUT_ERR_INCOMPATIBLE,irr_layout_recover(&store,&ws));
        TEST_ASSERT_TRUE(store.snapshot.valid); TEST_ASSERT_FALSE(store.snapshot.ready);
        TEST_ASSERT_EQUAL_UINT64(2,store.snapshot.generation);
    }
}

static void test_known_manifest_loss_cannot_become_implicit_provisioning(void) {
    provision();
    memset(bytes,0xff,1024);
    TEST_ASSERT_EQUAL_INT(IRR_LAYOUT_ERR_INCOMPATIBLE,irr_layout_recover(&store,&ws));
    TEST_ASSERT_TRUE(store.snapshot.valid); TEST_ASSERT_FALSE(store.provision_allowed);
    TEST_ASSERT_EQUAL_INT(IRR_LAYOUT_ERR_STATE,irr_layout_provision(&store,regions,2,&ws,&gen));
    for (unsigned i=0;i<1024;i++) TEST_ASSERT_EQUAL_HEX8(0xff,bytes[i]);
}

static void test_epoch_exhaustion_and_snapshot_query_bounds(void) {
    provision();
    store.verification_epoch=UINT64_MAX-2;
    TEST_ASSERT_EQUAL_INT(IRR_LAYOUT_OK,irr_layout_refresh(&store,1,&ws,&gen));
    TEST_ASSERT_EQUAL_UINT64(UINT64_MAX-1,store.verification_epoch);
    TEST_ASSERT_EQUAL_INT(IRR_LAYOUT_ERR_EXHAUSTED,irr_layout_recover(&store,&ws));
    TEST_ASSERT_EQUAL_UINT64(UINT64_MAX,store.verification_epoch);
    TEST_ASSERT_FALSE(irr_layout_store_ready(&store));
    irr_layout_snapshot_t malformed=store.snapshot;
    malformed.count=255;
    irr_layout_region_t result={99,0,0,0,0}, before=result;
    TEST_ASSERT_FALSE(irr_layout_find(&malformed,1,&result));
    TEST_ASSERT_EQUAL_MEMORY(&before,&result,sizeof(result));
}

static void test_live_refresh_preserves_incompatible_backup_evidence(void) {
    for (unsigned mutation=0;mutation<3;mutation++) {
        setUp(); provision();
        TEST_ASSERT_EQUAL_INT(IRR_LAYOUT_OK,irr_layout_refresh(&store,1,&ws,&gen));
        if (mutation==0) bytes[4]=2;
        if (mutation==1) bytes[45]=5; /* offset 1280, valid but different layout */
        if (mutation==2) bytes[8]=3;  /* newer valid generation not published here */
        crc(bytes);
        uint8_t before[1024]; memcpy(before,bytes,sizeof(before));
        gen=99;
        TEST_ASSERT_EQUAL_INT(IRR_LAYOUT_ERR_INCOMPATIBLE,irr_layout_refresh(&store,2,&ws,&gen));
        TEST_ASSERT_EQUAL_UINT64(99,gen);
        TEST_ASSERT_EQUAL_MEMORY(before,bytes,sizeof(before));
        TEST_ASSERT_FALSE(irr_layout_store_ready(&store));
    }
}

int main(void) {
    UNITY_BEGIN(); RUN_TEST(test_basic); RUN_TEST(test_refresh_tears); RUN_TEST(test_first_tears);
    RUN_TEST(test_bad_and_conflicting); RUN_TEST(test_geometry_and_validation); RUN_TEST(test_io_fences); RUN_TEST(test_sd);
    RUN_TEST(test_capacity_and_roles); RUN_TEST(test_generation_and_identity);
    RUN_TEST(test_post_write_ambiguity_does_not_erase_confirmed_copy_on_retry);
    RUN_TEST(test_crc_valid_malformed_newer_slots_never_fall_back);
    RUN_TEST(test_known_manifest_loss_cannot_become_implicit_provisioning);
    RUN_TEST(test_epoch_exhaustion_and_snapshot_query_bounds);
    RUN_TEST(test_live_refresh_preserves_incompatible_backup_evidence);
    return UNITY_END();
}
