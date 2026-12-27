// The probe's own update: the manifest, the digest, the replacement.
#include "check.h"
#include "probe_update.h"

#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

#define A64 "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"
#define B64 "bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb"

static const char MANIFEST[] =
    "{\n  \"schema\": 1,\n  \"name\": \"boreale-probe\",\n  \"version\": \"0.2.0\",\n  \"later\": {\"a\": [1, \"}\"]},\n"
    "  \"files\": [\n"
    "    { \"platform\": \"switch\", \"name\": \"boreale-probe.nro\", \"size\": 100, \"sha256\": \"" A64 "\" },\n"
    "    { \"platform\": \"switch2\", \"name\": \"boreale-probe-switch2.nro\", \"size\": 200, \"sha256\": \"" B64 "\" }\n"
    "  ]\n}\n";

static bool parse(ProbeManifest *m, const char *json, const char *platform)
{
    return probe_manifest_parse(m, json, strlen(json), platform);
}

static void test_manifest(void)
{
    ProbeManifest m;
    CHECK(parse(&m, MANIFEST, "switch"));
    CHECK(!strcmp(m.version, "0.2.0") && !strcmp(m.name, "boreale-probe.nro") && m.size == 100 && !strcmp(m.sha256, A64));
    CHECK(parse(&m, MANIFEST, "switch2"));
    CHECK(!strcmp(m.name, "boreale-probe-switch2.nro") && m.size == 200 && !strcmp(m.sha256, B64));
    CHECK(!parse(&m, MANIFEST, "switch3"));

    char url[200];
    CHECK(parse(&m, MANIFEST, "switch2"));
    CHECK(probe_update_url(&m, url, sizeof(url)));
    CHECK(!strcmp(url, "https://github.com/boreale-labs/boreale-probe/releases/download/v0.2.0/boreale-probe-switch2.nro"));
    CHECK(!probe_update_url(&m, url, 20));

    static const char *const BAD[] = {
        "", "<html>Not Found</html>", "{}", "{\"schema\": 1}",
        "{\"schema\": 2, \"version\": \"0.2.0\", \"files\": [{\"platform\": \"switch\", \"name\": \"boreale-probe.nro\", \"size\": 1, \"sha256\": \"" A64 "\"}]}",
        "{\"version\": \"nope\", \"files\": [{\"platform\": \"switch\", \"name\": \"boreale-probe.nro\", \"size\": 1, \"sha256\": \"" A64 "\"}]}",
        "{\"version\": \"0.2.0\", \"files\": [{\"platform\": \"switch\", \"name\": \"../other.nro\", \"size\": 1, \"sha256\": \"" A64 "\"}]}",
        "{\"version\": \"0.2.0\", \"files\": [{\"platform\": \"switch\", \"name\": \"boreale-probe.nro\", \"size\": 0, \"sha256\": \"" A64 "\"}]}",
        "{\"version\": \"0.2.0\", \"files\": [{\"platform\": \"switch\", \"name\": \"boreale-probe.nro\", \"size\": 1, \"sha256\": \"abc\"}]}",
        "{\"version\": \"0.2.0\", \"files\": [{\"platform\": \"switch\", \"name\": \"boreale-probe.nro\"",
    };
    for (size_t i = 0; i < sizeof(BAD) / sizeof(BAD[0]); i++) CHECK(!parse(&m, BAD[i], "switch"));
    // Cut anywhere: never read past the end.
    for (size_t n = 0; n < sizeof(MANIFEST) - 1; n += 7) probe_manifest_parse(&m, MANIFEST, n, "switch");
}

static void test_versions(void)
{
    CHECK(probe_version_compare("0.2.0", "0.1.9") > 0 && probe_version_compare("0.10.0", "0.9.0") > 0);
    CHECK(probe_version_compare("v1.0.0", "1.0.0") == 0);
    CHECK(probe_version_compare("1.0.0-pr8+abc", "1.0.0") < 0 && probe_version_compare("0.0.0", "0.1.0") < 0);
    CHECK(probe_version_compare("junk", "0.0.1") < 0);
}

static void test_sha(void)
{
    ProbeSha256 s;
    char hex[65];
    probe_sha256_init(&s);
    probe_sha256_hex(&s, hex);
    CHECK(!strcmp(hex, "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855"));
    probe_sha256_init(&s);
    probe_sha256_update(&s, "abc", 3);
    probe_sha256_hex(&s, hex);
    CHECK(!strcmp(hex, "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"));
    probe_sha256_init(&s);
    const char *msg = "abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq";
    for (size_t i = 0; msg[i]; i++) probe_sha256_update(&s, msg + i, 1);
    probe_sha256_hex(&s, hex);
    CHECK(!strcmp(hex, "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1"));
}

