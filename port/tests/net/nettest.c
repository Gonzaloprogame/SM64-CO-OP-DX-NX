// Switch test program for the game's direct-connection network module.
//
// Links the game's real src/pc/network/socket/socket.c + socket_linux.c (as patched for the
// Switch) with stubs for the rest of the game, and drives them through gNetworkSystemSocket,
// the same interface the game uses. The peer is peer.py on the PC (or emulator host):
//
//   1. host:  bind UDP 7777 (NT_SERVER), receive a packet from an unknown address, save it as
//             player 1, answer through player 1; the next packet must then be recognised as
//             player 1 (address matching), answer through the received address.
//   2. join:  NT_CLIENT to <peer ip>:7778 with a literal IPv4 address, then with a host name
//             (resolver); the first packet goes out from initialize() (mod-list request) and
//             the peer's answer must come back.
//
// Results go to sdmc:/nettest.txt (the module's own log lines included), one "PASS"/"FAIL"
// line per check and a final "RESULT" line.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>

#include "pc/network/socket/socket.h"
#include "pc/network/network.h"
#include "pc/network/network_player.h"
#include "pc/configfile.h"
#include "pc/cliopts.h"
#include "pc/djui/djui_console.h"

// libnx glue (nx_glue.c: <switch.h> clashes with the game's own integer typedefs)
unsigned long long nx_now_ms(void);
void nx_sleep_ms(unsigned ms);
bool nx_main_loop(void);
int nx_socket_init(void);
void nx_socket_exit(void);

// ------------------------------------------------------------------ game symbols (stubs)
bool configDebugPrint = false;
bool configDebugInfo = true;
bool configDebugError = true;
unsigned int configHostPort = 7777;
char configJoinIp[MAX_CONFIG_STRING] = "";
unsigned int configJoinPort = 7778;
enum NetworkType gNetworkType = NT_NONE;
struct NetworkPlayer gNetworkPlayers[MAX_PLAYERS] = { 0 };
struct NetworkPlayer* gNetworkPlayerLocal = NULL;
struct CLIOptions gCLIOpts = { 0 };
char gDjuiConsoleTmpBuffer[CONSOLE_MAX_TMP_BUFFER] = { 0 };

void djui_connect_menu_open(void) { }
void djui_console_message_create(UNUSED const char* message, UNUSED enum ConsoleMessageLevel level) { }

static const char sModListRequest[] = "modlist";

void network_send_mod_list_request(void) {
    // what the game does right after initialize() as a client: first packet to the server
    gNetworkSystemSocket.send(0, NULL, (u8*)sModListRequest, sizeof(sModListRequest));
}

static struct {
    bool got;
    u8 localIndex;
    void* addr;
    char data[64];
    unsigned char addrBytes[32];  // the module's current address, as seen during network_receive
} sRx;

void network_receive(u8 localIndex, void* addr, u8* data, u16 dataLength) {
    sRx.got = true;
    sRx.localIndex = localIndex;
    sRx.addr = addr;
    size_t n = dataLength < sizeof(sRx.data) - 1 ? dataLength : sizeof(sRx.data) - 1;
    memcpy(sRx.data, data, n);
    sRx.data[n] = '\0';
    void* dup = gNetworkSystemSocket.dup_addr(0);
    memcpy(sRx.addrBytes, dup, sizeof(struct sockaddr_in));
    free(dup);
}

static void dump_addr(const char* label, const unsigned char* b) {
    printf("     %s:", label);
    for (size_t i = 0; i < sizeof(struct sockaddr_in); i++) { printf(" %02x", b[i]); }
    printf("\n");
}

// ------------------------------------------------------------------ test helpers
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

// Pump the module until a packet arrives or the timeout expires.
static bool wait_packet(u32 timeoutMs) {
    sRx.got = false;
    unsigned long long end = nx_now_ms() + timeoutMs;
    while (nx_now_ms() < end && nx_main_loop()) {
        gNetworkSystemSocket.update();
        if (sRx.got) { return true; }
        nx_sleep_ms(10);
    }
    return false;
}

static int send_str(u8 localIndex, void* addr, const char* s) {
    return gNetworkSystemSocket.send(localIndex, addr, (u8*)s, (u16)(strlen(s) + 1));
}

