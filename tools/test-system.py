#!/usr/bin/env python3
"""Test system setup.

--package3 <official Atmosphere 1.12.3 package3> enables the real-package build, install, upgrade
and rollback tests; --store-package3 <package3-openpak-store> also compares the build byte for
byte with the package that booted on hardware. Neither ships in this repository: when they are not
given, the copies in the OpenPak workspace's scratch folder are used if present, else those tests
are skipped and say so.
"""
import argparse
import ctypes as c
import hashlib
from pathlib import Path
import struct
import subprocess
import tempfile

repo=Path(__file__).resolve().parents[1]
scratch=repo.parents[3]/'scratch'
def local(p):
    return p if p.is_file() else None
parser=argparse.ArgumentParser()
parser.add_argument('--cert-store',type=Path,help='check a local firmware ssl_TrustedCerts.bdf without modifying it')
parser.add_argument('--package3',type=Path,
                    default=local(scratch/'ams-1.12.3/atmosphere/package3'))
# No default: the package that booted (package3-openpak-store-dnsfix) predates the bsd_mitm ip-redirect KIP; pass --store-package3 once a build with it has booted.
parser.add_argument('--store-package3',type=Path,default=None)
# Store packages earlier releases wrote: 0.3.15-0.3.17 (1.11.2, age 2), 0.3.18-0.3.19 (1.12.0,
# age 1), 0.3.20-0.3.27 (1.12.0 dnsfix, age 1), 0.3.28-0.3.29 (1.12.1 pre-bsd_mitm, age 1),
# and 0.3.30-0.3.34 (1.12.1 with bsd_mitm, age 1). An upgrade replaces any of them.
OLD_STORE={'4e2ac49bb8547c8d17af1ebcc092d60a3c4932a7c31ee2e2bd06113e619530e2':(2,scratch/'hbstore/pkg3/package3-openpak-store'),
           'eff03265fe175feb424c0d7e42726b13f5ef8eb93824e91ce1556f69175815ca':(1,scratch/'hbstore/pkg3/package3-openpak-store-1.12.0'),
           '175f94de55aa4cf1f704cd110c4339617df0a339537033502b9bce9cde2e031f':(1,scratch/'hbstore/pkg3/package3-openpak-store-dnsfix'),
           'c1fe81136e3def1f989a688296362260dd05f1408bc4a35b6cb4e75f17d46265':(1,scratch/'hbstore/pkg3/package3-openpak-1.12.1-earlier'),
           'e008784e6960390fdee3ad27e34cc1ce91305fa161c0bf3cce5250f3d9673ae8':(1,scratch/'hbstore/pkg3/package3-openpak-1.12.1')}
parser.add_argument('--old-store-package3',type=Path,
                    help='verify upgrade from the 32-rule 1.12.2 store package')
parser.add_argument('--previous-store-package3',type=Path,
                    default=local(scratch/'ams-1.12.3/old-package3-openpak'),
                    help='verify upgrade from the 120-rule 1.12.2 store package')
parser.add_argument('--friend-package3',type=Path,help='Previous HOME friend silhouette package')
parser.add_argument('--letter-package3',type=Path,help='Previous HOME letter badge package')
parser.add_argument('--twin-dot-package3',type=Path,help='Previous two-dot HOME package')
parser.add_argument('--home-preview-package3',type=Path,
                    help='verify upgrade from the HOME title preview build')
parser.add_argument('--hoc-loader', type=Path, help='exercise a combined external Loader and its removal')
a=parser.parse_args()
if a.friend_package3:
    OLD_STORE['76c65f1333ac5b7807c1b6e32ebd58ca4db79b0b1a9cca8381ff8372f6b766b3']=(1,a.friend_package3)
if a.letter_package3:
    OLD_STORE['26a9217d99ce9595dcc3675d870200e14d7800e5393d7831b1b8b261069ea0c5']=(1,a.letter_package3)
if a.twin_dot_package3:
    OLD_STORE['65e100d680d2d555a5495401542c8a98b03f9be08961d1efd41db0c38e23aa70']=(1,a.twin_dot_package3)
if a.home_preview_package3:
    OLD_STORE['95c9fdb3c6c00662a0d69336e857bbf916f57021784f7113d9597d68235ba319']=(1,a.home_preview_package3)
if a.previous_store_package3:
    OLD_STORE['be2e9e11cf0ef736e5acbf9e09bf60997421710dceff085022d9968d2a2f42de']=(1,a.previous_store_package3)
if a.old_store_package3:
    OLD_STORE['206daf3ce38328c616163f9ffe7f3c351bcba65232432a1b84eb5265a1bcde9e']=(1,a.old_store_package3)
