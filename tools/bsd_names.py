#!/usr/bin/env python3
"""Regenerate references/*-net80211-names.txt from BSD net80211 sources.

Fetches sys/net80211 from FreeBSD releases, OpenBSD and NetBSD with curl, and
lists the function names each defines that the vendor objects also define.
"""
import json
import pathlib
import re
import subprocess

ROOT = pathlib.Path(__file__).resolve().parents[1]
TARGETS = json.loads((ROOT / 'targets.json').read_text())
NM = str(ROOT / TARGETS['toolchains']['esp-2022r1']['directory'] /
         (TARGETS['toolchains']['esp-2022r1']['prefix'] + 'nm'))
FILES = '''ieee80211.c ieee80211_input.c ieee80211_output.c ieee80211_node.c ieee80211_proto.c
ieee80211_sta.c ieee80211_hostap.c ieee80211_scan.c ieee80211_scan_sta.c ieee80211_crypto.c
ieee80211_crypto_ccmp.c ieee80211_crypto_tkip.c ieee80211_crypto_wep.c ieee80211_crypto_gcmp.c
ieee80211_crypto_bip.c ieee80211_power.c ieee80211_action.c ieee80211_ht.c ieee80211_vht.c
ieee80211_phy.c ieee80211_regdomain.c ieee80211_ioctl.c ieee80211_mesh.c ieee80211_hwmp.c
ieee80211_adhoc.c ieee80211_wds.c ieee80211_dfs.c ieee80211_amrr.c ieee80211_rssadapt.c
ieee80211_ratectl.c ieee80211_superg.c ieee80211_tdma.c ieee80211_acl.c ieee80211_xauth.c
ieee80211_freebsd.c ieee80211_radiotap.c ieee80211_monitor.c ieee80211_pae_input.c
ieee80211_pae_output.c ieee80211_ra.c ieee80211_rx.c'''.split()
SOURCES = {
    'freebsd-7.0.0': 'https://raw.githubusercontent.com/freebsd/freebsd-src/release/7.0.0/sys/net80211',
    'freebsd-8.0.0': 'https://raw.githubusercontent.com/freebsd/freebsd-src/release/8.0.0/sys/net80211',
    'freebsd-9.0.0': 'https://raw.githubusercontent.com/freebsd/freebsd-src/release/9.0.0/sys/net80211',
    'freebsd-12.0.0': 'https://raw.githubusercontent.com/freebsd/freebsd-src/release/12.0.0/sys/net80211',
    'openbsd': 'https://raw.githubusercontent.com/openbsd/src/d8bc8ebcef62477d7a8afea88abb76bb63304cbd/sys/net80211',
    'netbsd': 'https://raw.githubusercontent.com/NetBSD/src/trunk/sys/net80211',
}


def vendor_names():
    names = set()
    for path in (ROOT / 'build' / 'orig').glob('*/*.o'):
        out = subprocess.run([NM, '--defined-only', str(path)], capture_output=True, text=True).stdout
        names |= {p[2] for p in (line.split() for line in out.splitlines()) if len(p) == 3 and p[1] in 'Tt'}
    return names


def definitions(directory):
    names = set()
    for path in directory.glob('*.c'):
        text = path.read_text(errors='replace')
        names |= set(re.findall(r'^([a-z_][a-z0-9_]*)\s*\(', text, re.M))
        names |= set(re.findall(r'^(?:static\s+)?(?:[\w\s\*]+?)\b([a-z_][a-z0-9_]*)\s*\([^;]*$', text, re.M))
    return names


def main():
    vendor = vendor_names()
    shared = {}
    for name, base in SOURCES.items():
        directory = ROOT / 'build' / 'research' / name
        directory.mkdir(parents=True, exist_ok=True)
        for file in FILES:
            target = directory / file
            if not target.exists():
                subprocess.run(['curl', '-fsSL', '--connect-timeout', '15', '-o', str(target), f'{base}/{file}'],
                               capture_output=True)
        shared[name] = definitions(directory) & vendor
        print(f'{name:16} shared names {len(shared[name])}')
    freebsd = set().union(*(v for k, v in shared.items() if k.startswith('freebsd')))
    openbsd_only = shared['openbsd'] - freebsd - shared['netbsd']
    (ROOT / 'references' / 'freebsd-net80211-names.txt').write_text('\n'.join(sorted(freebsd)) + '\n')
    (ROOT / 'references' / 'openbsd-net80211-names.txt').write_text('\n'.join(sorted(openbsd_only)) + '\n')


if __name__ == '__main__':
    main()
