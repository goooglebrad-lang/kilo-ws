#include "unity.h"
#include "apps/http_access.h"
#include <cstring>
#include <string>
#include <algorithm>

using irr::host::HttpAccess;
void setUp() {}
void tearDown() {}
static irr_http_request_t request(const char *host, const char *origin = "", const char *site = "") {
    irr_http_request_t r{};
    std::strcpy(r.method, "GET"); std::strcpy(r.path, "/api/v1/status");
    std::strcpy(r.host, host); std::strcpy(r.origin, origin); std::strcpy(r.fetch_site, site);
    return r;
}
static void local_authority_and_port_are_pinned() {
    HttpAccess p;
    TEST_ASSERT_TRUE(p.configure("127.0.0.1", false));
    auto unknown_port = request("localhost"); TEST_ASSERT_NOT_NULL(p.denial(unknown_port, 0));
    for (const auto *host : {"localhost:4321", "LOCALHOST:4321", "127.0.0.1:4321", "localhost"}) {
        auto r = request(host); TEST_ASSERT_NULL(p.denial(r, 4321));
    }
    for (const auto *host : {"", "evil.test:4321", "localhost.evil:4321", "localhost:4322", "localhost:04321",
             "localhost:0", "localhost:65536", "localhost:4321,evil", "localhost@evil", "localhost.",
             "[::1]:4321", "127.1:4321", "2130706433:4321", "localhost%00.evil"}) {
        auto r = request(host); TEST_ASSERT_NOT_NULL(p.denial(r, 4321));
    }
}
static void lan_requires_explicit_bounded_configuration() {
    HttpAccess p;
    TEST_ASSERT_FALSE(p.configure("192.168.1.2", false));
    TEST_ASSERT_FALSE(p.configure("0.0.0.0", true));
    for (const auto *bad : {"*", "http://garden.local", "garden.local:8080", "a,b", "-bad", "bad-", "a..b", "bad_name"})
        TEST_ASSERT_FALSE(p.addHost(bad));
    TEST_ASSERT_TRUE(p.addHost("Garden.Local"));
    TEST_ASSERT_TRUE(p.configure("0.0.0.0", true));
    auto r = request("garden.local:4321"); TEST_ASSERT_NULL(p.denial(r, 4321));
    r = request("192.168.1.2:4321"); TEST_ASSERT_NOT_NULL(p.denial(r, 4321));
    HttpAccess bounded;
    for (unsigned i = 0; i < 8; ++i) TEST_ASSERT_TRUE(bounded.addHost("host" + std::to_string(i) + ".local"));
    TEST_ASSERT_FALSE(bounded.addHost("ninth.local"));
    TEST_ASSERT_TRUE(bounded.configure("192.168.1.2", true));
    r = request("192.168.1.2:4321"); TEST_ASSERT_NULL(bounded.denial(r, 4321));
}
static void api_reads_and_preflight_obey_origin_and_metadata() {
    HttpAccess p;
    for (const auto *method : {"GET", "POST", "OPTIONS"}) {
        auto r = request("localhost:4321", "http://localhost:4321", "same-origin");
        std::strcpy(r.method, method); TEST_ASSERT_NULL(p.denial(r, 4321));
        for (const auto *origin : {"null", "https://localhost:4321", "http://localhost:4322", "http://evil.test",
                   "http://localhost:4321/", "http://localhost:4321@evil.test"}) {
            std::strcpy(r.origin, origin); TEST_ASSERT_NOT_NULL(p.denial(r, 4321));
        }
    }
    for (const auto *site : {"cross-site", "same-site", "unknown"}) {
        auto r = request("localhost:4321", "", site); TEST_ASSERT_NOT_NULL(p.denial(r, 4321));
    }
    auto r = request("localhost", "http://localhost", "same-origin");
    TEST_ASSERT_NOT_NULL(p.denial(r, 4321));
    TEST_ASSERT_NULL(p.denial(r, 80));
    r = request("localhost:4321", "http://foreign.test", "cross-site");
    std::strcpy(r.path, "/"); TEST_ASSERT_NULL(p.denial(r, 4321)); // Public landing navigation.
    std::strcpy(r.host, "evil.test:4321"); TEST_ASSERT_NOT_NULL(p.denial(r, 4321));
}
struct Memory {
    std::string input, output; size_t pos = 0;
    static int read(void *ctx, uint8_t *buffer, size_t capacity, size_t *got) {
        auto &m = *static_cast<Memory *>(ctx);
        *got = std::min(capacity, m.input.size() - m.pos);
        std::memcpy(buffer, m.input.data() + m.pos, *got); m.pos += *got; return 0;
    }
    static int write(void *ctx, const uint8_t *buffer, size_t size) {
        static_cast<Memory *>(ctx)->output.append(reinterpret_cast<const char *>(buffer), size); return 0;
    }
};
static unsigned dispatched;
static void mutation(const irr_http_request_t *, irr_http_response_t *response) {
    ++dispatched; irr_http_respond_json(response, 200, "{}", 2);
}
static void guarded_transport_denies_before_body_or_dispatch() {
    HttpAccess p; HttpAccess::Context context{&p, 4321};
    const irr_http_route_t routes[] = {{"POST", "/api/v1/start", mutation}, {"GET", "/api/v1/start", mutation}};
    for (const auto *method : {"POST", "GET", "OPTIONS"}) {
        Memory m;
        m.input = std::string(method) + " /api/v1/start HTTP/1.1\r\nHost: evil.test:4321\r\nContent-Type: application/json\r\nContent-Length: 2\r\n\r\n{}";
        irr_http_stream_t stream{&m, Memory::read, Memory::write}; irr_http_request_t r{}; dispatched = 0;
        TEST_ASSERT_EQUAL_INT(0, irr_http_serve_guarded(&stream, &r, routes, 2, mutation, HttpAccess::guard, &context));
        TEST_ASSERT_EQUAL_UINT(0, dispatched); TEST_ASSERT_TRUE(m.pos < m.input.size());
        TEST_ASSERT_NOT_NULL(std::strstr(m.output.c_str(), "403"));
        TEST_ASSERT_NOT_NULL(std::strstr(m.output.c_str(), "\"mutation_dispatched\":false"));
    }
    Memory m; m.input = "POST /api/v1/start HTTP/1.1\r\nHost: localhost:4321\r\nContent-Type: application/json\r\nContent-Length: 2\r\n\r\n{}";
    irr_http_stream_t stream{&m, Memory::read, Memory::write}; irr_http_request_t r{}; dispatched = 0;
    TEST_ASSERT_EQUAL_INT(0, irr_http_serve_guarded(&stream, &r, routes, 2, mutation, HttpAccess::guard, &context));
    TEST_ASSERT_EQUAL_UINT(1, dispatched);
}
int main() {
    UNITY_BEGIN(); RUN_TEST(local_authority_and_port_are_pinned); RUN_TEST(lan_requires_explicit_bounded_configuration);
    RUN_TEST(api_reads_and_preflight_obey_origin_and_metadata); RUN_TEST(guarded_transport_denies_before_body_or_dispatch);
    return UNITY_END();
}
