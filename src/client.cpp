#include "net_mp/client.hpp"
#include <chrono>
#include <thread>

namespace net_mp {

GameClient::GameClient(ClientConfig config)
    : config_(config),
      input_interval_(1.0 / config.tick_rate) {}

GameClient::~GameClient() {
    disconnect();
}

bool GameClient::connect() {
    if (state_.load() != ClientState::Disconnected) return false;
    
    state_.store(ClientState::Connecting);
    
    connection_ = std::make_unique<ReliableConnection>(
        std::make_unique<UDPTransport>(ConnectionConfig{
            .host = config_.server_host,
            .port = config_.server_port,
            .send_buffer_size = 256 * 1024,
            .recv_buffer_size = 256 * 1024,
        })
    );
    
    connection_->set_message_callback([this](const Message& msg) {
        handle_message(msg);
    });
    
    connection_->set_state_callback([this](ConnectionState state) {
        if (state == ConnectionState::Connected) {
            // Connected to server, wait for ConnectAck
        }
    });
    
    // Send connect message with player name
    Message msg(MsgType::Connect, 0);
    msg.payload.write_string(config_.player_name);
    
    if (!connection_->connect(config_.server_host, config_.server_port)) {
        state_.store(ClientState::Disconnected);
        return false;
    }
    
    // Send connect message
    if (!connection_->send(std::move(msg))) {
        state_.store(ClientState::Disconnected);
        return false;
    }
    
    running_.store(true);
    client_thread_ = std::thread(&GameClient::run, this);
    
    // Wait for connection
    auto start = std::chrono::steady_clock::now();
    while (state_.load() == ClientState::Connecting) {
        if (std::chrono::steady_clock::now() - start > config_.timeout) {
            disconnect();
            return false;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    
    return state_.load() == ClientState::Playing;
}

void GameClient::disconnect() {
    if (state_.load() == ClientState::Disconnected) return;
    
    running_.store(false);
    state_.store(ClientState::Disconnected);
    
    if (client_thread_.joinable()) {
        client_thread_.join();
    }
    
    if (connection_) {
        connection_->disconnect();
    }
}

void GameClient::run() {
    last_input_send_ = std::chrono::steady_clock::now();
    last_heartbeat_ = std::chrono::steady_clock::now();
    
    while (running_.load()) {
        tick();
        
        // Maintain tick rate
        auto elapsed = std::chrono::steady_clock::now() - last_input_send_;
        if (elapsed < input_interval_) {
            std::this_thread::sleep_for(input_interval_ - elapsed);
        }
    }
}

void GameClient::tick() {
    stats_.local_tick.fetch_add(1, std::memory_order_relaxed);
    
    // Send input at tick rate
    auto now = std::chrono::steady_clock::now();
    if (now - last_input_send_ >= input_interval_) {
        send_input();
        last_input_send_ = now;
    }
    
    // Send heartbeat
    if (now - last_heartbeat_ > std::chrono::seconds(1)) {
        send_heartbeat();
        last_heartbeat_ = now;
    }
    
    // Process received messages
    connection_->update();
    
    // Update local simulation
    if (config_.predict) {
        // Apply local input to predicted entity
        if (controlled_entity_.valid()) {
            auto* physics = entity_manager_.get<ECS_PhysicsComponent>(controlled_entity_);
            auto* transform = entity_manager_.get<ECS_TransformComponent>(controlled_entity_);
            if (physics && transform) {
                // Apply input to physics
                // ... 
                // Integrate
                transform->position = transform->position + physics->velocity * (1.0f / config_.tick_rate);
            }
        }
    }
    
    // Interpolate entities for rendering
    if (config_.interpolate) {
        interpolate_entities();
    }
}

void GameClient::handle_message(const Message& msg) {
    switch (msg.header.type) {
        case MsgType::ConnectAck: {
            handle_connect_ack(msg);
            break;
        }
        case MsgType::FullState: {
            handle_full_state(msg);
            break;
        }
        case MsgType::DeltaState: {
            handle_delta_state(msg);
            break;
        }
        case MsgType::EntityCreate: {
            handle_entity_create(msg);
            break;
        }
        case MsgType::EntityDestroy: {
            handle_entity_destroy(msg);
            break;
        }
        case MsgType::EntityUpdate: {
            handle_entity_update(msg);
            break;
        }
        case MsgType::GameEvent: {
            handle_game_event(msg);
            break;
        }
        case MsgType::Disconnect: {
            handle_disconnect(msg);
            break;
        }
    }
}

void GameClient::handle_connect_ack(const Message& msg) {
    ByteBuffer buf(msg.payload.data());
    u32 pid;
    if (buf.read_u32(pid)) {
        player_id_ = pid;
        state_.store(ClientState::Playing);
        if (state_callback_) state_callback_(ClientState::Playing);
    }
}

void GameClient::handle_full_state(const Message& msg) {
    StateSnapshot snapshot;
    ByteBuffer buf(msg.payload.data());
    if (snapshot.deserialize(buf)) {
        state_sync_.apply_snapshot(entity_manager_, snapshot);
        stats_.snapshots_received.fetch_add(1, std::memory_order_relaxed);
        stats_.server_tick.store(snapshot.tick);
        
        if (snapshot_callback_) snapshot_callback_(snapshot);
        
        state_.store(ClientState::Playing);
        if (state_callback_) state_callback_(ClientState::Playing);
    }
}

void GameClient::handle_delta_state(const Message& msg) {
    // Deserialize deltas and apply
    std::vector<EntityDelta> deltas;
    ByteBuffer buf(msg.payload.data());
    
    // ... deserialize deltas
    
    state_sync_.apply_delta(entity_manager_, deltas);
    stats_.snapshots_received.fetch_add(1, std::memory_order_relaxed);
}

void GameClient::handle_entity_create(const Message& msg) {
    ByteBuffer buf(msg.payload.data());
    EntityState state;
    if (state.deserialize(buf)) {
        // Create entity locally
        EntityHandle handle = entity_manager_.create();
        // ... apply components
        
        if (entity_callback_) entity_callback_(handle, true);
    }
}

void GameClient::handle_entity_destroy(const Message& msg) {
    ByteBuffer buf(msg.payload.data());
    EntityHandle handle;
    buf.read_u32(handle.id);
    buf.read_u32(handle.generation);
    
    entity_manager_.destroy(handle);
    
    if (entity_callback_) entity_callback_(handle, false);
}

void GameClient::handle_entity_update(const Message& msg) {
    // Apply delta updates to existing entities
}

void GameClient::handle_game_event(const Message& msg) {
    if (event_callback_) {
        GameEvent evt;
        // Deserialize event
        event_callback_(evt);
    }
}

void GameClient::handle_disconnect(const Message& msg) {
    state_.store(ClientState::DisconnectedByServer);
    if (state_callback_) state_callback_(ClientState::DisconnectedByServer);
}

void GameClient::send_input() {
    if (state_.load() != ClientState::Playing) return;
    
    current_input_.sequence = input_sequence_++;
    current_input_.timestamp = std::chrono::steady_clock::now();
    
    // Store for reconciliation
    input_history_.push_back(current_input_);
    if (input_history_.size() > 128) {
        input_history_.erase(input_history_.begin());
    }
    
    // Serialize input
    ByteBuffer buf;
    // ... serialize InputSnapshot
    
    Message msg(MsgType::PlayerInput, send_sequence_++);
    msg.payload = std::move(buf);
    msg.header.flags = FLAG_RELIABLE | FLAG_ORDERED;
    
    connection_->send(std::move(msg));
    stats_.inputs_sent.fetch_add(1, std::memory_order_relaxed);
    
    last_sent_input_ = current_input_;
}

void GameClient::send_heartbeat() {
    Message msg(MsgType::Heartbeat, send_sequence_++);
    ByteBuffer buf;
    msg.serialize(buf);
    connection_->send(std::move(msg));
}

void GameClient::apply_snapshot(const StateSnapshot& snapshot) {
    state_sync_.apply_snapshot(entity_manager_, snapshot);
}

void GameClient::reconcile_predicted_state() {
    // Compare server state with predicted state
    // Rollback and replay inputs if needed
}

void GameClient::interpolate_entities() {
    // Interpolate between last two snapshots for smooth rendering
    // StateSync::interpolate(last_snapshot_, current_snapshot_, interpolation_alpha_, entity_manager_);
}

void GameClient::set_input(const InputSnapshot& input) {
    current_input_ = input;
}

bool GameClient::send_event(MsgType type, std::span<const u8> payload) {
    Message msg(type, send_sequence_++);
    msg.payload.write_bytes(payload);
    msg.header.flags = FLAG_RELIABLE | FLAG_ORDERED;
    return connection_->send(std::move(msg));
}

} // namespace net_mp