// Requirements: SYS-T-008, SYS-T-009, WC-F-001, WC-F-002
#include "unity.h"
#include "controllers/wc/api/configuration_api.h"
#include "controllers/wc/ccu/ccu_runtime.h"
#include "tests/helpers/shared_owner_fixture.h"
#include <cstring>
#include <string>

using irr::wc::CcuRuntime;
using irr::wc::DeviceRole;
static uint8_t bytes[32768];
static irr_media_t media;
static irr_config_snapshot_t staging;

extern "C" void setUp(void) { irr_wc_configuration_set_source(nullptr); }
extern "C" void tearDown(void) { irr_wc_configuration_set_source(nullptr); }

static bool snapshot(void *ctx, irr_config_snapshot_t *out, uint64_t *effective)
{
    auto &rt=*static_cast<CcuRuntime *>(ctx);
    *effective=rt.effectiveConfigurationRevision();
    return rt.configurationSnapshot(*out);
}
static irr_config_status_t upsert(void *ctx,const irr_config_zone_t *z,uint64_t expected,uint64_t *id,uint64_t *rev)
{
    return static_cast<CcuRuntime *>(ctx)->upsertZoneConfiguration(*z,expected,*id,*rev,0);
}
static irr_config_status_t remove_zone(void *ctx,uint64_t id,uint64_t expected,uint64_t *rev)
{
    return static_cast<CcuRuntime *>(ctx)->deleteZoneConfiguration(id,expected,*rev,0);
}
static bool qualified(void *,const irr_config_zone_t *) { return true; }
static irr_time_us preview_now;
static irr_config_status_t preview(void *ctx,uint64_t id,uint64_t revision,irr_ccu_policy_preview_t *out)
{
    return static_cast<CcuRuntime *>(ctx)->previewZoneConfiguration(id,revision,preview_now,*out);
}
static irr_config_status_t validate_draft(void *ctx,const irr_config_zone_t *z,uint64_t revision,irr_config_validation_t *out)
{
    return static_cast<CcuRuntime *>(ctx)->validateZoneConfiguration(*z,revision,*out);
}
static irr_config_status_t explain(void *ctx,uint64_t id,uint64_t revision,irr_ccu_config_explanation_t *out)
{
    return static_cast<CcuRuntime *>(ctx)->explainZoneConfiguration(id,revision,preview_now,*out);
}
static irr_config_status_t import_validate(void *ctx,const irr_config_zone_t *zones,
    uint32_t count,uint64_t revision,irr_config_import_validation_t *out)
{
    return static_cast<CcuRuntime *>(ctx)->validateImportedConfiguration(
        zones,count,revision,*out);
}
static irr_config_status_t import_commit(void *ctx,const irr_config_zone_t *zones,
    uint32_t count,uint64_t revision,uint64_t *out_revision)
{
    return static_cast<CcuRuntime *>(ctx)->importZoneConfigurationAtomic(
        zones,count,revision,*out_revision,0);
}
static irr_wc_configuration_source_t port(CcuRuntime &rt)
{
    preview_now=0;
    return {&rt,false,snapshot,upsert,remove_zone,nullptr,preview,validate_draft,explain,
        import_validate,nullptr};
}
static irr_wc_configuration_source_t import_port(CcuRuntime &rt)
{
    auto source=port(rt);
    source.import_commit=import_commit;
    return source;
}
static void attach(CcuRuntime &rt,uint32_t size=sizeof(bytes))
{
    auto &c=rt.commissioning();
    TEST_ASSERT_TRUE(c.addDevice(100,DeviceRole::Pc,33));
    TEST_ASSERT_TRUE(c.addDevice(1,DeviceRole::Vc,1));
    TEST_ASSERT_TRUE(c.bindDestination(1,0));
    TEST_ASSERT_TRUE(c.bindZone(1,0,100,1,0));
    std::memset(bytes,0xff,sizeof(bytes));
    irr_media_init(&media,IRR_MEDIA_FRAM,bytes,sizeof(bytes),1);
    TEST_ASSERT_EQUAL_INT(IRR_CONFIG_OK,rt.configureConfigurationStore(&media,0,size,staging,qualified,nullptr,0));
    auto source=port(rt); TEST_ASSERT_TRUE(irr_wc_configuration_set_source(&source));
}

struct Exchange { std::string input,output; size_t offset=0; };
static int read_stream(void *ctx,uint8_t *buf,size_t cap,size_t *got)
{
    auto &s=*static_cast<Exchange *>(ctx);
    *got=s.input.size()-s.offset; if(*got>cap) *got=cap;
    std::memcpy(buf,s.input.data()+s.offset,*got); s.offset+=*got; return 0;
}
static int write_stream(void *ctx,const uint8_t *buf,size_t len)
{
    static_cast<Exchange *>(ctx)->output.append(reinterpret_cast<const char *>(buf),len); return 0;
}
static std::string exchange(const char *method,const char *path,const std::string &body,
                            const std::string &query,int *result)
{
    static const irr_http_route_t routes[]={
        {"GET","/api/v1/config/owner",irr_wc_configuration_status},
        {"GET","/api/v1/config/owner/zones",irr_wc_configuration_zones},
        {"GET","/api/v1/config/owner/export",irr_wc_configuration_export},
        {"POST","/api/v1/config/owner/zones",irr_wc_configuration_upsert},
        {"POST","/api/v1/config/owner/zones/delete",irr_wc_configuration_delete},
        {"GET","/api/v1/config/owner/preview",irr_wc_configuration_preview},
        {"POST","/api/v1/config/owner/validate",irr_wc_configuration_validate},
        {"POST","/api/v1/config/owner/import/validate",irr_wc_configuration_import_validate},
        {"POST","/api/v1/config/owner/import/apply",irr_wc_configuration_import_apply},
        {"POST","/api/v1/config/owner/import/reset",irr_wc_configuration_import_reset},
        {"GET","/api/v1/config/owner/explain",irr_wc_configuration_explain},
        {"POST","/api/v1/control/arm",irr_wc_configuration_arm}
    };
    Exchange e;
    e.input=std::string(method)+" "+path+(query.empty()?"":"?"+query)+" HTTP/1.1\r\nHost: localhost\r\nContent-Type: application/json\r\nContent-Length: "+std::to_string(body.size())+"\r\n\r\n"+body;
    irr_http_stream_t stream{&e,read_stream,write_stream}; irr_http_request_t req{};
    int rc=irr_http_serve(&stream,&req,routes,sizeof(routes)/sizeof(routes[0]));
    if(result!=nullptr) *result=rc;
    return e.output;
}
static std::string request(const char *method,const char *path,const std::string &body={},const std::string &query={})
{
    int result=0;
    auto out=exchange(method,path,body,query,&result);
    TEST_ASSERT_EQUAL_INT(0,result);
    return out;
}
static void contains(const std::string &s,const char *needle) { TEST_ASSERT_NOT_NULL_MESSAGE(std::strstr(s.c_str(),needle),s.c_str()); }
static void status(const std::string &s,int code) { contains(s,("HTTP/1.1 "+std::to_string(code)+" ").c_str()); }
static std::string zone(unsigned index=0,unsigned policy=0,uint64_t id=0,uint64_t dose=50000)
{
    unsigned vc=index<32?index+1:0,pc=index==35?101:100,outlet=index<32||index==35?0:index-31;
    std::string s="{\"id\":\""+std::to_string(id)+"\",\"pc_serial\":"+std::to_string(pc)+",\"vc_serial\":"+std::to_string(vc)+",\"soil_serial\":1,\"outlet\":"+std::to_string(outlet)+",\"plant_count\":1,\"network\":"+std::to_string(vc?2:1)+",\"policy\":"+std::to_string(policy)+",\"basis\":0";
    if(policy!=0) s+=",\"dose_ul\":\""+std::to_string(dose)+"\",\"volume_limit_ul\":\"300000\",\"max_runtime_us\":\"30000000\",\"recurrence\":{\"kind\":1,\"weekday_mask\":0,\"n_days\":0,\"day_of_month\":0,\"anchor_epoch\":\"0\",\"hour\":6,\"minute\":0,\"window_minutes\":30}";
    if(policy==2) s+=",\"moisture\":{\"daily_cap_ul\":\"1000000\",\"campaign_cap_ul\":\"600000\",\"dry_threshold_permille\":300,\"wet_threshold_permille\":600,\"soak_minutes\":1,\"max_sample_age_us\":\"1000000\",\"sensor_warmup_us\":\"1000\",\"max_campaign_doses\":3,\"campaign_max_elapsed_s\":\"3600\"}";
    return s+"}";
}
static std::string zone_json(unsigned vc,unsigned outlet,uint64_t id,uint64_t dose=50000)
{
    return "{\"id\":\""+std::to_string(id)+"\",\"pc_serial\":100,\"vc_serial\":"
        +std::to_string(vc)+",\"soil_serial\":1,\"outlet\":"+std::to_string(outlet)
        +",\"plant_count\":1,\"network\":2,\"policy\":1,\"basis\":0"
        +",\"dose_ul\":\""+std::to_string(dose)+"\",\"volume_limit_ul\":\"300000\""
        +",\"max_runtime_us\":\"30000000\",\"recurrence\":{\"kind\":1,\"weekday_mask\":0"
        +",\"n_days\":0,\"day_of_month\":0,\"anchor_epoch\":\"0\",\"hour\":6,\"minute\":0"
        +",\"window_minutes\":30}}";
}
static std::string post(const std::string &z,uint64_t rev=0)
{
    return request("POST","/api/v1/config/owner/zones","{\"expected_revision\":\""+std::to_string(rev)+"\",\"zone\":"+z+"}");
}
static std::string reset_body(const std::string &revision,const std::string &confirm="RESET_IRRIGATION")
{
    return "{\"expected_revision\":\""+revision+"\",\"confirm\":\""+confirm+"\"}";
}
static std::string replace(std::string s,const std::string &from,const std::string &to)
{
    size_t at=s.find(from); TEST_ASSERT_TRUE(at!=std::string::npos); s.replace(at,from.size(),to); return s;
}

