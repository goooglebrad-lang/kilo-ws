/** @file configuration_api.c
 * Strict owner-thread adapter. No cached authority or fallback store.
 *
 * POST zones: {expected_revision: decimal-string, zone: {...}}; delete:
 * {expected_revision: decimal-string, id: decimal-string}. Base zone members
 * id, pc_serial, vc_serial, soil_serial, outlet, plant_count, network, policy,
 * basis are mandatory. Selected policies also require dose_ul, volume_limit_ul,
 * max_runtime_us, recurrence; MOISTURE additionally requires moisture. All
 * members of supplied recurrence/moisture objects are mandatory. Enum values
 * match config_service.h. IDs, revisions, volumes, int64 times and anchor_epoch
 * are canonical nonnegative decimal strings; other fields are integer numbers.
 * soil_calibration_revision is an optional canonical decimal string in
 * 0..4294967294 (absent means 0, explicitly uncalibrated). The derived moisture
 * dose is read-only. OFF may omit unused policy fields.
 * recurrence: kind, weekday_mask, n_days, day_of_month, anchor_epoch, hour,
 * minute, window_minutes. moisture: daily_cap_ul, campaign_cap_ul,
 * dry_threshold_permille, wet_threshold_permille, soak_minutes,
 * max_sample_age_us, sensor_warmup_us, max_campaign_doses and the optional
 * campaign_max_elapsed_s (canonical decimal string; absent = 0, disabled).
 * Numeric bounds below are checked before narrowing; semantic/commissioning
 * bounds belong to owner.
 * GET zones accepts only offset, limit (default/max 4), expected_revision;
 * nonzero offset requires the latter. Query values are unescaped decimals.
 * Unknown/duplicate fields, escapes, fractions, signs and trailing data fail.
 * GET export takes no query and returns the canonical import document.
 * POST import/validate exposes a bounded server-side diff only after success.
 * The host/simulator IRR_HTTP_MAX_BODY (32 KiB) accepts a full 36-zone export;
 * import remains strictly bounded and rejects any larger body.
 */
#include "controllers/wc/api/configuration_api.h"
#include <inttypes.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

static irr_wc_configuration_source_t source;
/* Serialized owner thread only: overwritten on every request, never authority.
 * 32 KiB bounds a whole 36-zone export plus its metadata without streaming. */
#define OUTPUT_CAPACITY 32768u
static irr_config_snapshot_t scratch;
static char output[OUTPUT_CAPACITY];
static uint64_t effective;
static bool available;

bool irr_wc_configuration_set_source(const irr_wc_configuration_source_t *s)
{
    if (s == NULL) { memset(&source, 0, sizeof(source)); return true; }
    if (s->snapshot == NULL || s->upsert == NULL || s->remove == NULL) return false;
    source = *s;
    return true;
}

bool irr_wc_configuration_attached(void) { return source.snapshot != NULL; }

static void read_state(void)
{
    memset(&scratch, 0, sizeof(scratch)); effective = 0;
    available = source.snapshot != NULL && source.snapshot(source.ctx, &scratch, &effective);
    if (!available || scratch.count > IRR_CONFIG_SERVICE_MAX_ZONES) {
        available = false; memset(&scratch, 0, sizeof(scratch)); effective = 0;
    }
}

typedef struct { const char *p, *end; } parser;
static void ws(parser *p) {
    while (p->p < p->end && (*p->p == ' ' || *p->p == '\t' ||
           *p->p == '\r' || *p->p == '\n')) ++p->p;
}
static bool take(parser *p, char c) {
    ws(p); if (p->p == p->end || *p->p != c) return false;
    ++p->p; return true;
}
static bool decimal(const char *s, size_t n, uint64_t max, uint64_t *v)
{
    if (n == 0 || n > 20 || (n > 1 && s[0] == '0')) return false;
    uint64_t x = 0;
    for (size_t i = 0; i < n; ++i) {
        if (s[i] < '0' || s[i] > '9') return false;
        unsigned d = (unsigned)(s[i] - '0');
        if (x > max / 10 || (x == max / 10 && d > max % 10)) return false;
        x = x * 10 + d;
    }
    *v = x; return true;
}
static bool number(parser *p, bool quoted, uint64_t max, uint64_t *v)
{
    ws(p);
    if (quoted && !take(p, '"')) return false;
    const char *s = p->p;
    while (p->p < p->end && *p->p >= '0' && *p->p <= '9') ++p->p;
    if (!decimal(s, (size_t)(p->p - s), max, v)) return false;
    return !quoted || (p->p < p->end && *p->p++ == '"');
}

typedef struct { const char *name; uint64_t max; bool quoted; } field;
static const field zone_fields[] = {
    {"id",UINT64_MAX,true}, {"pc_serial",UINT32_MAX,false},
    {"vc_serial",UINT32_MAX,false}, {"soil_serial",UINT32_MAX,false},
    {"outlet",3,false}, {"plant_count",UINT8_MAX,false}, {"network",2,false},
    {"policy",2,false}, {"basis",1,false}, {"dose_ul",UINT64_MAX,true},
    {"volume_limit_ul",UINT64_MAX,true}, {"max_runtime_us",INT64_MAX,true},
    {"recurrence",0,false}, {"moisture",0,false}, {"enabled",1,false},
    {"manual_dose_ul",UINT64_MAX,true}, {"manual_basis",1,false},
    {"manual_max_runtime_us",INT64_MAX,true},
    {"soil_calibration_revision",UINT32_MAX - 1u,true}
};
static const field recurrence_fields[] = {
    {"kind",4,false}, {"weekday_mask",127,false}, {"n_days",UINT16_MAX,false},
    {"day_of_month",31,false}, {"anchor_epoch",INT64_MAX,true},
    {"hour",23,false}, {"minute",59,false}, {"window_minutes",UINT16_MAX,false},
    {"start_count",4,false}, {"extra_hour_1",23,false}, {"extra_minute_1",59,false},
    {"extra_hour_2",23,false}, {"extra_minute_2",59,false},
    {"extra_hour_3",23,false}, {"extra_minute_3",59,false}
};
static const field moisture_fields[] = {
    {"daily_cap_ul",UINT64_MAX,true}, {"campaign_cap_ul",UINT64_MAX,true},
    {"dry_threshold_permille",1000,false}, {"wet_threshold_permille",1000,false},
    {"soak_minutes",UINT32_MAX,false}, {"max_sample_age_us",INT64_MAX,true},
    {"sensor_warmup_us",INT64_MAX,true}, {"max_campaign_doses",UINT32_MAX,false},
    {"campaign_max_elapsed_s",UINT32_MAX,true}
};

