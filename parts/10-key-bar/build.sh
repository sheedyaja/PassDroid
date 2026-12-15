#!/bin/bash
# Build and sign out/key-bar.apk with the Android command line tools (no Gradle). Signed with the volume-bubble key, which stays in
# ~/passport-root: keep it, an update must be signed with the same key.
set -eu
cd "$(dirname "$0")"
SDK=${ANDROID_SDK:-/opt/homebrew/share/android-commandlinetools}; BT=$SDK/build-tools/35.0.0; JAR=$SDK/platforms/android-35/android.jar
export JAVA_HOME=${JAVA_HOME_17:-/opt/homebrew/opt/openjdk@17/libexec/openjdk.jdk/Contents/Home}; export PATH=$JAVA_HOME/bin:$PATH
KEY=$HOME/passport-root/volume-bubble.keystore
rm -rf out; mkdir -p out/gen out/cls
"$BT/aapt2" compile --dir res -o out/res.zip
"$BT/aapt2" link -o out/u.apk -I "$JAR" --manifest AndroidManifest.xml --java out/gen out/res.zip
javac -nowarn -source 8 -target 8 -bootclasspath "$JAR" -d out/cls $(find src out/gen -name '*.java') 2>&1 | grep -v '^warning\|^Note\|^[0-9]* warning' || true
"$BT/d8" --release --min-api 26 --lib "$JAR" --output out $(find out/cls -name '*.class')
(cd out && zip -q u.apk classes.dex)
"$BT/zipalign" -f 4 out/u.apk out/a.apk
[ -f "$KEY" ] || (umask 077; keytool -genkeypair -keystore "$KEY" -storepass passport -alias vb -keyalg RSA -keysize 2048 -validity 10000 -dname CN=volume-bubble >/dev/null 2>&1)
"$BT/apksigner" sign --ks "$KEY" --ks-pass pass:passport --out out/key-bar.apk out/a.apk
"$BT/apksigner" verify out/key-bar.apk && ls -l out/key-bar.apk
