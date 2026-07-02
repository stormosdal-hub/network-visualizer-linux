// MAC-address vendor lookup (OUI = Organizationally Unique Identifier,
// the first 3 octets of a MAC). Ships with a small built-in table of
// common vendors and can optionally load the full IEEE list at runtime.
#pragma once

#include <string>
#include <unordered_map>

class OuiDb {
public:
    OuiDb();  // seeds the built-in table

    // Optionally merge a larger vendor list from disk. Supported formats
    // (auto-detected per line):
    //   - Wireshark "manuf":   AA:BB:CC <tab> Short <tab> Long
    //   - IEEE oui.csv:        Registry,Assignment,Org Name,Org Address
    // Returns the number of entries loaded, or -1 if the file is missing.
    long loadFile(const std::string& path);

    // Returns the vendor for a MAC string (any case, ':'/'-' separated),
    // or "" if unknown.
    std::string lookup(const std::string& mac) const;

    size_t size() const { return table_.size(); }

private:
    // Keyed by the 6-hex-digit uppercase OUI, e.g. "F4F5E8".
    std::unordered_map<std::string, std::string> table_;
};
