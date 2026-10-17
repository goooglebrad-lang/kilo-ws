#include "webui.h"

#include "../shared/os/os.h"
#include "../controllers/wc.h"

#include <arpa/inet.h>
#include <netinet/in.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

/*
 * webui.c -- embedded HTTP front-end for the water-controller simulator.
 *
 * Spawns a small blocking HTTP server (one task) that serves:
 *   GET /               -> static HTML/JS dashboard
 *   GET /api/status     -> JSON snapshot of the whole system
 *   GET /api/logs       -> JSON of recent log records
 *   POST /api/water/<n> -> trigger manual watering of valve controller n
 *
 * The port is configurable via the SIM_HTTP_PORT environment variable.
 */

#define HTTP_PORT_DEFAULT 8080
#define HTTP_BUF 4096

/* Read the HTTP listen port from SIM_HTTP_PORT, defaulting to 8080. */
static int http_port(void)
{
    const char *env = getenv("SIM_HTTP_PORT");
    return env ? atoi(env) : HTTP_PORT_DEFAULT;
}

/* Single-page dashboard: fetches /api/status and /api/logs every second and
 * renders the system state plus a "water" button per valve controller. */
static const char *INDEX_HTML =
    "<!doctype html><html><head><meta charset='utf-8'><title>TIS Web FrontEnd</title>"
    "<meta name='viewport' content='width=device-width,initial-scale=1'>"
    "<style>"
    "body{font-family:sans-serif;margin:16px;color:#222;background:#f5f6f8}"
    "h1{font-size:20px}.card{background:#fff;border:1px solid #ddd;border-radius:8px;"
    "padding:12px;margin:8px 0;box-shadow:0 1px 2px rgba(0,0,0,.05)}"
    ".ok{color:#2e7d32}.warn{color:#f9a825}.err{color:#c62828}"
    ".grid{display:grid;grid-template-columns:repeat(auto-fill,minmax(180px,1fr));gap:8px}"
    "button{background:#1976d2;color:#fff;border:none;border-radius:4px;padding:4px 10px;cursor:pointer}"
    "table{border-collapse:collapse;width:100%}td,th{border:1px solid #ddd;padding:4px 6px;font-size:12px}"
    "</style></head><body>"
    "<h1>TIS Web FrontEnd <span id='conn' class='err'>disconnected</span></h1>"
    "<div class='card'><b>System</b><div id='sys'>-</div></div>"
    "<div class='card'><b>Pump controller (PC)</b><div id='pc'>-</div></div>"
    "<div class='card'><b>Valve controllers (VC)</b><div class='grid' id='vc'>-</div></div>"
    "<div class='card'><b>Log</b><table id='log'><thead><tr><th>tick</th><th>lvl</th><th>tag</th><th>msg</th></tr></thead><tbody></tbody></table></div>"
    "<script>"
    "async function refresh(){"
    " try{"
    "  let s=await (await fetch('/api/status')).json();"
    "  document.getElementById('conn').className='ok';document.getElementById('conn').textContent='connected';"
    "  document.getElementById('sys').innerHTML='uptime '+Math.round(s.uptime_ms/1000)+'s &middot; mode '+s.pc_mode"
    "   +' &middot; watering '+(s.watering?('VC#'+s.watering_vc):'no')+' &middot; total '+s.total_watered_ml+' ml';"
    "  document.getElementById('pc').innerHTML='present '+s.pc.present+' &middot; pressure '+s.pc.pressure_kpa"
    "   +' kPa &middot; flow '+s.pc.flow_ml_min+' ml/min &middot; level '+s.pc.level_pct+'%';"
    "  let vc='';for(let i=0;i<s.vc.length;i++){let v=s.vc[i];if(!v.present)continue;"
    "   vc+='<div class=\"card\">VC#'+i+' soil '+(v.soil/10).toFixed(1)+'% light '+v.light+' lux temp '+(v.temp/10).toFixed(1)"
    "   +'&deg;C<br><button onclick=\"water('+i+')\">water</button></div>';}"
    "  document.getElementById('vc').innerHTML=vc||'-';"
    "  let l=await (await fetch('/api/logs')).json();let tb='';"
    "  for(let j=l.length-1;j>=0;j--){let e=l[j];tb+='<tr><td>'+e.tick+'</td><td>'+e.level+'</td><td>'+e.tag+'</td><td>'+e.msg+'</td></tr>';}"
    "  document.querySelector('#log tbody').innerHTML=tb;"
    " }catch(e){document.getElementById('conn').className='err';document.getElementById('conn').textContent='disconnected';}"
    "}"
    "async function water(i){await fetch('/api/water/'+i,{method:'POST'});}"
    "setInterval(refresh,1000);refresh();"
    "</script></body></html>";

/*
 * Write a minimal HTTP/1.1 response: status line, Content-Type, Content-Length,
 * Connection: close and CORS header, followed by the body. Each request is
 * served over a fresh connection that is closed afterwards.
 */
static void send_response(int c, const char *status, const char *ctype, const char *body)
{
    char hdr[512];
    int n = snprintf(hdr, sizeof(hdr),
                     "HTTP/1.1 %s\r\nContent-Type: %s\r\nContent-Length: %d\r\n"
                     "Connection: close\r\nAccess-Control-Allow-Origin: *\r\n\r\n",
                     status, ctype, (int)strlen(body));
    send(c, hdr, (size_t)n, 0);
    send(c, body, strlen(body), 0);
}

/*
 * Serialise the current system status into a JSON document: uptime, controller
 * mode, active watering state and the PC + valve-controller telemetry arrays.
 */
