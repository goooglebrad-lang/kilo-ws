/**
 * @file layout_manifest.c
 * @brief Implementation of the two-slot layout manifest (see layout_manifest.h).
 *
 * @req FLS-T-009
 */

#include "shared/data/layout_manifest.h"
#include "shared/comm/crc24.h"
#include <string.h>

/**
 * @brief Process-global monotonic verification-epoch source.
 *
 * A store re-initialization can never reuse a previously pinned verification
 * epoch and silently resurrect a stale view. Single-threaded owner; UINT64_MAX
 * remains the exhausted fence.
 */
static uint64_t g_epoch_source = 0u;

/**
 * @brief Allocate the next verification epoch stamp.
 * @return New nonzero epoch.
 */
static uint64_t next_epoch_stamp(void)
{
    if (g_epoch_source >= UINT64_MAX - 2u) g_epoch_source = 0u;
    return ++g_epoch_source;
}

/** @brief Load a little-endian 32-bit value. */
static uint32_t get32(const uint8_t *p) {
    return (uint32_t)p[0] | (uint32_t)p[1]<<8 | (uint32_t)p[2]<<16 | (uint32_t)p[3]<<24;
}
/** @brief Store a little-endian 32-bit value. */
static void put32(uint8_t *p, uint32_t v) {
    p[0]=(uint8_t)v; p[1]=(uint8_t)(v>>8); p[2]=(uint8_t)(v>>16); p[3]=(uint8_t)(v>>24);
}
/** @brief Load a little-endian 64-bit value. */
static uint64_t get64(const uint8_t *p) { return get32(p) | (uint64_t)get32(p+4)<<32; }
/** @brief Store a little-endian 64-bit value. */
static void put64(uint8_t *p, uint64_t v) { put32(p,(uint32_t)v); put32(p+4,(uint32_t)(v>>32)); }
/** @brief Load a little-endian 16-bit value. */
static uint16_t get16(const uint8_t *p) { return (uint16_t)((uint16_t)p[0] | (uint16_t)p[1]<<8); }
/** @brief Store a little-endian 16-bit value. */
static void put16(uint8_t *p, uint16_t v) { p[0]=(uint8_t)v; p[1]=(uint8_t)(v>>8); }
/** @brief Test whether two byte spans overlap. */
static bool overlap(uint32_t a, uint32_t al, uint32_t b, uint32_t bl) {
    return a < b+bl && b < a+al;
}
/** @brief Validate media geometry and the two manifest slot placements. */
static bool geometry(const irr_media_t *m, uint32_t a, uint32_t b) {
    return m && (unsigned)m->kind <= IRR_MEDIA_MCU_FLASH &&
        m->size && m->erase_size && m->erase_size <= 512 &&
        512 % m->erase_size == 0 && m->size % m->erase_size == 0 &&
        (m->kind != IRR_MEDIA_FRAM || m->erase_size == 1) &&
        (m->kind != IRR_MEDIA_SD || m->erase_size == 512) &&
        m->size >= 512 && a <= m->size-512 && b <= m->size-512 &&
        a % m->erase_size == 0 && b % m->erase_size == 0 && !overlap(a,512,b,512);
}
/** @brief Test whether the store still references its captured media identity. */
static bool identity(const irr_layout_store_t *s) {
    const irr_media_t *m=s->media;
    return m && m->ops==s->identity_ops && m->ctx==s->identity_ctx && m->backing==s->identity_backing &&
        m->kind==s->identity_kind && m->size==s->identity_size && m->erase_size==s->identity_erase_size &&
        m->incarnation==s->identity_incarnation;
}
/** @brief Test whether the store is recovered, unfenced and consistent. */
bool irr_layout_store_ready(const irr_layout_store_t *s) {
    return s && s->snapshot.valid && s->snapshot.ready && !s->write_fenced && identity(s) &&
        geometry(s->media,s->slot_a,s->slot_b) &&
        s->snapshot.media_kind==s->media->kind && s->snapshot.media_size==s->media->size &&
        s->snapshot.erase_size==s->media->erase_size &&
        s->snapshot.generation>0 && s->snapshot.generation<UINT64_MAX &&
        s->snapshot.count<=IRR_LAYOUT_MAX_REGIONS &&
        (s->active_slot==0 || s->active_slot==1) &&
        s->snapshot.slot_a==s->slot_a && s->snapshot.slot_b==s->slot_b;
}
/** @brief Advance the verification epoch, fencing on exhaustion. */
static bool advance_epoch(irr_layout_store_t *s) {
    if (s->verification_epoch>=UINT64_MAX-1) { s->verification_epoch=UINT64_MAX; s->snapshot.ready=false; s->write_fenced=true; s->provision_allowed=false; return false; }
    s->verification_epoch++; return true;
}
/** @brief Validate region descriptors against the snapshot geometry. */
static bool valid_layout(const irr_layout_snapshot_t *v) {
    unsigned i,j;
    if (v->count > IRR_LAYOUT_MAX_REGIONS) return false;
    for (i=0;i<v->count;i++) {
        const irr_layout_region_t *r=&v->regions[i];
        if (!r->id || (r->flags & ~IRR_LAYOUT_KNOWN_FLAGS) || !r->length ||
            r->offset > v->media_size || r->length > v->media_size-r->offset ||
            r->unit_size < v->erase_size || r->unit_size % v->erase_size ||
            r->offset % r->unit_size || r->length % r->unit_size ||
            ((r->flags & IRR_LAYOUT_BYTE_JOURNAL) &&
             (v->media_kind != IRR_MEDIA_FRAM || v->erase_size != 1)) ||
            overlap(r->offset,r->length,v->slot_a,512) || overlap(r->offset,r->length,v->slot_b,512)) return false;
        for (j=0;j<i;j++) if (v->regions[j].id >= r->id ||
            overlap(r->offset,r->length,v->regions[j].offset,v->regions[j].length)) return false;
    }
    return true;
}
/** @brief Encode a snapshot into the canonical 512-byte record. */
static void encode(const irr_layout_snapshot_t *v, uint8_t *p) {
    unsigned i; uint32_t crc;
    memset(p,0,512); memcpy(p,"ILM1",4); p[4]=1; p[5]=40; p[6]=v->count;
    put64(p+8,v->generation); put32(p+16,(uint32_t)v->media_kind);
    put32(p+20,v->media_size); put32(p+24,v->erase_size);
    put32(p+28,v->slot_a); put32(p+32,v->slot_b);
    for (i=0;i<v->count;i++) {
        uint8_t *q=p+40+16*i; const irr_layout_region_t *r=&v->regions[i];
        put16(q,r->id); put16(q+2,r->flags); put32(q+4,r->offset);
        put32(q+8,r->length); put32(q+12,r->unit_size);
    }
    crc=irr_crc24(p,509); p[509]=(uint8_t)(crc>>16); p[510]=(uint8_t)(crc>>8); p[511]=(uint8_t)crc;
}
/**
 * @brief Decode one manifest slot.
 * @param s  Store.
 * @param p  512-byte slot.
 * @param v  Receives the snapshot.
 * @return   0 erased, 1 valid, 2 torn, 3 incompatible.
 */
