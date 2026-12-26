import { test } from "node:test";
import assert from "node:assert/strict";
import { CIBLE, Synchro } from "../src/commun/synchro.ts";

const D = 0.02, BASE = 5_000_000_000;
/** Un paquet de son toutes les 20 ms. `derive` : la télé va un peu plus vite ou plus lentement. */
function jouer(s: Synchro, debut: number, n: number, ptsDebut = BASE, derive = 1) {
  let r; for (let i = 0; i < n; i++) r = s.son(ptsDebut + i * D * 1e6, D, debut + (i * D) / derive);
  return r!;
}
test("le premier son garde une petite réserve, la suite s'enchaîne", () => {
  const s = new Synchro();
  assert.deepEqual(s.son(BASE, D, 10), { heure: 10 + CIBLE, vitesse: 1, recale: false });
  const b = s.son(BASE + D * 1e6, D, 10 + D);
  assert.ok(Math.abs(b.heure - (10 + CIBLE + D)) < 1e-9); assert.equal(b.recale, false);
});
test("l'image attend que le son arrive à son horodatage", () => {
  const s = new Synchro(); jouer(s, 10, 5);
  const pts = [BASE, BASE + 16_000, BASE + 33_000];
  assert.equal(s.image(pts, 10 + CIBLE - 0.01).retirer, 0);
  assert.equal(s.image(pts, 10 + CIBLE + 0.02).retirer, 2);
  assert.equal(s.image(pts, 10 + CIBLE + 0.04).retirer, 3);
});
test("sans son, la dernière image part tout de suite", () => {
  assert.deepEqual(new Synchro().image([1, 2, 3], 0), { retirer: 3, recaler: false });
});
test("son bloqué : l'image continue en direct, puis les deux se recalent sur la même horloge", () => {
  const s = new Synchro(); jouer(s, 10, 50); // réserve jusqu'à 11,08
  assert.equal(s.horloge(11.5), null);
  assert.equal(s.image([BASE + 1_500_000], 11.5).retirer, 1);
  const r = s.son(BASE + 2_000_000, D, 12);
  assert.equal(r.recale, true);
  assert.ok(Math.abs(s.horloge(r.heure)! - (BASE + 2_000_000)) < 1);
  assert.equal(s.image([BASE + 2_000_000], r.heure - 0.01).retirer, 0);
  assert.equal(s.image([BASE + 2_000_000], r.heure + 0.001).retirer, 1);
});
test("image bloquée : on recale les deux avec plus de réserve, sans réagir à une seule image en retard", () => {
  const s = new Synchro(); jouer(s, 10, 100);
  const h = 11.5, pts = s.horloge(h)! - 300_000;
  assert.equal(s.image([pts], h).recaler, false);
  for (let i = 0; i < 3; i++) assert.equal(s.image([pts], h).recaler, false);
  assert.equal(s.image([pts], h).recaler, true);
  assert.equal(s.horloge(h), null);
  assert.ok(s.cible > 0.35 && s.cible <= 0.45);
});
test("un paquet de retard livré d'un coup ne fait pas grossir la réserve", () => {
  const s = new Synchro(); jouer(s, 10, 10);
  let max = 0;
  for (let i = 10; i < 200; i++) { const r = s.son(BASE + i * D * 1e6, D, 10.2); max = Math.max(max, r.heure - 10.2); }
  assert.ok(max < 0.45, `réserve ${max}`); assert.ok(s.recalages > 0);
});
for (const derive of [1.0005, 0.9995]) test(`dérive d'horloge ${derive} pendant une heure : ni coupure ni accumulation`, () => {
  const s = new Synchro(), n = 180_000;
  const r = jouer(s, 10, n, BASE, derive);
  const reserve = r.heure - (10 + ((n - 1) * D) / derive);
  assert.equal(s.recalages, 0); assert.ok(Math.abs(reserve - CIBLE) < 0.02, `réserve ${reserve}`);
});
test("un trou dans les horodatages recale", () => {
  const s = new Synchro(); jouer(s, 10, 10);
  assert.equal(s.son(BASE + 5_000_000, D, 10.2).recale, true);
});
