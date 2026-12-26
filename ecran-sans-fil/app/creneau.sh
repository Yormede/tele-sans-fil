#!/bin/sh
# Créneau sur la vraie télé, environ 1 h 25 : TELE=adresse ADB=chemin/adb sh creneau.sh [court]
# Étapes : « court » s'arrête avant l'heure, « heure » ne fait qu'elle (CALAGE=0 pour couper le calage).
# Tout est muet. S'arrête si quelqu'un reprend la télé.
cd "$(dirname "$0")"; T=essai-tele.sh; export VOLUME=0 LIGNES=0; J=build/creneau.txt; : > $J
rendre() { sh $T nettoyer | tee -a $J; exit "${1:-0}"; }
s() { echo "### $1" | tee -a $J; SERIES="$2" sh $T series 2>&1 | tee -a $J; grep -qE "reprend la télé|arrêt$|: arrêt" $J && rendre 1; return 0; }
pc_libre() { N=$(powershell.exe -NoProfile -ExecutionPolicy Bypass -File tests/etat_ecrans.ps1 | grep -oE 'depuis [0-9]+' | cut -d' ' -f2); [ "${N:-0}" -ge 600 ] || { echo "PC utilisé il y a $N s : essai du bureau sauté" | tee -a $J; return 1; }; }
sh $T preparer | tee -a $J; grep -q "appli ouverte" $J || rendre 1
if [ "$1" != heure ]; then
for i in 1 2; do for c in 1 0; do export CALAGE=$c; s "calage $c, passage $i" "1440p-calage$c-$i rapide 2560x1440 60000 30
4k-calage$c-$i rapide 3840x2160 60000 30"; done; done; unset CALAGE
s "verrouillé 4K avec coupure de 6 s" "4k-verrouille verrouille 3840x2160 60000 80 6"
export BUREAU=copie; pc_libre && s "copie du vrai bureau" "copie rapide 2560x1440 40000 40"
export BUREAU=ecran2; pc_libre && s "deuxième écran" "ecran2 rapide 3840x2160 60000 40"; unset BUREAU
powershell.exe -NoProfile -ExecutionPolicy Bypass -File tests/etat_ecrans.ps1 | tee -a $J
fi
[ "$1" = court ] && exit 0
s "une heure en continu" "une-heure ${MODE:-rapide} 3840x2160 60000 3600"
rendre
