"""Create the offline/HTTPS launcher manifest. Never publishes or installs files."""
import argparse
import base64
import hashlib
import json
from pathlib import Path
import re
import subprocess
import zipfile
from urllib.parse import urlparse


def main():
    p = argparse.ArgumentParser()
    p.add_argument('apk', type=Path)
    p.add_argument('out', type=Path)
    p.add_argument('--channel', required=True, help='Exact srwUpdateUrl of the target build')
    p.add_argument('--public-key', required=True, help='Base64 SPKI from srwUpdatePublicKey')
    p.add_argument('--package', required=True, choices=['dev.wie.ps4recomp', 'dev.wie.ps4recomp.turnip'])
    p.add_argument('--key', type=Path, required=True)
    p.add_argument('--tools', type=Path, required=True, help='Android SDK build-tools directory')
    p.add_argument('--revision', type=int, required=True)
    p.add_argument('--notes', required=True)
    p.add_argument('--url', default='', help='Optional HTTPS APK URL. Omit for local-only installation.')
    p.add_argument('--mirror', default='', help='Optional HTTPS fallback for the same APK')
    p.add_argument('--frame-limit-v1', action='store_true', help='Only for snapshots implementing PS4RT_PRESENT_LIMIT')
    p.add_argument('--bundle-mirror', default='', help='Optional HTTPS fallback for the same snapshot')
    p.add_argument('--safe-models', default='')
    p.add_argument('--system-models', default='')
    p.add_argument('--radius', type=int, default=28)
    p.add_argument('--gap', type=int, default=260)
    p.add_argument('--min-code', type=int, default=10)
    p.add_argument('--max-code', type=int)
    p.add_argument('--bundle', type=Path, help='Output a signed-manifest-bound native ZIP')
    p.add_argument('--bundle-revision', type=int)
    p.add_argument('--bundle-url', default='')
    p.add_argument('--native-dir', type=Path, help='Complete replacement snapshot for the same APK contract')
    args = p.parse_args()
    for fallback, primary in ((args.mirror,args.url),(args.bundle_mirror,args.bundle_url)):
        target = urlparse(fallback)
        if fallback and (not primary or target.scheme != 'https' or not target.hostname or target.username is not None):
            p.error('Each mirror needs a primary URL and an HTTPS address without credentials')
    if bool(args.bundle) != bool(args.bundle_revision) or ((args.bundle_url or args.native_dir) and not args.bundle):
        p.error('Supply --bundle and --bundle-revision together')
    if args.out.resolve() in (args.key.resolve(), args.apk.resolve()):
        p.error('Output must be a new manifest path')
    pub = subprocess.check_output(['openssl','pkey','-in',args.key,'-pubout','-outform','DER'])
    channel = urlparse(args.channel)
    if (channel.scheme != 'https' or not channel.hostname or channel.username is not None
            or channel.query or channel.fragment):
        p.error('Invalid update channel')
    if base64.b64encode(pub).decode() != args.public_key:
        p.error('Wrong signing key for this channel')
    subprocess.run([args.tools/'apksigner','verify',args.apk], check=True)
    badging = subprocess.check_output([args.tools/'aapt','dump','badging',args.apk], text=True)
    package, code, version = re.search(r"package: name='([^']+)' versionCode='(\d+)' versionName='([^']+)'", badging).groups()
    size = args.apk.stat().st_size
    target = urlparse(args.url)
    if not (package == args.package and (not args.url or (target.scheme == 'https' and target.hostname
            and not target.username)) and 0 < args.revision < 2**31 and 0 < len(args.notes) <= 800
            and 16 <= args.radius <= 60 and 160 <= args.gap <= 450 and size <= 256*1024**2
            and 1 <= args.min_code <= (args.max_code or int(code)) < 2**31):
        p.error('Invalid package, URL, version bounds or settings')
    payload = dict(schema=1, channel=args.channel, package=package, code=int(code), version=version, revision=args.revision,
                   minCode=args.min_code, maxCode=args.max_code or int(code), notes=args.notes,
                   bytes=size, sha256=hashlib.sha256(args.apk.read_bytes()).hexdigest(), url=args.url,
                   config=dict(tapRadiusDp=args.radius, tapGapMs=args.gap, safeModels=args.safe_models,
                               systemModels=args.system_models))
    if args.bundle:
        u = urlparse(args.bundle_url)
        if (not 1 <= args.bundle_revision < 2**31 or
                (args.bundle_url and (u.scheme != 'https' or not u.hostname or u.username is not None)) or
                args.bundle.resolve() in (args.out.resolve(), args.key.resolve(), args.apk.resolve())):
            p.error('Invalid native bundle options')
        files = {}
        with zipfile.ZipFile(args.apk) as apk, zipfile.ZipFile(args.bundle, 'x') as archive:
            for name in ('libmain.so', 'libmain_compat.so', 'libvulkan_freedreno.so'):
                body = ((args.native_dir / name).read_bytes() if args.native_dir else
                        apk.read('lib/arm64-v8a/' + name))
                if not (65536 <= len(body) <= 128*1024**2 and body[:6] == b'\x7fELF\x02\x01'
                        and body[16:20] == b'\x03\x00\xb7\x00'):
                    p.error('Expected ARM64 shared object: ' + name)
                files[name] = dict(bytes=len(body), sha256=hashlib.sha256(body).hexdigest())
                archive.writestr(zipfile.ZipInfo(name), body, compress_type=zipfile.ZIP_DEFLATED)
        blob = args.bundle.read_bytes()
        if len(blob) > 256*1024**2:
            p.error('Native snapshot exceeds the launcher limit')
        payload['native'] = dict(baseCode=int(code), abi='arm64-v8a', revision=args.bundle_revision,
                                 url=args.bundle_url, bytes=len(blob), sha256=hashlib.sha256(blob).hexdigest(),
                                 files=files)
    if args.frame_limit_v1:
        if not args.bundle:
            p.error('Frame limiting requires a compatible snapshot')
        payload['native']['frameLimitV1'] = True
    if args.mirror:
        payload['mirror'] = args.mirror
    if args.bundle_mirror:
        payload['native']['mirror'] = args.bundle_mirror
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
