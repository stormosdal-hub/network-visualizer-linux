#include "device.hpp"

#include <cstdio>
#include <cstdlib>
#include <sstream>
#include <utility>
#include <vector>

#include "json.hpp"

namespace {

// True for ordinary unicast MACs. Filters out broadcast
// (ff:ff:ff:ff:ff:ff) and multicast (low bit of first octet set), which
// we don't want to render as devices.
bool isUnicastMac(const std::string& mac) {
    if (mac.size() < 2) return false;
    unsigned first = std::strtoul(mac.substr(0, 2).c_str(), nullptr, 16);
    if (first & 0x01) return false;                  // multicast / broadcast
    if (mac == "00:00:00:00:00:00") return false;    // unspecified
    return true;
}

bool isLocalIpv6(const std::string& ip) {
    return ip.rfind("fe80", 0) == 0 ||  // link-local
           ip.rfind("fc", 0) == 0 ||    // unique local
           ip.rfind("fd", 0) == 0;
}

std::string fmtTime(double t) {
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%.3f", t);
    return buf;
}

}  // namespace

void DeviceTable::setMeta(const NetInfo& net, const std::string& iface) {
    std::lock_guard<std::mutex> lk(mtx_);
    iface_     = iface;
    gatewayIp_ = net.gatewayIp();
    subnet_    = net.subnetCidr();
    localMac_  = net.primaryLocalMac();
}

// PRECONDITION: caller must hold mtx_.  Only ingest() calls this, and
// ingest() locks mtx_ for its entire scope.
Device& DeviceTable::deviceFor(const std::string& mac, const OuiDb& oui, double ts) {
    auto it = devices_.find(mac);
    if (it == devices_.end()) {
        Device d;
        d.mac       = mac;
        d.vendor    = oui.lookup(mac);
        d.firstSeen = ts;
        d.lastSeen  = ts;
        it = devices_.emplace(mac, std::move(d)).first;
    }
    return it->second;
}

void DeviceTable::ingest(const Observation& obs, const NetInfo& net, const OuiDb& oui) {
    std::lock_guard<std::mutex> lk(mtx_);

    ++totalPackets_;
    totalBytes_ += obs.length;

    // Rolling packet log (newest pushed to the back).
    recent_.push_back(obs);
    if (recent_.size() > recentCap_) recent_.pop_front();

    auto attachIp = [&](Device& d, const std::string& ip) {
        if (ip.empty()) return;
        if (ip.find(':') != std::string::npos) {
            if (isLocalIpv6(ip)) d.ipv6.insert(ip);
        } else if (net.onSameLan(ip) || net.isLocalIp(ip)) {
            d.ipv4.insert(ip);
            if (net.isGatewayIp(ip)) d.isGateway = true;
        }
    };

    const bool srcUni = isUnicastMac(obs.srcMac);
    const bool dstUni = isUnicastMac(obs.dstMac);

    if (srcUni) {
        Device& s = deviceFor(obs.srcMac, oui, obs.ts);
        s.packetsSent += 1;
        s.bytesSent   += obs.length;
        s.lastSeen     = obs.ts;
        if (net.isLocalMac(obs.srcMac)) s.isLocalMachine = true;
        attachIp(s, obs.srcIp);
    }
    if (dstUni) {
        Device& d = deviceFor(obs.dstMac, oui, obs.ts);
        d.packetsRecv += 1;
        d.bytesRecv   += obs.length;
        d.lastSeen     = obs.ts;
        if (net.isLocalMac(obs.dstMac)) d.isLocalMachine = true;
        attachIp(d, obs.dstIp);
    }

    if (srcUni && dstUni && obs.srcMac != obs.dstMac) {
        std::string a = obs.srcMac, b = obs.dstMac;
        if (a > b) std::swap(a, b);
        std::string key = a + "|" + b;
        Link& l = links_[key];
        l.a = a;
        l.b = b;
        l.packets += 1;
        l.bytes   += obs.length;
        l.lastSeen = obs.ts;
    }
}

