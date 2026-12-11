// Copie les illustrations dans public/art/ et écrit public/art/index.json.
// Elles ne sont pas dans ce dépôt public : on les cherche, dans l'ordre, dans le dossier donné en
// argument, dans $IRAKLIA_ART, dans client/assets/art (comme le client C++), puis dans un clone du
// dépôt privé des illustrations à côté de celui-ci (../Iraklia-assets/art).
// Usage : npm run art [-- <dossier source>]
// Avec --optional (lancé avant chaque build) : sans illustrations, on continue avec les formes.
import { copyFileSync, existsSync, mkdirSync, readFileSync, readdirSync, rmSync, writeFileSync } from "node:fs";
import { join, resolve } from "node:path";

const here = resolve(import.meta.dirname, "..");
const args = process.argv.slice(2);
const optional = args.includes("--optional");
const candidates = [
  args.find((a) => !a.startsWith("--")),
  process.env.IRAKLIA_ART,
  join(here, "../client/assets/art"),
  join(here, "../../Iraklia-assets/art"),
].filter(Boolean);
const src = resolve(candidates.find((c) => existsSync(c)) ?? candidates[0]);
const out = join(here, "public/art");
if (!existsSync(src)) {
  console.error(`Pas d'illustrations (cherchées dans : ${candidates.join(", ")}) : le client web utilisera ses formes de repli.`);
  process.exit(optional ? 0 : 1);
}
rmSync(out, { recursive: true, force: true });
mkdirSync(out, { recursive: true });
const files = [];
for (const name of readdirSync(src, { recursive: true })) {
  const rel = String(name).replaceAll("\\", "/");
  if (!rel.endsWith(".png") || rel.split("/").pop().startsWith("_")) continue;
  mkdirSync(join(out, rel, ".."), { recursive: true });
  copyFileSync(join(src, rel), join(out, rel));
  files.push(rel.slice(0, -4)); // identifiant : chemin relatif sans « .png » (ex. islands/n2_0.0-0.1)
}
/** Largeur et hauteur d'un PNG (en-tête IHDR). */
function pngSize(path) {
  const b = readFileSync(path);
  return [b.readUInt32BE(16), b.readUInt32BE(20)];
}
let islands = [];
if (existsSync(join(src, "islands.json"))) {
  islands = JSON.parse(readFileSync(join(src, "islands.json"), "utf8")).map((i) => {
    const id = i.file.replace(/\.png$/, "");
    const [width, height] = pngSize(join(out, `${id}.png`));
    return { file: id, tiles: i.tiles, origin: i.origin, radius: i.radius, rim: files.includes(`${id}_rim`), gray: files.includes(`${id}_gray`), width, height };
  });
}
writeFileSync(join(out, "index.json"), JSON.stringify({ files: files.sort(), islands }, null, 1));
console.log(`${files.length} illustrations et ${islands.length} îles copiées dans ${out}`);