# What the builder makes from the official 1.12.3 package (sha a5b37d0a…): ams_mitm alone, and
# ams_mitm (with bsd_mitm) + Loader + fusee.
PREVIOUS_SHA='af4c3e373cbdfec3ab2ff37106160a15614f8f571cfc92b6b64668429717af30'
STORE_SHA='5427a1350a12fe23ecf977c8e549295d84f3e44270fedd2e62f6fc782ec8d198'
assert (repo/'romfs/mark.rgba').stat().st_size == 56*56*4, 'run tools/render-icon.sh'
assert (repo/'romfs/qlaunch_brand.bin').stat().st_size == 49952, 'run tools/render-qlaunch-brand.py'
with tempfile.TemporaryDirectory(prefix='openpak-system-test-') as directory:
    tmp=Path(directory)
    stub=tmp/'root.c';stub.write_text('const char *openpak_root = "";\n')
    def load(name,*defines):
        lib=tmp/name
        subprocess.run(['cc','-shared','-fPIC','-Wall','-Wextra','-Werror','-DOPENPAK_HOST_TEST',*defines,
                        str(repo/'source/system.c'),str(repo/'source/ksp.c'),str(stub),'-lcrypto','-o',str(lib)],check=True)
        api=c.CDLL(str(lib))
        api.openpak_system_install.restype=api.openpak_system_remove.restype=c.c_bool
        api.openpak_system_install.argtypes=api.openpak_system_remove.argtypes=[c.c_char_p,c.c_int]
        api.openpak_ksp_note.restype=c.c_char_p
        api.openpak_boot_note.restype=c.c_char_p
        api.openpak_set_boot_mode.argtypes=[c.c_int]
        api.openpak_get_boot_mode.restype=c.c_int
        api.openpak_set_boot_mmc.argtypes=[c.c_int]
        api.openpak_hekate_autoboot_status.restype=c.c_int
        api.openpak_saved_boot_mode.restype=c.c_int
        return api
    # The default build applies Save Data Cloud; explicitly opt in to a rehearsal build.
    api=load('system.so');rehearsal=load('system-dry.so','-DOPENPAK_KSP_DRY_RUN=1')
    api.openpak_store_replace.restype=c.c_bool
    api.openpak_store_replace.argtypes=[c.c_void_p,c.c_size_t,c.c_void_p,c.c_size_t,c.POINTER(c.c_void_p),c.POINTER(c.c_size_t)]
    api.openpak_package_build.restype=c.c_bool
    api.openpak_package_build.argtypes=[c.c_void_p,c.c_size_t,c.c_void_p,c.c_size_t,c.c_void_p,c.c_size_t,c.c_void_p,c.c_size_t]
    api.openpak_package_outdated.restype=c.c_int
    api.openpak_package_outdated.argtypes=[]
    api.openpak_stock_package_check.restype=c.c_int
    api.openpak_stock_package_check.argtypes=[c.c_char_p,c.c_int]
    class HomeInfo(c.Structure):
        _fields_=[('kind',c.c_int),('name',c.c_char*48),('qlaunch_exefs',c.c_bool),('qlaunch_romfs',c.c_bool),('overlay_romfs',c.c_bool)]
    api.openpak_custom_home_detect.restype=None
    api.openpak_custom_home_detect.argtypes=[c.POINTER(HomeInfo)]
    api.openpak_boot_build.restype=c.c_bool
    api.openpak_boot_build.argtypes=[c.c_void_p,c.c_size_t,c.POINTER(c.c_void_p),c.POINTER(c.c_size_t)]
    libc=c.CDLL(None);libc.free.argtypes=[c.c_void_p]
    source=struct.pack('<II',0x546c7373,2)+struct.pack('<IIII',1,1,4,32)+struct.pack('<IIII',1033,1,4,36)+b'keepold!'
    ca=b'new certificate'
    def transform_with(data,cert):
        out=c.c_void_p();size=c.c_size_t()
        ok=api.openpak_store_replace(data,len(data),cert,len(cert),c.byref(out),c.byref(size))
        result=c.string_at(out,size.value) if ok else None
        if out:libc.free(out)
        return result
    def transform(data):
        return transform_with(data,ca)
    result=transform(source);assert result
    assert result[:24]==source[:24] and result[40:48]==source[40:48]
    assert result[48:]==ca and struct.unpack_from('<II',result,32)==(len(ca),40)
    for invalid in [b'',source[:7],source[:30],b'badmagic'+source[8:],source[:36]+struct.pack('<I',0xffffffff)+source[40:]]:
        assert transform(invalid) is None
    dup=bytearray(source);struct.pack_into('<I',dup,24,1);assert transform(bytes(dup)) is None
    bad=c.create_string_buffer(b'x'*0x800000)
    kip=(repo/'romfs/system/ams_mitm-1.12.3.kip').read_bytes()
    loader=(repo/'romfs/system/loader-1.12.3.kip').read_bytes()
    fusee=(repo/'romfs/system/fusee-1.12.3.bin').read_bytes()
    assert not api.openpak_package_build(bad,0x800000,kip,len(kip),None,0,None,0)
    assert not api.openpak_package_build(bad,0x800000,kip,len(kip),loader,len(loader),fusee,len(fusee))
    api.openpak_store_is_ours.restype=c.c_bool;api.openpak_store_is_ours.argtypes=[c.c_void_p,c.c_size_t,c.c_void_p,c.c_size_t]
    if a.cert_store:
        stock=a.cert_store.read_bytes()
        root_ca=(repo/'romfs/ca.der').read_bytes()
        overlay=transform_with(stock,root_ca)
        assert overlay and api.openpak_store_is_ours(overlay,len(overlay),root_ca,len(root_ca))
        count=struct.unpack_from('<I',stock,4)[0]
        for i in range(count):
            pos=8+16*i
            if struct.unpack_from('<I',stock,pos)[0]!=1033:
                assert stock[pos:pos+16]==overlay[pos:pos+16]
        assert stock[8+16*count:]==overlay[8+16*count:len(stock)]
        print('PASS: firmware certificate store retained all other entries and original data')
    assert not api.openpak_store_is_ours(source,len(source),ca,len(ca))          # stock: 1033 is the old root
    assert api.openpak_store_is_ours(result,len(result),ca,len(ca))              # our overlay read back
    assert not api.openpak_store_is_ours(result,len(result),b'other cert',10)   # someone else's CA in 1033
    print('PASS: certificate bounds, duplicate IDs, preservation, unsupported package rejection, overlay recognised')
    stock_root=tmp/'stock-check';(stock_root/'atmosphere').mkdir(parents=True)
    stock_root_bytes=str(stock_root).encode();c.c_char_p.in_dll(api,'openpak_root').value=stock_root_bytes
    sver=c.create_string_buffer(32)
    assert api.openpak_stock_package_check(sver,32)==1 and sver.value==b''      # OPENPAK_STOCK_MISSING
    assert api.openpak_stock_package_check(None,0)==1
    (stock_root/'atmosphere/package3').write_bytes(b'short')
    assert api.openpak_stock_package_check(sver,32)==2 and sver.value==b''      # OPENPAK_STOCK_WRONG_SIZE
    (stock_root/'atmosphere/package3').write_bytes(b'x'*0x800000)
    assert api.openpak_stock_package_check(sver,32)==4 and sver.value==b''      # OPENPAK_STOCK_CUSTOM
    if a.package3:
        (stock_root/'atmosphere/package3').write_bytes(a.package3.read_bytes())
        assert api.openpak_stock_package_check(sver,32)==0 and sver.value==b'1.12.3'
    old122=scratch/'ams-1.12.2/sd/atmosphere/package3'
    if old122.is_file():
        (stock_root/'atmosphere/package3').write_bytes(old122.read_bytes())
        assert api.openpak_stock_package_check(sver,32)==3 and sver.value==b'1.12.2'
    print('PASS: stock Atmosphere package3 preflight check (missing, wrong size, custom, official, outdated)')
    # Custom HOME menu / theme preflight detection (CardsNX, uLaunch, 2on1 UI, NXThemes, overlayDisp).
    hinfo=HomeInfo()
    def detect_home(root_dir):
        rb=str(root_dir).encode();c.c_char_p.in_dll(api,'openpak_root').value=rb
        api.openpak_custom_home_detect(c.byref(hinfo))
        return hinfo.kind,hinfo.name,hinfo.qlaunch_exefs,hinfo.qlaunch_romfs,hinfo.overlay_romfs
    hroot=tmp/'home-stock';(hroot/'atmosphere/contents/0100000000001000/romfs').mkdir(parents=True)
    (hroot/'atmosphere/contents/0100000000001000/romfs_metadata.bin').write_bytes(b'meta')
    assert detect_home(hroot)==(0,b'Stock HOME',False,False,False)               # metadata + empty romfs ignored
    (hroot/'atmosphere/contents/0100000000001000/romfs/lyt').mkdir()
    assert detect_home(hroot)==(1,b'Custom HOME theme',False,True,False)
    (hroot/'switch').mkdir();(hroot/'switch/2on1-installer.nro').write_bytes(b'nro')
    (hroot/'atmosphere/contents/010000000000100c/romfs/lyt').mkdir(parents=True)
    assert detect_home(hroot)==(1,b'2on1 UI',False,True,True)
    hroot2=tmp/'home-ovl';(hroot2/'atmosphere/contents/010000000000100c/romfs.bin').parent.mkdir(parents=True)
    (hroot2/'atmosphere/contents/010000000000100c/romfs.bin').write_bytes(b'bin')
    assert detect_home(hroot2)==(1,b'Custom notification overlay',False,False,True)
    hroot3=tmp/'home-cards';(hroot3/'atmosphere/contents/0100000000001000').mkdir(parents=True)
    (hroot3/'atmosphere/contents/0100000000001000/exefs.nsp').write_bytes(b'nsp')
    assert detect_home(hroot3)==(2,b'Custom HOME menu',True,False,False)
    (hroot3/'switch/NXToggle').mkdir(parents=True)
    assert detect_home(hroot3)==(2,b'CardsNX',True,False,False)
    hroot4=tmp/'home-ulaunch';(hroot4/'atmosphere/contents/0100000000001000/exefs').mkdir(parents=True)
    (hroot4/'atmosphere/contents/0100000000001000/exefs/main').write_bytes(b'main')
    (hroot4/'ulaunch').mkdir()
    assert detect_home(hroot4)==(2,b'uLaunch',True,False,False)
    print('PASS: custom HOME preflight detection (stock, empty romfs, NXThemes, 2on1 UI, overlay, CardsNX, uLaunch)')
    def boot_transform(data):
        out=c.c_void_p();size=c.c_size_t()
        ok=api.openpak_boot_build(data,len(data),c.byref(out),c.byref(size))
        result=c.string_at(out,size.value) if ok else None
        if out:libc.free(out)
        return result
    boot_original=b'[config]\r\nautoboot=4\r\n[CFW]\r\npkg3=atmosphere/package3\r\nemummcforce=1\r\n'
    boot_expected=boot_original.replace(b'pkg3=atmosphere/package3',b'pkg3=atmosphere/package3-openpak')
    assert boot_transform(boot_original)==boot_expected
    assert boot_transform(b'  fss0 = atmosphere/package3  \n')==b'  fss0 = atmosphere/package3-openpak  \n'
    for path in [b'/atmosphere/package3',b'Atmosphere/Package3',b'/ATMOSPHERE/PACKAGE3']:
        assert boot_transform(b'pkg3='+path)==b'pkg3='+path+b'-openpak'
    assert boot_transform(b'pkg3=//atmosphere/package3') is None
    assert boot_transform(b'pkg3=atmosphere/package3'+b' '*65512) is None
    for unsupported in [b'',b'[CFW]\npayload=custom.bin\n',b'pkg3=atmosphere/package3-openpak',b'pkg3=atmosphere/package3\0',b'#pkg3=atmosphere/package3']:
        assert boot_transform(unsupported) is None
    print('PASS: boot-entry selection preserves formatting and rejects unsupported configurations')
    api.openpak_exosphere_blank.restype=c.c_bool;api.openpak_exosphere_blank.argtypes=[c.c_bool,c.c_char_p,c.c_int]
    exo_root=tmp/'exo';(exo_root/'switch/openpak/system').mkdir(parents=True)
    exo_root_bytes=str(exo_root).encode();c.c_char_p.in_dll(api,'openpak_root').value=exo_root_bytes;err=c.create_string_buffer(256)
    exo=exo_root/'exosphere.ini';prev=exo_root/'switch/openpak/system/exosphere.previous'
    assert api.openpak_exosphere_blank(False,err,256) and not exo.exists()          # no file, enable: nothing to do
    assert api.openpak_exosphere_blank(True,err,256),err.value                       # no file, disable: created
    assert exo.read_bytes()==b'[exosphere]\nblank_prodinfo_emummc=1\n'
    exo.write_bytes(b'[exosphere]\r\ndebugmode=1\r\nblank_prodinfo_sysmmc=1\r\nblank_prodinfo_emummc=1\r\nlog_port=0\r\n')
    assert api.openpak_exosphere_blank(False,err,256),err.value                      # enable clears it in place
    assert exo.read_bytes()==b'[exosphere]\r\ndebugmode=1\r\nblank_prodinfo_sysmmc=1\r\nblank_prodinfo_emummc=0\r\nlog_port=0\r\n'
    assert prev.read_bytes().endswith(b'emummc=1\r\nlog_port=0\r\n')
    before=exo.read_bytes();assert api.openpak_exosphere_blank(False,err,256) and exo.read_bytes()==before   # idempotent
    assert api.openpak_exosphere_blank(True,err,256),err.value                       # disable sets it back
    assert exo.read_bytes()==before.replace(b'emummc=0',b'emummc=1')
    exo.write_bytes(b'[exosphere]\ndebugmode=1\n[other]\nx=1\n')                    # key missing: inserted
    assert api.openpak_exosphere_blank(True,err,256),err.value
    assert exo.read_bytes()==b'[exosphere]\nblank_prodinfo_emummc=1\ndebugmode=1\n[other]\nx=1\n'
    print('PASS: exosphere blank_prodinfo_emummc: enable clears, disable sets, missing key inserted, sysmmc untouched, backup kept')
    # The overlay guard, without needing a real package3: whose store is on the card.
    import os
    os.chdir(repo)   # ASSET is romfs/ca.der, relative to the repository
    api.openpak_store_file_is_ours.restype=c.c_bool;api.openpak_store_file_is_ours.argtypes=[]
    guard=tmp/'guard';overlay=guard/'atmosphere/contents/0100000000000800/romfs/ssl_TrustedCerts.bdf'
    overlay.parent.mkdir(parents=True)
    # Keep the bytes alive: openpak_root holds a pointer into this object, not a copy.
    guard_bytes=str(guard).encode();c.c_char_p.in_dll(api,'openpak_root').value=guard_bytes
    # Exercise the actual release files without needing a console dump.
    api.rewards_install.restype=api.rewards_remove.restype=c.c_bool
    rewards=guard/'atmosphere/contents/0100000000001048'
    stage=guard/'switch/openpak/system/rewards-stage'
    assert api.rewards_install() and not stage.exists()
    for live,asset in [('exefs.nsp','openpak-rewards.nsp'),('romfs.bin','openpak-rewards-romfs.bin')]:
        assert (rewards/live).read_bytes()==(repo/'romfs/system'/asset).read_bytes()
    marker=rewards/'openpak-rewards.managed'
    assert marker.exists() and api.rewards_install()
    (rewards/'custom').touch()
    assert api.rewards_remove() and marker.exists()
    (rewards/'custom').unlink()
    assert api.rewards_remove() and not rewards.exists()
    rewards.mkdir()
    (rewards/'exefs.nsp').write_bytes(b'other applet')
    assert api.rewards_install() and api.rewards_remove()
    assert (rewards/'exefs.nsp').read_bytes()==b'other applet' and not marker.exists()
    (rewards/'exefs.nsp').unlink();rewards.rmdir()
    bad=tmp/'broken-rewards/romfs/system'
    bad.mkdir(parents=True)
    (bad/'openpak-rewards.nsp').write_bytes((repo/'romfs/system/openpak-rewards.nsp').read_bytes())
    (bad/'openpak-rewards-romfs.bin').write_bytes(b'corrupt')
    os.chdir(bad.parent.parent)
    try:
        assert not api.rewards_install() and not rewards.exists() and not stage.exists()
    finally:
        os.chdir(repo)
    assert api.rewards_install()
    rewards.rename(stage)
    assert api.rewards_install() and marker.exists()
    (rewards/'exefs.nsp').write_bytes(b'modified')
    assert api.rewards_remove() and (rewards/'exefs.nsp').read_bytes()==b'modified'
    print('PASS: Rewards installation, retry, removal, corrupted assets and foreign applets')
    real_ca=(repo/'romfs/ca.der').read_bytes()
    assert api.openpak_store_file_is_ours()                                     # nothing there to preserve
    ours=transform_with(source,real_ca)
    overlay.write_bytes(ours);assert api.openpak_store_file_is_ours()           # what this build writes
    overlay.write_bytes(ours+b'\0\0\0\0');assert api.openpak_store_file_is_ours()  # our CA, another layout
    overlay.write_bytes(source);assert not api.openpak_store_file_is_ours()     # the stock store
    overlay.write_bytes(b'somebody else');assert not api.openpak_store_file_is_ours()
    print('PASS: overlay ownership: ours in any layout or absent yields, a store we did not write is kept')
    # A Loader in /atmosphere/kips is loaded by fusee ahead of OpenPak's: named, never touched.
    api.openpak_loader_override.restype=c.c_bool;api.openpak_loader_override.argtypes=[c.c_char_p,c.c_int]
    kroot=tmp/'kips';kroot_bytes=str(kroot).encode();c.c_char_p.in_dll(api,'openpak_root').value=kroot_bytes
    name=c.create_string_buffer(64);kips=kroot/'atmosphere/kips'
    assert not api.openpak_loader_override(name,64)                             # no kips folder
    kips.mkdir(parents=True);assert not api.openpak_loader_override(name,64)    # an empty one
    (kips/'hoc.txt').write_bytes(loader);(kips/'other.kip').write_bytes(kip)   # wrong name; not a Loader
    (kips/'short.kip1').write_bytes(loader[:-1])                                # fusee rejects the size
    assert not api.openpak_loader_override(name,64)
    if a.hoc_loader:
        external = kips/'hoc.kip'
        candidate = a.hoc_loader.read_bytes()
        external.write_bytes(candidate)
        assert api.openpak_loader_override(name,64) and name.value == b'hoc.kip'
        assert external.read_bytes() == candidate
        external.unlink()
        assert not api.openpak_loader_override(name,64)
        print('PASS: experimental HOC override detected, preserved and removable')
    (kips/'hoc.kip').write_bytes(loader)
    assert api.openpak_loader_override(name,64) and name.value==b'hoc.kip'
    assert (kips/'hoc.kip').read_bytes()==loader
    (kips/'hoc.kip').rename(kips/'hoc.kip1');assert api.openpak_loader_override(name,64) and name.value==b'hoc.kip1'
    print('PASS: a Loader override in /atmosphere/kips is found the way fusee finds it, and left alone')
    # The Album opens the Album; hbmenu while R is held (override_config.ini, [hbl_config]).
    api.openpak_album_build.restype=c.c_int
    api.openpak_album_build.argtypes=[c.c_char_p,c.c_size_t,c.POINTER(c.c_void_p),c.POINTER(c.c_size_t)]
    api.openpak_album_install.restype=api.openpak_album_remove.restype=c.c_bool
    api.openpak_album_install.argtypes=api.openpak_album_remove.argtypes=[c.c_char_p,c.c_int]
    def album(data):
        out=c.c_void_p();size=c.c_size_t()
        r=api.openpak_album_build(data,len(data) if data is not None else 0,c.byref(out),c.byref(size))
        result=c.string_at(out,size.value) if r==1 else r
        if out:libc.free(out)
        return result
    created=b'[hbl_config]\nprogram_id_0=010000000000100D\noverride_key_0=R\n'
    # Atmosphère 1.11.2's config_templates/override_config.ini, as a user would copy it in.
    template=(b'[hbl_config]\n; Program Specific Config\n; Up to 8 program-specific configurations can be set.\n'
              b'; program_id_0=010000000000100D\n; override_address_space=39_bit\n; override_key_0=!R\n\n'
              b'; override_any_app=true\n; override_any_app_key=R\n; path=atmosphere/hbl.nsp\n\n'
              b'[default_config]\n; override_key=!L\n; cheat_enable_key=!L')
    assert album(None)==created
    assert album(template)==template.replace(b'hbl.nsp\n\n',b'hbl.nsp\noverride_key_0=R\n\n')
    crlf=b'; mine\r\n[default_config]\r\noverride_key=!L\r\n[HBL_Config]\r\npath=/x/hbl.nsp\r\noverride_key_0 = !R ; hbmenu\r\noverride_any_app=false\r\n'
    assert album(crlf)==crlf.replace(b'= !R ;',b'= R ;')                                  # in place, comment and CRLF kept
    assert album(b'[default_config]\r\noverride_key=!L')==b'[default_config]\r\noverride_key=!L\r\n[hbl_config]\r\noverride_key_0=R\r\n'
    assert album(b'')==b'[hbl_config]\noverride_key_0=R\n'
    assert album(b'[hbl_config]\nprogram_id=0x010000000000100d\noverride_key: !r\n')==b'[hbl_config]\nprogram_id=0x010000000000100d\noverride_key: R\n'
    assert album(b'[hbl_config]\noverride_key_0=!L\noverride_key_0=!R\n')==b'[hbl_config]\noverride_key_0=!L\noverride_key_0=R\n'   # the last one counts
    assert album(b'[hbl_config]\noverride_key_0=!R\n  R\n')==0                         # a continuation is the value
    assert album(created)==0 and album(b'[hbl_config]\noverride_key_0=r\n')==0
    for foreign in [b'[hbl_config]\nprogram_id_0=0100000000001000\n',               # another title is hbl's
                    b'[hbl_config]\nprogram_id_0=0100000000001000\noverride_key_0=R\n',
                    b'[hbl_config]\noverride_key_0=!L\n',b'[hbl_config]\noverride_key=ZR\n',b'[hbl_config]\noverride_key_0=\n',
                    b'[hbl_config]\noverride_key_0=!R;x\n',                         # no space: part of the value
                    b'[hbl_config]\nprogram_id_3=010000000000100D\n',                # the Album from another slot
                    b'[hbl_config]\n\n  [default_config]\n',                         # would continue our line
                    b'[hbl_config]\nkey\0\n']:
        assert album(foreign)==-1,foreign
    # An indented line after a value continues it: still [hbl_config], so ours goes after it.
    assert album(b'[hbl_config]\nx=1\n\n  [default_config]\n')==b'[hbl_config]\nx=1\n\n  [default_config]\noverride_key_0=R\n'
    assert album(b'[hbl_config]\n; program_id_0=0100000000001000\n[other]\nprogram_id_0=0\n')==\
        b'[hbl_config]\n; program_id_0=0100000000001000\noverride_key_0=R\n[other]\nprogram_id_0=0\n'
    aroot=tmp/'album';astate=aroot/'switch/openpak/system';astate.mkdir(parents=True)
    aroot_bytes=str(aroot).encode();c.c_char_p.in_dll(api,'openpak_root').value=aroot_bytes
    ini=aroot/'atmosphere/config/override_config.ini';previous=Path(str(ini)+'.openpak-previous')
    note=c.create_string_buffer(160)
    def records():
        return sorted(p.name for p in astate.glob('album.*'))
    # No file: created, and disable deletes it.
    assert api.openpak_album_install(note,160),note.value
    assert ini.read_bytes()==created and records()==['album.absent','album.managed'] and note.value==b''
    st=ini.stat();assert api.openpak_album_install(note,160)                          # re-apply: not rewritten
    assert ini.stat().st_ino==st.st_ino and ini.stat().st_mtime_ns==st.st_mtime_ns
    assert api.openpak_album_remove(note,160),note.value
    assert not ini.exists() and records()==[] and ini.parent.is_dir()
    # The record lost while on: a file exactly as OpenPak creates it is still OpenPak's.
    assert api.openpak_album_install(note,160);[p.unlink() for p in astate.glob('album.*')]
    assert api.openpak_album_install(note,160) and records()==['album.absent','album.managed']
    assert api.openpak_album_remove(note,160) and not ini.exists()
    # The user's file, other sections and comments kept byte for byte; disable puts it back.
    for original in [template,crlf]:
        ini.write_bytes(original)
        assert api.openpak_album_install(note,160),note.value
        assert ini.read_bytes()==album(original) and (astate/'album.original').read_bytes()==original
        before=ini.read_bytes();assert api.openpak_album_install(note,160) and ini.read_bytes()==before
        # Power lost mid-write: the file is the .openpak-previous copy; both directions recover.
        ini.rename(previous)
        assert api.openpak_album_install(note,160),note.value
        assert ini.read_bytes()==before and not previous.exists()
        ini.rename(previous)
        assert api.openpak_album_remove(note,160),note.value
        assert ini.read_bytes()==original and not previous.exists() and records()==[]
    # Already R and the user's: nothing written, nothing recorded, nothing to undo.
    ini.write_bytes(b'[hbl_config]\r\noverride_key_0=R\r\n');st=ini.stat()
    assert api.openpak_album_install(note,160) and records()==[]
    assert api.openpak_album_remove(note,160) and ini.stat().st_mtime_ns==st.st_mtime_ns
    # Somebody else's hbl setup: kept, said so, Enable not failed by it.
    for foreign in [b'[hbl_config]\nprogram_id_0=0100000000001000\n',b'[hbl_config]\noverride_key_0=!ZL\n']:
        ini.write_bytes(foreign)
        assert not api.openpak_album_install(note,160)
        assert note.value==b'Album left as it is: override_config.ini has its own Homebrew Menu setup.',note.value
        assert ini.read_bytes()==foreign and records()==[]
        assert api.openpak_album_remove(note,160) and ini.read_bytes()==foreign
    # Changed after OpenPak edited it: whoever changed it keeps it, and the original stays saved.
    ini.write_bytes(template);assert api.openpak_album_install(note,160)
    ini.write_bytes(album(template)+b'\n[default_config]\noverride_key=!R\n')         # still Album/R: fine
    assert api.openpak_album_install(note,160) and note.value==b''
    ini.write_bytes(template)                                                          # the user put !R back
    ini.write_bytes(template.replace(b'; override_key_0=!R',b'override_key_0=!L'))
    assert not api.openpak_album_install(note,160)
    assert note.value==b'Album left as it is: override_config.ini changed after OpenPak edited it.'
    assert not api.openpak_album_remove(note,160) and b'left as it is' in note.value
    assert (astate/'album.original').read_bytes()==template
    ini.write_bytes(album(template))                                                   # back to what we wrote
    assert api.openpak_album_remove(note,160) and ini.read_bytes()==template and records()==[]
    print('PASS: Album: absent/default/other sections kept, own file re-applied, foreign hbl setup kept and noted, '
          'disable restores bytes or deletes, interrupted writes recovered')
    # openpak-fetchd (the boot2 hosts updater): installed with the hosts files, removed with nothing left.
    import os,re,time
    api.openpak_fetchd_install.restype=api.openpak_fetchd_remove.restype=api.openpak_fetchd_active.restype=c.c_bool
    api.openpak_fetchd_install.argtypes=api.openpak_fetchd_remove.argtypes=[c.c_char_p,c.c_int]
    api.openpak_online_badges_enabled.restype=api.openpak_online_badges_set.restype=c.c_bool
    api.openpak_online_badges_enabled.argtypes=[]
    api.openpak_online_badges_set.argtypes=[c.c_bool]
    asset=(repo/'romfs/system/openpak-fetchd.nsp').read_bytes()
    recorded=re.search(r'OPENPAK_FETCHD_SHA256 "([0-9a-f]{64})"',(repo/'source/fetchd_asset.h').read_text()).group(1)
    assert hashlib.sha256(asset).hexdigest()==recorded,'romfs/system/openpak-fetchd.nsp is not the binary fetchd_asset.h records: run tools/build-fetchd.sh'
    assert asset[:4]==b'PFS0'
    froot=tmp/'fetchd';fbytes=str(froot).encode();c.c_char_p.in_dll(api,'openpak_root').value=fbytes
    atm=froot/'atmosphere';title=atm/'contents/01FE000000000F00'
    def tree():
        return sorted(str(p.relative_to(froot)) for p in froot.rglob('*'))
    installed=['atmosphere','atmosphere/contents','atmosphere/contents/01FE000000000F00','atmosphere/contents/01FE000000000F00/exefs.nsp',
               'atmosphere/contents/01FE000000000F00/flags','atmosphere/contents/01FE000000000F00/flags/boot2.flag','atmosphere/openpak-fetchd.auto']
    # A console with its own atmosphere files: they must survive a full install and removal.
    (atm/'hosts').mkdir(parents=True);(atm/'config').mkdir()
    (atm/'hosts/default.txt').write_bytes(b'# OpenPak begin\n1.2.3.4 a.example\n# OpenPak end\n');(atm/'config/system_settings.ini').write_bytes(b'[x]\n')
    (atm/'contents/0100000000000800').mkdir(parents=True);(atm/'contents/0100000000000800/keep').write_bytes(b'k')
    keep=tree()
    assert api.openpak_fetchd_remove(note,160) and note.value==b'' and tree()==keep         # nothing there: nothing done
    os.chdir(repo)
    assert api.openpak_fetchd_install(note,160),note.value
    assert note.value==b'' and sorted(set(tree())-set(keep))==installed[2:],sorted(set(tree())-set(keep))
    assert (title/'exefs.nsp').read_bytes()==asset and (title/'flags/boot2.flag').read_bytes()==b'' and (atm/'openpak-fetchd.auto').exists()
    assert not any(n.endswith(('.openpak-new','.openpak-previous')) for n in tree())
    assert (atm/'hosts/default.txt').read_bytes().startswith(b'# OpenPak begin')           # the hosts files are not its to touch
    st=(title/'exefs.nsp').stat();assert api.openpak_fetchd_install(note,160)                # re-apply: not rewritten
    assert (title/'exefs.nsp').stat().st_ino==st.st_ino and (title/'exefs.nsp').stat().st_mtime_ns==st.st_mtime_ns
    # Stale or foreign binary in place: replaced by the recorded one; a stop file would end it at once, so it goes.
    (title/'exefs.nsp').write_bytes(b'PFS0old');(atm/'openpak-fetchd.stop').write_bytes(b'')
    assert api.openpak_fetchd_install(note,160) and (title/'exefs.nsp').read_bytes()==asset and not (atm/'openpak-fetchd.stop').exists()
    # Interrupted replace (power lost between the two renames): recovered, not duplicated.
    (title/'exefs.nsp').rename(title/'exefs.nsp.openpak-previous')
    assert api.openpak_fetchd_install(note,160) and (title/'exefs.nsp').read_bytes()==asset and not (title/'exefs.nsp.openpak-previous').exists()
    # Activity: only an armed install whose log was touched in the last 12 hours counts.
    log=atm/'openpak-fetchd.log'
    assert not api.openpak_fetchd_active()
    log.write_bytes(b'cycle\n');assert api.openpak_fetchd_active()
    old=time.time()-13*3600;os.utime(log,(old,old));assert not api.openpak_fetchd_active()
    os.utime(log);(atm/'openpak-fetchd.stop').write_bytes(b'');assert not api.openpak_fetchd_active();(atm/'openpak-fetchd.stop').unlink()
    (atm/'openpak-fetchd.auto').unlink();assert not api.openpak_fetchd_active()
    (atm/'openpak-fetchd.auto').write_bytes(b'');assert api.openpak_fetchd_active()
    assert api.openpak_online_badges_enabled()
    assert api.openpak_online_badges_set(False) and not api.openpak_online_badges_enabled() and (atm/'openpak-fetchd.nobadges').exists()
    assert api.openpak_online_badges_set(True) and api.openpak_online_badges_enabled() and not (atm/'openpak-fetchd.nobadges').exists()
    assert api.openpak_online_badges_set(False)
    # Everything fetchd and its debugging leave behind, then removal: only the console's own files remain.
    for junk in ['openpak-fetchd.enable','openpak-fetchd.write','openpak-fetchd.dry','openpak-fetchd.running','openpak-fetchd.stop',
                 'openpak-fetchd.stage','openpak-fetchd.delay','openpak-fetchd.log.1','hosts/default.txt.openpak-prev',
                 'hosts/emummc.txt.openpak-prev','hosts/default.txt.openpak-tmp','openpak-fetchd/ceiling.version','openpak-fetchd/dry-block.txt']:
        (atm/junk).parent.mkdir(exist_ok=True);(atm/junk).write_bytes(b'x')
    (title/'exefs.nsp.openpak-new').write_bytes(b'x');(atm/'openpak-fetchd.reloadtest').write_bytes(b'')
    assert api.openpak_fetchd_remove(note,160),note.value
    assert note.value==b'' and tree()==keep,sorted(set(tree())^set(keep))
    assert (atm/'hosts/default.txt').exists() and (atm/'config/system_settings.ini').exists() and not title.exists()
    assert api.openpak_fetchd_remove(note,160) and tree()==keep                              # idempotent
    # A binary that is not the recorded one is refused with nothing written (fresh install leaves no trace).
    # ASSET is relative to the working directory: a scratch romfs, never the repository's file.
    shipped=tmp/'fetchd-assets/romfs/system/openpak-fetchd.nsp';shipped.parent.mkdir(parents=True);shipped.write_bytes(asset);os.chdir(tmp/'fetchd-assets')
    try:
        shipped.write_bytes(asset+b'x')
        assert not api.openpak_fetchd_install(note,160) and b'does not match its recorded hash' in note.value
        assert tree()==keep
        # Upgrade over an installed one: refused too, and the installed files are not touched.
        shipped.write_bytes(asset);assert api.openpak_fetchd_install(note,160)
        shipped.write_bytes(b'PFS0'+b'\0'*40);before=tree()
        assert not api.openpak_fetchd_install(note,160) and tree()==before and (title/'exefs.nsp').read_bytes()==asset
        shipped.unlink()
        assert not api.openpak_fetchd_install(note,160) and tree()==before
    finally:
        os.chdir(repo)
    assert api.openpak_fetchd_remove(note,160) and tree()==keep
    # No room to create the files: reported, and a fresh install is rolled back to nothing.
    os.chmod(atm/'contents',0o500)
    try:
        if os.geteuid()!=0:
            assert not api.openpak_fetchd_install(note,160) and note.value.endswith(b'redirects stay as selected.'),note.value
            os.chmod(atm/'contents',0o700);assert tree()==keep or not title.exists()
    finally:
        os.chmod(atm/'contents',0o700)
    api.openpak_fetchd_remove(note,160)
    print('PASS: openpak-fetchd: install writes exefs.nsp, boot2.flag and the .auto gate and nothing else; re-apply, stale binary and '
          'interrupted replace recovered; a binary off the recorded hash is refused untouched; removal leaves only the console\'s own files')
    if not a.package3:
        print('SKIP: real-package build, install and upgrade (no --package3, none in the workspace)')
    if a.package3:
        original=a.package3.resolve().read_bytes();os.chdir(repo)
        def build(with_store,l=loader,f=fusee):
            b=c.create_string_buffer(original,len(original))
            ok=api.openpak_package_build(b,len(original),kip,len(kip),l if with_store else None,len(l) if with_store else 0,
                                         f if with_store else None,len(f) if with_store else 0)
            return b.raw[:len(original)] if ok else None
        # A near-identical build must fail before any bytes are rewritten.
        changed=c.create_string_buffer(original,len(original))
        changed[-1]=bytes([original[-1]^1])
        before=changed.raw
        assert not api.openpak_package_build(changed,len(original),kip,len(kip),loader,len(loader),fusee,len(fusee))
        assert changed.raw==before
        previous,store=build(False),build(True)
        assert previous and store, 'expected official Atmosphere 1.12.3 build 5a18bc2f0'
        assert hashlib.sha256(previous).hexdigest()==PREVIOUS_SHA, hashlib.sha256(previous).hexdigest()
        assert hashlib.sha256(store).hexdigest()==STORE_SHA, hashlib.sha256(store).hexdigest()
        if a.store_package3:
            assert store==a.store_package3.read_bytes(),'store package differs from the one that booted'
        else:
            print('SKIP: byte comparison with package3-openpak-store (no --store-package3, none in the workspace)')
        # Strict inputs: the wrong component in either slot, or only half of store trust, builds nothing.
        renamed=bytearray(loader);renamed[4:10]=b'Lodder'
        other_id=bytearray(loader);other_id[0x10]=2
        grown=bytes(loader)+b'\0'                                                # size no longer the header's
        for l,f in [(bytes(renamed),fusee),(bytes(other_id),fusee),(grown,fusee),(kip,fusee),
                    (loader,fusee+b'\0'*(0x20001-len(fusee))),(loader,b'\0'*len(fusee)),(loader,fusee[:0x80])]:
            assert build(True,l,f) is None
        b=c.create_string_buffer(original,len(original))
        assert not api.openpak_package_build(b,len(original),kip,len(kip),loader,len(loader),None,0)
        assert not api.openpak_package_build(b,len(original),kip,len(kip),None,0,fusee,len(fusee))
        assert b.raw[:len(original)]==original
        print('PASS: store package = %s…, previous build = %s…, bad Loader/fusee refused, base untouched'
              %(STORE_SHA[:8],PREVIOUS_SHA[:8]))
        # Run the same ordering as the three menu choices on an isolated SD.
        hroot=tmp/'hoc-card'
        hb=str(hroot).encode()
        c.c_char_p.in_dll(api,'openpak_root').value=hb
        hstate=hroot/'switch/openpak/system'
        hstate.mkdir(parents=True)
        (hstate/'source.bdf').write_bytes(source)
        card=hroot/'atmosphere'
        (card/'kips').mkdir(parents=True)
        hpkg=card/'package3'
        hboot=hroot/'bootloader/hekate_ipl.ini'
        hboot.parent.mkdir()
        hboot.write_bytes(boot_original)
        (hroot/'emuMMC').mkdir()
        (hroot/'emuMMC/emummc.ini').write_bytes(b'[emummc]\nenabled=1\n')
        profile=hroot/'config/sys-clk/config.ini'
        profile.parent.mkdir(parents=True)
        profile.write_bytes(b'profile')
        title=card/'contents/00FF0000636C6BFF'
        title.mkdir(parents=True)
        hloader=card/'kips/hoc.kip'
        hclock=title/'exefs.nsp'
        hflag=title/'flags/boot2.flag'
        hdir=hstate/'hoc'
        hcopy=hdir/'boot/hoc.kip'
        herr=c.create_string_buffer(256)
        for func in [api.openpak_hoc_begin,api.openpak_hoc_finish]:
            func.restype=c.c_bool
            func.argtypes=[c.c_bool,c.c_char_p,c.c_int]
        for func in [api.openpak_hoc_active,api.openpak_hoc_accepted,api.openpak_hoc_recover]:
            func.restype=c.c_bool
            func.argtypes=[]
        def begin(enable):
            herr.value=b''
            return api.openpak_hoc_begin(enable,herr,256)
        def finish(success):
            return api.openpak_hoc_finish(success,herr,256)
        def mode(hoc,nintendo=False):
            assert begin(hoc),herr.value
            apply=api.openpak_system_remove if nintendo else api.openpak_system_install
            assert finish(apply(herr,256)),herr.value
            assert api.openpak_hoc_active()==hoc
            assert profile.read_bytes()==b'profile'
        hpkg.write_bytes(b'incompatible')
        assert not begin(True) and not hdir.exists()
        hpkg.write_bytes(original)
        emu=c.c_bool.in_dll(api,'openpak_test_emummc')
        emu.value=True
        (card/'kips/other.kip').write_bytes(loader)
        assert not begin(True) and not hdir.exists()
        (card/'kips/other.kip').unlink()
        # Use the same offline donor route a user with a non-booting KIP needs.
        class Preview(c.Structure):
            _fields_=[('path',c.c_char_p),('build',c.c_char_p),('digest',c.c_ubyte*32),
                      ('timing',c.c_uint),('voltage',c.c_uint),('uv',c.c_uint),
                      ('other',c.c_uint),('valid',c.c_bool)]
        preview=Preview()
        scan=api.openpak_hoc_preview
        scan.argtypes=[c.POINTER(Preview)]
        scan.restype=c.c_bool
        migrate=api.openpak_hoc_begin_import
        migrate.argtypes=[c.c_bool,c.POINTER(Preview),c.c_char_p,c.c_int]
        migrate.restype=c.c_bool
        def transfer():
            herr.value=b''
            return migrate(True,preview,herr,256)
        assert not scan(preview)
        bundled=(repo/'romfs/hoc/hoc.kip').read_bytes()
        dest=bundled.index(b'CUST')
        offline=hroot/'switch/openpak/hoc-import.kip'
        donors=[repo/'romfs/hoc/hoc.kip']
        if os.getenv('HOC_RELEASE_DIR'):
            donors.extend(Path(os.environ['HOC_RELEASE_DIR'])/(v+'.kip')
                          for v in ('2.5.0','2.5.1','2.6.0-rel','2.6.1','2.6.2'))
        for donor in donors:
            data=bytearray(donor.read_bytes())
            offset=data.index(b'CUST')
            for idx,value in ((11,3),(20,2),(4,1200000),(40,1),(54,-10),(82,720)):
                struct.pack_into('<i',data,offset+4*idx,value)
            offline.write_bytes(data)
            assert scan(preview) and preview.valid and preview.timing==2 and preview.uv==2,donor
            assert preview.voltage>=2
            data[offset+44]=4
            offline.write_bytes(data)
            assert not transfer() and not hloader.exists()
            assert scan(preview) and transfer(),herr.value
            expected=bundled[:dest+12]+data[offset+12:offset+424]+bundled[dest+424:]
            assert hloader.read_bytes()==hcopy.read_bytes()==expected
            assert api.openpak_hoc_recover() and not hloader.exists()
            assert transfer() and finish(True) and api.openpak_hoc_active()
            assert begin(True) and finish(True) and hcopy.read_bytes()==expected
            assert begin(False) and api.openpak_hoc_recover() and api.openpak_hoc_active()
            marker=hdir/'active'
            record=marker.read_bytes()
            for pos in (0,dest+44):
                changed=bytearray(expected)
                changed[pos]^=1
                hcopy.write_bytes(changed)
                assert not api.openpak_hoc_active() and not begin(False)
                if pos==0:
                    marker.write_bytes(record[:1]+hashlib.sha256(changed).digest())
                    hloader.write_bytes(changed)
                    assert not api.openpak_hoc_active()
                    hloader.write_bytes(expected)
                    marker.write_bytes(record)
                hcopy.write_bytes(expected)
            assert begin(False) and finish(True) and offline.read_bytes()==data
            assert profile.read_bytes()==b'profile'
        for pos in (0,dest+4,dest+44,dest+424):
            bad=bytearray(bundled)
            bad[pos]^=255
            offline.write_bytes(bad)
            assert scan(preview) and not preview.valid and not transfer()
        offline.unlink()
        hloader.write_bytes(data)
        assert scan(preview) and preview.valid and transfer() and not finish(False)
        assert hloader.read_bytes()==data
        assert transfer() and finish(True) and begin(False) and finish(True)
        parked=hdir/'hoc.kip.original'
        assert parked.read_bytes()==data and scan(preview) and preview.valid
        assert transfer() and finish(True) and begin(False) and finish(True)
        assert parked.read_bytes()==data
        parked.unlink()
        (hdir/'accepted-1').unlink()
        print('PASS: HOC tuning import, %d builds, stale preview, validation, integrity and recovery'%len(donors))
        hloader.write_bytes(b'original KIP')
        hclock.write_bytes(b'prior clock')
        hflag.parent.mkdir(exist_ok=True)
        hflag.write_bytes(b'flag')
        old={f:f.read_bytes() for f in (hloader,hclock,hflag)}
        assert begin(False) and finish(True) and all(f.read_bytes()==v for f,v in old.items())
        assert not api.openpak_hoc_accepted()
        assert begin(True) and not finish(False)
        assert all(f.read_bytes()==v for f,v in old.items()) and not hcopy.exists()
        assert begin(True) and api.openpak_hoc_recover()
        assert all(f.read_bytes()==v for f,v in old.items()) and not api.openpak_hoc_accepted()
        hboot.write_bytes(boot_original+b'kip1=atmosphere/kips/hoc.kip\r\n')
        assert begin(True) and not finish(api.openpak_system_install(herr,256))
        assert all(f.read_bytes()==v for f,v in old.items())
        hboot.write_bytes(boot_original)
        mode(True)
        assert api.openpak_hoc_accepted()
        assert hcopy.read_bytes()==hloader.read_bytes()==(repo/'romfs/hoc/hoc.kip').read_bytes()
        assert hclock.read_bytes()==(repo/'romfs/hoc/hoc-clk.nsp').read_bytes()
        assert hflag.read_bytes()==b''
        for f,v in old.items():assert (hdir/(f.name+'.original')).read_bytes()==v
        hline=b'kip1=switch/openpak/system/hoc/boot/*\r\n'
        hgot=hboot.read_bytes()
        assert hgot.startswith(boot_original) and b'# OpenPak start\r\n[OpenPak (emuMMC)]\r\n' in hgot and hgot.count(hline)==1
        assert b'kip1=switch/openpak/system/hoc/boot/*\n' in (hroot/'bootloader/ini/openpak.ini').read_bytes()
        mode(True)
        assert hboot.read_bytes().count(hline)==1
        assert begin(False) and not finish(False) and api.openpak_hoc_active()
        assert begin(False) and api.openpak_hoc_recover() and api.openpak_hoc_active()
        hclock.write_bytes(b'edited')
        assert not begin(False) and hclock.read_bytes()==b'edited' and hflag.exists()
        hclock.write_bytes((repo/'romfs/hoc/hoc-clk.nsp').read_bytes())
        mode(False)
        assert hboot.read_bytes().startswith(boot_original) and hline not in hboot.read_bytes()
        assert not any(f.exists() for f in (*old,hcopy))
        mode(True)
        emu.value=False  # recovery remains available
        mode(False,True)
        emu.value=True
        assert hboot.read_bytes()==boot_original and not any(f.exists() for f in (*old,hcopy))
        assert api.openpak_hoc_accepted()
        for f,v in old.items():assert (hdir/(f.name+'.original')).read_bytes()==v
        mixed=(boot_original+b'[Stock]\nfss0=atmosphere/package3\nstock=1\n'
               b'[Sys]\npkg3=atmosphere/package3\nemummc_force_disable=1\n')
        hboot.write_bytes(mixed)
        mode(True)
        assert hboot.read_bytes().startswith(mixed) and hboot.read_bytes().count(hline)==1
        mode(False,True)
        assert hboot.read_bytes()==mixed
        # sysMMC: appended [OpenPak (sysMMC)] carries HOC kip1 without touching any user entry (even when no sysMMC entry existed before).
        emu.value=False
        hboot.write_bytes(boot_original)
        mode(True)
        sys_got=hboot.read_bytes()
        assert sys_got.startswith(boot_original) and b'[OpenPak (sysMMC)]\r\npkg3=atmosphere/package3-openpak\r\nemummc_force_disable=1\r\nkip1=switch/openpak/system/hoc/boot/*\r\n' in sys_got
        mode(False,True)
        assert hboot.read_bytes()==boot_original
        emu.value=True
        bad=tmp/'bad-hoc/romfs/hoc'
        bad.mkdir(parents=True)
        (bad/'hoc.kip').write_bytes(b'damaged')
        os.chdir(tmp/'bad-hoc')
        try:assert not begin(True) and not hloader.exists()
        finally:os.chdir(repo)
        print('PASS: HOC assets, compatibility, conflicts, prior files, profiles, rollback, recovery and all three boot modes')
        for existing in [None,b'existing user overlay']:
            root=tmp/('absent' if existing is None else 'existing');state=root/'switch/openpak/system'
            state.mkdir(parents=True);(state/'source.bdf').write_bytes(source)
            package=root/'atmosphere/package3';package.parent.mkdir();package.write_bytes(original)
            original_stat=package.stat()
            alternate=root/'atmosphere/package3-openpak'
            boot=root/'bootloader/hekate_ipl.ini';boot.parent.mkdir();boot.write_bytes(boot_original)
            overlay=root/'atmosphere/contents/0100000000000800/romfs/ssl_TrustedCerts.bdf'
            if existing is not None:overlay.parent.mkdir(parents=True);overlay.write_bytes(existing)
            root_bytes=str(root).encode();c.c_char_p.in_dll(api,'openpak_root').value=root_bytes
            err=c.create_string_buffer(256)
            for data,reason in [(b'short',b'Wrong'),(original[:-1]+bytes([original[-1]^1]),b'Unknown')]:
                package.write_bytes(data)
                assert not api.openpak_system_install(err,256) and reason in err.value,err.value
                assert not alternate.exists() and boot.read_bytes()==boot_original
            old=scratch/'ams-1.12.2/sd/atmosphere/package3'
            if old.is_file():
                package.write_bytes(old.read_bytes())
                assert not api.openpak_system_install(err,256) and b'1.12.2 on SD' in err.value,err.value
            package.write_bytes(original)
            original_stat=package.stat()
            api.openpak_set_boot_mode(0) # OPENPAK_BOOT_LAUNCH_ONLY
            api.openpak_set_boot_mmc(-1)
            # Missing hekate_ipl.ini: succeeds in More configs mode without creating hekate_ipl.ini,
            # and succeeds in Launch mode by creating a minimal hekate_ipl.ini with [OpenPak (emuMMC)].
            boot.unlink()
            assert api.openpak_hekate_autoboot_status()==-1
            api.openpak_set_boot_mode(2) # OPENPAK_BOOT_MORE_CONFIGS
            assert api.openpak_system_install(err,256),err.value
            assert not boot.exists() and (root/'bootloader/ini/openpak.ini').exists()
            assert api.openpak_saved_boot_mode()==2
            assert api.openpak_system_remove(err,256),err.value
            # Launch-only mode with existing hekate_ipl.ini: appends marked OpenPak block, never touches user entries or Auto Boot.
            api.openpak_set_boot_mode(0)
            boot.write_bytes(boot_original)
            assert api.openpak_hekate_autoboot_status()==1
            assert api.openpak_system_install(err,256),err.value
            appended=boot.read_bytes()
            assert appended.startswith(boot_original) and b'# OpenPak start\r\n[OpenPak (emuMMC)]\r\npkg3=atmosphere/package3-openpak\r\nemummcforce=1\r\n# OpenPak end\r\n' in appended
            assert package.read_bytes()==original and api.openpak_saved_boot_mode()==0
            patched=alternate.read_bytes();assert patched==store
            alternate_stat=alternate.stat()
            assert api.openpak_system_install(err,256),err.value
            assert boot.read_bytes()==appended
            assert alternate.stat().st_mtime_ns==alternate_stat.st_mtime_ns
            assert alternate.stat().st_ino==alternate_stat.st_ino
            # Recovery after a power loss between the two configuration renames.
            boot.rename(str(boot)+'.openpak-previous')
            assert api.openpak_system_install(err,256),err.value
            # Preserve unrelated certificate edits.
            overlay.write_bytes(b'changed elsewhere')
            assert not api.openpak_system_install(err,256)
            assert overlay.read_bytes()==b'changed elsewhere'
            assert not api.openpak_system_remove(err,256) and b'Certificate overlay' in err.value
            assert boot.read_bytes()==appended
            # An overlay of ours in another layout (what an older build wrote): re-apply replaces it.
            overlay.write_bytes((state/'certificate.managed').read_bytes()+b'\0\0\0\0')
            assert api.openpak_system_install(err,256),err.value
            assert overlay.read_bytes()==(state/'certificate.managed').read_bytes()
            # An overlay that is not there at all: nothing to preserve, so it is written again.
            overlay.unlink()
            assert api.openpak_system_install(err,256),err.value
            assert overlay.read_bytes()==(state/'certificate.managed').read_bytes()
            # The backup metadata deleted under an active overlay: ours is not the original, so
            # disable must take it away rather than restore it.
            names=['certificate.original','certificate.absent','certificate.managed']
            kept={n:(state/n).read_bytes() for n in names if (state/n).exists()}
            for n in names:(state/n).unlink(missing_ok=True)
            assert api.openpak_system_install(err,256),err.value
            assert (state/'certificate.absent').exists() and not (state/'certificate.original').exists()
            for n in names:(state/n).unlink(missing_ok=True)
            for n,data in kept.items():(state/n).write_bytes(data)
            overlay.write_bytes((state/'certificate.managed').read_bytes())
            # User edits to hekate_ipl.ini (adding Android/Vista/comments) NEVER conflict and survive re-apply & Nintendo restore!
            user_edit=b'[Android]\r\npayload=bootloader/payloads/android.bin\r\n'
            boot.write_bytes(boot.read_bytes()+user_edit)
            assert api.openpak_system_install(err,256),err.value
            assert user_edit in boot.read_bytes() and boot.read_bytes().count(b'# OpenPak start')==1
            assert api.openpak_system_remove(err,256),err.value
            assert boot.read_bytes()==boot_original+user_edit
            # Auto Boot mode: sets autoboot to the appended OpenPak entry (index 2 here) without touching existing entries,
            # and restores the exact prior autoboot=4 on Launch-only or Restore Nintendo.
            boot.write_bytes(boot_original)
            api.openpak_set_boot_mode(1) # OPENPAK_BOOT_AUTOBOOT
            assert api.openpak_system_install(err,256),err.value
            ab_got=boot.read_bytes()
            assert b'autoboot=2\r\n' in ab_got and b'[CFW]\r\npkg3=atmosphere/package3\r\nemummcforce=1\r\n' in ab_got
            assert api.openpak_saved_boot_mode()==1
            # Switching from Auto Boot -> Launch-only restores original autoboot=4 while keeping [OpenPak (emuMMC)].
            api.openpak_set_boot_mode(0)
            assert api.openpak_system_install(err,256),err.value
            assert boot.read_bytes()==appended and not (state/'autoboot.original').exists()
            # Re-enable Auto Boot and then Restore Nintendo: returns byte-for-byte to boot_original!
            api.openpak_set_boot_mode(1)
            assert api.openpak_system_install(err,256),err.value
            assert api.openpak_system_remove(err,256),err.value
            assert boot.read_bytes()==boot_original
            # fusee.bin-only / custom pack / already-package3-openpak (#5) all succeed cleanly!
            for special in [
                b'[config]\nautoboot=0\n[Atmosphere]\npayload=bootloader/payloads/fusee.bin\n',
                b'[config]\nautoboot=0\n[Vista]\npkg3=atmosphere/package3-xenosphere\n',
                b'[config]\nautoboot=0\n[CFW]\npkg3=atmosphere/package3-openpak\nemummcforce=1\n',
            ]:
                api.openpak_set_boot_mode(0)
                boot.write_bytes(special)
                assert api.openpak_hekate_autoboot_status()==0
                assert api.openpak_system_install(err,256),err.value
                assert boot.read_bytes().startswith(special) and b'# OpenPak start\n' in boot.read_bytes()
                assert api.openpak_system_remove(err,256),err.value
                assert boot.read_bytes()==special
            # Legacy <= v0.6.3 migration: boot.original + rewritten entries + user additions cleanly migrate & restore.
            legacy_live=boot_expected+b'[Vista]\r\npkg3=atmosphere/package3-xenosphere\r\n'
            boot.write_bytes(legacy_live)
            (state/'boot.original').write_bytes(boot_original)
            (state/'boot.managed').write_bytes(boot_expected)
            api.openpak_set_boot_mode(0)
            assert api.openpak_system_install(err,256),err.value
            migrated=boot.read_bytes()
            assert b'[CFW]\r\npkg3=atmosphere/package3\r\nemummcforce=1\r\n' in migrated
            assert b'[Vista]\r\npkg3=atmosphere/package3-xenosphere\r\n' in migrated
            assert b'# OpenPak start\r\n[OpenPak (emuMMC)]\r\n' in migrated
            assert not (state/'boot.original').exists()
            assert api.openpak_system_remove(err,256),err.value
            assert boot.read_bytes()==boot_original+b'[Vista]\r\npkg3=atmosphere/package3-xenosphere\r\n'
            boot.write_bytes(boot_original)
            assert api.openpak_system_install(err,256),err.value
            assert api.openpak_system_remove(err,256),err.value
            assert boot.read_bytes()==boot_original
            assert package.read_bytes()==original
            assert package.stat().st_mtime_ns==original_stat.st_mtime_ns
            assert package.stat().st_ino==original_stat.st_ino
            assert (overlay.read_bytes() if overlay.exists() else None)==existing
            assert api.openpak_system_remove(err,256),err.value
            assert api.openpak_system_install(err,256),err.value
            assert alternate.stat().st_ino==alternate_stat.st_ino
            assert api.openpak_system_remove(err,256),err.value
        print('PASS: append-only Hekate (Launch, Auto Boot, More configs), custom/fusee/#5, legacy migration, user edits preserved')
        # Per-console fallback client certificate + untouched exosphere.ini (v0.4.0+).
        croot=tmp/'client-pki';cstate=croot/'switch/openpak/system';cstate.mkdir(parents=True)
        (cstate/'source.bdf').write_bytes(source)
        (croot/'atmosphere').mkdir();(croot/'atmosphere/package3').write_bytes(original)
        (croot/'bootloader').mkdir();(croot/'bootloader/hekate_ipl.ini').write_bytes(boot_original)
        cexo=croot/'exosphere.ini';exo_blank=b'[exosphere]\nblank_prodinfo_sysmmc=1\nblank_prodinfo_emummc=1\n'
        cexo.write_bytes(exo_blank)
        croot_bytes=str(croot).encode();c.c_char_p.in_dll(api,'openpak_root').value=croot_bytes
        saved_cert=cstate/'ssl_client.pem';saved_key=cstate/'ssl_client_key.pem'
        live_cert=croot/'atmosphere/config/openpak/ssl_client.pem';live_key=croot/'atmosphere/config/openpak/ssl_client_key.pem'
        assert api.openpak_system_install(err,256),err.value
        assert cexo.read_bytes()==exo_blank and not (cstate/'exosphere.previous').exists()
        assert saved_cert.read_bytes().startswith(b'-----BEGIN CERTIFICATE-----')
        assert saved_key.read_bytes().startswith((b'-----BEGIN PRIVATE KEY-----',b'-----BEGIN RSA PRIVATE KEY-----'))
        assert live_cert.read_bytes()==saved_cert.read_bytes() and live_key.read_bytes()==saved_key.read_bytes()
        brand_live=croot/'atmosphere/config/openpak/qlaunch_brand.bin'
        assert brand_live.read_bytes()==(repo/'romfs/qlaunch_brand.bin').read_bytes()
        qmeta=croot/'atmosphere/contents/0100000000001000/romfs_metadata.bin'
        qmeta.parent.mkdir(parents=True,exist_ok=True);qmeta.write_bytes(b'meta')
        cert1=saved_cert.read_bytes();key1=saved_key.read_bytes()
        assert api.openpak_system_remove(err,256),err.value
        assert not live_cert.exists() and not live_key.exists() and not brand_live.exists()
        assert not qmeta.exists() and not qmeta.parent.exists()
        assert saved_cert.read_bytes()==cert1 and saved_key.read_bytes()==key1
        assert cexo.read_bytes()==exo_blank
        # Re-enabling on the same console preserves the exact same cert/key (stable DauthID) and keeps user NXThemes on remove.
        assert api.openpak_system_install(err,256),err.value
        assert live_cert.read_bytes()==cert1 and live_key.read_bytes()==key1 and brand_live.exists()
        assert (cstate/'ssl_client.bind').exists() and len((cstate/'ssl_client.bind').read_bytes())==64
        # Copying the SD card / pack (even with ssl_client.bind) to a different Switch (different ECID) must regenerate a unique cert.
        dev_id=c.c_uint64.in_dll(api,'openpak_test_device_id')
        orig_dev_id=dev_id.value
        dev_id.value=0x8877665544332211
        assert api.openpak_system_install(err,256),err.value
        cert2=saved_cert.read_bytes();key2=saved_key.read_bytes()
        assert cert2!=cert1 and key2!=key1 and live_cert.read_bytes()==cert2 and live_key.read_bytes()==key2
        # Unbound cert (e.g. from a third-party SD pack without .bind) must also be regenerated.
        (cstate/'ssl_client.bind').unlink()
        assert api.openpak_system_install(err,256),err.value
        cert3=saved_cert.read_bytes()
        assert cert3!=cert2 and (cstate/'ssl_client.bind').exists()
        dev_id.value=orig_dev_id
        theme_file=croot/'atmosphere/contents/0100000000001000/romfs/lyt/ResidentMenu.szs'
        theme_file.parent.mkdir(parents=True,exist_ok=True);theme_file.write_bytes(b'user-theme')
        qmeta.write_bytes(b'theme-meta')
        # Legacy v0.3.x upgrade: if exosphere.previous exists, disable still restores blank_prodinfo_emummc=1.
        cexo.write_bytes(b'[exosphere]\nblank_prodinfo_sysmmc=1\nblank_prodinfo_emummc=0\n')
        (cstate/'exosphere.previous').write_bytes(exo_blank)
        assert api.openpak_system_remove(err,256),err.value
        assert not brand_live.exists() and theme_file.read_bytes()==b'user-theme' and qmeta.read_bytes()==b'theme-meta'
        assert cexo.read_bytes()==exo_blank and not (cstate/'exosphere.previous').exists()
        print('PASS: per-console fallback client cert generated, persisted across toggles, exosphere.ini untouched, legacy exosphere.previous restored')
        # Upgrade: every console enabled before store trust has the ams_mitm-only package at
        # package3-openpak. That one file is replaced; any other is still preserved.
        root=tmp/'upgrade';state=root/'switch/openpak/system';state.mkdir(parents=True)
        (state/'source.bdf').write_bytes(source)
        package=root/'atmosphere/package3';package.parent.mkdir();package.write_bytes(original)
        alternate=root/'atmosphere/package3-openpak'
        boot=root/'bootloader/hekate_ipl.ini';boot.parent.mkdir();boot.write_bytes(boot_original)
        root_bytes=str(root).encode();c.c_char_p.in_dll(api,'openpak_root').value=root_bytes
        err=c.create_string_buffer(256)
        alternate.write_bytes(previous)                                   # disabled, older build's file
        assert api.openpak_system_install(err,256),err.value
        assert alternate.read_bytes()==store and b'# OpenPak start\r\n' in boot.read_bytes()
        alternate.write_bytes(previous)                                   # enabled by an older build
        assert api.openpak_system_install(err,256),err.value
        assert alternate.read_bytes()==store
        stat=alternate.stat()
        assert api.openpak_system_install(err,256),err.value             # re-apply: not rewritten
        assert alternate.stat().st_ino==stat.st_ino and alternate.stat().st_mtime_ns==stat.st_mtime_ns
        # Power lost mid-upgrade: the older package is still the .openpak-previous copy.
        alternate.rename(str(alternate)+'.openpak-previous');Path(str(alternate)+'.openpak-previous').write_bytes(previous)
        assert api.openpak_system_install(err,256),err.value
        assert alternate.read_bytes()==store and not Path(str(alternate)+'.openpak-previous').exists()
        # Anything else at package3-openpak is somebody's: kept, and setup stops.
        expected_boot_now=boot.read_bytes()
        for foreign in [previous[:0x200000]+bytes([previous[0x200000]^0xff])+previous[0x200001:],store[:-1]+bytes([store[-1]^1]),b'not a package']:
            alternate.write_bytes(foreign)
            assert not api.openpak_system_install(err,256)
            assert err.value==b'OpenPak boot package changed; existing file preserved',err.value
            assert alternate.read_bytes()==foreign and boot.read_bytes()==expected_boot_now
        # The packages earlier releases wrote are OpenPak's too: replaced, not preserved, and
        # openpak_package_outdated() reports the expected age so launch warnings stay accurate.
        for want,(expected_age,path) in OLD_STORE.items():
            if not path.is_file():
                print('SKIP: upgrade from store package %s… (none in the workspace)'%want[:8]);continue
            old=path.read_bytes();assert hashlib.sha256(old).hexdigest()==want
            alternate.write_bytes(old)
            assert api.openpak_package_outdated()==expected_age,(want[:8],api.openpak_package_outdated(),expected_age)
            assert api.openpak_system_install(err,256),err.value
            assert alternate.read_bytes()==store
            assert api.openpak_package_outdated()==0
        # Structural recognition (package_is_ours) for an unlisted 1.12.3 rebuild: flip a byte in
        # ams_mitm's segment body so its hash is unknown to openpak_package_outdated(), yet
        # rebuilding it with the current 1.12.3 modules yields today's package byte for byte.
        alt_kip=bytearray(kip);alt_kip[0x100]^=1
        alt_buf=c.create_string_buffer(original,len(original))
        assert api.openpak_package_build(alt_buf,len(original),bytes(alt_kip),len(alt_kip),loader,len(loader),fusee,len(fusee))
        alternate.write_bytes(alt_buf.raw[:len(original)])
        assert api.openpak_package_outdated()==0
        assert api.openpak_system_install(err,256),err.value
        assert alternate.read_bytes()==store
        alternate.write_bytes(previous)
        assert api.openpak_package_outdated()==0
        assert api.openpak_system_install(err,256),err.value
        # Disable after the upgrade: the boot entry goes back, package3 untouched, the inactive
        # store package kept and reused as it is on the next enable.
        assert api.openpak_system_remove(err,256),err.value
        assert boot.read_bytes()==boot_original and package.read_bytes()==original and alternate.read_bytes()==store
        stat=alternate.stat()
        assert api.openpak_system_install(err,256),err.value
        assert alternate.stat().st_ino==stat.st_ino and b'# OpenPak start\r\n' in boot.read_bytes()
        assert api.openpak_system_remove(err,256),err.value
        print('PASS: upgrade from the ams_mitm-only package (enabled, disabled, interrupted), foreign package kept, reapply, disable')
    # Save Data Cloud (docs/save-data-cloud.md): enable writes patches.ini's six [FS:…] sections and
    # requests kip1patch=openpak_ksp from OpenPak's own entries; Nintendo takes them away; user entries untouched.
    if a.package3:
        fw=(c.c_char*16).in_dll(api,'openpak_test_firmware');emu=c.c_bool.in_dll(api,'openpak_test_emummc')
        root=tmp/'ksp';state=root/'switch/openpak/system';state.mkdir(parents=True)
        (state/'source.bdf').write_bytes(source)
        package=root/'atmosphere/package3';package.parent.mkdir();package.write_bytes(original)
        boot=root/'bootloader/hekate_ipl.ini';boot.parent.mkdir()
        ipl=(b'[config]\nautoboot=1\n\n[CFW (emuMMC)]\npkg3=atmosphere/package3\nkip1patch=nogc\nemummcforce=1\n\n'
             b'[CFW (sysMMC)]\npkg3=atmosphere/package3\nemummc_force_disable=1\n\n[Stock]\nfss0=atmosphere/package3\nstock=1\nemummc_force_disable=1\n')
        boot.write_bytes(ipl)
        (root/'emuMMC').mkdir();(root/'emuMMC/emummc.ini').write_bytes(b'[emummc]\nenabled=1\nsector=0x70db8000\n')
        (root/'config/openpak').mkdir(parents=True)
        (root/'config/openpak/ksp-retail-modulus.bin').write_bytes(bytes([0x80 ^ ((i * 17) & 0xff) for i in range(256)]))
        patches=root/'bootloader/patches.ini';user=b'# sigpatches\n[FS:34383ee799926340]\n.nosigchk=0:0x194A0:0x4:BA090094,E0031F2A\n'
        patches.write_bytes(user)
        log=state/'save-data-cloud.log';dry=root/'switch/openpak/save-data-cloud.dry-run'
        openpak_ini=root/'bootloader/ini/openpak.ini'
        root_bytes=str(root).encode();c.c_char_p.in_dll(api,'openpak_root').value=root_bytes
        err=c.create_string_buffer(256)
        api.openpak_set_boot_mode(0)
        api.openpak_set_boot_mmc(-1)
        def asks(entry):
            txt=boot.read_bytes()
            return (b'[%s]\npkg3=atmosphere/package3-openpak\n'%entry in txt and
                    b'kip1patch=openpak_ksp\n' in txt.split(b'# OpenPak start')[1])
        # Another firmware: OpenPak goes on, Save Data Cloud does not, and says why.
        fw.value=b'22.5.0'
        assert api.openpak_system_install(err,256),err.value
        assert b'needs firmware 23.0.0, 23.0.1, 23.5.0 or 23.6.0' in api.openpak_ksp_note() and patches.read_bytes()==user
        assert boot.read_bytes().startswith(ipl) and b'kip1patch=openpak_ksp' not in boot.read_bytes()
        assert b'kip1patch=openpak_ksp' not in openpak_ini.read_bytes()
        assert api.openpak_system_remove(err,256) and boot.read_bytes()==ipl
        # 23.0.1 on emuMMC: their sigpatches kept, ours after them; OpenPak's emuMMC entry asks, user entries untouched.
        fw.value=b'23.0.1';emu.value=True
        assert api.openpak_system_install(err,256),err.value
        assert api.openpak_ksp_note()==b'',api.openpak_ksp_note()
        p=patches.read_bytes()
        assert p.startswith(user) and p.count(b'.openpak_ksp=1:0x')==24 and b'[FS:fdaf163288e10805]\n' in p
        assert b'[FS:01ed6b874c1fef41]\n' in p and b'[FS:7b902837f2002749]\n' in p
        assert b'[FS:f4800749fa5f1188]\n' in p and b'[FS:18a5c20aca04ad0c]\n' in p
        assert boot.read_bytes().startswith(ipl)
        assert asks(b'OpenPak (emuMMC)') and not asks(b'OpenPak (sysMMC)') and boot.read_bytes().count(b'openpak_ksp')==1
        assert openpak_ini.read_bytes().count(b'openpak_ksp')==1
        assert (state/'patches.ini.previous').read_bytes()==user
        assert b'+ kip1patch=openpak_ksp' in log.read_bytes() and b'+ [FS:34383ee799926340]' in log.read_bytes()
        assert b'+ [FS:7b902837f2002749]' in log.read_bytes() and b'+ [FS:18a5c20aca04ad0c]' in log.read_bytes()
        st=patches.stat()
        assert api.openpak_system_install(err,256),err.value                   # re-apply: nothing rewritten
        assert patches.stat().st_mtime_ns==st.st_mtime_ns and asks(b'OpenPak (emuMMC)')
        # Nintendo: our block leaves hekate_ipl.ini, openpak_ksp leaves openpak.ini, then our sections leave patches.ini.
        assert api.openpak_system_remove(err,256),err.value
        assert boot.read_bytes()==ipl and patches.read_bytes()==user and api.openpak_ksp_note()==b''
        assert b'openpak_ksp' not in openpak_ini.read_bytes()
        # The same on sysMMC: OpenPak's sysMMC entry asks, user entries untouched.
        emu.value=False
        assert api.openpak_system_install(err,256),err.value
        assert asks(b'OpenPak (sysMMC)') and not asks(b'OpenPak (emuMMC)') and boot.read_bytes().count(b'openpak_ksp')==1
        assert api.openpak_system_remove(err,256) and boot.read_bytes()==ipl and patches.read_bytes()==user
        # 23.5.0 and 23.6.0 on emuMMC: all six sections (23.0.x, 23.5.0, 23.6.0 KIPs), one entry asking.
        for version in (b'23.5.0', b'23.6.0'):
            fw.value=version;emu.value=True
            assert api.openpak_system_install(err,256),err.value
            assert api.openpak_ksp_note()==b'',api.openpak_ksp_note()
            p=patches.read_bytes()
            assert p.startswith(user) and p.count(b'.openpak_ksp=1:0x')==24
            assert b'[FS:34383ee799926340]\n' in p and b'[FS:01ed6b874c1fef41]\n' in p
            assert b'[FS:f4800749fa5f1188]\n' in p and b'[FS:18a5c20aca04ad0c]\n' in p
            assert asks(b'OpenPak (emuMMC)') and boot.read_bytes().count(b'openpak_ksp')==1
            assert api.openpak_system_remove(err,256) and boot.read_bytes()==ipl and patches.read_bytes()==user
        # An upgrade from 23.5.0 to 23.6.0 keeps Save Data Cloud active and rolls back cleanly.
        fw.value=b'23.5.0';emu.value=True
        assert api.openpak_system_install(err,256) and asks(b'OpenPak (emuMMC)')
        fw.value=b'23.6.0'
        assert api.openpak_system_install(err,256),err.value
        assert api.openpak_ksp_note()==b'' and asks(b'OpenPak (emuMMC)')
        assert b'[FS:f4800749fa5f1188]\n' in patches.read_bytes() and b'[FS:18a5c20aca04ad0c]\n' in patches.read_bytes()
        assert api.openpak_system_remove(err,256) and boot.read_bytes()==ipl and patches.read_bytes()==user
        print('PASS: 23.6.0 clean install, 23.5.0 -> 23.6.0 upgrade and rollback with Save Data Cloud')
        fw.value=b'23.0.1'
        # No patches.ini: created, and deleted again by Nintendo.
        emu.value=True;patches.unlink()
        assert api.openpak_system_install(err,256) and patches.read_bytes().startswith(b'# OpenPak Save Data Cloud')
        assert (state/'patches.absent').exists()
        assert api.openpak_system_remove(err,256) and not patches.exists() and not (state/'patches.absent').exists()
        # Somebody edits patches.ini while it is on: their edit stays when ours goes.
        assert api.openpak_system_install(err,256)
        patches.write_bytes(b'[Loader:0123456789abcdef]\n.x=0:0x0:0x1:00,01\n'+patches.read_bytes())
        assert api.openpak_system_remove(err,256) and patches.read_bytes()==b'[Loader:0123456789abcdef]\n.x=0:0x0:0x1:00,01\n'
        # User manually adds kip1patch=openpak_ksp to their OWN entry: Nintendo succeeds without conflict, keeps patches.ini so Hekate still boots.
        patches.write_bytes(user)
        assert api.openpak_system_install(err,256)
        boot.write_bytes(boot.read_bytes()+b'[Custom]\npkg3=atmosphere/package3\nkip1patch=openpak_ksp\n')
        before=patches.read_bytes()
        assert api.openpak_system_remove(err,256) and patches.read_bytes()==before
        assert b'Save Data Cloud kept' in api.openpak_ksp_note()
        boot.write_bytes(ipl)
        assert api.openpak_system_install(err,256) and api.openpak_system_remove(err,256) and patches.read_bytes()==user
        # A patches.ini OpenPak cannot edit: left alone, no request, OpenPak still goes on.
        patches.write_bytes(b'[FS:34383ee799926340]\n\0\n')
        assert api.openpak_system_install(err,256),err.value
        assert b'not one OpenPak can edit' in api.openpak_ksp_note() and patches.read_bytes()==b'[FS:34383ee799926340]\n\0\n'
        assert b'openpak_ksp' not in boot.read_bytes()
        assert api.openpak_system_remove(err,256);patches.write_bytes(user)
        # More configs only mode: hekate_ipl.ini untouched, yet Save Data Cloud still sets up patches.ini + openpak.ini!
        api.openpak_set_boot_mode(2)
        assert api.openpak_system_install(err,256),err.value
        assert boot.read_bytes()==ipl and b'kip1patch=openpak_ksp' in openpak_ini.read_bytes()
        assert patches.read_bytes().count(b'.openpak_ksp=1:0x')==24
        assert api.openpak_system_remove(err,256) and patches.read_bytes()==user and b'openpak_ksp' not in openpak_ini.read_bytes()
        api.openpak_set_boot_mode(0)
        # Dry run: the log says what would change, nothing does.
        dry.write_bytes(b'')
        assert api.openpak_system_install(err,256) and b'dry run' in api.openpak_ksp_note()
        assert patches.read_bytes()==user and b'openpak_ksp' not in boot.read_bytes()
        text=log.read_bytes()
        assert b'(dry run, set by /switch/openpak/save-data-cloud.dry-run; nothing written)' in text and b'+ kip1patch=openpak_ksp' in text and text.count(b'+ .openpak_ksp=')==24
        assert api.openpak_system_remove(err,256);dry.unlink()
        fw.value=b''
        print('PASS: Save Data Cloud: 23.0.x/23.5.0/23.6.0, append-only + More configs, sigpatches kept, re-apply idempotent, Nintendo removes all six, dry run')
        # An explicit rehearsal build: every run is a dry run, with or without the file. The log names
        # all six FS sections and the entry; the screen note says where the log is; nothing is written.
        api=rehearsal
        rfw=(c.c_char*16).in_dll(api,'openpak_test_firmware');remu=c.c_bool.in_dll(api,'openpak_test_emummc')
        c.c_char_p.in_dll(api,'openpak_root').value=root_bytes
        # Stopped before the files (another firmware): the screen still says dry run, the log says why.
        rfw.value=b'22.5.0';remu.value=True
        assert api.openpak_system_install(err,256),err.value
        assert api.openpak_ksp_note()==b'Save Data Cloud dry run stopped early, nothing written: /switch/openpak/system/save-data-cloud.log'
        assert b'result: Save Data Cloud needs firmware 23.0.0, 23.0.1, 23.5.0 or 23.6.0; this console runs 22.5.0.' in log.read_bytes()
        assert patches.read_bytes()==user and b'openpak_ksp' not in boot.read_bytes()
        assert api.openpak_system_remove(err,256) and boot.read_bytes()==ipl
        rfw.value=b'23.0.1'
        for with_file in (False,True):
            if with_file:dry.write_bytes(b'')
            for leftover in (log,state/'patches.ini.previous',state/'patches.absent'):leftover.unlink(missing_ok=True)
            assert api.openpak_system_install(err,256),err.value
            assert api.openpak_ksp_note()==b'Save Data Cloud ran as a dry run, nothing written: /switch/openpak/system/save-data-cloud.log'
            assert patches.read_bytes()==user and b'openpak_ksp' not in boot.read_bytes()
            assert not (state/'patches.ini.previous').exists() and not (state/'patches.absent').exists()
            text=log.read_bytes()
            assert text.startswith(b'OpenPak Save Data Cloud: enable (dry run, set by this build; nothing written)\n'),text
            assert b'firmware 23.0.1, running on emuMMC' in text and text.count(b'+ .openpak_ksp=')==24
            assert b'+ [FS:34383ee799926340]' in text and b'+ [FS:fdaf163288e10805]' in text
            assert b'+ [FS:01ed6b874c1fef41]' in text and b'+ [FS:7b902837f2002749]' in text
            assert b'+ [FS:f4800749fa5f1188]' in text and b'+ [FS:18a5c20aca04ad0c]' in text
            assert b'+ kip1patch=openpak_ksp' in text and b'boot entries asking for openpak_ksp: [OpenPak (emuMMC)]\n' in text
            assert api.openpak_system_remove(err,256),err.value
            assert boot.read_bytes()==ipl and patches.read_bytes()==user
        dry.unlink();rfw.value=b''
        print('PASS: Save Data Cloud rehearsal build: explicit dry run (file or not), log names all six FS sections and the entry, '
              'nothing written, an early stop still says dry run')

        # Runtime FS modulus extraction from BuiltInSystem package2 + sdmc:/switch/prod.keys.
        def build_synthetic_pkg2(key_hex:str,ro_mod:bytes):
            import subprocess as sp
            def ctr(khex,iv,data):
                return sp.check_output(['openssl','enc','-aes-128-ctr','-K',khex,'-iv',iv.hex()],input=data)
            ro=bytearray(b'\x3c'*0x6000)
            ro[0x5550:0x5550+256]=ro_mod
            fs_kip=bytearray(0x100+16+len(ro)+16)
            fs_kip[0:4]=b'KIP1';fs_kip[4:6]=b'FS'
            struct.pack_into('<I',fs_kip,0x28,16)
            struct.pack_into('<III',fs_kip,0x30,0x10000,len(ro),len(ro))
            struct.pack_into('<I',fs_kip,0x48,16)
            fs_kip[0x100+16:0x100+16+len(ro)]=ro
            fs_hash=hashlib.sha256(fs_kip).hexdigest()[:16].encode()
            ini1=b'INI1'+struct.pack('<III',16+len(fs_kip),1,0)+bytes(fs_kip)
            sec0=b'\x00'*32+ini1
            hdr=bytearray(0x100)
            hdr[0:16]=bytes(range(0x10,0x20));hdr[0x10:0x20]=bytes(range(0x30,0x40))
            hdr[0x50:0x54]=b'PK21';struct.pack_into('<I',hdr,0x60,len(sec0))
            enc0=ctr(key_hex,bytes(hdr[0x10:0x20]),sec0)
            hdr[0x80:0xA0]=hashlib.sha256(enc0).digest()
            enc_hdr=bytearray(ctr(key_hex,bytes(hdr[0:16]),bytes(hdr)))
            enc_hdr[0:16]=hdr[0:16]
            return bytes(256)+bytes(enc_hdr)+enc0,fs_hash

        api=load('system-ext.so');rehearsal_ext=load('system-ext-dry.so','-DOPENPAK_KSP_DRY_RUN=1')
        fw=(c.c_char*16).in_dll(api,'openpak_test_firmware');emu=c.c_bool.in_dll(api,'openpak_test_emummc')
        thash=(c.c_char*17).in_dll(api,'openpak_test_ksp_hash')
        c.c_char_p.in_dll(api,'openpak_root').value=root_bytes
        (root/'config/openpak/ksp-retail-modulus.bin').unlink()
        (root/'switch/prod.keys').unlink(missing_ok=True);(state/'package2').unlink(missing_ok=True)
        fw.value=b'23.0.1';emu.value=True;patches.write_bytes(user)
        # 1. No modulus cache and no prod.keys -> instructs user to run Lockpick_RCM; OpenPak still installs.
        assert api.openpak_system_install(err,256),err.value
        note=api.openpak_ksp_note()
        assert b'Lockpick_RCM' in note and b'sdmc:/switch/prod.keys' in note
        assert patches.read_bytes()==user and b'openpak_ksp' not in boot.read_bytes()
        assert api.openpak_system_remove(err,256) and boot.read_bytes()==ipl
        # 2. Wrong key in prod.keys -> tells user to update sdmc:/switch/prod.keys.
        expected_mod=bytes([0x80 ^ ((i*29)&0xff) for i in range(255)] + [0x95])
        key_hex='a1b2c3d4e5f60718293a4b5c6d7e8f90'
        pkg2_bytes,fs_hash=build_synthetic_pkg2(key_hex,expected_mod)
        (state/'package2').write_bytes(pkg2_bytes)
        (root/'switch/prod.keys').write_bytes(b'package2_key_1f = 00000000000000000000000000000000\n')
        thash.value=fs_hash
        assert api.openpak_system_install(err,256),err.value
        assert b'update sdmc:/switch/prod.keys' in api.openpak_ksp_note()
        assert patches.read_bytes()==user and api.openpak_system_remove(err,256)
        # 3. Valid prod.keys in dry run: extracts modulus in memory but never writes cache or patches.ini.
        (root/'switch/prod.keys').write_bytes(
            b'package2_key_source = ffffffffffffffffffffffffffffffff\r\n'
            +b'package2_key_1f = '+key_hex.encode()+b'\n')
        rfw=(c.c_char*16).in_dll(rehearsal_ext,'openpak_test_firmware')
        remu=c.c_bool.in_dll(rehearsal_ext,'openpak_test_emummc')
        rthash=(c.c_char*17).in_dll(rehearsal_ext,'openpak_test_ksp_hash')
        c.c_char_p.in_dll(rehearsal_ext,'openpak_root').value=root_bytes
        rfw.value=b'23.0.1';remu.value=True;rthash.value=fs_hash
        assert rehearsal_ext.openpak_system_install(err,256),err.value
        assert not (root/'config/openpak/ksp-retail-modulus.bin').exists() and patches.read_bytes()==user
        assert b'extracted FS KSP modulus from firmware package2' in log.read_bytes()
        assert rehearsal_ext.openpak_system_remove(err,256)
        # 4. Valid prod.keys in normal install: extracts, caches 256-byte file, and writes patches.ini + hekate_ipl.ini.
        assert api.openpak_system_install(err,256),err.value
        assert api.openpak_ksp_note()==b'',api.openpak_ksp_note()
        assert (root/'config/openpak/ksp-retail-modulus.bin').read_bytes()==expected_mod
        assert patches.read_bytes().count(b'.openpak_ksp=1:0x')==24
        assert b'kip1patch=openpak_ksp' in boot.read_bytes()
        assert api.openpak_system_remove(err,256) and patches.read_bytes()==user and boot.read_bytes()==ipl
        print('PASS: Save Data Cloud runtime extraction: missing/wrong prod.keys, dry run does not cache, valid prod.keys extracts and caches modulus')

        # 5. HOME screen settings persistence + all 4 HOME bar icon themes + CRC32 validation.
        import zlib
        class HomeSettings(c.Structure):
            _fields_=[
                ('badges',c.c_bool),('friends',c.c_bool),
                ('event_tags',c.c_bool),('update_badges',c.c_bool),('supported_marks',c.c_bool),
                ('toasts',c.c_bool),('home_theme',c.c_int),
            ]
        api.openpak_home_settings_defaults.argtypes=[c.POINTER(HomeSettings)]
        api.openpak_home_settings_load.argtypes=[c.POINTER(HomeSettings)]
        api.openpak_home_settings_save.restype=c.c_bool
        api.openpak_home_settings_save.argtypes=[c.POINTER(HomeSettings)]
        api.openpak_home_settings_apply_live.restype=c.c_bool
        api.openpak_home_settings_apply_live.argtypes=[c.POINTER(HomeSettings),c.POINTER(c.c_bool)]
        hs=HomeSettings(); api.openpak_home_settings_load(c.byref(hs))
        assert hs.badges and hs.friends and hs.event_tags and hs.update_badges and hs.supported_marks and hs.toasts and hs.home_theme==0
        hs.badges=False; hs.supported_marks=False; hs.home_theme=2 # Vibrant Neon
        tc=c.c_bool(False)
        assert api.openpak_home_settings_apply_live(c.byref(hs),c.byref(tc)) and tc.value
        assert "title_banner" not in (root/"atmosphere/config/openpak/home_settings.ini").read_text()
        hs2=HomeSettings(); api.openpak_home_settings_load(c.byref(hs2))
        assert not hs2.badges and not hs2.supported_marks and hs2.home_theme==2
        brand_file=root/'atmosphere/config/openpak/qlaunch_brand.bin'
        raw_brand=brand_file.read_bytes()
        assert len(raw_brand)==49952 and raw_brand[:4]==b'OPQB'
        assert struct.unpack_from('<I',raw_brand,12)[0]==(zlib.crc32(raw_brand[16:])&0xffffffff)
        assert raw_brand[3216:3220]==bytes([0,195,255,255]) and raw_brand[49948:49952]==bytes([0,232,165,255])
        # Midnight Minimal theme
        hs2.home_theme=1
        assert api.openpak_home_settings_apply_live(c.byref(hs2),c.byref(tc)) and tc.value
        raw_mid=brand_file.read_bytes()
        assert struct.unpack_from('<I',raw_mid,12)[0]==(zlib.crc32(raw_mid[16:])&0xffffffff)
        assert raw_mid[3216:3220]==bytes([45,58,78,255])
        # Stock Nintendo Icons removes qlaunch_brand.bin cleanly
        hs2.home_theme=3
        assert api.openpak_home_settings_apply_live(c.byref(hs2),c.byref(tc)) and tc.value
        assert not brand_file.exists()
        # Reset to Classic restores original romfs/qlaunch_brand.bin byte-for-byte
        api.openpak_home_settings_defaults(c.byref(hs2))
        assert api.openpak_home_settings_apply_live(c.byref(hs2),c.byref(tc)) and tc.value
        assert brand_file.read_bytes()==(repo/'romfs/qlaunch_brand.bin').read_bytes()
        print('PASS: HOME settings persistence, live apply, all 4 HOME bar icon themes, and CRC32 validation')