static void test_source_lifecycle(void)
{
    status(request("GET","/api/v1/config/owner"),200);
    contains(request("GET","/api/v1/config/owner"),"\"available\":false");
    contains(request("GET","/api/v1/config/owner"),"\"attached\":false");
    status(request("GET","/api/v1/config/owner/zones"),503);
    CcuRuntime rt;
    auto unavailable=port(rt); TEST_ASSERT_TRUE(irr_wc_configuration_set_source(&unavailable));
    auto unready=request("GET","/api/v1/config/owner");
    contains(unready,"\"attached\":true"); contains(unready,"\"available\":false");
    attach(rt);
    auto source=port(rt); source.remove=nullptr;
    TEST_ASSERT_FALSE(irr_wc_configuration_set_source(&source));
    source=port(rt); source.snapshot=nullptr;
    TEST_ASSERT_FALSE(irr_wc_configuration_set_source(&source));
    source=port(rt); source.upsert=nullptr;
    TEST_ASSERT_FALSE(irr_wc_configuration_set_source(&source));
    TEST_ASSERT_TRUE(irr_wc_configuration_attached());
    status(post(zone()),200);
    TEST_ASSERT_TRUE(irr_wc_configuration_set_source(nullptr));
    TEST_ASSERT_FALSE(irr_wc_configuration_attached());
    contains(request("GET","/api/v1/config/owner"),"\"attached\":false");
    status(post(zone()),503);
}
static void test_real_owner_cas_noop_delete(void)
{
    CcuRuntime rt; attach(rt);
    status(post(zone(0,1),1),409);
    auto result=post(zone(0,1)); status(result,200);
    contains(result,"\"committed_revision\":\"1\""); contains(result,"\"effective_revision\":\"1\"");
    TEST_ASSERT_TRUE(rt.commissioning().arm(1));
    uint8_t before[sizeof(bytes)]; std::memcpy(before,bytes,sizeof(bytes));
    status(post(zone(0,1,1),1),200);
    TEST_ASSERT_EQUAL_MEMORY(before,bytes,sizeof(bytes));
    TEST_ASSERT_TRUE(rt.commissioning().find(1)->armed);
    status(post(zone(0,1,1,60000),0),409);
    TEST_ASSERT_EQUAL_UINT64(50000,rt.loop().entry(0).volume_ul);
    status(request("POST","/api/v1/config/owner/zones/delete","{\"id\":\"1\",\"expected_revision\":\"0\"}"),409);
    status(request("POST","/api/v1/config/owner/zones/delete","{\"id\":\"9\",\"expected_revision\":\"1\"}"),404);
    status(request("POST","/api/v1/config/owner/zones/delete","{\"id\":\"1\",\"expected_revision\":\"1\"}"),200);
    TEST_ASSERT_EQUAL_UINT64(2,rt.effectiveConfigurationRevision());
}
static void test_strict_shapes_and_numeric_types(void)
{
    CcuRuntime rt; attach(rt);
    const char *bad[]={"", "{}", "[]", "null", "{\"zone\":{}}",
        "{\"expected_revision\":0,\"zone\":{}}", "{\"expected_revision\":\"00\",\"zone\":{}}",
        "{\"expected_revision\":\"18446744073709551616\",\"zone\":{}}",
        "{\"expected_revision\":\"123456789012345678901\",\"zone\":{}}"};
    for(const char *s:bad) status(request("POST","/api/v1/config/owner/zones",s),400);
    const std::string valid="{\"expected_revision\":\"0\",\"zone\":"+zone(0,2)+"}";
    const std::string invalid[]={
        valid+"x",valid+"{}",replace(valid,"\"expected_revision\":\"0\"","\"expected_revision\":\"0\",\"expected_revision\":\"0\""),
        replace(valid,"\"pc_serial\":100","\"pc_serial\":4294967296"),
        replace(valid,"\"plant_count\":1","\"plant_count\":257"),
        replace(valid,"\"outlet\":0","\"outlet\":256"),
        replace(valid,"\"policy\":2","\"policy\":258"),
        replace(valid,"\"basis\":0","\"basis\":256"),
        replace(valid,"\"hour\":6","\"hour\":256"),
        replace(valid,"\"minute\":0","\"minute\":1.0"),
        replace(valid,"\"kind\":1","\"kind\":1e0"),
        replace(valid,"\"dose_ul\":\"50000\"","\"dose_ul\":50000"),
        replace(valid,"\"dose_ul\":\"50000\"","\"dose_ul\":\"18446744073709551616\""),
        replace(valid,"\"max_runtime_us\":\"30000000\"","\"max_runtime_us\":\"9223372036854775808\""),
        replace(valid,"\"max_sample_age_us\":\"1000000\"","\"max_sample_age_us\":\"-1\""),
        replace(valid,"\"dry_threshold_permille\":300","\"dry_threshold_permille\":4294967596"),
        replace(valid,"\"soak_minutes\":1","\"soak_minutes\":4294967296"),
        replace(valid,"\"sensor_warmup_us\":\"1000\",",""),
        replace(valid,"\"weekday_mask\":0,",""),
        replace(valid,"\"soil_serial\":1,",""),
        replace(valid,"\"soil_serial\":1,","\"soil_serial\":1,\"soil_calibration_revision\":\"4294967295\","),
        replace(valid,"\"soil_serial\":1,","\"soil_serial\":1,\"soil_calibration_revision\":\"0429496729\","),
        replace(valid,"\"soil_serial\":1,","\"soil_serial\":1,\"soil_calibration_revision\":7,"),
        replace(valid,"\"soil_serial\":1,","\"soil_serial\":1,\"soil_calibration_revision\":\"\\u0037\","),
        replace(valid,"\"soil_serial\":1,","\"soil_serial\":1,\"soil_calibration_revision\":\"0\",\"soil_calibration_revision\":\"0\","),
        replace(valid,"\"basis\":0","\"basis\":0,\"unknown\":0"),
        replace(valid,"\"hour\":6","\"hour\":6,\"hour\":6"),
        replace(valid,"\"max_campaign_doses\":3","\"max_campaign_doses\":3,\"unknown\":0"),
        replace(valid,"\"campaign_max_elapsed_s\":\"3600\"","\"campaign_max_elapsed_s\":3600"),
        replace(valid,"\"campaign_max_elapsed_s\":\"3600\"","\"campaign_max_elapsed_s\":\"03600\""),
        replace(valid,"\"campaign_max_elapsed_s\":\"3600\"","\"campaign_max_elapsed_s\":\"4294967296\""),
        replace(valid,"\"campaign_max_elapsed_s\":\"3600\"","\"campaign_max_elapsed_s\":\"3600\",\"campaign_max_elapsed_s\":\"3600\""),
        replace(valid,"\"campaign_max_elapsed_s\":\"3600\"","\"campaign_max_elapsed_s\":\"\\u0033\""),
        replace(valid,"\"id\":\"0\"","\"id\":\"\\u0030\""),
        replace(valid,"\"id\":\"0\"","\"id\":\"+0\""),
        replace(valid,"\"network\":2","\"network\":-1"),
        replace(valid,"\"plant_count\":1","\"plant_count\":true")
    };
    for(const auto &s:invalid) status(request("POST","/api/v1/config/owner/zones",s),400);
    for(size_t length=0;length<valid.size();++length)
        status(request("POST","/api/v1/config/owner/zones",valid.substr(0,length)),400);
    status(request("POST","/api/v1/config/owner/zones",valid+std::string(1,'\0')),400);
    status(request("POST","/api/v1/config/owner/zones",valid,"unknown=1"),400);
    status(request("GET","/api/v1/config/owner",{},"unknown=1"),400);
    const char *bad_delete[]={"{}","{\"id\":\"1\"}","{\"id\":1,\"expected_revision\":\"0\"}",
        "{\"id\":\"1\",\"expected_revision\":\"0\",\"extra\":0}",
        "{\"id\":\"1\",\"id\":\"1\",\"expected_revision\":\"0\"}",
        "{\"id\":\"18446744073709551616\",\"expected_revision\":\"0\"}"};
    for(const char *s:bad_delete) status(request("POST","/api/v1/config/owner/zones/delete",s),400);
    contains(request("GET","/api/v1/config/owner"),"\"revision\":\"0\"");
    TEST_ASSERT_EQUAL_UINT32(0,rt.loop().entryCount());
}
static void test_selected_policy_requires_explicit_fields(void)
{
    CcuRuntime rt; attach(rt);
    status(post(replace(zone(),"\"policy\":0","\"policy\":1")),400);
    status(post(replace(zone(0,1),"\"policy\":1","\"policy\":2")),400);
    status(post(replace(zone(0,1),"\"window_minutes\":30","\"window_minutes\":0")),400);
    status(post(replace(zone(0,2),"\"soil_serial\":1","\"soil_serial\":0")),400);
    /* WUI-13: moisture source must be the delivery VC's own commissioned sensor. */
    status(post(replace(zone(0,2),"\"soil_serial\":1","\"soil_serial\":3")),400);
    status(post(zone(32,2)),400); /* line-only target cannot own a soil source */
    status(post(zone()),200);
    auto out=request("GET","/api/v1/config/owner/zones"); status(out,200);
    contains(out,"\"dose_ul\":\"0\""); contains(out,"\"sensor_warmup_us\":\"0\"");
}
static void test_real_readback_does_not_mutate_owner_or_media(void)
{
    CcuRuntime rt; attach(rt); status(post(zone(0,2)),200);
    TEST_ASSERT_TRUE(rt.commissioning().arm(1));
    irr_config_snapshot_t before{},after{}; TEST_ASSERT_TRUE(rt.configurationSnapshot(before));
    uint8_t saved[sizeof(bytes)]; std::memcpy(saved,bytes,sizeof(bytes));
    for(int i=0;i<5;++i) {
        status(request("GET","/api/v1/config/owner"),200);
        auto out=request("GET","/api/v1/config/owner/zones"); status(out,200);
        contains(out,"\"dose_ul\":\"50000\""); contains(out,"\"durable\":false");
    }
    TEST_ASSERT_TRUE(rt.configurationSnapshot(after));
    TEST_ASSERT_EQUAL_MEMORY(&before,&after,sizeof(before)); TEST_ASSERT_EQUAL_MEMORY(saved,bytes,sizeof(bytes));
    TEST_ASSERT_TRUE(rt.commissioning().find(1)->armed);
    TEST_ASSERT_EQUAL_UINT32(0,rt.loop().dosesReleased()); TEST_ASSERT_EQUAL_UINT32(0,rt.loop().schedulesClaimed());
}
/* The service's 36-zone bound is independent of the runtime's current global
 * bus-address restriction; use a real service, never a fabricated snapshot. */
static irr_config_service_t service;
static bool service_snapshot(void *,irr_config_snapshot_t *out,uint64_t *effective)
{
    *effective=service.snapshot.revision; return irr_config_service_snapshot(&service,out);
}
static irr_config_status_t service_upsert(void *,const irr_config_zone_t *z,uint64_t expected,uint64_t *id,uint64_t *rev)
{
    return irr_config_service_upsert(&service,z,expected,id,rev);
}
static irr_config_status_t service_delete(void *,uint64_t id,uint64_t expected,uint64_t *rev)
{
    return irr_config_service_delete(&service,id,expected,rev);
}
static irr_config_status_t service_import(void *,const irr_config_zone_t *zones,
    uint32_t count,uint64_t expected,irr_config_import_validation_t *out)
{
    return irr_config_import_validate(&service,zones,count,expected,out);
}
static irr_config_status_t service_import_commit(void *,const irr_config_zone_t *zones,
    uint32_t count,uint64_t expected,uint64_t *revision)
{
    return irr_config_service_import_commit(&service,zones,count,expected,revision);
}
static irr_config_status_t busy_import_commit(void *,const irr_config_zone_t *,
    uint32_t,uint64_t,uint64_t *) { return IRR_CONFIG_BUSY; }