/* Values stay wide until their declared bounds have been checked. */
static bool object(parser *p, const field *fields, unsigned count, uint64_t *values,
                   uint32_t *seen, irr_config_zone_t *z);
static bool zone_object(parser *p, irr_config_zone_t *z)
{
    uint64_t v[19] = {0}; uint32_t seen = 0;
    if (!object(p, zone_fields, 19, v, &seen, z) || (seen & 511u) != 511u) return false;
    if (v[7] != IRR_CONFIG_OFF && (seen & 7680u) != 7680u) return false;
    if (v[7] == IRR_CONFIG_MOISTURE && (seen & 8192u) == 0) return false;
    z->id=v[0]; z->pc_serial=(uint32_t)v[1]; z->vc_serial=(uint32_t)v[2];
    z->soil_serial=(uint32_t)v[3]; z->outlet=(uint8_t)v[4]; z->plant_count=(uint8_t)v[5];
    z->network=(irr_network_type_t)v[6]; z->policy=(irr_config_policy_t)v[7];
    z->basis=(irr_config_basis_t)v[8]; z->dose_ul=v[9]; z->volume_limit_ul=v[10];
    z->max_runtime_us=(int64_t)v[11]; z->enabled=(seen & (1u<<14)) ? (uint8_t)v[14] : 1u;
    z->manual_dose_ul=(seen & (1u<<15)) ? v[15] : 0u;
    z->manual_basis=(irr_config_basis_t)((seen & (1u<<16)) ? v[16] : 0u);
    z->manual_max_runtime_us=(seen & (1u<<17)) ? (int64_t)v[17] : 0;
    z->soil_calibration_revision=(seen & (1u<<18)) ? (uint32_t)v[18] : 0u;
    return true;
}
static bool object(parser *p, const field *fields, unsigned count, uint64_t *values,
                   uint32_t *seen, irr_config_zone_t *z)
{
    if (!take(p, '{')) return false;
    if (take(p, '}')) return true;
    do {
        if (!take(p, '"')) return false;
        const char *key = p->p;
        while (p->p < p->end && *p->p != '"') {
            if (*p->p == '\\' || (unsigned char)*p->p < 32) return false;
            ++p->p;
        }
        size_t n = (size_t)(p->p - key);
        if (p->p == p->end) return false;
        ++p->p;
        unsigned i;
        for (i=0; i<count; ++i)
            if (strlen(fields[i].name)==n && memcmp(key,fields[i].name,n)==0) break;
        if (i==count || (*seen & (1u<<i)) != 0 || !take(p, ':')) return false;
        *seen |= 1u<<i;
        if (fields == zone_fields && (i == 12 || i == 13)) {
            uint64_t v[15]={0}; uint32_t mask=0;
            const field *f = i==12 ? recurrence_fields : moisture_fields;
            const unsigned fcount = i==12 ? 15u : 9u;
            if (!object(p,f,fcount,v,&mask,NULL) || (mask & 255u) != 255u) return false;
            if (i==12) {
                z->recurrence.kind=(irr_recur_kind_t)v[0]; z->recurrence.weekday_mask=(uint8_t)v[1];
                z->recurrence.n_days=(uint16_t)v[2]; z->recurrence.day_of_month=(uint8_t)v[3];
                z->recurrence.anchor_epoch=(int64_t)v[4]; z->recurrence.hour=(uint8_t)v[5];
                z->recurrence.minute=(uint8_t)v[6]; z->recurrence.window_minutes=(uint16_t)v[7];
                z->recurrence.start_count=(uint8_t)((mask & (1u<<8)) ? v[8] : 0u);
                z->recurrence.extra_hour[0]=(uint8_t)((mask & (1u<<9)) ? v[9] : 0u);
                z->recurrence.extra_minute[0]=(uint8_t)((mask & (1u<<10)) ? v[10] : 0u);
                z->recurrence.extra_hour[1]=(uint8_t)((mask & (1u<<11)) ? v[11] : 0u);
                z->recurrence.extra_minute[1]=(uint8_t)((mask & (1u<<12)) ? v[12] : 0u);
                z->recurrence.extra_hour[2]=(uint8_t)((mask & (1u<<13)) ? v[13] : 0u);
                z->recurrence.extra_minute[2]=(uint8_t)((mask & (1u<<14)) ? v[14] : 0u);
            } else {
                z->moisture.daily_cap_ul=v[0]; z->moisture.campaign_cap_ul=v[1];
                z->moisture.dry_threshold_permille=(int32_t)v[2]; z->moisture.wet_threshold_permille=(int32_t)v[3];
                z->moisture.soak_minutes=(uint32_t)v[4];                 z->moisture.max_sample_age_us=(int64_t)v[5];
                z->moisture.sensor_warmup_us=(int64_t)v[6]; z->moisture.max_campaign_doses=(uint32_t)v[7];
                z->moisture.campaign_max_elapsed_s=(uint32_t)v[8];
            }
        } else if (z != NULL && fields != zone_fields && i==1) {
            if (!zone_object(p,z)) return false;
        } else if (!number(p,fields[i].quoted,fields[i].max,&values[i])) return false;
    } while (take(p, ','));
    return take(p, '}');
}

