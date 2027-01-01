#include "net_mp/state_sync.hpp"
#include "net_mp/entity.hpp"
#include <algorithm>
#include <unordered_map>

namespace net_mp {

// Helper to get component from EntityState
template<typename T>
const T* get_component(const EntityState& state) {
    for (const auto& comp : state.components) {
        if (comp->type() == T::TYPE_ID) {
            return dynamic_cast<const T*>(comp.get());
        }
    }
    return nullptr;
}

// Explicit instantiations for known component types
template const SerialTransformComponent* get_component(const EntityState&);
template const SerialPhysicsComponent* get_component(const EntityState&);
template const SerialHealthComponent* get_component(const EntityState&);

// Convert ECS transform to polymorphic transform
static std::unique_ptr<SerialTransformComponent> make_transform(const ECS_TransformComponent& src) {
    auto dst = std::make_unique<SerialTransformComponent>();
    dst->position = src.position;
    dst->rotation = src.rotation;
    dst->scale = src.scale;
    return dst;
}

// Convert ECS physics to polymorphic physics
static std::unique_ptr<SerialPhysicsComponent> make_physics(const ECS_PhysicsComponent& src) {
    auto dst = std::make_unique<SerialPhysicsComponent>();
    dst->velocity = src.velocity;
    dst->angular_velocity = src.angular_velocity;
    dst->mass = src.mass;
    dst->drag = src.drag;
    return dst;
}

// Convert ECS health to polymorphic health
static std::unique_ptr<SerialHealthComponent> make_health(const ECS_HealthComponent& src) {
    auto dst = std::make_unique<SerialHealthComponent>();
    dst->current = src.current;
    dst->max = src.max;
    dst->armor = src.armor;
    return dst;
}

// Convert polymorphic to ECS transform
static void apply_transform(ECS_TransformComponent& dst, const SerialTransformComponent& src) {
    dst.position = src.position;
    dst.rotation = src.rotation;
    dst.scale = src.scale;
}

// Convert polymorphic to ECS physics
static void apply_physics(ECS_PhysicsComponent& dst, const SerialPhysicsComponent& src) {
    dst.velocity = src.velocity;
    dst.angular_velocity = src.angular_velocity;
    dst.mass = src.mass;
    dst.drag = src.drag;
}

// Convert polymorphic to ECS health
static void apply_health(ECS_HealthComponent& dst, const SerialHealthComponent& src) {
    dst.current = src.current;
    dst.max = src.max;
    dst.armor = src.armor;
}

StateSnapshot StateSync::create_snapshot(const EntityManager& em, u32 tick) {
    StateSnapshot snapshot;
    snapshot.tick = tick;
    snapshot.timestamp = std::chrono::steady_clock::now();
    
    // Iterate all entities with ECS_TransformComponent
    // Note: EntityManager::for_each passes the component by reference but doesn't provide the handle.
    // We need a proper implementation that tracks entity handles.
    // For now, this is a placeholder that shows the structure.
    em.for_each<ECS_TransformComponent>([&](const ECS_TransformComponent& transform) {
        EntityState state;
        // For now use placeholder handle - real impl needs entity ID tracking
        state.handle = {0, 0};
        state.archetype_id = 0;
        
        state.components.push_back(make_transform(transform));
        
        // We can't easily get other components without the handle
        // This would need a proper ECS query with handles
        
        snapshot.entities.push_back(std::move(state));
    });
    
    return snapshot;
}

std::vector<EntityDelta> StateSync::create_delta(
    const StateSnapshot& previous,
    const EntityManager& current,
    u32 tick) {
    
    std::vector<EntityDelta> deltas;
    
    // Build map of previous entities
    std::unordered_map<EntityHandle, const EntityState*, EntityHandleHash> prev_map;
    for (const auto& e : previous.entities) {
        prev_map[e.handle] = &e;
    }
    
    // Check current entities
    current.for_each<ECS_TransformComponent>([&](const ECS_TransformComponent& transform) {
        EntityHandle handle = {0, 0}; // Need proper handle
        
        auto it = prev_map.find(handle);
        if (it == prev_map.end()) {
            // New entity
            EntityDelta delta;
            delta.handle = handle;
            delta.archetype_id = 0;
            delta.changes.emplace_back(ComponentType::Transform, 
                make_transform(transform));
            deltas.push_back(std::move(delta));
        } else {
            // Check for changes
            const EntityState& prev = *it->second;
            bool changed = false;
            
            // Check transform
            if (auto* prev_transform = get_component<SerialTransformComponent>(prev)) {
                // Need to compare with current transform - but we don't have it here
                changed = true;
            } else {
                changed = true;
            }
            
            if (changed) {
                EntityDelta delta;
                delta.handle = handle;
                delta.archetype_id = 0;
                delta.changes.emplace_back(ComponentType::Transform,
                    make_transform(transform));
                deltas.push_back(std::move(delta));
            }
        }
        
        prev_map.erase(handle);
    });
    
    // Entities in prev but not current = destroyed
    for (const auto& [handle, state] : prev_map) {
        EntityDelta delta;
        delta.handle = handle;
        delta.removed.push_back(ComponentType::Transform);
        deltas.push_back(std::move(delta));
    }
    
    return deltas;
}

void StateSync::apply_snapshot(EntityManager& em, const StateSnapshot& snapshot) {
    // Clear and rebuild
    em.clear();
    
    for (const auto& entity_state : snapshot.entities) {
        EntityHandle handle = entity_state.handle;
        // Would need to map snapshot handles to local handles
        // For now, create new
        EntityHandle new_handle = em.create();
        
        for (const auto& comp : entity_state.components) {
            // Apply component based on type
            switch (comp->type()) {
                case ComponentType::Transform: {
                    if (auto* tc = dynamic_cast<const SerialTransformComponent*>(comp.get())) {
                        auto* added = em.add<ECS_TransformComponent>(new_handle);
                        if (added) apply_transform(*added, *tc);
                    }
                    break;
                }
                case ComponentType::Physics: {
                    if (auto* pc = dynamic_cast<const SerialPhysicsComponent*>(comp.get())) {
                        auto* added = em.add<ECS_PhysicsComponent>(new_handle);
                        if (added) apply_physics(*added, *pc);
                    }
                    break;
                }
                case ComponentType::Health: {
                    if (auto* hc = dynamic_cast<const SerialHealthComponent*>(comp.get())) {
                        auto* added = em.add<ECS_HealthComponent>(new_handle);
                        if (added) apply_health(*added, *hc);
                    }
                    break;
                }
            }
        }
    }
    
    // Destroy entities not in snapshot
    for (const auto& h : snapshot.destroyed) {
        em.destroy(h);
    }
}

void StateSync::apply_delta(EntityManager& em, const std::vector<EntityDelta>& deltas) {
    for (const auto& delta : deltas) {
        // Apply changes
        for (const auto& [type, comp] : delta.changes) {
            switch (type) {
                case ComponentType::Transform: {
                    if (auto* tc = dynamic_cast<const SerialTransformComponent*>(comp.get())) {
                        if (auto* existing = em.get<ECS_TransformComponent>(delta.handle)) {
                            apply_transform(*existing, *tc);
                        } else {
                            auto* added = em.add<ECS_TransformComponent>(delta.handle);
                            if (added) apply_transform(*added, *tc);
                        }
                    }
                    break;
                }
                case ComponentType::Physics: {
                    if (auto* pc = dynamic_cast<const SerialPhysicsComponent*>(comp.get())) {
                        if (auto* existing = em.get<ECS_PhysicsComponent>(delta.handle)) {
                            apply_physics(*existing, *pc);
                        } else {
                            auto* added = em.add<ECS_PhysicsComponent>(delta.handle);
                            if (added) apply_physics(*added, *pc);
                        }
                    }
                    break;
                }
                case ComponentType::Health: {
                    if (auto* hc = dynamic_cast<const SerialHealthComponent*>(comp.get())) {
                        if (auto* existing = em.get<ECS_HealthComponent>(delta.handle)) {
                            apply_health(*existing, *hc);
                        } else {
                            auto* added = em.add<ECS_HealthComponent>(delta.handle);
                            if (added) apply_health(*added, *hc);
                        }
                    }
                    break;
                }
            }
        }
        
        // Handle removed components
        for (ComponentType type : delta.removed) {
            switch (type) {
                case ComponentType::Transform:
                    em.remove<ECS_TransformComponent>(delta.handle);
                    break;
                case ComponentType::Physics:
                    em.remove<ECS_PhysicsComponent>(delta.handle);
                    break;
                case ComponentType::Health:
                    em.remove<ECS_HealthComponent>(delta.handle);
                    break;
            }
        }
        
        // If all components removed, destroy entity
        if (!em.has<ECS_TransformComponent>(delta.handle) &&
            !em.has<ECS_PhysicsComponent>(delta.handle) &&
            !em.has<ECS_HealthComponent>(delta.handle)) {
            em.destroy(delta.handle);
        }
    }
}

void StateSync::interpolate(
    const StateSnapshot& from,
    const StateSnapshot& to,
    f32 alpha,
    EntityManager& out) {
    
    // Build maps
    std::unordered_map<EntityHandle, const EntityState*, EntityHandleHash> from_map;
    for (const auto& e : from.entities) from_map[e.handle] = &e;
    
    std::unordered_map<EntityHandle, const EntityState*, EntityHandleHash> to_map;
    for (const auto& e : to.entities) to_map[e.handle] = &e;
    
    // Interpolate common entities
    for (const auto& [handle, to_state] : to_map) {
        auto from_it = from_map.find(handle);
        if (from_it != from_map.end()) {
            const EntityState& from_state = *from_it->second;
            
            // Interpolate transform
            if (auto* from_t = get_component<SerialTransformComponent>(from_state);
                auto* to_t = get_component<SerialTransformComponent>(*to_state)) {
                
                SerialTransformComponent interp;
                interp.position = lerp(from_t->position, to_t->position, alpha);
                interp.rotation = slerp(from_t->rotation, to_t->rotation, alpha);
                interp.scale = lerp(from_t->scale, to_t->scale, alpha);
                
                // Apply to output entity manager
                // ...
            }
        }
    }
}

} // namespace net_mp