static bool prepare(void *,const irr_config_zone_t *,const irr_config_zone_t *) { return true; }
static void test_real_36_zone_bounded_pagination(void)
{
    std::memset(bytes,0xff,sizeof(bytes)); irr_media_init(&media,IRR_MEDIA_FRAM,bytes,sizeof(bytes),1);
    irr_config_service_init(&service,&media,0,sizeof(bytes),qualified,prepare,nullptr);
    TEST_ASSERT_EQUAL_INT(IRR_CONFIG_OK,irr_config_service_recover(&service,&staging));
    irr_wc_configuration_source_t source{nullptr,false,service_snapshot,service_upsert,service_delete,nullptr,nullptr,nullptr,nullptr,service_import,service_import_commit};
    TEST_ASSERT_TRUE(irr_wc_configuration_set_source(&source));
    for(unsigned i=0;i<36;++i) status(post(zone(i),i),200);
    auto first=request("GET","/api/v1/config/owner/zones"); status(first,200);
    contains(first,"\"next_offset\":4");
    auto single=request("GET","/api/v1/config/owner/zones",{},"limit=1"); status(single,200);
    contains(single,"\"next_offset\":1");
    for(unsigned offset=0;offset<36;offset+=4) {
        auto result=request("GET","/api/v1/config/owner/zones",{},"offset="+std::to_string(offset)+"&expected_revision=36");
        status(result,200); contains(result,"\"total\":36");
        TEST_ASSERT_TRUE(result.size()<6144);
        size_t count=0,pos=0; while((pos=result.find("\"id\":",pos))!=std::string::npos) { ++count; ++pos; }
        TEST_ASSERT_EQUAL_UINT32(4,count);
        contains(result,("\"id\":\""+std::to_string(offset+1)+"\"").c_str());
    }
    status(request("GET","/api/v1/config/owner/zones",{},"offset=4"),400);
    status(request("GET","/api/v1/config/owner/zones",{},"offset=4&expected_revision=35"),409);
    const char *bad[]={"limit=5","limit=0","offset=4294967296","offset=18446744073709551616","limit=04","offset=0&offset=0","what=1","offset=0&","offset=%30","expected_revision=18446744073709551616","offset=37&expected_revision=36"};
    for(const char *q:bad) status(request("GET","/api/v1/config/owner/zones",{},q),400);
    auto end=request("GET","/api/v1/config/owner/zones",{},"offset=36&expected_revision=36");
    status(end,200); contains(end,"\"next_offset\":null"); contains(end,"\"zones\":[]");
    /* A full 36-zone export now fits the 32 KiB host body cap and round-trips
     * through validate and atomic apply. */
    auto full=request("GET","/api/v1/config/owner/export"); status(full,200);
    size_t exported_ids=0,at=0; while((at=full.find("\"id\":",at))!=std::string::npos) { ++exported_ids; ++at; }
    TEST_ASSERT_EQUAL_UINT32(36,exported_ids);
    auto split=full.find("\r\n\r\n"); TEST_ASSERT_TRUE(split!=std::string::npos);
    const std::string document=full.substr(split+4);
    TEST_ASSERT_TRUE(document.size()<=IRR_HTTP_MAX_BODY);
    int result=0;
    auto validated=exchange("POST","/api/v1/config/owner/import/validate",document,{},&result);
    TEST_ASSERT_EQUAL_INT(0,result); status(validated,200); contains(validated,"\"valid\":true");
    auto applied=exchange("POST","/api/v1/config/owner/import/apply",document,{},&result);
    TEST_ASSERT_EQUAL_INT(0,result); status(applied,200); contains(applied,"\"committed\":true");
    contains(applied,"\"revision\":\"37\""); contains(applied,"\"count\":36");
    auto after=request("GET","/api/v1/config/owner/zones",{},"offset=0&expected_revision=37");
    status(after,200); contains(after,"\"total\":36");
}
static void test_real_failed_media_keeps_old_entry_and_fences_ready(void)
{
    CcuRuntime rt; attach(rt); status(post(zone(0,1)),200);
    media.fault.fail_sync=true;
    auto failed=post(zone(0,1,1,60000),1); status(failed,503);
    contains(failed,"\"error\":\"io\""); contains(failed,"\"ready\":false");
    contains(failed,"\"revision\":\"1\""); contains(failed,"\"effective_revision\":\"1\"");
    TEST_ASSERT_TRUE(failed.find("committed_revision")==std::string::npos);
    TEST_ASSERT_EQUAL_UINT64(50000,rt.loop().entry(0).volume_ul);
    auto read=request("GET","/api/v1/config/owner/zones"); status(read,200);
    contains(read,"\"ready\":false"); contains(read,"\"dose_ul\":\"50000\"");
    status(post(zone(0,1,1,60000),1),503);
}
static void test_real_full_media_does_not_claim_commit(void)
{
    CcuRuntime rt; attach(rt,IRR_CONFIG_SERVICE_RECORD_SIZE);
    status(post(zone(0,1)),200);
    auto out=post(zone(0,1,1,60000),1); status(out,507); contains(out,"\"error\":\"full\"");
    contains(out,"\"ready\":true"); contains(out,"\"revision\":\"1\"");
    TEST_ASSERT_EQUAL_UINT64(50000,rt.loop().entry(0).volume_ul);
}

static irr_config_status_t forced;
static irr_config_status_t fail_upsert(void *,const irr_config_zone_t *,uint64_t,uint64_t *,uint64_t *) { return forced; }
static irr_config_status_t fail_delete(void *,uint64_t,uint64_t,uint64_t *) { return forced; }
static void test_deterministic_status_mapping_and_busy_old_entry(void)
{
    CcuRuntime rt; attach(rt); status(post(zone(0,1)),200);
    auto source=port(rt); source.upsert=fail_upsert; source.remove=fail_delete;
    TEST_ASSERT_TRUE(irr_wc_configuration_set_source(&source));
    const int codes[]={200,400,503,409,404,507,507,409,507,503};
    for(unsigned i=1;i<10;++i) {
        forced=static_cast<irr_config_status_t>(i);
        auto out=post(zone(0,1,1,60000),1); status(out,codes[i]);
        TEST_ASSERT_TRUE(out.find("committed_revision")==std::string::npos);
        contains(out,"\"revision\":\"1\"");
        status(request("POST","/api/v1/config/owner/zones/delete","{\"id\":\"1\",\"expected_revision\":\"1\"}"),codes[i]);
    }
    TEST_ASSERT_EQUAL_UINT64(50000,rt.loop().entry(0).volume_ul);
}
static bool split_snapshot(void *,irr_config_snapshot_t *out,uint64_t *rev)
{
    *out={}; out->valid=true; out->ready=false; out->revision=UINT64_MAX; *rev=9007199254740993ULL; return true;
}
static void test_browser_safe_revision_and_effective_separation(void)
{
    irr_wc_configuration_source_t source{nullptr,true,split_snapshot,fail_upsert,fail_delete,nullptr,nullptr,nullptr,nullptr,nullptr,nullptr};
    TEST_ASSERT_TRUE(irr_wc_configuration_set_source(&source));
    auto out=request("GET","/api/v1/config/owner"); status(out,200);
    contains(out,"\"revision\":\"18446744073709551615\""); contains(out,"\"effective_revision\":\"9007199254740993\"");
    contains(out,"\"durable\":true"); contains(out,"\"ready\":false");
}
static uint64_t armed_revision;
static irr_config_status_t arm_callback(void *ctx,uint64_t revision)
{
    armed_revision=revision;
    auto &rt=*static_cast<CcuRuntime *>(ctx);
    if(revision!=rt.effectiveConfigurationRevision()) return IRR_CONFIG_STALE;
    return forced;
}
static void test_optional_arm_forwards_strict_cas_without_actuation(void)
{
    CcuRuntime rt; attach(rt); status(post(zone()),200);
    auto out=request("POST","/api/v1/control/arm","{\"expected_revision\":\"1\"}");
    status(out,409); contains(out,"\"error\":\"unsupported\"");
    auto source=port(rt); source.arm=arm_callback;
    TEST_ASSERT_TRUE(irr_wc_configuration_set_source(&source));
    status(request("POST","/api/v1/control/arm","{\"expected_revision\":1}"),400);
    status(request("POST","/api/v1/control/arm","{\"expected_revision\":\"1\",\"extra\":0}"),400);
    status(request("POST","/api/v1/control/arm","{\"expected_revision\":\"0\"}"),409);
    forced=IRR_CONFIG_OK;
    status(request("POST","/api/v1/control/arm","{\"expected_revision\":\"1\"}"),200);
    TEST_ASSERT_EQUAL_UINT64(1,armed_revision);
    TEST_ASSERT_FALSE(rt.commissioning().find(1)->armed);
}
static void test_real_owner_queued_busy_preserves_entry(void)
{
    static uint8_t operation_bytes[8192]; static irr_media_t operation_media;
    const irr_operation_store_identity_t identity={{1}};
    std::memset(operation_bytes,0xff,sizeof(operation_bytes));
    irr_media_init(&operation_media,IRR_MEDIA_FRAM,operation_bytes,sizeof(operation_bytes),1);
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,irr_operation_store_provision_empty(&operation_media,0,sizeof(operation_bytes),&identity));
    CcuRuntime rt;
    TEST_ASSERT_TRUE(rt.configureStorageIdentity(identity));
    TEST_ASSERT_TRUE(rt.configureBudgetProfile(irr_test_budget_profile(),true));
    TEST_ASSERT_TRUE(rt.configureOperationStore(&operation_media,0,sizeof(operation_bytes),0));
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
        rt.reconcileBudgetInventory(IRR_TEST_BUDGET_INVENTORY_UL,0,true));
    TEST_ASSERT_TRUE(rt.beginControlRun(0));
    attach(rt); status(post(zone(0,1)),200);
    TEST_ASSERT_TRUE(rt.commissioning().arm(1)); TEST_ASSERT_TRUE(rt.commissioning().arm(100));
    rt.supervisor().noteLink(1,true,0); rt.supervisor().noteLink(100,true,0);
    rt.recordBootCheck(IRR_CCU_BOOT_CHECK_IDENTITY,true,0); rt.recordBootCheck(IRR_CCU_BOOT_CHECK_BUS,true,0);
    TEST_ASSERT_TRUE(rt.loop().manualDeliver(0,1,100,0,5000,30000000,10000000,0));
    TEST_ASSERT_TRUE(rt.watering().hasQueuedWork());
    auto out=post(zone(0,1,1,60000),1); status(out,409); contains(out,"\"error\":\"busy\"");
    contains(out,"\"revision\":\"1\""); contains(out,"\"ready\":true");
    TEST_ASSERT_EQUAL_UINT64(50000,rt.loop().entry(0).volume_ul);
    status(post(zone(0,1,1),1),200);
    TEST_ASSERT_TRUE(rt.watering().hasQueuedWork());
}
static void test_dose_only_update_and_lossless_volume_readback(void)
{
    CcuRuntime rt; attach(rt); status(post(zone(0,2)),200);
    status(post(zone(0,2,1,60000),1),200);
    auto out=request("GET","/api/v1/config/owner/zones"); status(out,200);
    contains(out,"\"dose_ul\":\"60000\""); contains(out,"\"effective_revision\":\"2\"");
    TEST_ASSERT_EQUAL_UINT64(60000,rt.loop().entry(0).volume_ul);
    TEST_ASSERT_EQUAL_UINT64(60000,rt.loop().entry(0).moisture.dose_ul);
    auto large=replace(zone(0,2,1,9007199254740993ULL),"\"volume_limit_ul\":\"300000\"","\"volume_limit_ul\":\"9007199254740994\"");
    large=replace(large,"\"daily_cap_ul\":\"1000000\"","\"daily_cap_ul\":\"18014398509481986\"");
    large=replace(large,"\"campaign_cap_ul\":\"600000\"","\"campaign_cap_ul\":\"18014398509481986\"");
    status(post(large,2),200);
    out=request("GET","/api/v1/config/owner/zones");
    contains(out,"\"dose_ul\":\"9007199254740993\""); contains(out,"\"volume_limit_ul\":\"9007199254740994\"");
}
static void test_preview_strict_query_statuses_and_persisted_policy(void)
{
    const char *path="/api/v1/config/owner/preview";
    status(request("GET",path,{},"zone_id=1&expected_revision=0"),503);
    CcuRuntime rt; attach(rt); status(post(zone(0,1)),200);
    auto source=port(rt); source.preview=nullptr;
    TEST_ASSERT_TRUE(irr_wc_configuration_set_source(&source));
    status(request("GET",path,{},"zone_id=1&expected_revision=1"),503);
    source=port(rt); TEST_ASSERT_TRUE(irr_wc_configuration_set_source(&source));
    const char *bad[]={"","zone_id=1","expected_revision=1","zone_id=0&expected_revision=1",
        "zone_id=01&expected_revision=1","zone_id=1&expected_revision=01",
        "zone_id=+1&expected_revision=1","zone_id=%31&expected_revision=1",
        "zone_id=1.0&expected_revision=1","zone_id=1&expected_revision=-1",
        "zone_id=18446744073709551616&expected_revision=1",
        "zone_id=1&expected_revision=18446744073709551616",
        "zone_id=1&expected_revision=1&zone_id=1",
        "zone_id=1&expected_revision=1&expected_revision=1",
        "zone_id=1&expected_revision=1&draft=1","zone_id=1&expected_revision=1&"};
    uint8_t before[sizeof(rt)],saved[sizeof(bytes)];
    std::memcpy(before,&rt,sizeof(rt)); std::memcpy(saved,bytes,sizeof(bytes));
    for(const char *q:bad) status(request("GET",path,{},q),400);
    status(request("GET",path,"{}","zone_id=1&expected_revision=1"),400);
    status(request("GET",path,{},"zone_id=1&expected_revision=0"),409);
    status(request("GET",path,{},"zone_id=1&expected_revision=18446744073709551615"),409);
    status(request("GET",path,{},"zone_id=18446744073709551615&expected_revision=1"),404);
    auto out=request("GET",path,{},"expected_revision=1&zone_id=1"); status(out,200);
    contains(out,"\"reason\":\"invalid_clock\""); contains(out,"\"occurrence_utc_epoch_s\":null");
    contains(out,"\"eligibility_only\":true"); contains(out,"\"permission\":false");
    TEST_ASSERT_EQUAL_MEMORY(before,&rt,sizeof(rt)); TEST_ASSERT_EQUAL_MEMORY(saved,bytes,sizeof(bytes));
    TEST_ASSERT_TRUE(rt.configureClock(1000000,1000,120));
    irr_calendar_t utc{}; utc.year=2026; utc.month=1; utc.day=1; utc.hour=3; utc.minute=59; utc.valid=true;
    TEST_ASSERT_TRUE(rt.syncClock(IRR_CLOCK_SRC_MANUAL,utc,0,0,0));
    std::memcpy(before,&rt,sizeof(rt));
    out=request("GET",path,{},"zone_id=1&expected_revision=1"); status(out,200);
    contains(out,"\"reason\":\"occurrence_available\"");
    utc.hour=4; utc.minute=0;
    auto epoch=irr_calendar_to_epoch(&utc);
    contains(out,("\"occurrence_utc_epoch_s\":\""+std::to_string(epoch)+"\"").c_str());
    contains(out,("\"window_close_utc_epoch_s\":\""+std::to_string(epoch+1800)+"\"").c_str());
    TEST_ASSERT_EQUAL_MEMORY(before,&rt,sizeof(rt)); TEST_ASSERT_EQUAL_MEMORY(saved,bytes,sizeof(bytes));
    preview_now=1000001;
    contains(request("GET",path,{},"zone_id=1&expected_revision=1"),"\"reason\":\"invalid_clock\"");
    /* A committed edit invalidates the old preview pin; no draft is accepted. */
    status(post(zone(0,2,1),1),200);
    status(request("GET",path,{},"zone_id=1&expected_revision=1"),409);
    out=request("GET",path,{},"zone_id=1&expected_revision=2"); status(out,200);
    contains(out,"\"reason\":\"moisture_no_scheduled_dose\"");
    contains(out,"\"window_close_utc_epoch_s\":null"); contains(out,"\"policy\":2");
    status(post(zone(0,0,1),2),200);
    out=request("GET",path,{},"zone_id=1&expected_revision=3"); status(out,200);
    contains(out,"\"reason\":\"off\"");
    media.fault.fail_sync=true;
    status(post(zone(0,1,1),3),503);
    status(request("GET",path,{},"zone_id=1&expected_revision=3"),503);
}

