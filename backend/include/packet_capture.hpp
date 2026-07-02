// Wraps libpcap: opens an interface in promiscuous mode, parses each
// frame down to the fields in `Observation`, and feeds them to the
// DeviceTable. Runs the capture loop on its own thread.
#pragma once

#include <atomic>
#include <string>
#include <thread>

#include "device.hpp"
#include "net_utils.hpp"
#include "oui.hpp"

struct pcap;  // forward declaration of pcap_t's underlying type

class PacketCapture {
public:
    PacketCapture(DeviceTable& table, const NetInfo& net, const OuiDb& oui);
    ~PacketCapture();

    // Open `iface` (empty => auto-select a sensible default). `bpf` is an
    // optional Berkeley Packet Filter expression. Returns false and sets
    // lastError() on failure.
    bool open(const std::string& iface, const std::string& bpf);

    // The interface actually opened (useful after auto-selection).
    const std::string& interface() const { return iface_; }
    const std::string& lastError() const { return error_; }

    void start();  // spawn capture thread
    void stop();   // signal + join

    // Pick a default capture interface, or "" if none is suitable.
    static std::string defaultInterface(std::string& errOut);

private:
    void run();
    void handle(const struct pcap_pkthdr* hdr, const unsigned char* bytes);

    DeviceTable&      table_;
    const NetInfo&    net_;
    const OuiDb&      oui_;
    void*             pcap_     = nullptr;  // pcap_t*
    int               linkType_ = 0;
    std::string       iface_;
    std::string       error_;
    std::thread       thread_;
    std::atomic<bool> running_{false};
};
