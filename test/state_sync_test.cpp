#include "net_mp/state_sync.hpp"
#include "net_mp/entity.hpp"
#include <cassert>
#include <iostream>

using namespace net_mp;

void test_entity_manager_basic() {
    std::cout << "test_entity_manager_basic... ";
    EntityManager em;
    
    auto h = em.create();
    assert(h.valid());
    assert(h.id == 1);
    assert(h.generation == 1);
    
    auto* t = em.add<TransformComponent>(h);
    assert(t != nullptr);
    t->position = {1.0f, 2.0f, 3.0f};
    
    auto* t2 = em.get<TransformComponent>(h);
    assert(t2 != nullptr);
    assert(t2->position.x == 1.0f);
    assert(t2->position.y == 2.0f);
    assert(t2->position.z == 3.0f);
    
    // Non-existent entity
    EntityHandle invalid{999, 0};
    assert(!em.valid(invalid));
    assert(em.get<TransformComponent>(invalid) == nullptr);
    
    // Destroy
    em.destroy(h);
    assert(!em.valid(h));
    assert(em.get<TransformComponent>(h) == nullptr);
    
    // Reuse slot
    auto h2 = em.create();
    assert(h2.id == 1);
    assert(h2.generation == 2); // Generation incremented
    
    std::cout << "PASS\n";
}

void test_entity_manager_components() {
    std::cout << "test_entity_manager_components... ";
    EntityManager em;
    
    auto h = em.create();
    auto* t = em.add<TransformComponent>(h);
    auto* p = em.add<PhysicsComponent>(h);
    auto* hc = em.add<HealthComponent>(h);
    
    assert(t != nullptr);
    assert(p != nullptr);
    assert(hc != nullptr);
    
    // Modify
    t->position = {10, 20, 30};
    p->velocity = {1, 0, 0};
    hc->current = 50;
    
    // Verify
    assert(em.get<TransformComponent>(h)->position.x == 10);
    assert(em.get<PhysicsComponent>(h)->velocity.x == 1);
    assert(em.get<HealthComponent>(h)->current == 50);
    
    // Remove component
    em.remove<PhysicsComponent>(h);
    assert(em.get<PhysicsComponent>(h) == nullptr);
    assert(em.get<TransformComponent>(h) != nullptr);
    assert(em.get<HealthComponent>(h) != nullptr);
    
    // Query
    ComponentMask mask;
    mask.set(0); // Transform
    mask.set(2); // Health
    
    auto results = em.query(mask);
    assert(results.size() == 1);
    assert(results[0] == h);
    
    std::cout << "PASS\n";
}

void test_entity_template() {
    std::cout << "test_entity_template... ";
    EntityManager em;
    
    EntityManager::EntityTemplate tmpl;
    tmpl.init = [](EntityManager& em, EntityHandle h) {
        auto* t = em.add<TransformComponent>(h);
        if (t) t->position = {100, 200, 300};
        auto* p = em.add<PhysicsComponent>(h);
        if (p) p->mass = 2.0f;
        auto* hc = em.add<HealthComponent>(h);
        if (hc) hc->current = 100;
    };
    
    auto h = em.spawn(tmpl);
    assert(h.valid());
    
    assert(em.get<TransformComponent>(h)->position.x == 100);
    assert(em.get<PhysicsComponent>(h)->mass == 2.0f);
    assert(em.get<HealthComponent>(h)->current == 100);
    
    std::cout << "PASS\n";
}

void test_math_lerp_slerp() {
    std::cout << "test_math_lerp_slerp... ";
    Vec3 a{0, 0, 0};
    Vec3 b{10, 20, 30};
    
    Vec3 mid = lerp(a, b, 0.5f);
    assert(mid.x == 5.0f);
    assert(mid.y == 10.0f);
    assert(mid.z == 15.0f);
    
    Vec3 start = lerp(a, b, 0.0f);
    assert(start.x == 0 && start.y == 0 && start.z == 0);
    
    Vec3 end = lerp(a, b, 1.0f);
    assert(end.x == 10 && end.y == 20 && end.z == 30);
    
    // Slerp
    Quat qa{0, 0, 0, 1}; // Identity
    Quat qb{0.70710677f, 0, 0, 0.70710677f}; // 90 deg around X
    
    Quat mid_q = slerp(qa, qb, 0.5f);
    // 45 deg around X
    assert(std::abs(mid_q.x - 0.382683f) < 0.01f);
    assert(std::abs(mid_q.w - 0.92388f) < 0.01f);
    
    std::cout << "PASS\n";
}

