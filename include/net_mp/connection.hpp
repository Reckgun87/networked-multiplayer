#pragma once

#include "serialization.hpp"
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>
#include <atomic>
#include <thread>
#include <mutex>
#include <queue>
#include <condition_variable>
#include <chrono>
#include <unordered_map>
#include <netinet/in.h>
#include <sys/socket.h>

namespace net_mp {

// Game event for server-side logic
struct GameEvent {
    enum Type {
        PlayerJoin,
        PlayerLeave,
        PlayerSpawn,
        PlayerDeath,
        ScoreChange,
        ChatMessage,
        Custom
    } type;
    u32 player_id = 0;
    u32 entity_id = 0;
    ByteBuffer data;
};

// Message types
enum class MsgType : u8 {
    // Connection
    Connect = 0x01,
    ConnectAck = 0x02,
    Disconnect = 0x03,
    Heartbeat = 0x04,
    
    // State sync
    FullState = 0x10,
    DeltaState = 0x11,
    EntityCreate = 0x12,
    EntityDestroy = 0x13,
    EntityUpdate = 0x14,
    
    // Input
    PlayerInput = 0x20,
    InputAck = 0x21,
    
    // Events
    ChatMessage = 0x30,
    GameEvent = 0x31,
    
    // Reliable delivery
    Ack = 0x40,
    Nak = 0x41,
    ResendRequest = 0x42,
};

// Message header (fixed size)
struct alignas(4) MessageHeader {
    u32 magic = 0x4E45544D; // "MNET" in little-endian
    u16 version = 1;
    MsgType type;
    u8 flags;
    u32 sequence;
    u32 ack_sequence;
    u32 payload_size;
    
    static constexpr size_t SIZE = 4 + 2 + 1 + 1 + 4 + 4 + 4; // 20 bytes
    
    void serialize(ByteBuffer& buf) const {
        buf.write_u32(magic);
        buf.write_u16(version);
        buf.write_u8(static_cast<u8>(type));
        buf.write_u8(flags);
        buf.write_u32(sequence);
        buf.write_u32(ack_sequence);
        buf.write_u32(payload_size);
    }
    
    static bool deserialize(ByteBuffer& buf, MessageHeader& out) {
        return buf.read_u32(out.magic) &&
               buf.read_u16(out.version) &&
               buf.read_u8(reinterpret_cast<u8&>(out.type)) &&
               buf.read_u8(out.flags) &&
               buf.read_u32(out.sequence) &&
               buf.read_u32(out.ack_sequence) &&
               buf.read_u32(out.payload_size);
    }
};

// Message flags
enum MsgFlags : u8 {
    FLAG_NONE = 0,
    FLAG_RELIABLE = 1 << 0,      // Requires ACK
    FLAG_ORDERED = 1 << 1,       // Ordered delivery
    FLAG_FRAGMENTED = 1 << 2,    // Part of larger message
    FLAG_COMPRESSED = 1 << 3,    // Payload compressed
};

// Complete message
struct Message {
    MessageHeader header;
    ByteBuffer payload;
    
    Message() = default;
    Message(MsgType t, u32 seq) : header{.type = t, .sequence = seq} {}
    
    size_t total_size() const noexcept { 
        return MessageHeader::SIZE + payload.size(); 
    }
    
    void serialize(ByteBuffer& buf) const {
        // Create a copy of header with updated payload size
        MessageHeader h = header;
        h.payload_size = static_cast<u32>(payload.size());
        h.serialize(buf);
        buf.write_bytes(payload.data());
    }
    
