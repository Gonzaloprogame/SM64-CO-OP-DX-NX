// Switch test program for CoopNet, the game's lobby + peer-to-peer online mode.
//
// Links the same libcoopnet.a / libjuice.a the game links (build/deps, Switch patches applied)
// and goes through the steps the game takes to join a lobby: TCP connection to the lobby
// server, lobby list, join, ICE (libjuice) connection to the lobby's host, data both ways,
// then an idle period during which the server connection must stay up.
//
// Peer: a CoopNet server and a CoopNet client that created a lobby, on the PC. See
// coopnet_peer.sh (it builds both from deps/coopnet). The server address is read from
// sdmc:/coopnettest_server.txt ("<host> [port] [join|host]"), default 127.0.0.1 34197 join
// (emulator). Results go to sdmc:/coopnettest.txt with the library's own error lines.
//
// "host" mode: the Switch creates the lobby, waits for the PC client to join (run
// coopnet_peer.sh with "join"), exchanges data, then leaves the way the game does when the
// host quits an online game (src/pc/network/network.c network_shutdown -> coopnet.c
// ns_coopnet_shutdown, then network_update_coopnet every frame), keeps running for a while
// and hosts a second time.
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
    bool connected, disconnected, listDone, joined, peerConnected, received, created, otherJoined;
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
static void on_created(uint64_t lobbyId, const char* game, const char* version, const char* hostName, const char* mode, uint16_t maxConns) {
    printf("     created lobby %llu: '%s' '%s' host '%s' mode '%s' max %u\n", (unsigned long long)lobbyId, game, version, hostName, mode, maxConns);
    S.created = true; S.lobbyId = lobbyId;
}
static void on_joined(uint64_t lobbyId, uint64_t userId, uint64_t ownerId, uint64_t destId) {
    (void)destId;
    printf("     joined lobby %llu: user %llu owner %llu\n", (unsigned long long)lobbyId, (unsigned long long)userId, (unsigned long long)ownerId);
    if (userId == S.userId) { S.joined = true; S.joinedLobby = lobbyId; } else { S.otherJoined = true; }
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

static void set_callbacks(void) {
    gCoopNetCallbacks.OnConnected = on_connected;
    gCoopNetCallbacks.OnDisconnected = on_disconnected;
    gCoopNetCallbacks.OnLobbyCreated = on_created;
    gCoopNetCallbacks.OnLobbyListGot = on_list_got;
    gCoopNetCallbacks.OnLobbyListFinish = on_list_finish;
    gCoopNetCallbacks.OnLobbyJoined = on_joined;
    gCoopNetCallbacks.OnReceive = on_receive;
    gCoopNetCallbacks.OnError = on_error;
    gCoopNetCallbacks.OnPeerConnected = on_peer_connected;
    gCoopNetCallbacks.OnPeerDisconnected = on_peer_disconnected;
}

// One host session; returns false if it could not get as far as a connected peer.
static bool host_session(const char* host, unsigned port, int round) {
    memset(&S, 0, sizeof(S));
    set_callbacks();
    printf("== [host %d] lobby server %s:%u\n", round, host, port);
    CoopNetRc brc = coopnet_begin(host, port, "switch-host", 0);
    check(brc == COOPNET_OK, "[host %d] coopnet_begin (rc %d)", round, (int)brc);
    if (brc != COOPNET_OK) { return false; }
    check(pump_until(&S.connected, 10000), "[host %d] server accepted the client (user id %llu)", round, (unsigned long long)S.userId);
    coopnet_lobby_create("sm64coopdx2", "beta 34", "switch-host", "Super Mario 64", 16, "", "coopnettest host");
    check(pump_until(&S.created, 10000), "[host %d] lobby created (%llu)", round, (unsigned long long)S.lobbyId);
    printf("== [host %d] waiting for the PC client to join (coopnet_peer.sh ... join)\n", round);
    check(pump_until(&S.peerConnected, 60000), "[host %d] PC client joined and the peer connection is up", round);
    if (S.peerConnected) {
        const char msg[] = "hello from switch";
        u64 end = now_ms() + 15000;
        while (!S.received && now_ms() < end && !S.disconnected) {
            coopnet_send((const uint8_t*)msg, sizeof(msg));
            pump_until(NULL, 500);
        }
        check(S.received, "[host %d] data received from the PC ('%s')", round, S.rx);
        pump_until(NULL, 3000);
    }

    // Leave like the game: network_send_leaving, then ns_coopnet_shutdown (coopnet_shutdown
    // and every callback cleared), then network_update_coopnet once per frame, which calls
    // coopnet_update() while coopnet_is_connected(): that update deletes the client.
    printf("== [host %d] leaving as the game does\n", round);
    const char bye[] = "leaving";
    coopnet_send((const uint8_t*)bye, sizeof(bye));
    coopnet_shutdown();
    memset(&gCoopNetCallbacks, 0, sizeof(gCoopNetCallbacks));
    int frames = 0, updates = 0;
    u64 end = now_ms() + 10000;
    while (now_ms() < end && appletMainLoop()) {
        if (coopnet_is_connected()) { coopnet_update(); updates++; }
        frames++;
        svcSleepThread(16 * 1000000ULL);
    }
    check(!coopnet_is_connected(), "[host %d] client gone after leaving (%d frames, %d updates while still connected)", round, frames, updates);
    return S.peerConnected;
}

int main(int argc, char* argv[]) {
    (void)argc; (void)argv;
    if (!freopen("sdmc:/coopnettest.txt", "w", stdout)) { return 1; }
    setvbuf(stdout, NULL, _IONBF, 0);
    Result rc = socketInitializeDefault();
    printf("socketInitializeDefault: 0x%x\n", rc);
    if (R_FAILED(rc)) { return 1; }

    static char host[64] = "127.0.0.1";
    static char mode[16] = "join";
    unsigned port = 34197;
    FILE* cfg = fopen("sdmc:/coopnettest_server.txt", "r");
    if (cfg) {
        if (fscanf(cfg, "%63s %u %15s", host, &port, mode) < 1) { snprintf(host, sizeof(host), "127.0.0.1"); }
        fclose(cfg);
    }

    if (strcmp(mode, "host") == 0) {
        // two sessions in a row: the player may host again after quitting
        if (host_session(host, port, 1)) { host_session(host, port, 2); }
        printf("== running 5 s more after the last session\n");
        for (int i = 0; i < 300 && appletMainLoop(); i++) {
            if (coopnet_is_connected()) { coopnet_update(); }
            svcSleepThread(16 * 1000000ULL);
        }
        printf("RESULT: %s (%d failed checks)\n", sFailures ? "FAIL" : "PASS", sFailures);
        socketExit();
        return 0;
    }

    set_callbacks();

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
