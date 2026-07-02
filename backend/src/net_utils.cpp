#include "net_utils.hpp"

#include <arpa/inet.h>
#include <ifaddrs.h>
#include <net/if.h>
#include <netinet/in.h>
#include <netpacket/packet.h>  // struct sockaddr_ll
#include <sys/types.h>

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <sstream>

namespace {

std::string lower(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(),
                   [](unsigned char c) { return std::tolower(c); });
    return s;
}

std::string macFromSockaddrLl(const sockaddr_ll* sll) {
    if (!sll || sll->sll_halen != 6) return {};
    char buf[18];
    std::snprintf(buf, sizeof(buf), "%02x:%02x:%02x:%02x:%02x:%02x",
                  sll->sll_addr[0], sll->sll_addr[1], sll->sll_addr[2],
                  sll->sll_addr[3], sll->sll_addr[4], sll->sll_addr[5]);
    return buf;
}

// Read the IPv4 default gateway from /proc/net/route. The Gateway
// column is a little-endian hex IPv4; the default route is the row
// whose Destination is 00000000.
std::string readDefaultGateway() {
    std::ifstream f("/proc/net/route");
    if (!f) return {};
    std::string line;
    std::getline(f, line);  // header
    while (std::getline(f, line)) {
        std::istringstream ss(line);
        std::string iface, dest, gateway;
        ss >> iface >> dest >> gateway;
        if (dest == "00000000" && !gateway.empty()) {
            uint32_t g = static_cast<uint32_t>(std::strtoul(gateway.c_str(), nullptr, 16));
            // Value is little-endian (network order on LE hosts); turn it
            // into a host-order address then format.
            in_addr a;
            a.s_addr = g;  // already in network byte order on disk
            char buf[INET_ADDRSTRLEN];
            if (inet_ntop(AF_INET, &a, buf, sizeof(buf))) return buf;
        }
    }
    return {};
}

}  // namespace

void NetInfo::gather(const std::string& iface) {
    iface_ = iface;
    localMacs_.clear();
    localIps_.clear();
    ipv4_.clear();

    ifaddrs* ifap = nullptr;
    if (getifaddrs(&ifap) == 0) {
        for (ifaddrs* p = ifap; p; p = p->ifa_next) {
            if (!p->ifa_addr) continue;
            const std::string name = p->ifa_name ? p->ifa_name : "";
            const bool match = iface.empty() || name == iface;

            if (p->ifa_addr->sa_family == AF_PACKET) {
                auto* sll = reinterpret_cast<sockaddr_ll*>(p->ifa_addr);
                std::string mac = macFromSockaddrLl(sll);
                if (!mac.empty() && mac != "00:00:00:00:00:00")
                    localMacs_.insert(lower(mac));
            } else if (p->ifa_addr->sa_family == AF_INET && match) {
                auto* sin = reinterpret_cast<sockaddr_in*>(p->ifa_addr);
                char buf[INET_ADDRSTRLEN];
                if (inet_ntop(AF_INET, &sin->sin_addr, buf, sizeof(buf))) {
                    Ipv4Iface e;
                    e.ip = buf;
                    e.addr = ntohl(sin->sin_addr.s_addr);
                    if (p->ifa_netmask) {
                        auto* nm = reinterpret_cast<sockaddr_in*>(p->ifa_netmask);
                        e.mask = ntohl(nm->sin_addr.s_addr);
                    }
                    ipv4_.push_back(e);
                    localIps_.insert(e.ip);
                }
            } else if (p->ifa_addr->sa_family == AF_INET6 && match) {
                auto* sin6 = reinterpret_cast<sockaddr_in6*>(p->ifa_addr);
                char buf[INET6_ADDRSTRLEN];
                if (inet_ntop(AF_INET6, &sin6->sin6_addr, buf, sizeof(buf)))
                    localIps_.insert(buf);
            }
        }
        freeifaddrs(ifap);
    }

    gatewayIp_ = readDefaultGateway();
}

std::string NetInfo::subnetCidr() const {
    if (ipv4_.empty()) return {};
    const Ipv4Iface& e = ipv4_.front();
    uint32_t network = e.addr & e.mask;
    // Count contiguous mask bits (assumes a well-formed netmask).
    int bits = 0;
    for (uint32_t m = e.mask; m & 0x80000000u; m <<= 1) ++bits;
    in_addr a;
    a.s_addr = htonl(network);
    char buf[INET_ADDRSTRLEN];
    inet_ntop(AF_INET, &a, buf, sizeof(buf));
    return std::string(buf) + "/" + std::to_string(bits);
}

std::string NetInfo::primaryLocalMac() const {
    return localMacs_.empty() ? std::string{} : *localMacs_.begin();
}

bool NetInfo::isLocalMac(const std::string& mac) const {
    return localMacs_.count(lower(mac)) > 0;
}

bool NetInfo::isLocalIp(const std::string& ip) const {
    return localIps_.count(ip) > 0;
}

bool NetInfo::isGatewayIp(const std::string& ip) const {
    return !gatewayIp_.empty() && ip == gatewayIp_;
}

bool NetInfo::onSameLan(const std::string& ip) const {
    if (ip.find(':') != std::string::npos) return false;  // IPv6: skip
    in_addr a;
    if (inet_pton(AF_INET, ip.c_str(), &a) != 1) return false;
    uint32_t host = ntohl(a.s_addr);
    for (const auto& e : ipv4_) {
        if (e.mask && (host & e.mask) == (e.addr & e.mask)) return true;
    }
    return false;
}
