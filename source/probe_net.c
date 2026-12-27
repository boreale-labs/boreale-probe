// probe_net — see probe_net.h.  Console only (libnx sockets and libcurl).
// Copyright (C) 2026 JigSawFr.  GPLv3-or-later (see LICENSE).
#include "probe_net.h"

#include <curl/curl.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <switch.h>
#include <unistd.h>

typedef struct {
    ProbeGet *get;
    FILE     *f;
    bool      stopped;
} Transfer;

static size_t on_body(char *data, size_t size, size_t n, void *ctx)
{
    Transfer *t = (Transfer *)ctx;
    const size_t bytes = size * n;
    if (t->f) {
        t->get->len += bytes;
        return t->get->len <= t->get->max ? fwrite(data, 1, bytes, t->f) : 0;
    }
    if (bytes >= t->get->cap - t->get->len) return 0;
    memcpy(t->get->buf + t->get->len, data, bytes);
    t->get->len += bytes;
    t->get->buf[t->get->len] = '\0';
    return bytes;
}

static int on_progress(void *ctx, curl_off_t total, curl_off_t got, curl_off_t up_total, curl_off_t up)
{
    (void)up_total;
    (void)up;
    Transfer *t = (Transfer *)ctx;
    if (!t->get->tick || t->get->tick(t->get->ctx, (uint64_t)got, (uint64_t)total)) return 0;
    t->stopped = true;
    return 1;
}

// The download, for its owner alone to write.
static FILE *create(const char *path)
{
    const int fd = open(path, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd < 0) return NULL;
    FILE *f = fdopen(fd, "wb");
    if (!f) close(fd);
    return f;
}

long probe_net_get(ProbeGet *get, char *err, size_t errcap)
{
    get->len = 0;
    if (get->buf && get->cap) get->buf[0] = '\0';
    if (R_FAILED(socketInitializeDefault())) {
        snprintf(err, errcap, "no network service");
        return 0;
    }
    long status = 0;
    Transfer t = {get, NULL, false};
    CURL *curl = NULL;
    if (get->file && !(t.f = create(get->file))) {
        snprintf(err, errcap, "the SD card refused the download");
    } else if (curl_global_init(CURL_GLOBAL_DEFAULT) != CURLE_OK || !(curl = curl_easy_init())) {
        snprintf(err, errcap, "curl did not start");
    } else {
        curl_easy_setopt(curl, CURLOPT_URL, get->url);
        curl_easy_setopt(curl, CURLOPT_PROTOCOLS, (long)CURLPROTO_HTTPS);
        curl_easy_setopt(curl, CURLOPT_REDIR_PROTOCOLS, (long)CURLPROTO_HTTPS);
        curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L);
        curl_easy_setopt(curl, CURLOPT_MAXREDIRS, 5L);
        curl_easy_setopt(curl, CURLOPT_USERAGENT, "boreale-probe");
        curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 8L);
        curl_easy_setopt(curl, CURLOPT_LOW_SPEED_LIMIT, 100L);
        curl_easy_setopt(curl, CURLOPT_LOW_SPEED_TIME, 20L);
        curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, on_body);
        curl_easy_setopt(curl, CURLOPT_WRITEDATA, &t);
        curl_easy_setopt(curl, CURLOPT_XFERINFOFUNCTION, on_progress);
        curl_easy_setopt(curl, CURLOPT_XFERINFODATA, &t);
        curl_easy_setopt(curl, CURLOPT_NOPROGRESS, 0L);
        const CURLcode rc = curl_easy_perform(curl);
        if (t.stopped) snprintf(err, errcap, "cancelled");
        else if (rc != CURLE_OK) snprintf(err, errcap, "%s", curl_easy_strerror(rc));
        else curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &status);
    }
    if (curl) curl_easy_cleanup(curl);
    if (t.f && fclose(t.f) != 0 && status) {
        status = 0;
        snprintf(err, errcap, "the SD card refused the download");
    }
    curl_global_cleanup();
    socketExit();
    return status;
}
