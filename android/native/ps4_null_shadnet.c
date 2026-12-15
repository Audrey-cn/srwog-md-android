// Android M0 offline shadNet client.
//
// The real client needs libcurl and a TCP session to a shadNet server. M0 has no network
// backend yet; every entry point reports "unreachable / not authenticated" so the NP layer
// falls back to its offline paths instead of blocking on a connect timeout.

#include <stddef.h>
#include <stdlib.h>
#include <string.h>
#include "shadnet_client.h"

struct ShadNetClient {
    int unused;
};

ShadNetProbeResult shadnet_probe(const char *host, uint16_t port, uint32_t timeout_ms,
                                 uint32_t *server_version) {
    (void)host; (void)port; (void)timeout_ms;
    if (server_version) *server_version = 0;
    return SHADNET_PROBE_UNREACHABLE;
}

ShadNetClient *shadnet_client_create(const ShadNetCallbacks *callbacks) {
    (void)callbacks;
    return NULL;
}

void shadnet_client_destroy(ShadNetClient *c) {
    (void)c;
}

void shadnet_client_start(ShadNetClient *c, const ShadNetLogin *login) {
    (void)c; (void)login;
}

void shadnet_client_stop(ShadNetClient *c) {
    (void)c;
}

ShadNetState shadnet_client_wait_for_connection(ShadNetClient *c) {
    (void)c;
    return SHADNET_STATE_FAILURE_CONNECT;
}

ShadNetState shadnet_client_wait_for_authenticated(ShadNetClient *c) {
    (void)c;
    return SHADNET_STATE_FAILURE_AUTH;
}

bool shadnet_client_is_connected(const ShadNetClient *c) {
    (void)c;
    return false;
}

bool shadnet_client_is_authenticated(const ShadNetClient *c) {
    (void)c;
    return false;
}

ShadNetState shadnet_client_state(const ShadNetClient *c) {
    (void)c;
    return SHADNET_STATE_FAILURE_CONNECT;
}

uint64_t shadnet_client_user_id(const ShadNetClient *c) {
    (void)c;
    return 0;
}

const char *shadnet_client_npid(const ShadNetClient *c) {
    (void)c;
    return "";
}

uint32_t shadnet_client_server_protocol_version(const ShadNetClient *c) {
    (void)c;
    return 0;
}

uint32_t shadnet_client_addr_local(const ShadNetClient *c) {
    (void)c;
    return 0;
}

uint32_t shadnet_client_addr_server(const ShadNetClient *c) {
    (void)c;
    return 0;
}

bool shadnet_client_matching2_enabled(const ShadNetClient *c) {
    (void)c;
    return false;
}

bool shadnet_client_trophies_enabled(const ShadNetClient *c) {
    (void)c;
    return false;
}

bool shadnet_client_on_reader_thread(void) {
    return false;
}

size_t shadnet_client_avatar_url(ShadNetClient *c, char *out, size_t out_size) {
    (void)c;
    if (out && out_size) out[0] = '\0';
    return 0;
}

size_t shadnet_client_bearer_token(ShadNetClient *c, char *out, size_t out_size) {
    (void)c;
    if (out && out_size) out[0] = '\0';
    return 0;
}

uint32_t shadnet_client_num_friends(ShadNetClient *c) {
    (void)c;
    return 0;
}

bool shadnet_client_friend_npid(ShadNetClient *c, uint32_t index, char *out, size_t out_size) {
    (void)c; (void)index;
    if (out && out_size) out[0] = '\0';
    return false;
}

uint64_t shadnet_client_submit(ShadNetClient *c, uint16_t cmd, const uint8_t *payload, size_t len) {
    (void)c; (void)cmd; (void)payload; (void)len;
    return 0;
}

uint64_t shadnet_client_submit_proto(ShadNetClient *c, uint16_t cmd, const void *prefix, size_t prefix_len,
                                     const ShadPbMessageDesc *desc, const void *msg) {
    (void)c; (void)cmd; (void)prefix; (void)prefix_len; (void)desc; (void)msg;
    return 0;
}

uint64_t shadnet_client_add_friend(ShadNetClient *c, const char *npid) {
    (void)c; (void)npid;
    return 0;
}

uint64_t shadnet_client_remove_friend(ShadNetClient *c, const char *npid) {
    (void)c; (void)npid;
    return 0;
}

uint64_t shadnet_client_add_block(ShadNetClient *c, const char *npid) {
    (void)c; (void)npid;
    return 0;
}

uint64_t shadnet_client_remove_block(ShadNetClient *c, const char *npid) {
    (void)c; (void)npid;
    return 0;
}

uint64_t shadnet_client_set_appear_offline(ShadNetClient *c, bool enable) {
    (void)c; (void)enable;
    return 0;
}

uint64_t shadnet_client_lookup_online_id(ShadNetClient *c, const char *npid) {
    (void)c; (void)npid;
    return 0;
}

uint64_t shadnet_client_get_authorization_code(ShadNetClient *c, const char *client_id, const char *scope) {
    (void)c; (void)client_id; (void)scope;
    return 0;
}

uint64_t shadnet_client_unlock_trophy(ShadNetClient *c, const char *com_id, int32_t trophy_id,
                                      uint64_t timestamp) {
    (void)c; (void)com_id; (void)trophy_id; (void)timestamp;
    return 0;
}

uint64_t shadnet_client_sync_trophies(ShadNetClient *c, const char *com_id, const int32_t *ids,
                                      const uint64_t *timestamps, uint32_t count) {
    (void)c; (void)com_id; (void)ids; (void)timestamps; (void)count;
    return 0;
}
