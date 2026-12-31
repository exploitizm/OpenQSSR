/* Built-in HTTP Web UI for OpenQSSR (http://<ps5-ip>:8090).
 * Runs in a detached background pthread; serves a single-page dashboard,
 * JSON status API, live per-game config setter, and payload.log tail. */
#include <errno.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <sys/time.h>
#include "common/paths.h"
#include "common/config.h"
#include "common/webui.h"
#include "titles/registry.h"

extern void lg(const char *fmt, ...);

static const char WEBUI_HTML[] =
"<!DOCTYPE html><html lang='en'><head><meta charset='utf-8'>"
"<meta name='viewport' content='width=device-width,initial-scale=1'>"
"<title>OpenQSSR</title>"
"<style>"
":root{--bg:#0d1117;--card:#161b22;--bd:#30363d;--tx:#e6edf3;--mut:#8b949e;--ac:#58a6ff;--ok:#3fb950;--err:#f85149}"
"*{box-sizing:border-box}body{margin:0;padding:16px;background:var(--bg);color:var(--tx);font:14px/1.5 -apple-system,BlinkMacSystemFont,Segoe UI,sans-serif;max-width:860px;margin:auto}"
"h1{font-size:20px;margin:0 0 12px;display:flex;align-items:center;gap:10px}"
".badge{font-size:12px;padding:2px 8px;border-radius:12px;background:#21262d;border:1px solid var(--bd);color:var(--mut)}"
".badge.ok{color:var(--ok);border-color:var(--ok)}.badge.err{color:var(--err);border-color:var(--err)}"
".card{background:var(--card);border:1px solid var(--bd);border-radius:10px;padding:16px;margin-bottom:14px}"
".card h2{font-size:15px;margin:0 0 12px;color:var(--ac)}"
".grid{display:grid;grid-template-columns:repeat(auto-fit,minmax(150px,1fr));gap:10px}"
".stat{background:#0d1117;border:1px solid var(--bd);border-radius:8px;padding:10px}"
".stat .k{font-size:11px;color:var(--mut);text-transform:uppercase}.stat .v{font-size:16px;font-weight:600;margin-top:2px}"
".tabs{display:flex;flex-wrap:wrap;gap:6px;margin-bottom:14px}"
".tab{padding:6px 12px;border-radius:8px;border:1px solid var(--bd);background:#0d1117;color:var(--tx);cursor:pointer;font-size:13px}"
".tab.active{background:var(--ac);color:#0d1117;border-color:var(--ac);font-weight:600}"
".row{display:flex;align-items:center;justify-content:space-between;gap:12px;padding:10px 0;border-bottom:1px solid #21262d}"
".row:last-child{border-bottom:none}"
"label{font-weight:500}small{display:block;color:var(--mut);font-size:12px}"
"select,input[type=range]{background:#0d1117;color:var(--tx);border:1px solid var(--bd);border-radius:6px;padding:6px 10px}"
".presets{display:flex;flex-wrap:wrap;gap:6px;margin-top:6px}"
".presets button,.btn{padding:6px 11px;border-radius:6px;border:1px solid var(--bd);background:#21262d;color:var(--tx);cursor:pointer;font-size:12px}"
".btn.primary{background:var(--ac);color:#0d1117;border-color:var(--ac);font-weight:600;padding:9px 18px;font-size:14px}"
".btn:hover,.presets button:hover{filter:brightness(1.15)}"
".msg{margin-left:10px;font-size:13px;color:var(--ok)}"
"pre{background:#0d1117;border:1px solid var(--bd);border-radius:8px;padding:10px;max-height:260px;overflow:auto;font:12px/1.4 monospace;white-space:pre-wrap;margin:8px 0 0}"
"</style></head><body>"
"<h1>OpenQSSR <span id='phaseBadge' class='badge'>WAITING</span></h1>"
"<div class='card'><h2>Live Status</h2><div class='grid'>"
"<div class='stat'><div class='k'>Active Game</div><div class='v' id='sGame'>None</div></div>"
"<div class='stat'><div class='k'>Resolution</div><div class='v' id='sRes'>-</div></div>"
"<div class='stat'><div class='k'>Frames / Skipped</div><div class='v' id='sFrames'>0 / 0</div></div>"
"<div class='stat'><div class='k'>Cmd Bytes / Err</div><div class='v' id='sErr'>0 B / 0</div></div>"
"</div></div>"
"<div class='card'><h2>Per-Game Settings</h2>"
"<div class='tabs' id='gameTabs'></div>"
"<p id='settingsNote'></p><div id='formArea' hidden>"
"<div class='row'><div><label>Upscaler</label><small>Turns upscaling on for this game. Enable before launching the game so it activates; if you turn it Off while playing, restart the game to return completely to normal.</small></div>"
"<select id='fEnabled'><option value='1'>On</option><option value='0'>Off</option></select></div>"
"<div class='row'><div><label>Backend</label><small>Chooses which upscaler engine to use. Auto uses PSSR on PS5 Pro (when supported by the game) and QSSR on base PS5.</small></div>"
"<select id='fBackend'><option value='Auto'>Auto</option><option value='QSSR'>QSSR (Base PS5 / Pro)</option><option value='PSSR'>PSSR (PS5 Pro)</option></select></div>"
"<div class='row'><div><label>Sharpness: <span id='vSharp'>0</span>%</label><small>Makes edges and fine details look crisper after upscaling. Set to 0% for no extra sharpening, or try 15–30% for a subtle boost (very high values can look grainy).</small></div>"
"<input id='fSharp' type='range' min='0' max='100' value='0' oninput='vSharp.textContent=this.value'></div>"
"<div class='row'><div style='flex:1'><label>Screen Percentage: <span id='vPct'>0</span>%</label>"
"<small>Controls how sharp the game renders before upscaling. Lower percentages improve performance (FPS) with a softer picture; higher percentages look sharper. Use Default (0%) to keep the game's normal resolution, or pick a preset below.</small>"
"<div class='presets'>"
"<button type='button' onclick='setPct(0)'>Default (0%)</button>"
"<button type='button' onclick='setPct(50)'>Perf (50%)</button>"
"<button type='button' onclick='setPct(58)'>Balanced (58%)</button>"
"<button type='button' onclick='setPct(67)'>Quality (67%)</button>"
"<button type='button' onclick='setPct(77)'>Ultra (77%)</button>"
"<button type='button' onclick='setPct(100)'>Native (100%)</button>"
"</div></div>"
"<input id='fPct' type='range' min='0' max='100' value='0' oninput='setPct(this.value)'></div>"
"<div class='row'><div><label>Force Full-Screen Velocity</label><small>Helps the upscaler track moving objects more accurately in Unreal Engine games, reducing blur and ghosting. Leave On unless a game has visual glitches.</small></div>"
"<select id='fVel'><option value='1'>On</option><option value='0'>Off</option></select></div>"
"<div style='margin-top:14px'><button class='btn primary' onclick='saveCfg()'>Save settings</button><span class='msg' id='saveMsg'></span></div>"
"</div></div>"
"<div class='card'><div style='display:flex;justify-content:space-between;align-items:center'>"
"<h2 style='margin:0'>Payload Log</h2><button class='btn' onclick='loadLog()'>Refresh</button></div>"
"<pre id='logBox'>Loading...</pre></div>"
"<script>"
"let titles=[],curSlug='',dirty=false;"
"function setPct(v){v=parseInt(v)||0;if(v>0&&v<50)v=50;fPct.value=v;vPct.textContent=v;dirty=true;}"
"['fEnabled','fBackend','fSharp','fVel'].forEach(id=>document.getElementById(id).addEventListener('input',()=>dirty=true));"
"function selectGame(slug){curSlug=slug;dirty=false;renderTabs();const t=titles.find(x=>x.slug===slug);if(!t)return;"
"formArea.hidden=!t.ready;settingsNote.textContent=!t.ready?'Support is still in development.':'';"
"fEnabled.value=t.cfg.enabled;const hasPssr=(t.caps&2)!==0;fBackend.options[2].disabled=!hasPssr;"
"fBackend.value=(!hasPssr&&t.cfg.backend==='PSSR')?'Auto':t.cfg.backend;fSharp.value=t.cfg.sharpness;vSharp.textContent=t.cfg.sharpness;"
"fPct.value=t.cfg.screen_pct;vPct.textContent=t.cfg.screen_pct;fVel.value=t.cfg.force_velocity;saveMsg.textContent='';}"
"function renderTabs(){gameTabs.innerHTML=titles.map(t=>`<button class='tab ${t.slug===curSlug?'active':''}' onclick=\"selectGame('${t.slug}')\">${t.name}${t.ready?'':' (WIP)'}</button>`).join('');}"
"async function poll(){try{const r=await fetch('/api/status');const d=await r.json();titles=d.titles;"
"if(!curSlug){curSlug=(d.live.slug&&titles.some(x=>x.slug===d.live.slug))?d.live.slug:titles[0].slug;selectGame(curSlug);}"
"else if(!dirty&&!saveMsg.textContent)selectGame(curSlug);"
"sGame.textContent=d.live.name?(d.live.name+' ('+d.live.title_id+' '+d.live.version+')'):'Waiting for game';"
"sRes.textContent=(d.live.view_w&&d.live.out_w)?(d.live.view_w+'x'+d.live.view_h+' -> '+d.live.out_w+'x'+d.live.out_h):'-';"
"sFrames.textContent=d.live.frames+' / '+d.live.skipped;"
"sErr.textContent=d.live.command_bytes+' B / '+d.live.error;"
"const ph=d.live.phase||'WAITING';phaseBadge.textContent=ph;"
"phaseBadge.className='badge '+(ph==='DRAWING'||ph==='READY'?'ok':(ph.includes('ERR')||ph==='UNAVAILABLE'?'err':''));"
"}catch(e){}}"
"async function saveCfg(){if(!curSlug)return;const q=new URLSearchParams({game:curSlug,enabled:fEnabled.value,backend:fBackend.value,sharpness:fSharp.value,screen_pct:fPct.value,force_vel:fVel.value});"
"const slug=curSlug;saveMsg.textContent='Saving...';try{const r=await fetch('/api/set?'+q,{method:'POST'});const d=await r.json();if(slug!==curSlug)return;"
"if(!d.ok)throw Error();dirty=false;saveMsg.textContent='Saved';setTimeout(()=>{if(slug===curSlug)saveMsg.textContent='';},3000);poll();}catch(e){if(slug===curSlug)saveMsg.textContent='Save failed';}}"
"async function loadLog(){try{const r=await fetch('/api/log');logBox.textContent=await r.text();logBox.scrollTop=logBox.scrollHeight;}catch(e){}}"
"poll();loadLog();setInterval(poll,1500);"
"</script></body></html>";