std::string DeviceTable::toJson(double now) const {
    // Snapshot everything under the lock, then build JSON outside it so
    // the capture thread is never blocked by string formatting.
    std::string iface, gateway, subnet, localMac;
    bool alive = false;
    size_t devCount = 0, linkCount = 0;
    uint64_t totPkts = 0, totBytes = 0;
    double uptime = 0;

    std::vector<std::pair<std::string, Device>> devs;
    std::vector<Link> lnks;
    std::vector<Observation> pkts;

    {
        std::lock_guard<std::mutex> lk(mtx_);

        iface    = iface_;
        gateway  = gatewayIp_;
        subnet   = subnet_;
        localMac = localMac_;
        alive    = captureAlive_;
        devCount = devices_.size();
        linkCount = links_.size();
        totPkts  = totalPackets_;
        totBytes = totalBytes_;
        uptime   = now - startTime_;

        devs.reserve(devices_.size());
        for (const auto& [mac, d] : devices_) devs.emplace_back(mac, d);

        lnks.reserve(links_.size());
        for (const auto& [key, l] : links_) lnks.push_back(l);

        pkts.assign(recent_.begin(), recent_.end());
    }

    // --- build JSON (no lock held) ---
    std::ostringstream o;

    o << "{";

    // ---- meta ----
    o << "\"meta\":{"
      << "\"interface\":"      << json::quote(iface)     << ","
      << "\"gateway\":"        << json::quote(gateway)  << ","
      << "\"subnet\":"         << json::quote(subnet)   << ","
      << "\"localMachineMac\":" << json::quote(localMac) << ","
      << "\"captureAlive\":"   << (alive ? "true" : "false") << ","
      << "\"now\":"            << fmtTime(now)           << ","
      << "\"uptimeSec\":"      << fmtTime(uptime)
      << "},";

    // ---- stats ----
    o << "\"stats\":{"
      << "\"deviceCount\":" << devCount << ","
      << "\"linkCount\":"   << linkCount << ","
      << "\"totalPackets\":" << totPkts << ","
      << "\"totalBytes\":"  << totBytes
      << "},";

    // ---- devices ----
    o << "\"devices\":[";
    bool firstDev = true;
    for (const auto& [mac, d] : devs) {
        if (!firstDev) o << ",";
        firstDev = false;
        o << "{"
          << "\"id\":"      << json::quote(d.mac) << ","
          << "\"mac\":"     << json::quote(d.mac) << ","
          << "\"vendor\":"  << json::quote(d.vendor) << ",";

        o << "\"ipv4\":[";
        bool f = true;
        for (const auto& ip : d.ipv4) { if (!f) o << ","; f = false; o << json::quote(ip); }
        o << "],";

        o << "\"ipv6\":[";
        f = true;
        for (const auto& ip : d.ipv6) { if (!f) o << ","; f = false; o << json::quote(ip); }
        o << "],";

        o << "\"packetsSent\":" << d.packetsSent << ","
          << "\"packetsRecv\":" << d.packetsRecv << ","
          << "\"bytesSent\":"   << d.bytesSent   << ","
          << "\"bytesRecv\":"   << d.bytesRecv   << ","
          << "\"firstSeen\":"   << fmtTime(d.firstSeen) << ","
          << "\"lastSeen\":"    << fmtTime(d.lastSeen)  << ","
          << "\"isLocalMachine\":" << (d.isLocalMachine ? "true" : "false") << ","
          << "\"isGateway\":"      << (d.isGateway ? "true" : "false")
          << "}";
    }
    o << "],";

    // ---- links ----
    o << "\"links\":[";
    bool firstLink = true;
    for (const auto& l : lnks) {
        if (!firstLink) o << ",";
        firstLink = false;
        o << "{"
          << "\"source\":"  << json::quote(l.a) << ","
          << "\"target\":"  << json::quote(l.b) << ","
          << "\"packets\":" << l.packets << ","
          << "\"bytes\":"   << l.bytes   << ","
          << "\"lastSeen\":" << fmtTime(l.lastSeen)
          << "}";
    }
    o << "],";

    // ---- recent packets (newest first) ----
    o << "\"packets\":[";
    bool firstPkt = true;
    for (auto it = pkts.rbegin(); it != pkts.rend(); ++it) {
        const Observation& p = *it;
        if (!firstPkt) o << ",";
        firstPkt = false;
        o << "{"
          << "\"ts\":"      << fmtTime(p.ts) << ","
          << "\"srcMac\":"  << json::quote(p.srcMac) << ","
          << "\"dstMac\":"  << json::quote(p.dstMac) << ","
          << "\"srcIp\":"   << json::quote(p.srcIp) << ","
          << "\"dstIp\":"   << json::quote(p.dstIp) << ","
          << "\"proto\":"   << json::quote(p.proto) << ","
          << "\"srcPort\":" << p.srcPort << ","
          << "\"dstPort\":" << p.dstPort << ","
          << "\"length\":"  << p.length
          << "}";
    }
    o << "]";

    o << "}";
    return o.str();
}
