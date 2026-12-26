#!/bin/sh
# Construit build/ecran-sans-fil.apk sans Gradle. PAQUET : autre identifiant, pour installer un essai à côté de l'appli. OPENSSL : dossier avec include/ et armeabi-v7a/libcrypto.a. CLE : keystore de signature.
set -e
cd "$(dirname "$0")"; export MSYS_NO_PATHCONV=1
S=$(cygpath -m "${ANDROID_HOME:-C:/dev/android-sdk}"); B=$S/build-tools/36.0.0; P=$S/platforms/android-36/android.jar; JAVA_HOME=$(cygpath -m "${JAVA_HOME:-C:/dev/jdk21}"); export JAVA_HOME; J=$JAVA_HOME/bin
: "${OPENSSL:?}" "${CLE:?}"; W=build/tele; rm -rf $W; mkdir -p $W/classes $W/apk/lib/armeabi-v7a
"$S/ndk/28.2.13676358/toolchains/llvm/prebuilt/windows-x86_64/bin/clang++.exe" --target=armv7a-linux-androideabi30 -mfpu=neon -std=c++17 -O2 -Wall -Wextra -Wno-deprecated-declarations -fPIC -shared -static-libstdc++ -Wl,--no-undefined -Wl,--exclude-libs,ALL -Wl,-z,max-page-size=16384 -I"$OPENSSL/include" -o $W/apk/lib/armeabi-v7a/librecepteur.so tele/jni/tele.cpp commun/crypto_openssl.cpp "$OPENSSL/armeabi-v7a/libcrypto.a" -laaudio -lmediandk -landroid -llog -ldl
"$S/ndk/28.2.13676358/toolchains/llvm/prebuilt/windows-x86_64/bin/llvm-strip.exe" $W/apk/lib/armeabi-v7a/librecepteur.so
"$J/javac" -encoding UTF-8 --release 17 -Xlint:-options -cp "$P" -d $W/classes $(find tele/src -name '*.java')
"$J/java" -cp "$B/lib/d8.jar" com.android.tools.r8.D8 --release --min-api 30 --lib "$P" --output $W/apk $(find $W/classes -name '*.class')
"$B/aapt2.exe" compile --dir tele/res -o $W/res.zip; "$B/aapt2.exe" link ${PAQUET:+--rename-manifest-package "$PAQUET"} -o $W/brut.apk -I "$P" --manifest tele/AndroidManifest.xml $W/res.zip
(cd $W/apk && "$J/jar" uf ../brut.apk classes.dex lib); "$B/zipalign.exe" -f -p 4 $W/brut.apk $W/aligne.apk
"$J/java" -jar "$B/lib/apksigner.jar" sign --ks "$CLE" --ks-pass "file:$CLE.mdp" --out build/ecran-sans-fil.apk $W/aligne.apk
"$J/java" -jar "$B/lib/apksigner.jar" verify build/ecran-sans-fil.apk; "$B/aapt2.exe" dump badging build/ecran-sans-fil.apk | grep -E "package:|native-code|uses-permission|leanback"; ls -l build/ecran-sans-fil.apk; sha256sum build/ecran-sans-fil.apk
