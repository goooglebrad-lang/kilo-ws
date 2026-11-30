#ifndef IRR_APPS_HTTP_ACCESS_H
#define IRR_APPS_HTTP_ACCESS_H

#include "shared/net/http.h"
#include <array>
#include <string>
#include <string_view>

namespace irr::host {
/** Fixed host allowlist for the direct plaintext host service, not authentication. */
class HttpAccess {
public:
    HttpAccess();
    bool addHost(std::string_view host);
    bool configure(const char *bind_address, bool allow_lan);
    const char *denial(const irr_http_request_t &request, uint16_t listener_port) const;
    struct Context { const HttpAccess *policy; uint16_t port; };
    static bool guard(void *ctx, const irr_http_request_t *request, irr_http_response_t *response);
private:
    static bool hostname(std::string_view input, std::string &normalized);
    std::array<std::string, 11> hosts_;
    size_t count_ = 0, custom_ = 0;
};
}
#endif
