"""Simulated cards, including original and managed snapshots. No console data needed."""
import hashlib
from pathlib import Path
import subprocess
import tempfile

def put(name, data):
    path = root / name
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_bytes(data)

def snapshot():
    return [(p, p.stat().st_mtime_ns, hashlib.sha256(p.read_bytes()).digest() if p.is_file() else None)
            for p in sorted(root.rglob('*'))]

def scan():
    before = snapshot()
    output = subprocess.check_output(['inspector/build/inspect', root], text=True)
    assert before == snapshot(), 'inspector modified the card'
    rows = [line.split('|', 3) for line in output.splitlines()]
    assert len(rows) == 10 and all(len(r) == 4 for r in rows), output
    return {r[1]: int(r[0]) for r in rows}

with tempfile.TemporaryDirectory() as directory:
    root = Path(directory)
    first = scan()
    assert first['Atmosphere'] == 3 and first['Hekate'] == 1
    assert first['Default hosts'] == first['OpenPak package'] == 1
    state = 'switch/openpak/system/'
    boot = 'bootloader/hekate_ipl.ini'
    put('bootloader/ini/openpak.ini', b'[OpenPak (emuMMC)]\npkg3=atmosphere/package3-openpak\nemummcforce=1\n')
    assert scan()['Hekate'] == 0
    original = b'[config]\nautoboot=1\n[CFW]\npkg3=/Atmosphere/Package3\n'
    put(boot, original)
    put('atmosphere/package3', b'bad')
    put('atmosphere/package3-openpak', b'foreign')
    put('atmosphere/hosts/default.txt', b'# >>> openpak >>>\n1.2.3.4 example.com\n# <<< openpak <<<\n')
    put('atmosphere/hosts/emummc.txt', b'127.0.0.1 *nintendo.*\n')
    put('atmosphere/hosts/emummc_123.txt.bak', b'saved')
    put('exosphere.ini', b'[exosphere]\n;blank_prodinfo_sysmmc=1\n;blank_prodinfo_emummc=1\n')
    ok = scan()
    assert ok['Hekate'] == ok['Default hosts'] == ok['Other hosts'] == 0
    assert ok['emuMMC hosts'] == ok['OpenPak package'] == 2
    assert ok['Atmosphere'] == 3 and ok['PRODINFO sign-in'] == 1
    put('exosphere.ini', b'[exosphere]\nblank_prodinfo_sysmmc=1\n;blank_prodinfo_emummc=1\n')
    assert scan()['PRODINFO sign-in'] == 2
    # Custom entries in hekate_ipl.ini are valid; only corrupt/NUL hekate_ipl.ini is an error.
    put(boot, original + b'payload=custom.bin\n')
    assert scan()['Hekate'] == 0
    put(boot, original + b'\0corrupt')
    put('exosphere.ini', b'[exosphere]\r\nblank_prodinfo_emummc = 1 ; comment\r\n')
    put('atmosphere/hosts/default.txt', b'# >>> openpak >>>\n')
    put('atmosphere/hosts/emummc_123.txt', b'')
    put(state+'certificate.managed', b'old')
    put('atmosphere/contents/0100000000000800/romfs/ssl_TrustedCerts.bdf', b'changed')
    kip = bytearray(256)
    kip[:4] = b'KIP1'
    kip[16] = kip[23] = 1
    put('atmosphere/kips/override.kip', kip)
    bad = scan()
    assert bad['Hekate'] == bad['Certificates'] == 3
    assert bad['Default hosts'] == bad['Other hosts'] == bad['PRODINFO sign-in'] == bad['Loader override'] == 2
    put('atmosphere/config/openpak/ssl_client.pem', b'-----BEGIN CERTIFICATE-----\n')
    put('atmosphere/config/openpak/ssl_client_key.pem', b'-----BEGIN RSA PRIVATE KEY-----\n')
    assert scan()['PRODINFO sign-in'] == 0
    put('exosphere.ini', b'[exosphere]\nblank_prodinfo_sysmmc=1\n')
    assert scan()['PRODINFO sign-in'] == 0
    put('atmosphere/kips/override.kip', kip+b'extra')
    assert scan()['Loader override'] == 1
print('PASS: offline inspector, ownership checks, menu edits, hosts, sysMMC/emuMMC PRODINFO, KIPs and unchanged cards')