void test_snapshot_creation() {
    std::cout << "test_snapshot_creation... ";
    EntityManager em;
    
    // Create some entities
    for (int i = 0; i < 10; ++i) {
        auto h = em.create();
        auto* t = em.add<TransformComponent>(h);
        if (t) t->position = {static_cast<f32>(i * 10), 0, 0};
        auto* p = em.add<PhysicsComponent>(h);
        if (p) p->velocity = {1, 0, 0};
        if (i % 2 == 0) {
            auto* hc = em.add<HealthComponent>(h);
            if (hc) hc->current = 100;
        }
    }
    
    auto snapshot = StateSync::create_snapshot(em, 42);
    
    assert(snapshot.tick == 42);
    assert(snapshot.entities.size() == 10);
    
    // Check components
    int transform_count = 0, physics_count = 0, health_count = 0;
    for (const auto& e : snapshot.entities) {
        for (const auto& comp : e.components) {
            switch (comp->type()) {
                case ComponentType::Transform: transform_count++; break;
                case ComponentType::Physics: physics_count++; break;
                case ComponentType::Health: health_count++; break;
            }
        }
    }
    
    assert(transform_count == 10);
    assert(physics_count == 10);
    assert(health_count == 5);
    
    std::cout << "PASS\n";
}

void test_snapshot_serialization() {
    std::cout << "test_snapshot_serialization... ";
    EntityManager em;
    
    auto h = em.create();
    auto* t = em.add<TransformComponent>(h);
    if (t) t->position = {1.5f, 2.5f, 3.5f};
    auto* p = em.add<PhysicsComponent>(h);
    if (p) p->velocity = {0.1f, 0.2f, 0.3f};
    auto* hc = em.add<HealthComponent>(h);
    if (hc) { hc->current = 75; hc->max = 100; }
    
    auto snapshot = StateSync::create_snapshot(em, 100);
    
    // Serialize
    ByteBuffer buf;
    snapshot.serialize(buf);
    
    // Deserialize
    buf.read_pos_ = 0;
    StateSnapshot out;
    assert(out.deserialize(buf));
    
    assert(out.tick == 100);
    assert(out.entities.size() == 1);
    
    const auto& entity = out.entities[0];
    assert(entity.components.size() == 3);
    
    // Check transform
    if (auto* tc = dynamic_cast<const TransformComponent*>(entity.components[0].get())) {
        assert(std::abs(tc->position.x - 1.5f) < 0.001f);
        assert(std::abs(tc->position.y - 2.5f) < 0.001f);
        assert(std::abs(tc->position.z - 3.5f) < 0.001f);
    }
    
    std::cout << "PASS\n";
}

void test_delta_creation() {
    std::cout << "test_delta_creation... ";
    EntityManager em;
    
    // Initial state
    for (int i = 0; i < 5; ++i) {
        auto h = em.create();
        auto* t = em.add<TransformComponent>(h);
        if (t) t->position = {static_cast<f32>(i), 0, 0};
    }
    
    auto snap1 = StateSync::create_snapshot(em, 1);
    
    // Modify: move entity 0, add entity 5, remove entity 4
    em.get<TransformComponent>(EntityHandle{1, 1})->position.x = 100;
    auto h5 = em.create();
    auto* t5 = em.add<TransformComponent>(h5);
    if (t5) t5->position = {50, 0, 0};
    em.destroy(EntityHandle{5, 1}); // entity 4 (id=5, gen=1)
    
    auto snap2 = StateSync::create_snapshot(em, 2);
    
    // Create delta
    auto deltas = StateSync::create_delta(snap1, em, 2);
    
    // Should have: entity 0 moved, entity 5 created, entity 4 destroyed
    assert(deltas.size() >= 2);
    
    int updates = 0, creates = 0, destroys = 0;
    for (const auto& d : deltas) {
        if (!d.changes.empty()) {
            if (d.handle.id == 1 && d.handle.generation == 1) updates++;
            else if (d.handle == h5) creates++;
        }
        if (!d.removed.empty()) destroys++;
    }
    
    assert(updates >= 1);
    assert(creates >= 1);
    assert(destroys >= 1);
    
    std::cout << "PASS\n";
}

void test_snapshot_apply() {
    std::cout << "test_snapshot_apply... ";
    EntityManager em1;
    
    // Create initial entities
    for (int i = 0; i < 3; ++i) {
        auto h = em1.create();
        auto* t = em1.add<TransformComponent>(h);
        if (t) t->position = {static_cast<f32>(i), 0, 0};
    }
    
    auto snapshot = StateSync::create_snapshot(em1, 1);
    
    // New entity manager
    EntityManager em2;
    StateSync::apply_snapshot(em2, snapshot);
    
    // Should have same entities
    assert(em2.entity_count() == 3);
    
    // Check positions
    auto results = em2.query(ComponentMask().set(0));
    for (const auto& h : results) {
        auto* t = em2.get<TransformComponent>(h);
        assert(t != nullptr);
        // Position should match one of the original
        bool found = false;
        for (int i = 0; i < 3; ++i) {
            if (std::abs(t->position.x - i) < 0.001f) {
                found = true;
                break;
            }
        }
        assert(found);
    }
    
    std::cout << "PASS\n";
}

int main() {
    std::cout << "Running State Sync Tests\n";
    std::cout << "========================\n";
    
    test_entity_manager_basic();
    test_entity_manager_components();
    test_entity_template();
    test_math_lerp_slerp();
    test_snapshot_creation();
    test_snapshot_serialization();
    test_delta_creation();
    test_snapshot_apply();
    
    std::cout << "\nAll tests passed!\n";
    return 0;
}