//
// Created by springik on 27.11.26.
//

#pragma once

#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>

typedef struct
{
    uint8_t* buff;
    size_t cap;
    size_t len;
    bool overflow;
} ByteWriter;

void bw_init(ByteWriter* bw, uint8_t* buff, size_t cap);

static inline bool bw_ok(const ByteWriter* bw)
{
    return !bw->overflow;
}

void bw_write_u8(ByteWriter* bw, uint8_t v);
void bw_write_i8(ByteWriter* bw, int8_t v);
void bw_write_bool(ByteWriter* bw, bool v);
void bw_write_i16(ByteWriter* bw, int16_t v);
void bw_write_u16(ByteWriter* bw, uint16_t v);
void bw_write_i32(ByteWriter* bw, int32_t v);
void bw_write_i64(ByteWriter* bw, int64_t v);
void bw_write_f32(ByteWriter* bw, float v);
void bw_write_f64(ByteWriter* bw, double v);
void bw_write_varint(ByteWriter* bw, int32_t v);
void bw_write_bytes(ByteWriter* bw, const uint8_t* buff, size_t len);
void bw_write_string(ByteWriter* bw, const char* str);
void bw_write_uuid(ByteWriter* bw, const uint8_t uuid[16]);