static uint64_t preview_zone_seen,preview_revision_seen;
static irr_config_status_t wide_preview(void *,uint64_t id,uint64_t revision,irr_ccu_policy_preview_t *out)
{
    preview_zone_seen=id; preview_revision_seen=revision;
    *out={}; out->zone_id=id; out->revision=UINT64_MAX; out->effective_revision=revision;
    out->policy=IRR_CONFIG_SCHEDULE; out->reason=IRR_CCU_PREVIEW_OCCURRENCE;
    out->has_occurrence=true; out->occurrence_utc_epoch_s=9007199254740993LL;
    out->window_close_utc_epoch_s=INT64_MAX; return IRR_CONFIG_OK;
}
static void test_preview_preserves_wide_integer_contract(void)
{
    irr_wc_configuration_source_t source{nullptr,true,split_snapshot,fail_upsert,fail_delete,nullptr,wide_preview,nullptr,nullptr,nullptr,nullptr};
    TEST_ASSERT_TRUE(irr_wc_configuration_set_source(&source));
    auto out=request("GET","/api/v1/config/owner/preview",{},
        "zone_id=18446744073709551615&expected_revision=9007199254740993");
    status(out,200); TEST_ASSERT_EQUAL_UINT64(UINT64_MAX,preview_zone_seen);
    TEST_ASSERT_EQUAL_UINT64(9007199254740993ULL,preview_revision_seen);
    contains(out,"\"zone_id\":\"18446744073709551615\"");
    contains(out,"\"revision\":\"18446744073709551615\"");
    contains(out,"\"effective_revision\":\"9007199254740993\"");
    contains(out,"\"occurrence_utc_epoch_s\":\"9007199254740993\"");
    contains(out,"\"window_close_utc_epoch_s\":\"9223372036854775807\"");
}

static irr_ccu_config_explanation_t synthetic_evidence;
static void (*mutate_explanation_zone)(irr_config_zone_t *);
static irr_config_status_t synthetic_explain(void *ctx,uint64_t id,uint64_t revision,irr_ccu_config_explanation_t *out)
{
    auto code=explain(ctx,id,revision,out);
    if(code==IRR_CONFIG_OK) {
        out->elapsed_status=synthetic_evidence.elapsed_status;
        out->elapsed_s=synthetic_evidence.elapsed_s;
        out->observed_local_epoch_s=synthetic_evidence.observed_local_epoch_s;
        out->campaign_start_local_epoch_s=synthetic_evidence.campaign_start_local_epoch_s;
        if(synthetic_evidence.zone.id) out->zone.id=synthetic_evidence.zone.id;
        if(synthetic_evidence.zone.policy) out->zone.policy=synthetic_evidence.zone.policy;
        if(synthetic_evidence.zone.moisture.campaign_max_elapsed_s)
            out->zone.moisture.campaign_max_elapsed_s=synthetic_evidence.zone.moisture.campaign_max_elapsed_s;
        if(mutate_explanation_zone) mutate_explanation_zone(&out->zone);
    }
    return code;
}

static void test_explanation_rejects_mismatched_saved_zone(void)
{
    CcuRuntime rt; attach(rt); status(post(zone(0,2)),200);
    auto source=port(rt); source.explain=synthetic_explain;
    TEST_ASSERT_TRUE(irr_wc_configuration_set_source(&source));
    synthetic_evidence={};
    const char *path="/api/v1/config/owner/explain";
    const char *query="zone_id=1&expected_revision=1";
    uint8_t before[sizeof(rt)], saved[sizeof(bytes)];
    std::memcpy(before,&rt,sizeof(rt)); std::memcpy(saved,bytes,sizeof(bytes));
    using Mutation=void (*)(irr_config_zone_t *);
    const Mutation mutations[]={
        [](irr_config_zone_t *z){ ++z->pc_serial; },
        [](irr_config_zone_t *z){ ++z->vc_serial; },
        [](irr_config_zone_t *z){ ++z->soil_serial; },
        [](irr_config_zone_t *z){ ++z->soil_calibration_revision; },
        [](irr_config_zone_t *z){ ++z->outlet; },
        [](irr_config_zone_t *z){ ++z->outlet_mask; },
        [](irr_config_zone_t *z){ ++z->plant_count; },
        [](irr_config_zone_t *z){ z->enabled^=1; },
        [](irr_config_zone_t *z){ ++z->dose_ul; },
        [](irr_config_zone_t *z){ ++z->volume_limit_ul; },
        [](irr_config_zone_t *z){ ++z->max_runtime_us; },
        [](irr_config_zone_t *z){ ++z->manual_dose_ul; },
        [](irr_config_zone_t *z){ ++z->manual_max_runtime_us; },
        [](irr_config_zone_t *z){ ++z->recurrence.hour; },
        [](irr_config_zone_t *z){ ++z->recurrence.extra_minute[2]; },
        [](irr_config_zone_t *z){ ++z->moisture.dose_ul; },
        [](irr_config_zone_t *z){ ++z->moisture.daily_cap_ul; },
        [](irr_config_zone_t *z){ ++z->moisture.wet_threshold_permille; },
        [](irr_config_zone_t *z){ ++z->moisture.sensor_warmup_us; }
    };
    for(auto mutation:mutations) {
        mutate_explanation_zone=mutation;
        status(request("GET",path,{},query),503);
    }
    mutate_explanation_zone=nullptr;
    auto out=request("GET",path,{},query); status(out,200);
    contains(out,"\"pc_serial\":100,\"vc_serial\":1,\"soil_serial\":1");
    status(request("GET",path,{},"zone_id=1&expected_revision=0"),409);
    TEST_ASSERT_EQUAL_MEMORY(before,&rt,sizeof(rt));
    TEST_ASSERT_EQUAL_MEMORY(saved,bytes,sizeof(bytes));
}

static void test_elapsed_evidence_api_serialization(void)
{
    CcuRuntime rt; attach(rt); status(post(zone(0,2)),200);
    auto source=port(rt); source.explain=synthetic_explain;
    TEST_ASSERT_TRUE(irr_wc_configuration_set_source(&source));
    const char *path="/api/v1/config/owner/explain";
    synthetic_evidence={};
    auto out=request("GET",path,{},"zone_id=1&expected_revision=1");
    status(out,200); contains(out,"\"status\":\"runtime_unavailable\",\"cap_s\":\"3600\",\"elapsed_s\":null");
    contains(out,"\"time_basis\":\"controller_local_civil\"");
    synthetic_evidence.elapsed_status=4; synthetic_evidence.elapsed_s=123;
    synthetic_evidence.observed_local_epoch_s=223; synthetic_evidence.campaign_start_local_epoch_s=100;
    out=request("GET",path,{},"zone_id=1&expected_revision=1");
    status(out,200); contains(out,"\"status\":\"known\",\"cap_s\":\"3600\",\"elapsed_s\":\"123\"");
    contains(out,"\"observed_local_epoch_s\":\"223\",\"campaign_start_local_epoch_s\":\"100\"");
    status(request("GET",path,{},"zone_id=1&expected_revision=0"),409);
}

