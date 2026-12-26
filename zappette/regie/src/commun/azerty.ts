/**
 * Le clavier TCL en français intercepte les touches et les relit à leur place sur un clavier AZERTY : le texte
 * injecté par scrcpy, prévu pour un QWERTY, arrive faux (« m » devient « , »), et il ignore « coller ».
 * On appuie donc sur la touche qui donne le bon caractère. Relevé sur une TCL 75Q7C.
 */
export interface Appui { code: number; avec?: "maj" | "altgr" }

const A = 29, ESPACE = 62, CIRCONFLEXE = 71;
const lettres: Record<string, string> = { a: "q", q: "a", z: "w", w: "z" };
const TABLE = new Map<string, Appui>([[" ", { code: ESPACE }], ["m", { code: 74 }], ["M", { code: 74, avec: "maj" }]]);
for (const c of "abcdefghijklnopqrstuvwxyz") {
  const code = A + (lettres[c] ?? c).charCodeAt(0) - 97;
  TABLE.set(c, { code }).set(c.toUpperCase(), { code, avec: "maj" });
}
for (let i = 0; i < 10; i++) TABLE.set(String(i), { code: 7 + i });
for (const [touche, simple, maj] of [[41, ",", "?"], [55, ";", "."], [56, ":", "/"], [76, "!", "§"], [75, "ù", "%"], [72, "$", "£"], [69, ")", "°"], [70, "=", "+"], [73, "*", "µ"]] as const)
  TABLE.set(simple, { code: touche }).set(maj, { code: touche, avec: "maj" });
for (const [code, c] of [[7, "@"], [10, "#"], [12, "["]] as const) TABLE.set(c, { code, avec: "altgr" });

const MORTES: Record<string, Appui> = { "\u0302": { code: CIRCONFLEXE }, "\u0308": { code: CIRCONFLEXE, avec: "maj" } };

/** Les appuis pour écrire [texte]. « é », « è », « à » et « ç » perdent leur signe ; un caractère impossible (« - », « ' », « _ ») est rendu dans [perdus]. */
export function enAzerty(texte: string): { appuis: Appui[]; perdus: string[] } {
  const appuis: Appui[] = [], perdus: string[] = [];
  for (const c of texte.normalize("NFC")) {
    const direct = TABLE.get(c);
    if (direct) { appuis.push(direct); continue; }
    const [base, signe, trop] = c.normalize("NFD");
    const lettre = TABLE.get(base!);
    if (!signe || trop || !lettre) { perdus.push(c); continue; }
    const morte = MORTES[signe];
    if (morte) appuis.push(morte);
    appuis.push(lettre);
  }
  return { appuis, perdus };
}

export const estClavierAzerty = (methode: string, langue: string) => methode.trim().startsWith("com.tcl.inputmethod") && /^fr\b/.test(langue.trim());
