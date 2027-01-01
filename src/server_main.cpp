#include "net_mp/server.hpp"
#include <iostream>
#include <signal.h>
#include <atomic>

static std::atomic<bool> g_running{true};

void signal_handler(int sig) {
    g_running.store(false);
}

int main(int argc, char** argv) {
    signal(SIGINT, signal_handler);
    signal(SIGTERM, signal_handler);
    
    net_mp::ServerConfig config;
    config.port = 7777;
    config.tick_rate = 60;
    config.snapshot_rate = 20;
    config.max_players = 64;
    
    // Parse args
    for (int i = 1; i < argc; ++i) {
        if (strcmp(argv[i], "--port") == 0 && i + 1 < argc) {
            config.port = static_cast<net_mp::u16>(atoi(argv[++i]));
        } else if (strcmp(argv[i], "--tickrate") == 0 && i + 1 < argc) {
            config.tick_rate = static_cast<net_mp::u32>(atoi(argv[++i]));
        } else if (strcmp(argv[i], "--maxplayers") == 0 && i + 1 < argc) {
            config.max_players = static_cast<net_mp::u32>(atoi(argv[++i]));
        } else if (strcmp(argv[i], "--help") == 0) {
            std::cout << "Usage: " << argv[0] << " [options]\n";
            std::cout << "Options:\n";
            std::cout << "  --port <port>        Server port (default: 7777)\n";
            std::cout << "  --tickrate <rate>    Server tick rate (default: 60)\n";
            std::cout << "  --maxplayers <n>     Maximum players (default: 64)\n";
            std::cout << "  --help               Show this help\n";
            return 0;
        }
    }
    
    net_mp::GameServer server(config);
    
    server.set_event_callback([](const net_mp::GameEvent& evt) {
        const char* type_str = "Unknown";
        switch (evt.type) {
            case net_mp::GameEvent::PlayerJoin: type_str = "PlayerJoin"; break;
            case net_mp::GameEvent::PlayerLeave: type_str = "PlayerLeave"; break;
            case net_mp::GameEvent::PlayerSpawn: type_str = "PlayerSpawn"; break;
            case net_mp::GameEvent::PlayerDeath: type_str = "PlayerDeath"; break;
            case net_mp::GameEvent::ScoreChange: type_str = "ScoreChange"; break;
            case net_mp::GameEvent::ChatMessage: type_str = "ChatMessage"; break;
            case net_mp::GameEvent::Custom: type_str = "Custom"; break;
        }
        std::cout << "[EVENT] " << type_str << " player=" << evt.player_id 
                  << " entity=" << evt.entity_id << "\n";
    });
    
    server.set_player_callback([](net_mp::u32 player_id, bool joined) {
        std::cout << "[PLAYER] " << (joined ? "joined" : "left") << " id=" << player_id << "\n";
    });
    
    std::cout << "Starting server on port " << config.port << "\n";
    std::cout << "Tick rate: " << config.tick_rate << " Hz\n";
    std::cout << "Max players: " << config.max_players << "\n";
    
    if (!server.start()) {
        std::cerr << "Failed to start server\n";
        return 1;
    }
    
    std::cout << "Server running. Press Ctrl+C to stop.\n";
    
    // Main loop
    while (g_running.load()) {
        std::this_thread::sleep_for(std::chrono::seconds(1));
        
        // Print stats periodically
        static int counter = 0;
        if (++counter % 10 == 0) {
            const auto& stats = server.stats();
            std::cout << "[STATS] players=" << stats.players_connected.load()
                      << " entities=" << stats.entities_active.load()
                      << " ticks=" << stats.ticks_processed.load() << "\n";
        }
    }
    
    std::cout << "\nShutting down...\n";
    server.stop();
    std::cout << "Server stopped.\n";
    
    return 0;
}