static void test_elapsed_evidence_rejects_malformed_adapters(void)
{
    CcuRuntime rt; attach(rt); status(post(zone(0,2)),200);
    auto source=port(rt); source.explain=synthetic_explain;
    TEST_ASSERT_TRUE(irr_wc_configuration_set_source(&source));
    const char *path="/api/v1/config/owner/explain";
    const char *query="zone_id=1&expected_revision=1";
    auto check=[&](int expected) { status(request("GET",path,{},query),expected); };
    synthetic_evidence={}; synthetic_evidence.elapsed_status=4; check(503);
    synthetic_evidence.observed_local_epoch_s=223; synthetic_evidence.campaign_start_local_epoch_s=100;
    synthetic_evidence.elapsed_s=122; check(503);
    synthetic_evidence.elapsed_s=123; check(200);
    synthetic_evidence.observed_local_epoch_s=90; synthetic_evidence.elapsed_s=0; check(200);
    synthetic_evidence.elapsed_s=1; check(503);
    synthetic_evidence.elapsed_s=0; synthetic_evidence.observed_local_epoch_s=IRR_MOISTURE_EPOCH_MAX+1; check(503);
    synthetic_evidence.observed_local_epoch_s=100; synthetic_evidence.campaign_start_local_epoch_s=IRR_MOISTURE_EPOCH_MAX+1; check(503);
    synthetic_evidence.campaign_start_local_epoch_s=-1; check(503);
    synthetic_evidence.observed_local_epoch_s=IRR_MOISTURE_EPOCH_MAX;
    synthetic_evidence.campaign_start_local_epoch_s=1;
    synthetic_evidence.elapsed_s=IRR_MOISTURE_EPOCH_MAX-1; check(200);
    synthetic_evidence={}; synthetic_evidence.elapsed_status=5; check(503);
    synthetic_evidence.elapsed_status=1; check(503); /* enabled cap */
    synthetic_evidence.elapsed_status=2; check(200);
    synthetic_evidence.elapsed_s=1; check(503);
    synthetic_evidence={}; synthetic_evidence.elapsed_status=3; check(503);
    synthetic_evidence.observed_local_epoch_s=200; check(200);
    synthetic_evidence.observed_local_epoch_s=IRR_MOISTURE_EPOCH_MAX+1; check(503);
    synthetic_evidence.observed_local_epoch_s=200;
    synthetic_evidence.campaign_start_local_epoch_s=100; check(503);
    synthetic_evidence={}; synthetic_evidence.observed_local_epoch_s=200; check(503);
    synthetic_evidence={}; synthetic_evidence.campaign_start_local_epoch_s=100; check(503);
    synthetic_evidence={}; synthetic_evidence.zone.id=2; check(503);
    synthetic_evidence={}; synthetic_evidence.zone.policy=IRR_CONFIG_SCHEDULE; check(503);
    synthetic_evidence={}; synthetic_evidence.zone.moisture.campaign_max_elapsed_s=99; check(503);
    status(post(replace(zone(0,2,1),"\"campaign_max_elapsed_s\":\"3600\"","\"campaign_max_elapsed_s\":\"0\""),1),200);
    query="zone_id=1&expected_revision=2";
    synthetic_evidence={}; synthetic_evidence.elapsed_status=1; check(200);
    synthetic_evidence.elapsed_s=1; check(503); synthetic_evidence.elapsed_s=0;
    synthetic_evidence.observed_local_epoch_s=100; check(503); synthetic_evidence.observed_local_epoch_s=0;
    synthetic_evidence.campaign_start_local_epoch_s=100; check(503); synthetic_evidence.campaign_start_local_epoch_s=0;
    synthetic_evidence.elapsed_status=2; check(503);
    synthetic_evidence.elapsed_status=3; synthetic_evidence.observed_local_epoch_s=100; check(503);
    synthetic_evidence.elapsed_status=4; synthetic_evidence.campaign_start_local_epoch_s=100; check(503);
    status(post(zone(0,0,1),2),200); query="zone_id=1&expected_revision=3";
    synthetic_evidence={}; check(200);
    synthetic_evidence.elapsed_status=1; check(503);
    synthetic_evidence.elapsed_status=2; check(503);
    synthetic_evidence.elapsed_status=3; synthetic_evidence.observed_local_epoch_s=100; check(503);
    synthetic_evidence.elapsed_status=4; synthetic_evidence.campaign_start_local_epoch_s=100; check(503);
}

static void test_draft_validation_and_explanation_are_strict_pure_reads(void)
{
    const char *validate_path="/api/v1/config/owner/validate";
    const char *explain_path="/api/v1/config/owner/explain";
    auto body=[](const std::string &z,const char *revision="0") {
        return std::string("{\"expected_revision\":\"")+revision+"\",\"zone\":"+z+"}";
    };
    status(request("POST",validate_path,body(zone())),503);
    CcuRuntime rt; attach(rt);
    uint8_t before[sizeof(rt)],saved[sizeof(bytes)];
    std::memcpy(before,&rt,sizeof(rt)); std::memcpy(saved,bytes,sizeof(bytes));
    const auto valid=body(zone(0,2));
    for(size_t length=0;length<valid.size();++length)
        status(request("POST",validate_path,valid.substr(0,length)),400);
    status(request("POST",validate_path,valid,"x=1"),400);
    status(request("POST",validate_path,replace(valid,"\"basis\":0","\"basis\":0,\"basis\":0")),400);
    status(request("POST",validate_path,replace(valid,"\"dose_ul\":\"50000\"","\"dose_ul\":50000")),400);
    auto out=request("POST",validate_path,valid); status(out,200);
    contains(out,"\"valid\":true"); contains(out,"\"effective_dose_ul\":\"50000\"");
    contains(out,"\"permission\":false"); contains(out,"\"reservation\":false");
    contains(out,"\"normalized_candidate\":{\"id\":\"1\"");
    auto bad=replace(valid,"\"wet_threshold_permille\":600","\"wet_threshold_permille\":200");
    out=request("POST",validate_path,bad); status(out,200);
    contains(out,"\"valid\":false"); contains(out,"\"reason\":\"invalid_moisture_limits\"");
    contains(out,"\"normalized_candidate\":null"); contains(out,"\"effective_dose_ul\":null");
    status(request("POST",validate_path,body(zone(),"1")),409);
    TEST_ASSERT_EQUAL_MEMORY(before,&rt,sizeof(rt)); TEST_ASSERT_EQUAL_MEMORY(saved,bytes,sizeof(bytes));
    status(post(zone(0,2)),200);
    TEST_ASSERT_TRUE(rt.commissioning().arm(1)); TEST_ASSERT_TRUE(rt.commissioning().arm(100));
    std::memcpy(before,&rt,sizeof(rt)); std::memcpy(saved,bytes,sizeof(bytes));
    const char *queries[]={"", "zone_id=1", "zone_id=01&expected_revision=1",
        "zone_id=1&expected_revision=1&zone_id=1", "zone_id=1&expected_revision=1&extra=1",
        "zone_id=1&expected_revision=1&", "zone_id=1&expected_revision=18446744073709551616"};
    for(const char *q:queries) status(request("GET",explain_path,{},q),400);
    status(request("GET",explain_path,"{}","zone_id=1&expected_revision=1"),400);
    status(request("GET",explain_path,{},"zone_id=1&expected_revision=0"),409);
    status(request("GET",explain_path,{},"zone_id=2&expected_revision=1"),404);
    out=request("GET",explain_path,{},"expected_revision=1&zone_id=1"); status(out,200);
    contains(out,"\"recurrence_role\":\"moisture_eligibility_only\"");
    contains(out,"\"moisture_dose\":\"derived\""); contains(out,"\"soil_binding\":\"stored\"");
    contains(out,"\"presence_history\":\"unsupported\"");
    contains(out,"\"effective_dose_ul\":\"50000\"");
    contains(out,"\"moisture_elapsed_cap\":{\"time_basis\":\"controller_local_civil\",\"status\":\"runtime_unavailable\",\"cap_s\":\"3600\",\"elapsed_s\":null,\"observed_local_epoch_s\":null,\"campaign_start_local_epoch_s\":null}");
    TEST_ASSERT_NULL(std::strstr(out.c_str(),"inherited"));
    TEST_ASSERT_EQUAL_MEMORY(before,&rt,sizeof(rt)); TEST_ASSERT_EQUAL_MEMORY(saved,bytes,sizeof(bytes));
    status(post(zone(0,0,1),1),200);
    out=request("GET",explain_path,{},"zone_id=1&expected_revision=2"); status(out,200);
    contains(out,"\"recurrence_role\":\"inactive\""); contains(out,"\"dose\":\"inactive\"");
    contains(out,"\"effective_dose_ul\":\"0\""); contains(out,"\"dose_ul\":\"0\"");
    media.fault.fail_sync=true;
    status(post(zone(0,1,1),2),503);
    status(request("POST",validate_path,body(zone(0,1,1),"2")),503);
    status(request("GET",explain_path,{},"zone_id=1&expected_revision=2"),503);
}

static void test_binding_contract_rejects_unbound_and_duplicate(void)
{
    CcuRuntime rt; attach(rt);
    auto first = post(zone(0)); status(first, 200); /* PC 100 / VC 1 / outlet 0 -> id 1, rev 1 */
    /* Unbound PC serial 101 is not commissioned: no unqualified mapping admits work. */
    status(post(zone(35), 1), 400);
    /* Duplicate destination on the same PC 100 / VC 1 / outlet 0 is rejected. */
    status(post(zone(0), 1), 400);
}

static std::string hex_bytes(const uint8_t *value,size_t length)
{
    static const char digits[]="0123456789abcdef";
    std::string out;
    for(size_t i=0;i<length;++i) {
        out.push_back(digits[value[i]>>4]); out.push_back(digits[value[i]&15u]);
    }
    return out;
}
static std::string import_document(const irr_config_snapshot_t &snapshot,
    const std::string &zones,const char *format="irr.config.export",unsigned schema=1,
    const char *units="ul_us",const char *expected=nullptr)
{
    uint8_t digest[IRR_SHA256_BYTES];
    if(!irr_config_snapshot_digest(&snapshot,digest)) return std::string();
    const std::string revision=std::to_string(snapshot.revision);
    return std::string("{\"format\":\"")+format+"\",\"schema\":"+std::to_string(schema)
        +",\"units\":\""+units+"\",\"source_revision\":\""+revision
        +"\",\"source_highwater\":\""+std::to_string(snapshot.highwater)
        +"\",\"identity\":\""+hex_bytes(digest,sizeof(digest))
        +"\",\"expected_revision\":\""+(expected!=nullptr?expected:revision)
        +"\",\"zones\":["+zones+"]}";
}
static void test_import_validation_is_strict_typed_bounded_and_pure(void)
{
    CcuRuntime rt; attach(rt); status(post(zone(0,2)),200);
    irr_config_snapshot_t snapshot{};
    TEST_ASSERT_TRUE(rt.configurationSnapshot(snapshot));
    uint8_t before[sizeof(bytes)]; std::memcpy(before,bytes,sizeof(bytes));
    const std::string good=import_document(snapshot,zone(0,2,1));
    TEST_ASSERT_FALSE(good.empty());
    auto out=request("POST","/api/v1/config/owner/import/validate",good);
    status(out,200); contains(out,"\"valid\":true"); contains(out,"\"identity\":\"digest_match\"");
    contains(out,"\"count\":1"); contains(out,"\"reservation\":false"); contains(out,"\"permission\":false");
    TEST_ASSERT_EQUAL_MEMORY(before,bytes,sizeof(bytes));
    TEST_ASSERT_EQUAL_UINT64(1,rt.effectiveConfigurationRevision());
    TEST_ASSERT_EQUAL_UINT32(1,rt.loop().entryCount());
    const std::string rejected[]={
        replace(good,"\"irr.config.export\"","\"other\""),
        replace(good,"\"schema\":1","\"schema\":2"),
        replace(good,"\"ul_us\"","\"ml_us\""),
        replace(good,"\"schema\":1","\"schema\":1,\"schema\":1"),
        replace(good,"\"schema\":1","\"schema\":1,\"unknown\":0"),
        good+"{}",
        std::string("{\"format\":\"irr.config.export\"}")
    };
    const char *reasons[]={"foreign_format","unsupported_schema","unsupported_units",
        "invalid_document","invalid_document","invalid_document","invalid_document"};
    for(size_t i=0;i<sizeof(rejected)/sizeof(rejected[0]);++i) {
        out=request("POST","/api/v1/config/owner/import/validate",rejected[i]);
        status(out,200); contains(out,"\"valid\":false");
        contains(out,("\"reason\":\""+std::string(reasons[i])+"\"").c_str());
    }
    status(request("POST","/api/v1/config/owner/import/validate",
        replace(good,"\"expected_revision\":\"1\"","\"expected_revision\":\"0\"")),409);
    out=request("POST","/api/v1/config/owner/import/validate",
        replace(good,"\"dose_ul\":\"50000\"","\"dose_ul\":\"60000\""));
    status(out,200); contains(out,"\"valid\":false"); contains(out,"\"reason\":\"identity_mismatch\"");
    out=request("POST","/api/v1/config/owner/import/validate",
        replace(good,"\"wet_threshold_permille\":600","\"wet_threshold_permille\":200"));
    status(out,200); contains(out,"\"valid\":false"); contains(out,"\"reason\":\"invalid_moisture_limits\"");
    TEST_ASSERT_EQUAL_MEMORY(before,bytes,sizeof(bytes));
    int result=0;
    auto over=exchange("POST","/api/v1/config/owner/import/validate",std::string(IRR_HTTP_MAX_BODY+1,' '),{},&result);
    status(over,413); TEST_ASSERT_EQUAL_INT(1,result);
    status(request("POST","/api/v1/config/owner/import/validate",good,"x=1"),400);
    TEST_ASSERT_TRUE(irr_wc_configuration_set_source(nullptr));
    status(request("POST","/api/v1/config/owner/import/validate",good),503);
}

