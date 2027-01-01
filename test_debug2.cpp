#include "net_mp/entity.hpp"
#include <iostream>

using namespace net_mp;

int main() {
    EntityManager em;
    std::cout << "EntityManager created" << std::endl;
    
    auto h = em.create();
    std::cout << "Created entity: id=" << h.id << " gen=" << h.generation << std::endl;
    std::cout << "Entity valid: " << em.valid(h) << std::endl;
    
    // Check component arrays
    std::cout << "About to add TransformComponent..." << std::endl;
    auto* t = em.add<TransformComponent>(h);
    std::cout << "Add result: " << (t ? "ok" : "null") << std::endl;
    return 0;
}
