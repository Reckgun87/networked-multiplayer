#pragma once

#include "serialization.hpp"
#include "entity.hpp"
#include <cstdint>
#include <vector>
#include <unordered_map>
#include <chrono>
#include <memory>

namespace net_mp {

// Component type IDs for delta compression
enum class ComponentType : u8 {
    Transform = 0,
    Physics = 1,
    Health = 2,
    Inventory = 3,
    Custom = 0xFE,
    None = 0xFF
};

// Component base for serialization
struct Component {
    virtual ~Component() = default;
    virtual ComponentType type() const = 0;
    virtual void serialize(ByteBuffer& buf) const = 0;
    virtual bool deserialize(ByteBuffer& buf) = 0;
    virtual bool equals(const Component* other) const = 0;
    virtual std::unique_ptr<Component> clone() const = 0;
};

// Transform component (position, rotation, scale)
struct SerialTransformComponent : Component {
    static constexpr ComponentType TYPE_ID = ComponentType::Transform;
    Vec3 position{0, 0, 0};
    Quat rotation{0, 0, 0, 1};
    Vec3 scale{1, 1, 1};
    
    ComponentType type() const override { return ComponentType::Transform; }
    
    void serialize(ByteBuffer& buf) const override {
        buf.write_f32(position.x);
        buf.write_f32(position.y);
        buf.write_f32(position.z);
        buf.write_f32(rotation.x);
        buf.write_f32(rotation.y);
        buf.write_f32(rotation.z);
        buf.write_f32(rotation.w);
        buf.write_f32(scale.x);
        buf.write_f32(scale.y);
        buf.write_f32(scale.z);
    }
    
    bool deserialize(ByteBuffer& buf) override {
        return buf.read_f32(position.x) && buf.read_f32(position.y) && buf.read_f32(position.z) &&
               buf.read_f32(rotation.x) && buf.read_f32(rotation.y) && buf.read_f32(rotation.z) && buf.read_f32(rotation.w) &&
               buf.read_f32(scale.x) && buf.read_f32(scale.y) && buf.read_f32(scale.z);
    }
    
    bool equals(const Component* other) const override {
        const auto* o = dynamic_cast<const SerialTransformComponent*>(other);
        return o && position == o->position && rotation == o->rotation && scale == o->scale;
    }
    
    std::unique_ptr<Component> clone() const override {
        return std::make_unique<SerialTransformComponent>(*this);
    }
};

// Physics component (velocity, forces)
struct SerialPhysicsComponent : Component {
    static constexpr ComponentType TYPE_ID = ComponentType::Physics;
    Vec3 velocity{0, 0, 0};
    Vec3 angular_velocity{0, 0, 0};
    f32 mass = 1.0f;
    f32 drag = 0.1f;
    
    ComponentType type() const override { return ComponentType::Physics; }
    
    void serialize(ByteBuffer& buf) const override {
        buf.write_f32(velocity.x);
        buf.write_f32(velocity.y);
        buf.write_f32(velocity.z);
        buf.write_f32(angular_velocity.x);
        buf.write_f32(angular_velocity.y);
        buf.write_f32(angular_velocity.z);
        buf.write_f32(mass);
        buf.write_f32(drag);
    }
    
    bool deserialize(ByteBuffer& buf) override {
        return buf.read_f32(velocity.x) && buf.read_f32(velocity.y) && buf.read_f32(velocity.z) &&
               buf.read_f32(angular_velocity.x) && buf.read_f32(angular_velocity.y) && buf.read_f32(angular_velocity.z) &&
               buf.read_f32(mass) && buf.read_f32(drag);
    }
    
    bool equals(const Component* other) const override {
        const auto* o = dynamic_cast<const SerialPhysicsComponent*>(other);
        return o && velocity == o->velocity && angular_velocity == o->angular_velocity &&
               mass == o->mass && drag == o->drag;
    }
    
    std::unique_ptr<Component> clone() const override {
        return std::make_unique<SerialPhysicsComponent>(*this);
    }
};

// Health component
struct SerialHealthComponent : Component {
    static constexpr ComponentType TYPE_ID = ComponentType::Health;
    i32 current = 100;
    i32 max = 100;
    i32 armor = 0;
    
    ComponentType type() const override { return ComponentType::Health; }
    
    void serialize(ByteBuffer& buf) const override {
        buf.write_u32(static_cast<u32>(current));
        buf.write_u32(static_cast<u32>(max));
        buf.write_u32(static_cast<u32>(armor));
    }
    
    bool deserialize(ByteBuffer& buf) override {
        u32 c, m, a;
        if (!buf.read_u32(c) || !buf.read_u32(m) || !buf.read_u32(a)) return false;
        current = static_cast<i32>(c);
        max = static_cast<i32>(m);
        armor = static_cast<i32>(a);
        return true;
    }
    
    bool equals(const Component* other) const override {
        const auto* o = dynamic_cast<const SerialHealthComponent*>(other);
        return o && current == o->current && max == o->max && armor == o->armor;
    }
    
    std::unique_ptr<Component> clone() const override {
        return std::make_unique<SerialHealthComponent>(*this);
    }
};

// Entity state snapshot
struct EntityState {
    EntityHandle handle;
    u32 archetype_id = 0;
    std::vector<std::unique_ptr<Component>> components;
    
    void serialize(ByteBuffer& buf) const {
        buf.write_u32(handle.id);
        buf.write_u32(handle.generation);
        buf.write_u32(archetype_id);
        buf.write_u32(static_cast<u32>(components.size()));
        for (const auto& comp : components) {
            buf.write_u8(static_cast<u8>(comp->type()));
            comp->serialize(buf);
        }
    }
    
