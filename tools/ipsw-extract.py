#!/usr/bin/env python3
"""Pull what the iOS root build and the device-tree generator need out of an iPhone IPSW.

  ipsw-extract.py IPSW OUTDIR [--device d20ap]

Writes OUTDIR/OS.dmg, OUTDIR/SYSTEMOS.dmg, OUTDIR/APPOS.dmg (inputs of tools/mkiosroot.sh),
OUTDIR/DeviceTree.<device>.im4p and OUTDIR/<device>.adt (the raw device tree for tools/mkadt.py;
copy it to research/ipsw-8/d20ap.adt). Reads BuildManifest.plist to find the file names, so it
does not depend on the cryptic dmg names. Needs only Python 3. Run it on the Linux (WSL) file
system, not under /mnt/c: reading a 6 GB zip through the Windows mount is very slow."""
import os, plistlib, shutil, subprocess, sys, zipfile

WANT = (('OS', 'OS.dmg'), ('Cryptex1,SystemOS', 'SYSTEMOS.dmg'), ('Cryptex1,AppOS', 'APPOS.dmg'))

def pick_identity(manifest, device):
    ids = [i for i in manifest['BuildIdentities'] if i.get('Info', {}).get('DeviceClass', '').lower() == device]
    if not ids:
        classes = sorted({i.get('Info', {}).get('DeviceClass', '?') for i in manifest['BuildIdentities']})
        sys.exit(f"no build identity for device class {device!r}; this IPSW has: {', '.join(classes)}")
    erase = [i for i in ids if 'erase' in i.get('Info', {}).get('Variant', '').lower()]
    return (erase or ids)[0]

def extract(zf, member, dest):
    with zf.open(member) as src, open(dest, 'wb') as dst:
        shutil.copyfileobj(src, dst, 1 << 20)
    print(f'  {member} -> {dest} ({os.path.getsize(dest) / 1e6:.1f} MB)')

def main():
    args = sys.argv[1:]
    device = 'd20ap'
    if '--device' in args:
        i = args.index('--device'); device = args[i + 1].lower(); del args[i:i + 2]
    if len(args) != 2:
        sys.exit(__doc__)
    ipsw, out = args
    os.makedirs(out, exist_ok=True)
    with zipfile.ZipFile(ipsw) as zf:
        manifest = plistlib.loads(zf.read('BuildManifest.plist'))
        ident = pick_identity(manifest, device)
        print('identity:', ident['Info'].get('DeviceClass'), '|', ident['Info'].get('Variant'))
        comps = ident['Manifest']
        for key, name in WANT:
            if key not in comps:
                sys.exit(f"component {key!r} not in the manifest. Available: {', '.join(sorted(comps))}")
            extract(zf, comps[key]['Info']['Path'], os.path.join(out, name))
        if 'DeviceTree' not in comps:
            sys.exit("no DeviceTree component in the manifest")
        im4p = os.path.join(out, f'DeviceTree.{device}.im4p')
        extract(zf, comps['DeviceTree']['Info']['Path'], im4p)
    adt = os.path.join(out, f'{device}.adt')
    subprocess.check_call([sys.executable, os.path.join(os.path.dirname(os.path.abspath(__file__)), 'adt.py'), 'unwrap', im4p, adt])
    print(f'  raw device tree -> {adt} ({os.path.getsize(adt)} bytes)')
    print('done. Next: cp', adt, 'research/ipsw-8/d20ap.adt  (create the folder if needed)')

main()
