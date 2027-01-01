#include "net_mp/serialization.hpp"
#include "net_mp/connection.hpp"
#include <cassert>
#include <iostream>
#include <string>
#include <vector>

using namespace net_mp;

void test_byte_buffer_basic() {
    std::cout << "test_byte_buffer_basic... ";
    ByteBuffer buf;
    
    buf.write_u8(0xFF);
    buf.write_u16(0x1234);
    buf.write_u32(0x12345678);
    buf.write_u64(0x123456789ABCDEF0);
    
    assert(buf.size() == 1 + 2 + 4 + 8);
    
    buf.set_read_position(0);
    u8 v8; u16 v16; u32 v32; u64 v64;
    assert(buf.read_u8(v8) && v8 == 0xFF);
    assert(buf.read_u16(v16) && v16 == 0x1234);
    assert(buf.read_u32(v32) && v32 == 0x12345678);
    assert(buf.read_u64(v64) && v64 == 0x123456789ABCDEF0);
    
    std::cout << "PASS\n";
}

void test_byte_buffer_float() {
    std::cout << "test_byte_buffer_float... ";
    ByteBuffer buf;
    
    buf.write_f32(3.14159f);
    buf.write_f64(2.718281828459045);
    
    buf.set_read_position(0);
    f32 f32v; f64 f64v;
    assert(buf.read_f32(f32v));
    assert(buf.read_f64(f64v));
    
    assert(std::abs(f32v - 3.14159f) < 0.0001f);
    assert(std::abs(f64v - 2.718281828459045) < 0.0001);
    
    std::cout << "PASS\n";
}

void test_byte_buffer_string() {
    std::cout << "test_byte_buffer_string... ";
    ByteBuffer buf;
    
    buf.write_string("Hello, World!");
    buf.write_string("");
    buf.write_string("Unicode: 你好世界");
    
    buf.set_read_position(0);
    std::string s1, s2, s3;
    assert(buf.read_string(s1) && s1 == "Hello, World!");
    assert(buf.read_string(s2) && s2 == "");
    assert(buf.read_string(s3) && s3 == "Unicode: 你好世界");
    
    std::cout << "PASS\n";
}

void test_byte_buffer_vector() {
    std::cout << "test_byte_buffer_vector... ";
    ByteBuffer buf;
    
    std::vector<u32> data = {1, 2, 3, 4, 5, 100, 200, 300};
    write_vector(buf, data);
    
    buf.set_read_position(0);
    std::vector<u32> out;
    assert(read_vector(buf, out));
    assert(out == data);
    
    // Empty vector
    buf.clear();
    std::vector<u32> empty;
    write_vector(buf, empty);
    buf.set_read_position(0);
    std::vector<u32> out2;
    assert(read_vector(buf, out2));
    assert(out2.empty());
    
    std::cout << "PASS\n";
}

void test_message_header() {
    std::cout << "test_message_header... ";
    MessageHeader hdr;
    hdr.magic = 0x4E45544D;
    hdr.version = 1;
    hdr.type = MsgType::EntityUpdate;
    hdr.flags = FLAG_RELIABLE | FLAG_ORDERED;
    hdr.sequence = 42;
    hdr.ack_sequence = 41;
    hdr.payload_size = 100;
    
    ByteBuffer buf;
    hdr.serialize(buf);
    assert(buf.size() == MessageHeader::SIZE);
    
    buf.set_read_position(0);
    MessageHeader hdr2;
    assert(MessageHeader::deserialize(buf, hdr2));
    assert(hdr2.magic == hdr.magic);
    assert(hdr2.version == hdr.version);
    assert(hdr2.type == hdr.type);
    assert(hdr2.flags == hdr.flags);
    assert(hdr2.sequence == hdr.sequence);
    assert(hdr2.ack_sequence == hdr.ack_sequence);
    assert(hdr2.payload_size == hdr.payload_size);
    
    std::cout << "PASS\n";
}

void test_message_serialize() {
    std::cout << "test_message_serialize... ";
    Message msg(MsgType::PlayerInput, 123);
    msg.header.flags = FLAG_RELIABLE | FLAG_ORDERED;
    msg.payload.write_u32(42);
    msg.payload.write_f32(1.5f);
    
    ByteBuffer buf;
    msg.serialize(buf);
    
    Message out;
    buf.set_read_position(0);
    assert(Message::deserialize(buf, out));
    
    assert(out.header.type == MsgType::PlayerInput);
    assert(out.header.sequence == 123);
    assert(out.header.flags == (FLAG_RELIABLE | FLAG_ORDERED));
    assert(out.payload.size() == msg.payload.size());
    
    u32 val; f32 fval;
    assert(out.payload.read_u32(val) && val == 42);
    assert(out.payload.read_f32(fval) && std::abs(fval - 1.5f) < 0.0001f);
    
    std::cout << "PASS\n";
}

void test_endianness() {
    std::cout << "test_endianness... ";
    u16 v16 = 0x1234;
    u32 v32 = 0x12345678;
    u64 v64 = 0x123456789ABCDEF0;
    
    assert(ntoh16(hton16(v16)) == v16);
    assert(ntoh32(hton32(v32)) == v32);
    assert(ntoh64(hton64(v64)) == v64);
    
    f32 f32v = 3.14159f;
    f64 f64v = 2.718281828459045;
    assert(std::abs(ntohf32(htonf32(f32v)) - f32v) < 0.0001f);
    assert(std::abs(ntohf64(htonf64(f64v)) - f64v) < 0.0001);
    
    std::cout << "PASS\n";
}

int main() {
    std::cout << "Running Serialization Tests\n";
    std::cout << "===========================\n";
    
    test_byte_buffer_basic();
    test_byte_buffer_float();
    test_byte_buffer_string();
    test_byte_buffer_vector();
    test_message_header();
    test_message_serialize();
    test_endianness();
    
    std::cout << "\nAll tests passed!\n";
    return 0;
}