static bool append(size_t *n, const char *format, ...)
{
    if (*n >= sizeof(output)) return false;
    va_list args; va_start(args, format);
    int used=vsnprintf(output+*n,sizeof(output)-*n,format,args); va_end(args);
    if (used<0 || (size_t)used>=sizeof(output)-*n) { *n=sizeof(output); return false; }
    *n+=(size_t)used; return true;
}
static void envelope(size_t *n)
{
    append(n,"\"available\":%s,\"ready\":%s,\"durable\":%s,\"revision\":\"%"PRIu64"\",\"effective_revision\":\"%"PRIu64"\"",
        available?"true":"false",available&&scratch.ready?"true":"false",
        irr_wc_configuration_attached()&&source.durable?"true":"false",scratch.revision,effective);
}
static void respond(irr_http_response_t *resp,int status,size_t n)
{
    if (n>=sizeof(output)) {
        static const char error[]="{\"error\":\"response_overflow\",\"ready\":false}";
        irr_http_respond_json(resp,503,error,sizeof(error)-1); return;
    }
    irr_http_respond_json(resp,status,output,n);
}
static void failure(irr_http_response_t *resp,irr_config_status_t code)
{
    static const char *names[]={"ok","invalid","not_ready","stale","not_found","capacity","exhausted","busy","full","io"};
    static const int statuses[]={200,400,503,409,404,507,507,409,507,503};
    if ((unsigned)code>=sizeof(statuses)/sizeof(statuses[0])) code=IRR_CONFIG_IO;
    read_state(); size_t n=0; append(&n,"{\"error\":\"%s\",",names[code]);
    envelope(&n); append(&n,"}"); respond(resp,statuses[code],n);
}
static void serialize_zone(size_t *n,const irr_config_zone_t *z,bool include_derived_moisture)
{
    append(n,"{\"id\":\"%"PRIu64"\",\"pc_serial\":%"PRIu32",\"vc_serial\":%"PRIu32",\"soil_serial\":%"PRIu32",\"soil_calibration_revision\":\"%"PRIu32"\",\"outlet\":%u,\"plant_count\":%u,\"network\":%u,\"policy\":%u,\"basis\":%u,\"dose_ul\":\"%"PRIu64"\",\"volume_limit_ul\":\"%"PRIu64"\",\"max_runtime_us\":\"%"PRId64"\",\"enabled\":%u,\"manual_dose_ul\":\"%"PRIu64"\",\"manual_basis\":%u,\"manual_max_runtime_us\":\"%"PRId64"\",",
        z->id,z->pc_serial,z->vc_serial,z->soil_serial,z->soil_calibration_revision,z->outlet,z->plant_count,
        (unsigned)z->network,(unsigned)z->policy,(unsigned)z->basis,z->dose_ul,z->volume_limit_ul,z->max_runtime_us,
        (unsigned)z->enabled,z->manual_dose_ul,(unsigned)z->manual_basis,z->manual_max_runtime_us);
    const irr_recurrence_t *r=&z->recurrence;
    append(n,"\"recurrence\":{\"kind\":%u,\"weekday_mask\":%u,\"n_days\":%u,\"day_of_month\":%u,\"anchor_epoch\":\"%"PRId64"\",\"hour\":%u,\"minute\":%u,\"window_minutes\":%u,\"start_count\":%u,\"extra_hour_1\":%u,\"extra_minute_1\":%u,\"extra_hour_2\":%u,\"extra_minute_2\":%u,\"extra_hour_3\":%u,\"extra_minute_3\":%u},",
        (unsigned)r->kind,r->weekday_mask,r->n_days,r->day_of_month,r->anchor_epoch,r->hour,r->minute,r->window_minutes,
        (unsigned)r->start_count,r->extra_hour[0],r->extra_minute[0],r->extra_hour[1],r->extra_minute[1],r->extra_hour[2],r->extra_minute[2]);
    const irr_moisture_config_t *m=&z->moisture;
    if(include_derived_moisture)
        append(n,"\"moisture\":{\"dose_ul\":\"%"PRIu64"\",\"daily_cap_ul\":\"%"PRIu64"\",\"campaign_cap_ul\":\"%"PRIu64"\",\"dry_threshold_permille\":%"PRId32",\"wet_threshold_permille\":%"PRId32",\"soak_minutes\":%"PRIu32",\"max_sample_age_us\":\"%"PRId64"\",\"sensor_warmup_us\":\"%"PRId64"\",\"max_campaign_doses\":%"PRIu32",\"campaign_max_elapsed_s\":\"%"PRIu32"\"}}",
            m->dose_ul,m->daily_cap_ul,m->campaign_cap_ul,m->dry_threshold_permille,m->wet_threshold_permille,m->soak_minutes,m->max_sample_age_us,m->sensor_warmup_us,m->max_campaign_doses,m->campaign_max_elapsed_s);
    else
        append(n,"\"moisture\":{\"daily_cap_ul\":\"%"PRIu64"\",\"campaign_cap_ul\":\"%"PRIu64"\",\"dry_threshold_permille\":%"PRId32",\"wet_threshold_permille\":%"PRId32",\"soak_minutes\":%"PRIu32",\"max_sample_age_us\":\"%"PRId64"\",\"sensor_warmup_us\":\"%"PRId64"\",\"max_campaign_doses\":%"PRIu32",\"campaign_max_elapsed_s\":\"%"PRIu32"\"}}",
            m->daily_cap_ul,m->campaign_cap_ul,m->dry_threshold_permille,m->wet_threshold_permille,m->soak_minutes,m->max_sample_age_us,m->sensor_warmup_us,m->max_campaign_doses,m->campaign_max_elapsed_s);
}
static void export_hex(char out[2u*IRR_SHA256_BYTES+1u],const uint8_t digest[IRR_SHA256_BYTES])
{
    static const char digits[]="0123456789abcdef";
    for(unsigned i=0;i<IRR_SHA256_BYTES;++i) {
        out[2u*i]=digits[digest[i]>>4]; out[2u*i+1u]=digits[digest[i]&15u];
    }
    out[2u*IRR_SHA256_BYTES]='\0';
}
void irr_wc_configuration_export(const irr_http_request_t *req,irr_http_response_t *resp)
{
    if(strcmp(req->method,"GET")!=0 || req->query[0]!='\0') { failure(resp,IRR_CONFIG_INVALID); return; }
    read_state();
    if(!available || !scratch.ready) { failure(resp,IRR_CONFIG_NOT_READY); return; }
    uint8_t digest[IRR_SHA256_BYTES]; char identity[2u*IRR_SHA256_BYTES+1u];
    if(!irr_config_snapshot_digest(&scratch,digest)) { failure(resp,IRR_CONFIG_NOT_READY); return; }
    export_hex(identity,digest);
    size_t n=0;
    append(&n,"{\"format\":\"irr.config.export\",\"schema\":1,\"units\":\"ul_us\",\"source_revision\":\"%"PRIu64"\",\"source_highwater\":\"%"PRIu64"\",\"identity\":\"%s\",\"expected_revision\":\"%"PRIu64"\",\"zones\":[",
        scratch.revision,scratch.highwater,identity,scratch.revision);
    uint64_t previous=0;
    for(uint32_t i=0;i<scratch.count;++i) {
        const irr_config_zone_t *selected=NULL;
        for(uint32_t j=0;j<scratch.count;++j) {
            const irr_config_zone_t *z=&scratch.zones[j];
            if(z->id>previous && (selected==NULL || z->id<selected->id)) selected=z;
        }
        if(selected==NULL) { failure(resp,IRR_CONFIG_NOT_READY); return; }
        if(i!=0) append(&n,",");
        serialize_zone(&n,selected,false); previous=selected->id;
    }
    append(&n,"]}"); respond(resp,200,n);
}
void irr_wc_configuration_status(const irr_http_request_t *req,irr_http_response_t *resp)
{
    if (req->query[0]!='\0') { failure(resp,IRR_CONFIG_INVALID); return; }
    read_state(); size_t n=0; append(&n,"{"); envelope(&n);
    append(&n,",\"attached\":%s,\"count\":%"PRIu32"}",
        irr_wc_configuration_attached()?"true":"false",scratch.count); respond(resp,200,n);
}
void irr_wc_configuration_zones(const irr_http_request_t *req,irr_http_response_t *resp)
{
    uint64_t v[3]={0,4,0}; unsigned seen=0; const char *p=req->query;
    const char *keys[]={"offset","limit","expected_revision"};
    while (*p!='\0') {
        const char *key=p; while (*p!='\0' && *p!='=') ++p;
        if (*p!='=') { failure(resp,IRR_CONFIG_INVALID); return; }
        unsigned i; for(i=0;i<3;++i) if ((size_t)(p-key)==strlen(keys[i]) && memcmp(key,keys[i],(size_t)(p-key))==0) break;
        if(i==3 || (seen&(1u<<i))!=0) { failure(resp,IRR_CONFIG_INVALID); return; }
        seen|=1u<<i; const char *value=++p; while(*p!='\0' && *p!='&') ++p;
        uint64_t max=i==0?UINT32_MAX:i==1?4:UINT64_MAX;
        if(!decimal(value,(size_t)(p-value),max,&v[i]) || (*p=='&' && p[1]=='\0')) { failure(resp,IRR_CONFIG_INVALID); return; }
        if(*p=='&') ++p;
    }
    if(v[1]==0 || (v[0]!=0 && (seen&4u)==0)) { failure(resp,IRR_CONFIG_INVALID); return; }
    read_state();
    if(!available) { failure(resp,IRR_CONFIG_NOT_READY); return; }
    if((seen&4u)!=0 && v[2]!=scratch.revision) { failure(resp,IRR_CONFIG_STALE); return; }
    if(v[0]>scratch.count) { failure(resp,IRR_CONFIG_INVALID); return; }
    uint32_t end=(uint32_t)v[0]+(uint32_t)v[1]; if(end>scratch.count) end=scratch.count;
    size_t n=0; append(&n,"{"); envelope(&n);
    append(&n,",\"total\":%"PRIu32",\"offset\":%"PRIu64",\"next_offset\":",scratch.count,v[0]);
    if(end<scratch.count) append(&n,"%"PRIu32,end); else append(&n,"null");
    append(&n,",\"zones\":[");
    for(uint32_t i=(uint32_t)v[0];i<end;++i) { if(i!=v[0]) append(&n,","); serialize_zone(&n,&scratch.zones[i],true); }
    append(&n,"]}"); respond(resp,200,n);
}
static void mutation(const irr_http_request_t *req,irr_http_response_t *resp,unsigned action)
{
    const bool remove = action == 1;
    static const field upsert_fields[]={{"expected_revision",UINT64_MAX,true},{"zone",0,false}};
    static const field delete_fields[]={{"expected_revision",UINT64_MAX,true},{"id",UINT64_MAX,true}};
    irr_config_zone_t z; memset(&z,0,sizeof(z)); uint64_t v[2]={0}; uint32_t seen=0;
    if(strcmp(req->method,"POST")!=0 || req->query[0]!='\0' ||
       req->body_too_large || req->body_len>IRR_HTTP_MAX_BODY) {
        failure(resp,IRR_CONFIG_INVALID); return;
    }
    parser p={(const char *)req->body,(const char *)req->body+req->body_len};
    if(!object(&p,remove?delete_fields:upsert_fields,2,v,&seen,remove?NULL:&z) || seen!=3) {
        failure(resp,IRR_CONFIG_INVALID); return;
    }
    ws(&p); if(p.p!=p.end || (remove && v[1]==0)) { failure(resp,IRR_CONFIG_INVALID); return; }
    if(!irr_wc_configuration_attached()) { failure(resp,IRR_CONFIG_NOT_READY); return; }
    if(action == 2) {
        if(source.validate == NULL) { failure(resp,IRR_CONFIG_NOT_READY); return; }
        irr_config_validation_t result = {0};
        irr_config_status_t status = source.validate(source.ctx, &z, v[0], &result);
        if(status != IRR_CONFIG_OK) { failure(resp,status); return; }
        if(result.field == NULL || result.reason == NULL || result.revision != v[0]) {
            failure(resp,IRR_CONFIG_NOT_READY); return;
        }
        size_t n=0;
        append(&n,"{\"revision\":\"%"PRIu64"\",\"valid\":%s,\"field\":\"%s\",\"reason\":\"%s\",\"permission\":false,\"reservation\":false,\"normalized_candidate\":",
            result.revision,result.valid?"true":"false",result.field,result.reason);
        if(result.valid) serialize_zone(&n,&result.normalized_candidate,true); else append(&n,"null");
        append(&n,",\"effective_dose_ul\":");
        if(result.valid) append(&n,"\"%"PRIu64"\"",result.effective_dose_ul); else append(&n,"null");
        append(&n,"}"); respond(resp,200,n); return;
    }
    uint64_t id=v[1],revision=0;
    irr_config_status_t status=remove?source.remove(source.ctx,id,v[0],&revision):source.upsert(source.ctx,&z,v[0],&id,&revision);
    if(status!=IRR_CONFIG_OK) { failure(resp,status); return; }
    read_state(); size_t n=0; append(&n,"{"); envelope(&n);
    append(&n,",\"id\":\"%"PRIu64"\",\"committed_revision\":\"%"PRIu64"\"}",id,revision);
    respond(resp,200,n);
}
void irr_wc_configuration_upsert(const irr_http_request_t *req,irr_http_response_t *resp) { mutation(req,resp,0); }
void irr_wc_configuration_delete(const irr_http_request_t *req,irr_http_response_t *resp) { mutation(req,resp,1); }
void irr_wc_configuration_validate(const irr_http_request_t *req,irr_http_response_t *resp) { mutation(req,resp,2); }

