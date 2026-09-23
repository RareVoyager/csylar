#include <array>
#include <functional>
#include <iostream>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "address.h"

namespace {
    void check(bool condition, const std::string& message) {
        if (!condition) {
            throw std::runtime_error(message);
        }
    }

    void expectIP(const rare::IPAddress::ptr& actual, const char* expected, uint16_t port) {
        check(actual != nullptr, "expected an IP address, got nullptr");
        std::array<unsigned char, 16> bytes{};
        const int family = actual->getFamily();
        check(family == AF_INET || family == AF_INET6, "unexpected address family");
        check(inet_pton(family, expected, bytes.data()) == 1, "invalid test fixture");
        const void* raw =
                family == AF_INET
                        ? static_cast<const void*>(&reinterpret_cast<const sockaddr_in*>(actual->getAddr())->sin_addr)
                        : static_cast<const void*>(
                                  &reinterpret_cast<const sockaddr_in6*>(actual->getAddr())->sin6_addr);
        check(std::memcmp(raw, bytes.data(), family == AF_INET ? 4 : 16) == 0,
              std::string("expected ") + expected + ", got " + actual->toString());
        check(actual->getPort() == port, "unexpected port: " + actual->toString());
    }

    using Test = std::pair<std::string, std::function<void()>>;
    std::vector<Test> makeTests() {
        std::vector<Test> tests{
                {"ipv4_parse",
                 [] {
                     expectIP(rare::IPv4Address::Create("192.0.2.129", 8080), "192.0.2.129", 8080);
                 }},
                {"ipv4_default_port",
                 [] {
                     expectIP(rare::IPv4Address::Create("127.0.0.1"), "127.0.0.1", 0);
                 }},
                {"ipv4_invalid",
                 [] {
                     for (const char* input: {"", "300.1.2.3", "127.0.0", "abc"}) {
                         check(!rare::IPv4Address::Create(input, 80), std::string("accepted invalid IPv4: ") + input);
                     }
                 }},
                {"ipv4_constructor",
                 [] {
                     auto addr = std::make_shared<rare::IPv4Address>(0xc0000281, 8080);
                     expectIP(addr, "192.0.2.129", 8080);
                     check(addr->getAddrLen() == sizeof(sockaddr_in), "wrong sockaddr length");
                     check(addr->toString() == "192.0.2.129:8080", "wrong IPv4 formatting");
                     for (uint16_t port: {0, 80, 65535}) {
                         addr->setPort(port);
                         check(addr->getPort() == port, "port round-trip failed");
                     }
                 }},
                {"ipv6_parse",
                 [] {
                     auto addr = rare::IPv6Address::Create("2001:db8::1234", 443);
                     expectIP(addr, "2001:db8::1234", 443);
                     check(addr->getAddrLen() == sizeof(sockaddr_in6), "wrong sockaddr length");
                     check(addr->toString() == "[2001:db8::1234]:443", "wrong IPv6 formatting");
                     addr->setPort(65535);
                     expectIP(addr, "2001:db8::1234", 65535);
                 }},
                {"ipv6_loopback",
                 [] {
                     auto addr = rare::IPv6Address::Create("::1");
                     expectIP(addr, "::1", 0);
                     check(addr->toString() == "[::1]:0", "wrong loopback formatting");
                 }},
                {"ipv6_unspecified",
                 [] {
                     auto addr = std::make_shared<rare::IPv6Address>();
                     expectIP(addr, "::", 0);
                     check(addr->toString() == "[::]:0", "wrong unspecified formatting");
                 }},
                {"ipv6_invalid",
                 [] {
                     for (const char* input: {"", "2001:::1", "gggg::1", "127.0.0.1"}) {
                         check(!rare::IPv6Address::Create(input, 80), std::string("accepted invalid IPv6: ") + input);
                     }
                 }},
                {"address_null",
                 [] {
                     check(!rare::Address::Create(nullptr, 0), "nullptr should be rejected");
                 }},
                {"address_ipv4",
                 [] {
                     rare::IPv4Address original(0x7f000001, 80);
                     expectIP(std::dynamic_pointer_cast<rare::IPAddress>(
                                      rare::Address::Create(original.getAddr(), original.getAddrLen())),
                              "127.0.0.1", 80);
                 }},
                {"address_ipv6",
                 [] {
                     auto original = rare::IPv6Address::Create("::1", 80);
                     check(original != nullptr, "IPv6 fixture creation failed");
                     expectIP(std::dynamic_pointer_cast<rare::IPAddress>(
                                      rare::Address::Create(original->getAddr(), original->getAddrLen())),
                              "::1", 80);
                 }},
                {"address_unknown",
                 [] {
                     sockaddr raw{};
                     raw.sa_family = AF_UNSPEC;
                     auto addr = rare::Address::Create(&raw, sizeof(raw));
                     check(std::dynamic_pointer_cast<rare::UnkownAddress>(addr) != nullptr, "wrong fallback type");
                     check(addr->getFamily() == AF_UNSPEC, "wrong fallback family");
                 }},
                {"ip_create",
                 [] {
                     expectIP(rare::IPAddress::Create("127.0.0.1", 8080), "127.0.0.1", 8080);
                     expectIP(rare::IPAddress::Create("::1", 443), "::1", 443);
                 }},
                {"comparison",
                 [] {
                     rare::IPv4Address a(0x7f000001, 80), b(0x7f000001, 80), c(0x7f000001, 81);
                     check(a == b && !(a != b), "equal addresses compare differently");
                     check(a != c && !(a == c), "different ports compare equal");
                     check(!(a < a) && !(a < b) && !(b < a), "ordering of equal addresses is invalid");
                     check((a < c) != (c < a), "distinct addresses need strict ordering");
                 }},
                {"lookup_ipv4",
                 [] {
                     std::vector<rare::Address::ptr> result;
                     check(rare::Address::Lookup(result, "127.0.0.1:8080", AF_INET, SOCK_STREAM), "lookup failed");
                     check(!result.empty(), "lookup returned no addresses");
                     for (const auto& addr: result) {
                         expectIP(std::dynamic_pointer_cast<rare::IPAddress>(addr), "127.0.0.1", 8080);
                     }
                 }},
                {"lookup_ipv6",
                 [] {
                     expectIP(rare::Address::LookupAnyIPAddress("[::1]:443", AF_INET6, SOCK_STREAM), "::1", 443);
                 }},
                {"lookup_ipv6_bare",
                 [] {
                     expectIP(rare::Address::LookupAnyIPAddress("::1", AF_INET6, SOCK_STREAM), "::1", 0);
                 }},
                {"lookup_any",
                 [] {
                     expectIP(std::dynamic_pointer_cast<rare::IPAddress>(
                                      rare::Address::LookupAny("127.0.0.1:80", AF_INET, SOCK_STREAM)),
                              "127.0.0.1", 80);
                 }},
                {"lookup_invalid",
                 [] {
                     std::vector<rare::Address::ptr> result;
                     check(!rare::Address::Lookup(result, "[invalid", AF_INET6, SOCK_STREAM),
                           "invalid lookup succeeded");
                     check(result.empty(), "failed lookup added results");
                 }},
                {"interfaces_wildcard",
                 [] {
                     std::vector<std::pair<rare::Address::ptr, uint32_t>> result;
                     check(rare::Address::GetInterfaceAddresses(result, "*", AF_UNSPEC), "wildcard lookup failed");
                     check(result.size() == 2, "expected IPv4 and IPv6 wildcard addresses");
                     bool ipv4 = false, ipv6 = false;
                     for (const auto& item: result) {
                         check(item.first != nullptr && item.second == 0, "invalid wildcard address/prefix");
                         auto addr = std::dynamic_pointer_cast<rare::IPAddress>(item.first);
                         if (item.first->getFamily() == AF_INET) {
                             expectIP(addr, "0.0.0.0", 0);
                             ipv4 = true;
                         } else {
                             expectIP(addr, "::", 0);
                             ipv6 = true;
                         }
                     }
                     check(ipv4 && ipv6, "missing wildcard family");
                 }},
                {"interfaces_local",
                 [] {
                     std::multimap<std::string, std::pair<rare::Address::ptr, uint32_t>> result;
                     check(rare::Address::GetInterfaceAddresses(result, AF_INET), "interface enumeration failed");
                     check(!result.empty(), "no local IPv4 interfaces");
                     for (const auto& item: result) {
                         check(!item.first.empty() && item.second.first != nullptr, "invalid interface entry");
                         check(item.second.first->getFamily() == AF_INET && item.second.second <= 32,
                               "invalid interface family/prefix");
                     }
                 }},
                {"unix_path",
                 [] {
                     const std::string path = "/tmp/csylar-address-test.sock";
                     rare::UnixAddress addr(path);
                     check(addr.getFamily() == AF_UNIX, "wrong Unix family");
                     check(addr.getPath() == path && addr.toString() == path, "wrong Unix path");
                     check(addr.getAddrLen() == offsetof(sockaddr_un, sun_path) + path.size() + 1,
                           "Unix length must include only the actual path and terminator");
                 }},
                {"unix_abstract",
                 [] {
                     const std::string path("\0csylar-test", 12);
                     rare::UnixAddress addr(path);
                     check(addr.getPath() == "\\0csylar-test", "wrong abstract path");
                     check(addr.getAddrLen() == offsetof(sockaddr_un, sun_path) + path.size(),
                           "abstract Unix length must not include a terminator");
                 }},
                {"unix_length_setter",
                 [] {
                     rare::UnixAddress addr;
                     const auto length = offsetof(sockaddr_un, sun_path) + 5;
                     addr.setAddrLen(length);
                     check(addr.getAddrLen() == length, "setAddrLen/getAddrLen do not agree");
                 }},
                {"unix_limits",
                 [] {
                     const auto capacity = sizeof(sockaddr_un{}.sun_path);
                     rare::UnixAddress maximum(std::string(capacity - 1, 'x'));
                     check(maximum.getPath().size() == capacity - 1, "maximum path truncated");
                     bool rejected = false;
                     try {
                         rare::UnixAddress tooLong(std::string(capacity, 'x'));
                     } catch (const std::logic_error&) {
                         rejected = true;
                     }
                     check(rejected, "overlong Unix path accepted");
                 }},
        };

        // Per-bit reference calculation avoids duplicating implementation shift/mask logic.
        for (int family: {AF_INET, AF_INET6}) {
            const int width = family == AF_INET ? 32 : 128;
            const std::vector<unsigned> prefixes = family == AF_INET
                                                           ? std::vector<unsigned>{0, 1, 24, 31, 32, 33}
                                                           : std::vector<unsigned>{0, 1, 64, 65, 127, 128, 129};
            for (unsigned prefix: prefixes) {
                for (const std::string operation: {"network", "broadcast", "mask"}) {
                    const std::string name =
                            (family == AF_INET ? "ipv4_" : "ipv6_") + operation + "_" + std::to_string(prefix);
                    tests.emplace_back(name, [family, width, prefix, operation] {
                        rare::IPAddress::ptr original;
                        if (family == AF_INET) {
                            original = std::make_shared<rare::IPv4Address>(0xc0000281, 8080);
                        } else {
                            original = rare::IPv6Address::Create("2001:db8:abcd:1234:9876:5432:1234:5678", 8080);
                        }
                        check(original != nullptr, "fixture creation failed");
                        auto actual = operation == "network"     ? original->networkAddress(prefix)
                                      : operation == "broadcast" ? original->broadcastAddress(prefix)
                                                                 : original->subnetMask(prefix);
                        if (prefix > static_cast<unsigned>(width)) {
                            check(!actual, "out-of-range prefix must return nullptr");
                            return;
                        }
                        std::array<unsigned char, 16> expected{};
                        check(inet_pton(family,
                                        family == AF_INET ? "192.0.2.129" : "2001:db8:abcd:1234:9876:5432:1234:5678",
                                        expected.data()) == 1,
                              "invalid fixture");
                        for (int bit = 0; bit < width; ++bit) {
                            const unsigned char flag = 1u << (7 - bit % 8);
                            const bool networkBit = static_cast<unsigned>(bit) < prefix;
                            if (operation == "mask") {
                                if (networkBit)
                                    expected[bit / 8] |= flag;
                                else
                                    expected[bit / 8] &= static_cast<unsigned char>(~flag);
                            } else if (!networkBit) {
                                if (operation == "broadcast")
                                    expected[bit / 8] |= flag;
                                else
                                    expected[bit / 8] &= static_cast<unsigned char>(~flag);
                            }
                        }
                        char text[INET6_ADDRSTRLEN]{};
                        check(inet_ntop(family, expected.data(), text, sizeof(text)) != nullptr, "inet_ntop failed");
                        expectIP(actual, text, operation == "mask" ? 0 : 8080);
                        expectIP(original, family == AF_INET ? "192.0.2.129" : "2001:db8:abcd:1234:9876:5432:1234:5678",
                                 8080);
                    });
                }
            }
        }
        return tests;
    }
}// namespace

// CTest runs each case in a separate process, so a module crash cannot hide other failures.
int main(int argc, char** argv) {
    const auto tests = makeTests();
    if (argc != 2) {
        std::cerr << "Usage: test_address <case-name|--list>\n";
        return 2;
    }
    if (std::string(argv[1]) == "--list") {
        for (const auto& test: tests)
            std::cout << test.first << '\n';
        return 0;
    }
    for (const auto& test: tests) {
        if (test.first != argv[1])
            continue;
        try {
            test.second();
            std::cout << "[PASS] " << test.first << '\n';
            return 0;
        } catch (const std::exception& error) {
            std::cerr << "[FAIL] " << test.first << ": " << error.what() << '\n';
            return 1;
        }
    }
    std::cerr << "Unknown test case: " << argv[1] << '\n';
    return 2;
}
