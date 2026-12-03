//
// Created by springik on 05.11.26.
//

#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <arpa/inet.h>
#include <stdlib.h>
#include <sys/socket.h>
#include <poll.h>
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <netinet/tcp.h>
#include <time.h>
#include <stdbool.h>
#include <stdint.h>

#include "../../include/network/connection.h"
#include "../../include/protocol/context.h"
#include "../../include/network/tcp_server.h"
#include "../../include/protocol/state_machine.h"
#include "../../include/protocol/varint.h"

constexpr size_t MAX_CLIENTS = 32;
constexpr int64_t TICK_MS = 50; // should be 20tps exactly, but I don't trust my quick math

// Declared in play.h
extern void play_tick(ProtocolContext* ctx);

static NetworkConnection* client_create(int client_fd)
{
    NetworkConnection* net_conn = calloc(1, sizeof(NetworkConnection));
    ProtocolContext* proto_ctx = calloc(1, sizeof(ProtocolContext));

    if (!net_conn || !proto_ctx)
    {
        free(net_conn);
        free(proto_ctx);
        close(client_fd);
        return nullptr;
    }

    net_conn->socket_fd = client_fd;
    net_conn->proto_ctx = proto_ctx;

    proto_ctx->current_state = MC_STATE_HANDSHAKE;
    proto_ctx->net_conn = net_conn;
    return net_conn;
}

static void client_destroy(NetworkConnection* net_conn)
{
    printf("[NET] Destroying fd=%d (state=%d, cursor=%zu)\n", net_conn->socket_fd, net_conn->proto_ctx->current_state, net_conn->read_cursor);
    if (!net_conn) return;

    if (net_conn->socket_fd > 0)
    {
        shutdown(net_conn->socket_fd, SHUT_WR);
        close(net_conn->socket_fd);
    }

    free(net_conn->tx_buff);
    free(net_conn->proto_ctx);
    free(net_conn);
}

static bool tx_enqueue(NetworkConnection* net_conn, const uint8_t* data, size_t len)
{
    if (net_conn->tx_len + len > net_conn->tx_cap)
    {
        size_t new_cap = net_conn->tx_cap ? net_conn->tx_cap * 2 : 4096;
        while (new_cap < net_conn->tx_len + len)
        {
            new_cap *= 2;
        }

        uint8_t* grown = realloc(net_conn->tx_buff, new_cap);
        if (!grown)
        {
            net_conn->proto_ctx->current_state = MC_STATE_DISCONNECTED;
            return false;
        }

        net_conn->tx_buff = grown;
        net_conn->tx_cap = new_cap;
    }

    memcpy(net_conn->tx_buff + net_conn->tx_len, data, len);
    net_conn->tx_len += len;
    return true;
}

void handle_new_connection(int client_fd) {
    NetworkConnection *net_conn = calloc(1, sizeof(NetworkConnection));
    ProtocolContext *protoc_ctx = calloc(1, sizeof(ProtocolContext));

    net_conn->socket_fd = client_fd;
    net_conn->proto_ctx = protoc_ctx;

    protoc_ctx->current_state = MC_STATE_HANDSHAKE;
    protoc_ctx->net_conn = net_conn;
}

void network_send_data(NetworkConnection* conn, const uint8_t* data, size_t len) {
    if (!conn || conn->socket_fd <= 0 || len == 0) return;

    size_t offset = 0;
    if (conn->tx_len == 0)
    {
        ssize_t sent = send(conn->socket_fd, data, len, MSG_NOSIGNAL);
        if (sent > 0)
        {
            offset = (size_t)sent;
            if (offset == len) return; // Schnell send entire frame
        }else if (sent < 0 && errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR) // Don't block; Don't try again; Don't be interrupted
        {
            conn->proto_ctx->current_state = MC_STATE_DISCONNECTED;
            return;
        }
    }

    tx_enqueue(conn, data + offset, len - offset); // Enqueue remaining frame
}

static int64_t now_ms()
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (int64_t)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

static void client_on_writable(NetworkConnection* net_conn)
{
    if (net_conn->tx_len == 0) return;

    ssize_t sent = send(net_conn->socket_fd, net_conn->tx_buff, net_conn->tx_len, MSG_NOSIGNAL);
    if (sent > 0)
    {
        size_t n = (size_t)sent;
        if (n < net_conn->tx_len)
        {
            memmove(net_conn->tx_buff, net_conn->tx_buff + n, net_conn->tx_len - n);
        }

        net_conn->tx_len -= n;
    }else if (sent < 0 && errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR) // Don't block; Don't try again; Don't be interrupted
    {
        net_conn->proto_ctx->current_state = MC_STATE_DISCONNECTED;
    }
}