static bool selected_query(const irr_http_request_t *req, uint64_t v[2])
{
    unsigned seen=0;
    const char *p=req->query;
    const char *keys[]={"zone_id","expected_revision"};
    if (strcmp(req->method,"GET")!=0 || req->body_len!=0 || req->body_too_large) {
        return false;
    }
    while (*p!='\0') {
        const char *key=p; while (*p!='\0' && *p!='=') ++p;
        if (*p!='=') return false;
        unsigned i; for(i=0;i<2;++i)
            if ((size_t)(p-key)==strlen(keys[i]) && memcmp(key,keys[i],(size_t)(p-key))==0) break;
        if(i==2 || (seen&(1u<<i))!=0) return false;
        seen|=1u<<i; const char *value=++p; while(*p!='\0' && *p!='&') ++p;
        if(!decimal(value,(size_t)(p-value),UINT64_MAX,&v[i]) || (*p=='&' && p[1]=='\0')) {
            return false;
        }
        if(*p=='&') ++p;
    }
    return seen==3 && v[0]!=0;
}

/* Compare fields, not object representation: padding is not configuration. */
static bool same_zone(const irr_config_zone_t *a, const irr_config_zone_t *b)
{
    const irr_recurrence_t *x=&a->recurrence, *y=&b->recurrence;
    const irr_moisture_config_t *m=&a->moisture, *n=&b->moisture;
    if(a->id!=b->id || a->pc_serial!=b->pc_serial || a->vc_serial!=b->vc_serial ||
       a->soil_serial!=b->soil_serial || a->soil_calibration_revision!=b->soil_calibration_revision ||
       a->outlet!=b->outlet || a->outlet_mask!=b->outlet_mask || a->plant_count!=b->plant_count ||
       a->enabled!=b->enabled || a->network!=b->network || a->policy!=b->policy ||
       a->basis!=b->basis || a->dose_ul!=b->dose_ul || a->max_runtime_us!=b->max_runtime_us ||
       a->volume_limit_ul!=b->volume_limit_ul || a->manual_dose_ul!=b->manual_dose_ul ||
       a->manual_basis!=b->manual_basis || a->manual_max_runtime_us!=b->manual_max_runtime_us ||
       x->kind!=y->kind || x->weekday_mask!=y->weekday_mask || x->n_days!=y->n_days ||
       x->day_of_month!=y->day_of_month || x->anchor_epoch!=y->anchor_epoch ||
       x->hour!=y->hour || x->minute!=y->minute || x->window_minutes!=y->window_minutes ||
       x->start_count!=y->start_count || m->dose_ul!=n->dose_ul ||
       m->daily_cap_ul!=n->daily_cap_ul || m->campaign_cap_ul!=n->campaign_cap_ul ||
       m->dry_threshold_permille!=n->dry_threshold_permille ||
       m->wet_threshold_permille!=n->wet_threshold_permille || m->soak_minutes!=n->soak_minutes ||
       m->max_sample_age_us!=n->max_sample_age_us || m->sensor_warmup_us!=n->sensor_warmup_us ||
       m->max_campaign_doses!=n->max_campaign_doses ||
       m->campaign_max_elapsed_s!=n->campaign_max_elapsed_s) return false;
    for(unsigned i=0;i<3;++i)
        if(x->extra_hour[i]!=y->extra_hour[i] || x->extra_minute[i]!=y->extra_minute[i]) return false;
    return true;
}

