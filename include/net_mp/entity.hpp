#pragma once

#include "serialization.hpp"
#include <vector>
#include <unordered_map>
#include <memory>
#include <array>
#include <bitset>
#include <functional>
#include <cmath>
#include <algorithm>
#include <span>

namespace net_mp {

// Basic math types
struct Vec3 {
    f32 x = 0, y = 0, z = 0;
    Vec3() = default;
    Vec3(f32 x_, f32 y_, f32 z_) : x(x_), y(y_), z(z_) {}
    Vec3 operator+(const Vec3& o) const { return {x+o.x, y+o.y, z+o.z}; }
    Vec3 operator-(const Vec3& o) const { return {x-o.x, y-o.y, z-o.z}; }
    Vec3 operator*(f32 s) const { return {x*s, y*s, z*s}; }
    Vec3& operator+=(const Vec3& o) { x+=o.x; y+=o.y; z+=o.z; return *this; }
    bool operator==(const Vec3& o) const { return x==o.x && y==o.y && z==o.z; }
};

struct Quat {
    f32 x = 0, y = 0, z = 0, w = 1;
    Quat() = default;
    Quat(f32 x_, f32 y_, f32 z_, f32 w_) : x(x_), y(y_), z(z_), w(w_) {}
    bool operator==(const Quat& o) const { return x==o.x && y==o.y && z==o.z && w==o.w; }
};

// Entity handle (generation-based for safe reuse)
struct EntityHandle {
    u32 id = 0;
    u32 generation = 0;
    
    bool operator==(const EntityHandle& o) const noexcept { return id == o.id && generation == o.generation; }
    bool operator!=(const EntityHandle& o) const noexcept { return !(*this == o); }
    bool valid() const noexcept { return id != 0; }
};

// Hash for unordered_map
struct EntityHandleHash {
    size_t operator()(const EntityHandle& h) const noexcept {
        return static_cast<size_t>(h.id) ^ (static_cast<size_t>(h.generation) << 16);
    }
};

// Component type IDs - used for array indexing
struct ComponentTypeID {
    // Built-in component type IDs
    static constexpr u32 Transform = 0;
    static constexpr u32 Physics = 1;
    static constexpr u32 Health = 2;
    static constexpr u32 MAX_BUILTIN = 32;
};

// Built-in component types (for template specializations) - trivially copyable for ECS
struct ECS_TransformComponent {
    Vec3 position{0, 0, 0};
    Quat rotation{0, 0, 0, 1};
    Vec3 scale{1, 1, 1};
};

struct ECS_PhysicsComponent {
    Vec3 velocity{0, 0, 0};
    Vec3 angular_velocity{0, 0, 0};
    f32 mass = 1.0f;
    f32 drag = 0.1f;
};

struct ECS_HealthComponent {
    i32 current = 100;
    i32 max = 100;
    i32 armor = 0;
};

// Type aliases for backward compatibility
using TransformComponent = ECS_TransformComponent;
using PhysicsComponent = ECS_PhysicsComponent;
using HealthComponent = ECS_HealthComponent;

// Component type traits - provides component ID for array indexing
template<typename T>
struct ComponentTraits {
    static constexpr u32 ID = ComponentTypeID::Transform; // default
};

// Specializations for built-in component types
template<> struct ComponentTraits<ECS_TransformComponent> { static constexpr u32 ID = ComponentTypeID::Transform; };
template<> struct ComponentTraits<ECS_PhysicsComponent> { static constexpr u32 ID = ComponentTypeID::Physics; };
template<> struct ComponentTraits<ECS_HealthComponent> { static constexpr u32 ID = ComponentTypeID::Health; };

// Component storage (sparse set for cache efficiency)
template<typename T>
class ComponentArray {
    static_assert(std::is_trivially_copyable_v<T>, "Component must be trivially copyable");
    
    std::vector<T> dense_;
    std::vector<u32> sparse_; // entity_id -> dense index + 1 (0 = not present)
    std::vector<u32> entity_ids_; // dense index -> entity_id
    
public:
    ComponentArray() = default;
    
    T* add(EntityHandle handle) {
        if (handle.id >= sparse_.size()) {
            sparse_.resize(handle.id + 1, 0);
        }
        if (sparse_[handle.id] != 0) return nullptr; // Already has component
        
        u32 index = static_cast<u32>(dense_.size());
        dense_.push_back(T{});
        sparse_[handle.id] = index + 1;
        entity_ids_.push_back(handle.id);
        return &dense_[index];
    }
    