    bool deserialize(ByteBuffer& buf) {
        u32 id, gen, arch, count;
        if (!buf.read_u32(id) || !buf.read_u32(gen) || !buf.read_u32(arch) || !buf.read_u32(count)) {
            return false;
        }
        handle.id = id;
        handle.generation = gen;
        archetype_id = arch;
        components.clear();
        components.reserve(count);
        for (u32 i = 0; i < count; ++i) {
            u8 type_id;
            if (!buf.read_u8(type_id)) return false;
            ComponentType type = static_cast<ComponentType>(type_id);
            std::unique_ptr<Component> comp = create_component(type);
            if (!comp || !comp->deserialize(buf)) return false;
            components.push_back(std::move(comp));
        }
        return true;
    }
    
    static std::unique_ptr<Component> create_component(ComponentType type) {
        switch (type) {
            case ComponentType::Transform: return std::make_unique<SerialTransformComponent>();
            case ComponentType::Physics: return std::make_unique<SerialPhysicsComponent>();
            case ComponentType::Health: return std::make_unique<SerialHealthComponent>();
            default: return nullptr;
        }
    }
};

// Delta compression: only changed components
struct EntityDelta {
    EntityHandle handle;
    u32 archetype_id = 0;
    std::vector<std::pair<ComponentType, std::unique_ptr<Component>>> changes;
    std::vector<ComponentType> removed;
    
    void serialize(ByteBuffer& buf) const {
        buf.write_u32(handle.id);
        buf.write_u32(handle.generation);
        buf.write_u32(archetype_id);
        buf.write_u32(static_cast<u32>(changes.size()));
        for (const auto& [type, comp] : changes) {
            buf.write_u8(static_cast<u8>(type));
            comp->serialize(buf);
        }
        buf.write_u32(static_cast<u32>(removed.size()));
        for (ComponentType type : removed) {
            buf.write_u8(static_cast<u8>(type));
        }
    }
    
    bool deserialize(ByteBuffer& buf) {
        u32 id, gen, arch, change_count, remove_count;
        if (!buf.read_u32(id) || !buf.read_u32(gen) || !buf.read_u32(arch) || !buf.read_u32(change_count)) {
            return false;
        }
        handle.id = id;
        handle.generation = gen;
        archetype_id = arch;
        changes.clear();
        changes.reserve(change_count);
        for (u32 i = 0; i < change_count; ++i) {
            u8 type_id;
            if (!buf.read_u8(type_id)) return false;
            ComponentType type = static_cast<ComponentType>(type_id);
            auto comp = EntityState::create_component(type);
            if (!comp || !comp->deserialize(buf)) return false;
            changes.emplace_back(type, std::move(comp));
        }
        if (!buf.read_u32(remove_count)) return false;
        removed.clear();
        removed.reserve(remove_count);
        for (u32 i = 0; i < remove_count; ++i) {
            u8 type_id;
            if (!buf.read_u8(type_id)) return false;
            removed.push_back(static_cast<ComponentType>(type_id));
        }
        return true;
    }
};

// Full state snapshot
struct StateSnapshot {
    u32 tick = 0;
    std::chrono::steady_clock::time_point timestamp;
    std::vector<EntityState> entities;
    std::vector<EntityHandle> destroyed; // Entities destroyed since last snapshot
    
    void serialize(ByteBuffer& buf) const {
        buf.write_u32(tick);
        // Timestamp as microseconds since epoch
        auto us = std::chrono::duration_cast<std::chrono::microseconds>(
            timestamp.time_since_epoch()).count();
        buf.write_u64(static_cast<u64>(us));
        buf.write_u32(static_cast<u32>(entities.size()));
        for (const auto& e : entities) e.serialize(buf);
        buf.write_u32(static_cast<u32>(destroyed.size()));
        for (const auto& h : destroyed) {
            buf.write_u32(h.id);
            buf.write_u32(h.generation);
        }
    }
    
    bool deserialize(ByteBuffer& buf) {
        u32 tick_, count;
        u64 us;
        if (!buf.read_u32(tick_) || !buf.read_u64(us) || !buf.read_u32(count)) return false;
        tick = tick_;
        timestamp = std::chrono::steady_clock::time_point(
            std::chrono::microseconds(us));
        entities.clear();
        entities.reserve(count);
        for (u32 i = 0; i < count; ++i) {
            EntityState e;
            if (!e.deserialize(buf)) return false;
            entities.push_back(std::move(e));
        }
        if (!buf.read_u32(count)) return false;
        destroyed.clear();
        destroyed.reserve(count);
        for (u32 i = 0; i < count; ++i) {
            EntityHandle h;
            if (!buf.read_u32(h.id) || !buf.read_u32(h.generation)) return false;
            destroyed.push_back(h);
        }
        return true;
    }
};

// State synchronization manager
class StateSync {
public:
    // Create full snapshot from entity manager
    static StateSnapshot create_snapshot(const EntityManager& em, u32 tick);
    
    // Create delta from previous snapshot
    static std::vector<EntityDelta> create_delta(
        const StateSnapshot& previous,
        const EntityManager& current,
        u32 tick);
    
    // Apply full snapshot to entity manager
    static void apply_snapshot(EntityManager& em, const StateSnapshot& snapshot);
    
    // Apply delta to entity manager
    static void apply_delta(EntityManager& em, const std::vector<EntityDelta>& deltas);
    
    // Interpolate between two snapshots
    static void interpolate(
        const StateSnapshot& from,
        const StateSnapshot& to,
        f32 alpha,
        EntityManager& out);
};

} // namespace net_mp