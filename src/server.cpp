#include "net_mp/server.hpp"
#include <chrono>
#include <thread>
#include <algorithm>

namespace net_mp {

GameServer::GameServer(ServerConfig config)
    : config_(config),
      tick_interval_(1.0 / config.tick_rate),
      snapshot_interval_(1.0 / config.snapshot_rate) {}

GameServer::~GameServer() {
    stop();
}

bool GameServer::start() {
    connection_ = std::make_unique<ReliableConnection>(
        std::make_unique<UDPTransport>(ConnectionConfig{
            .port = config_.port,
            .send_buffer_size = 256 * 1024,
            .recv_buffer_size = 256 * 1024,
        })
    );
    
    connection_->set_message_callback([this](const Message& msg) {
        // In a real implementation, we'd need to know which connection this came from
        // For now, we'll need to handle this differently
    });
    
    connection_->set_state_callback([this](ConnectionState state) {
        // Handle connection state changes
    });
    
    if (!connection_->listen(config_.port)) {
        return false;
    }
    
    running_.store(true);
    server_thread_ = std::thread(&GameServer::run, this);
    return true;
}

void GameServer::stop() {
    if (!running_.load()) return;
    running_.store(false);
    
    if (server_thread_.joinable()) {
        server_thread_.join();
    }
    
    connection_->disconnect();
}

void GameServer::run() {
    tick_start_ = std::chrono::steady_clock::now();
    last_snapshot_ = tick_start_;
    
    while (running_.load()) {
        auto tick_begin = std::chrono::steady_clock::now();
        
        tick();
        
        // Sleep to maintain tick rate
        auto elapsed = std::chrono::steady_clock::now() - tick_begin;
        if (elapsed < tick_interval_) {
            std::this_thread::sleep_for(tick_interval_ - elapsed);
        }
    }
}

void GameServer::tick() {
    current_tick_++;
    tick_start_ = std::chrono::steady_clock::now();
    
    // Update entities
    entity_manager_.for_each<ECS_PhysicsComponent>([&](ECS_PhysicsComponent& phys) {
        // Simple physics integration - we can't easily get the transform without the handle
        // In a real implementation, we'd iterate with handles
        phys.velocity = phys.velocity * (1.0f - phys.drag * (1.0f / config_.tick_rate));
    });
    
    // Send snapshots at snapshot rate
    auto now = std::chrono::steady_clock::now();
    if (now - last_snapshot_ >= snapshot_interval_) {
        send_snapshots();
        last_snapshot_ = now;
    }
    
    // Check player timeouts
    update_player_timeouts();
    
    stats_.ticks_processed.fetch_add(1, std::memory_order_relaxed);
    stats_.current_tick_rate.store(config_.tick_rate);
}

void GameServer::handle_new_connection(u32 connection_id) {
    // Connection established - wait for player info
}

void GameServer::handle_disconnect(u32 connection_id) {
    // Find and remove player
    std::lock_guard<std::mutex> lock(players_mutex_);
    for (auto it = players_.begin(); it != players_.end(); ++it) {
        if (it->second.connection_id == connection_id) {
            u32 player_id = it->first;
            if (player_callback_) player_callback_(player_id, false);
            if (event_callback_) {
                GameEvent evt{GameEvent::PlayerLeave, player_id};
                event_callback_(evt);
            }
            players_.erase(it);
            stats_.players_connected.fetch_sub(1, std::memory_order_relaxed);
            break;
        }
    }
}

void GameServer::handle_message(u32 connection_id, const Message& msg) {
    // Find player by connection
    u32 player_id = 0;
    {
        std::lock_guard<std::mutex> lock(players_mutex_);
        for (const auto& [id, player] : players_) {
            if (player.connection_id == connection_id) {
                player_id = id;
                break;
            }
        }
    }
    
    switch (msg.header.type) {
        case MsgType::PlayerInput: {
            if (player_id != 0) {
                handle_player_input(player_id, msg);
            }
            break;
        }
        // ... handle other message types
    }
}

void GameServer::handle_player_input(u32 player_id, const Message& msg) {
    // Parse input and apply to player's entity
    // This would deserialize InputSnapshot and apply to entity
}

void GameServer::send_snapshots() {
    // Create snapshot
    StateSnapshot snapshot = StateSync::create_snapshot(entity_manager_, current_tick_);
    
    // Serialize
    ByteBuffer buf;
    snapshot.serialize(buf);
    
    Message msg(MsgType::FullState, send_sequence_++);
    msg.payload = std::move(buf);
    msg.header.flags = FLAG_RELIABLE | FLAG_ORDERED;
    
    broadcast(msg);
    stats_.messages_sent.fetch_add(1, std::memory_order_relaxed);
}

void GameServer::update_player_timeouts() {
    auto now = std::chrono::steady_clock::now();
    std::lock_guard<std::mutex> lock(players_mutex_);
    
    for (auto it = players_.begin(); it != players_.end();) {
        if (now - it->second.last_input > config_.timeout) {
            // Timeout - disconnect
            u32 pid = it->first;
            if (event_callback_) {
                GameEvent evt{GameEvent::PlayerLeave, pid};
                event_callback_(evt);
            }
            it = players_.erase(it);
            stats_.players_connected.fetch_sub(1, std::memory_order_relaxed);
        } else {
            ++it;
        }
    }
}

u32 GameServer::add_player(u32 connection_id, const std::string& name) {
    std::lock_guard<std::mutex> lock(players_mutex_);
    
    u32 id = next_player_id_++;
    Player player;
    player.id = id;
    player.connection_id = connection_id;
    player.name = name;
    player.state = PlayerState::Connecting;
    
    players_[id] = std::move(player);
    stats_.players_connected.fetch_add(1, std::memory_order_relaxed);
    
    if (player_callback_) player_callback_(id, true);
    if (event_callback_) {
        GameEvent evt{GameEvent::PlayerJoin, id};
        event_callback_(evt);
    }
    
    return id;
}

void GameServer::remove_player(u32 player_id) {
    std::lock_guard<std::mutex> lock(players_mutex_);
    players_.erase(player_id);
}

Player* GameServer::get_player(u32 id) {
    std::lock_guard<std::mutex> lock(players_mutex_);
    auto it = players_.find(id);
    return it != players_.end() ? &it->second : nullptr;
}

const Player* GameServer::get_player(u32 id) const {
    std::lock_guard<std::mutex> lock(players_mutex_);
    auto it = players_.find(id);
    return it != players_.end() ? &it->second : nullptr;
}

std::vector<u32> GameServer::get_active_players() const {
    std::lock_guard<std::mutex> lock(players_mutex_);
    std::vector<u32> result;
    result.reserve(players_.size());
    for (const auto& [id, _] : players_) result.push_back(id);
    return result;
}

EntityHandle GameServer::spawn_entity(const EntityManager::EntityTemplate& tmpl, u32 owner) {
    return entity_manager_.spawn(tmpl);
}

void GameServer::destroy_entity(EntityHandle handle) {
    entity_manager_.destroy(handle);
}

void GameServer::broadcast(const Message& msg, u32 exclude) {
    // In real implementation, send to all connected players
    // For now, just update stats
    stats_.messages_sent.fetch_add(1, std::memory_order_relaxed);
}

void GameServer::broadcast_reliable(MsgType type, std::span<const u8> payload, u32 exclude) {
    Message msg(type, send_sequence_++);
    msg.payload.write_bytes(payload);
    msg.header.flags = FLAG_RELIABLE | FLAG_ORDERED;
    broadcast(msg, exclude);
}

bool GameServer::send_to_player(u32 player_id, const Message& msg) {
    // Implementation would send via connection
    return true;
}

int run_dedicated_server(int argc, char** argv) {
    ServerConfig config;
    
    // Parse command line args
    for (int i = 1; i < argc; ++i) {
        if (strcmp(argv[i], "--port") == 0 && i + 1 < argc) {
            config.port = static_cast<u16>(atoi(argv[++i]));
        } else if (strcmp(argv[i], "--tickrate") == 0 && i + 1 < argc) {
            config.tick_rate = static_cast<u32>(atoi(argv[++i]));
        } else if (strcmp(argv[i], "--maxplayers") == 0 && i + 1 < argc) {
            config.max_players = static_cast<u32>(atoi(argv[++i]));
        }
    }
    
    GameServer server(config);
    server.set_event_callback([](const GameEvent& evt) {
        // Log events
    });
    
    if (!server.start()) {
        return 1;
    }
    
    // Run until signal
    std::this_thread::sleep_for(std::chrono::hours(24));
    server.stop();
    return 0;
}

} // namespace net_mp