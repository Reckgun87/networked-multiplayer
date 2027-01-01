#include "net_mp/connection.hpp"
#include <cstring>
#include <chrono>
#include <thread>
#include <algorithm>
#include <arpa/inet.h>
#include <sys/socket.h>
#include <unistd.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <fcntl.h>
#include <errno.h>

namespace net_mp {

// UDPTransport implementation
UDPTransport::UDPTransport(const ConnectionConfig& config)
    : config_(config) {}

UDPTransport::~UDPTransport() {
    stop();
}

bool UDPTransport::start() {
    if (running_.load()) return true;
    running_.store(true);
    recv_thread_ = std::thread(&UDPTransport::recv_loop, this);
    return true;
}

void UDPTransport::stop() {
    if (!running_.load()) return;
    running_.store(false);
    if (socket_fd_ >= 0) {
        shutdown(socket_fd_, SHUT_RDWR);
    }
    if (recv_thread_.joinable()) {
        recv_thread_.join();
    }
    if (socket_fd_ >= 0) {
        close(socket_fd_);
        socket_fd_ = -1;
    }
}

bool UDPTransport::send(const u8* data, size_t len) {
    if (socket_fd_ < 0) return false;
    ssize_t sent = sendto(socket_fd_, data, len, 0,
                          reinterpret_cast<const sockaddr*>(&remote_addr_), sizeof(remote_addr_));
    return sent == static_cast<ssize_t>(len);
}

size_t UDPTransport::receive(u8* buffer, size_t max_len) {
    std::unique_lock<std::mutex> lock(recv_mutex_);
    if (recv_queue_.empty()) {
        return 0;
    }
    auto& packet = recv_queue_.front();
    size_t copy_len = std::min(max_len, packet.size());
    std::memcpy(buffer, packet.data(), copy_len);
    recv_queue_.pop();
    return copy_len;
}

bool UDPTransport::is_connected() const noexcept {
    return socket_fd_ >= 0;
}

std::string UDPTransport::remote_address() const {
    char ip[INET_ADDRSTRLEN];
    inet_ntop(AF_INET, &remote_addr_.sin_addr, ip, sizeof(ip));
    return std::string(ip) + ":" + std::to_string(ntohs(remote_addr_.sin_port));
}

bool UDPTransport::bind(u16 port) {
    socket_fd_ = socket(AF_INET, SOCK_DGRAM, 0);
    if (socket_fd_ < 0) return false;
    
    int reuse = 1;
    setsockopt(socket_fd_, SOL_SOCKET, SO_REUSEADDR, &reuse, sizeof(reuse));
    
    // Set buffer sizes
    setsockopt(socket_fd_, SOL_SOCKET, SO_RCVBUF, &config_.recv_buffer_size, sizeof(config_.recv_buffer_size));
    setsockopt(socket_fd_, SOL_SOCKET, SO_SNDBUF, &config_.send_buffer_size, sizeof(config_.send_buffer_size));
    
    // Disable Nagle (not applicable to UDP but good practice)
    if (!config_.enable_nagle) {
        int flag = 1;
        setsockopt(socket_fd_, IPPROTO_TCP, TCP_NODELAY, &flag, sizeof(flag));
    }
    
    // Non-blocking
    int flags = fcntl(socket_fd_, F_GETFL, 0);
    fcntl(socket_fd_, F_SETFL, flags | O_NONBLOCK);
    
    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_ANY);
    addr.sin_port = htons(port);
    
    if (::bind(socket_fd_, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) < 0) {
        close(socket_fd_);
        socket_fd_ = -1;
        return false;
    }
    return true;
}

bool UDPTransport::connect(const std::string& host, u16 port) {
    if (!bind(0)) return false; // Bind to ephemeral port
    
    remote_addr_.sin_family = AF_INET;
    remote_addr_.sin_port = htons(port);
    if (inet_pton(AF_INET, host.c_str(), &remote_addr_.sin_addr) <= 0) {
        return false;
    }
    
    // Connect socket (sets default destination)
    if (::connect(socket_fd_, reinterpret_cast<sockaddr*>(&remote_addr_), sizeof(remote_addr_)) < 0) {
        return false;
    }
    return true;
}