static void send_all(int fd, const char *buf, size_t len) {
    while (len) {
#ifdef MSG_NOSIGNAL
        ssize_t n = send(fd, buf, len, MSG_NOSIGNAL);
#else
        ssize_t n = send(fd, buf, len, 0);
#endif
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) break;
        buf += n;
        len -= (size_t)n;
    }
}

static void send_resp(int fd, const char *status, const char *ctype, const char *body, size_t len) {
    char hdr[256];
    int n = snprintf(hdr, sizeof hdr,
        "HTTP/1.1 %s\r\n"
        "Content-Type: %s\r\n"
        "Content-Length: %zu\r\n"
        "Cache-Control: no-store\r\n"
        "Connection: close\r\n\r\n",
        status, ctype, len);
    if (n <= 0 || (size_t)n >= sizeof hdr) return;
    send_all(fd, hdr, (size_t)n);
    if (len) send_all(fd, body, len);
}

static int query_param(const char *qs, const char *key, char *val, size_t val_sz) {
    size_t klen = strlen(key);
    const char *p = qs;
    while (p && *p) {
        if (!strncmp(p, key, klen) && p[klen] == '=') {
            p += klen + 1;
            size_t i = 0;
            while (*p && *p != '&' && *p != ' ' && i + 1 < val_sz)
                val[i++] = *p++;
            if (*p && *p != '&' && *p != ' ') return -1;
            val[i] = '\0';
            return 1;
        }
        p = strchr(p, '&');
        if (p) p++;
    }
    return 0;
}

