"""Create the offline/HTTPS launcher manifest. Never publishes or installs files."""
import argparse
import base64
import hashlib
import json
from pathlib import Path
import re
import subprocess
from urllib.parse import urlparse


def main():
    p = argparse.ArgumentParser()
    p.add_argument('apk', type=Path)
    p.add_argument('out', type=Path)
    p.add_argument('--key', type=Path, required=True)
    p.add_argument('--tools', type=Path, required=True, help='Android SDK build-tools directory')
    p.add_argument('--revision', type=int, required=True)
    p.add_argument('--notes', required=True)
    p.add_argument('--url', default='', help='Optional HTTPS APK URL. Omit for local-only installation.')
    p.add_argument('--safe-models', default='')
    p.add_argument('--system-models', default='')
    p.add_argument('--radius', type=int, default=28)
    p.add_argument('--gap', type=int, default=260)
    p.add_argument('--min-code', type=int, default=10)
    p.add_argument('--max-code', type=int)
    args = p.parse_args()
    if args.out.resolve() in (args.key.resolve(), args.apk.resolve()):
        p.error('Output must be a new manifest path')
    pub = subprocess.check_output(['openssl','pkey','-in',args.key,'-pubout','-outform','DER'])
    verifier = Path(__file__).resolve().parents[1]/'app/src/main/java/dev/wie/ps4recomp/ReleaseFeed.java'
    if base64.b64encode(pub).decode() not in verifier.read_text():
        p.error('Wrong signing key for this channel')
    subprocess.run([args.tools/'apksigner','verify',args.apk], check=True)
    badging = subprocess.check_output([args.tools/'aapt','dump','badging',args.apk], text=True)
    package, code, version = re.search(r"package: name='([^']+)' versionCode='(\d+)' versionName='([^']+)'", badging).groups()
    size = args.apk.stat().st_size
    target = urlparse(args.url)
    if not (package == 'dev.wie.ps4recomp.turnip' and (not args.url or (target.scheme == 'https' and target.hostname
            and not target.username)) and 0 < args.revision < 2**31 and 0 < len(args.notes) <= 800
            and 16 <= args.radius <= 60 and 160 <= args.gap <= 450 and size <= 256*1024**2
            and 1 <= args.min_code <= (args.max_code or int(code)) < 2**31):
        p.error('Invalid package, URL, version bounds or settings')
    payload = dict(schema=1, package=package, code=int(code), version=version, revision=args.revision,
                   minCode=args.min_code, maxCode=args.max_code or int(code), notes=args.notes,
                   bytes=size, sha256=hashlib.sha256(args.apk.read_bytes()).hexdigest(), url=args.url,
                   config=dict(tapRadiusDp=args.radius, tapGapMs=args.gap, safeModels=args.safe_models,
                               systemModels=args.system_models))
    data = json.dumps(payload, ensure_ascii=False, separators=(',',':')).encode()
    sig = subprocess.check_output(['openssl','dgst','-sha256','-sign',args.key],input=data)
    envelope = json.dumps(dict(payload=base64.b64encode(data).decode(),
                              signature=base64.b64encode(sig).decode()), separators=(',',':'))
    if len(envelope) > 32768:
        p.error('Oversized manifest')
    args.out.write_text(envelope, encoding='utf-8')
    print(version, args.revision, payload['sha256'])


if __name__ == '__main__':
    main()
