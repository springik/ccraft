//
// Created by springik on 26.11.26.
//

/*
 * This pretty much exists to cleanly & efficiently decouple the in-mem representations and wire serialization.
 * Directly saving int64s would not only potentially bump up the bpe -> realloc array & bit shift 4096 block every edit
 * So we *should* achieve O(1) reads & writes without shifts.
 * World turtle help me if not.
 * Also this is when I realized I should have been documenting structs and funcs before.
*/

#include <string.h>
#include "../../include/world/chunk_builder.h"
#include "../../include/common/byte_writer.h"



static uint8_t calc_indirect_bpe(size_t palette_len)
{
    uint8_t bpe = 4; // Minimum for block states
    while ((1ULL << bpe) < palette_len)
    {
        bpe++;
    }
    return bpe;
}

/**
 * @brief Serializes the section of 16x16x16 blocks
 *
 * 1. Scans the blocks
 *  1.1. Gets the non-air block count
 *  1.2. Builds the palette(Unique block states added to palette)
 *  1.3. Checks the direct-mode threshold(>256 unique block types -> ran out of index -> stops tracking -> sets use_direct=true)
 * 2. Palette container encoding
 *  2.1. Every block's identical -> single global block state(bpe=0)
 *  2.2. Indirect palette(2<= palette_len <= 256); Normal terrain
 *      2.2.1. Choose bits per entry(bpe)(min=4b <- The protocol forbids bpe=1 or 2 or 3)
 *      2.2.2. Pack into longs(uint64)
 *      2.2.3. Write longs
 * 3. Direct palette(palette_len>256)
 *  3.1. Hardcode bpe to 15
 *  3.2. Writes bpe=15;num_longs=1024 and the 1024 longs omitting the palette len and array completely
 *
 * @param w RawWriter instance
 * @param blocks 16x16x16 cube structure ordered in YZX
 * @param biome_id Minecraft biome identifier
 */
static void serialize_section(ByteWriter* w, const uint16_t blocks[CB_SECTION_BLOCKS], uint8_t biome_id)
{
    uint16_t palette[256];
    size_t palette_len = 0;
    int16_t non_air_count = 0;
    bool use_direct = false;

    // Count non-air blocks and build section palette
    for (size_t i = 0; i < CB_SECTION_BLOCKS; i++)
    {
        uint16_t state = blocks[i];
        if (state != BLOCK_AIR)
            non_air_count++;

        if (use_direct) continue;

        bool found = false;
        for (size_t p = 0; p < palette_len; p++)
        {
            if (palette[p] == state)
            {
                found = true;
                break;
            }
        }
        if (!found)
        {
            if (palette_len < 256)
            {
                palette[palette_len++] = state;
            } else
            {
                use_direct = true;
            }
        }
    }

    bw_write_i16(w, non_air_count);

    // Write block states paletted container
    if (palette_len == 1)
    {
        //Single valued palette(bpe=0)
        bw_write_u8(w, 0);
        bw_write_varint(w, (int32_t)palette[0]);
        bw_write_varint(w, 0);//Data array length = 0
    } else if (!use_direct)
    {
        // Indirect palette (bpe = 4..8)
        uint8_t bpe = calc_indirect_bpe(palette_len);
        size_t entries_per_long = 64 / bpe;
        size_t num_longs = (CB_SECTION_BLOCKS + entries_per_long - 1) / entries_per_long;
        uint64_t longs[512] = { 0 };
        uint64_t mask = (1ULL << bpe) - 1ULL;

        for (size_t i = 0; i < CB_SECTION_BLOCKS; i++)
        {
            uint16_t state = blocks[i];
            uint8_t pal_idx = 0;

            for (size_t p = 0; p < palette_len; p++)
            {
                if (palette[p] == state)
                {
                    pal_idx = (uint8_t)p;
                    break;
                }
            }
            size_t long_idx = i / entries_per_long;
            uint32_t bit_offset = (uint32_t)((i % entries_per_long) * bpe);
            longs[long_idx] |= ((uint64_t)pal_idx & mask) << bit_offset;
        }

        bw_write_u8(w, bpe);
        bw_write_varint(w, (int32_t)palette_len);
        for (size_t p = 0; p < palette_len; p++)
        {
            bw_write_varint(w, (int32_t)palette[p]);
        }
        bw_write_varint(w, (int32_t)num_longs);
        for (size_t l = 0; l < num_longs; l++)
        {
            bw_write_i64(w, (int64_t)longs[l]);
        }
    } else
    {
        //Direct palette fallback (>256 unique states in 1 section bpe = 15
        constexpr uint8_t bpe = 15;
        constexpr size_t entries_per_long = 4;
        constexpr size_t num_longs = 1024;
        uint64_t longs[1024] = { 0 };

        for (size_t i = 0; i < CB_SECTION_BLOCKS; i++)
        {
            size_t long_idx = i / entries_per_long;
            uint32_t bit_offset = (uint32_t)((i % entries_per_long) * bpe);
            longs[long_idx] |= ((uint64_t)blocks[i] & 0x7FFFULL) << bit_offset;
        }

        bw_write_u8(w, bpe);
        bw_write_varint(w, (int32_t)num_longs);
        for (size_t l = 0; l < num_longs; l++)
            bw_write_i64(w, (int64_t)longs[l]);


    }

    bw_write_u8(w, 0);
    bw_write_varint(w, (int32_t)biome_id);
    bw_write_varint(w, 0);
}

