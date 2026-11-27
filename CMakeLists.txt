cmake_minimum_required(VERSION 4.3)
project(ccraft C)

set(CMAKE_C_STANDARD 23)
set(CMAKE_C_STANDARD_REQUIRED ON)

add_executable(ccraft src/main.c src/network/tcp_server.c
        src/protocol/state_machine.c
        src/protocol/handshake.c
        src/protocol/login.c
        src/game/player.c
        include/protocol/state_machine.h
        include/protocol/context.h
        include/network/connection.h
        include/protocol/varint.h
        src/protocol/varint.c
        src/protocol/status.c
        include/protocol/packet_builder.h
        src/protocol/packet_builder.c
        src/protocol/configuration.c
        src/protocol/play.c
        include/protocol/states.h
        include/network/tcp_server.h
        include/world/chunk_builder.h
        src/world/chunk_builder.c
        include/common/byte_writer.h
        src/common/byte_writer.c)
