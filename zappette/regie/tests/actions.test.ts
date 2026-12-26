import { test } from "node:test";
import assert from "node:assert/strict";
import { Limiteur, TOUCHES, hoteAdmis, lireDemande, origineAdmise } from "../src/commun/actions.ts";

const lire = (o: unknown) => lireDemande(JSON.stringify(o));

test("chaque touche prévue passe", () => {
  for (const touche of Object.keys(TOUCHES)) assert.deepEqual(lire({ t: "touche", touche }), { t: "touche", touche });
});
test("tout le reste est refusé", () => {
  for (const o of [
    { t: "touche", touche: "26" }, { t: "touche", touche: 26 }, { t: "touche", touche: "__proto__" }, { t: "touche", touche: "constructor" }, { t: "touche" },
    { t: "shell", commande: "ls" }, { t: "adb", args: ["reboot"] }, { t: "constructor", x: 1 }, { t: "__proto__", x: 1 },
    { t: "touche", touche: "ok", commande: "ls" }, { t: "cle", x: 1 }, { t: "app", nom: "x" },
    { t: "qualite", qualite: "4k" }, { t: "qualite", qualite: "toString" }, { t: "qualite", qualite: 8 }, { t: "debit", debit: 8 }, { t: "son", actif: 1 }, { t: "vu", seq: -1 }, { t: "vu", seq: 1.5 },
    { t: "texte", texte: "" }, { t: "texte", texte: "a\nb" }, { t: "texte", texte: "\u0000" }, { t: "texte", texte: "x".repeat(301) }, { t: "texte", texte: ["a"] },
    [], null, "ok", 3, {},
  ]) assert.equal(lire(o), null, JSON.stringify(o));
  assert.equal(lireDemande("pas du json"), null);
  assert.equal(lireDemande(`{"t":"texte","texte":"${"x".repeat(5000)}"}`), null);
});
test("le texte reste du texte, même s'il ressemble à une commande", () => {
  assert.deepEqual(lire({ t: "texte", texte: "$(reboot); é😀" }), { t: "texte", texte: "$(reboot); é😀" });
});
test("limite le rythme puis laisse repasser", () => {
  const l = new Limiteur(5);
  assert.equal(Array.from({ length: 10 }, () => l.passe(1000)).filter(Boolean).length, 5);
  assert.equal(l.passe(1100), false); assert.equal(l.passe(1250), true);
});
test("Origin et Host", () => {
  const a = ["http://127.0.0.1:8790", "https://pc.exemple.ts.net:8443"];
  assert.ok(origineAdmise("http://127.0.0.1:8790", "127.0.0.1:8790", a));
  assert.ok(origineAdmise("https://pc.exemple.ts.net:8443", "pc.exemple.ts.net:8443", a));
  for (const [o, h] of [[undefined, "127.0.0.1:8790"], ["null", "127.0.0.1:8790"], ["https://pirate.fr", "127.0.0.1:8790"], ["http://127.0.0.1:8790", "pirate.fr"], ["https://127.0.0.1:8790", "127.0.0.1:8790"], ["http://127.0.0.1:8790", "pc.exemple.ts.net:8443"], ["http://127.0.0.1:87900", "127.0.0.1:8790"]] as const)
    assert.equal(origineAdmise(o, h, a), false, `${o} ${h}`);
  assert.equal(hoteAdmis("pirate.fr:8790", a), false); assert.equal(hoteAdmis(undefined, a), false);
});
