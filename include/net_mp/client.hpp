#pragma once

#include "connection.hpp"
#include "entity.hpp"
#include "state_sync.hpp"
#include <cstdint>
#include <string>
#include <functional>
#include <atomic>
#include <thread>
#include <chrono>
#include <vector>

namespace net_mp {

// Client configuration
struct ClientConfig {
    std::string server_host = "127.0.0.1";
    u16 server_port = 7777;
    std::string player_name = "Player";
    u32 tick_rate = 60; // Local simulation tick rate
    bool interpolate = true; // Interpolate between snapshots
    bool predict = true; // Client-side prediction
    std::chrono::milliseconds timeout{10000};
};

// Client connection state
enum class ClientState {
    Disconnected,
    Connecting,
    Connected,
    Synchronizing,
    Playing,
    Reconnecting,
    DisconnectedByServer
};

// Input snapshot for prediction
struct InputSnapshot {
    u32 sequence = 0;
    std::chrono::steady_clock::time_point timestamp;
    // Movement
    bool forward = false;
    bool backward = false;
    bool left = false;
    bool right = false;
    bool jump = false;
    bool sprint = false;
    // Aim
    f32 yaw = 0.0f;
    f32 pitch = 0.0f;
    // Actions
    u8 action_bits = 0;
    
    bool operator==(const InputSnapshot& other) const noexcept {
        return forward == other.forward && backward == other.backward &&
               left == other.left && right == other.right &&
               jump == other.jump && sprint == other.sprint &&
               yaw == other.yaw && pitch == other.pitch &&
               action_bits == other.action_bits;
    }
};

// Client statistics
struct ClientStats {
    std::atomic<u32> rtt_ms{0};
    std::atomic<u32> jitter_ms{0};
    std::atomic<u32> packet_loss_percent{0};
    std::atomic<u64> snapshots_received{0};
    std::atomic<u64> inputs_sent{0};
    std::atomic<u32> server_tick{0};
    std::atomic<u32> local_tick{0};
};

// Client main class
class GameClient {
public:
    using StateCallback = std::function<void(ClientState)>;
    using SnapshotCallback = std::function<void(const StateSnapshot&)>;
    using EventCallback = std::function<void(const GameEvent&)>;
    using EntityCallback = std::function<void(EntityHandle, bool created)>;
    
    explicit GameClient(ClientConfig config = {});
    ~GameClient();
    
    GameClient(const GameClient&) = delete;
    GameClient& operator=(const GameClient&) = delete;
    
    bool connect();
    void disconnect();
    
    // Main loop
    void run();
    void tick(); // Called each local tick
    
    // Callbacks
    void set_state_callback(StateCallback cb) { state_callback_ = std::move(cb); }
    void set_snapshot_callback(SnapshotCallback cb) { snapshot_callback_ = std::move(cb); }
    void set_event_callback(EventCallback cb) { event_callback_ = std::move(cb); }
    void set_entity_callback(EntityCallback cb) { entity_callback_ = std::move(cb); }
    
    // Input
    void set_input(const InputSnapshot& input);
    const InputSnapshot& current_input() const noexcept { return current_input_; }
    
    // State access
    ClientState state() const noexcept { return state_.load(); }
    const ClientStats& stats() const noexcept { return stats_; }
    u32 player_id() const noexcept { return player_id_; }
    EntityHandle controlled_entity() const noexcept { return controlled_entity_; }
    
    // Entity queries (local predicted state)
    const EntityManager& entities() const noexcept { return entity_manager_; }
    EntityManager& entities() noexcept { return entity_manager_; }
    
    // Send game event
    bool send_event(MsgType type, std::span<const u8> payload);
    
    // Statistics
    const ClientConfig& config() const noexcept { return config_; }

private:
    void handle_message(const Message& msg);
    void handle_connect_ack(const Message& msg);
    void handle_full_state(const Message& msg);
    void handle_delta_state(const Message& msg);
    void handle_entity_create(const Message& msg);
    void handle_entity_destroy(const Message& msg);
    void handle_entity_update(const Message& msg);
    void handle_game_event(const Message& msg);
    void handle_disconnect(const Message& msg);
    
    void send_input();
    void send_heartbeat();
    void apply_snapshot(const StateSnapshot& snapshot);
    void reconcile_predicted_state();
    void interpolate_entities();
    
    ClientConfig config_;
    ClientStats stats_;
    std::atomic<ClientState> state_{ClientState::Disconnected};
    
    // Connection
    std::unique_ptr<ReliableConnection> connection_;
    
    // Identity
    u32 player_id_ = 0;
    EntityHandle controlled_entity_;
    
    // Input
    InputSnapshot current_input_;
    InputSnapshot last_sent_input_;
    std::vector<InputSnapshot> input_history_; // For reconciliation
    u32 input_sequence_ = 0;
    
    // State sync
    StateSync state_sync_;
    EntityManager entity_manager_;
    
    // Timing
    std::chrono::steady_clock::time_point last_input_send_;
    std::chrono::steady_clock::time_point last_heartbeat_;
    std::chrono::duration<double> input_interval_;
    StateSnapshot last_snapshot_;
    StateSnapshot current_snapshot_;
    f32 interpolation_alpha_ = 0.0f;
    
    // Outgoing message sequencing
    u32 send_sequence_ = 1;
    
    // Callbacks
    StateCallback state_callback_;
    SnapshotCallback snapshot_callback_;
    EventCallback event_callback_;
    EntityCallback entity_callback_;
    
    std::atomic<bool> running_{false};
    std::thread client_thread_;
};

} // namespace net_mp