void irr_wc_configuration_explain(const irr_http_request_t *req,irr_http_response_t *resp)
{
    uint64_t v[2]={0};
    if(!selected_query(req,v)) { failure(resp,IRR_CONFIG_INVALID); return; }
    if(source.explain==NULL) { failure(resp,IRR_CONFIG_NOT_READY); return; }
    irr_ccu_config_explanation_t result={0};
    irr_config_status_t code=source.explain(source.ctx,v[0],v[1],&result);
    if(code!=IRR_CONFIG_OK) { failure(resp,code); return; }
    if(result.zone_id!=v[0] || result.revision!=v[1] || result.effective_revision!=v[1]) {
        failure(resp,IRR_CONFIG_NOT_READY); return;
    }
    read_state();
    const irr_config_zone_t *saved=NULL;
    if(available && scratch.ready && scratch.revision==v[1] && effective==v[1]) {
        for(uint32_t i=0;i<scratch.count;++i) {
            if(scratch.zones[i].id!=v[0]) continue;
            if(saved!=NULL) { failure(resp,IRR_CONFIG_NOT_READY); return; }
            saved=&scratch.zones[i];
        }
    }
    if(saved==NULL || !same_zone(&result.zone,saved) ||
       (unsigned)result.zone.policy>(unsigned)IRR_CONFIG_MOISTURE) {
        failure(resp,IRR_CONFIG_NOT_READY); return;
    }
    const bool active=result.zone.policy!=IRR_CONFIG_OFF;
    const bool moisture=result.zone.policy==IRR_CONFIG_MOISTURE;
    const uint32_t cap=result.zone.moisture.campaign_max_elapsed_s;
    const int64_t observed=result.observed_local_epoch_s, start=result.campaign_start_local_epoch_s;
    bool evidence_valid=false;
    switch(result.elapsed_status) {
    case 0:
        evidence_valid=result.elapsed_s==0 && observed==0 && start==0;
        break;
    case 1:
        evidence_valid=moisture && cap==0 && result.elapsed_s==0 && observed==0 && start==0;
        break;
    case 2:
        evidence_valid=moisture && cap!=0 && result.elapsed_s==0 && observed==0 && start==0;
        break;
    case 3:
        evidence_valid=moisture && cap!=0 && result.elapsed_s==0 && start==0 &&
            observed>0 && observed<=IRR_MOISTURE_EPOCH_MAX;
        break;
    case 4:
        evidence_valid=moisture && cap!=0 && observed>0 && observed<=IRR_MOISTURE_EPOCH_MAX &&
            start>0 && start<=IRR_MOISTURE_EPOCH_MAX &&
            result.elapsed_s==(observed>start ? observed-start : 0);
        break;
    default: break;
    }
    if(!evidence_valid) { failure(resp,IRR_CONFIG_NOT_READY); return; }
    const char *stored=active?"stored":"inactive";
    size_t n=0;
    append(&n,"{\"zone_id\":\"%"PRIu64"\",\"revision\":\"%"PRIu64"\",\"effective_revision\":\"%"PRIu64"\",\"zone\":",
        result.zone_id,result.revision,result.effective_revision);
    serialize_zone(&n,saved,true);
    append(&n,",\"recurrence_role\":\"%s\",\"plant_multiplier\":%"PRIu32",\"effective_dose_ul\":\"%"PRIu64"\",\"permission\":false,\"classifications\":{\"identity\":\"stored\",\"binding\":\"stored\",\"policy\":\"stored\",\"recurrence\":\"%s\",\"dose\":\"%s\",\"effective_dose\":\"%s\",\"moisture_dose\":\"%s\",\"runtime\":\"%s\",\"ceiling\":\"%s\",\"soil_binding\":\"%s\",\"presence_history\":\"unsupported\"}",
        !active?"inactive":moisture?"moisture_eligibility_only":"configured_schedule",
        result.plant_multiplier,result.effective_dose_ul,stored,stored,active?"derived":"inactive",
        moisture?"derived":"inactive",stored,stored,moisture?"stored":"inactive");
    static const char *elapsed_status[]={"runtime_unavailable","disabled","clock_unavailable","start_unknown","known"};
    append(&n,",\"moisture_elapsed_cap\":{\"time_basis\":\"controller_local_civil\",\"status\":\"%s\",\"cap_s\":",elapsed_status[result.elapsed_status]);
    if(moisture) append(&n,"\"%"PRIu32"\"",result.zone.moisture.campaign_max_elapsed_s); else append(&n,"null");
    append(&n,",\"elapsed_s\":");
    if(result.elapsed_status==4) append(&n,"\"%"PRId64"\"",result.elapsed_s); else append(&n,"null");
    append(&n,",\"observed_local_epoch_s\":");
    if(result.elapsed_status>=3 && result.observed_local_epoch_s>0)
        append(&n,"\"%"PRId64"\"",result.observed_local_epoch_s); else append(&n,"null");
    append(&n,",\"campaign_start_local_epoch_s\":");
    if(result.elapsed_status==4 && result.campaign_start_local_epoch_s>0)
        append(&n,"\"%"PRId64"\"",result.campaign_start_local_epoch_s); else append(&n,"null");
    append(&n,"}}");
    respond(resp,200,n);
}

