#!/usr/bin/env node
// Builds the offline assistant's SD card files (firmware OfflineVoice, v123):
//   node tools/offline-pack.mjs --models <dir> --dict <cmudict.dict> --out <dir> [--phrases firmware/offline/phrases.txt]
// <models> holds one folder per esp-sr model: mn7_en and fst (multinet_model; fst needs commands_en.txt, MultiNet7 crashes
// at creation without it) and wn9_histackchan_tts3 (wakenet_model), from
// https://github.com/espressif/esp-sr/tree/master/model. The dictionary is American English: https://github.com/cmusphinx/cmudict
// Output: models.bin (4 KiB header page + esp-sr pack) and commands.txt ("action|phrase|phonemes"); copy both to /offline on the SD card.
import { existsSync, mkdirSync, readFileSync, readdirSync, writeFileSync } from "node:fs";
import { join } from "node:path";
import { pathToFileURL } from "node:url";
import { crc32 } from "node:zlib";

export const HEADER_PAGE = 4096;
const MAGIC = 0x314d4353; // "SCM1"
// ARPAbet (without stress) to MultiNet7 phoneme letters, from esp-sr tool/multinet_g2p.py.
const LETTERS = {
  AE: "a",
  N: "N",
  OW: "b",
  V: "V",
  AH: "c",
  L: "L",
  F: "F",
  EY: "d",
  S: "S",
  B: "B",
  R: "R",
  AO: "e",
  D: "D",
  EH: "f",
  IH: "g",
  G: "G",
  HH: "h",
  K: "K",
  W: "W",
  AY: "i",
  T: "T",
  M: "M",
  Z: "Z",
  DH: "j",
  ER: "k",
  P: "P",
  NG: "l",
  IY: "m",
  AA: "n",
  Y: "Y",
  UW: "o",
  CH: "p",
  JH: "q",
  ZH: "r",
  SH: "s",
  AW: "t",
  OY: "u",
  TH: "v",
  UH: "w",
};
// Unstressed function words as Americans say them in running speech; added as a second variant of the phrase.
const REDUCED = { to: "T AH0", for: "F ER0" };

const isVowel = (p) => /[0-9]$/.test(p);
/** Casual American: T between vowel sounds (or after R) and before an unstressed vowel is flapped to D; at the end of a
 * word before any vowel ("set a" = "sedda", "little" = "liddle", "it up" = "iddup"); NT before an unstressed vowel loses its T ("twenty" = "twenny"). */
export function casual(words) {
  const flat = words.flatMap((w, i) => w.split(" ").map((p) => ({ p, i })));
  const out = words.map(() => []);
  flat.forEach(({ p, i }, n) => {
    const before = flat[n - 1],
      after = flat[n + 1];
    const weak = after && (/0$/.test(after.p) || (after.i !== i && isVowel(after.p))); // word-final T: before any vowel
    if (p === "T" && before && weak) {
      if (isVowel(before.p) || before.p === "R") {
        out[i].push("D");
        return;
      }
      if (before.p === "N" && before.i === i && after.i === i) return;
    }
    out[i].push(p);
  });
  return out.map((w) => w.join(" "));
}

