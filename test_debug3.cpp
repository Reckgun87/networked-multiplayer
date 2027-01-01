#include "net_mp/entity.hpp"
#include <iostream>

using namespace net_mp;

int main() {
    EntityManager em;
    std::cout << "EntityManager created" << std::endl;
    std::cout << "EntityManager address: " << &em << std::endl;
    
    auto h = em.create();
    std::cout << "Created entity: id=" << h.id << " gen=" << h.generation << std::endl;
    
    // Check the component array pointer
    auto& arr = em.get_component_array<TransformComponent>();
    std::cout << "ComponentArray address: " << &arr << std::endl;
    std::cout << "ComponentArray size: " << arr.size() << std::endl;
    
    std::cout << "About to add TransformComponent..." << std::endl;
    auto* t = em.add<TransformComponent>(h);
    std::cout << "Add result: " << (t ? "ok" : "null") << std::endl;
    return 0;
}