void irr_wc_configuration_preview(const irr_http_request_t *req,irr_http_response_t *resp)
{
    uint64_t v[2]={0};
    if(!selected_query(req,v)) { failure(resp,IRR_CONFIG_INVALID); return; }
    if(source.preview==NULL) { failure(resp,IRR_CONFIG_NOT_READY); return; }
    irr_ccu_policy_preview_t result={0};
    irr_config_status_t code=source.preview(source.ctx,v[0],v[1],&result);
    if(code!=IRR_CONFIG_OK) { failure(resp,code); return; }
    static const char *reasons[]={"occurrence_available","invalid_clock","off",
        "moisture_no_scheduled_dose","pending_scan","no_occurrence"};
    if((unsigned)result.reason>=sizeof(reasons)/sizeof(reasons[0]) ||
       result.zone_id!=v[0] || result.effective_revision!=v[1]) {
        failure(resp,IRR_CONFIG_NOT_READY); return;
    }
    size_t n=0;
    append(&n,"{\"zone_id\":\"%"PRIu64"\",\"revision\":\"%"PRIu64"\",\"effective_revision\":\"%"PRIu64"\",\"policy\":%u,\"eligibility_only\":true,\"permission\":false,\"reason\":\"%s\",\"occurrence_utc_epoch_s\":",
        result.zone_id,result.revision,result.effective_revision,(unsigned)result.policy,reasons[result.reason]);
    if(result.has_occurrence) append(&n,"\"%"PRId64"\"",result.occurrence_utc_epoch_s);
    else append(&n,"null");
    append(&n,",\"window_close_utc_epoch_s\":");
    if(result.has_occurrence) append(&n,"\"%"PRId64"\"",result.window_close_utc_epoch_s);
    else append(&n,"null");
    append(&n,"}"); respond(resp,200,n);
}

#define IMPORT_IDENTITY_BYTES 32u
typedef struct {
    uint64_t source_revision, source_highwater, expected_revision;
    uint8_t identity[IMPORT_IDENTITY_BYTES];
    uint32_t count;
    irr_config_zone_t zones[IRR_CONFIG_SERVICE_MAX_ZONES];
} import_document_t;
static import_document_t import_document;
static const char *const import_keys[]={"format","schema","units","source_revision",
    "source_highwater","identity","expected_revision","zones"};
typedef enum { IMPORT_PARSE_OK, IMPORT_PARSE_INVALID, IMPORT_PARSE_TOO_MANY } import_parse_t;

