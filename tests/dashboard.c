/* Host-only tests. No PS5 runtime, game access or listening sockets. */
#include <assert.h>
#include <sys/stat.h>
#include <sys/socket.h>
#include <string.h>
static const char *input;
static char response[16384];
static size_t used;

/* Deliberately split every request and response into short transfers. */
static ssize_t test_recv(int fd, void *buf, size_t len, int flags) {
    (void)fd;
    (void)flags;
    if (len > 3) len = 3;
    if (len > strlen(input)) len = strlen(input);
    memcpy(buf, input, len);
    input += len;
    return (ssize_t)len;
}

static ssize_t test_send(int fd, const void *buf, size_t len, int flags) {
    (void)fd;
    (void)flags;
    if (len > 7) len = 7;
    assert(used + len < sizeof response);
    memcpy(response + used, buf, len);
    used += len;
    response[used] = 0;
    return (ssize_t)len;
}

#define send test_send
#define recv test_recv
#include "common/webui.c"

void lg(const char *fmt, ...) { (void)fmt; }
static void run(pid_t pid, uint64_t base, uint64_t cr3) {
    (void)pid; (void)base; (void)cr3;
}
static int ready(void) { return 1; }
const struct game_core core_stray_01002000 = {.ready = ready, .run = run};
const struct game_core core_sb_01014001 = {.ready = ready, .run = run};
const struct game_core core_cp77_02310100 = {.ready = ready, .run = run};
/* No renderer here: stands in for a title that cannot be enabled. */
const struct game_core core_fc27_01000004 = {.version = "01.000.004", .ready = ready};
const struct game_core core_01003001 = {.ready = ready, .run = run};
const struct game_core core_01002001 = {.ready = ready, .run = run};

static void request(const char *line, const char *expected) {
    input = line;
    used = 0;
    handle_request(-1);
    assert(expected ? strstr(response, expected) != NULL : used == 0);
}

static void settings(const char *data, int valid, int enabled) {
    FILE *f = fopen("stray.txt", "w");
    assert(f && fputs(data, f) >= 0 && !fclose(f));
    struct upscaler_game_cfg cfg;
    assert(upscaler_cfg_load("stray", &cfg) == valid);
    assert(cfg.enabled == enabled);
}

int main(void) {
    char dir[] = "/tmp/openqssr-tests-XXXXXX";
    assert(mkdtemp(dir) && !chdir(dir));
    struct upscaler_game_cfg cfg;
    assert(!upscaler_cfg_load("stray", &cfg) && !cfg.enabled);
    assert(upscaler_cfg_ensure("stray") == 1);
    assert(upscaler_cfg_load("stray", &cfg) && !cfg.enabled && !strcmp(cfg.backend, "Auto"));
    /* Ensure must never overwrite an existing file. */
    assert(upscaler_cfg_ensure("stray") == 0);
    assert(!unlink("stray.txt"));
    settings("", 0, 0);
    settings("Backend=Auto\n", 0, 0);
    settings("QSSR=Off\n", 1, 0);
    settings(" Enabled = false # disabled\r\n", 1, 0);
    settings("QSSR=On\nEnabled=Off\n", 0, 0);
    settings("QSSR=On\nSharpness=99999999999999999", 0, 0);
    settings("QSSR=On\nBackend=PSSR", 1, 1);
    settings("QSSR=On\nScreenPercentage=49", 0, 0);
    settings(" Enabled = TRUE\r\nScreenPercentage=67", 1, 1);
    assert(title_matches_id(&title_fc27, "PPSA34015"));
    assert(!title_is_ready(&title_fc27));
    assert(!strcmp(title_fc27.cores[0]->version, "01.000.004"));
    FILE *fc = fopen("fc27.txt", "w");
    assert(fc && fputs("QSSR=On\n", fc) >= 0 && !fclose(fc));
    request("GET /api/status HTTP/1.1\r\n", "\"slug\":\"fc27\",\"name\":\"EA SPORTS FC 27\",\"ready\":0,\"caps\":1,\"cfg\":{\"enabled\":0");
    request("POST /api/set?game=fc27&enabled=1 HTTP/1.1\r\n", "409 Conflict");
    assert(!unlink("fc27.txt"));
    request("GET /api/set?game=stray&enabled=0 HTTP/1.1\r\n", "404 Not Found");
    request("POST /api/set?game=stray&enabled=0", NULL);
    request("POST /api/set?game=stray&enabled=2 HTTP/1.1\r\n", "400 Bad Request");
    request("POST /api/set?game=stray&sharpness=9a HTTP/1.1\r\n", "400 Bad Request");
    assert(!upscaler_cfg_generation());
    assert(!mkdir("stray.txt.tmp", 0700));
    request("POST /api/set?game=stray&enabled=0 HTTP/1.1\r\n", "500 Internal");
    assert(!upscaler_cfg_generation() && upscaler_cfg_load("stray", &cfg) && cfg.enabled);
    assert(!rmdir("stray.txt.tmp"));
    request("POST /api/set?game=stray&enabled=0 HTTP/1.1\r\n", "200 OK");
    assert(upscaler_cfg_load("stray", &cfg) && !cfg.enabled && cfg.screen_pct == 67);
    request("POST /api/set?game=gta6&enabled=1&sharpness=25&screen_pct=67 HTTP/1.1\r\n", "200 OK");
    assert(upscaler_cfg_load("gta6", &cfg) && cfg.enabled && cfg.sharpness == 25 && cfg.screen_pct == 67);
    request("POST /api/set?game=gta6&backend=PSSR HTTP/1.1\r\n", "400 Bad Request");
    request("POST /api/set?game=stray&backend=PSSR&enabled=1 HTTP/1.1\r\n", "200 OK");
    assert(upscaler_cfg_load("stray", &cfg) && cfg.enabled && !strcmp(cfg.backend, "PSSR"));
    strcpy(g_live.phase, "ARMED");
    upscaler_live_publish();
    request("GET /api/status HTTP/1.1\r\n", "\"phase\":\"ARMED\"");
    upscaler_live_clear();
    assert(upscaler_cfg_generation() == 3 && !upscaler_live_snapshot().phase[0]);
    assert(!unlink("stray.txt") && !unlink("gta6.txt") && !chdir("/") && !rmdir(dir));
    puts("Dashboard and config checks passed");
}
