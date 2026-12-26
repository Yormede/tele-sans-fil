#!/bin/sh
# Essai sur la vraie télé, environ 25 minutes. TELE : adresse ; à lancer seulement quand rien ne joue sur la télé.
#   sh essai-tele.sh preparer | associer | series | nettoyer
cd "$(dirname "$0")"; export MSYS_NO_PATHCONV=1; : "${TELE:?}"; ADB="${ADB:-adb}"; P=fr.telesansfil.recepteur
a() { "$ADB" -s "$TELE:5555" "$@" < /dev/null; }
lecture() { a shell dumpsys media_session | grep -q 'state=PLAYING(3)'; }
# Âge en ms de la dernière touche ; celles que ce script envoie sont notées dans build/ma-touche.
age() { a shell dumpsys power | grep -m1 ' lastUserActivityTime=' | grep -oE '[0-9]+ ms ago' | cut -d' ' -f1; }
touche() { G=$(age); [ -z "$G" ] && return 1; [ "$G" -gt "${1:-120000}" ] && return 1; M=$(cat build/ma-touche 2>/dev/null || echo 0); D=$(( $(date +%s) - G / 1000 - M )); [ "$D" -gt 3 ]; }
libre() { lecture && { echo "Une lecture est en cours sur la télé : arrêt."; exit 1; }; touche && { echo "Touche de télécommande récente : arrêt."; exit 1; }; return 0; }
appui() { date +%s > build/ma-touche; a shell input keyevent "$1"; date +%s > build/ma-touche; }
devant() { a shell dumpsys activity activities | grep -m1 topResumedActivity | grep -q $P; }
releve() { a shell "dumpsys meminfo $P | grep -E 'TOTAL PSS' ; dumpsys thermalservice | grep -m1 'Thermal Status'; top -b -n1 -o PID,%CPU,ARGS | grep -m1 $P" 2>/dev/null; }
case "$1" in
preparer) libre; a shell dumpsys activity activities | grep -m1 topResumedActivity > build/tele-avant.txt; cat build/tele-avant.txt; a install -r build/ecran-sans-fil.apk || exit 1; libre; a shell am start -n $P/.MainActivity $EXTRA; sleep 3; devant && echo "appli ouverte" ;;
ouvrir) libre; a shell am force-stop $P; sleep 2; a shell am start -n $P/.MainActivity $EXTRA > /dev/null; sleep 6; devant || exit 1 ;;
associer) devant || exit 1; rm -f build/code-essai; ./build/essai_tele2.exe associer "$TELE" build/code-essai & sleep 4
  a shell uiautomator dump /data/local/tmp/ecran-sf.xml > /dev/null; C=$(a shell cat /data/local/tmp/ecran-sf.xml | grep -oE 'text="[0-9]{6}"' | grep -oE '[0-9]{6}'); a shell rm -f /data/local/tmp/ecran-sf.xml
  [ -n "$C" ] || { echo "code non lu"; kill %1; exit 1; }; echo "$C" > build/code-t; mv build/code-t build/code-essai; sleep 2; appui 23; wait; rm -f build/code-essai; [ -s build/cle-essai ] ;;
series) rm -f build/essai-tele.csv; "$ADB" -s "$TELE:5555" logcat -T 1 -s EcranSansFil:V AndroidRuntime:E < /dev/null > build/journal-tele.txt & L=$!; while read -r n m t k s c; do libre; devant || { echo "l'appli n'est plus au premier plan : arrêt"; kill $L; exit 1; }; echo "== $n ($m $t, $k kbit/s)"; ./build/essai_tele2.exe "$TELE" "$n" "$m" "$t" "$k" "$s" $c < /dev/null & E=$!
  ( sleep $((s - 6)); N=$(a shell dumpsys SurfaceFlinger --list | grep "SurfaceView.*$P" | grep BLAST | grep -v Background | head -1 | tr -d '\r' | sed 's/^RequestedLayerState{//; s/ parentId.*//'); a shell "dumpsys SurfaceFlinger --latency '$N'" | python -c "
import sys
v=[list(map(int,l.split())) for l in sys.stdin if len(l.split())==3]
v=[x for x in v if x[1]>0 and x[1]<1<<62]
d=sorted((x[1]-x[0])/1e6 for x in v); g=sorted((b[1]-a[1])/1e6 for a,b in zip(v,v[1:]))
q=lambda d,p:d[min(len(d)-1,int(len(d)*p))]
print('  affichage : %d images, demande vers affichage mediane %.1f p95 %.1f p99 %.1f ms ; intervalle mediane %.1f max %.1f ms, %d trous'%(len(d),q(d,.5),q(d,.95),q(d,.99),q(g,.5),g[-1],sum(x>25 for x in g)) if len(d)>5 else '  affichage : pas de donnees')
" ) &
  while kill -0 $E 2>/dev/null; do sleep 4; if touche 8000 || lecture; then echo "Quelqu’un reprend la télé : arrêt"; kill $E; a shell am force-stop $P; kill $L; exit 1; fi; done; releve; sleep 2; done <<L
${SERIES:-1080p-rapide rapide 1920x1080 35000 40}
L
  kill $L; [ -n "$SANS_JOURNAL" ] || cut -c1-19,47- build/journal-tele.txt | grep -vE 'beginning' | cut -c1-330 | tail -${LIGNES:-60} ;;
nettoyer) a shell am force-stop $P; appui 3; echo "télé rendue sur l'accueil ; l'appli reste installée" ;;
esac