    void remove(EntityHandle handle) {
        if (handle.id >= sparse_.size()) return;
        u32 index = sparse_[handle.id];
        if (index == 0) return;
        index--;
        
        // Swap with last
        u32 last_index = static_cast<u32>(dense_.size()) - 1;
        if (index != last_index) {
            dense_[index] = std::move(dense_[last_index]);
            // Update sparse for swapped entity
            u32 swapped_id = entity_ids_[last_index];
            sparse_[swapped_id] = index + 1;
            entity_ids_[index] = swapped_id;
        }
        dense_.pop_back();
        entity_ids_.pop_back();
        sparse_[handle.id] = 0;
    }
    
    T* get(EntityHandle handle) {
        if (handle.id >= sparse_.size()) return nullptr;
        u32 index = sparse_[handle.id];
        if (index == 0) return nullptr;
        return &dense_[index - 1];
    }
    
    const T* get(EntityHandle handle) const {
        if (handle.id >= sparse_.size()) return nullptr;
        u32 index = sparse_[handle.id];
        if (index == 0) return nullptr;
        return &dense_[index - 1];
    }
    
    bool has(EntityHandle handle) const {
        if (handle.id >= sparse_.size()) return false;
        return sparse_[handle.id] != 0;
    }
    
    std::span<T> all() { return dense_; }
    std::span<const T> all() const { return dense_; }
    size_t size() const { return dense_.size(); }
    void clear() { dense_.clear(); sparse_.clear(); entity_ids_.clear(); }
};

// Archetype: combination of component types
using ComponentMask = std::bitset<32>;

struct Archetype {
    u32 id = 0;
    ComponentMask mask;
    std::vector<EntityHandle> entities;
    
    bool matches(ComponentMask query) const {
        return (mask & query) == query;
    }
};

// Component mask hash for unordered_map
struct ComponentMaskHash {
    size_t operator()(const ComponentMask& mask) const noexcept {
        return mask.to_ullong();
    }
};

// Entity manager (archetype-based ECS)
class EntityManager {
    static constexpr u32 MAX_COMPONENTS = ComponentTypeID::MAX_BUILTIN;
    
    // Component arrays by type ID - raw pointers, manually managed
    std::array<void*, MAX_COMPONENTS> component_arrays_;
    std::array<ComponentMask, MAX_COMPONENTS> component_masks_;
    
    // Archetypes
    std::vector<Archetype> archetypes_;
    std::unordered_map<ComponentMask, u32, ComponentMaskHash> archetype_map_;
    
    // Entity storage
    std::vector<EntityHandle> entities_;
    std::vector<u32> generations_;
    std::vector<u32> free_list_;
    u32 next_id_ = 1;
    
    // Custom component registration
    template<typename T>
    u32 register_component_type(u32 id) {
        if (component_arrays_[id]) return id;
        component_arrays_[id] = new ComponentArray<T>();
        return id;
    }
    
public:
    EntityManager() : component_arrays_{}, component_masks_{} {
        generations_.reserve(1024);
        generations_.push_back(0); // Index 0 unused
        
        // Register built-in components
        register_component_type<ECS_TransformComponent>(ComponentTraits<ECS_TransformComponent>::ID);
        register_component_type<ECS_PhysicsComponent>(ComponentTraits<ECS_PhysicsComponent>::ID);
        register_component_type<ECS_HealthComponent>(ComponentTraits<ECS_HealthComponent>::ID);
    }
    
    // Entity creation
    EntityHandle create() {
        u32 id;
        if (!free_list_.empty()) {
            id = free_list_.back();
            free_list_.pop_back();
            // Generation was already incremented in destroy()
        } else {
            id = next_id_++;
            if (id >= generations_.size()) generations_.push_back(1);
            else generations_[id] = 1;
        }
        EntityHandle h{id, generations_[id]};
        entities_.push_back(h);
        return h;
    }
    
    void destroy(EntityHandle handle) {
        if (!valid(handle)) return;
        
        // Remove all components
        for (u32 i = 0; i < MAX_COMPONENTS; ++i) {
            if (component_arrays_[i]) {
                // Note: would need type-specific remove call
            }
        }
        
        // Invalidate entity by incrementing generation
        generations_[handle.id]++;
        
        // Free entity
        free_list_.push_back(handle.id);
        
        // Remove from entities_ vector
        auto it = std::find(entities_.begin(), entities_.end(), handle);
        if (it != entities_.end()) {
            *it = entities_.back();
            entities_.pop_back();
        }
    }
    
