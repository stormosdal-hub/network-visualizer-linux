#include "packet_capture.hpp"

#include <arpa/inet.h>
#include <netinet/in.h>
#include <pcap.h>

#include <cstdio>
#include <cstring>

namespace {

std::string macStr(const unsigned char* p) {
    char buf[18];
    std::snprintf(buf, sizeof(buf), "%02x:%02x:%02x:%02x:%02x:%02x",
                  p[0], p[1], p[2], p[3], p[4], p[5]);
    return buf;
}

std::string ipv4Str(const unsigned char* p) {
    in_addr a;
    std::memcpy(&a, p, 4);
    char buf[INET_ADDRSTRLEN];
    return inet_ntop(AF_INET, &a, buf, sizeof(buf)) ? std::string(buf) : std::string();
}

std::string ipv6Str(const unsigned char* p) {
    in6_addr a;
    std::memcpy(&a, p, 16);
    char buf[INET6_ADDRSTRLEN];
    return inet_ntop(AF_INET6, &a, buf, sizeof(buf)) ? std::string(buf) : std::string();
}

const char* ipProtoName(uint8_t proto) {
    switch (proto) {
        case 1:  return "ICMP";
        case 2:  return "IGMP";
        case 6:  return "TCP";
        case 17: return "UDP";
        case 47: return "GRE";
        case 50: return "ESP";
        case 58: return "ICMPv6";
        case 89: return "OSPF";
        default: return "IP";
    }
}

constexpr uint16_t kEthIPv4 = 0x0800;
constexpr uint16_t kEthARP  = 0x0806;
constexpr uint16_t kEthIPv6 = 0x86DD;
constexpr uint16_t kEthVLAN = 0x8100;

}  // namespace

PacketCapture::PacketCapture(DeviceTable& table, const NetInfo& net, const OuiDb& oui)
    : table_(table), net_(net), oui_(oui) {}

PacketCapture::~PacketCapture() {
    stop();
    if (pcap_) pcap_close(static_cast<pcap_t*>(pcap_));
}

std::string PacketCapture::defaultInterface(std::string& errOut) {
    char errbuf[PCAP_ERRBUF_SIZE] = {0};
    pcap_if_t* devs = nullptr;
    if (pcap_findalldevs(&devs, errbuf) != 0) {
        errOut = errbuf;
        return {};
    }
    std::string chosen, firstNonLoop;
    for (pcap_if_t* d = devs; d; d = d->next) {
        const bool loopback = d->flags & PCAP_IF_LOOPBACK;
        const bool up       = d->flags & PCAP_IF_UP;
        const bool running  = d->flags & PCAP_IF_RUNNING;
        if (loopback) continue;
        if (firstNonLoop.empty()) firstNonLoop = d->name;
        if (up && running && d->addresses) { chosen = d->name; break; }
    }
    if (chosen.empty()) chosen = firstNonLoop;
    pcap_freealldevs(devs);
    if (chosen.empty()) errOut = "no suitable non-loopback interface found";
    return chosen;
}

bool PacketCapture::open(const std::string& iface, const std::string& bpf) {
    char errbuf[PCAP_ERRBUF_SIZE] = {0};

    iface_ = iface;
    if (iface_.empty()) {
        std::string e;
        iface_ = defaultInterface(e);
        if (iface_.empty()) { error_ = "interface auto-detect failed: " + e; return false; }
    }

    // snaplen 65535, promiscuous, 200ms read timeout so the loop can
    // poll the stop flag.
    pcap_t* p = pcap_open_live(iface_.c_str(), 65535, 1, 200, errbuf);
    if (!p) { error_ = errbuf; return false; }
    pcap_ = p;

    linkType_ = pcap_datalink(p);
    if (linkType_ != DLT_EN10MB) {
        std::fprintf(stderr,
            "[capture] warning: link type %d on '%s' is not Ethernet; "
            "device discovery works best on a physical Ethernet/Wi-Fi "
            "interface (avoid the 'any' device).\n",
            linkType_, iface_.c_str());
    }

    if (!bpf.empty()) {
        bpf_program prog;
        if (pcap_compile(p, &prog, bpf.c_str(), 1, PCAP_NETMASK_UNKNOWN) != 0) {
            error_ = std::string("bad filter: ") + pcap_geterr(p);
            return false;
        }
        if (pcap_setfilter(p, &prog) != 0) {
            error_ = std::string("setfilter: ") + pcap_geterr(p);
            pcap_freecode(&prog);
            return false;
        }
        pcap_freecode(&prog);
    }
    return true;
}

