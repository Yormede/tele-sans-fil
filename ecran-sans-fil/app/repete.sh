#!/bin/sh
# Démarrages répétés sur la télé, pour compter les images figées : sh repete.sh nombre [secondes]
cd "$(dirname "$0")"; export MSYS_NO_PATHCONV=1 VOLUME=0 LIGNES=0; N=${1:-10}; S=""; M="verrouille rapide"; D="1920x1080 3840x2160"
i=0; while [ $i -lt $N ]; do m=$([ $((i % 2)) = 0 ] && echo verrouille || echo rapide); d=$([ $((i / 2 % 2)) = 0 ] && echo 1920x1080 || echo 3840x2160); S="$S
d$i-$m-${d%x*} $m $d 40000 ${2:-9}"; i=$((i+1)); done; SERIES="${S#?}" sh essai-tele.sh series > build/repete.txt 2>&1; grep -E "reprend|arrêt$" build/repete.txt
python - <<'E'
import csv,re
r=list(csv.DictReader(open('build/essai-tele.csv'))); out=[]
for e in dict.fromkeys(x['essai'] for x in r):
    v=[int(x['affichees']) for x in r if x['essai']==e]; first=next((i for i,a in enumerate(v) if a),None); fig=sum(1 for a,b in zip(v,v[1:]) if a and b-a<30 and b-a!=0 or a and b<=a); out.append((e,first and first+1,fig,v[-1]))
print('fige :',[o for o in out if o[2]>1 or o[1] is None],'sur',len(out)); print('premiere image a la s',[o[1] for o in out])
E
grep -oE "relances [0-9]+" build/journal-tele.txt | tail -1; "$ADB" -s "$TELE:5555" shell "logcat -d -T 2000 | grep -c 'Slow dispatch.*FrameHandler'" </dev/null
