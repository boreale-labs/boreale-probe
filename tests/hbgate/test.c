// The pure half of the homebrew menu gate (hbgate/hbgate.c), on folders.
#include "../check.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "hbgate.h"

static char root[64];

static const char *at(const char *path)
{
    static char out[4][256];
    static int i;
    i = (i + 1) % 4;
    snprintf(out[i], sizeof(out[i]), "%s%s", root, path);
    return out[i];
}

// A file with an NRO's magic, `text` after it at `offset`.
static void nro(const char *path, const char *text, long offset)
{
    FILE *f = hbgate_create(path, 0);
    REQUIRE(f != NULL);
    fwrite("................NRO0....", 1, 24, f);
    fseek(f, offset, SEEK_SET);
    fwrite(text, 1, strlen(text), f);
    fclose(f);
}

static bool reads(const char *path, const char *text, long offset)
{
    char got[64] = "";
    FILE *f = fopen(path, "rb");
    if (!f) return false;
    fseek(f, offset, SEEK_SET);
    const size_t n = fread(got, 1, strlen(text), f);
    fclose(f);
    return n == strlen(text) && !memcmp(got, text, n);
}

int main(void)
{
    snprintf(root, sizeof(root), "/tmp/hbgate-XXXXXX");
    REQUIRE(mkdtemp(root) != NULL);
    char self[256];
    snprintf(self, sizeof(self), "%s/gate.nro", root);

    // The mark is found wherever it lies, across two chunks included.
    nro(self, HBGATE_MARK, 0x4000 - 5);
    CHECK(hbgate_kind(self) == HbgateFile_Gate);
    nro(at(HBGATE_MENU), "menu one", 64);
    CHECK(hbgate_kind(at(HBGATE_MENU)) == HbgateFile_Nro);

    // Only the gate installs; without a menu nothing does.
    CHECK(hbgate_install(root, at(HBGATE_MENU)) == Hbgate_NotAGate);
    remove(at(HBGATE_MENU));
    CHECK(hbgate_install(root, self) == Hbgate_NoMenu);
    CHECK(hbgate_kind(at(HBGATE_MENU)) == HbgateFile_Absent);

    nro(at(HBGATE_MENU), "menu one", 64);
    CHECK(hbgate_install(root, self) == Hbgate_Ok);
    CHECK(hbgate_kind(at(HBGATE_MENU)) == HbgateFile_Gate);
    CHECK(reads(at(HBGATE_KEPT), "menu one", 64));
    // Again: the kept menu is not overwritten by the gate.
    CHECK(hbgate_install(root, self) == Hbgate_Ok);
    CHECK(reads(at(HBGATE_KEPT), "menu one", 64));

    CHECK(hbgate_remove(root) == Hbgate_Ok);
    CHECK(reads(at(HBGATE_MENU), "menu one", 64));
    CHECK(hbgate_kind(at(HBGATE_MENU)) == HbgateFile_Nro);

    // A newer menu put there since (a kaiHEN update) is not replaced on remove,
    // and is the one kept by the next install.
    CHECK(hbgate_install(root, self) == Hbgate_Ok);
    nro(at(HBGATE_MENU), "menu two", 64);
    CHECK(hbgate_remove(root) == Hbgate_Untouched);
    CHECK(hbgate_install(root, self) == Hbgate_Ok);
    CHECK(reads(at(HBGATE_KEPT), "menu two", 64));

    // The gate is there, the kept menu is gone: nothing to put back.
    remove(at(HBGATE_KEPT));
    CHECK(hbgate_remove(root) == Hbgate_NoMenu);
    CHECK(hbgate_install(root, self) == Hbgate_NoMenu);

    // One PIN per run of the loader; a menu that comes straight back stops.
    const uint64_t me[2] = { 0x1234, 0xabcdef }, other[2] = { 0x1234, 0x1 };
    CHECK(hbgate_session_check(root, me, 10000) == HbgatePass_Ask);
    CHECK(hbgate_session_keep(root, me, 10000));
    CHECK(hbgate_session_check(root, me, 11000) == HbgatePass_Stop);
    CHECK(hbgate_session_check(root, me, 60000) == HbgatePass_Menu);
    CHECK(hbgate_session_check(root, other, 60000) == HbgatePass_Ask);
    CHECK(hbgate_session_check(root, me, 5000) == HbgatePass_Ask);   // a clock of another boot

    char cmd[96];
    snprintf(cmd, sizeof(cmd), "rm -rf %s", root);
    CHECK(system(cmd) == 0);
    CHECK_DONE("hbgate: ok");
}