static void test_soil_calibration_revision_json_roundtrip_and_diff(void)
{
    std::memset(bytes,0xff,sizeof(bytes));
    irr_media_init(&media,IRR_MEDIA_FRAM,bytes,sizeof(bytes),1);
    irr_config_service_init(&service,&media,0,sizeof(bytes),qualified,prepare,nullptr);
    TEST_ASSERT_EQUAL_INT(IRR_CONFIG_OK,irr_config_service_recover(&service,&staging));
    irr_wc_configuration_source_t source{nullptr,false,service_snapshot,service_upsert,
        service_delete,nullptr,nullptr,nullptr,nullptr,service_import,service_import_commit};
    TEST_ASSERT_TRUE(irr_wc_configuration_set_source(&source));

    /* The optional reference is accepted as a canonical decimal string. */
    status(post(replace(zone(0,0,0),"}",",\"soil_calibration_revision\":\"7\"}")),200);
    status(post(zone(1,0,0),1),200); /* omitted reference defaults to zero */
    auto out=request("GET","/api/v1/config/owner/zones");
    status(out,200);
    contains(out,"\"soil_calibration_revision\":\"7\"");
    contains(out,"\"soil_calibration_revision\":\"0\"");

    /* Export and validate round-trip the same canonical document and identity. */
    auto full=request("GET","/api/v1/config/owner/export"); status(full,200);
    contains(full,"\"soil_calibration_revision\":\"7\"");
    auto split=full.find("\r\n\r\n"); TEST_ASSERT_TRUE(split!=std::string::npos);
    const std::string document=full.substr(split+4);
    auto validated=request("POST","/api/v1/config/owner/import/validate",document);
    status(validated,200); contains(validated,"\"valid\":true");

    /* A changed reference is classified as its own diff field. */
    irr_config_snapshot_t snapshot{}; uint64_t effective=0;
    TEST_ASSERT_TRUE(service_snapshot(nullptr,&snapshot,&effective));
    TEST_ASSERT_EQUAL_UINT32(2,snapshot.count);
    irr_config_snapshot_t candidate=snapshot;
    candidate.zones[0].soil_calibration_revision=8;
    const std::string zones=replace(zone(0,0,1),"}",",\"soil_calibration_revision\":\"8\"}")
        +","+zone(1,0,2);
    out=request("POST","/api/v1/config/owner/import/validate",
        import_document(candidate,zones));
    status(out,200); contains(out,"\"valid\":true");
    contains(out,"\"fields\":[\"soil_calibration_revision\"]");
}

static unsigned commit_calls;
static bool unready_snapshot(void *,irr_config_snapshot_t *out,uint64_t *revision)
{
    *out={}; out->valid=true; out->ready=false; out->revision=1; out->highwater=1;
    *revision=1; return true;
}
static irr_config_status_t counting_commit(void *,const irr_config_zone_t *,
    uint32_t,uint64_t,uint64_t *revision)
{
    ++commit_calls; if(revision!=nullptr) *revision=2; return IRR_CONFIG_OK;
}
static void test_import_apply_commits_atomically_and_reports_only_success(void)
{
    std::memset(bytes,0xff,sizeof(bytes));
    irr_media_init(&media,IRR_MEDIA_FRAM,bytes,sizeof(bytes),1);
    irr_config_service_init(&service,&media,0,sizeof(bytes),qualified,prepare,nullptr);
    TEST_ASSERT_EQUAL_INT(IRR_CONFIG_OK,irr_config_service_recover(&service,&staging));
    irr_wc_configuration_source_t source{nullptr,false,service_snapshot,service_upsert,
        service_delete,nullptr,nullptr,nullptr,nullptr,service_import,service_import_commit};
    TEST_ASSERT_TRUE(irr_wc_configuration_set_source(&source));
    status(post(zone(0,2)),200);
    irr_config_snapshot_t snapshot{}; uint64_t effective=0;
    TEST_ASSERT_TRUE(service_snapshot(nullptr,&snapshot,&effective));
    TEST_ASSERT_EQUAL_UINT64(1,snapshot.revision);
    irr_config_snapshot_t candidate=snapshot;
    candidate.zones[0].dose_ul=60000;
    const std::string document=import_document(candidate,zone(0,2,1,60000));
    TEST_ASSERT_FALSE(document.empty());
    auto out=request("POST","/api/v1/config/owner/import/apply",document);
    status(out,200); contains(out,"\"committed\":true"); contains(out,"\"revision\":\"2\"");
    contains(out,"\"count\":1"); contains(out,"\"durable\":false");
    TEST_ASSERT_EQUAL_UINT64(2,service.snapshot.revision);
    TEST_ASSERT_EQUAL_UINT64(60000,service.snapshot.zones[0].dose_ul);
    /* A consumed revision is a stale CAS and never a success body. */
    out=request("POST","/api/v1/config/owner/import/apply",document);
    status(out,409); TEST_ASSERT_TRUE(out.find("committed")==std::string::npos);
    /* Malformed and identity-mismatched documents are invalid at the current CAS. */
    irr_config_snapshot_t current{};
    TEST_ASSERT_TRUE(service_snapshot(nullptr,&current,&effective));
    const std::string current_document=import_document(current,zone(0,2,1,60000));
    out=request("POST","/api/v1/config/owner/import/apply",std::string("{}"));
    status(out,400); TEST_ASSERT_TRUE(out.find("committed")==std::string::npos);
    out=request("POST","/api/v1/config/owner/import/apply",
        replace(current_document,"\"dose_ul\":\"60000\"","\"dose_ul\":\"61000\""));
    status(out,400); TEST_ASSERT_TRUE(out.find("committed")==std::string::npos);
    /* An owner refusal maps to 503 busy with no committed claim. */
    irr_wc_configuration_source_t busy{nullptr,false,service_snapshot,service_upsert,
        service_delete,nullptr,nullptr,nullptr,nullptr,service_import,busy_import_commit};
    TEST_ASSERT_TRUE(irr_wc_configuration_set_source(&busy));
    out=request("POST","/api/v1/config/owner/import/apply",current_document);
    status(out,503); contains(out,"\"error\":\"busy\"");
    TEST_ASSERT_TRUE(out.find("committed")==std::string::npos);
    TEST_ASSERT_EQUAL_UINT64(2,service.snapshot.revision);
    /* Missing commit authority and a detached owner are unavailable. */
    irr_wc_configuration_source_t no_commit{nullptr,false,service_snapshot,service_upsert,
        service_delete,nullptr,nullptr,nullptr,nullptr,service_import,nullptr};
    TEST_ASSERT_TRUE(irr_wc_configuration_set_source(&no_commit));
    status(request("POST","/api/v1/config/owner/import/apply",current_document),503);
    /* An attached but unready owner never reaches the commit callback. */
    commit_calls=0;
    irr_wc_configuration_source_t unready{nullptr,false,unready_snapshot,fail_upsert,
        fail_delete,nullptr,nullptr,nullptr,nullptr,service_import,counting_commit};
    TEST_ASSERT_TRUE(irr_wc_configuration_set_source(&unready));
    status(request("POST","/api/v1/config/owner/import/apply",document),503);
    TEST_ASSERT_EQUAL_UINT32(0,commit_calls);
    TEST_ASSERT_TRUE(irr_wc_configuration_set_source(nullptr));
    status(request("POST","/api/v1/config/owner/import/apply",current_document),503);
    /* The existing transport cap rejects before dispatch. */
    int result=0;
    auto over=exchange("POST","/api/v1/config/owner/import/apply",
        std::string(IRR_HTTP_MAX_BODY+1,' '),{},&result);
    status(over,413); TEST_ASSERT_EQUAL_INT(1,result);
    TEST_ASSERT_TRUE(over.find("committed")==std::string::npos);
}

static uint64_t reset_snapshot_revision;
static bool reset_ready_snapshot(void *,irr_config_snapshot_t *out,uint64_t *revision)
{
    *out={}; out->valid=true; out->ready=true;
    out->revision=reset_snapshot_revision; out->highwater=1;
    *revision=reset_snapshot_revision; return true;
}
static void test_reset_endpoint_is_strict_and_reports_only_success(void)
{
    CcuRuntime rt;
    status(request("POST","/api/v1/config/owner/import/reset",reset_body("0")),503);
    attach(rt); status(post(zone(0,2)),200);
    auto source=import_port(rt); TEST_ASSERT_TRUE(irr_wc_configuration_set_source(&source));
    uint8_t before[sizeof(bytes)]; std::memcpy(before,bytes,sizeof(bytes));
    irr_config_snapshot_t snapshot{}; TEST_ASSERT_TRUE(rt.configurationSnapshot(snapshot));
    const std::string valid=reset_body("1");
    const std::string invalid[]={
        "", "{}", "[]", "null",
        reset_body("1","reset_irrigation"),
        replace(reset_body("1"),"\"confirm\":\"RESET_IRRIGATION\"","\"confirm\":\"RESET\""),
        replace(reset_body("1"),"\"confirm\":\"RESET_IRRIGATION\"",
            "\"confirm\":\"RESET_IRRIGATION\",\"confirm\":\"RESET_IRRIGATION\""),
        replace(valid,"\"expected_revision\":\"1\"",
            "\"expected_revision\":\"1\",\"expected_revision\":\"1\""),
        replace(valid,"\"expected_revision\":\"1\"","\"expected_revision\":\"01\""),
        replace(valid,"\"expected_revision\":\"1\"","\"expected_revision\":\"00\""),
        replace(valid,"\"expected_revision\":\"1\"","\"expected_revision\":1"),
        replace(valid,"\"expected_revision\":\"1\"","\"expected_revision\":\"+1\""),
        replace(valid,"\"expected_revision\":\"1\"",
            "\"expected_revision\":\"18446744073709551616\""),
        replace(valid,"\"confirm\":\"RESET_IRRIGATION\"",
            "\"confirm\":\"RESET_IRRIGATION\",\"unknown\":0"),
        valid+"{}", valid+"x",
        "{\"confirm\":\"RESET_IRRIGATION\"}",
        "{\"expected_revision\":\"1\"}"
    };
    for(const auto &s:invalid) {
        auto out=request("POST","/api/v1/config/owner/import/reset",s);
        status(out,400); TEST_ASSERT_TRUE(out.find("committed")==std::string::npos);
    }
    for(size_t length=0;length<valid.size();++length)
        status(request("POST","/api/v1/config/owner/import/reset",valid.substr(0,length)),400);
    status(request("POST","/api/v1/config/owner/import/reset",valid,"x=1"),400);
    status(request("GET","/api/v1/config/owner/import/reset",valid),404);
    irr_config_snapshot_t unchanged{}; TEST_ASSERT_TRUE(rt.configurationSnapshot(unchanged));
    TEST_ASSERT_EQUAL_MEMORY(&snapshot,&unchanged,sizeof(snapshot));
    TEST_ASSERT_EQUAL_MEMORY(before,bytes,sizeof(before));
    TEST_ASSERT_EQUAL_UINT64(1,rt.effectiveConfigurationRevision());
    TEST_ASSERT_EQUAL_UINT32(1,rt.loop().entryCount());
    /* A consumed or future revision is stale and never mutates or succeeds. */
    status(request("POST","/api/v1/config/owner/import/reset",reset_body("0")),409);
    status(request("POST","/api/v1/config/owner/import/reset",reset_body("2")),409);
    TEST_ASSERT_EQUAL_MEMORY(before,bytes,sizeof(before));
    TEST_ASSERT_EQUAL_UINT64(1,rt.effectiveConfigurationRevision());
    /* The existing transport cap rejects before dispatch. */
    int result=0;
    auto over=exchange("POST","/api/v1/config/owner/import/reset",
        std::string(IRR_HTTP_MAX_BODY+1,' '),{},&result);
    status(over,413); TEST_ASSERT_EQUAL_INT(1,result);
    TEST_ASSERT_TRUE(over.find("committed")==std::string::npos);
    /* Missing authority, an unready owner and a busy owner are 503 without a
     * committed claim, and the unready owner never reaches the callback. */
    irr_wc_configuration_source_t no_commit=source; no_commit.import_commit=nullptr;
    TEST_ASSERT_TRUE(irr_wc_configuration_set_source(&no_commit));
    status(request("POST","/api/v1/config/owner/import/reset",valid),503);
    commit_calls=0;
    irr_wc_configuration_source_t unready{nullptr,false,unready_snapshot,fail_upsert,
        fail_delete,nullptr,nullptr,nullptr,nullptr,service_import,counting_commit};
    TEST_ASSERT_TRUE(irr_wc_configuration_set_source(&unready));
    status(request("POST","/api/v1/config/owner/import/reset",valid),503);
    TEST_ASSERT_EQUAL_UINT32(0,commit_calls);
    reset_snapshot_revision=1;
    irr_wc_configuration_source_t busy{nullptr,false,reset_ready_snapshot,service_upsert,
        service_delete,nullptr,nullptr,nullptr,nullptr,service_import,busy_import_commit};
    TEST_ASSERT_TRUE(irr_wc_configuration_set_source(&busy));
    auto refused=request("POST","/api/v1/config/owner/import/reset",valid);
    status(refused,503); contains(refused,"\"error\":\"busy\"");
    TEST_ASSERT_TRUE(refused.find("committed")==std::string::npos);
    TEST_ASSERT_TRUE(irr_wc_configuration_set_source(nullptr));
    status(request("POST","/api/v1/config/owner/import/reset",valid),503);
    /* The refused real owner kept its zone, loop entry and media bytes. */
    TEST_ASSERT_EQUAL_MEMORY(before,bytes,sizeof(before));
    TEST_ASSERT_EQUAL_UINT64(1,rt.effectiveConfigurationRevision());
    TEST_ASSERT_EQUAL_UINT32(1,rt.loop().entryCount());
}

