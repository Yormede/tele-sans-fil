import { test } from "node:test";
import assert from "node:assert/strict";
import { enAzerty, estClavierAzerty } from "../src/commun/azerty.ts";

test("les lettres déplacées de l'AZERTY visent la bonne touche", () => {
  assert.deepEqual(enAzerty("azqwm").appuis.map((a) => a.code), [45, 51, 29, 54, 74]);
  assert.deepEqual(enAzerty("bM").appuis, [{ code: 30 }, { code: 74, avec: "maj" }]);
});
test("les accents passent par les touches mortes, é et ç perdent leur signe", () => {
  assert.deepEqual(enAzerty("ê").appuis, [{ code: 71 }, { code: 33 }]);
  assert.deepEqual(enAzerty("éç").appuis, [{ code: 33 }, { code: 31 }]);
  assert.deepEqual(enAzerty("e\u0302"), enAzerty("ê"));
});
test("« @ » passe, l'impossible est signalé", () => {
  assert.deepEqual(enAzerty("ab1@c").perdus, []);
  assert.deepEqual(enAzerty("l'a-b_😀").perdus, ["'", "-", "_", "😀"]);
});
test("seul le clavier TCL en français est concerné", () => {
  assert.ok(estClavierAzerty("com.tcl.inputmethod.international/.T_IME\n", "fr-FR\n"));
  assert.ok(!estClavierAzerty("com.tcl.inputmethod.international/.T_IME", "en-US"));
  assert.ok(!estClavierAzerty("com.google.android.inputmethod.latin/x", "fr-FR"));
});