static bool import_string(parser *p, const char **text, size_t *length)
{
    ws(p);
    if (p->p == p->end || *p->p != '"') return false;
    ++p->p; const char *start = p->p;
    while (p->p < p->end && *p->p != '"') {
        if (*p->p == '\\' || (unsigned char)*p->p < 32) return false;
        ++p->p;
    }
    if (p->p == p->end) return false;
    *text = start; *length = (size_t)(p->p - start); ++p->p; return true;
}
static bool import_exact(parser *p, const char *expected)
{
    const char *text; size_t length;
    return import_string(p, &text, &length) && strlen(expected) == length &&
        memcmp(text, expected, length) == 0;
}
static unsigned import_hex_digit(char c)
{
    if (c >= '0' && c <= '9') return (unsigned)(c - '0');
    if (c >= 'a' && c <= 'f') return (unsigned)(c - 'a' + 10u);
    return 16u;
}
static bool import_identity(parser *p, uint8_t out[IMPORT_IDENTITY_BYTES])
{
    const char *text; size_t length;
    if (!import_string(p, &text, &length) || length != 2u * IMPORT_IDENTITY_BYTES) return false;
    for (size_t i = 0; i < IMPORT_IDENTITY_BYTES; ++i) {
        unsigned hi = import_hex_digit(text[2u * i]), lo = import_hex_digit(text[2u * i + 1u]);
        if (hi > 15u || lo > 15u) return false;
        out[i] = (uint8_t)((hi << 4) | lo);
    }
    return true;
}
static bool import_zones(parser *p, bool *too_many)
{
    *too_many = false;
    if (!take(p, '[')) return false;
    import_document.count = 0;
    if (take(p, ']')) return true;
    do {
        if (import_document.count == IRR_CONFIG_SERVICE_MAX_ZONES) {
            *too_many = true; return false;
        }
        irr_config_zone_t *zone = &import_document.zones[import_document.count];
        memset(zone, 0, sizeof(*zone));
        if (!zone_object(p, zone)) return false;
        ++import_document.count;
    } while (take(p, ','));
    return take(p, ']');
}
static import_parse_t import_parse(parser *p, const char **reason)
{
    if (!take(p, '{')) return IMPORT_PARSE_INVALID;
    uint32_t seen = 0;
    if (!take(p, '}')) {
        do {
            const char *key; size_t length;
            if (!import_string(p, &key, &length) || !take(p, ':')) return IMPORT_PARSE_INVALID;
            unsigned i;
            for (i = 0; i < 8u; ++i)
                if (strlen(import_keys[i]) == length &&
                    memcmp(key, import_keys[i], length) == 0) break;
            if (i == 8u || (seen & (1u << i)) != 0) return IMPORT_PARSE_INVALID;
            seen |= 1u << i;
            if (i == 0u) {
                if (!import_exact(p, "irr.config.export")) {
                    *reason = "foreign_format"; return IMPORT_PARSE_INVALID;
                }
            } else if (i == 1u) {
                uint64_t schema = 0;
                if (!number(p, false, UINT64_MAX, &schema)) return IMPORT_PARSE_INVALID;
                if (schema != 1u) { *reason = "unsupported_schema"; return IMPORT_PARSE_INVALID; }
            } else if (i == 2u) {
                if (!import_exact(p, "ul_us")) {
                    *reason = "unsupported_units"; return IMPORT_PARSE_INVALID;
                }
            } else if (i == 3u) {
                if (!number(p, true, UINT64_MAX, &import_document.source_revision))
                    return IMPORT_PARSE_INVALID;
            } else if (i == 4u) {
                if (!number(p, true, UINT64_MAX, &import_document.source_highwater))
                    return IMPORT_PARSE_INVALID;
            } else if (i == 5u) {
                if (!import_identity(p, import_document.identity)) return IMPORT_PARSE_INVALID;
            } else if (i == 6u) {
                if (!number(p, true, UINT64_MAX, &import_document.expected_revision))
                    return IMPORT_PARSE_INVALID;
            } else {
                bool too_many = false;
                if (!import_zones(p, &too_many)) {
                    if (too_many) { *reason = "too_many_zones"; return IMPORT_PARSE_TOO_MANY; }
                    return IMPORT_PARSE_INVALID;
                }
            }
        } while (take(p, ','));
        if (!take(p, '}')) return IMPORT_PARSE_INVALID;
    }
    ws(p);
    if (p->p != p->end || seen != 0xffu) return IMPORT_PARSE_INVALID;
    return IMPORT_PARSE_OK;
}
static bool import_identity_matches(void)
{
    irr_config_snapshot_t snapshot;
    memset(&snapshot, 0, sizeof(snapshot));
    snapshot.valid = true; snapshot.ready = true;
    snapshot.revision = import_document.source_revision;
    snapshot.highwater = import_document.source_highwater;
    snapshot.count = import_document.count;
    for (uint32_t i = 0; i < import_document.count; ++i)
        snapshot.zones[i] = import_document.zones[i];
    uint8_t digest[IRR_SHA256_BYTES];
    return irr_config_snapshot_digest(&snapshot, digest) &&
        memcmp(digest, import_document.identity, sizeof(digest)) == 0;
}
static void serialize_diff(size_t *n,const irr_config_diff_t *diff)
{
    append(n,"\"diff\":{\"added_count\":%"PRIu32",\"removed_count\":%"PRIu32",\"changed_count\":%"PRIu32",\"added\":[",
        diff->added_count,diff->removed_count,diff->changed_count);
    for(uint32_t i=0;i<diff->added_count;++i)
        append(n,"%s\"%"PRIu64"\"",i==0u?"":",",diff->added[i]);
    append(n,"],\"removed\":[");
    for(uint32_t i=0;i<diff->removed_count;++i)
        append(n,"%s\"%"PRIu64"\"",i==0u?"":",",diff->removed[i]);
    append(n,"],\"changed\":[");
    for(uint32_t i=0;i<diff->changed_count;++i) {
        const irr_config_diff_change_t *change=&diff->changed[i];
        append(n,"%s{\"id\":\"%"PRIu64"\",\"fields\":[",i==0u?"":",",change->id);
        bool first=true;
        for(unsigned field=0;field<IRR_CONFIG_DIFF_FIELD_COUNT;++field) {
            if((change->fields&(1u<<field))==0u) continue;
            const char *name=irr_config_diff_field_name(field);
            if(name==NULL) continue;
            append(n,first?"\"%s\"":",\"%s\"",name); first=false;
        }
        append(n,"]}");
    }
    append(n,"]}");
}
static void import_outcome(irr_http_response_t *resp, bool valid, bool have_revision,
                           uint64_t revision, const char *field, const char *reason,
                           uint32_t count, const char *identity,
                           const irr_config_diff_t *diff)
{
    size_t n = 0;
    append(&n, "{");
    if (have_revision) append(&n, "\"revision\":\"%"PRIu64"\",", revision);
    append(&n, "\"valid\":%s,\"field\":\"%s\",\"reason\":\"%s\",\"count\":%"PRIu32
        ",\"permission\":false,\"reservation\":false,\"identity\":\"%s\"",
        valid ? "true" : "false", field, reason, count, identity);
    if (diff != NULL) { append(&n, ","); serialize_diff(&n, diff); }
    append(&n, "}");
    respond(resp, 200, n);
}

/* Transport note: the host/simulator body cap is IRR_HTTP_MAX_BODY (32 KiB).
 * A full 36-zone export fits; the parser and endpoints reject larger bodies
 * without growing any per-zone or unbounded allocation. */
void irr_wc_configuration_import_validate(const irr_http_request_t *req,irr_http_response_t *resp)
{
    if (strcmp(req->method, "POST") != 0 || req->query[0] != '\0' ||
        req->body_too_large || req->body_len > IRR_HTTP_MAX_BODY) {
        failure(resp, IRR_CONFIG_INVALID); return;
    }
    memset(&import_document, 0, sizeof(import_document));
    parser p = {(const char *)req->body, (const char *)req->body + req->body_len};
    const char *reason = "invalid_document";
    import_parse_t parsed = import_parse(&p, &reason);
    if (parsed != IMPORT_PARSE_OK) {
        import_outcome(resp, false, false, 0, "import", reason, 0, "not_checked", NULL);
        return;
    }
    if (!irr_wc_configuration_attached() || source.import_validate == NULL) {
        failure(resp, IRR_CONFIG_NOT_READY); return;
    }
    read_state();
    if (!available) { failure(resp, IRR_CONFIG_NOT_READY); return; }
    if (import_document.expected_revision != scratch.revision) {
        failure(resp, IRR_CONFIG_STALE); return;
    }
    irr_config_import_validation_t result = {0};
    irr_config_status_t status = source.import_validate(source.ctx, import_document.zones,
        import_document.count, import_document.expected_revision, &result);
    if (status != IRR_CONFIG_OK) { failure(resp, status); return; }
    if (result.revision != import_document.expected_revision ||
        result.count != import_document.count) {
        failure(resp, IRR_CONFIG_NOT_READY); return;
    }
    if (!result.valid) {
        import_outcome(resp, false, true, result.revision,
            result.field != NULL ? result.field : "import",
            result.reason != NULL ? result.reason : "invalid_document",
            result.count, "not_checked", NULL);
        return;
    }
    if (!import_identity_matches()) {
        import_outcome(resp, false, true, result.revision, "identity",
            "identity_mismatch", result.count, "mismatch", NULL);
        return;
    }
    import_outcome(resp, true, true, result.revision, "import", "valid",
        result.count, "digest_match", &result.diff);
}