    bool valid(EntityHandle handle) const {
        if (handle.id == 0 || handle.id >= generations_.size()) return false;
        return generations_[handle.id] == handle.generation;
    }
    
    // Get component array for type T
    template<typename T>
    ComponentArray<T>& get_component_array() {
        static_assert(ComponentTraits<T>::ID < MAX_COMPONENTS, "Component ID out of range");
        return *static_cast<ComponentArray<T>*>(component_arrays_[ComponentTraits<T>::ID]);
    }
    
    // Component operations
    template<typename T>
    T* add(EntityHandle handle) {
        if (!valid(handle)) return nullptr;
        return get_component_array<T>().add(handle);
    }
    
    template<typename T>
    void remove(EntityHandle handle) {
        if (!valid(handle)) return;
        get_component_array<T>().remove(handle);
    }
    
    template<typename T>
    T* get(EntityHandle handle) {
        if (!valid(handle)) return nullptr;
        return get_component_array<T>().get(handle);
    }
    
    template<typename T>
    const T* get(EntityHandle handle) const {
        if (!valid(handle)) return nullptr;
        return const_cast<EntityManager*>(this)->get_component_array<T>().get(handle);
    }
    
    template<typename T>
    bool has(EntityHandle handle) const {
        if (!valid(handle)) return false;
        return const_cast<EntityManager*>(this)->get_component_array<T>().has(handle);
    }
    
    template<typename T>
    std::span<T> get_all() {
        return get_component_array<T>().all();
    }
    
    template<typename T>
    std::span<const T> get_all() const {
        return const_cast<EntityManager*>(this)->get_component_array<T>().all();
    }
    
    // Query entities with component mask
    std::vector<EntityHandle> query(ComponentMask mask) const {
        std::vector<EntityHandle> result;
        for (const auto& arch : archetypes_) {
            if (arch.matches(mask)) {
                result.insert(result.end(), arch.entities.begin(), arch.entities.end());
            }
        }
        return result;
    }
    
    // Iterate all entities with component
    template<typename T, typename Func>
    void for_each(Func&& func) {
        auto& arr = get_component_array<T>();
        for (auto& comp : arr.all()) {
            func(comp);
        }
    }
    
    template<typename T, typename Func>
    void for_each(Func&& func) const {
        auto& arr = const_cast<EntityManager*>(this)->get_component_array<T>();
        for (const auto& comp : arr.all()) {
            func(comp);
        }
    }
    
    // Entity template for spawning
    struct EntityTemplate {
        std::function<void(EntityManager&, EntityHandle)> init;
    };
    
    EntityHandle spawn(const EntityTemplate& tmpl) {
        EntityHandle h = create();
        if (h.valid() && tmpl.init) {
            tmpl.init(*this, h);
        }
        return h;
    }
    
    size_t entity_count() const { return entities_.size(); }
    void clear() {
        entities_.clear();
        free_list_.clear();
        // Don't delete component arrays - just clear entity tracking
        // The component arrays will be reused for new entities
        for (auto& arch : archetypes_) arch.entities.clear();
        next_id_ = 1;
        generations_.clear();
        generations_.push_back(0);
    }
};

// Scalar lerp for slerp
inline f32 lerp(f32 a, f32 b, f32 t) {
    return a + (b - a) * t;
}

// Math helpers
inline Vec3 lerp(const Vec3& a, const Vec3& b, f32 t) {
    return a + (b - a) * t;
}

inline Quat slerp(const Quat& a, const Quat& b, f32 t) {
    f32 dot = a.x*b.x + a.y*b.y + a.z*b.z + a.w*b.w;
    Quat result = b;
    if (dot < 0) {
        result = { -b.x, -b.y, -b.z, -b.w };
        dot = -dot;
    }
    if (dot > 0.9995f) {
        // Near parallel - lerp
        result.x = lerp(a.x, result.x, t);
        result.y = lerp(a.y, result.y, t);
        result.z = lerp(a.z, result.z, t);
        result.w = lerp(a.w, result.w, t);
    } else {
        // Proper slerp
        f32 theta = std::acos(dot);
        f32 sin_theta = std::sin(theta);
        f32 a_coeff = std::sin((1-t)*theta) / sin_theta;
        f32 b_coeff = std::sin(t*theta) / sin_theta;
        result.x = a.x * a_coeff + result.x * b_coeff;
        result.y = a.y * a_coeff + result.y * b_coeff;
        result.z = a.z * a_coeff + result.z * b_coeff;
        result.w = a.w * a_coeff + result.w * b_coeff;
    }
    return result;
}

} // namespace net_mp