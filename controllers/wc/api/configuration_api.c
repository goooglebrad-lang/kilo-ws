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
 * The derived moisture dose is read-only. OFF may omit unused policy fields.
 * recurrence: kind, weekday_mask, n_days, day_of_month, anchor_epoch, hour,
 * minute, window_minutes. moisture: daily_cap_ul, campaign_cap_ul,
 * dry_threshold_permille, wet_threshold_permille, soak_minutes,
 * max_sample_age_us, sensor_warmup_us, max_campaign_doses. Numeric bounds below
 * are checked before narrowing; semantic/commissioning bounds belong to owner.
 * GET zones accepts only offset, limit (default/max 4), expected_revision;
 * nonzero offset requires the latter. Query values are unescaped decimals.
 * Unknown/duplicate fields, escapes, fractions, signs and trailing data fail.
 */
#include "controllers/wc/api/configuration_api.h"
#include <inttypes.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

static irr_wc_configuration_source_t source;
/* Serialized owner thread only: overwritten on every request, never authority. */
static irr_config_snapshot_t scratch;
static char output[6144];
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
    {"recurrence",0,false}, {"moisture",0,false}
};
static const field recurrence_fields[] = {
    {"kind",4,false}, {"weekday_mask",127,false}, {"n_days",UINT16_MAX,false},
    {"day_of_month",31,false}, {"anchor_epoch",INT64_MAX,true},
    {"hour",23,false}, {"minute",59,false}, {"window_minutes",UINT16_MAX,false}
};
static const field moisture_fields[] = {
    {"daily_cap_ul",UINT64_MAX,true}, {"campaign_cap_ul",UINT64_MAX,true},
    {"dry_threshold_permille",1000,false}, {"wet_threshold_permille",1000,false},
    {"soak_minutes",UINT32_MAX,false}, {"max_sample_age_us",INT64_MAX,true},
    {"sensor_warmup_us",INT64_MAX,true}, {"max_campaign_doses",UINT32_MAX,false}
};

/* Values stay wide until their declared bounds have been checked. */
static bool object(parser *p, const field *fields, unsigned count, uint64_t *values,
                   uint32_t *seen, irr_config_zone_t *z);
