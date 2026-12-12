// Switch test program for CoopNet, the game's lobby + peer-to-peer online mode.
//
// Links the same libcoopnet.a / libjuice.a the game links (build/deps, Switch patches applied)
// and goes through the steps the game takes to join a lobby: TCP connection to the lobby
// server, lobby list, join, ICE (libjuice) connection to the lobby's host, data both ways,
// then an idle period during which the server connection must stay up.
//
// Peer: a CoopNet server and a CoopNet client that created a lobby, on the PC. See
// coopnet_peer.sh (it builds both from deps/coopnet). The server address is read from
// sdmc:/coopnettest_server.txt ("<host> [port]"), default 127.0.0.1 34197 (emulator).
// Results go to sdmc:/coopnettest.txt with the library's own error lines.
#include <switch.h>
#include <stdio.h>
#include <string.h>
#include <stdarg.h>
#include "libcoopnet.h"

static int sFailures = 0;

static void check(bool ok, const char* fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    printf("%s: ", ok ? "PASS" : "FAIL");
    vprintf(fmt, ap);
    printf("\n");
    va_end(ap);
    if (!ok) { sFailures++; }
}

static u64 now_ms(void) { return armTicksToNs(armGetSystemTick()) / 1000000ULL; }

static struct {
    bool connected, disconnected, listDone, joined, peerConnected, received;
    uint64_t userId, lobbyId, joinedLobby, ownerId, peerId;
    int lobbies, errors;
    enum MPacketErrorNumber lastError;
    char rx[128];
} S;

static void on_connected(uint64_t userId) { S.connected = true; S.userId = userId; }
static void on_disconnected(bool intentional) { S.disconnected = true; printf("     disconnected (intentional %d)\n", intentional); }
static void on_list_got(uint64_t lobbyId, uint64_t ownerId, uint16_t conns, uint16_t maxConns, const char* game,
                        const char* version, const char* hostName, const char* mode, const char* desc) {
    (void)desc;
    printf("     lobby %llu: '%s' '%s' host '%s' mode '%s' %u/%u\n", (unsigned long long)lobbyId, game, version, hostName, mode, conns, maxConns);
    if (S.lobbies++ == 0) { S.lobbyId = lobbyId; S.ownerId = ownerId; }
}
static void on_list_finish(void) { S.listDone = true; }
static void on_joined(uint64_t lobbyId, uint64_t userId, uint64_t ownerId, uint64_t destId) {
    (void)destId;
    printf("     joined lobby %llu: user %llu owner %llu\n", (unsigned long long)lobbyId, (unsigned long long)userId, (unsigned long long)ownerId);
    if (userId == S.userId) { S.joined = true; S.joinedLobby = lobbyId; }
}
static void on_receive(uint64_t from, const uint8_t* data, uint64_t size) {
    size_t n = size < sizeof(S.rx) - 1 ? (size_t)size : sizeof(S.rx) - 1;
    memcpy(S.rx, data, n);
    S.rx[n] = '\0';
    printf("     received from %llu: '%s'\n", (unsigned long long)from, S.rx);
    S.received = true;
}
static void on_error(enum MPacketErrorNumber err, uint64_t tag) {
    printf("     coopnet error %d (tag %llu)\n", (int)err, (unsigned long long)tag);
    S.errors++;
    S.lastError = err;
}
static void on_peer_connected(uint64_t peerId) { S.peerConnected = true; S.peerId = peerId; printf("     peer %llu connected\n", (unsigned long long)peerId); }
static void on_peer_disconnected(uint64_t peerId) { printf("     peer %llu disconnected\n", (unsigned long long)peerId); }

// Pump the library (the game calls coopnet_update() once per frame) until cond or timeout.
static bool pump_until(const bool* cond, u32 timeoutMs) {
    u64 end = now_ms() + timeoutMs;
    while (now_ms() < end && appletMainLoop()) {
        coopnet_update();
        if (cond && *cond) { return true; }
        if (S.disconnected) { return false; }
        svcSleepThread(16 * 1000000ULL);
    }
    return cond ? *cond : !S.disconnected;
}

int main(int argc, char* argv[]) {
    (void)argc; (void)argv;
    if (!freopen("sdmc:/coopnettest.txt", "w", stdout)) { return 1; }
    setvbuf(stdout, NULL, _IONBF, 0);
    Result rc = socketInitializeDefault();
    printf("socketInitializeDefault: 0x%x\n", rc);
    if (R_FAILED(rc)) { return 1; }

    static char host[64] = "127.0.0.1";
    unsigned port = 34197;
    FILE* cfg = fopen("sdmc:/coopnettest_server.txt", "r");
    if (cfg) { if (fscanf(cfg, "%63s %u", host, &port) < 1) { snprintf(host, sizeof(host), "127.0.0.1"); } fclose(cfg); }

    gCoopNetCallbacks.OnConnected = on_connected;
    gCoopNetCallbacks.OnDisconnected = on_disconnected;
    gCoopNetCallbacks.OnLobbyListGot = on_list_got;
    gCoopNetCallbacks.OnLobbyListFinish = on_list_finish;
    gCoopNetCallbacks.OnLobbyJoined = on_joined;
    gCoopNetCallbacks.OnReceive = on_receive;
    gCoopNetCallbacks.OnError = on_error;
    gCoopNetCallbacks.OnPeerConnected = on_peer_connected;
    gCoopNetCallbacks.OnPeerDisconnected = on_peer_disconnected;

    printf("== lobby server %s:%u\n", host, port);
    CoopNetRc brc = coopnet_begin(host, port, "switch-test", 0);
    check(brc == COOPNET_OK, "coopnet_begin: TCP connection to the lobby server (rc %d)", (int)brc);
    if (brc != COOPNET_OK) { goto done; }
    check(pump_until(&S.connected, 10000), "server accepted the client (user id %llu)", (unsigned long long)S.userId);

    printf("== lobby list\n");
    coopnet_lobby_list_get("sm64coopdx2", "");
    check(pump_until(&S.listDone, 10000), "lobby list received");
    check(S.lobbies > 0, "at least one lobby listed (%d)", S.lobbies);
    if (S.lobbies == 0) { goto done; }

    printf("== join lobby %llu\n", (unsigned long long)S.lobbyId);
    coopnet_lobby_join(S.lobbyId, "");
    check(pump_until(&S.joined, 10000), "lobby joined");
    if (!S.joined) { goto done; }

    printf("== peer-to-peer (libjuice ICE) with the lobby host\n");
    check(pump_until(&S.peerConnected, 30000), "peer connection established");
    if (S.peerConnected) {
        const char msg[] = "hello from switch";
        u64 end = now_ms() + 15000;
        while (!S.received && now_ms() < end && !S.disconnected) {
            coopnet_send((const uint8_t*)msg, sizeof(msg));
            pump_until(NULL, 500);
        }
        check(S.received, "data received from the PC over the peer connection ('%s')", S.rx);
    }

    printf("== idle 20 s: the lobby-server connection must stay up\n");
    pump_until(NULL, 20000);
    check(!S.disconnected && coopnet_is_connected(), "still connected to the lobby server");
    check(S.errors == 0, "no CoopNet errors (%d, last %d)", S.errors, (int)S.lastError);

done:
    // as the game does when it exits: shutdown, then one update frees the client and stops
    // libjuice's thread (see src/pc/pc_main.c, game_deinit)
    coopnet_shutdown();
    coopnet_update();
    printf("RESULT: %s (%d failed checks)\n", sFailures ? "FAIL" : "PASS", sFailures);
    socketExit();
    return 0;
}
