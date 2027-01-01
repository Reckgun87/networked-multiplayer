# Networked Multiplayer System

A C++20 implementation of a client-server multiplayer architecture with authoritative server, client-side prediction, entity interpolation, and delta compression. Designed for competitive/FPS-style games where latency and fairness matter.

## Architecture

```
┌─────────────────────────────────────────────────────────────────────────┐
│                           SERVER (Authoritative)                        │
│  ┌─────────────┐  ┌─────────────┐  ┌─────────────┐  ┌─────────────┐   │
│  │  Network    │  │   Game      │  │   Entity    │  │   State     │   │
│  │  Layer      │──▶│  Simulation │──▶│  Manager    │──▶│  Sync       │   │
│  │  (UDP +     │  │  (60 Hz)    │  │  (ECS)      │  │  (Delta)    │   │
│  │   Reliable) │  │             │  │             │  │             │   │
│  └─────────────┘  └─────────────┘  └─────────────┘  └─────────────┘   │
│        │                                                                 │
│        ▼                                                                 │
│  ┌─────────────┐                                                        │
│  │  Snapshot   │  20 Hz broadcast to all clients                       │
│  │  Broadcast  │                                                        │
│  └─────────────┘                                                        │
└─────────────────────────────────────────────────────────────────────────┘
                                    │
                    UDP Packets (Reliable + Unreliable)
                                    │
┌─────────────────────────────────────────────────────────────────────────┐
│                           CLIENT                                        │
│  ┌─────────────┐  ┌─────────────┐  ┌─────────────┐  ┌─────────────┐   │
│  │  Network    │  │  Input      │  │  Local      │  │  Render     │   │
│  │  Layer      │──▶│  Sampling   │──▶│  Simulation │──▶│  Interp.    │   │
│  │  (UDP +     │  │  (60 Hz)    │  │  (Predict)  │  │  (Snapshots)│   │
│  │   Reliable) │  │             │  │             │  │             │   │
│  └─────────────┘  └─────────────┘  └─────────────┘  └─────────────┘   │
│        ▲              │                    │                    │       │
│        │              ▼                    ▼                    ▼       │
│        └──────────────────────────────────────────────────────────┘     │
│                         Reconciliation (Rollback)                       │
└─────────────────────────────────────────────────────────────────────────┘
```

### Key Design Decisions

| Concern | Solution |
|---------|----------|
| **Cheating prevention** | Server-authoritative simulation; clients only send inputs |
| **Latency hiding** | Client-side prediction + server reconciliation |
| **Smooth rendering** | Entity interpolation between snapshots (lerp/slerp) |
| **Bandwidth** | Delta compression (only changed components), bit-packed serialization |
| **Reliability** | Selective reliability (inputs reliable, positions unreliable) |
| **Ordering** | Sequence numbers + ack-based retransmission |
| **Entity identity** | Generation-based handles (safe reuse after destroy) |
| **ECS performance** | Archetype-based sparse sets, cache-friendly iteration |

## Building

Requires: CMake 3.20+, C++20 compiler, Google Benchmark

```bash
mkdir build && cd build
cmake .. -DCMAKE_BUILD_TYPE=Release
make -j$(nproc)
```

### Targets
- `net_multiplayer` — Static library
- `server_main` — Dedicated server executable
- `client_main` — Client executable (with simulated input)
- `net_benchmark` — Google Benchmark executable
- `net_tests` — Unit tests

## Usage

### Server
```bash
./server_main --port 7777 --tickrate 60 --maxplayers 64
```

### Client
```bash
./client_main --host 127.0.0.1 --port 7777 --name "Player1"
```

## Network Protocol

