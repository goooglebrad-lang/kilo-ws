#include "http_access.h"
#include <arpa/inet.h>
#include <cstdio>
#include <cstring>

namespace irr::host {
HttpAccess::HttpAccess()
{
    hosts_[count_++] = "localhost";
    hosts_[count_++] = "127.0.0.1";
}

bool HttpAccess::hostname(std::string_view input, std::string &normalized)
{
    if (input.empty() || input.size() > 249u) return false;
    normalized.clear(); normalized.reserve(input.size());
    size_t label = 0;
    bool numeric = true;
    for (char c : input) {
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c + ('a' - 'A'));
        if (c == '.') {
            if (!label || normalized.back() == '-') return false;
            label = 0;
        } else {
            if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-') ||
                (!label && c == '-') || ++label > 63u) return false;
            if (!(c >= '0' && c <= '9')) numeric = false;
        }
        normalized.push_back(c);
    }
    if (!label || normalized.back() == '-') return false;
    if (numeric) {
        in_addr address{};
        if (inet_pton(AF_INET, normalized.c_str(), &address) != 1) return false;
    }
    return true;
}

bool HttpAccess::addHost(std::string_view host)
{
    std::string normalized;
    if (!hostname(host, normalized)) return false;
    for (size_t i = 0; i < count_; ++i) if (hosts_[i] == normalized) return true;
    if (custom_ >= 8u || count_ >= hosts_.size()) return false;
    hosts_[count_++] = normalized; ++custom_;
    return true;
}

bool HttpAccess::configure(const char *bind_address, bool allow_lan)
{
    in_addr address{};
    if (!bind_address || inet_pton(AF_INET, bind_address, &address) != 1) return false;
    const uint32_t ip = ntohl(address.s_addr);
    if ((ip >> 24) != 127u && !allow_lan) return false;
    if (ip == 0u) return allow_lan && custom_ > 0u;
    std::string normalized;
    if (!hostname(bind_address, normalized)) return false;
    for (size_t i = 0; i < count_; ++i) if (hosts_[i] == normalized) return true;
    if (count_ >= hosts_.size()) return false;
    hosts_[count_++] = normalized;
    return true;
}

const char *HttpAccess::denial(const irr_http_request_t &request, uint16_t listener_port) const
{
    if (!listener_port) return "access_policy_unavailable";
    std::string_view authority(request.host);
    const size_t colon = authority.find(':');
    const std::string_view name = authority.substr(0, colon);
    std::string normalized;
    if (!hostname(name, normalized)) return "untrusted_host";
    bool matched = false;
    for (size_t i = 0; i < count_; ++i) matched = matched || hosts_[i] == normalized;
    if (!matched) return "untrusted_host";
    if (colon != std::string_view::npos) {
        const auto port = authority.substr(colon + 1u);
        if (port.empty() || port.size() > 5u || (port.size() > 1u && port.front() == '0')) return "untrusted_host";
        unsigned parsed = 0;
        for (char c : port) {
            if (c < '0' || c > '9') return "untrusted_host";
            parsed = parsed * 10u + static_cast<unsigned>(c - '0');
        }
        if (!parsed || parsed != listener_port) return "untrusted_host";
    } else if (listener_port != 80u && (request.origin[0] || request.fetch_site[0])) {
        return "untrusted_host";
    }
    const bool api = !strncmp(request.path, "/api/", 5u);
    if (api || strcmp(request.method, "GET")) {
        if (!irr_http_request_origin_allowed(&request)) return "untrusted_origin";
        if (request.fetch_site[0] && strcmp(request.fetch_site, "same-origin") && strcmp(request.fetch_site, "none"))
            return "untrusted_fetch_site";
    }
    return nullptr;
}

bool HttpAccess::guard(void *ctx, const irr_http_request_t *request, irr_http_response_t *response)
{
    const auto *context = static_cast<const Context *>(ctx);
    const char *reason = context && context->policy && request
        ? context->policy->denial(*request, context->port) : "access_policy_unavailable";
    if (!reason) return true;
    char body[160];
    const int size = snprintf(body, sizeof(body),
        "{\"error\":\"%s\",\"layer\":\"transport\",\"mutation_dispatched\":false}", reason);
    if (size < 0 || static_cast<size_t>(size) >= sizeof(body)) {
        irr_http_respond_json(response, 503, "{}", 2); return false;
    }
    irr_http_respond_json(response, 403, body, static_cast<size_t>(size));
    return false;
}
}
