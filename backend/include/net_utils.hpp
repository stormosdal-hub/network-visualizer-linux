// Discovery of *local* network facts: which interface we're on, this
// machine's own MAC/IP addresses, the default gateway, and the local
// subnet. These let us classify observed devices (this machine vs.
// gateway vs. a normal LAN host) and decide which IPs to attribute to
// which device.
#pragma once

#include <cstdint>
#include <set>
#include <string>
#include <vector>

struct Ipv4Iface {
    std::string ip;        // dotted-quad, e.g. "192.168.1.42"
    uint32_t    addr = 0;  // host-order address
    uint32_t    mask = 0;  // host-order netmask
};

// A snapshot of the host's networking state. Cheap to copy; gathered
// once at startup (and refreshable if desired).
class NetInfo {
public:
    // Populate from the running system for the given interface. If
    // `iface` is empty, addresses from all interfaces are collected
    // (the gateway is still resolved globally).
    void gather(const std::string& iface);

    const std::string& interface() const { return iface_; }
    const std::string& gatewayIp() const { return gatewayIp_; }
    std::string        subnetCidr() const;       // e.g. "192.168.1.0/24"
    std::string        primaryLocalMac() const;  // best-guess MAC of this host

    bool isLocalMac(const std::string& mac) const;
    bool isLocalIp(const std::string& ip) const;
    bool isGatewayIp(const std::string& ip) const;

    // True when `ip` (dotted-quad IPv4) falls inside one of our local
    // subnets. Non-IPv4 / unparseable input returns false.
    bool onSameLan(const std::string& ip) const;

private:
    std::string             iface_;
    std::set<std::string>   localMacs_;   // lower-case "aa:bb:cc:.."
    std::set<std::string>   localIps_;
    std::vector<Ipv4Iface>  ipv4_;
    std::string             gatewayIp_;
};
