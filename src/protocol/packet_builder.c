//
// Created by springik on 05.11.26.
//

#include <string.h>
#include "../../include/protocol/packet_builder.h"

#include <stdio.h>

void pb_send(PacketBuilder* pb, NetworkConnection* conn) {
    if (!bw_ok(&pb->writer)) {
        fprintf(stderr, "[PacketBuilder] ERROR: Packet overflowed MAX_PACKET_SIZE (%d bytes)!\n", PB_MAX_PAYLOAD);
        return;
    }

    uint8_t header_buff[5];
    ByteWriter header;
    bw_init(&header, header_buff, sizeof(header_buff));
    bw_write_varint(&header, (int32_t)pb->writer.len);

    network_send_data(conn, header.buff, header.len);
    network_send_data(conn, pb->writer.buff, pb->writer.len);
}