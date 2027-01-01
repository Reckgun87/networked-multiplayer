#pragma once

#include "connection.hpp"
#include "entity.hpp"
#include "state_sync.hpp"
#include <cstdint>
#include <unordered_map>
#include <vector>
#include <string>
#include <functional>
#include <mutex>
#include <atomic>
#include <thread>
#include <chrono>

namespace net_mp {

// Player session
struct Player {
    u32 id;
    u32 connection_id; // Maps to connection
    std::string name;
    EntityHandle controlled_entity;
    PlayerState state = PlayerState::Connecting;
    std::chrono::steady_clock::time_point last_input;
    InputSnapshot last_known_input;
};

enum class PlayerState {
    Connecting,
    Authenticating,
    Loading,
    Playing,
    Spectating,
    Disconnected
};

// Server configuration
struct ServerConfig {
    u16 port = 7777;
    u32 max_players = 64;
    u32 tick_rate = 60; // Server simulation ticks per second
    u32 snapshot_rate = 20; // State snapshots per second
    std::chrono::milliseconds timeout{30000};
    bool enable_compression = true;
    bool authoritative = true; // Server-authoritative simulation
};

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

// Server main class
class GameServer {
public:
    using EventCallback = std::function<void(const GameEvent&)>;
    using PlayerCallback = std::function<void(u32 player_id, bool joined)>;
    
    explicit GameServer(ServerConfig config = {});
    ~GameServer();
    
    GameServer(const GameServer&) = delete;
    GameServer& operator=(const GameServer&) = delete;
    
    bool start();
    void stop();
    
    // Main loop
    void run();
    void tick(); // Called each simulation tick
    
    // Configuration
    void set_event_callback(EventCallback cb) { event_callback_ = std::move(cb); }
    void set_player_callback(PlayerCallback cb) { player_callback_ = std::move(cb); }
    
    // Player management
    u32 add_player(u32 connection_id, const std::string& name);
    void remove_player(u32 player_id);
    Player* get_player(u32 id);
    const Player* get_player(u32 id) const;
    std::vector<u32> get_active_players() const;
    
    // Entity management
    EntityHandle spawn_entity(const EntityTemplate& tmpl, u32 owner = 0);
    void destroy_entity(EntityHandle handle);
    
    // Broadcast to all players
    void broadcast(const Message& msg, u32 exclude = 0);
    void broadcast_reliable(MsgType type, std::span<const u8> payload, u32 exclude = 0);
    
    // Send to specific player
    bool send_to_player(u32 player_id, const Message& msg);
    
    // Statistics
    struct Stats {
        std::atomic<u32> players_connected{0};
        std::atomic<u32> entities_active{0};
        std::atomic<u64> ticks_processed{0};
        std::atomic<u64> messages_sent{0};
        std::atomic<u64> messages_received{0};
        std::atomic<u32> current_tick_rate{0};
    };
    
    const Stats& stats() const noexcept { return stats_; }
    const ServerConfig& config() const noexcept { return config_; }
    
    // Time
    u64 current_tick() const noexcept { return current_tick_; }
    std::chrono::steady_clock::time_point tick_start_time() const noexcept { return tick_start_; }

private:
    void handle_new_connection(u32 connection_id);
    void handle_disconnect(u32 connection_id);
    void handle_message(u32 connection_id, const Message& msg);
    void handle_player_input(u32 player_id, const Message& msg);
    void send_snapshots();
    void update_player_timeouts();
    
    ServerConfig config_;
    Stats stats_;
    
    // Connection manager
    std::unique_ptr<ReliableConnection> connection_;
    
    // Players
    std::mutex players_mutex_;
    std::unordered_map<u32, Player> players_;
    u32 next_player_id_ = 1;
    
    // Entity system
    EntityManager entity_manager_;
    StateSync state_sync_;
    
    // Timing
    u64 current_tick_ = 0;
    std::chrono::steady_clock::time_point tick_start_;
    std::chrono::duration<double> tick_interval_;
    std::chrono::duration<double> snapshot_interval_;
    std::chrono::steady_clock::time_point last_snapshot_;
    
    // Callbacks
    EventCallback event_callback_;
    PlayerCallback player_callback_;
    
    std::atomic<bool> running_{false};
    std::thread server_thread_;
};

// Dedicated server entry point
int run_dedicated_server(int argc, char** argv);

} // namespace net_mp