#include "net_mp/state_sync.hpp"
#include "net_mp/entity.hpp"
#include <iostream>

using namespace net_mp;

int main() {
    EntityManager em;
    auto h = em.create();
    std::cout << "Created: id=" << h.id << " gen=" << h.generation << std::endl;
    
    auto* t = em.add<TransformComponent>(h);
    std::cout << "Add transform: " << (t ? "ok" : "null") << std::endl;
    
    em.destroy(h);
    std::cout << "After destroy: valid=" << em.valid(h) << std::endl;
    return 0;
}