/* Busy is an owner refusal for an apply, not a revision conflict. */
static void apply_failure(irr_http_response_t *resp,irr_config_status_t code)
{
    if (code != IRR_CONFIG_BUSY) { failure(resp,code); return; }
    read_state(); size_t n=0;
    append(&n,"{\"error\":\"busy\","); envelope(&n); append(&n,"}");
    respond(resp,503,n);
}

void irr_wc_configuration_import_apply(const irr_http_request_t *req,irr_http_response_t *resp)
{
    if (strcmp(req->method, "POST") != 0 || req->query[0] != '\0' ||
        req->body_too_large || req->body_len > IRR_HTTP_MAX_BODY) {
        failure(resp, IRR_CONFIG_INVALID); return;
    }
    memset(&import_document, 0, sizeof(import_document));
    parser p = {(const char *)req->body, (const char *)req->body + req->body_len};
    const char *reason = "invalid_document";
    if (import_parse(&p, &reason) != IMPORT_PARSE_OK) {
        failure(resp, IRR_CONFIG_INVALID); return;
    }
    if (!irr_wc_configuration_attached() || source.import_commit == NULL) {
        failure(resp, IRR_CONFIG_NOT_READY); return;
    }
    read_state();
    if (!available || !scratch.ready) { failure(resp, IRR_CONFIG_NOT_READY); return; }
    if (import_document.expected_revision != scratch.revision) {
        failure(resp, IRR_CONFIG_STALE); return;
    }
    if (!import_identity_matches()) { failure(resp, IRR_CONFIG_INVALID); return; }
    uint64_t revision = 0;
    irr_config_status_t status = source.import_commit(source.ctx, import_document.zones,
        import_document.count, import_document.expected_revision, &revision);
    if (status != IRR_CONFIG_OK) { apply_failure(resp, status); return; }
    if (import_document.expected_revision == UINT64_MAX ||
        revision != import_document.expected_revision + 1u) {
        failure(resp, IRR_CONFIG_NOT_READY); return;
    }
    size_t n = 0;
    append(&n, "{\"revision\":\"%"PRIu64"\",\"count\":%"PRIu32
        ",\"committed\":true,\"durable\":%s}",
        revision, import_document.count, source.durable ? "true" : "false");
    respond(resp, 200, n);
}

/* Exactly two members, in any order, each exactly once: a canonical uint64
 * expected revision and the literal typed confirmation. */
static bool reset_parse(parser *p, uint64_t *expected_revision)
{
    if (!take(p, '{')) return false;
    uint32_t seen = 0;
    if (!take(p, '}')) {
        do {
            const char *key; size_t length;
            if (!import_string(p, &key, &length) || !take(p, ':')) return false;
            if (length == 17u && memcmp(key, "expected_revision", length) == 0) {
                if ((seen & 1u) != 0 || !number(p, true, UINT64_MAX, expected_revision))
                    return false;
                seen |= 1u;
            } else if (length == 7u && memcmp(key, "confirm", length) == 0) {
                if ((seen & 2u) != 0 || !import_exact(p, "RESET_IRRIGATION")) return false;
                seen |= 2u;
            } else {
                return false;
            }
        } while (take(p, ','));
        if (!take(p, '}')) return false;
    }
    ws(p);
    return p->p == p->end && seen == 3u;
}

void irr_wc_configuration_import_reset(const irr_http_request_t *req,irr_http_response_t *resp)
{
    if (strcmp(req->method, "POST") != 0 || req->query[0] != '\0' ||
        req->body_too_large || req->body_len > IRR_HTTP_MAX_BODY) {
        failure(resp, IRR_CONFIG_INVALID); return;
    }
    uint64_t expected_revision = 0;
    parser p = {(const char *)req->body, (const char *)req->body + req->body_len};
    if (!reset_parse(&p, &expected_revision)) { failure(resp, IRR_CONFIG_INVALID); return; }
    if (!irr_wc_configuration_attached() || source.import_commit == NULL) {
        failure(resp, IRR_CONFIG_NOT_READY); return;
    }
    read_state();
    if (!available || !scratch.ready) { failure(resp, IRR_CONFIG_NOT_READY); return; }
    if (expected_revision != scratch.revision) { failure(resp, IRR_CONFIG_STALE); return; }
    /* Reuse the one atomic owner import path: an empty candidate replaces the
     * whole set and deletes every zone. Nothing else is written here. */
    uint64_t revision = 0;
    irr_config_status_t status = source.import_commit(source.ctx, NULL, 0,
        expected_revision, &revision);
    if (status != IRR_CONFIG_OK) { apply_failure(resp, status); return; }
    if (expected_revision == UINT64_MAX || revision != expected_revision + 1u) {
        failure(resp, IRR_CONFIG_NOT_READY); return;
    }
    size_t n = 0;
    append(&n, "{\"revision\":\"%"PRIu64"\",\"count\":0,\"committed\":true,\"durable\":%s}",
        revision, source.durable ? "true" : "false");
    respond(resp, 200, n);
}

void irr_wc_configuration_arm(const irr_http_request_t *req,irr_http_response_t *resp)
{
    static const field fields[]={{"expected_revision",UINT64_MAX,true}};
    if(req->query[0]!='\0' || req->body_len>IRR_HTTP_MAX_BODY) { failure(resp,IRR_CONFIG_INVALID); return; }
    parser p={(const char *)req->body,(const char *)req->body+req->body_len};
    uint64_t revision=0; uint32_t seen=0;
    if(!object(&p,fields,1,&revision,&seen,NULL) || seen!=1) { failure(resp,IRR_CONFIG_INVALID); return; }
    ws(&p); if(p.p!=p.end) { failure(resp,IRR_CONFIG_INVALID); return; }
    if(!irr_wc_configuration_attached()) { failure(resp,IRR_CONFIG_NOT_READY); return; }
    if(source.arm==NULL) {
        read_state(); size_t n=0; append(&n,"{\"error\":\"unsupported\","); envelope(&n);
        append(&n,"}"); respond(resp,409,n); return;
    }
    irr_config_status_t result=source.arm(source.ctx,revision);
    if(result!=IRR_CONFIG_OK) { failure(resp,result); return; }
    read_state(); size_t n=0; append(&n,"{"); envelope(&n); append(&n,"}"); respond(resp,200,n);
}