static uint8_t reset_op_bytes[8192];
static irr_media_t reset_op_media;
static uint8_t reset_line_bytes[2048];
static irr_media_t reset_line_media;
static void test_reset_endpoint_commits_atomic_empty_generation(void)
{
    CcuRuntime rt;
    const irr_operation_store_identity_t identity={{9}};
    std::memset(reset_op_bytes,0xff,sizeof(reset_op_bytes));
    irr_media_init(&reset_op_media,IRR_MEDIA_FRAM,reset_op_bytes,sizeof(reset_op_bytes),1);
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,irr_operation_store_provision_empty(
        &reset_op_media,0,sizeof(reset_op_bytes),&identity));
    TEST_ASSERT_TRUE(rt.configureStorageIdentity(identity));
    TEST_ASSERT_TRUE(rt.configureBudgetProfile(irr_test_budget_profile(),true));
    TEST_ASSERT_TRUE(rt.configureOperationStore(&reset_op_media,0,sizeof(reset_op_bytes),0));
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
        rt.reconcileBudgetInventory(IRR_TEST_BUDGET_INVENTORY_UL,0,true));
    TEST_ASSERT_TRUE(rt.beginControlRun(0));
    auto &c=rt.commissioning();
    TEST_ASSERT_TRUE(c.addDevice(100,DeviceRole::Pc,33));
    TEST_ASSERT_TRUE(c.addDevice(1,DeviceRole::Vc,1));
    TEST_ASSERT_TRUE(c.addDevice(2,DeviceRole::Vc,2));
    TEST_ASSERT_TRUE(c.addDevice(3,DeviceRole::Vc,3));
    TEST_ASSERT_TRUE(c.bindDestination(1,0));
    TEST_ASSERT_TRUE(c.bindDestination(2,1));
    TEST_ASSERT_TRUE(c.bindDestination(3,2));
    TEST_ASSERT_TRUE(c.bindZone(1,0,100,1,0));
    TEST_ASSERT_TRUE(c.bindZone(2,1,100,2,1));
    TEST_ASSERT_TRUE(c.bindZone(3,2,100,3,2));
    std::memset(bytes,0xff,sizeof(bytes));
    irr_media_init(&media,IRR_MEDIA_FRAM,bytes,sizeof(bytes),1);
    TEST_ASSERT_EQUAL_INT(IRR_CONFIG_OK,rt.configureConfigurationStore(&media,0,sizeof(bytes),
        staging,qualified,nullptr,0));
    std::memset(reset_line_bytes,0xff,sizeof(reset_line_bytes));
    irr_media_init(&reset_line_media,IRR_MEDIA_FRAM,reset_line_bytes,sizeof(reset_line_bytes),1);
    TEST_ASSERT_TRUE(rt.configureLineStore(&reset_line_media,0,sizeof(reset_line_bytes)));
    auto source=import_port(rt); TEST_ASSERT_TRUE(irr_wc_configuration_set_source(&source));
    status(post(zone_json(1,0,0),0),200); /* id 1, revision 1 */
    status(post(zone_json(2,1,0),1),200); /* id 2, revision 2 */
    status(post(zone_json(3,2,0),2),200); /* id 3, revision 3 */
    status(request("POST","/api/v1/config/owner/zones/delete",
        "{\"id\":\"3\",\"expected_revision\":\"3\"}"),200); /* revision 4, highwater 3 */
    irr_config_snapshot_t before{}; TEST_ASSERT_TRUE(rt.configurationSnapshot(before));
    TEST_ASSERT_EQUAL_UINT64(4,before.revision);
    TEST_ASSERT_EQUAL_UINT64(3,before.highwater);
    TEST_ASSERT_EQUAL_UINT32(2,before.count);
    irr_budget_t budget_before{}; TEST_ASSERT_TRUE(rt.budgetSnapshot(budget_before));
    irr_operation_page_t history_before{};
    auto history_status=rt.operationHistory(0,nullptr,history_before);
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,history_status);
    uint8_t line_before[sizeof(reset_line_bytes)];
    std::memcpy(line_before,reset_line_bytes,sizeof(line_before));

    auto out=request("POST","/api/v1/config/owner/import/reset",reset_body("4"));
    status(out,200); contains(out,"\"committed\":true");
    contains(out,"\"count\":0"); contains(out,"\"revision\":\"5\"");
    contains(out,"\"durable\":false");
    TEST_ASSERT_TRUE(out.find("committed_revision")==std::string::npos);

    irr_config_snapshot_t after{}; TEST_ASSERT_TRUE(rt.configurationSnapshot(after));
    TEST_ASSERT_EQUAL_UINT64(5,after.revision);
    TEST_ASSERT_EQUAL_UINT64(3,after.highwater);
    TEST_ASSERT_EQUAL_UINT32(0,after.count);
    TEST_ASSERT_EQUAL_UINT64(5,rt.effectiveConfigurationRevision());
    TEST_ASSERT_EQUAL_UINT32(0,rt.loop().entryCount());
    /* History, budget and the line (network) fixture remain untouched. */
    irr_operation_page_t history_after{};
    TEST_ASSERT_EQUAL_INT(history_status,rt.operationHistory(0,nullptr,history_after));
    TEST_ASSERT_EQUAL_UINT16(history_before.total,history_after.total);
    TEST_ASSERT_EQUAL_UINT16(history_before.count,history_after.count);
    TEST_ASSERT_EQUAL_MEMORY(&history_before.entries,&history_after.entries,
        sizeof(history_before.entries));
    irr_budget_t budget_after{}; TEST_ASSERT_TRUE(rt.budgetSnapshot(budget_after));
    TEST_ASSERT_EQUAL_MEMORY(&budget_before,&budget_after,sizeof(budget_before));
    TEST_ASSERT_EQUAL_MEMORY(line_before,reset_line_bytes,sizeof(line_before));
    /* A consumed revision is stale and never re-publishes. */
    out=request("POST","/api/v1/config/owner/import/reset",reset_body("4"));
    status(out,409); TEST_ASSERT_TRUE(out.find("committed")==std::string::npos);
    TEST_ASSERT_EQUAL_UINT64(5,rt.effectiveConfigurationRevision());
    TEST_ASSERT_EQUAL_UINT32(0,rt.loop().entryCount());
    TEST_ASSERT_EQUAL_MEMORY(line_before,reset_line_bytes,sizeof(line_before));
}

