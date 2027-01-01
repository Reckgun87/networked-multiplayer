#pragma once

#include "entity.hpp"
#include "state_sync.hpp"
#include <cstdint>
#include <vector>
#include <unordered_map>
#include <chrono>
#include <optional>

namespace net_mp {

// Lag compensation / server-side rewind
// Allows server to rewind entities to client's view time for fair hit detection

struct RewindSnapshot {
    uint64_t tick;
    std::chrono::steady_clock::time_point timestamp;
    // Entity states at this tick
    std::vector<EntityState> entities;
};

class LagCompensator {
public:
    struct Config {
        size_t max_history = 128;  // Ticks of history to keep
        bool enabled = true;
    };
    
    explicit LagCompensator(Config config = {});
    
    // Record current state for rewind
    void record_tick(const EntityManager& em, uint64_t tick);
    
    // Rewind entities to specific tick for lag compensation
    // Returns interpolated state at target time
    std::optional<RewindSnapshot> rewind_to(uint64_t target_tick) const;
    
    // Rewind to client's view time (based on RTT)
    std::optional<RewindSnapshot> rewind_for_client(
        uint64_t server_tick,
        uint32_t client_rtt_ms,
        float interp_alpha) const;
    
    // Check if point hits entity at rewound time
    struct HitTest {
        bool hit = false;
        EntityHandle entity;
        Vec3 hit_point;
        Vec3 hit_normal;
        float distance = 0;
    };
    
    HitTest trace_ray_at_tick(
        const Vec3& origin,
        const Vec3& direction,
        float max_distance,
        uint64_t target_tick) const;
    
    // Statistics
    struct Stats {
        size_t history_size = 0;
        size_t rewinds_performed = 0;
    };
    
    const Stats& stats() const noexcept { return stats_; }
    
private:
    Config config_;
    std::vector<RewindSnapshot> history_;
    mutable Stats stats_;
};

// Client-side lag compensation (prediction error correction)
class ClientLagCompensator {
public:
    struct Config {
        bool enabled = true;
        float max_correction_per_tick = 0.1f;  // Max position correction per tick
        float teleport_threshold = 2.0f;       // Distance to trigger teleport instead of lerp
    };
    
    explicit ClientLagCompensator(Config config = {});
    
    // Called when server snapshot received
    void on_snapshot_received(const StateSnapshot& snapshot, 
                              const EntityManager& local_state);
    
    // Get corrected position for rendering
    std::optional<Vec3> get_corrected_position(EntityHandle handle) const;
    
    // Apply corrections to local entities
    void apply_corrections(EntityManager& em, float dt);
    
    // Statistics
    struct Stats {
        std::atomic<uint64_t> corrections_applied{0};
        std::atomic<uint64_t> teleports{0};
        std::atomic<float> avg_correction_magnitude{0};
    };
    
    const Stats& stats() const noexcept { return stats_; }
    
private:
    Config config_;
    struct EntityCorrection {
        Vec3 server_pos;
        Vec3 local_pos;
        Vec3 correction;
        bool pending = false;
    };
    
    std::unordered_map<EntityHandle, EntityCorrection, EntityHandleHash> corrections_;
    Stats stats_;
};

// Network smoothing for spectator/replay
struct SmoothedEntity {
    EntityHandle handle;
    std::vector<std::pair<uint64_t, TransformComponent>> history;
    TransformComponent current;
    
    void add_sample(uint64_t tick, const TransformComponent& transform);
    TransformComponent interpolate(uint64_t tick, float alpha) const;
};

class NetworkSmoother {
public:
    void update(const StateSnapshot& snapshot);
    TransformComponent get_smoothed_transform(EntityHandle handle, 
                                               uint64_t current_tick, 
                                               float alpha) const;
    
private:
    std::unordered_map<EntityHandle, SmoothedEntity, EntityHandleHash> entities_;
};

} // namespace net_mp