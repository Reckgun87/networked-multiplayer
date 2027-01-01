#include "net_mp/client.hpp"
#include <iostream>
#include <signal.h>
#include <atomic>
#include <thread>

static std::atomic<bool> g_running{true};

void signal_handler(int sig) {
    g_running.store(false);
}

int main(int argc, char** argv) {
    signal(SIGINT, signal_handler);
    signal(SIGTERM, signal_handler);
    
    net_mp::ClientConfig config;
    config.server_host = "127.0.0.1";
    config.server_port = 7777;
    config.player_name = "Player";
    config.tick_rate = 60;
    config.interpolate = true;
    config.predict = true;
    
    // Parse args
    for (int i = 1; i < argc; ++i) {
        if (strcmp(argv[i], "--host") == 0 && i + 1 < argc) {
            config.server_host = argv[++i];
        } else if (strcmp(argv[i], "--port") == 0 && i + 1 < argc) {
            config.server_port = static_cast<net_mp::u16>(atoi(argv[++i]));
        } else if (strcmp(argv[i], "--name") == 0 && i + 1 < argc) {
            config.player_name = argv[++i];
        } else if (strcmp(argv[i], "--help") == 0) {
            std::cout << "Usage: " << argv[0] << " [options]\n";
            std::cout << "Options:\n";
            std::cout << "  --host <ip>          Server IP (default: 127.0.0.1)\n";
            std::cout << "  --port <port>        Server port (default: 7777)\n";
            std::cout << "  --name <name>        Player name (default: Player)\n";
            std::cout << "  --help               Show this help\n";
            return 0;
        }
    }
    
    net_mp::GameClient client(config);
    
    client.set_state_callback([](net_mp::ClientState state) {
        const char* str = "Unknown";
        switch (state) {
            case net_mp::ClientState::Disconnected: str = "Disconnected"; break;
            case net_mp::ClientState::Connecting: str = "Connecting"; break;
            case net_mp::ClientState::Connected: str = "Connected"; break;
            case net_mp::ClientState::Synchronizing: str = "Synchronizing"; break;
            case net_mp::ClientState::Playing: str = "Playing"; break;
            case net_mp::ClientState::Reconnecting: str = "Reconnecting"; break;
            case net_mp::ClientState::DisconnectedByServer: str = "DisconnectedByServer"; break;
        }
        std::cout << "[STATE] " << str << "\n";
    });
    
    client.set_snapshot_callback([](const net_mp::StateSnapshot& snapshot) {
        std::cout << "[SNAPSHOT] tick=" << snapshot.tick 
                  << " entities=" << snapshot.entities.size() << "\n";
    });
    
    client.set_entity_callback([](net_mp::EntityHandle handle, bool created) {
        std::cout << "[ENTITY] " << (created ? "created" : "destroyed") 
                  << " id=" << handle.id << " gen=" << handle.generation << "\n";
    });
    
    client.set_event_callback([](const net_mp::GameEvent& evt) {
        std::cout << "[EVENT] type=" << static_cast<int>(evt.type)
                  << " player=" << evt.player_id
                  << " entity=" << evt.entity_id << "\n";
    });
    
    std::cout << "Connecting to " << config.server_host << ":" << config.server_port 
              << " as " << config.player_name << "\n";
    
    if (!client.connect()) {
        std::cerr << "Failed to connect to server\n";
        return 1;
    }
    
    std::cout << "Connected! Player ID: " << client.player_id() << "\n";
    std::cout << "Press Ctrl+C to disconnect.\n";
    
    // Simulate input (in real game, this would come from input system)
    std::thread input_thread([&]() {
        net_mp::InputSnapshot input{};
        int counter = 0;
        
        while (g_running.load() && client.state() == net_mp::ClientState::Playing) {
            // Simulate movement
            input.forward = (counter % 4) < 2;
            input.right = (counter % 4) >= 2;
            input.yaw = static_cast<float>(counter) * 0.1f;
            input.timestamp = std::chrono::steady_clock::now();
            
            client.set_input(input);
            
            counter++;
            std::this_thread::sleep_for(std::chrono::milliseconds(16)); // ~60Hz
        }
    });
    
    // Main loop
    while (g_running.load()) {
        std::this_thread::sleep_for(std::chrono::seconds(1));
        
        if (client.state() == net_mp::ClientState::Playing) {
            const auto& stats = client.stats();
            std::cout << "[STATS] rtt=" << stats.rtt_ms.load() << "ms"
                      << " loss=" << stats.packet_loss_percent.load() << "%"
                      << " server_tick=" << stats.server_tick.load()
                      << " local_tick=" << stats.local_tick.load() << "\n";
        }
    }
    
    std::cout << "\nDisconnecting...\n";
    client.disconnect();
    input_thread.join();
    std::cout << "Disconnected.\n";
    
    return 0;
}