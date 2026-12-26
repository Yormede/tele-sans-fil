#!/bin/sh
# Essai groupé sur la vraie télé, 15 à 20 min, muet : TELE=adresse ADB=chemin/adb sh essai-suite.sh [son|depart|blocage|coupures ...]
cd "$(dirname "$0")"; export VOLUME=0 LIGNES=0 MSYS_NO_PATHCONV=1; P=fr.telesansfil.recepteur; T=essai-tele.sh; J=build/suite.txt; : > $J
a() { "$ADB" -s "$TELE:5555" "$@" < /dev/null; }
dit() { echo "$@" | tee -a $J; }
s() { SERIES="$1" sh $T series 2>&1 | grep -vE "affichage|sh -c|PSS|Thermal" | tee -a $J; if grep -qE "reprend la télé|: arrêt" $J; then sh $T nettoyer; exit 1; fi; }
ouvre() { EXTRA="$1" sh $T ouvrir | tee -a $J; grep -q ": arrêt" $J && exit 1; return 0; }
premier() { python - "$@" <<'E'
import csv,sys
for e in sys.argv[1:]:
    r=[x for x in csv.DictReader(open('build/essai-tele.csv')) if x['essai']==e]; g=[x for x in r if int(x['affichees'])>0]
    if not g: print('  ',e,': aucune image'); continue
    i=int(g[0]['s']); print('  ',e,': image des la seconde',i,'| latence a +2 s',(g[2] if len(g)>2 else g[-1])['total_p50'],'puis',[x['total_p50'] for x in g[5::10]],'| arrets',g[-1]['arrets'],'| perdus',g[-1]['perdus'],'abandonnes',g[-1]['abandonnes'])
E
}
for k in ${*:-son depart blocage coupures}; do dit "### $k $(date +%T)"; case $k in
son) sh $T ouvrir >/dev/null; a logcat -T 1 -s EcranSansFil:V > build/son.txt & L=$!; ouvre "--ez mesure_son true"; for i in $(seq 1 30); do sleep 4; grep -q "mesure du son : fini" build/son.txt && break; done; kill $L; grep -aoE "(AAudio usage|AudioTrack usage).*" build/son.txt | tee -a $J ;;
depart) ouvre; s "verr-1 verrouille 3840x2160 60000 45"; premier verr-1 | tee -a $J; s "verr-2 verrouille 1920x1080 25000 30"; premier verr-2 | tee -a $J; s "rapide-1 rapide 3840x2160 60000 45"; premier rapide-1 | tee -a $J; grep -aoE "chemin du son.*" build/journal-tele.txt | sort -u | tail -3 | tee -a $J ;;
blocage) for g in ${GRADES:-1 2 3}; do ouvre "--eia bloque 8,$g"; s "bloc-$g ${MODE:-rapide} 1920x1080 25000 28"; python - bloc-$g <<'E' | tee -a $J
import csv,sys
r=[x for x in csv.DictReader(open('build/essai-tele.csv')) if x['essai']==sys.argv[1]]; v=[int(x['affichees']) for x in r]; print('   images par seconde',[max(0,b-a) if b>=a else b for a,b in zip(v,v[1:])])
E
  grep -aoE "(image bloquée|surface|réouverture).*" build/journal-tele.txt | sort -u | tee -a $J; done
  dit "réouvertures brutales"; for i in ${BRUTAL-1 2 3 4}; do a shell am force-stop $P; a shell am start -n $P/.MainActivity >/dev/null; sleep 2; a shell am force-stop $P; sleep 1; ouvre; s "brutal-$i rapide 1920x1080 25000 8"; done ;;
coupures) ouvre; s "coup-verr verrouille 3840x2160 60000 40 6"
  ( sleep 12; date +%s > build/ma-touche; a shell input keyevent 3; date +%s > build/ma-touche; sleep 1; a shell am start -n $P/.MainActivity >/dev/null ) & SERIES="accueil-1s rapide 1920x1080 25000 28"; ./build/essai_tele2.exe "$TELE" accueil-1s rapide 1920x1080 25000 28 | tee -a $J; wait
  ( sleep 10; date +%s > build/ma-touche; a shell input keyevent 3; date +%s > build/ma-touche; sleep 8; a shell am start -n $P/.MainActivity >/dev/null ) & ./build/essai_tele2.exe "$TELE" accueil-8s rapide 1920x1080 25000 34 | tee -a $J; wait
  dit "arrêt brutal du PC"; ./build/essai_tele2.exe "$TELE" brutal rapide 1920x1080 25000 60 >/dev/null & E=$!; sleep 9; kill -9 $E; sleep 6; a shell uiautomator dump /data/local/tmp/e.xml >/dev/null; a shell cat /data/local/tmp/e.xml | grep -oE 'text="[^"]+"' | head -3 | sed 's/[0-9.]\{7,\}/IP/' | tee -a $J; a shell rm -f /data/local/tmp/e.xml; s "apres-brutal rapide 1920x1080 25000 10" ;;
esac; done
dit "### fini $(date +%T)"
