#!/usr/bin/env bash
# Host tests use only SDK stubs, synthetic saves and ephemeral signing keys.
set -eu
cd "$(dirname "$0")/../.."
out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT
json=${JSON_JAR:-"$out/json.jar"}
if [ ! -f "$json" ]; then
    curl -fsSL --retry 3 https://repo.maven.apache.org/maven2/org/json/json/20240303/json-20240303.jar -o "$out/json.jar"
    json="$out/json.jar"
fi
python3 - "$json" <<'PY'
import hashlib, pathlib, sys
if hashlib.sha256(pathlib.Path(sys.argv[1]).read_bytes()).hexdigest() != '3cf6cd6892e32e2b4c1c39e0f52f5248a2f5b37646fdfbb79a66b46b618414ed':
    sys.exit('Unexpected org.json dependency')
PY
cp="$out:$json:$ANDROID_HOME/platforms/android-35/android.jar"
javac --release 17 -d "$out" -cp "$cp" -sourcepath android/app/src/main/java android/scripts/*Test.java
for test in AndroidGamepad FloatingStick GameArchive PlayerTools SavePicker SaveReview StartupPolicy TapSequence TouchTarget VirtualPad UpdateLifecycle; do
    java -ea -cp "$cp" "dev.wie.ps4recomp.${test}Test"
    echo "$test passed"
done
if [ -n "${SRW_TEST_FIXTURES:-}" ]; then
    java -cp "$cp" dev.wie.ps4recomp.UpdateLifecycleTest "$SRW_TEST_FIXTURES"
fi
