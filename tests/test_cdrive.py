#!/usr/bin/env python3
"""Automated test suite for CDrive (crypto vectors, CLI contract, safety checks)."""
import json
import os
import re
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
BIN = ROOT / "out" / "dist" / "cdrive"


def run(args, env=None, stdin_data=None):
    return subprocess.run(
        [str(BIN)] + args,
        env=env,
        input=stdin_data,
        text=True,
        capture_output=True,
        timeout=20,
    )


def main():
    assert BIN.exists(), f"Binary not found: {BIN}"

    # 1. Version matches src/cdrive.h
    hdr = (ROOT / "src" / "cdrive.h").read_text()
    m = re.search(r'#define\s+CDRIVE_VERSION\s+"([^"]+)"', hdr)
    assert m, "CDRIVE_VERSION missing in cdrive.h"
    expected_version = m.group(1)

    with tempfile.TemporaryDirectory() as td:
        home = Path(td) / "home"
        home.mkdir()
        env = dict(os.environ, HOME=str(home))
        env.pop("CDRIVE_ACCESS_TOKEN", None)
        env.pop("CDRIVE_TOKEN_FILE", None)

        # 2. version --json (with pre-seeded cache so test works offline)
        cfg = home / ".cdrive"
        cfg.mkdir()
        import time
        (cfg / "update_cache.json").write_text(json.dumps({
            "timestamp": int(time.time()),
            "version": expected_version,
            "release_date": "2026-12-28",
            "tag_name": f"v{expected_version}",
            "download_url": "",
            "checksums_url": "",
            "asset_name": "",
            "is_newer": False,
        }))
        r = run(["version", "--json"], env=env)
        assert r.returncode == 0, r.stderr
        data = json.loads(r.stdout)
        assert data["version"] == expected_version, data
        print(f"PASS: version --json ({expected_version})")

        # 3. --no-color and NO_COLOR
        r = run(["--no-color", "help"], env=env)
        assert r.returncode == 0 and "\x1b[" not in r.stdout
        r2 = run(["help"], env=dict(env, NO_COLOR="1"))
        assert r2.returncode == 0 and "\x1b[" not in r2.stdout
        print("PASS: --no-color and NO_COLOR")

        # 4. Shell completions
        for sh in ("bash", "zsh", "fish"):
            r = run(["completion", sh], env=env)
            assert r.returncode == 0 and "cdrive" in r.stdout and "open" in r.stdout and "du" in r.stdout
        print("PASS: bash/zsh/fish completions")

        # 5. Profile validation & isolation
        assert run(["--profile", "bad/name", "help"], env=env).returncode == 1
        r = run(["--profile", "work", "auth", "status", "--json"], env=env)
        assert r.returncode == 1
        assert json.loads(r.stdout) == {"authenticated": False}
        assert (home / ".cdrive" / "profiles" / "work").is_dir()
        print("PASS: --profile validation & isolation")

        # 6. Large (>2048B) token.json + auth status --json + logout --json
        tok_path = home / ".cdrive" / "token.json"
        tok_path.write_text(json.dumps({
            "access_token": "a" * 1800,
            "refresh_token": "r" * 1800,
            "token_type": "Bearer",
            "expires_in": 3600,
        }))
        r = run(["auth", "status", "--json"], env=env)
        assert r.returncode == 0
        d = json.loads(r.stdout)
        assert d["authenticated"] is True and len(d["token_fingerprint"]) == 8
        r = run(["auth", "logout", "--json"], env=env)
        assert r.returncode == 0
        assert json.loads(r.stdout)["status"] == "success"
        assert len(r.stdout.strip().splitlines()) == 1
        print("PASS: large token.json & clean logout --json")

        # 7. Env-var auth (CDRIVE_ACCESS_TOKEN & CDRIVE_TOKEN_FILE)
        r = run(["--profile", "ci", "auth", "status", "--json"],
                env=dict(env, CDRIVE_ACCESS_TOKEN="env_tok_123"))
        assert r.returncode == 0
        d = json.loads(r.stdout)
        assert d["authenticated"] is True and d["profile"] == "ci"

        custom_tok = Path(td) / "custom_token.json"
        custom_tok.write_text(json.dumps({
            "access_token": "override_tok",
            "refresh_token": "ref",
            "token_type": "Bearer",
            "expires_in": 3600,
        }))
        r = run(["auth", "status", "--json"],
                env=dict(env, CDRIVE_TOKEN_FILE=str(custom_tok)))
        assert r.returncode == 0 and json.loads(r.stdout)["authenticated"] is True
        print("PASS: env-var token auth")

        # 8. --port validation
        assert run(["--port", "0", "help"], env=env).returncode == 1
        assert run(["--port", "70000", "help"], env=env).returncode == 1
        print("PASS: --port validation")

        # 9. Non-interactive destructive command safety
        auth_env = dict(env, CDRIVE_ACCESS_TOKEN="fake_tok")
        r = run(["rm", "abc123", "--permanent"], env=auth_env, stdin_data="")
        assert r.returncode == 1 and "--yes" in r.stderr
        r = run(["empty-trash"], env=auth_env, stdin_data="")
        assert r.returncode == 1 and "--yes" in r.stderr
        print("PASS: destructive commands refuse non-interactive stdin without --yes")

        # 10. search --json unauthenticated must keep stdout empty
        r = run(["search", 'quote"test', "--json"], env=env)
        assert r.returncode == 1 and r.stdout == "" and r.stderr != ""
        print("PASS: search --json clean error handling")

        # 11. upload glob skips directories and writes warning to stderr
        gdir = Path(td) / "glob"
        (gdir / "subdir").mkdir(parents=True)
        r = run(["upload", str(gdir / "*")], env=env)
        assert r.returncode == 1 and r.stdout == "" and "No files match" in r.stderr
        print("PASS: upload glob skips directories cleanly")

        # 12. Invalid --sort rejected cleanly
        r = run(["ls", "--sort", "bogus"], env=auth_env)
        assert r.returncode == 1 and "Invalid --sort" in r.stderr
        print("PASS: list --sort validation")

        # 13. Command usage exit codes
        for cmd in ("info", "stat", "mv", "cp", "rm", "restore", "permissions", "cat", "sync", "open"):
            r = run([cmd], env=env)
            assert r.returncode == 1, f"{cmd} expected exit 1, got {r.returncode}"
        print("PASS: command usage exits")

        # 14. Zero system() calls in C sources
        for cfile in (ROOT / "src").glob("*.c"):
            txt = cfile.read_text()
            assert "system(" not in txt, f"Found system() in {cfile}"
        print("PASS: zero system() calls")

        # 15. install.sh syntax check
        if shutil.which("sh"):
            sr = subprocess.run(["sh", "-n", str(ROOT / "install.sh")], capture_output=True, text=True)
            assert sr.returncode == 0, sr.stderr
            print("PASS: install.sh syntax")

        # 16. Crypto unit test (RFC 6234 SHA-256 + RFC 7636 PKCE S256)
        cc = shutil.which("cc") or shutil.which("gcc")
        if cc:
            tc = Path(td) / "test_crypto.c"
            tbin = Path(td) / "test_crypto"
            tc.write_text(r'''
#include <assert.h>
#include <string.h>
#include "sha256.h"
static void to_hex(const uint8_t d[32], char out[65]) {
    static const char h[] = "0123456789abcdef";
    for (int i = 0; i < 32; i++) { out[i*2]=h[d[i]>>4]; out[i*2+1]=h[d[i]&0xf]; }
    out[64] = '\0';
}
int main(void) {
    uint8_t d[32]; char hex[65]; char ch[64];
    cdrive_sha256((const uint8_t *)"", 0, d); to_hex(d, hex);
    assert(strcmp(hex, "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855") == 0);
    cdrive_sha256((const uint8_t *)"abc", 3, d); to_hex(d, hex);
    assert(strcmp(hex, "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad") == 0);
    const char *v = "dBjftJeZ4CVP-mB92K27uhbUJU1p1r_wW1gFWFOEjXk";
    cdrive_sha256((const uint8_t *)v, strlen(v), d);
    assert(cdrive_base64url_encode(d, 32, ch, sizeof(ch)) == 0);
    assert(strcmp(ch, "E9Melhoa2OwvFrEMTJguCHaoeK1t8URWbuGJSstw-cM") == 0);
    assert(cdrive_ct_equal("abc", "abc") == 1 && cdrive_ct_equal("abc", "abd") == 0);
    return 0;
}
''')
            subprocess.run([cc, "-Wall", "-Wextra", "-Werror", "-std=c99", "-O2",
                            f"-I{ROOT / 'src'}", str(ROOT / "src" / "sha256.c"),
                            str(ROOT / "src" / "md5.c"), str(tc), "-o", str(tbin)], check=True)
            subprocess.run([str(tbin)], check=True)
            print("PASS: RFC 6234 SHA-256 & RFC 7636 PKCE unit tests")

            # MD5 RFC 1321 unit test
            tmd5 = Path(td) / "test_md5.c"
            tmd5b = Path(td) / "test_md5"
            tmd5.write_text(
                '#include <assert.h>\n#include <string.h>\n#include "md5.h"\n'
                'static void hx(const uint8_t d[16], char o[33]){static const char h[]="0123456789abcdef";'
                'for(int i=0;i<16;i++){o[i*2]=h[d[i]>>4];o[i*2+1]=h[d[i]&0xf];}o[32]=0;}\n'
                'int main(void){uint8_t d[16];char o[33];'
                'cdrive_md5((const uint8_t*)"",0,d);hx(d,o);'
                'assert(strcmp(o,"d41d8cd98f00b204e9800998ecf8427e")==0);'
                'cdrive_md5((const uint8_t*)"abc",3,d);hx(d,o);'
                'assert(strcmp(o,"900150983cd24fb0d6963f7d28e17f72")==0);return 0;}\n'
            )
            subprocess.run([cc, "-Wall", "-Wextra", "-Werror", "-std=c99", "-O2",
                            f"-I{ROOT / 'src'}", str(ROOT / "src" / "md5.c"), str(tmd5), "-o", str(tmd5b)], check=True)
            subprocess.run([str(tmd5b)], check=True)
            print("PASS: RFC 1321 MD5 unit tests")

            # RFC 8439 ChaCha20-Poly1305 + PBKDF2-HMAC-SHA256 + file envelope test
            te2e = Path(td) / "test_e2e.c"
            te2eb = Path(td) / "test_e2e"
            te2e.write_text(
                '#include <assert.h>\n#include <stdio.h>\n#include <string.h>\n#include "crypto_e2e.h"\n'
                'int main(int argc, char **argv){ (void)argc;\n'
                '  const uint8_t k[32]={0x80,0x81,0x82,0x83,0x84,0x85,0x86,0x87,0x88,0x89,0x8a,0x8b,0x8c,0x8d,0x8e,0x8f,'
                '0x90,0x91,0x92,0x93,0x94,0x95,0x96,0x97,0x98,0x99,0x9a,0x9b,0x9c,0x9d,0x9e,0x9f};\n'
                '  const uint8_t n[12]={0x07,0,0,0,0x40,0x41,0x42,0x43,0x44,0x45,0x46,0x47};\n'
                '  const uint8_t a[12]={0x50,0x51,0x52,0x53,0xc0,0xc1,0xc2,0xc3,0xc4,0xc5,0xc6,0xc7};\n'
                '  const char *pt="Ladies and Gentlemen of the class of \'99: If I could offer you only one tip for the future, sunscreen would be it.";\n'
                '  const uint8_t et[16]={0x1a,0xe1,0x0b,0x59,0x4f,0x09,0xe2,0x6a,0x7e,0x90,0x2e,0xcb,0xd0,0x60,0x06,0x91};\n'
                '  uint8_t ct[128], dec[128], tag[16]; size_t l=strlen(pt);\n'
                '  cdrive_chacha20_poly1305_encrypt(k,n,a,12,(const uint8_t*)pt,l,ct,tag);\n'
                '  assert(memcmp(tag,et,16)==0);\n'
                '  assert(cdrive_chacha20_poly1305_decrypt(k,n,a,12,ct,l,tag,dec)==0 && memcmp(dec,pt,l)==0);\n'
                '  ct[0]^=1; assert(cdrive_chacha20_poly1305_decrypt(k,n,a,12,ct,l,tag,dec)!=0);\n'
                '  uint8_t dk[32]; const uint8_t edk[32]={0x12,0x0f,0xb6,0xcf,0xfc,0xf8,0xb3,0x2c,0x43,0xe7,0x22,0x52,0x56,0xc4,0xf8,0x37,'
                '0xa8,0x65,0x48,0xc9,0x2c,0xcc,0x35,0x48,0x08,0x05,0x98,0x7c,0xb7,0x0b,0xe1,0x7b};\n'
                '  cdrive_pbkdf2_sha256((const uint8_t*)"password",8,(const uint8_t*)"salt",4,1,dk,32);\n'
                '  assert(memcmp(dk,edk,32)==0);\n'
                '  char p1[512],p2[512],p3[512];\n'
                '  snprintf(p1,512,"%s/in.txt",argv[1]); snprintf(p2,512,"%s/in.cdrv",argv[1]); snprintf(p3,512,"%s/out.txt",argv[1]);\n'
                '  FILE *f=fopen(p1,"wb"); fwrite(pt,1,l,f); fclose(f);\n'
                '  assert(cdrive_encrypt_file(p1,p2,"secret")==0);\n'
                '  assert(cdrive_decrypt_file(p2,p3,"wrong")!=0);\n'
                '  assert(cdrive_decrypt_file(p2,p3,"secret")==0);\n'
                '  return 0;}\n'
            )
            subprocess.run([cc, "-Wall", "-Wextra", "-Werror", "-std=c99", "-O2",
                            f"-I{ROOT / 'src'}", str(ROOT / "src" / "sha256.c"),
                            str(ROOT / "src" / "crypto_e2e.c"), str(te2e), "-o", str(te2eb)], check=True)
            subprocess.run([str(te2eb), td], check=True)
            print("PASS: RFC 8439 ChaCha20-Poly1305 & PBKDF2-HMAC-SHA256 E2E tests")

        # 17. Config set/get/validation
        r = run(["config", "set", "export_format", "md", "--json"], env=env)
        assert r.returncode == 0 and json.loads(r.stdout)["value"] == "md"
        r = run(["config", "get", "export_format", "--json"], env=env)
        assert r.returncode == 0 and json.loads(r.stdout)["value"] == "md"
        assert run(["config", "set", "bogus_key", "1"], env=env).returncode == 1
        print("PASS: config set/get/validation")

        # 18. New v1.3.0 command usage checks
        for cmd in ("revisions", "star", "unstar", "verify", "shortcut"):
            assert run([cmd], env=env).returncode == 1
        print("PASS: v1.3.0 command usage exits")

        # 19. Packaging script syntax checks
        if shutil.which("sh"):
            for script in ("packaging/deb/build-deb.sh", "packaging/apt/build-apt-repo.sh"):
                sr = subprocess.run(["sh", "-n", str(ROOT / script)], capture_output=True, text=True)
                assert sr.returncode == 0, f"{script}: {sr.stderr}"
            print("PASS: packaging script syntax checks")

    print("ALL TESTS PASSED!")


if __name__ == "__main__":
    main()
