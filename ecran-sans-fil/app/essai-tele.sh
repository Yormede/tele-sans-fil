#!/bin/sh
# Essai sur la vraie télé, environ 25 minutes. TELE : adresse ; à lancer seulement quand rien ne joue sur la télé.
#   sh essai-tele.sh preparer | associer | series | nettoyer
cd "$(dirname "$0")"; export MSYS_NO_PATHCONV=1; : "${TELE:?}"; ADB="${ADB:-adb}"; P=fr.telesansfil.recepteur
a() { "$ADB" -s "$TELE:5555" "$@"; }
libre() { a shell dumpsys media_session | grep -q 'state=PLAYING(3)' && { echo "Une lecture est en cours sur la télé : arrêt."; exit 1; }; return 0; }
devant() { a shell dumpsys activity activities | grep -m1 topResumedActivity | grep -q $P; }
releve() { a shell "dumpsys meminfo $P | grep -E 'TOTAL PSS' ; dumpsys thermalservice | grep -m1 'Thermal Status'; top -b -n1 -o PID,%CPU,ARGS | grep -m1 $P" 2>/dev/null; }
case "$1" in
preparer) libre; a shell dumpsys activity activities | grep -m1 topResumedActivity > build/tele-avant.txt; cat build/tele-avant.txt; a install build/ecran-sans-fil.apk || exit 1; libre; a shell am start -n $P/.MainActivity; sleep 3; devant && echo "appli ouverte" ;;
associer) devant || exit 1; rm -f build/code-pipe; mkfifo build/code-pipe; ./build/essai_tele2.exe associer "$TELE" < build/code-pipe & exec 3> build/code-pipe; sleep 4
  a shell uiautomator dump /data/local/tmp/ecran-sf.xml > /dev/null; C=$(a shell cat /data/local/tmp/ecran-sf.xml | grep -oE 'text="[0-9]{6}"' | grep -oE '[0-9]{6}'); a shell rm -f /data/local/tmp/ecran-sf.xml
  [ -n "$C" ] || { echo "code non lu"; exec 3>&-; exit 1; }; echo "$C" >&3; sleep 1; a shell input keyevent 23; wait; rm -f build/code-pipe ;;
series) rm -f build/essai-tele.csv; a logcat -c -b main 2>/dev/null; while read -r n m t k s c; do libre; devant || { echo "l'appli n'est plus au premier plan : arrêt"; exit 1; }; echo "== $n ($m $t, $k kbit/s)"; ./build/essai_tele2.exe "$TELE" "$n" "$m" "$t" "$k" "$s" $c < /dev/null; releve; sleep 2; done <<L
1080p-rapide rapide 1920x1080 25000 60
1440p-rapide rapide 2560x1440 40000 60
4k-rapide rapide 3840x2160 60000 90
4k-leger-rapide rapide 3840x2160 35000 60
1080p-verrouille verrouille 1920x1080 25000 120
4k-verrouille verrouille 3840x2160 60000 120
coupure-6s verrouille 1920x1080 25000 40 6
hautparleur hp 1920x1080 25000 60
L
  a logcat -d -s EcranSansFil:I | tail -30 ;;
nettoyer) a shell am force-stop $P; a shell input keyevent 3; echo "télé rendue sur l'accueil ; l'appli reste installée" ;;
esac