static void client_on_readable(NetworkConnection* net_conn)
{
    ProtocolContext* proto_ctx = net_conn->proto_ctx;
    size_t space_left = sizeof(net_conn->read_buffer) - net_conn->read_cursor;

    if (space_left == 0)
    {
        proto_ctx->current_state = MC_STATE_DISCONNECTED; // Single packet exceeded 4KB
        return;
    }

    ssize_t n = recv(net_conn->socket_fd, net_conn->read_buffer + net_conn->read_cursor, space_left, 0);
    if (n == 0)
    {
        proto_ctx->current_state = MC_STATE_DISCONNECTED; // Clean EOF from peer
        return;
    }
    if (n < 0)
    {
        if (errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR) // Don't block; Don't try again; Don't be interrupted
        {
            proto_ctx->current_state = MC_STATE_DISCONNECTED;
        }

        return;
    }

    net_conn->read_cursor += (size_t)n;

    // Extract all complete packets sitting in read_buff
    while (net_conn->read_cursor > 0 && proto_ctx->current_state != MC_STATE_DISCONNECTED)
    {
        VarIntResult frame_len = read_varint(net_conn->read_buffer, net_conn->read_cursor);
        if (frame_len.bytes_read == 0)
        {
            if (net_conn->read_cursor >= 5)
            {
                proto_ctx->current_state = MC_STATE_DISCONNECTED; // Length is too long
            }
            break;
        }

        if (frame_len.value <= 0)
        {
            proto_ctx->current_state = MC_STATE_DISCONNECTED;
            break;
        }

        size_t total_frame_bytes = frame_len.bytes_read + (size_t)frame_len.value;
        if (net_conn->read_cursor < total_frame_bytes) // Full packet has not arrived -> wait
            break;

        const uint8_t* frame_body = net_conn->read_buffer + frame_len.bytes_read;
        size_t body_len = (size_t)frame_len.value;

        VarIntResult packet_id = read_varint(frame_body, body_len);
        if (packet_id.bytes_read == 0)
        {
            proto_ctx->current_state = MC_STATE_DISCONNECTED;
            return;
        }

        const uint8_t* payload = frame_body + packet_id.bytes_read;
        size_t payload_len = body_len - packet_id.bytes_read;

        process_client_packet(proto_ctx, packet_id.value, payload, payload_len);

        size_t remaining = net_conn->read_cursor - total_frame_bytes;
        if (remaining > 0)
            memmove(net_conn->read_buffer, net_conn->read_buffer + total_frame_bytes, remaining);

        net_conn->read_cursor = remaining;
    }
}

static void handle_client(int client_fd) {
    // Heap allocations of structs(very cool *for me)
    NetworkConnection *net_conn = calloc(1, sizeof(NetworkConnection));
    ProtocolContext *proto_ctx = calloc(1, sizeof(ProtocolContext));

    net_conn->socket_fd = client_fd;
    net_conn->proto_ctx = proto_ctx;

    proto_ctx->current_state = MC_STATE_HANDSHAKE;
    proto_ctx->net_conn = net_conn;

    struct pollfd pfd = {
        .fd = client_fd,
        .events = POLLIN,
    };

    while (proto_ctx->current_state != MC_STATE_DISCONNECTED) {
        int ready = poll(&pfd, 1, 1000);
        printf("[NET] poll returned %d (state=%d, cursor=%zu)\n", ready, proto_ctx->current_state, net_conn->read_cursor);
        if (ready < 0)
            break;

        if (ready == 0) {
            play_tick(proto_ctx);
            continue;
        }

        size_t space_left = sizeof(net_conn->read_buffer) - net_conn->read_cursor;
        if (space_left == 0)
            break; // Single packet over 4KB buff

        ssize_t n = recv(client_fd, net_conn->read_buffer + net_conn->read_cursor, space_left, 0);
        //printf("[NET] recv returned %zd bytes\n", n);
        if (n <= 0)
            break; // Client closed socket or netwrk err

        net_conn->read_cursor += (size_t)n;

        // Extract all complete packets sitting in read buff
        while (net_conn->read_cursor > 0 && proto_ctx->current_state != MC_STATE_DISCONNECTED) {
            VarIntResult frame_len = read_varint(net_conn->read_buffer, net_conn->read_cursor);
            if (frame_len.bytes_read == 0) {
                // If VarInt failed at over 4 bytes data must be malformed
                // or the read_varint implementation is wrong oopsie
                if (net_conn->read_cursor >= 5)
                    proto_ctx->current_state = MC_STATE_DISCONNECTED;

                break; // Wait for more from recv()
            }

            if (frame_len.value <= 0) {
                proto_ctx->current_state = MC_STATE_DISCONNECTED;
                break;
            }

            size_t total_frame_bytes = frame_len.bytes_read + (size_t)frame_len.value;

            // Full packet hasn't arrived wait for next
            if (net_conn->read_cursor < total_frame_bytes)
                break;

            // Parse packet_id from frame body
            const uint8_t* frame_body = net_conn->read_buffer + frame_len.bytes_read;
            size_t body_len = (size_t)frame_len.value;

            VarIntResult packet_id = read_varint(frame_body, body_len);
            if (packet_id.bytes_read == 0) {
                proto_ctx->current_state = MC_STATE_DISCONNECTED;
                break;
            }

            const uint8_t* payload = frame_body + packet_id.bytes_read;
            size_t payload_len = body_len - packet_id.bytes_read;

            // Hand over to state machine
            process_client_packet(proto_ctx, (uint32_t)packet_id.value, payload, payload_len);

            size_t remaining = net_conn->read_cursor - total_frame_bytes;
            // Shift the remaining bytes to the front of read_buffer
            if (remaining > 0) {
                memmove(net_conn->read_buffer, net_conn->read_buffer + total_frame_bytes, remaining);
            }
            net_conn->read_cursor = remaining;
        }

        play_tick(proto_ctx);
    }

    shutdown(client_fd, SHUT_WR); // We still want to potentially receive
    close(client_fd);
    free(proto_ctx);
    free(net_conn);
}

