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
    return static_cast<CcuRuntime *>(ctx)->explainZoneConfiguration(id,revision,*out);
}
static irr_wc_configuration_source_t port(CcuRuntime &rt)
{
    preview_now=0;
    return {&rt,false,snapshot,upsert,remove_zone,nullptr,preview,validate_draft,explain};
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
static std::string request(const char *method,const char *path,const std::string &body={},const std::string &query={})
{
    static const irr_http_route_t routes[]={
        {"GET","/api/v1/config/owner",irr_wc_configuration_status},
        {"GET","/api/v1/config/owner/zones",irr_wc_configuration_zones},
        {"POST","/api/v1/config/owner/zones",irr_wc_configuration_upsert},
        {"POST","/api/v1/config/owner/zones/delete",irr_wc_configuration_delete},
        {"GET","/api/v1/config/owner/preview",irr_wc_configuration_preview},
        {"POST","/api/v1/config/owner/validate",irr_wc_configuration_validate},
        {"GET","/api/v1/config/owner/explain",irr_wc_configuration_explain},
        {"POST","/api/v1/control/arm",irr_wc_configuration_arm}
    };
    Exchange e;
    e.input=std::string(method)+" "+path+(query.empty()?"":"?"+query)+" HTTP/1.1\r\nHost: localhost\r\nContent-Type: application/json\r\nContent-Length: "+std::to_string(body.size())+"\r\n\r\n"+body;
    irr_http_stream_t stream{&e,read_stream,write_stream}; irr_http_request_t req{};
    TEST_ASSERT_EQUAL_INT(0,irr_http_serve(&stream,&req,routes,sizeof(routes)/sizeof(routes[0])));
    return e.output;
}
static void contains(const std::string &s,const char *needle) { TEST_ASSERT_NOT_NULL_MESSAGE(std::strstr(s.c_str(),needle),s.c_str()); }
static void status(const std::string &s,int code) { contains(s,("HTTP/1.1 "+std::to_string(code)+" ").c_str()); }
static std::string zone(unsigned index=0,unsigned policy=0,uint64_t id=0,uint64_t dose=50000)
{
    unsigned vc=index<32?index+1:0,pc=index==35?101:100,outlet=index<32||index==35?0:index-31;
    std::string s="{\"id\":\""+std::to_string(id)+"\",\"pc_serial\":"+std::to_string(pc)+",\"vc_serial\":"+std::to_string(vc)+",\"soil_serial\":1,\"outlet\":"+std::to_string(outlet)+",\"plant_count\":1,\"network\":"+std::to_string(vc?2:1)+",\"policy\":"+std::to_string(policy)+",\"basis\":0";
    if(policy!=0) s+=",\"dose_ul\":\""+std::to_string(dose)+"\",\"volume_limit_ul\":\"300000\",\"max_runtime_us\":\"30000000\",\"recurrence\":{\"kind\":1,\"weekday_mask\":0,\"n_days\":0,\"day_of_month\":0,\"anchor_epoch\":\"0\",\"hour\":6,\"minute\":0,\"window_minutes\":30}";
    if(policy==2) s+=",\"moisture\":{\"daily_cap_ul\":\"1000000\",\"campaign_cap_ul\":\"600000\",\"dry_threshold_permille\":300,\"wet_threshold_permille\":600,\"soak_minutes\":1,\"max_sample_age_us\":\"1000000\",\"sensor_warmup_us\":\"1000\",\"max_campaign_doses\":3}";
    return s+"}";
}
static std::string post(const std::string &z,uint64_t rev=0)
{
    return request("POST","/api/v1/config/owner/zones","{\"expected_revision\":\""+std::to_string(rev)+"\",\"zone\":"+z+"}");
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
        replace(valid,"\"basis\":0","\"basis\":0,\"unknown\":0"),
        replace(valid,"\"hour\":6","\"hour\":6,\"hour\":6"),
        replace(valid,"\"max_campaign_doses\":3","\"max_campaign_doses\":3,\"unknown\":0"),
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
static bool prepare(void *,const irr_config_zone_t *,const irr_config_zone_t *) { return true; }
static void test_real_36_zone_bounded_pagination(void)
{
    std::memset(bytes,0xff,sizeof(bytes)); irr_media_init(&media,IRR_MEDIA_FRAM,bytes,sizeof(bytes),1);
    irr_config_service_init(&service,&media,0,sizeof(bytes),qualified,prepare,nullptr);
    TEST_ASSERT_EQUAL_INT(IRR_CONFIG_OK,irr_config_service_recover(&service,&staging));
    irr_wc_configuration_source_t source{nullptr,false,service_snapshot,service_upsert,service_delete,nullptr,nullptr,nullptr,nullptr};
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
    irr_wc_configuration_source_t source{nullptr,true,split_snapshot,fail_upsert,fail_delete,nullptr,nullptr,nullptr,nullptr};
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
    irr_wc_configuration_source_t source{nullptr,true,split_snapshot,fail_upsert,fail_delete,nullptr,wide_preview,nullptr,nullptr};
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

int main(void)
{
    UNITY_BEGIN();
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
    return UNITY_END();
}
