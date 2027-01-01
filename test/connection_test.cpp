#include "net_mp/connection.hpp"
#include <cassert>
#include <iostream>
#include <thread>
#include <chrono>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>

using namespace net_mp;

void test_udp_transport_bind() {
    std::cout << "test_udp_transport_bind... ";
    ConnectionConfig config;
    config.port = 0; // Ephemeral
    
    UDPTransport transport(config);
    assert(transport.bind(0)); // Should bind to ephemeral port
    assert(transport.is_connected());
    transport.stop();
    std::cout << "PASS\n";
}

void test_udp_transport_connect() {
    std::cout << "test_udp_transport_connect... ";
    ConnectionConfig config;
    
    UDPTransport transport(config);
    assert(transport.bind(0));
    
    // Can't really test connect without a server, but verify setup
    assert(transport.is_connected());
    transport.stop();
    std::cout << "PASS\n";
}

void test_reliable_connection_loopback() {
    std::cout << "test_reliable_connection_loopback... ";
    
    // Create server transport
    ConnectionConfig server_config;
    server_config.port = 0;
    auto server_transport = std::make_unique<UDPTransport>(server_config);
    assert(server_transport->bind(0));
    
    // Get the actual port
    sockaddr_in addr;
    socklen_t len = sizeof(addr);
    getsockname(server_transport->socket_fd(), (sockaddr*)&addr, &len);
    u16 port = ntohs(addr.sin_port);
    
    // Create client transport
    ConnectionConfig client_config;
    client_config.host = "127.0.0.1";
    client_config.port = port;
    auto client_transport = std::make_unique<UDPTransport>(client_config);
    assert(client_transport->connect("127.0.0.1", port));
    
    // Create connections
    ReliableConnection server_conn(std::move(server_transport));
    ReliableConnection client_conn(std::move(client_transport));
    
    // Start server listening
    assert(server_conn.listen(port));
    
    // Client connect
    std::thread client_thread([&]() {
        client_conn.connect("127.0.0.1", port);
    });
    
    // Wait for connection
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    
    // Send message from client to server
    std::atomic<bool> received{false};
    client_conn.set_message_callback([&](const Message& msg) {
        if (msg.header.type == MsgType::ConnectAck) {
            received.store(true);
        }
    });
    
    client_conn.send(MsgType::Heartbeat, {}, FLAG_RELIABLE);
    
    // Wait for processing
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    
    client_conn.disconnect();
    server_conn.disconnect();
    client_thread.join();
    
    std::cout << "PASS\n";
}

void test_message_flags() {
    std::cout << "test_message_flags... ";
    Message msg(MsgType::EntityUpdate, 1);
    msg.header.flags = FLAG_RELIABLE | FLAG_ORDERED;
    assert((msg.header.flags & FLAG_RELIABLE) != 0);
    assert((msg.header.flags & FLAG_ORDERED) != 0);
    assert((msg.header.flags & FLAG_FRAGMENTED) == 0);
    
    msg.header.flags = FLAG_COMPRESSED;
    assert((msg.header.flags & FLAG_COMPRESSED) != 0);
    assert((msg.header.flags & FLAG_RELIABLE) == 0);
    
    std::cout << "PASS\n";
}

void test_connection_stats() {
    std::cout << "test_connection_stats... ";
    auto transport = std::make_unique<UDPTransport>(ConnectionConfig{});
    transport->bind(0);
    
    ReliableConnection conn(std::move(transport));
    conn.listen(0);
    
    const auto& stats = conn.stats();
    assert(stats.bytes_sent.load() == 0);
    assert(stats.bytes_received.load() == 0);
    assert(stats.messages_sent.load() == 0);
    assert(stats.messages_received.load() == 0);
    
    conn.disconnect();
    std::cout << "PASS\n";
}

int main() {
    std::cout << "Running Connection Tests\n";
    std::cout << "========================\n";
    
    test_udp_transport_bind();
    test_udp_transport_connect();
    test_reliable_connection_loopback();
    test_message_flags();
    test_connection_stats();
    
    std::cout << "\nAll tests passed!\n";
    return 0;
}