static void status_json(char *buf, size_t cap)
{
    wc_status_t s;
    wc_status_snapshot(&s);

    char *p = buf;
    size_t left = cap;
    int n = snprintf(p, left,
        "{\"uptime_ms\":%u,\"pc_mode\":%u,\"watering\":%u,\"watering_vc\":%u,\"total_watered_ml\":%u,"
        "\"pc\":{\"present\":%u,\"pressure_kpa\":%d,\"flow_ml_min\":%d,\"level_pct\":%u,\"voltage_mv\":%d},"
        "\"vc\":[",
        s.uptime_ms, s.pc_mode, s.watering, s.watering_vc, s.total_watered_ml,
        s.pc.present, s.pc.tele.pressure_kpa, s.pc.tele.flow_ml_min, s.pc.tele.level_pct, s.pc.tele.voltage_mv);
    p += n; left -= (size_t)n;

    for (int i = 0; i < WC_VC_MAX; i++) {
        wc_device_t *v = &s.vc[i];
        n = snprintf(p, left, "%s{\"present\":%u,\"soil\":%d,\"light\":%d,\"temp\":%d,\"voltage_mv\":%d}",
                     i ? "," : "",
                     v->present, v->tele.soil_moist_pct, v->tele.light_lux,
                     v->tele.temp_c_x10, v->tele.voltage_mv);
        p += n; left -= (size_t)n;
    }
    snprintf(p, left, "]}");
}

/*
 * Serialise the most recent log records (capped at 200) into a JSON array,
 * newest last. Tags and messages are copied into null-terminated buffers to
 * guarantee safe string formatting.
 */
static void logs_json(char *buf, size_t cap)
{
    uint32_t count = wc_log_count();
    char *p = buf;
    size_t left = cap;
    int n = snprintf(p, left, "["); p += n; left -= (size_t)n;

    uint32_t max = count > 200 ? 200 : count;
    uint32_t start = count - max;
    for (uint32_t i = start; i < count; i++) {
        log_record_t r;
        if (wc_log_read(i, &r) != 0)
            continue;
        char tag[LOG_TAG_LEN * 2], msg[LOG_MSG_LEN * 2];
        for (int k = 0; k < LOG_TAG_LEN; k++) tag[k] = r.tag[k];
        tag[LOG_TAG_LEN - 1] = 0;
        for (int k = 0; k < LOG_MSG_LEN; k++) msg[k] = r.msg[k];
        msg[LOG_MSG_LEN - 1] = 0;
        n = snprintf(p, left, "%s{\"tick\":%u,\"level\":%u,\"tag\":\"%s\",\"msg\":\"%s\"}",
                     i == start ? "" : ",", r.tick_ms, r.level, tag, msg);
        p += n; left -= (size_t)n;
    }
    snprintf(p, left, "]");
}

/*
 * Handle one accepted HTTP connection: read the request head until the blank
 * line terminator, parse method + path, and route to the matching endpoint.
 * Unknown paths return 404.
 */
static void handle_conn(int c)
{
    char req[HTTP_BUF];
    size_t got = 0;
    ssize_t r;
    while (got + 1 < sizeof(req) && (r = recv(c, req + got, sizeof(req) - 1 - got, 0)) > 0) {
        got += (size_t)r;
        req[got] = 0;
        if (strstr(req, "\r\n\r\n"))
            break;
    }

    char method[8] = {0};
    char path[256] = {0};
    sscanf(req, "%7s %255s", method, path);

    if (strncmp(path, "/api/status", 12) == 0) {
        char body[16384];
        status_json(body, sizeof(body));
        send_response(c, "200 OK", "application/json", body);
    } else if (strncmp(path, "/api/logs", 9) == 0) {
        char body[65536];
        logs_json(body, sizeof(body));
        send_response(c, "200 OK", "application/json", body);
    } else if (strncmp(path, "/api/water/", 11) == 0) {
        int idx = atoi(path + 11);
        if (idx >= 0 && idx < WC_VC_MAX) {
            wc_manual_water((uint8_t)idx);
            send_response(c, "200 OK", "application/json", "{\"ok\":true}");
        } else {
            send_response(c, "400 Bad Request", "application/json", "{\"ok\":false}");
        }
    } else if (strcmp(path, "/") == 0) {
        send_response(c, "200 OK", "text/html; charset=utf-8", INDEX_HTML);
    } else {
        send_response(c, "404 Not Found", "text/plain", "not found");
    }
}

/*
 * Server task: create a listening TCP socket on the configured port, then loop
 * forever accepting connections and dispatching them one at a time.
 */
static void webui_run(void *param)
{
    (void)param;
    int srv = socket(AF_INET, SOCK_STREAM, 0);
    if (srv < 0)
        return;
    int one = 1;
    setsockopt(srv, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));

    struct sockaddr_in a;
    memset(&a, 0, sizeof(a));
    a.sin_family = AF_INET;
    a.sin_addr.s_addr = htonl(INADDR_ANY);
    a.sin_port = htons((uint16_t)http_port());
    if (bind(srv, (struct sockaddr *)&a, sizeof(a)) < 0) {
        close(srv);
        return;
    }
    listen(srv, 8);
    printf("[webui] listening on http://127.0.0.1:%d\n", http_port());

    for (;;) {
        int c = accept(srv, NULL, NULL);
        if (c < 0)
            continue;
        handle_conn(c);
        close(c);
    }
}

/* Spawn the HTTP server task. */
void webui_start(void)
{
    os_task_create(webui_run, "webui", 2048, NULL, 2, NULL);
}
