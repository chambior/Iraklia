// Illustrations, les mêmes que le client C++ (`<id>.png`), hors de ce dépôt public (voir
// scripts/copy-art.mjs). Avant chaque build (ou avec `npm run art`), elles sont copiées dans
// `public/art/` avec un index ; sans index (dossier absent), tout se dessine avec des formes.

/** Image d'île entière (format de `islands.json` du client C++). */
export interface IslandSprite {
  file: string;
  tiles: [number, number][]; // centres des cases, en rayons, relatifs à la case 0
  origin: [number, number]; // centre de la case 0 dans l'image, en pixels
  radius: number; // rayon d'une case dans l'image, en pixels
  rim: boolean; // `<file>_rim.png` (bande du contour, teintée à la couleur du joueur)
  gray: boolean; // `<file>_gray.png` (voile des îles neutres)
  width: number; // taille de l'image, en pixels
  height: number;
}

export interface ArtIndex {
  files: string[]; // identifiants disponibles (nom du fichier sans `.png`)
  islands?: IslandSprite[];
}

export class Art {
  private readonly ids: Set<string>;
  readonly islands: IslandSprite[];

  constructor(
    index: ArtIndex | null = null,
    private readonly base = "art/",
  ) {
    this.ids = new Set(index?.files ?? []);
    this.islands = index?.islands ?? [];
  }

  has(id: string): boolean {
    return this.ids.has(id);
  }

  /** Adresse de l'image, ou `null` si elle manque (on dessine alors une forme). */
  url(id: string): string | null {
    return this.ids.has(id) ? `${this.base}${id}.png` : null;
  }

  get empty(): boolean {
    return this.ids.size === 0;
  }
}

export const NO_ART = new Art();

/** Charge `art/index.json` ; absent ou illisible : aucune illustration. */
export async function loadArt(fetcher: typeof fetch = fetch, base = "art/"): Promise<Art> {
  try {
    const res = await fetcher(`${base}index.json`);
    if (!res.ok) return NO_ART;
    const data = (await res.json()) as ArtIndex;
    if (!Array.isArray(data.files)) return NO_ART;
    return new Art(data, base);
  } catch {
    return NO_ART;
  }
}