void PacketCapture::start() {
    if (!pcap_ || running_) return;
    running_ = true;
    thread_ = std::thread(&PacketCapture::run, this);
}

void PacketCapture::stop() {
    if (!running_) return;
    running_ = false;
    if (pcap_) pcap_breakloop(static_cast<pcap_t*>(pcap_));
    if (thread_.joinable()) thread_.join();
}

void PacketCapture::run() {
    pcap_t* p = static_cast<pcap_t*>(pcap_);
    table_.setCaptureAlive(true);
    while (running_) {
        pcap_pkthdr* hdr = nullptr;
        const unsigned char* bytes = nullptr;
        int rc = pcap_next_ex(p, &hdr, &bytes);
        if (rc == 1) {
            handle(hdr, bytes);
        } else if (rc == 0) {
            continue;  // read timeout; check running_ and loop
        } else {
            break;     // PCAP_ERROR or PCAP_ERROR_BREAK
        }
    }
    table_.setCaptureAlive(false);
}

void PacketCapture::handle(const pcap_pkthdr* hdr, const unsigned char* bytes) {
    if (linkType_ != DLT_EN10MB) return;  // only Ethernet is parsed
    const uint32_t caplen = hdr->caplen;
    if (caplen < 14) return;

    Observation obs;
    obs.ts     = static_cast<double>(hdr->ts.tv_sec) + hdr->ts.tv_usec / 1e6;
    obs.length = hdr->len;  // original on-wire length
    obs.dstMac = macStr(bytes + 0);
    obs.srcMac = macStr(bytes + 6);

    uint16_t ethertype = (bytes[12] << 8) | bytes[13];
    uint32_t off = 14;

    // Skip one VLAN tag if present.
    if (ethertype == kEthVLAN && caplen >= 18) {
        ethertype = (bytes[16] << 8) | bytes[17];
        off = 18;
    }

    if (ethertype == kEthARP) {
        obs.proto = "ARP";
        // IPv4-over-Ethernet ARP: sender IP @ +14, target IP @ +24.
        if (caplen >= off + 28) {
            obs.srcIp = ipv4Str(bytes + off + 14);
            obs.dstIp = ipv4Str(bytes + off + 24);
        }
    } else if (ethertype == kEthIPv4) {
        if (caplen < off + 20) { obs.proto = "IPv4"; }
        else {
            uint8_t ihl = (bytes[off] & 0x0f) * 4;
            uint8_t proto = bytes[off + 9];
            obs.proto = ipProtoName(proto);
            obs.srcIp = ipv4Str(bytes + off + 12);
            obs.dstIp = ipv4Str(bytes + off + 16);
            if ((proto == 6 || proto == 17) && caplen >= off + ihl + 4) {
                const unsigned char* l4 = bytes + off + ihl;
                obs.srcPort = (l4[0] << 8) | l4[1];
                obs.dstPort = (l4[2] << 8) | l4[3];
            }
        }
    } else if (ethertype == kEthIPv6) {
        if (caplen < off + 40) { obs.proto = "IPv6"; }
        else {
            uint8_t next = bytes[off + 6];
            obs.proto = ipProtoName(next);
            if (obs.proto == "IP") obs.proto = "IPv6";
            obs.srcIp = ipv6Str(bytes + off + 8);
            obs.dstIp = ipv6Str(bytes + off + 24);
            if ((next == 6 || next == 17) && caplen >= off + 40 + 4) {
                const unsigned char* l4 = bytes + off + 40;
                obs.srcPort = (l4[0] << 8) | l4[1];
                obs.dstPort = (l4[2] << 8) | l4[3];
            }
        }
    } else {
        // Other EtherTypes (LLDP, STP, etc.) still tell us a device exists.
        char buf[16];
        std::snprintf(buf, sizeof(buf), "0x%04x", ethertype);
        obs.proto = buf;
    }

    table_.ingest(obs, net_, oui_);
}