static void set_nonblocking(int fd)
{
    int flags = fcntl(fd, F_GETFL, 0); // get file status flags
    if (flags >= 0)
    {
        fcntl(fd, F_SETFL, flags | O_NONBLOCK); // set non-blocking flag(append/add)
    }
}

void network_start_server(uint16_t port) {
    signal(SIGPIPE, SIG_IGN); // Ignore broken pipe signal

    int server_fd = socket(AF_INET, SOCK_STREAM, 0);
    if (server_fd < 0) {
        perror("socket");
        return;
    }

    int opt = 1;
    setsockopt(server_fd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));
    set_nonblocking(server_fd);

    struct sockaddr_in sock_addr = {
        .sin_family = AF_INET,
        .sin_addr.s_addr = INADDR_ANY,
        .sin_port = htons(port)
    };

    if (bind(server_fd, (struct sockaddr *)&sock_addr, sizeof(sock_addr)) < 0) {
        perror("bind");
        close(server_fd);
        return;
    }

    if (listen(server_fd, 16) < 0) {
        perror("listen");
        close(server_fd);
        return;
    }

    NetworkConnection* clients[MAX_CLIENTS] = { nullptr };
    struct pollfd fds[1 + MAX_CLIENTS];
    size_t slot_map[MAX_CLIENTS];
    int64_t next_tick = now_ms() + TICK_MS;

    while (true) {
        fds[0] = (struct pollfd){ .fd = server_fd, .events = POLLIN };
        nfds_t nfds = 1;

        for (size_t i = 0; i < MAX_CLIENTS; i++)
        {
            if (clients[i] != nullptr)
            {
                short events = POLLIN;
                if (clients[i]->tx_len > 0)
                {
                    events |= POLLOUT;
                }
                fds[nfds] = (struct pollfd){ .fd = clients[i]->socket_fd, .events = events };
                slot_map[nfds - 1] = i;
                nfds++;
            }
        }

        int64_t wait_ms = next_tick - now_ms();
        int timeout = (wait_ms > 0) ? (int)wait_ms : 0;

        int ready = poll(fds, nfds, timeout);
        if (ready < 0)
        {
            if (errno == EINTR) continue;
            perror("poll");
            break;
        }

        if (ready > 0 && (fds[0].revents & POLLIN))
        {
            while (true)
            {
                int client_fd = accept(server_fd, nullptr, nullptr);
                if (client_fd < 0) break;

                int nodelay = 1;
                setsockopt(client_fd, IPPROTO_TCP, TCP_NODELAY, &nodelay, sizeof(nodelay));
                set_nonblocking(client_fd);

                bool placed = false;
                for (size_t i = 0; i < MAX_CLIENTS; i++)
                {
                    if (clients[i] == nullptr)
                    {
                        clients[i] = client_create(client_fd);
                        printf("[NET] Accepted fd=%d into slot %zu\n", client_fd, i);
                        placed = true;
                        break;
                    }
                }
                if (!placed)
                    close(client_fd);
            }
        }

        if (ready > 0)
        {
            for (nfds_t i = 1; i < nfds; i++)
            {
                short revents = fds[i].revents;
                if (revents == 0) continue;

                size_t slot = slot_map[i - 1];
                NetworkConnection* conn = clients[slot];
                if (revents & (POLLERR | POLLHUP | POLLNVAL))
                {
                    conn->proto_ctx->current_state = MC_STATE_DISCONNECTED;
                }else
                {
                    if (revents & POLLOUT)
                        client_on_writable(conn);
                    if ((revents & POLLIN) && conn->proto_ctx->current_state != MC_STATE_DISCONNECTED)
                        client_on_readable(conn);
                }

                if (conn->proto_ctx->current_state == MC_STATE_DISCONNECTED)
                {
                    client_destroy(conn);
                    clients[slot] = nullptr;
                }
            }
        }

        // Fixed 20tps tick
        int64_t current = now_ms();
        if (current >= next_tick)
        {
            next_tick += TICK_MS;
            if (next_tick < current) next_tick = current + TICK_MS;

            for (size_t i = 0; i < MAX_CLIENTS; i++)
            {
                if (clients[i] != nullptr)
                {
                    play_tick(clients[i]->proto_ctx);
                    if (clients[i]->proto_ctx->current_state == MC_STATE_DISCONNECTED)
                    {
                        client_destroy(clients[i]);
                        clients[i] = nullptr;
                    }
                }
            }
        }
    }

    close(server_fd);
}