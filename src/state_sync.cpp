#include "net_mp/state_sync.hpp"
#include "net_mp/entity.hpp"
#include <algorithm>

namespace net_mp {

StateSnapshot StateSync::create_snapshot(const EntityManager& em, u32 tick) {
    StateSnapshot snapshot;
    snapshot.tick = tick;
    snapshot.timestamp = std::chrono::steady_clock::now();
    
    // Iterate all entities with TransformComponent
    em.for_each<TransformComponent>([&](const TransformComponent& transform) {
        EntityState state;
        state.handle = {0, 0}; // Would need proper handle tracking
        state.archetype_id = 0;
        
        state.components.push_back(std::make_unique<TransformComponent>(transform));
        
        // Add physics if present
        if (auto* physics = em.get<PhysicsComponent>(state.handle)) {
            state.components.push_back(std::make_unique<PhysicsComponent>(*physics));
        }
        
        // Add health if present
        if (auto* health = em.get<HealthComponent>(state.handle)) {
            state.components.push_back(std::make_unique<HealthComponent>(*health));
        }
        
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
    current.for_each<TransformComponent>([&](const TransformComponent& transform) {
        EntityHandle handle = {0, 0}; // Need proper handle
        
        auto it = prev_map.find(handle);
        if (it == prev_map.end()) {
            // New entity
            EntityDelta delta;
            delta.handle = handle;
            delta.archetype_id = 0;
            delta.changes.emplace_back(ComponentType::Transform, 
                std::make_unique<TransformComponent>(transform));
            deltas.push_back(std::move(delta));
        } else {
            // Check for changes
            const EntityState& prev = *it->second;
            bool changed = false;
            
            // Check transform
            if (auto* prev_transform = get_component<TransformComponent>(prev)) {
                if (!prev_transform->equals(&transform)) {
                    changed = true;
                }
            } else {
                changed = true;
            }
            
            if (changed) {
                EntityDelta delta;
                delta.handle = handle;
                delta.archetype_id = 0;
                delta.changes.emplace_back(ComponentType::Transform,
                    std::make_unique<TransformComponent>(transform));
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
                    if (auto* tc = dynamic_cast<const TransformComponent*>(comp.get())) {
                        auto* added = em.add<TransformComponent>(new_handle);
                        if (added) *added = *tc;
                    }
                    break;
                }
                case ComponentType::Physics: {
                    if (auto* pc = dynamic_cast<const PhysicsComponent*>(comp.get())) {
                        auto* added = em.add<PhysicsComponent>(new_handle);
                        if (added) *added = *pc;
                    }
                    break;
                }
                case ComponentType::Health: {
                    if (auto* hc = dynamic_cast<const HealthComponent*>(comp.get())) {
                        auto* added = em.add<HealthComponent>(new_handle);
                        if (added) *added = *hc;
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
                    if (auto* tc = dynamic_cast<const TransformComponent*>(comp.get())) {
                        if (auto* existing = em.get<TransformComponent>(delta.handle)) {
                            *existing = *tc;
                        } else {
                            auto* added = em.add<TransformComponent>(delta.handle);
                            if (added) *added = *tc;
                        }
                    }
                    break;
                }
                case ComponentType::Physics: {
                    if (auto* pc = dynamic_cast<const PhysicsComponent*>(comp.get())) {
                        if (auto* existing = em.get<PhysicsComponent>(delta.handle)) {
                            *existing = *pc;
                        } else {
                            auto* added = em.add<PhysicsComponent>(delta.handle);
                            if (added) *added = *pc;
                        }
                    }
                    break;
                }
                case ComponentType::Health: {
                    if (auto* hc = dynamic_cast<const HealthComponent*>(comp.get())) {
                        if (auto* existing = em.get<HealthComponent>(delta.handle)) {
                            *existing = *hc;
                        } else {
                            auto* added = em.add<HealthComponent>(delta.handle);
                            if (added) *added = *hc;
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
                    em.remove<TransformComponent>(delta.handle);
                    break;
                case ComponentType::Physics:
                    em.remove<PhysicsComponent>(delta.handle);
                    break;
                case ComponentType::Health:
                    em.remove<HealthComponent>(delta.handle);
                    break;
            }
        }
        
        // If all components removed, destroy entity
        if (!em.has<TransformComponent>(delta.handle) &&
            !em.has<PhysicsComponent>(delta.handle) &&
            !em.has<HealthComponent>(delta.handle)) {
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
            if (auto* from_t = get_component<TransformComponent>(from_state);
                auto* to_t = get_component<TransformComponent>(*to_state)) {
                
                TransformComponent interp;
                interp.position = lerp(from_t->position, to_t->position, alpha);
                interp.rotation = slerp(from_t->rotation, to_t->rotation, alpha);
                interp.scale = lerp(from_t->scale, to_t->scale, alpha);
                
                // Apply to output entity manager
                // ...
            }
        }
    }
}

template<typename T>
const T* StateSync::get_component(const EntityState& state) {
    for (const auto& comp : state.components) {
        if (comp->type() == T::TYPE_ID) {
            return dynamic_cast<const T*>(comp.get());
        }
    }
    return nullptr;
}

} // namespace net_mp