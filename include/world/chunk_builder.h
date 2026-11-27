//
// Created by springik on 26.11.26.
//

#pragma once

#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>
#include "../protocol/packet_builder.h"

constexpr int32_t CB_MIN_Y = -64;
constexpr int32_t CB_MAX_Y = 319;
constexpr size_t CB_NUM_SECTIONS = 24;
constexpr size_t CB_SECTION_BLOCKS = 4096; // 16^3

// Global block state IDs
enum
{
    BLOCK_AIR = 0,
    BLOCK_STONE = 1,
    BLOCK_GRASS_BLOCK = 9,
    BLOCK_DIRT = 10,
};

typedef struct
{
    int32_t chunk_x;
    int32_t chunk_z;
    uint16_t blocks[CB_NUM_SECTIONS][CB_SECTION_BLOCKS];
    uint8_t biomes[CB_NUM_SECTIONS]; //Uniform biome ID per section (0=default)
} ChunkBuilder;

void cb_init(ChunkBuilder* cb, int32_t chunk_x, int32_t chunk_z);
void cb_set_block(ChunkBuilder* cb, int32_t x, int32_t y, int32_t z, uint16_t block_state);
void cb_fill_layers(ChunkBuilder* cb, int32_t min_y, int32_t max_y, uint16_t block_state);
size_t cb_serialize_sections(const ChunkBuilder* cb, uint8_t* dst, size_t dst_cap);
bool cb_write_packet(const ChunkBuilder* cb, PacketBuilder* pb);