static void put_file(const char *path, const void *data, size_t n)
{
    const int fd = open(path, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    REQUIRE(fd >= 0);
    FILE *f = fdopen(fd, "wb");
    REQUIRE(f);
    CHECK(fwrite(data, 1, n, f) == n);
    fclose(f);
}

static void test_files(void)
{
    static const char SELF[] = "../build/tests/self.nro", FRESH[] = "../build/tests/self.nro.new";
    unsigned char nro[128] = {0};
    memcpy(nro + 16, "NRO0", 4);
    ProbeManifest m = {.version = "0.2.0", .size = sizeof(nro)};
    ProbeSha256 s;
    probe_sha256_init(&s);
    probe_sha256_update(&s, nro, sizeof(nro));
    probe_sha256_hex(&s, m.sha256);

    put_file(FRESH, nro, sizeof(nro));
    CHECK(probe_update_check_file(FRESH, &m) == NULL);
    put_file(FRESH, nro, sizeof(nro) - 1);
    CHECK(strstr(probe_update_check_file(FRESH, &m), "size"));
    nro[100] = 1;
    put_file(FRESH, nro, sizeof(nro));
    CHECK(strstr(probe_update_check_file(FRESH, &m), "checksum"));
    nro[100] = 0;
    memcpy(nro + 16, "ELF!", 4);
    probe_sha256_init(&s);
    probe_sha256_update(&s, nro, sizeof(nro));
    probe_sha256_hex(&s, m.sha256);
    put_file(FRESH, nro, sizeof(nro));
    CHECK(strstr(probe_update_check_file(FRESH, &m), "NRO"));
    CHECK(probe_update_check_file("../build/tests/none", &m) != NULL);

    put_file(SELF, "old", 3);
    put_file(FRESH, "newer", 5);
    CHECK(probe_update_install(FRESH, SELF));
    char got[16] = {0};
    FILE *f = fopen(SELF, "rb");
    REQUIRE(f);
    CHECK(fread(got, 1, sizeof(got), f) == 5 && !strcmp(got, "newer"));
    fclose(f);
    CHECK(access(FRESH, F_OK) != 0 && access("../build/tests/self.nro.old", F_OK) != 0);
    // Nothing to put in place: the running one stays.
    CHECK(!probe_update_install(FRESH, SELF) && access(SELF, F_OK) == 0);
}

static void test_due(void)
{
    CHECK(probe_update_due(true, "", "2026-12-27") && probe_update_due(true, "2026-12-26", "2026-12-27"));
    CHECK(!probe_update_due(true, "2026-12-27", "2026-12-27"));
    CHECK(!probe_update_due(false, "", "2026-12-27"));
}

static void test_body(void)
{
    char t[320];
    probe_update_body(t, sizeof(t), ProbeCheck_Unknown, "0.1.0", "", NULL);
    CHECK(!strcmp(t, "You have Boreale probe 0.1.0."));
    probe_update_body(t, sizeof(t), ProbeCheck_Latest, "0.2.0", "0.2.0", NULL);
    CHECK(!strcmp(t, "Boreale probe 0.2.0 is the latest version."));
    probe_update_body(t, sizeof(t), ProbeCheck_Newer, "0.1.0", "0.2.0", NULL);
    CHECK(strstr(t, "Boreale probe 0.2.0 is available") && strstr(t, "You have Boreale probe 0.1.0."));
    probe_update_body(t, sizeof(t), ProbeCheck_None, "0.1.0-dev", "", NULL);
    CHECK(!strcmp(t, "No Boreale probe release is published yet: 0.1.0-dev is a development build."));
    probe_update_body(t, sizeof(t), ProbeCheck_Failed, "0.1.0", "", "no connection");
    CHECK(!strcmp(t, "Could not check for updates (no connection)."));
    CHECK(probe_update_known("0.1.0", "0.2.0") == ProbeCheck_Newer);
    CHECK(probe_update_known("0.2.0", "0.2.0") == ProbeCheck_Unknown);
    CHECK(probe_update_known("0.2.0", "") == ProbeCheck_Unknown);
}

int main(void)
{
    test_body();
    test_manifest();
    test_versions();
    test_sha();
    test_files();
    test_due();
    return CHECK_DONE("probe_update");
}
