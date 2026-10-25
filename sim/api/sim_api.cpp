#include "sim/api/sim_api.h"

#include <cstdio>
#include <cstring>
#include <string>

#include "shared/comm/json.h"
#include "sim/scenario/runner.h"
#include "sim/world/fault.h"
#include "sim/world/system.h"

using irr::FaultInjector;
using irr::FaultScope;
using irr::HydraulicSystem;

namespace {

struct SimState {
    HydraulicSystem hydraulic;
    FaultInjector faults;
    int64_t now_us = 0;
    int64_t step_dt_us = 10000; /* 10 ms base step */
    double speed = 1.0;
    bool paused = false;
    uint64_t generation = 0;
    uint64_t step_count = 0;
};

SimState g_sim;

void write_json_body(irr_http_response_t *resp, int status, irr_json_writer_t *w)
{
    irr_http_respond_json(resp, status, w->buf, w->len);
}

/* ---- route handlers --------------------------------------------------- */

void handle_world_get(const irr_http_request_t *req, irr_http_response_t *resp)
{
    (void)req;
    char buf[256];
    irr_json_writer_t w;
    irr_json_writer_init(&w, buf, sizeof(buf));
    irr_json_w_obj_begin(&w);
    irr_json_w_key(&w, "tank_l");
    irr_json_w_int(&w, (int64_t)(g_sim.hydraulic.tank_volume() * 1000.0));
    irr_json_w_comma(&w);
    irr_json_w_key(&w, "outflow_ml");
    irr_json_w_int(&w, (int64_t)(g_sim.hydraulic.total_outflow() * 1000.0));
    irr_json_w_comma(&w);
    irr_json_w_key(&w, "pulses");
    irr_json_w_uint(&w, g_sim.hydraulic.pulses());
    irr_json_w_comma(&w);
    irr_json_w_key(&w, "residual_ml");
    irr_json_w_int(&w, (int64_t)(g_sim.hydraulic.mass_balance_residual() * 1000.0));
    irr_json_w_obj_end(&w);
    write_json_body(resp, 200, &w);
}

void handle_world_edit(const irr_http_request_t *req, irr_http_response_t *resp)
{
    /* Body: {"tank_add_l": 0.5} -- model edit (refill). */
    irr_json_reader_t r;
    irr_json_reader_init(&r, (const char *)req->body, req->body_len);
    double add = 0.0;
    if (!irr_json_begin_object(&r)) {
        irr_http_respond_json(resp, 400, "{\"error\":\"bad_request\"}",
                             sizeof("{\"error\":\"bad_request\"}") - 1u);
        return;
    }
    char key[16];
    while (irr_json_next_key(&r, key, sizeof(key))) {
        int64_t v = 0;
        if (strcmp(key, "tank_add_l") == 0) {
            if (!irr_json_read_int(&r, &v)) {
                irr_http_respond_json(resp, 400, "{\"error\":\"bad_request\"}",
                             sizeof("{\"error\":\"bad_request\"}") - 1u);
                return;
            }
            add = (double)v / 1000.0;
        } else {
            irr_json_skip_value(&r);
        }
    }
    if (!irr_json_end_object(&r)) {
        irr_http_respond_json(resp, 400, "{\"error\":\"bad_request\"}",
                             sizeof("{\"error\":\"bad_request\"}") - 1u);
        return;
    }
    (void)g_sim.hydraulic.add_water(add);
    irr_http_respond_json(resp, 200, "{\"ok\":true}", 11);
}

void handle_faults(const irr_http_request_t *req, irr_http_response_t *resp)
{
    /* Body: {"scope":0,"id":1,"active":true} */
    irr_json_reader_t r;
    irr_json_reader_init(&r, (const char *)req->body, req->body_len);
    int scope = -1, id = -1;
    bool active = false;
    if (!irr_json_begin_object(&r)) {
        irr_http_respond_json(resp, 400, "{\"error\":\"bad_request\"}",
                             sizeof("{\"error\":\"bad_request\"}") - 1u);
        return;
    }
    char key[16];
    while (irr_json_next_key(&r, key, sizeof(key))) {
        if (strcmp(key, "active") == 0) {
            if (!irr_json_read_bool(&r, &active)) {
                irr_http_respond_json(resp, 400, "{\"error\":\"bad_request\"}",
                             sizeof("{\"error\":\"bad_request\"}") - 1u);
                return;
            }
        } else if (strcmp(key, "scope") == 0 || strcmp(key, "id") == 0) {
            int64_t v = 0;
            if (!irr_json_read_int(&r, &v)) {
                irr_http_respond_json(resp, 400, "{\"error\":\"bad_request\"}",
                             sizeof("{\"error\":\"bad_request\"}") - 1u);
                return;
            }
            if (strcmp(key, "scope") == 0) {
                scope = (int)v;
            } else {
                id = (int)v;
            }
        } else {
            irr_json_skip_value(&r);
        }
    }
    if (!irr_json_end_object(&r)) {
        irr_http_respond_json(resp, 400, "{\"error\":\"bad_request\"}",
                             sizeof("{\"error\":\"bad_request\"}") - 1u);
        return;
    }
    if (scope < 0 || scope >= (int)FaultScope::Count || id < 0 || id >= IRR_FAULT_IDS_PER_SCOPE) {
        irr_http_respond_json(resp, 400, "{\"error\":\"bad_request\"}",
                             sizeof("{\"error\":\"bad_request\"}") - 1u);
        return;
    }

    FaultScope sc = static_cast<FaultScope>(scope);
    if (active) {
        g_sim.faults.inject(sc, id);
    } else {
        g_sim.faults.clear(sc, id);
    }

    char buf[128];
    irr_json_writer_t w;
    irr_json_writer_init(&w, buf, sizeof(buf));
    irr_json_w_obj_begin(&w);
    irr_json_w_key(&w, "active");
    irr_json_w_bool(&w, g_sim.faults.active(sc, id));
    irr_json_w_obj_end(&w);
    write_json_body(resp, 200, &w);
}

void handle_control(const irr_http_request_t *req, irr_http_response_t *resp)
{
    /* Body: {"action":"pause"|"resume"|"step"|"reset"|"speed","speed":0.5} */
    irr_json_reader_t r;
    irr_json_reader_init(&r, (const char *)req->body, req->body_len);
    std::string action;
    double speed = 0.0;
    bool have_speed = false;
    if (!irr_json_begin_object(&r)) {
        irr_http_respond_json(resp, 400, "{\"error\":\"bad_request\"}",
                             sizeof("{\"error\":\"bad_request\"}") - 1u);
        return;
    }
    char key[16];
    char act[16] = {0};
    while (irr_json_next_key(&r, key, sizeof(key))) {
        if (strcmp(key, "action") == 0) {
            if (!irr_json_read_string(&r, act, sizeof(act))) {
                irr_http_respond_json(resp, 400, "{\"error\":\"bad_request\"}",
                             sizeof("{\"error\":\"bad_request\"}") - 1u);
                return;
            }
        } else if (strcmp(key, "speed") == 0) {
            int64_t v = 0;
            if (!irr_json_read_int(&r, &v)) {
                irr_http_respond_json(resp, 400, "{\"error\":\"bad_request\"}",
                             sizeof("{\"error\":\"bad_request\"}") - 1u);
                return;
            }
            speed = (double)v / 1000.0;
            have_speed = true;
        } else {
            irr_json_skip_value(&r);
        }
    }
    if (!irr_json_end_object(&r)) {
        irr_http_respond_json(resp, 400, "{\"error\":\"bad_request\"}",
                             sizeof("{\"error\":\"bad_request\"}") - 1u);
        return;
    }
    action = act;

    if (action == "pause") {
        g_sim.paused = true;
    } else if (action == "resume") {
        g_sim.paused = false;
    } else if (action == "step") {
        /* single-step even while paused */
        bool was = g_sim.paused;
        g_sim.paused = false;
        irr_sim_api_tick();
        g_sim.paused = was;
    } else if (action == "reset") {
        g_sim.hydraulic = HydraulicSystem{};
        g_sim.hydraulic.init(10.0, 0.5, 0.2, 0.1, 0.001);
        g_sim.faults = FaultInjector{};
        g_sim.now_us = 0;
        g_sim.step_count = 0;
        g_sim.paused = false;
        g_sim.speed = 1.0;
        g_sim.generation++; /* a reset starts a new generation */
    } else if (action == "speed" && have_speed && speed > 0.0) {
        g_sim.speed = speed;
    } else {
        irr_http_respond_json(resp, 400, "{\"error\":\"bad_request\"}",
                             sizeof("{\"error\":\"bad_request\"}") - 1u);
        return;
    }

    char buf[128];
    irr_json_writer_t w;
    irr_json_writer_init(&w, buf, sizeof(buf));
    irr_json_w_obj_begin(&w);
    irr_json_w_key(&w, "paused");
    irr_json_w_bool(&w, g_sim.paused);
    irr_json_w_comma(&w);
    irr_json_w_key(&w, "speed");
    irr_json_w_int(&w, (int64_t)(g_sim.speed * 1000.0));
    irr_json_w_obj_end(&w);
    write_json_body(resp, 200, &w);
}

void handle_engine(const irr_http_request_t *req, irr_http_response_t *resp)
{
    (void)req;
    char buf[128];
    irr_json_writer_t w;
    irr_json_writer_init(&w, buf, sizeof(buf));
    irr_json_w_obj_begin(&w);
    irr_json_w_key(&w, "now_us");
    irr_json_w_int(&w, g_sim.now_us);
    irr_json_w_comma(&w);
    irr_json_w_key(&w, "paused");
    irr_json_w_bool(&w, g_sim.paused);
    irr_json_w_comma(&w);
    irr_json_w_key(&w, "generation");
    irr_json_w_uint(&w, g_sim.generation);
    irr_json_w_comma(&w);
    irr_json_w_key(&w, "steps");
    irr_json_w_uint(&w, g_sim.step_count);
    irr_json_w_obj_end(&w);
    write_json_body(resp, 200, &w);
}

void handle_scenario_run(const irr_http_request_t *req, irr_http_response_t *resp)
{
    (void)req;
    /* Built-in trivial scenario: one observation starts at 0 and is set to 5 at
     * t=10ms; assert it reaches 5. */
    irr::Config cfg;
    cfg.observations["level"] = {0, "ml"};
    irr::Scenario sc;
    sc.id = "builtin-reach";
    sc.duration_ms = 20;
    sc.inputs.push_back({10, "level", 5});
    sc.assertions.push_back({irr::AssertionKind::EVENTUALLY_WITHIN, "level",
                             irr::CmpOp::EQ, 5, 20});

    irr::RunResult result = irr::runScenario(sc, cfg);

    char buf[512];
    irr_json_writer_t w;
    irr_json_writer_init(&w, buf, sizeof(buf));
    irr_json_w_obj_begin(&w);
    irr_json_w_key(&w, "ok");
    irr_json_w_bool(&w, result.ok);
    irr_json_w_comma(&w);
    irr_json_w_key(&w, "id");
    irr_json_w_string(&w, sc.id.c_str());
    irr_json_w_obj_end(&w);
    write_json_body(resp, 200, &w);
}

const irr_http_route_t g_routes[] = {
    {"GET", "/api/v1/world", handle_world_get},
    {"POST", "/api/v1/world", handle_world_edit},
    {"POST", "/api/v1/faults", handle_faults},
    {"POST", "/api/v1/control", handle_control},
    {"GET", "/api/v1/engine", handle_engine},
    {"POST", "/api/v1/scenarios/run", handle_scenario_run},
};

} /* namespace */

extern "C" {

void irr_sim_api_init(void)
{
    g_sim = SimState{};
    g_sim.hydraulic.init(10.0 /* L */, 0.5 /* L/s */, 0.2 /* s */, 0.1 /* s */,
                         0.001 /* L/pulse */);
    g_sim.generation = 1;
}

void irr_sim_api_tick(void)
{
    if (g_sim.paused) {
        return;
    }
    double dt_s = (double)g_sim.step_dt_us * g_sim.speed / 1e6;
    g_sim.hydraulic.apply(g_sim.faults);
    g_sim.hydraulic.step(dt_s);
    g_sim.now_us += (int64_t)((double)g_sim.step_dt_us * g_sim.speed);
    g_sim.step_count++;
}

const irr_http_route_t *irr_sim_api_routes(size_t *count)
{
    *count = sizeof(g_routes) / sizeof(g_routes[0]);
    return g_routes;
}

} /* extern "C" */