void UDPTransport::recv_loop() {
    u8 buffer[65536];
    sockaddr_in src_addr;
    socklen_t addr_len = sizeof(src_addr);
    
    while (running_.load()) {
        ssize_t len = recvfrom(socket_fd_, buffer, sizeof(buffer), 0,
                               reinterpret_cast<sockaddr*>(&src_addr), &addr_len);
        
        if (len > 0) {
            std::vector<u8> packet(buffer, buffer + len);
            {
                std::lock_guard<std::mutex> lock(recv_mutex_);
                recv_queue_.push(std::move(packet));
            }
            recv_cv_.notify_one();
        } else if (len < 0 && errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR) {
            // Socket error
            break;
        }
        
        // Small sleep to prevent busy loop
        std::this_thread::sleep_for(std::chrono::microseconds(100));
    }
}

// ReliableConnection implementation
ReliableConnection::ReliableConnection(std::unique_ptr<Transport> transport)
    : transport_(std::move(transport)) {}

ReliableConnection::~ReliableConnection() {
    disconnect();
}

bool ReliableConnection::connect(const std::string& host, u16 port) {
    if (state_.load() != ConnectionState::Disconnected) return false;
    
    auto udp = dynamic_cast<UDPTransport*>(transport_.get());
    if (!udp) return false;
    
    state_.store(ConnectionState::Connecting);
    
    if (!udp->connect(host, port)) {
        state_.store(ConnectionState::Disconnected);
        return false;
    }
    
    // Send connect message
    Message msg(MsgType::Connect, send_sequence_++);
    ByteBuffer buf;
    msg.serialize(buf);
    if (!transport_->send(buf.cdata(), buf.size())) {
        state_.store(ConnectionState::Disconnected);
        return false;
    }
    
    running_.store(true);
    update_thread_ = std::thread(&ReliableConnection::run, this);
    
    // Wait for connection ack (with timeout)
    auto start = std::chrono::steady_clock::now();
    while (state_.load() == ConnectionState::Connecting) {
        if (std::chrono::steady_clock::now() - start > config_.timeout) {
            disconnect();
            return false;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    
    return state_.load() == ConnectionState::Connected;
}

bool ReliableConnection::listen(u16 port) {
    auto udp = dynamic_cast<UDPTransport*>(transport_.get());
    if (!udp) return false;
    
    if (!udp->bind(port)) return false;
    
    state_.store(ConnectionState::Connected);
    running_.store(true);
    update_thread_ = std::thread(&ReliableConnection::run, this);
    return true;
}

void ReliableConnection::disconnect() {
    if (state_.load() == ConnectionState::Disconnected) return;
    
    running_.store(false);
    state_.store(ConnectionState::Disconnected);
    
    if (update_thread_.joinable()) {
        update_thread_.join();
    }
    
    transport_->stop();
}

bool ReliableConnection::send(Message&& msg) {
    if (state_.load() != ConnectionState::Connected) return false;
    
    // Assign sequence if not set
    if (msg.header.sequence == 0) {
        msg.header.sequence = send_sequence_++;
    }
    
    // Add to pending if reliable
    if (msg.header.flags & FLAG_RELIABLE) {
        std::lock_guard<std::mutex> lock(pending_mutex_);
        PendingMessage pending;
        pending.msg = std::move(msg);
        pending.sent_time = std::chrono::steady_clock::now();
        pending_[pending.msg.header.sequence] = std::move(pending);
    }
    
    // Serialize and send
    ByteBuffer buf;
    msg.serialize(buf);
    
    stats_.messages_sent.fetch_add(1, std::memory_order_relaxed);
    stats_.bytes_sent.fetch_add(buf.size(), std::memory_order_relaxed);
    stats_.packets_sent.fetch_add(1, std::memory_order_relaxed);
    
    return transport_->send(buf.cdata(), buf.size());
}

bool ReliableConnection::send(MsgType type, std::span<const u8> payload, u8 flags) {
    Message msg(type, send_sequence_++);
    msg.header.flags = flags;
    msg.payload.write_bytes(payload);
    return send(std::move(msg));
}

void ReliableConnection::run() {
    u8 buffer[65536];
    
    while (running_.load()) {
        // Receive
        size_t len = transport_->receive(buffer, sizeof(buffer));
        if (len > 0) {
            handle_received(buffer, len);
        }
        
        // Handle timeouts and retransmissions
        handle_timeout();
        send_heartbeat();
        
        // Call stats callback periodically
        static auto last_stats = std::chrono::steady_clock::now();
        if (std::chrono::steady_clock::now() - last_stats > std::chrono::seconds(1)) {
            if (stats_callback_) stats_callback_(stats_);
            last_stats = std::chrono::steady_clock::now();
        }
        
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
}

void ReliableConnection::handle_received(const u8* data, size_t len) {
    ByteBuffer buf(len);
    buf.write_bytes(std::span<const u8>(data, len));
    
    Message msg;
    if (!Message::deserialize(buf, msg)) {
        return;
    }
    
    stats_.messages_received.fetch_add(1, std::memory_order_relaxed);
    stats_.bytes_received.fetch_add(len, std::memory_order_relaxed);
    stats_.packets_received.fetch_add(1, std::memory_order_relaxed);
    
    // Update receive sequence
    if (msg.header.sequence > recv_sequence_.load()) {
        recv_sequence_.store(msg.header.sequence);
    }
    
    // Handle ACK
    if (msg.header.ack_sequence != 0) {
        process_ack(msg.header.ack_sequence);
    }
    
    // Handle message by type
    switch (msg.header.type) {
        case MsgType::Connect: {
            if (state_.load() == ConnectionState::Connecting) {
                state_.store(ConnectionState::Connected);
                if (state_callback_) state_callback_(ConnectionState::Connected);
            }
            // Send ack
            Message ack(MsgType::ConnectAck, send_sequence_++);
            ack.header.ack_sequence = msg.header.sequence;
            ByteBuffer ack_buf;
            ack.serialize(ack_buf);
            transport_->send(ack_buf.cdata(), ack_buf.size());
            break;
        }
        
        case MsgType::ConnectAck: {
            if (state_.load() == ConnectionState::Connecting) {
                state_.store(ConnectionState::Connected);
                if (state_callback_) state_callback_(ConnectionState::Connected);
            }
            break;
        }
        
        case MsgType::Disconnect: {
            disconnect();
            break;
        }
        
        case MsgType::Heartbeat: {
            // Send ack
            Message ack(MsgType::Ack, send_sequence_++);
            ack.header.ack_sequence = msg.header.sequence;
            ByteBuffer ack_buf;
            ack.serialize(ack_buf);
            transport_->send(ack_buf.cdata(), ack_buf.size());
            break;
        }
        
        case MsgType::Ack: {
            // Handled above via ack_sequence
            break;
        }
        
        default: {
            // Deliver to callback
            if (msg_callback_) {
                msg_callback_(msg);
            }
            break;
        }
    }
}

void ReliableConnection::process_ack(u32 ack_seq) {
    std::lock_guard<std::mutex> lock(pending_mutex_);
    auto it = pending_.find(ack_seq);
    if (it != pending_.end()) {
        // Calculate RTT
        auto rtt = std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now() - it->second.sent_time);
        stats_.rtt_ms.store(static_cast<u32>(rtt.count()));
        
        pending_.erase(it);
    }
}

void ReliableConnection::handle_timeout() {
    auto now = std::chrono::steady_clock::now();
    std::lock_guard<std::mutex> lock(pending_mutex_);
    
    for (auto it = pending_.begin(); it != pending_.end();) {
        auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
            now - it->second.sent_time);
        
        if (elapsed > rto_) {
            if (it->second.retries >= max_retries_) {
                // Give up
                stats_.packets_lost.fetch_add(1, std::memory_order_relaxed);
                it = pending_.erase(it);
            } else {
                // Retransmit
                it->second.retries++;
                it->second.sent_time = now;
                
                ByteBuffer buf;
                it->second.msg.serialize(buf);
                transport_->send(buf.cdata(), buf.size());
                
                stats_.retransmissions.fetch_add(1, std::memory_order_relaxed);
                ++it;
            }
        } else {
            ++it;
        }
    }
    
    // Exponential backoff for RTO
    u32 rtt = stats_.rtt_ms.load();
    if (rtt > 0) {
        rto_ = std::chrono::milliseconds(std::min<u32>(rtt * 4, max_rto_.count()));
    }
}

void ReliableConnection::send_heartbeat() {
    static auto last_heartbeat = std::chrono::steady_clock::now();
    if (std::chrono::steady_clock::now() - last_heartbeat > config_.heartbeat_interval) {
        Message hb(MsgType::Heartbeat, send_sequence_++);
        ByteBuffer buf;
        hb.serialize(buf);
        transport_->send(buf.cdata(), buf.size());
        last_heartbeat = std::chrono::steady_clock::now();
    }
}

void ReliableConnection::retransmit_unacked() {
    // Called from handle_timeout
}

void ReliableConnection::update() {
    // Called from external loop if not using internal thread
    u8 buffer[65536];
    size_t len = transport_->receive(buffer, sizeof(buffer));
    if (len > 0) handle_received(buffer, len);
    handle_timeout();
    send_heartbeat();
}

} // namespace net_mp