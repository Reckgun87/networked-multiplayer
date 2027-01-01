#include "net_mp/entity.hpp"
#include <iostream>
#include <cassert>

using namespace net_mp;

int main() {
    EntityManager em;
    
    auto h = em.create();
    std::cout << "Created entity: id=" << h.id << " gen=" << h.generation << std::endl;
    assert(h.valid());
    
    auto* t = em.add<TransformComponent>(h);
    std::cout << "Added transform: " << (t ? "ok" : "null") << std::endl;
    assert(t != nullptr);
    t->position = {1.0f, 2.0f, 3.0f};
    
    auto* t2 = em.get<TransformComponent>(h);
    std::cout << "Get transform: " << (t2 ? "ok" : "null") << std::endl;
    assert(t2 != nullptr);
    
    // Destroy
    std::cout << "Before destroy: valid=" << em.valid(h) << std::endl;
    em.destroy(h);
    std::cout << "After destroy: valid=" << em.valid(h) << std::endl;
    // Can't access generations_ directly, but we can check valid()
    assert(!em.valid(h));
    
    // Reuse slot
    auto h2 = em.create();
    std::cout << "Reused entity: id=" << h2.id << " gen=" << h2.generation << std::endl;
    assert(h2.id == 1);
    assert(h2.generation == 2);
    
    std::cout << "PASS" << std::endl;
    return 0;
}