static bool zone_object(parser *p, irr_config_zone_t *z)
{
    uint64_t v[14] = {0}; uint32_t seen = 0;
    if (!object(p, zone_fields, 14, v, &seen, z) || (seen & 511u) != 511u) return false;
    if (v[7] != IRR_CONFIG_OFF && (seen & 7680u) != 7680u) return false;
    if (v[7] == IRR_CONFIG_MOISTURE && (seen & 8192u) == 0) return false;
    z->id=v[0]; z->pc_serial=(uint32_t)v[1]; z->vc_serial=(uint32_t)v[2];
    z->soil_serial=(uint32_t)v[3]; z->outlet=(uint8_t)v[4]; z->plant_count=(uint8_t)v[5];
    z->network=(irr_network_type_t)v[6]; z->policy=(irr_config_policy_t)v[7];
    z->basis=(irr_config_basis_t)v[8]; z->dose_ul=v[9]; z->volume_limit_ul=v[10];
    z->max_runtime_us=(int64_t)v[11]; return true;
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
        if (fields == zone_fields && i >= 12) {
            uint64_t v[8]={0}; uint32_t mask=0;
            const field *f = i==12 ? recurrence_fields : moisture_fields;
            if (!object(p,f,8,v,&mask,NULL) || mask!=255u) return false;
            if (i==12) {
                z->recurrence.kind=(irr_recur_kind_t)v[0]; z->recurrence.weekday_mask=(uint8_t)v[1];
                z->recurrence.n_days=(uint16_t)v[2]; z->recurrence.day_of_month=(uint8_t)v[3];
                z->recurrence.anchor_epoch=(int64_t)v[4]; z->recurrence.hour=(uint8_t)v[5];
                z->recurrence.minute=(uint8_t)v[6]; z->recurrence.window_minutes=(uint16_t)v[7];
            } else {
                z->moisture.daily_cap_ul=v[0]; z->moisture.campaign_cap_ul=v[1];
                z->moisture.dry_threshold_permille=(int32_t)v[2]; z->moisture.wet_threshold_permille=(int32_t)v[3];
                z->moisture.soak_minutes=(uint32_t)v[4]; z->moisture.max_sample_age_us=(int64_t)v[5];
                z->moisture.sensor_warmup_us=(int64_t)v[6]; z->moisture.max_campaign_doses=(uint32_t)v[7];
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
static void serialize_zone(size_t *n,const irr_config_zone_t *z)
{
    append(n,"{\"id\":\"%"PRIu64"\",\"pc_serial\":%"PRIu32",\"vc_serial\":%"PRIu32",\"soil_serial\":%"PRIu32",\"outlet\":%u,\"plant_count\":%u,\"network\":%u,\"policy\":%u,\"basis\":%u,\"dose_ul\":\"%"PRIu64"\",\"volume_limit_ul\":\"%"PRIu64"\",\"max_runtime_us\":\"%"PRId64"\",",
        z->id,z->pc_serial,z->vc_serial,z->soil_serial,z->outlet,z->plant_count,
        (unsigned)z->network,(unsigned)z->policy,(unsigned)z->basis,z->dose_ul,z->volume_limit_ul,z->max_runtime_us);
    const irr_recurrence_t *r=&z->recurrence;
    append(n,"\"recurrence\":{\"kind\":%u,\"weekday_mask\":%u,\"n_days\":%u,\"day_of_month\":%u,\"anchor_epoch\":\"%"PRId64"\",\"hour\":%u,\"minute\":%u,\"window_minutes\":%u},",
        (unsigned)r->kind,r->weekday_mask,r->n_days,r->day_of_month,r->anchor_epoch,r->hour,r->minute,r->window_minutes);
    const irr_moisture_config_t *m=&z->moisture;
    append(n,"\"moisture\":{\"dose_ul\":\"%"PRIu64"\",\"daily_cap_ul\":\"%"PRIu64"\",\"campaign_cap_ul\":\"%"PRIu64"\",\"dry_threshold_permille\":%"PRId32",\"wet_threshold_permille\":%"PRId32",\"soak_minutes\":%"PRIu32",\"max_sample_age_us\":\"%"PRId64"\",\"sensor_warmup_us\":\"%"PRId64"\",\"max_campaign_doses\":%"PRIu32"}}",
        m->dose_ul,m->daily_cap_ul,m->campaign_cap_ul,m->dry_threshold_permille,m->wet_threshold_permille,m->soak_minutes,m->max_sample_age_us,m->sensor_warmup_us,m->max_campaign_doses);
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
    for(uint32_t i=(uint32_t)v[0];i<end;++i) { if(i!=v[0]) append(&n,","); serialize_zone(&n,&scratch.zones[i]); }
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
        if(result.valid) serialize_zone(&n,&result.normalized_candidate); else append(&n,"null");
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
    const bool active=result.zone.policy!=IRR_CONFIG_OFF;
    const bool moisture=result.zone.policy==IRR_CONFIG_MOISTURE;
    const char *stored=active?"stored":"inactive";
    size_t n=0;
    append(&n,"{\"zone_id\":\"%"PRIu64"\",\"revision\":\"%"PRIu64"\",\"effective_revision\":\"%"PRIu64"\",\"zone\":",
        result.zone_id,result.revision,result.effective_revision);
    serialize_zone(&n,&result.zone);
    append(&n,",\"recurrence_role\":\"%s\",\"plant_multiplier\":%"PRIu32",\"effective_dose_ul\":\"%"PRIu64"\",\"permission\":false,\"classifications\":{\"identity\":\"stored\",\"binding\":\"stored\",\"policy\":\"stored\",\"recurrence\":\"%s\",\"dose\":\"%s\",\"effective_dose\":\"%s\",\"moisture_dose\":\"%s\",\"runtime\":\"%s\",\"ceiling\":\"%s\",\"soil_binding\":\"%s\",\"presence_history\":\"unsupported\"}}",
        !active?"inactive":moisture?"moisture_eligibility_only":"configured_schedule",
        result.plant_multiplier,result.effective_dose_ul,stored,stored,active?"derived":"inactive",
        moisture?"derived":"inactive",stored,stored,moisture?"stored":"inactive");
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