// ------------------------------------------------------------------ tests
static void test_host(void) {
    printf("== host (NT_SERVER, port %u)\n", configHostPort);
    bool init = gNetworkSystemSocket.initialize(NT_SERVER, false);
    check(init, "initialize(NT_SERVER) bound UDP %u", configHostPort);
    if (!init) { return; }
    gNetworkType = NT_SERVER;

    bool got = wait_packet(60000);
    check(got, "packet from the peer received");
    if (got) {
        check(!strcmp(sRx.data, "ping1"), "payload 'ping1' (got '%s')", sRx.data);
        check(sRx.localIndex == UNKNOWN_LOCAL_INDEX, "unknown sender reported as UNKNOWN_LOCAL_INDEX (got %u)", sRx.localIndex);
        char* id = gNetworkSystemSocket.get_id_str(0);
        printf("     sender address: %s\n", id);
        check(id != NULL && id[0] != '\0' && strcmp(id, "0.0.0.0") != 0, "get_id_str gives the sender address");

        // the sender's address must survive the receive loop's final (empty) recvfrom
        void* after = gNetworkSystemSocket.dup_addr(0);
        bool same = !memcmp(after, sRx.addrBytes, sizeof(struct sockaddr_in));
        if (!same) {
            dump_addr("address during network_receive", sRx.addrBytes);
            dump_addr("address after update() returned", after);
        }
        free(after);
        check(same, "sender address unchanged after the receive loop ended");
        // what network_player_connected() does for a new client: remember its address
        gNetworkSystemSocket.save_id(1, 0);
        gNetworkPlayers[1].connected = true;
        gNetworkPlayers[1].type = NPT_CLIENT;
        check(send_str(1, NULL, "pong1") == 0, "send to player 1 (saved address)");

        got = wait_packet(10000);
        check(got, "second packet from the peer received");
        if (got) {
            check(!strcmp(sRx.data, "ping2"), "payload 'ping2' (got '%s')", sRx.data);
            check(sRx.localIndex == 1, "sender recognised as player 1 by address (got %u)", sRx.localIndex);
            check(send_str(0, sRx.addr, "pong2") == 0, "send to the received address");
        }
        got = wait_packet(10000);
        check(got && !strcmp(sRx.data, "done"), "peer confirmed both answers ('%s')", got ? sRx.data : "-");
    }
    gNetworkSystemSocket.shutdown(false);
    memset(gNetworkPlayers, 0, sizeof(gNetworkPlayers));
    gNetworkType = NT_NONE;
}

static void test_join(const char* host) {
    printf("== join (NT_CLIENT) %s:%u\n", host, configJoinPort);
    snprintf(configJoinIp, sizeof(configJoinIp), "%s", host);
    snprintf(gGetHostName, MAX_CONFIG_STRING, "%s", host);
    bool init = gNetworkSystemSocket.initialize(NT_CLIENT, false);
    check(init, "initialize(NT_CLIENT) to %s", host);
    if (!init) { return; }
    char* dest = gNetworkSystemSocket.get_id_str(0);   // before any packet: the resolved destination
    printf("     destination: %s\n", dest);
    check(strcmp(dest, "0.0.0.0") != 0, "'%s' resolved to an IPv4 address", host);

    bool got = wait_packet(10000);
    check(got, "answer to the first packet received");
    if (got) {
        check(!strcmp(sRx.data, "welcome"), "payload 'welcome' (got '%s')", sRx.data);
        char* id = gNetworkSystemSocket.get_id_str(0);
        printf("     server address: %s\n", id);
    }
    gNetworkSystemSocket.shutdown(false);
    gNetworkType = NT_NONE;
}

int main(int argc, char* argv[]) {
    (void)argc; (void)argv;
    if (!freopen("sdmc:/nettest.txt", "w", stdout)) { return 1; }
    setvbuf(stdout, NULL, _IONBF, 0);

    int rc = nx_socket_init();
    printf("socketInitializeDefault: 0x%x\n", rc);
    if (rc != 0) { return 1; }

    const char* peer = "127.0.0.1";
    const char* peerName = "localhost";
    FILE* cfg = fopen("sdmc:/nettest_peer.txt", "r");   // optional: "<ipv4> <hostname>"
    static char cfgIp[64], cfgName[64];
    if (cfg) {
        if (fscanf(cfg, "%63s %63s", cfgIp, cfgName) >= 1) { peer = cfgIp; peerName = cfgName[0] ? cfgName : cfgIp; }
        fclose(cfg);
    }

    test_host();
    test_join(peer);
    test_join(peerName);

    printf("RESULT: %s (%d failed checks)\n", sFailures ? "FAIL" : "PASS", sFailures);
    nx_socket_exit();
    return 0;
}