static int title_is_ready(const struct upscaler_title *t) {
    for (size_t i = 0; i < t->ncores; i++)
        if (t->cores[i] && t->cores[i]->ready && t->cores[i]->ready())
            return 1;
    return 0;
}

static void handle_status(int fd) {
    static char json[8192];
    const struct upscaler_live_status live = upscaler_live_snapshot();
    size_t off = 0;
    off += (size_t)snprintf(json + off, sizeof json - off,
        "{\"is_pro\":%d,\"live\":{\"slug\":\"%s\",\"name\":\"%s\",\"title_id\":\"%s\",\"version\":\"%s\","
        "\"phase\":\"%s\",\"active\":%d,\"error\":%d,\"view_w\":%u,\"view_h\":%u,"
        "\"out_w\":%u,\"out_h\":%u,\"frames\":%u,\"skipped\":%u,\"command_bytes\":%u},\"titles\":[",
        upscaler_is_ps5_pro(),
        live.slug, live.name, live.title_id, live.version,
        live.phase, live.active, live.error,
        live.view_w, live.view_h, live.out_w, live.out_h,
        live.frames, live.skipped, live.command_bytes);

    for (size_t i = 0; i < NTITLES && off + 256 < sizeof json; i++) {
        const struct upscaler_title *t = TITLES[i];
        struct upscaler_game_cfg cfg;
        upscaler_cfg_load(t->slug, &cfg);
        off += (size_t)snprintf(json + off, sizeof json - off,
            "%s{\"slug\":\"%s\",\"name\":\"%s\",\"ready\":%d,\"caps\":%u,"
            "\"cfg\":{\"enabled\":%d,\"backend\":\"%s\",\"sharpness\":%d,\"screen_pct\":%d,\"force_velocity\":%d}}",
            i ? "," : "", t->slug, t->name, title_is_ready(t), t->backend_caps,
            cfg.enabled, cfg.backend, cfg.sharpness, cfg.screen_pct, cfg.force_velocity);
    }
    if (off > sizeof json - 3) {
        send_resp(fd, "500 Internal Server Error", "application/json", "{}", 2);
        return;
    }
    memcpy(json + off, "]}", 2);
    off += 2;
    send_resp(fd, "200 OK", "application/json", json, off);
}

