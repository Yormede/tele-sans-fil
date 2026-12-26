#!/bin/sh
# Créneau sur la vraie télé, environ 1 h 25 : TELE=adresse ADB=chemin/adb sh creneau.sh [court]
# Tout est muet. S'arrête si quelqu'un reprend la télé. « court » saute l'heure en continu.
cd "$(dirname "$0")"; T=essai-tele.sh; export VOLUME=0 LIGNES=0; J=build/creneau.txt; : > $J
rendre() { sh $T nettoyer | tee -a $J; exit "${1:-0}"; }
s() { echo "### $1" | tee -a $J; SERIES="$2" sh $T series 2>&1 | tee -a $J; grep -qE "reprend la télé|arrêt$|: arrêt" $J && rendre 1; return 0; }
pc_libre() { N=$(powershell.exe -NoProfile -ExecutionPolicy Bypass -File tests/etat_ecrans.ps1 | grep -oE 'depuis [0-9]+' | cut -d' ' -f2); [ "${N:-0}" -ge 600 ] || { echo "PC utilisé il y a $N s : essai du bureau sauté" | tee -a $J; return 1; }; }
sh $T preparer | tee -a $J; grep -q "appli ouverte" $J || rendre 1
s "début du 4K" "4k-depart-1 rapide 3840x2160 60000 25
4k-depart-2 rapide 3840x2160 60000 25
4k-depart-3 rapide 3840x2160 60000 25"
export RAMPE=0; s "début du 4K sans montée progressive" "4k-direct rapide 3840x2160 60000 25"; unset RAMPE
s "verrouillé" "1080p-verrouille verrouille 1920x1080 35000 90
4k-verrouille verrouille 3840x2160 60000 90 6"
export BUREAU=copie; pc_libre && s "copie du vrai bureau" "copie rapide 2560x1440 40000 40"
export BUREAU=ecran2; pc_libre && s "deuxième écran" "ecran2 verrouille 3840x2160 60000 60"; unset BUREAU
powershell.exe -NoProfile -ExecutionPolicy Bypass -File tests/etat_ecrans.ps1 | tee -a $J
[ "$1" = court ] || s "une heure en continu" "une-heure verrouille 3840x2160 60000 3600"
rendre
