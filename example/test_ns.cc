#include <cstdint>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>

#include "ns/ns_protocol.h"
#include "proto/ns_protobuf.pb.h"

namespace {
    using namespace rare::ns;

    constexpr char kDomain[] = "test.ns";
    constexpr char kIp[] = "127.0.0.1";
    constexpr uint16_t kPort = 9010;
    constexpr uint32_t kCmd = 42;
    constexpr uint32_t kWeight = 100;

    void check(bool condition, const char* message) {
        if (!condition) {
            throw std::runtime_error(message);
        }
    }

    void testNodeRegistry() {
        NSDomainSet domains;
        check(!domains.get(kDomain), "unexpected existing domain");
        auto domain = domains.get(kDomain, true);
        check(domain && domains.get(kDomain) == domain, "domain was not created");

        const auto id = NSNode::GetID(kIp, kPort);
        auto node = std::make_shared<NSNode>(kIp, kPort, kWeight);
        check(node->getId() == id, "node ID does not match its IP and port");
        auto other = std::make_shared<NSNode>(kIp, kPort + 1, kWeight);
        check(other->getId() != id, "different ports produced the same node ID");

        domain->add(kCmd, node);
        domain->add(kCmd, other);
        auto nodes = domain->get(kCmd);
        check(nodes && nodes->size() == 2 && nodes->get(id) == node, "nodes were not indexed by ID");

        auto replacement = std::make_shared<NSNode>(kIp, kPort, kWeight + 1);
        domain->add(kCmd, replacement);
        auto updated = nodes->get(id);
        check(nodes->size() == 2 && updated && updated->getWeight() == kWeight + 1, "node weight was not updated");

        check(domain->del(kCmd, id) == replacement && !nodes->get(id), "node was not removed");
        check(domain->del(kCmd, other->getId()) == other && !domain->get(kCmd), "empty command group was not removed");
        domains.del(kDomain);
        check(!domains.get(kDomain), "domain was not removed");
    }

    template<class Message>
    Message roundTrip(const Message& original) {
        std::string bytes;
        check(original.SerializeToString(&bytes), "could not serialize NS message");
        Message decoded;
        check(decoded.ParseFromString(bytes), "could not parse NS message");
        return decoded;
    }

    void testProtobufRoundTrip() {
        RegisterRequest registration;
        auto info = registration.add_infos();
        info->set_domain(kDomain);
        info->add_cmds(kCmd);
        auto node = info->mutable_node();
        node->set_ip(kIp);
        node->set_port(kPort);
        node->set_weight(kWeight);

        const auto decodedRegistration = roundTrip(registration);
        check(decodedRegistration.infos_size() == 1, "REGISTER lost its node information");
        const auto& registered = decodedRegistration.infos(0);
        check(registered.domain() == kDomain && registered.cmds_size() == 1 && registered.cmds(0) == kCmd,
              "REGISTER changed the domain or command");
        check(registered.has_node() && registered.node().ip() == kIp && registered.node().port() == kPort
                      && registered.node().weight() == kWeight,
              "REGISTER changed the IP, port or weight");

        QueryRequest query;
        query.add_domains(kDomain);
        const auto decodedQuery = roundTrip(query);
        check(decodedQuery.domains_size() == 1 && decodedQuery.domains(0) == kDomain, "QUERY changed the domain");

        NotifyMessage notification;
        auto update = notification.add_updates();
        update->set_domain(kDomain);
        update->set_cmd(kCmd);
        update->add_nodes()->CopyFrom(*node);
        notification.add_dels()->CopyFrom(*update);
        const auto decodedNotification = roundTrip(notification);
        check(decodedNotification.updates_size() == 1 && decodedNotification.dels_size() == 1,
              "NODE_CHANGE lost an update or deletion");
        const auto& added = decodedNotification.updates(0);
        const auto& removed = decodedNotification.dels(0);
        check(added.domain() == kDomain && added.cmd() == kCmd && added.nodes_size() == 1
                      && added.nodes(0).weight() == kWeight,
              "NODE_CHANGE changed the update");
        check(removed.domain() == kDomain && removed.cmd() == kCmd && removed.nodes_size() == 1
                      && removed.nodes(0).ip() == kIp && removed.nodes(0).port() == kPort,
              "NODE_CHANGE changed the deletion");
    }
}

int main(int argc, char** argv) {
    const std::string_view test = argc == 2 ? argv[1] : "";
    try {
        if (argc == 1 || test == "protobuf_round_trip") {
            testProtobufRoundTrip();
            std::cout << "protobuf_round_trip passed\n";
        }
        if (argc == 1 || test == "node_registry") {
            testNodeRegistry();
            std::cout << "node_registry passed\n";
        } else if (test != "protobuf_round_trip") {
            std::cerr << "usage: test_ns [node_registry|protobuf_round_trip]\n";
            return 2;
        }
    } catch (const std::exception& error) {
        std::cerr << "test_ns: " << error.what() << '\n';
        return 1;
    }
    return 0;
}
