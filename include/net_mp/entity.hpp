#pragma once

#include "state_sync.hpp"
#include <cstdint>
#include <vector>
#include <unordered_map>
#include <memory>
#include <array>
#include <bitset>
#include <functional>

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

// Component storage (sparse set for cache efficiency)
template<typename T>
class ComponentArray {
    static_assert(std::is_trivially_copyable_v<T>, "Component must be trivially copyable");
    
    std::vector<T> dense_;
    std::vector<u32> sparse_; // entity_id -> dense index + 1 (0 = not present)
    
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
            // Need entity_id -> we don't have reverse mapping here
            // In real ECS, maintain entity_id array parallel to dense
        }
        dense_.pop_back();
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
    void clear() { dense_.clear(); sparse_.clear(); }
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

// Entity manager (archetype-based ECS)
class EntityManager {
    static constexpr u32 MAX_COMPONENTS = 32;
    
    // Component arrays by type ID
    std::array<std::unique_ptr<void>, MAX_COMPONENTS> component_arrays_;
    std::array<ComponentMask, MAX_COMPONENTS> component_masks_;
    
    // Archetypes
    std::vector<Archetype> archetypes_;
    std::unordered_map<ComponentMask, u32, ComponentMaskHash> archetype_map_;
    
    // Entity storage
    std::vector<EntityHandle> entities_;
    std::vector<u32> generations_;
    std::vector<u32> free_list_;
    u32 next_id_ = 1;
    
    // Component type registry
    template<typename T>
    struct TypeInfo {
        static constexpr u32 ID = 0;
        static ComponentArray<T>& get_array(EntityManager& em) {
            return *static_cast<ComponentArray<T>*>(em.component_arrays_[ID].get());
        }
    };
    
    // Specialize for known components
    template<> struct TypeInfo<TransformComponent> { static constexpr u32 ID = 0; };
    template<> struct TypeInfo<PhysicsComponent> { static constexpr u32 ID = 1; };
    template<> struct TypeInfo<HealthComponent> { static constexpr u32 ID = 2; };
    
    // Custom component registration
    template<typename T>
    u32 register_component_type(u32 id) {
        if (component_arrays_[id]) return id;
        component_arrays_[id] = std::make_unique<ComponentArray<T>>();
        return id;
    }
    
public:
    EntityManager() {
        generations_.reserve(1024);
        generations_.push_back(0); // Index 0 unused
        
        // Register built-in components
        register_component_type<TransformComponent>(0);
        register_component_type<PhysicsComponent>(1);
        register_component_type<HealthComponent>(2);
    }
    
    // Entity creation
    EntityHandle create() {
        u32 id;
        if (!free_list_.empty()) {
            id = free_list_.back();
            free_list_.pop_back();
            generations_[id]++;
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
                // Need to call remove - but need type
                // In real implementation, track archetype per entity
            }
        }
        
        // Remove from archetype
        // ... 
        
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
    
    // Component operations
    template<typename T>
    T* add(EntityHandle handle) {
        if (!valid(handle)) return nullptr;
        return TypeInfo<T>::get_array(*this).add(handle);
    }
    
    template<typename T>
    void remove(EntityHandle handle) {
        if (!valid(handle)) return;
        TypeInfo<T>::get_array(*this).remove(handle);
    }
    
    template<typename T>
    T* get(EntityHandle handle) {
        if (!valid(handle)) return nullptr;
        return TypeInfo<T>::get_array(*this).get(handle);
    }
    
    template<typename T>
    const T* get(EntityHandle handle) const {
        if (!valid(handle)) return nullptr;
        return TypeInfo<T>::get_array(*this).get(handle);
    }
    
    template<typename T>
    bool has(EntityHandle handle) const {
        if (!valid(handle)) return false;
        return TypeInfo<T>::get_array(*const_cast<EntityManager*>(this)).has(handle);
    }
    
    template<typename T>
    std::span<T> get_all() {
        return TypeInfo<T>::get_array(*this).all();
    }
    
    template<typename T>
    std::span<const T> get_all() const {
        return TypeInfo<T>::get_array(*const_cast<EntityManager*>(this)).all();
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
        auto& arr = TypeInfo<T>::get_array(*this);
        for (auto& comp : arr.all()) {
            func(comp);
        }
    }
    
    template<typename T, typename Func>
    void for_each(Func&& func) const {
        auto& arr = TypeInfo<T>::get_array(*const_cast<EntityManager*>(this));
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
        for (auto& arr : component_arrays_) arr.reset();
        for (auto& arch : archetypes_) arch.entities.clear();
        next_id_ = 1;
        generations_.clear();
        generations_.push_back(0);
    }
};

// Component mask hash for unordered_map
struct ComponentMaskHash {
    size_t operator()(const ComponentMask& mask) const noexcept {
        return mask.to_ullong();
    }
};

// Built-in component types (for template specializations)
struct TransformComponent;
struct PhysicsComponent;
struct HealthComponent;

// Math helpers
inline Vec3 lerp(const Vec3& a, const Vec3& b, f32 t) {
    return a + (b - a) * t;
}

inline Quat slerp(const Quat& a, const Quat& b, f32 t) {
    // Simplified - real implementation needs proper slerp
    f32 dot = a.x*b.x + a.y*b.y + a.z*b.z + a.w*b.w;
    Quat result;
    if (dot < 0) {
        result = { -b.x, -b.y, -b.z, -b.w };
        dot = -dot;
    } else {
        result = b;
    }
    if (dot > 0.9995f) {
        // Near parallel - lerp
        result.x = lerp(f32(a.x), f32(result.x), t);
        result.y = lerp(f32(a.y), f32(result.y), t);
        result.z = lerp(f32(a.z), f32(result.z), t);
        result.w = lerp(f32(a.w), f32(result.w), t);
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