void cb_init(ChunkBuilder* cb, int32_t chunk_x, int32_t chunk_z)
{
    memset(cb, 0, sizeof(*cb));
    cb->chunk_x = chunk_x;
    cb->chunk_z = chunk_z;
}

void cb_set_block(ChunkBuilder* cb, int32_t x, int32_t y, int32_t z, uint16_t block_state)
{
    if (x < 0 || x >= 16 || z < 0 || z >= 16 || y < CB_MIN_Y || y > CB_MAX_Y)
        return;

    int32_t shifted_y = y - CB_MIN_Y;
    size_t sec_idx = (size_t)(shifted_y >> 4);
    size_t local_y = (size_t)(shifted_y & 0x0F);
    size_t block_idx = (local_y << 8) | ((size_t)z << 4) | (size_t)x;

    cb->blocks[sec_idx][block_idx] = block_state;
}

void cb_fill_layers(ChunkBuilder* cb, int32_t min_y, int32_t max_y, uint16_t block_state)
{
    if (min_y < CB_MIN_Y) min_y = CB_MIN_Y;
    if (max_y > CB_MAX_Y) max_y = CB_MAX_Y;

    for (int32_t y = min_y; y <= max_y; y++)
    {
        for (int32_t z = 0; z < 16; z++)
        {
            for (int32_t x = 0; x < 16; x++)
            {
                cb_set_block(cb, x, y, z, block_state);
            }
        }
    }
}

size_t cb_serialize_sections(const ChunkBuilder* cb, uint8_t* dst, size_t dst_cap)
{
    ByteWriter bw;
    bw_init(&bw, dst, dst_cap);

    for (size_t s = 0; s < CB_NUM_SECTIONS; s++)
        serialize_section(&bw, cb->blocks[s], cb->biomes[s]);

    return bw_ok(&bw) ? bw.len : 0;
}

bool cb_write_packet(const ChunkBuilder* cb, PacketBuilder* pb)
{
    uint8_t section_buff[65536]; // Accomodates ~30 indirect bpe=45 sections or ~15 bpe=8 sections
    size_t sec_len = cb_serialize_sections(cb, section_buff, sizeof(section_buff));
    if (sec_len == 0)
        return false;

    pb_write_int(pb, cb->chunk_x);
    pb_write_int(pb, cb->chunk_z);

    // Heightmaps: empty nbt root tag compound 0x0A + TAG_End (0x00)
    const uint8_t empty_nbt[] = { 0x0A, 0x00 };
    pb_write_bytes(pb, empty_nbt, sizeof(empty_nbt));

    // Serialized chunk sections
    pb_write_varint(pb, (int32_t)sec_len);
    pb_write_bytes(pb, section_buff, sec_len);

    // Block entities count = 0
    pb_write_varint(pb, 0);

    // Ligth data (empty masks/arrays)
    pb_write_varint(pb, 0); // Sky light mask
    pb_write_varint(pb, 0); // block light mask
    pb_write_varint(pb, 0); // empty sky light mask
    pb_write_varint(pb, 0); //empty block light mask
    pb_write_varint(pb, 0);//sky light array coubnt
    pb_write_varint(pb, 0);//block light array count

    return true;
}