export function readDictionary(text) {
  const dict = new Map();
  for (const line of text.split(/\r?\n/)) {
    const [word, ...phones] = line.replace(/ #.*$/, "").trim().split(/\s+/);
    if (word && phones.length && !word.endsWith(")")) dict.set(word, phones.join(" "));
  }
  return dict;
}
export function letters(arpabet) {
  return arpabet
    .split(" ")
    .map((p) => {
      const l = LETTERS[p.replace(/[0-9]$/, "")];
      if (!l) throw new Error(`Okänt fonem: ${p}`);
      return l;
    })
    .join("");
}
/** commands.txt lines for "action|phrase" lines; unknown words are an error. */
export function buildCommands(phrasesText, dict) {
  const out = [],
    seen = new Set();
  phrasesText.split(/\r?\n/).forEach((raw, i) => {
    const line = raw.trim();
    if (!line || line.startsWith("#")) return;
    // "action|phrase|phonemes": an extra pronunciation measured on the robot (MultiNet letters), kept as written.
    const extra = /^([a-z][a-z0-9_:]{0,22})\|([a-z' ]{1,62})\|([A-Za-z][A-Za-z ]{0,61})$/.exec(line);
    if (extra) {
      if (!seen.has(extra[2])) throw new Error(`Rad ${i + 1}: extra uttal för en fras som inte finns ovanför`);
      const l = `${extra[1]}|${extra[2]}|${extra[3]}`;
      if (!out.includes(l)) out.push(l);
      return;
    }
    const m = /^([a-z][a-z0-9_:]{0,22})\|([a-z' ]{1,62})$/.exec(line);
    if (!m)
      throw new Error(`Rad ${i + 1}: skriv "åtgärd|fras" med små bokstäver och siffror som ord`);
    const [, action, phrase] = m;
    if (seen.has(phrase)) throw new Error(`Rad ${i + 1}: frasen finns redan: ${phrase}`);
    seen.add(phrase);
    const words = phrase.split(/ +/);
    const sounds = (reduced) =>
      words.map((w) => {
        const p = (reduced && REDUCED[w]) || dict.get(w);
        if (!p) throw new Error(`Rad ${i + 1}: ordet "${w}" finns inte i ordlistan`);
        return p;
      });
    const join = (list) => list.map(letters).join(" ");
    for (const p of new Set([
      join(sounds(false)),
      join(sounds(true)),
      join(casual(sounds(false))),
      join(casual(sounds(true))),
    ])) {
      if (p.length > 62) throw new Error(`Rad ${i + 1}: frasen är för lång`);
      out.push(`${action}|${phrase}|${p}`);
    }
  });
  if (!out.length || out.length > 120)
    throw new Error(`Antal fraser med varianter: ${out.length} (1-120)`);
  return out;
}
/** esp-sr's pack format (model/pack_model.py): counts, 32-byte names, offsets, then the file data. */
export function packModels(models) {
  const files = models.flatMap((m) => m.files);
  const head = 4 + models.length * 36 + files.length * 40;
  const name = (s) => {
    const b = Buffer.alloc(32);
    if (s.length > 31) throw new Error(`För långt namn: ${s}`);
    b.write(s, "latin1");
    return b;
  };
  const u32 = (n) => {
    const b = Buffer.alloc(4);
    b.writeUInt32LE(n);
    return b;
  };
  const parts = [u32(models.length)],
    data = [];
  let at = head;
  for (const m of models) {
    parts.push(name(m.name), u32(m.files.length));
    for (const f of m.files) {
      const pad = (16 - (at % 16)) % 16; // 16-byte aligned for the S3's vector instructions
      data.push(Buffer.alloc(pad), f.data);
      at += pad;
      parts.push(name(f.name), u32(at), u32(f.data.length));
      at += f.data.length;
    }
  }
  const body = Buffer.concat([...parts, ...data]);
  return Buffer.concat([body, Buffer.alloc((16 - (body.length % 16)) % 16)]);
}
export function withHeader(payload) {
  const page = Buffer.alloc(HEADER_PAGE);
  page.writeUInt32LE(MAGIC, 0);
  page.writeUInt32LE(payload.length, 4);
  page.writeUInt32LE(crc32(payload) >>> 0, 8);
  return Buffer.concat([page, payload]);
}

function main() {
  const arg = (n, d) => {
    const i = process.argv.indexOf(`--${n}`);
    return i > 0 ? process.argv[i + 1] : d;
  };
  const models = arg("models"),
    dict = arg("dict"),
    out = arg("out"),
    phrases = arg("phrases", "firmware/offline/phrases.txt");
  if (!models || !dict || !out) {
    console.error(
      "Använd: node tools/offline-pack.mjs --models <mapp> --dict <cmudict.dict> --out <mapp>",
    );
    process.exit(1);
  }
  const names = readdirSync(models).sort();
  for (const need of ["mn7_en", "wn9_histackchan_tts3"])
    if (!names.includes(need)) throw new Error(`Modellen ${need} saknas i ${models}`);
  if (!existsSync(join(models, "fst", "commands_en.txt")))
    throw new Error(`fst/commands_en.txt saknas i ${models}`);
  const bin = withHeader(
    packModels(
      names.map((n) => ({
        name: n,
        files: readdirSync(join(models, n))
          .sort()
          .map((f) => ({ name: f, data: readFileSync(join(models, n, f)) })),
      })),
    ),
  );
  const commands = buildCommands(
    readFileSync(phrases, "utf8"),
    readDictionary(readFileSync(dict, "utf8")),
  );
  mkdirSync(out, { recursive: true });
  writeFileSync(join(out, "models.bin"), bin);
  writeFileSync(join(out, "commands.txt"), commands.join("\n") + "\n");
  console.log(`models.bin ${bin.length} byte, commands.txt ${commands.length} rader -> ${out}`);
}
if (process.argv[1] && import.meta.url === pathToFileURL(process.argv[1]).href) main();