static int decode(const irr_layout_store_t *s, const uint8_t *p, irr_layout_snapshot_t *v) {
    unsigned i; bool erased=true; uint32_t crc;
    for (i=0;i<512;i++) if (p[i]!=0xff) { erased=false; break; }
    if (erased) return 0;
    crc=irr_crc24(p,509);
    if (p[509]!=(uint8_t)(crc>>16) || p[510]!=(uint8_t)(crc>>8) || p[511]!=(uint8_t)crc) return 2;
    if (memcmp(p,"ILM1",4) || p[4]!=1 || p[5]!=40 || p[6]>8 || p[7]) return 3;
    for (i=36;i<40;i++) if (p[i]) return 3;
    for (i=40u+16u*p[6];i<509;i++) if (p[i]) return 3;
    memset(v,0,sizeof(*v)); v->valid=true; v->ready=true; v->count=p[6];
    v->generation=get64(p+8); v->media_kind=(irr_media_kind_t)get32(p+16);
    v->media_size=get32(p+20); v->erase_size=get32(p+24);
    v->slot_a=get32(p+28); v->slot_b=get32(p+32);
    if (!v->generation || v->generation==UINT64_MAX || v->media_kind!=s->media->kind ||
        v->media_size!=s->media->size || v->erase_size!=s->media->erase_size ||
        v->slot_a!=s->slot_a || v->slot_b!=s->slot_b) return 3;
    for (i=0;i<v->count;i++) {
        const uint8_t *q=p+40+16*i; irr_layout_region_t *r=&v->regions[i];
        r->id=get16(q); r->flags=get16(q+2); r->offset=get32(q+4);
        r->length=get32(q+8); r->unit_size=get32(q+12);
    }
    if (!valid_layout(v)) return 3;
    return 1;
}
/** @brief Begin a new owner lifetime for a manifest store. */
int irr_layout_store_init(irr_layout_store_t *s, irr_media_t *m, uint32_t a, uint32_t b) {
    if (!s || !geometry(m,a,b)) return IRR_LAYOUT_ERR_ARG;
    memset(s,0,sizeof(*s)); s->media=m; s->slot_a=a; s->slot_b=b; s->active_slot=-1; s->write_fenced=true;
    s->verification_epoch = next_epoch_stamp();
    s->identity_ops=m->ops; s->identity_ctx=m->ctx; s->identity_backing=m->backing;
    s->identity_kind=m->kind; s->identity_size=m->size; s->identity_erase_size=m->erase_size;
    s->identity_incarnation=m->incarnation;
    return IRR_LAYOUT_OK;
}
/** @brief Recover the newest valid manifest slot and fence stale views. */
int irr_layout_recover(irr_layout_store_t *s, irr_layout_workspace_t *w) {
    irr_layout_snapshot_t a,b; int x,y;
    if (!s || !w || !s->media) return IRR_LAYOUT_ERR_ARG;
    if (!advance_epoch(s)) return IRR_LAYOUT_ERR_EXHAUSTED;
    s->snapshot.ready=false; s->write_fenced=true; s->provision_allowed=false;
    if (!identity(s) || !geometry(s->media,s->slot_a,s->slot_b)) return IRR_LAYOUT_ERR_INCOMPATIBLE;
    if (irr_media_read(s->media,s->slot_a,w->a,512) || irr_media_read(s->media,s->slot_b,w->b,512)) return IRR_LAYOUT_ERR_IO;
    x=decode(s,w->a,&a); y=decode(s,w->b,&b);
    if (x==3 || y==3) return IRR_LAYOUT_ERR_INCOMPATIBLE;
    if (!x && !y) {
        if (s->snapshot.valid) return IRR_LAYOUT_ERR_INCOMPATIBLE;
        s->provision_allowed=true; s->write_fenced=false; return IRR_LAYOUT_EMPTY;
    }
    if (x!=1 && y!=1) return IRR_LAYOUT_ERR_INCOMPATIBLE;
    if (x==1 && y==1) {
        uint64_t diff=a.generation>b.generation ? a.generation-b.generation : b.generation-a.generation;
        if (diff>1 || (diff==0 && memcmp(w->a,w->b,512))) return IRR_LAYOUT_ERR_INCOMPATIBLE;
        if (memcmp(w->a,w->b,8) || memcmp(w->a+16,w->b+16,493)) return IRR_LAYOUT_ERR_INCOMPATIBLE;
    }
    if (x==1 && (y!=1 || a.generation>=b.generation)) { s->snapshot=a; s->active_slot=0; }
    else { s->snapshot=b; s->active_slot=1; }
    s->write_fenced=false; return IRR_LAYOUT_OK;
}
/** @brief Encode, sync, write and read-back one manifest slot. */
static int commit(irr_layout_store_t *s, irr_layout_snapshot_t *v, irr_layout_workspace_t *w, int slot, uint64_t *out) {
    uint32_t off=slot ? s->slot_b : s->slot_a;
    encode(v,w->a); s->write_fenced=true; s->provision_allowed=false; s->snapshot.ready=false;
    if (irr_media_erase(s->media,off,512) || irr_media_sync(s->media) ||
        irr_media_write(s->media,off,w->a,512) || irr_media_sync(s->media) ||
        irr_media_read(s->media,off,w->b,512) || memcmp(w->a,w->b,512)) return IRR_LAYOUT_ERR_IO;
    s->snapshot=*v; s->active_slot=slot; s->write_fenced=false; if (out) *out=v->generation;
    return IRR_LAYOUT_OK;
}
/** @brief Explicitly provision a manifest after an EMPTY recovery. */
int irr_layout_provision(irr_layout_store_t *s, const irr_layout_region_t *r, uint8_t count, irr_layout_workspace_t *w, uint64_t *out) {
    irr_layout_snapshot_t v; unsigned i,j; int rc;
    if (!s || !w || (count && !r) || count>8) return IRR_LAYOUT_ERR_ARG;
    if (!s->provision_allowed || s->write_fenced || s->snapshot.valid) return IRR_LAYOUT_ERR_STATE;
    memset(&v,0,sizeof(v)); v.valid=true; v.ready=true; v.generation=1; v.count=count;
    v.media_kind=s->media->kind; v.media_size=s->media->size; v.erase_size=s->media->erase_size; v.slot_a=s->slot_a; v.slot_b=s->slot_b;
    for (i=0;i<count;i++) v.regions[i]=r[i];
    for (i=1;i<count;i++) { irr_layout_region_t t=v.regions[i]; j=i; while (j && v.regions[j-1].id>t.id) { v.regions[j]=v.regions[j-1]; j--; } v.regions[j]=t; }
    if (!geometry(s->media,s->slot_a,s->slot_b) || !valid_layout(&v)) return IRR_LAYOUT_ERR_ARG;
    rc=irr_layout_recover(s,w); if (rc!=IRR_LAYOUT_EMPTY) return rc==IRR_LAYOUT_OK ? IRR_LAYOUT_ERR_STATE : rc;
    if (!advance_epoch(s)) return IRR_LAYOUT_ERR_EXHAUSTED;
    return commit(s,&v,w,0,out);
}
/** @brief Re-read and verify the manifest using a generation CAS. */
int irr_layout_refresh(irr_layout_store_t *s, uint64_t expected, irr_layout_workspace_t *w, uint64_t *out) {
    irr_layout_snapshot_t v, backup; uint32_t off;
    if (!s || !w) return IRR_LAYOUT_ERR_ARG;
    if (!irr_layout_store_ready(s)) { s->snapshot.ready=false; s->write_fenced=true; return IRR_LAYOUT_ERR_STATE; }
    if (expected!=s->snapshot.generation) return IRR_LAYOUT_ERR_CAS;
    if (expected>=UINT64_MAX-1) return IRR_LAYOUT_ERR_EXHAUSTED;
    if (!advance_epoch(s)) return IRR_LAYOUT_ERR_EXHAUSTED;
    if (!geometry(s->media,s->slot_a,s->slot_b) || s->snapshot.media_kind!=s->media->kind || s->snapshot.media_size!=s->media->size || s->snapshot.erase_size!=s->media->erase_size || s->snapshot.slot_a!=s->slot_a || s->snapshot.slot_b!=s->slot_b) { s->snapshot.ready=false; s->write_fenced=true; return IRR_LAYOUT_ERR_INCOMPATIBLE; }
    off=s->active_slot ? s->slot_b : s->slot_a; encode(&s->snapshot,w->a);
    if (irr_media_read(s->media,off,w->b,512)) { s->snapshot.ready=false; s->write_fenced=true; return IRR_LAYOUT_ERR_IO; }
    if (memcmp(w->a,w->b,512)) { s->snapshot.ready=false; s->write_fenced=true; return IRR_LAYOUT_ERR_INCOMPATIBLE; }
    /* Do not erase a valid-but-incompatible backup introduced after recovery.
     * Read failure is unknown evidence, not an erased/replaceable slot. */
    off=s->active_slot ? s->slot_a : s->slot_b;
    if (irr_media_read(s->media,off,w->b,512)) {
        s->snapshot.ready=false; s->write_fenced=true; return IRR_LAYOUT_ERR_IO;
    }
    int state=decode(s,w->b,&backup);
    if (state==3 || (state==1 &&
        (backup.generation>expected || expected-backup.generation>1 ||
         memcmp(w->a,w->b,8) || memcmp(w->a+16,w->b+16,493)))) {
        s->snapshot.ready=false; s->write_fenced=true; return IRR_LAYOUT_ERR_INCOMPATIBLE;
    }
    v=s->snapshot; v.generation++; return commit(s,&v,w,1-s->active_slot,out);
}
/** @brief Find a region descriptor by ID. */
bool irr_layout_find(const irr_layout_snapshot_t *v, uint16_t id, irr_layout_region_t *out) {
    unsigned i; if (!v || !v->valid || v->count>IRR_LAYOUT_MAX_REGIONS || !out || !id) return false;
    for (i=0;i<v->count;i++) if (v->regions[i].id==id) { *out=v->regions[i]; return true; }
    return false;
}
/** @brief Summarise essential/optional readiness from available regions. */
int irr_layout_readiness(const irr_layout_snapshot_t *v, uint8_t available, irr_layout_readiness_t *out) {
    irr_layout_readiness_t r={true,true,0,0}; unsigned i; unsigned mask;
    if (!v || !out || !v->ready || !v->valid || v->count>8) return IRR_LAYOUT_ERR_STATE;
    mask=(1u<<v->count)-1u; if (available & ~mask) return IRR_LAYOUT_ERR_ARG;
    for (i=0;i<v->count;i++) if (!(available & (1u<<i))) {
        if (v->regions[i].flags & IRR_LAYOUT_ESSENTIAL) r.missing_essential |= (uint8_t)(1u<<i);
        else r.missing_optional |= (uint8_t)(1u<<i);
    }
    r.essential_ready=r.missing_essential==0; r.optional_ready=r.missing_optional==0; *out=r; return IRR_LAYOUT_OK;
}
