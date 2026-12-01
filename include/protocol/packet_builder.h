//
// Created by springik on 05.11.26.
//

#pragma once
#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>
#include "varint.h"
#include "../network/connection.h"
#include "../common/byte_writer.h"

// This might overflow with world chunk packets
#define PB_MAX_PAYLOAD 65536

typedef struct {
    uint8_t storage[PB_MAX_PAYLOAD];
    //TODO: rewrite with ByteWriter
    ByteWriter writer;
} PacketBuilder;

static inline void pb_init(PacketBuilder *pb, int32_t packet_id)
{
    bw_init(&pb->writer, pb->storage, sizeof(pb->storage));
    bw_write_varint(&pb->writer, packet_id);
}
void pb_send(PacketBuilder *pb, NetworkConnection* conn);

static inline void pb_write_varint(PacketBuilder* pb, int32_t value) { bw_write_varint(&pb->writer, value); }
static inline void pb_write_string(PacketBuilder* pb, const char* value) { bw_write_string(&pb->writer, value); }
static inline void pb_write_ushort(PacketBuilder* pb, uint16_t value) { bw_write_u16(&pb->writer, value); }
static inline void pb_write_bytes(PacketBuilder* pb, const uint8_t* value, size_t len) { bw_write_bytes(&pb->writer, value, len); }
static inline void pb_write_uuid(PacketBuilder* pb, const uint8_t uuid[16]) { bw_write_uuid(&pb->writer, uuid); }
static inline void pb_write_byte(PacketBuilder* pb, uint8_t value) { bw_write_u8(&pb->writer, value); }
static inline void pb_write_bool(PacketBuilder* pb, bool value) { bw_write_bool(&pb->writer, value); }
static inline void pb_write_int(PacketBuilder* pb, int32_t value) { bw_write_i32(&pb->writer, value); }
static inline void pb_write_long(PacketBuilder* pb, int64_t value) { bw_write_i64(&pb->writer, value); }
static inline void pb_write_float(PacketBuilder* pb, float value) { bw_write_f32(&pb->writer, value); }
static inline void pb_write_double(PacketBuilder* pb, double value) { bw_write_f64(&pb->writer, value); }