### Message Types
| Type | ID | Direction | Reliability | Description |
|------|-----|-----------|-------------|-------------|
| Connect | 0x01 | C→S | Reliable | Initial connection with player name |
| ConnectAck | 0x02 | S→C | Reliable | Connection accepted, assigns player ID |
| Disconnect | 0x03 | Both | Reliable | Graceful disconnect |
| Heartbeat | 0x04 | Both | Unreliable | Keep-alive / RTT measurement |
| FullState | 0x10 | S→C | Reliable | Complete world snapshot |
| DeltaState | 0x11 | S→C | Reliable | Incremental changes |
| EntityCreate | 0x12 | S→C | Reliable | New entity spawned |
| EntityDestroy | 0x13 | S→C | Reliable | Entity removed |
| EntityUpdate | 0x14 | S→C | Unreliable | Component changes |
| PlayerInput | 0x20 | C→S | Reliable+Ordered | Input snapshot |
| InputAck | 0x21 | S→C | Unreliable | Input acknowledged |
| ChatMessage | 0x30 | Both | Reliable | Chat |
| GameEvent | 0x31 | Both | Reliable | Game events |

### Message Format
```
[Header: 16 bytes] [Payload: variable]
Header:
  u32 magic (0x4E45544D = "MNET")
  u16 version
  u8  type (MsgType)
  u8  flags (FLAG_RELIABLE, FLAG_ORDERED, etc.)
  u32 sequence
  u32 ack_sequence
  u32 payload_size
```

### Reliability
- **Reliable+Ordered**: Inputs, connection, snapshots (ACK + retransmit)
- **Unreliable**: Entity updates, heartbeats (fire-and-forget)
- **Retransmission**: Exponential backoff RTO, max 5 retries

## ECS (Entity Component System)

### Components
```cpp
struct TransformComponent { Vec3 position, rotation, scale; };
struct PhysicsComponent { Vec3 velocity, angular_velocity; f32 mass, drag; };
struct HealthComponent { i32 current, max, armor; };
```

### Entity Handles
```cpp
struct EntityHandle { u32 id; u32 generation; };
// Generation prevents use-after-free bugs
```

### Archetypes
Entities grouped by component combination for cache-friendly iteration.

## State Synchronization

### Full Snapshots (20 Hz)
Complete world state for new clients or recovery.

### Delta Compression
Only changed components sent per entity. Typical savings: 80-95% bandwidth.

### Client Interpolation
```
render_state = lerp(prev_snapshot, current_snapshot, alpha)
// alpha = (now - snapshot_time) / snapshot_interval
```

### Client Prediction
1. Sample input at 60 Hz
2. Apply locally immediately (predicted)
3. Send to server (reliable+ordered)
4. Server simulates, broadcasts result
5. Client receives snapshot, compares with predicted
6. If mismatch > threshold: rollback + replay inputs

## Performance

Typical on modern hardware:
- Server: ~1000 entities @ 60 Hz, <2ms/tick
- Client: ~500 entities interpolated, <1ms/frame
- Bandwidth: ~50 KB/s per client (delta compressed)
- RTT: <50ms LAN, <150ms internet

## Project Structure

```
networked-multiplayer/
├── CMakeLists.txt
├── include/net_mp/
│   ├── serialization.hpp   # ByteBuffer, endianness, type traits
│   ├── connection.hpp      # UDP transport, reliable connection
│   ├── server.hpp          # Authoritative server
│   ├── client.hpp          # Client with prediction
│   ├── state_sync.hpp      # Snapshots, delta compression
│   └── entity.hpp          # ECS, components, math
├── src/
│   ├── serialization.cpp
│   ├── connection.cpp
│   ├── server.cpp
│   ├── client.cpp
│   ├── state_sync.cpp
│   ├── entity.cpp
│   ├── server_main.cpp
│   └── client_main.cpp
├── bench/
│   └── net_benchmark.cpp
├── test/
│   ├── serialization_test.cpp
│   ├── connection_test.cpp
│   └── state_sync_test.cpp
└── README.md
```

## Limitations / Future Work

- [ ] Interest management (spatial partitioning for large worlds)
- [ ] Client-side lag compensation (rewind server entities)
- [ ] Voice chat integration
- [ ] NAT traversal (STUN/TURN/ICE)
- [ ] WebSocket/WebRTC transport for browser clients
- [ ] Replay system (deterministic simulation)
- [ ] Scripting integration (Lua for game logic)
- [ ] Mobile optimizations (background/foreground handling)

## License

MIT