#include <benchmark/benchmark.h>
#include "net_mp/serialization.hpp"
#include "net_mp/entity.hpp"
#include <vector>
#include <random>

using namespace net_mp;

static void BM_ByteBuffer_WriteRead(benchmark::State& state) {
    ByteBuffer buf;
    buf.reserve(1024);
    
    for (auto _ : state) {
        buf.clear();
        buf.write_u8(0xFF);
        buf.write_u16(0x1234);
        buf.write_u32(0x12345678);
        buf.write_u64(0x123456789ABCDEF0);
        buf.write_f32(3.14159f);
        buf.write_f64(2.718281828);
        buf.write_string("Hello, World!");
        
        u8 v8; u16 v16; u32 v32; u64 v64; f32 vf32; f64 vf64; std::string str;
        buf.read_pos_ = 0;
        buf.read_u8(v8);
        buf.read_u16(v16);
        buf.read_u32(v32);
        buf.read_u64(v64);
        buf.read_f32(vf32);
        buf.read_f64(vf64);
        buf.read_string(str);
    }
    state.SetItemsProcessed(state.iterations() * 8);
}
BENCHMARK(BM_ByteBuffer_WriteRead)->UseRealTime()->Unit(benchmark::kNanosecond);

static void BM_ByteBuffer_Vector(benchmark::State& state) {
    ByteBuffer buf;
    std::vector<u32> data(1000);
    for (size_t i = 0; i < data.size(); ++i) data[i] = static_cast<u32>(i);
    
    for (auto _ : state) {
        buf.clear();
        write_vector(buf, data);
        
        std::vector<u32> out;
        buf.read_pos_ = 0;
        read_vector(buf, out);
    }
    state.SetItemsProcessed(state.iterations() * 1000);
}
BENCHMARK(BM_ByteBuffer_Vector)->UseRealTime()->Unit(benchmark::kNanosecond);

static void BM_Message_Serialize(benchmark::State& state) {
    Message msg(MsgType::EntityUpdate, 1);
    msg.header.flags = FLAG_RELIABLE | FLAG_ORDERED;
    
    // Payload: entity update
    msg.payload.write_u32(42); // entity id
    msg.payload.write_u8(1);   // component count
    msg.payload.write_u8(static_cast<u8>(ComponentType::Transform));
    msg.payload.write_f32(1.0f);
    msg.payload.write_f32(2.0f);
    msg.payload.write_f32(3.0f);
    msg.payload.write_f32(0.0f);
    msg.payload.write_f32(0.0f);
    msg.payload.write_f32(0.0f);
    msg.payload.write_f32(1.0f);
    msg.payload.write_f32(1.0f);
    msg.payload.write_f32(1.0f);
    msg.payload.write_f32(1.0f);
    
    for (auto _ : state) {
        ByteBuffer buf;
        msg.serialize(buf);
        
        Message out;
        buf.read_pos_ = 0;
        Message::deserialize(buf, out);
    }
    state.SetItemsProcessed(state.iterations());
}
BENCHMARK(BM_Message_Serialize)->UseRealTime()->Unit(benchmark::kNanosecond);

static void BM_EntityManager_CreateDestroy(benchmark::State& state) {
    EntityManager em;
    
    for (auto _ : state) {
        auto h = em.create();
        auto* t = em.add<TransformComponent>(h);
        if (t) t->position = {1, 2, 3};
        em.destroy(h);
    }
    state.SetItemsProcessed(state.iterations());
}
BENCHMARK(BM_EntityManager_CreateDestroy)->UseRealTime()->Unit(benchmark::kNanosecond);

static void BM_EntityManager_Query(benchmark::State& state) {
    EntityManager em;
    
    // Create 1000 entities
    for (int i = 0; i < 1000; ++i) {
        auto h = em.create();
        auto* t = em.add<TransformComponent>(h);
        if (t) t->position = {static_cast<f32>(i), 0, 0};
        if (i % 2 == 0) {
            auto* p = em.add<PhysicsComponent>(h);
            if (p) p->velocity = {1, 0, 0};
        }
        if (i % 3 == 0) {
            auto* h = em.add<HealthComponent>(h);
            if (h) h->current = 100;
        }
    }
    
    ComponentMask mask;
    mask.set(0); // Transform
    mask.set(1); // Physics
    
    for (auto _ : state) {
        auto results = em.query(mask);
        benchmark::DoNotOptimize(results);
    }
    state.SetItemsProcessed(state.iterations() * 500);
}
BENCHMARK(BM_EntityManager_Query)->UseRealTime()->Unit(benchmark::kNanosecond);

static void BM_StateSnapshot_Create(benchmark::State& state) {
    EntityManager em;
    
    for (int i = 0; i < 500; ++i) {
        auto h = em.create();
        auto* t = em.add<TransformComponent>(h);
        if (t) t->position = {static_cast<f32>(i), 0, 0};
        auto* p = em.add<PhysicsComponent>(h);
        if (p) p->velocity = {1, 0, 0};
    }
    
    for (auto _ : state) {
        auto snapshot = StateSync::create_snapshot(em, 1);
        benchmark::DoNotOptimize(snapshot);
    }
    state.SetItemsProcessed(state.iterations() * 500);
}
BENCHMARK(BM_StateSnapshot_Create)->UseRealTime()->Unit(benchmark::kNanosecond);

static void BM_Math_LerpSlerp(benchmark::State& state) {
    Vec3 a{0, 0, 0}, b{10, 20, 30};
    Quat qa{0, 0, 0, 1}, qb{0.707f, 0, 0, 0.707f};
    
    for (auto _ : state) {
        for (f32 t = 0; t < 1.0f; t += 0.01f) {
            Vec3 pos = lerp(a, b, t);
            Quat rot = slerp(qa, qb, t);
            benchmark::DoNotOptimize(pos);
            benchmark::DoNotOptimize(rot);
        }
    }
    state.SetItemsProcessed(state.iterations() * 100);
}
BENCHMARK(BM_Math_LerpSlerp)->UseRealTime()->Unit(benchmark::kNanosecond);

BENCHMARK_MAIN();