static void handle_set(int fd, const char *qs) {
    char slug[32] = "", v[32] = "";
    if (query_param(qs, "game", slug, sizeof slug) != 1) {
        send_resp(fd, "400 Bad Request", "application/json", "{\"ok\":0}", 8);
        return;
    }
    const struct upscaler_title *found = NULL;
    for (size_t i = 0; i < NTITLES; i++) {
        if (!strcmp(TITLES[i]->slug, slug)) { found = TITLES[i]; break; }
    }
    if (!found) {
        send_resp(fd, "404 Not Found", "application/json", "{\"ok\":0}", 8);
        return;
    }
    if (!title_is_ready(found)) {
        send_resp(fd, "409 Conflict", "application/json", "{\"ok\":0}", 8);
        return;
    }
    struct upscaler_game_cfg cfg;
    upscaler_cfg_load(slug, &cfg);
    struct { const char *key; int *dest; } fields[] = {
        {"enabled", &cfg.enabled}, {"sharpness", &cfg.sharpness},
        {"screen_pct", &cfg.screen_pct}, {"force_vel", &cfg.force_velocity}
    };
    for (size_t i = 0; i < sizeof fields / sizeof fields[0]; ++i) {
        int present = query_param(qs, fields[i].key, v, sizeof v);
        if (present && (present < 0 || !upscaler_cfg_number(v, fields[i].dest)))
            goto invalid;
    }
    if (cfg.enabled > 1 || cfg.force_velocity > 1 ||
        (cfg.screen_pct && cfg.screen_pct < 50)) goto invalid;
    int backend = query_param(qs, "backend", v, sizeof v);
    if (backend) {
        int is_pssr = !strcmp(v, "PSSR");
        if (backend < 0 || (strcmp(v, "Auto") && strcmp(v, "QSSR") && !is_pssr)) goto invalid;
        if (is_pssr && !(found->backend_caps & UPSCALER_CAP_PSSR)) goto invalid;
        strcpy(cfg.backend, v);
    }

    int ok = upscaler_cfg_save(slug, &cfg);
    lg("WebUI saved %s: enabled=%d backend=%s sharp=%d pct=%d vel=%d (ok=%d)",
       slug, cfg.enabled, cfg.backend, cfg.sharpness, cfg.screen_pct, cfg.force_velocity, ok);
    const char *body = ok ? "{\"ok\":1}" : "{\"ok\":0}";
    send_resp(fd, ok ? "200 OK" : "500 Internal Server Error", "application/json", body, strlen(body));
    return;
invalid:
    send_resp(fd, "400 Bad Request", "application/json", "{\"ok\":0}", 8);
}