static void test_runtime_import_apply_publishes_exact_replacement_generation(void)
{
    CcuRuntime rt;
    auto &c=rt.commissioning();
    TEST_ASSERT_TRUE(c.addDevice(100,DeviceRole::Pc,33));
    TEST_ASSERT_TRUE(c.addDevice(1,DeviceRole::Vc,1));
    TEST_ASSERT_TRUE(c.addDevice(2,DeviceRole::Vc,2));
    TEST_ASSERT_TRUE(c.addDevice(3,DeviceRole::Vc,3));
    TEST_ASSERT_TRUE(c.bindDestination(1,0));
    TEST_ASSERT_TRUE(c.bindDestination(2,1));
    TEST_ASSERT_TRUE(c.bindDestination(3,2));
    TEST_ASSERT_TRUE(c.bindZone(1,0,100,1,0));
    TEST_ASSERT_TRUE(c.bindZone(2,1,100,2,1));
    TEST_ASSERT_TRUE(c.bindZone(3,2,100,3,2));
    std::memset(bytes,0xff,sizeof(bytes));
    irr_media_init(&media,IRR_MEDIA_FRAM,bytes,sizeof(bytes),1);
    TEST_ASSERT_EQUAL_INT(IRR_CONFIG_OK,rt.configureConfigurationStore(&media,0,sizeof(bytes),
        staging,qualified,nullptr,0));
    auto source=import_port(rt); TEST_ASSERT_TRUE(irr_wc_configuration_set_source(&source));

    irr_config_zone_t z1; std::memset(&z1,0,sizeof(z1));
    z1.pc_serial=100; z1.vc_serial=1; z1.soil_serial=1; z1.outlet=0;
    z1.plant_count=1; z1.network=IRR_NETWORK_TRUNK; z1.enabled=1;
    z1.policy=IRR_CONFIG_SCHEDULE; z1.basis=IRR_CONFIG_PER_ZONE; z1.dose_ul=50000;
    z1.volume_limit_ul=300000; z1.max_runtime_us=30000000;
    z1.recurrence.kind=IRR_RECUR_DAILY; z1.recurrence.hour=6; z1.recurrence.window_minutes=30;
    irr_config_zone_t z2=z1; z2.vc_serial=2; z2.outlet=1;
    uint64_t id=0,rev=0;
    TEST_ASSERT_EQUAL_INT(IRR_CONFIG_OK,rt.upsertZoneConfiguration(z1,0,id,rev,0));
    TEST_ASSERT_EQUAL_INT(IRR_CONFIG_OK,rt.upsertZoneConfiguration(z2,rev,id,rev,0));
    TEST_ASSERT_EQUAL_UINT64(2,rev);
    irr_config_snapshot_t current{}; TEST_ASSERT_TRUE(rt.configurationSnapshot(current));
    /* Candidate source snapshot: keep zone 2 (changed dose), drop zone 1, add 3. */
    irr_config_snapshot_t candidate=current;
    candidate.count=2;
    candidate.zones[0]=current.zones[1]; candidate.zones[0].dose_ul=60000;
    candidate.zones[1]=z1; candidate.zones[1].id=3; candidate.zones[1].vc_serial=3;
    candidate.zones[1].outlet=2;
    candidate.highwater=3;
    const std::string document=import_document(candidate,
        zone_json(2,1,2,60000)+","+zone_json(3,2,3,50000));
    TEST_ASSERT_FALSE(document.empty());
    auto out=request("POST","/api/v1/config/owner/import/apply",document);
    status(out,200); contains(out,"\"committed\":true"); contains(out,"\"revision\":\"3\"");
    contains(out,"\"count\":2"); TEST_ASSERT_TRUE(out.find("committed_revision")==std::string::npos);
    irr_config_snapshot_t after{}; TEST_ASSERT_TRUE(rt.configurationSnapshot(after));
    TEST_ASSERT_EQUAL_UINT64(3,after.revision);
    TEST_ASSERT_EQUAL_UINT64(3,after.highwater);
    TEST_ASSERT_EQUAL_UINT32(2,after.count);
    TEST_ASSERT_EQUAL_UINT64(2,after.zones[0].id);
    TEST_ASSERT_EQUAL_UINT64(60000,after.zones[0].dose_ul);
    TEST_ASSERT_EQUAL_UINT64(3,after.zones[1].id);
    TEST_ASSERT_EQUAL_UINT64(3,rt.effectiveConfigurationRevision());
    TEST_ASSERT_EQUAL_UINT32(2,rt.loop().entryCount());
    bool saw2=false,saw3=false;
    for(size_t i=0;i<rt.loop().entryCount();++i) {
        TEST_ASSERT_EQUAL_UINT32(3,rt.loop().entry(i).config_revision);
        TEST_ASSERT_NOT_EQUAL_UINT64(1,rt.loop().entry(i).zone_id);
        if(rt.loop().entry(i).zone_id==2) {
            saw2=true; TEST_ASSERT_EQUAL_UINT64(60000,rt.loop().entry(i).volume_ul);
        }
        if(rt.loop().entry(i).zone_id==3) {
            saw3=true; TEST_ASSERT_EQUAL_UINT64(50000,rt.loop().entry(i).volume_ul);
        }
    }
    TEST_ASSERT_TRUE(saw2); TEST_ASSERT_TRUE(saw3);
    /* A consumed revision is stale and never re-publishes. */
    out=request("POST","/api/v1/config/owner/import/apply",document);
    status(out,409); TEST_ASSERT_TRUE(out.find("committed")==std::string::npos);
    TEST_ASSERT_EQUAL_UINT64(3,rt.effectiveConfigurationRevision());
    TEST_ASSERT_EQUAL_UINT32(2,rt.loop().entryCount());
}
static void test_export_round_trips_and_reports_diff(void)
{
    status(request("GET","/api/v1/config/owner/export"),503);
    status(request("GET","/api/v1/config/owner/export",{},"x=1"),400);
    CcuRuntime rt; attach(rt); status(post(zone(0,2)),200);
    uint8_t saved[sizeof(bytes)]; std::memcpy(saved,bytes,sizeof(bytes));
    auto out=request("GET","/api/v1/config/owner/export"); status(out,200);
    contains(out,"\"format\":\"irr.config.export\"");
    contains(out,"\"schema\":1"); contains(out,"\"units\":\"ul_us\"");
    contains(out,"\"source_revision\":\"1\""); contains(out,"\"source_highwater\":\"1\"");
    contains(out,"\"expected_revision\":\"1\"");
    contains(out,"\"zones\":[{\"id\":\"1\"");
    irr_config_snapshot_t snapshot{}; TEST_ASSERT_TRUE(rt.configurationSnapshot(snapshot));
    uint8_t digest[IRR_SHA256_BYTES]; TEST_ASSERT_TRUE(irr_config_snapshot_digest(&snapshot,digest));
    contains(out,("\"identity\":\""+hex_bytes(digest,sizeof(digest))+"\"").c_str());
    /* The exact export body is a valid import candidate with an empty diff. */
    const auto separator=out.find("\r\n\r\n"); TEST_ASSERT_TRUE(separator!=std::string::npos);
    auto replay=request("POST","/api/v1/config/owner/import/validate",out.substr(separator+4));
    status(replay,200); contains(replay,"\"valid\":true"); contains(replay,"\"identity\":\"digest_match\"");
    contains(replay,"\"added\":[],\"removed\":[],\"changed\":[]");
    /* A changed dose is classified without reserving or advancing anything. */
    snapshot.zones[0].dose_ul=60000;
    auto changed=request("POST","/api/v1/config/owner/import/validate",
        import_document(snapshot,zone(0,2,1,60000)));
    status(changed,200); contains(changed,"\"valid\":true");
    contains(changed,"\"diff\":{\"added_count\":0,\"removed_count\":0,\"changed_count\":1,");
    contains(changed,"\"changed\":[{\"id\":\"1\",\"fields\":[\"dose_ul\"]}]");
    TEST_ASSERT_EQUAL_UINT64(1,rt.effectiveConfigurationRevision());
    TEST_ASSERT_EQUAL_MEMORY(saved,bytes,sizeof(bytes));
}
static irr_config_snapshot_t export_order_data;
static bool export_order_snapshot(void *,irr_config_snapshot_t *out,uint64_t *revision)
{
    *out=export_order_data; *revision=out->revision; return true;
}
static irr_config_zone_t off_zone(uint64_t id,uint32_t vc)
{
    irr_config_zone_t z{};
    z.id=id; z.pc_serial=100; z.vc_serial=vc; z.outlet=0; z.plant_count=1;
    z.network=IRR_NETWORK_TRUNK; z.enabled=1; z.policy=IRR_CONFIG_OFF;
    z.basis=IRR_CONFIG_PER_ZONE;
    return z;
}
static void test_export_orders_zones_by_stable_id(void)
{
    export_order_data={};
    export_order_data.valid=export_order_data.ready=true;
    export_order_data.revision=1; export_order_data.highwater=3; export_order_data.count=3;
    export_order_data.zones[0]=off_zone(3,12);
    export_order_data.zones[1]=off_zone(1,10);
    export_order_data.zones[2]=off_zone(2,11);
    irr_wc_configuration_source_t source{nullptr,false,export_order_snapshot,
        fail_upsert,fail_delete,nullptr,nullptr,nullptr,nullptr,nullptr,nullptr};
    TEST_ASSERT_TRUE(irr_wc_configuration_set_source(&source));
    auto out=request("GET","/api/v1/config/owner/export"); status(out,200);
    auto first=out.find("\"id\":\"1\""), second=out.find("\"id\":\"2\""), third=out.find("\"id\":\"3\"");
    TEST_ASSERT_TRUE(first!=std::string::npos && second!=std::string::npos && third!=std::string::npos);
    TEST_ASSERT_TRUE(first<second && second<third);
    contains(out,"\"source_highwater\":\"3\"");
}

static void test_campaign_elapsed_cap_json_roundtrip_and_bounds(void)
{
    CcuRuntime rt; attach(rt);
    status(post(zone(0,2)),200);
    auto out=request("GET","/api/v1/config/owner/zones"); status(out,200);
    contains(out,"\"campaign_max_elapsed_s\":\"3600\"");
    auto full=request("GET","/api/v1/config/owner/export"); status(full,200);
    contains(full,"\"campaign_max_elapsed_s\":\"3600\"");
    /* Absent member is the disabled default, not an invalid document. */
    auto omitted=replace(zone(0,2,1),",\"campaign_max_elapsed_s\":\"3600\"","");
    status(post(omitted,1),200);
    out=request("GET","/api/v1/config/owner/zones"); status(out,200);
    contains(out,"\"campaign_max_elapsed_s\":\"0\"");
    /* Below soak, reserved maximum-1, and UINT32_MAX are rejected. */
    status(post(replace(zone(0,2,1),"\"campaign_max_elapsed_s\":\"3600\"",
        "\"campaign_max_elapsed_s\":\"59\""),2),400);
    status(post(replace(zone(0,2,1),"\"campaign_max_elapsed_s\":\"3600\"",
        "\"campaign_max_elapsed_s\":\"4294967294\""),2),400);
    status(post(replace(zone(0,2,1),"\"campaign_max_elapsed_s\":\"3600\"",
        "\"campaign_max_elapsed_s\":\"4294967295\""),2),400);
    auto validated=request("POST","/api/v1/config/owner/validate",
        "{\"expected_revision\":\"2\",\"zone\":"+
        replace(zone(0,2,1),"\"campaign_max_elapsed_s\":\"3600\"",
                "\"campaign_max_elapsed_s\":\"59\"")+"}");
    status(validated,200); contains(validated,"\"valid\":false");
    contains(validated,"\"reason\":\"invalid_moisture_limits\"");
    /* Largest finite value (UINT32_MAX-2) is accepted. */
    status(post(replace(zone(0,2,1),"\"campaign_max_elapsed_s\":\"3600\"",
        "\"campaign_max_elapsed_s\":\"4294967293\""),2),200);
    out=request("GET","/api/v1/config/owner/zones"); status(out,200);
    contains(out,"\"campaign_max_elapsed_s\":\"4294967293\"");
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_campaign_elapsed_cap_json_roundtrip_and_bounds);
    RUN_TEST(test_elapsed_evidence_api_serialization);
    RUN_TEST(test_explanation_rejects_mismatched_saved_zone);
    RUN_TEST(test_elapsed_evidence_rejects_malformed_adapters);
    RUN_TEST(test_draft_validation_and_explanation_are_strict_pure_reads);
    RUN_TEST(test_preview_strict_query_statuses_and_persisted_policy);
    RUN_TEST(test_preview_preserves_wide_integer_contract);
    RUN_TEST(test_source_lifecycle);
    RUN_TEST(test_real_owner_cas_noop_delete);
    RUN_TEST(test_strict_shapes_and_numeric_types);
    RUN_TEST(test_selected_policy_requires_explicit_fields);
    RUN_TEST(test_real_readback_does_not_mutate_owner_or_media);
    RUN_TEST(test_real_36_zone_bounded_pagination);
    RUN_TEST(test_real_failed_media_keeps_old_entry_and_fences_ready);
    RUN_TEST(test_real_full_media_does_not_claim_commit);
    RUN_TEST(test_deterministic_status_mapping_and_busy_old_entry);
    RUN_TEST(test_browser_safe_revision_and_effective_separation);
    RUN_TEST(test_optional_arm_forwards_strict_cas_without_actuation);
    RUN_TEST(test_real_owner_queued_busy_preserves_entry);
    RUN_TEST(test_dose_only_update_and_lossless_volume_readback);
    RUN_TEST(test_binding_contract_rejects_unbound_and_duplicate);
    RUN_TEST(test_import_validation_is_strict_typed_bounded_and_pure);
    RUN_TEST(test_soil_calibration_revision_json_roundtrip_and_diff);
    RUN_TEST(test_import_apply_commits_atomically_and_reports_only_success);
    RUN_TEST(test_reset_endpoint_is_strict_and_reports_only_success);
    RUN_TEST(test_reset_endpoint_commits_atomic_empty_generation);
    RUN_TEST(test_runtime_import_apply_publishes_exact_replacement_generation);
    RUN_TEST(test_export_round_trips_and_reports_diff);
    RUN_TEST(test_export_orders_zones_by_stable_id);
    return UNITY_END();
}
