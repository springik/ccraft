//
// Created by springik on 27.11.26.
//

#include <string.h>
#include "../../include/common/byte_writer.h"

void bw_init(ByteWriter* bw, uint8_t* buff, size_t cap)
{
    bw->buff = buff;
    bw->cap = cap;
    bw->len = 0;
    bw->overflow = (buff == nullptr && cap > 0);
}

static bool bw_reserve(ByteWriter* bw, size_t needed)
{
    if (bw->overflow || needed > bw->cap - bw->len)
    {
        bw->overflow = true;
        return false;
    }

    return true;
}

void bw_write_u8(ByteWriter* bw, uint8_t v)
{
    if (!bw_reserve(bw, 1)) return;

    bw->buff[bw->len++] = v;
}

void bw_write_i8(ByteWriter* bw, int8_t v)
{
    bw_write_u8(bw, (uint8_t)v);
}

void bw_write_bool(ByteWriter* bw, bool v)
{
    bw_write_u8(bw, v ? 0x01 : 0x00);
}

void bw_write_u16(ByteWriter* bw, uint16_t v)
{
    if (!bw_reserve(bw, 2)) return;

    bw->buff[bw->len++] = (uint8_t)((v >> 8) & 0xFF);
    bw->buff[bw->len++] = (uint8_t)(v & 0xFF);
}

void bw_write_i16(ByteWriter* bw, int16_t v)
{
    bw_write_u16(bw, (uint16_t)v);
}

void bw_write_i32(ByteWriter* bw, int32_t v)
{
    if (!bw_reserve(bw, 4)) return;

    uint32_t u = (uint32_t)v;
    bw->buff[bw->len++] = (uint8_t)((u >> 24) & 0xFF);
    bw->buff[bw->len++] = (uint8_t)((u >> 16) & 0xFF);
    bw->buff[bw->len++] = (uint8_t)((u >> 8) & 0xFF);
    bw->buff[bw->len++] = (uint8_t)(u & 0xFF);
}

void bw_write_i64(ByteWriter* bw, int64_t v)
{
    if (!bw_reserve(bw, 8)) return;

    uint64_t u = (uint64_t)v;
    for (int i = 56; i >= 0; i-=8)
    {
        bw->buff[bw->len++] = (uint8_t)((u >> i) & 0xFF);
    }
}

void bw_write_f32(ByteWriter* bw, float v)
{
    uint32_t bits;
    memcpy(&bits, &v, sizeof(bits));
    bw_write_i32(bw, (int32_t)bits);
}

void bw_write_f64(ByteWriter* bw, double v)
{
    uint64_t bits;
    memcpy(&bits, &v, sizeof(bits));
    bw_write_i64(bw, (int64_t)bits);
}

void bw_write_varint(ByteWriter* bw, int32_t v)
{
    uint32_t u = (uint32_t)v;
    while (u >= 0x80)
    {
        bw_write_u8(bw, (uint8_t)((u & 0x7F) | 0x80));
        u >>= 7;
    }

    bw_write_u8(bw, (uint8_t)u);
}

void bw_write_bytes(ByteWriter* bw, const uint8_t* buff, size_t len)
{
    if (len == 0) return;
    if (buff == nullptr || !bw_reserve(bw, len))
    {
        bw->overflow = true;
        return;
    }

    memcpy(bw->buff + bw->len, buff, len);
    bw->len += len;
}

void bw_write_string(ByteWriter* bw, const char* str)
{
    if (str == nullptr)
    {
        bw_write_varint(bw, 0);
        return;
    }

    size_t str_len = strlen(str);
    bw_write_varint(bw, (int32_t)str_len);
    bw_write_bytes(bw, (uint8_t*)str, str_len);
}

void bw_write_uuid(ByteWriter* bw, const uint8_t uuid[16])
{
    if (uuid == nullptr)
    {
        bw->overflow = true;
        return;
    }

    bw_write_bytes(bw, uuid, 16);
}