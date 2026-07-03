// The in-memory model of the network: a table of devices (keyed by MAC,
// the way a switch sees a LAN), the communication links between them,
// and a rolling log of recent packets. Thread-safe: the capture thread
// writes via ingest(); the HTTP thread reads via toJson().
#pragma once

#include <atomic>
#include <cstdint>
#include <deque>
#include <map>
#include <mutex>
#include <set>
#include <string>
#include <unordered_map>

#include "net_utils.hpp"
#include "oui.hpp"

// One parsed packet, reduced to the fields we care about.
struct Observation {
    std::string srcMac, dstMac;
    std::string srcIp, dstIp;
    std::string proto;        // "ARP", "TCP", "UDP", "ICMP", "IPv6", ...
    uint16_t    srcPort = 0;
    uint16_t    dstPort = 0;
    uint32_t    length  = 0;  // bytes on the wire
    double      ts      = 0;  // capture timestamp (epoch seconds)
};

// A discovered host on the LAN.
struct Device {
    std::string           mac;
    std::set<std::string> ipv4;
    std::set<std::string> ipv6;
    std::string           vendor;
    uint64_t              packetsSent = 0;
    uint64_t              packetsRecv = 0;
    uint64_t              bytesSent   = 0;
    uint64_t              bytesRecv   = 0;
    double                firstSeen   = 0;
    double                lastSeen    = 0;
    bool                  isLocalMachine = false;  // this host
    bool                  isGateway      = false;  // default router
};

// An undirected "these two talked" edge, with aggregate counters.
struct Link {
    std::string a, b;  // MACs, a < b
    uint64_t    packets = 0;
    uint64_t    bytes   = 0;
    double      lastSeen = 0;
};

class DeviceTable {
public:
    explicit DeviceTable(double startTime) : startTime_(startTime) {}

    // Static facts shown in the UI header. Call once before capture.
    void setMeta(const NetInfo& net, const std::string& iface);

    // Let the capture thread signal whether it is still running.
    void setCaptureAlive(bool alive) { captureAlive_ = alive; }
    bool captureAlive() const { return captureAlive_; }

    // Fold one parsed packet into the model.
    void ingest(const Observation& obs, const NetInfo& net, const OuiDb& oui);

    // Serialize the entire current state as a JSON document.
    std::string toJson(double now) const;

private:
    Device& deviceFor(const std::string& mac, const OuiDb& oui, double ts);

    mutable std::mutex mtx_;
    std::unordered_map<std::string, Device> devices_;  // key: MAC
    std::map<std::string, Link>             links_;     // key: "a|b"
    std::deque<Observation>                 recent_;     // newest at back
    size_t                                  recentCap_ = 250;

    uint64_t totalPackets_ = 0;
    uint64_t totalBytes_   = 0;
    double   startTime_    = 0;

    std::atomic<bool> captureAlive_{false};

    // Meta (set once).
    std::string iface_;
    std::string gatewayIp_;
    std::string subnet_;
    std::string localMac_;
};