    static bool deserialize(ByteBuffer& buf, Message& out) {
        if (!MessageHeader::deserialize(buf, out.header)) return false;
        if (buf.remaining() < out.header.payload_size) return false;
        
        out.payload = ByteBuffer(out.header.payload_size);
        out.payload.write_bytes(buf.data().subspan(buf.read_position(), out.header.payload_size));
        buf.set_read_position(buf.read_position() + out.header.payload_size);
        return true;
    }
};

// Connection state
enum class ConnectionState {
    Disconnected,
    Connecting,
    Connected,
    Disconnecting,
};

// Connection configuration
struct ConnectionConfig {
    std::string host;
    u16 port = 0;
    u32 send_buffer_size = 64 * 1024;
    u32 recv_buffer_size = 64 * 1024;
    std::chrono::milliseconds heartbeat_interval{1000};
    std::chrono::milliseconds timeout{5000};
    u16 mtu = 1400;
    bool enable_nagle = false;
    bool enable_reliable = true;
};

// Statistics
struct ConnectionStats {
    std::atomic<u64> bytes_sent{0};
    std::atomic<u64> bytes_received{0};
    std::atomic<u64> messages_sent{0};
    std::atomic<u64> messages_received{0};
    std::atomic<u64> packets_sent{0};
    std::atomic<u64> packets_received{0};
    std::atomic<u64> packets_lost{0};
    std::atomic<u64> retransmissions{0};
    std::atomic<u32> rtt_ms{0};
    std::atomic<u32> jitter_ms{0};
};

// Abstract transport interface
class Transport {
public:
    virtual ~Transport() = default;
    virtual bool start() = 0;
    virtual void stop() = 0;
    virtual bool send(const u8* data, size_t len) = 0;
    virtual size_t receive(u8* buffer, size_t max_len) = 0;
    virtual bool is_connected() const noexcept = 0;
    virtual std::string remote_address() const = 0;
};

// UDP transport
class UDPTransport : public Transport {
public:
    UDPTransport(const ConnectionConfig& config);
    ~UDPTransport() override;
    
    UDPTransport(const UDPTransport&) = delete;
    UDPTransport& operator=(const UDPTransport&) = delete;
    
    bool start() override;
    void stop() override;
    bool send(const u8* data, size_t len) override;
    size_t receive(u8* buffer, size_t max_len) override;
    bool is_connected() const noexcept override;
    std::string remote_address() const override;
    
    bool bind(u16 port);
    bool connect(const std::string& host, u16 port);
    int socket_fd() const noexcept { return socket_fd_; }

private:
    ConnectionConfig config_;
    int socket_fd_ = -1;
    sockaddr_in remote_addr_;
    std::atomic<bool> running_{false};
    std::thread recv_thread_;
    std::mutex recv_mutex_;
    std::queue<std::vector<u8>> recv_queue_;
    std::condition_variable recv_cv_;
    
    void recv_loop();
};

// Reliable connection with sequencing, ACKs, retransmission
class ReliableConnection {
public:
    using MessageCallback = std::function<void(const Message&)>;
    using StateChangeCallback = std::function<void(ConnectionState)>;
    using StatsCallback = std::function<void(const ConnectionStats&)>;
    
    explicit ReliableConnection(std::unique_ptr<Transport> transport);
    ~ReliableConnection();
    
    ReliableConnection(const ReliableConnection&) = delete;
    ReliableConnection& operator=(const ReliableConnection&) = delete;
    
    bool connect(const std::string& host, u16 port);
    bool listen(u16 port);
    void disconnect();
    
    // Send message (reliable if FLAG_RELIABLE set)
    bool send(Message&& msg);
    bool send(MsgType type, std::span<const u8> payload, u8 flags = FLAG_RELIABLE);
    
    // Callbacks
    void set_message_callback(MessageCallback cb) { msg_callback_ = std::move(cb); }
    void set_state_callback(StateChangeCallback cb) { state_callback_ = std::move(cb); }
    void set_stats_callback(StatsCallback cb) { stats_callback_ = std::move(cb); }
    
    // State
    ConnectionState state() const noexcept { return state_.load(); }
    const ConnectionStats& stats() const noexcept { return stats_; }
    
    // Update (call regularly)
    void update();
    
private:
    void run();
    void handle_received(const u8* data, size_t len);
    void process_ack(u32 ack_seq);
    void handle_timeout();
    void send_heartbeat();
    void retransmit_unacked();
    
    std::unique_ptr<Transport> transport_;
    std::atomic<ConnectionState> state_{ConnectionState::Disconnected};
    ConnectionStats stats_;
    
    // Sequencing
    std::atomic<u32> send_sequence_{1};
    std::atomic<u32> recv_sequence_{0};
    
    // Reliable delivery
    struct PendingMessage {
        Message msg;
        std::chrono::steady_clock::time_point sent_time;
        int retries = 0;
    };
    
    std::mutex pending_mutex_;
    std::unordered_map<u32, PendingMessage> pending_;
    std::vector<u32> ack_history_; // Recent ACKs for duplicate detection
    
    // Threading
    std::thread update_thread_;
    std::atomic<bool> running_{false};
    
    // Callbacks
    MessageCallback msg_callback_;
    StateChangeCallback state_callback_;
    StatsCallback stats_callback_;
    
    // Config
    ConnectionConfig config_;
    std::chrono::milliseconds rto_{200}; // Retransmission timeout
    std::chrono::milliseconds max_rto_{5000};
    int max_retries_ = 5;
};

} // namespace net_mp