static void handle_log(int fd) {
    static char buf[8192];
    FILE *f = fopen(OPENQSSR_LOG_PATH, "rb");
    if (!f) {
        const char *msg = "(no log yet)";
        send_resp(fd, "200 OK", "text/plain; charset=utf-8", msg, strlen(msg));
        return;
    }
    fseek(f, 0, SEEK_END);
    long sz = ftell(f);
    long start = sz > (long)sizeof buf ? sz - (long)sizeof buf : 0;
    fseek(f, start, SEEK_SET);
    size_t n = fread(buf, 1, sizeof buf, f);
    fclose(f);
    send_resp(fd, "200 OK", "text/plain; charset=utf-8", buf, n);
}

static void handle_request(int cli) {
    char req[1024];
    size_t used = 0;
    char *end = NULL;
    while (!end && used < sizeof req - 1) {
        ssize_t n = recv(cli, req + used, sizeof req - 1 - used, 0);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) break;
        used += (size_t)n;
        req[used] = '\0';
        end = strstr(req, "\r\n");
    }
    if (end && end - req >= 9 && !strncmp(end - 9, " HTTP/1.", 8) &&
        (end[-1] == '0' || end[-1] == '1')) {
        end[-9] = '\0';
        if (!strcmp(req, "GET /api/status")) {
            handle_status(cli);
        } else if (!strncmp(req, "POST /api/set?", 14)) {
            handle_set(cli, req + 14);
        } else if (!strcmp(req, "GET /api/log")) {
            handle_log(cli);
        } else if (!strcmp(req, "GET /") || !strcmp(req, "GET /index.html")) {
            send_resp(cli, "200 OK", "text/html; charset=utf-8", WEBUI_HTML, sizeof WEBUI_HTML - 1);
        } else {
            send_resp(cli, "404 Not Found", "text/plain", "Not Found", 9);
        }
    }
}

static void *webui_thread(void *arg);

int webui_start(void) {
    int srv = socket(AF_INET, SOCK_STREAM, 0);
    if (srv < 0) { lg("WebUI: socket() failed (%d)", errno); return -1; }
    int opt = 1;
    setsockopt(srv, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof opt);

    struct sockaddr_in sa = {0};
    sa.sin_family = AF_INET;
    sa.sin_addr.s_addr = htonl(INADDR_ANY);
    sa.sin_port = htons(WEBUI_PORT);
    if (bind(srv, (struct sockaddr *)&sa, sizeof sa) < 0 || listen(srv, 8) < 0) {
        lg("WebUI: bind/listen port %d failed (%d)", WEBUI_PORT, errno);
        close(srv);
        return -1;
    }
    pthread_t th;
    if (pthread_create(&th, NULL, webui_thread, (void *)(intptr_t)srv) != 0) {
        close(srv);
        return -1;
    }
    pthread_detach(th);
    return 0;
}

static void *webui_thread(void *arg) {
    int srv = (int)(intptr_t)arg;
    lg("WebUI: listening on http://<ps5-ip>:%d", WEBUI_PORT);

    for (;;) {
        int cli = accept(srv, NULL, NULL);
        if (cli < 0) { usleep(10000); continue; }
        struct timeval tv = {.tv_sec = 2, .tv_usec = 0};
        setsockopt(cli, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
        setsockopt(cli, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof tv);

#ifdef SO_NOSIGPIPE
        int opt = 1;
        setsockopt(cli, SOL_SOCKET, SO_NOSIGPIPE, &opt, sizeof opt);
#endif
        handle_request(cli);
        close(cli);
    }
    return NULL;
}
