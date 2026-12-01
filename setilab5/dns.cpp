#include "dns.hpp"

#include <arpa/inet.h>

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <map>
#include <set>
#include <sstream>

namespace dns {

std::string normalizeHost(const std::string& host) {
    std::string h = host;
    if (!h.empty() && h.back() == '.') h.pop_back();
    std::transform(h.begin(), h.end(), h.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return h;
}

bool buildQuery(uint16_t id, const std::string& host, std::vector<uint8_t>& out) {
    const std::string& h = host;
    if (h.empty() || h.size() > kMaxHostnameLen) return false;

    out.clear();
    auto put16 = [&](uint16_t v) {
        out.push_back(static_cast<uint8_t>(v >> kBitsPerByte));
        out.push_back(static_cast<uint8_t>(v & kByteMask));
    };
    put16(id);
    put16(kFlagsStandardQuery);
    put16(kQdCountOne);
    put16(kCountZero);
    put16(kCountZero);
    put16(kCountZero);

    size_t start = 0;
    for (;;) {
        size_t dot = h.find('.', start);
        if (dot == std::string::npos) dot = h.size();
        size_t len = dot - start;
        if (len == 0 || len > kMaxLabelLen) return false;
        out.push_back(static_cast<uint8_t>(len));
        out.insert(out.end(), h.begin() + start, h.begin() + dot);
        if (dot == h.size()) break;
        start = dot + 1;
    }
    out.push_back(kRootLabel);
    put16(kQTypeA);
    put16(kQClassIN);
    return true;
}

static long readName(const uint8_t* p, size_t n, size_t pos, std::string* out) {
    long next = -1;
    int jumps = 0;
    std::string name;
    for (;;) {
        if (pos >= n) return -1;
        uint8_t l = p[pos];
        if (l == kRootLabel) {
            ++pos;
            if (next < 0) next = static_cast<long>(pos);
            break;
        }
        if ((l & kCompressionMask) == kCompressionMask) {
            if (pos + 1 >= n) return -1;
            size_t ptr = (static_cast<size_t>(l & kCompressionPtrMask) << kBitsPerByte) | p[pos + 1];
            if (next < 0) next = static_cast<long>(pos + 2);
            if (++jumps > kMaxNameJumps) return -1;
            pos = ptr;
            continue;
        }
        if (l & kCompressionMask) return -1;
        ++pos;
        if (pos + l > n) return -1;
        if (out) {
            if (!name.empty()) name += '.';
            name.append(reinterpret_cast<const char*>(p + pos), l);
        }
        pos += l;
    }
    if (out) *out = std::move(name);
    return next;
}

namespace {
struct Record {
    std::string owner;
    uint16_t type;
    std::string target;
    in_addr addr;
};

std::string lower(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return s;
}
}

bool parseResponse(const uint8_t* p, size_t n, Answer& out) {
    if (n < kHeaderSize) return false;
    auto get16 = [&](size_t pos) {
        return static_cast<uint16_t>((p[pos] << kBitsPerByte) | p[pos + 1]);
    };

    out = Answer{};
    out.id = get16(0);
    uint16_t flags = get16(2);
    if (!(flags & kFlagResponse)) return false;
    out.rcode = flags & kRcodeMask;
    uint16_t qd = get16(4), an = get16(6);
    const bool truncated = (flags & 0x0200) != 0;
    if (qd != kQdCountOne) return false;

    size_t pos = kHeaderSize;
    std::string qname;
    long next = readName(p, n, pos, &qname);
    if (next < 0 || static_cast<size_t>(next) + kQuestionFixedSize > n) return false;
    uint16_t qtype = get16(static_cast<size_t>(next));
    uint16_t qclass = get16(static_cast<size_t>(next) + kQClassOffset);
    if (qtype != kQTypeA || qclass != kQClassIN) return false;
    out.qname = lower(qname);
    pos = static_cast<size_t>(next) + kQuestionFixedSize;

    std::vector<Record> records;
    for (uint16_t i = 0; i < an; ++i) {
        std::string owner;
        next = readName(p, n, pos, &owner);
        if (next < 0 || static_cast<size_t>(next) + kRrFixedSize > n) {
            if (!truncated) return false;
            break;
        }
        pos = static_cast<size_t>(next);
        uint16_t type = get16(pos), cls = get16(pos + 2), rdlen = get16(pos + 8);
        pos += kRrFixedSize;
        if (pos + rdlen > n) {
            if (!truncated) return false;
            break;
        }
        if (cls == kQClassIN) {
            Record rec{lower(owner), type, std::string(), in_addr{}};
            if (type == kQTypeA && rdlen == kARecordLen) {
                std::memcpy(&rec.addr, p + pos, kARecordLen);
                records.push_back(std::move(rec));
            } else if (type == kQTypeCname) {
                std::string target;
                long nameEnd = readName(p, pos + rdlen, pos, &target);
                if (nameEnd < 0 || static_cast<size_t>(nameEnd) != pos + rdlen) {
                    if (!truncated) return false;
                    break;
                }
                rec.target = lower(target);
                records.push_back(std::move(rec));
            }
        }
        pos += rdlen;
    }

    std::map<std::string, std::string> cnames;
    std::set<std::string> aOwners;
    for (const Record& rec : records) {
        if (rec.type == kQTypeA) aOwners.insert(rec.owner);
    }
    for (const Record& rec : records) {
        if (rec.type != kQTypeCname) continue;
        if (aOwners.count(rec.owner)) return false;
        auto it = cnames.find(rec.owner);
        if (it != cnames.end() && it->second != rec.target) return false;
        cnames[rec.owner] = rec.target;
    }

    std::set<std::string> names;
    std::string cur = out.qname;
    for (;;) {
        if (!names.insert(cur).second) return false;
        auto it = cnames.find(cur);
        if (it == cnames.end()) break;
        cur = it->second;
    }

    for (const Record& rec : records) {
        if (rec.type == kQTypeA && names.count(rec.owner)) out.addrs.push_back(rec.addr);
    }
    return true;
}

bool parseResolverAddress(const std::string& text, sockaddr_in& out) {
    size_t colon = text.find(':');
    if (colon == std::string::npos) return false;
    std::string ip = text.substr(0, colon);
    std::string digits = text.substr(colon + 1);
    if (digits.empty() || digits.size() > kMaxPortDigits ||
        digits.find_first_not_of("0123456789") != std::string::npos) {
        return false;
    }
    long port = std::strtol(digits.c_str(), nullptr, 10);
    if (port < kMinPort || port > kMaxPort) return false;

    sockaddr_in sa{};
    sa.sin_family = AF_INET;
    if (inet_pton(AF_INET, ip.c_str(), &sa.sin_addr) != 1) return false;
    sa.sin_port = htons(static_cast<uint16_t>(port));
    out = sa;
    return true;
}

bool systemResolver(sockaddr_in& out) {
    sockaddr_in sa{};
    sa.sin_family = AF_INET;
    sa.sin_port = htons(kDnsPort);

    std::ifstream f("/etc/resolv.conf");
    std::string line;
    while (std::getline(f, line)) {
        std::istringstream ss(line);
        std::string key, val;
        if ((ss >> key >> val) && key == "nameserver" &&
            inet_pton(AF_INET, val.c_str(), &sa.sin_addr) == 1) {
            out = sa;
            return true;
        }
    }
    return false;
}
}