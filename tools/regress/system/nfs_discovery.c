/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 LibreELEC Hades
 *
 * One portmapper request can bring back several answers. Keep the real
 * dispatcher, decoder, callbacks and teardown. Only the transport is local.
 */
#include "config.h"
#include <arpa/inet.h>
#include <errno.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>
#include "libnfs-zdr.h"
#include "libnfs.h"
#include "libnfs-raw.h"
#include "libnfs-private.h"
#include "libnfs-raw-portmap.h"

#define CHECK(expr) do { if (!(expr)) { \
    fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #expr); exit(1); \
} } while (0)

static int local_fd;
static int interrupted;

ssize_t __wrap_sendto(int fd, const void *data, size_t size, int flags,
                      const struct sockaddr *addr, socklen_t len)
{
    (void)addr;
    (void)len;
    CHECK(fd == local_fd);
    return send(fd, data, size, flags);
}

ssize_t __real_recvmsg(int, struct msghdr *, int);
ssize_t __wrap_recvmsg(int fd, struct msghdr *msg, int flags)
{
    CHECK(fd == local_fd);
    if (interrupted) {
        interrupted = 0;
        msg->msg_controllen = 0;
        errno = EINTR;
        return -1;
    }
    return __real_recvmsg(fd, msg, flags);
}

struct replies {
    struct rpc_pdu *request;
    unsigned int received, canceled;
};

static void answer(struct rpc_context *rpc, int status, void *data, void *opaque)
{
    struct replies *result = opaque;
    if (status == RPC_STATUS_CANCEL) {
        ++result->canceled;
        return;
    }
    CHECK(status == RPC_STATUS_SUCCESS);
    CHECK(rpc_get_pdu(rpc) == result->request);
    const pmap2_call_result *reply = data;
    CHECK(reply && reply->port == 3000 + result->received);
    ++result->received;
}

static void scenario(int broadcast, unsigned int answers)
{
    int pair[2];
    CHECK(!socketpair(AF_UNIX, SOCK_DGRAM | SOCK_NONBLOCK, 0, pair));
    struct rpc_context *rpc = rpc_init_udp_context();
    CHECK(rpc && rpc->fd == -1);
    local_fd = rpc->fd = pair[0];
    rpc->is_connected = 1;
    rpc->is_broadcast = broadcast;
    struct replies state = {0};
    state.request = rpc_pmap2_callit_task(rpc, 100005, 2, 0, NULL, 0, answer, &state);
    CHECK(state.request && rpc->waitpdu_len == 1);
    unsigned char sent[4096];
    CHECK(recv(pair[1], sent, sizeof(sent), 0) >= 4);

    /* Successful CALLIT result, an accepted reply with an empty result body. */
    uint32_t packet[8] = {0, htonl(1), 0, 0, 0, 0, 0, 0};
    packet[0] = htonl(state.request->xid);
    for (unsigned int i = 0; i < answers; ++i) {
        packet[6] = htonl(3000 + i);
        CHECK(send(pair[1], packet, sizeof(packet), 0) == (ssize_t)sizeof(packet));
        interrupted = 1;
        CHECK(!rpc_service(rpc, POLLIN) && !interrupted);
        CHECK(state.received == i && !state.canceled);
        CHECK(!rpc_service(rpc, POLLIN));
        CHECK(state.received == i + 1 && !state.canceled);
        CHECK(rpc->waitpdu_len == (unsigned int)broadcast);
        if (rpc->pdu) {
            fprintf(stderr, "FAIL: request still current after %s reply\n",
                    broadcast ? "broadcast" : "unicast");
            /* Stop before teardown when checking an older library. */
            _Exit(12);
        }
    }
    if (!broadcast && answers) {
        CHECK(send(pair[1], packet, sizeof(packet), 0) == (ssize_t)sizeof(packet));
        CHECK(!rpc_service(rpc, POLLIN));
        CHECK(!rpc->pdu && rpc->waitpdu_len == 0);
    }
    rpc_destroy_context(rpc);
    CHECK(state.received == answers);
    CHECK(state.canceled == (unsigned int)(broadcast || !answers));
    CHECK(!close(pair[1]));
    printf("ok %s, %u answers, %u cancellations\n",
           broadcast ? "broadcast" : "unicast", state.received, state.canceled);
}

int main(int argc, char **argv)
{
    if (argc == 2 && !strcmp(argv[1], "unicast")) {
        scenario(0, 1);
        return 0;
    }
    CHECK(argc == 1);
    scenario(1, 0);
    scenario(1, 1);
    scenario(1, 3);
    scenario(0, 0);
    scenario(0, 1);
    puts("PASS: 5 local NFS discovery cases");
    return 0;
}
