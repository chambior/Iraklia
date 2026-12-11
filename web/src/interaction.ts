// Interface des actions : transforme les actions légales (message `legal`) en clics sur le plateau
// et en boutons. Le serveur dit ce qui est permis ; ici on ne fait que choisir parmi ces actions
// et la renvoyer telle quelle (`send`). Aucune règle n'est recalculée.
import type { Tile } from "./board";
import {
  type Action,
  type HexKey,
  LegalActions,
  type MoveOption,
  describeEffect,
  hexKey,
} from "./actions";
import { buildingName, creatureEffect, creatureName } from "./names";
import { h } from "./panels";
import type { GameView } from "./state";

export type Mode = "recruit" | "move" | "build" | "creature";

const MODE_LABELS: Record<Mode, string> = {
  recruit: "Recruter",
  move: "Déplacer",
  build: "Construire",
  creature: "Créatures",
};

/** Ce que le plateau doit mettre en évidence. */
export interface Highlights {
  tiles: Set<HexKey>; // cases de mer
  islands: Set<number>; // îles entières
  selectedTile: HexKey | null;
  selectedIsland: number | null;
}

type Origin = { kind: "fleet"; key: HexKey } | { kind: "troop"; island: number };

export class ActionController {
  private legal: LegalActions | null = null;
  private mode: Mode | null = null;
  private origin: Origin | null = null;
  private buildIsland: number | null = null;
  private countChoice: { label: string; options: MoveOption[] } | null = null;
  private busy = false;
  /** Dieu dont la case « +10 » de la piste est armée (mise = 10 + case). */
  armed: string | null = null;
  /** Carte de créature choisie sur la piste. */
  creatureSlot: number | null = null;

  constructor(
    private readonly send: (action: Action) => void,
    private readonly changed: () => void,
  ) {}

  /** Nouvelle liste d'actions légales (ou `null` : ce n'est pas à nous de jouer). */
  setLegal(legal: LegalActions | null): void {
    this.legal = legal && !legal.isEmpty ? legal : null;
    this.busy = false;
    this.resetSelection();
    const modes = this.modes();
    if (!this.mode || !modes.includes(this.mode)) this.mode = modes[0] ?? null;
    this.changed();
  }

  /** Le serveur a refusé la dernière action : on peut rejouer. */
  unlock(): void {
    this.busy = false;
    this.resetSelection();
    this.changed();
  }

  get active(): boolean {
    return this.legal !== null;
  }

  modes(): Mode[] {
    const l = this.legal;
    if (!l) return [];
    const modes: Mode[] = [];
    if (l.recruitFleetCells().size || l.recruitTroopIslands().size || l.recruitPriests().length || l.recruitPhilosophers().length) modes.push("recruit");
    if (l.fleetMoves().size || l.troopMoves().size) modes.push("move");
    if (l.builds().size) modes.push("build");
    if (l.creatureOffers().size || l.replaceCreatures().size) modes.push("creature");
    return modes;
  }

  setMode(mode: Mode): void {
    this.mode = mode;
    this.resetSelection();
    this.changed();
  }

  private resetSelection(): void {
    this.origin = null;
    this.buildIsland = null;
    this.countChoice = null;
    this.armed = null;
    this.creatureSlot = null;
  }

  /** Clic sur une case de la piste : la mise est une action légale venue du serveur. */
  playBid(action: Action): void {
    this.act(action);
  }

  /** Clic sur « +10 » : arme (ou désarme) ce dieu. */
  arm(god: string | null): void {
    if (this.busy) return;
    this.armed = god;
    this.changed();
  }

  /** Clic sur une carte de créature : ses variantes s'affichent dans le panneau. */
  selectCreature(slot: number): void {
    if (this.busy || !this.legal?.creatureOffers().has(slot)) return;
    this.mode = "creature";
    this.origin = null;
    this.buildIsland = null;
    this.countChoice = null;
    this.creatureSlot = slot;
    this.changed();
  }

  get legalActions(): LegalActions | null {
    return this.legal;
  }

  private act(action: Action): void {
    if (this.busy) return;
    this.busy = true;
    this.resetSelection();
    this.send(action);
    this.changed();
  }

  highlights(): Highlights {
    const out: Highlights = { tiles: new Set(), islands: new Set(), selectedTile: null, selectedIsland: null };
    const l = this.legal;
    if (!l || this.busy) return out;
    const metro = l.foundMetropolis();
    if (metro.size) {
      for (const i of metro.keys()) out.islands.add(i);
      out.selectedIsland = this.buildIsland;
      return out;
    }
    switch (this.mode) {
      case "recruit":
        for (const k of l.recruitFleetCells().keys()) out.tiles.add(k);
        for (const i of l.recruitTroopIslands().keys()) out.islands.add(i);
        break;
      case "build":
        for (const i of l.builds().keys()) out.islands.add(i);
        out.selectedIsland = this.buildIsland;
        break;
      case "move": {
        const fleets = l.fleetMoves();
        const troops = l.troopMoves();
        if (!this.origin) {
          for (const k of fleets.keys()) out.tiles.add(k);
          for (const i of troops.keys()) out.islands.add(i);
        } else if (this.origin.kind === "fleet") {
          out.selectedTile = this.origin.key;
          for (const k of fleets.get(this.origin.key)?.keys() ?? []) out.tiles.add(k);
        } else {
          out.selectedIsland = this.origin.island;
          for (const i of troops.get(this.origin.island)?.keys() ?? []) out.islands.add(i);
        }
        break;
      }
      default:
        break;
    }
    return out;
  }

  /** Clic sur une case du plateau. */
  clickTile(tile: Tile): void {
    const l = this.legal;
    if (!l || this.busy) return;
    const key = hexKey([tile.x, tile.y]);
    const metro = l.foundMetropolis();
    if (metro.size) {
      const variants = tile.land ? metro.get(tile.island) : undefined;
      if (variants?.length === 1) this.act(variants[0]!);
      else if (variants) {
        this.buildIsland = tile.island;
        this.changed();
      }
      return;
    }
    switch (this.mode) {
      case "recruit": {
        const action = tile.land ? l.recruitTroopIslands().get(tile.island) : l.recruitFleetCells().get(key);
        if (action) this.act(action);
        break;
      }
      case "build":
        if (tile.land && l.builds().has(tile.island)) {
          this.buildIsland = tile.island;
          this.changed();
        }
        break;
      case "move":
        this.clickMove(l, tile, key);
        break;
      default:
        break;
    }
  }

  private clickMove(l: LegalActions, tile: Tile, key: HexKey): void {
    const fleets = l.fleetMoves();
    const troops = l.troopMoves();
    const o = this.origin;
    // Destination ?
    if (o?.kind === "fleet" && !tile.land) {
      const options = fleets.get(o.key)?.get(key);
      if (options) return this.pickCount(options, "flotte(s)");
    }
    if (o?.kind === "troop" && tile.land) {
      const options = troops.get(o.island)?.get(tile.island);
      if (options) return this.pickCount(options, "troupe(s)");
    }
    // Sinon : choisir (ou changer) le départ.
    if (!tile.land && fleets.has(key)) this.origin = { kind: "fleet", key };
    else if (tile.land && troops.has(tile.island)) this.origin = { kind: "troop", island: tile.island };
    else this.origin = null;
    this.countChoice = null;
    this.changed();
  }

  private pickCount(options: MoveOption[], label: string): void {
    if (options.length === 1) return this.act(options[0]!.action);
    this.countChoice = { label, options };
    this.changed();
  }

  // --- panneau --------------------------------------------------------------------------------

  render(into: HTMLElement, view: GameView | null): void {
    const l = this.legal;
    if (!l) {
      into.replaceChildren();
      return;
    }
    const box = h("div", { class: "actions" });
    if (this.busy) box.classList.add("busy");

    if (l.bids().length) box.append(h("p", { class: "hint mine" }, "À vous de miser : cliquez une case de la piste d'un dieu."));

    const metro = l.foundMetropolis();
    if (metro.size) box.append(this.metropolisUi(metro, view));

    const retreats = l.retreats();
    const stand = l.stand();
    if (retreats.length || stand) box.append(this.battleUi(retreats, stand));

    const modes = this.modes();
    if (modes.length > 1) {
      const tabs = h("div", { class: "modes", role: "tablist" });
      for (const m of modes) {
        const b = h("button", { type: "button", role: "tab", "aria-selected": String(m === this.mode), class: m === this.mode ? "on" : "" }, MODE_LABELS[m]);
        b.addEventListener("click", () => this.setMode(m));
        tabs.append(b);
      }
      box.append(tabs);
    }
    switch (this.mode) {
      case "recruit":
        box.append(this.recruitUi(l));
        break;
      case "build":
        box.append(this.buildUi(l, view));
        break;
      case "move":
        box.append(this.moveUi());
        break;
      case "creature":
        box.append(this.creatureUi(l, view));
        break;
      default:
        break;
    }

    const ends = l.endTurns();
    if (ends.length) box.append(this.endUi(ends));
    into.replaceChildren(box);
  }

  private button(label: string, action: Action, title = ""): HTMLButtonElement {
    const b = h("button", { type: "button", title }, label);
    b.disabled = this.busy;
    b.addEventListener("click", () => this.act(action));
    return b;
  }

  private metropolisUi(metro: Map<number, Action[]>, view: GameView | null): HTMLElement {
    const sec = h(
      "section",
      { class: "found-metropolis" },
      h("p", { class: "hint mine" }, "Les 4 types de bâtiments sont réunis : fondez la Métropole (cliquez une île en surbrillance)."),
    );
    for (const [island, variants] of metro) {
      if (this.buildIsland !== null && this.buildIsland !== island) continue;
      for (const a of variants) {
        const removed = removedLabel(a.remove, view);
        sec.append(this.button(`Métropole sur l'île ${island}${removed ? ` — retire : ${removed}` : ""}`, a), " ");
      }
    }
    return sec;
  }

  private battleUi(retreats: Action[], stand: Action | undefined): HTMLElement {
    const sec = h("section", { class: "battle-choice" }, h("p", { class: "hint" }, "Un combat vous attend : battre en retraite ou tenir bon ?"));
    if (stand) sec.append(this.button("Tenir bon", stand));
    for (const r of retreats) {
      const to = r.to;
      const label = Array.isArray(to) ? `case (${to[0]}, ${to[1]})` : `l'île ${String(to)}`;
      sec.append(" ", this.button(`Battre en retraite vers ${label}`, r));
    }
    return sec;
  }

  private recruitUi(l: LegalActions): HTMLElement {
    const sec = h("section", { class: "recruit" });
    const fleets = l.recruitFleetCells().size;
    const troops = l.recruitTroopIslands().size;
    if (fleets) sec.append(h("p", { class: "hint" }, "Cliquez une case de mer en surbrillance pour y recruter une flotte."));
    if (troops) sec.append(h("p", { class: "hint" }, "Cliquez une île en surbrillance pour y recruter une troupe."));
    for (const a of l.recruitPriests()) sec.append(this.button(`Recruter ${String(a.count)} prêtre(s)`, a), " ");
    for (const a of l.recruitPhilosophers()) {
      const metro = (a.metropolis_islands as number[]) ?? [];
      const suffix = metro.length ? ` (Métropole sur l'île ${metro.join(", ")})` : "";
      sec.append(this.button(`Recruter ${String(a.count)} philosophe(s)${suffix}`, a), " ");
    }
    return sec;
  }

  private buildUi(l: LegalActions, view: GameView | null): HTMLElement {
    const sec = h("section", { class: "build" }, h("p", { class: "hint" }, "Cliquez une île en surbrillance, puis choisissez l'emplacement."));
    const variants = this.buildIsland !== null ? l.builds().get(this.buildIsland) : undefined;
    if (variants) {
      sec.append(h("p", {}, `Île ${this.buildIsland}`));
      for (const a of variants) {
        const extra: string[] = [];
        if (a.metropolis_island) extra.push(`Métropole sur l'île ${String(a.metropolis_island)}`);
        const removed = removedLabel(a.remove, view);
        if (removed) extra.push(`retire : ${removed}`);
        sec.append(this.button(`Emplacement ${Number(a.slot) + 1}${extra.length ? ` (${extra.join(", ")})` : ""}`, a), " ");
      }
    }
    return sec;
  }

  private moveUi(): HTMLElement {
    const sec = h("section", { class: "move" });
    const o = this.origin;
    if (!o) {
      sec.append(h("p", { class: "hint" }, "Cliquez une flotte ou une île en surbrillance pour la déplacer."));
      return sec;
    }
    sec.append(h("p", { class: "hint" }, "Cliquez la destination en surbrillance."));
    if (this.countChoice) {
      sec.append(h("p", {}, `Combien de ${this.countChoice.label} ?`));
      for (const opt of this.countChoice.options) sec.append(this.button(String(opt.count), opt.action), " ");
    }
    const cancel = h("button", { type: "button", class: "secondary" }, "Annuler la sélection");
    cancel.addEventListener("click", () => {
      this.resetSelection();
      this.changed();
    });
    sec.append(cancel);
    return sec;
  }

  private creatureUi(l: LegalActions, view: GameView | null): HTMLElement {
    const sec = h("section", { class: "creature-actions" });
    const offers = l.creatureOffers();
    const replaces = l.replaceCreatures();
    for (const slot of new Set([...offers.keys(), ...replaces.keys()])) {
      const id = view?.creatureTrack[slot] ?? null;
      const row = h("div", { class: `creature-row${this.creatureSlot === slot ? " selected" : ""}`, "data-slot": String(slot) });
      row.append(h("strong", { title: id ? creatureEffect(id) : "" }, id ? creatureName(id) : `Carte ${slot + 1}`));
      const variants = offers.get(slot) ?? [];
      if (variants.length === 1) {
        row.append(" ", this.button("Appeler", variants[0]!, describeEffect(variants[0]!.effect)));
        const text = describeEffect(variants[0]!.effect);
        if (text && text !== "sans paramètre") row.append(h("span", { class: "note" }, ` (${text})`));
      } else if (variants.length > 1) {
        const select = h("select", { "aria-label": `Effet de ${id ? creatureName(id) : "la carte"}` });
        variants.forEach((a, i) => select.append(h("option", { value: String(i) }, describeEffect(a.effect))));
        const go = h("button", { type: "button" }, "Appeler");
        go.disabled = this.busy;
        go.addEventListener("click", () => this.act(variants[Number(select.value)]!));
        row.append(" ", select, " ", go);
      }
      const rep = replaces.get(slot);
      if (rep) row.append(" ", this.button("Remplacer la carte", rep));
      sec.append(row);
    }
    return sec;
  }

  private endUi(ends: Action[]): HTMLElement {
    const sec = h("section", { class: "end-turn" });
    const blessable = ends.filter((a) => a.apollo_island);
    if (blessable.length) {
      const none = ends.find((a) => !a.apollo_island);
      const select = h("select", { "aria-label": "Île bénie par Apollon" });
      if (none) select.append(h("option", { value: "" }, "aucune île"));
      for (const a of blessable) select.append(h("option", { value: String(a.apollo_island) }, `île ${String(a.apollo_island)}`));
      const go = h("button", { type: "button", class: "primary" }, "Terminer le tour");
      go.disabled = this.busy;
      go.addEventListener("click", () => {
        const island = select.value === "" ? null : Number(select.value);
        const action = ends.find((a) => (a.apollo_island ?? null) === island);
        if (action) this.act(action);
      });
      sec.append("Apollon bénit : ", select, " ", go);
    } else {
      const b = this.button("Terminer le tour", ends[0]!);
      b.classList.add("primary");
      sec.append(b);
    }
    return sec;
  }
}

/** Bâtiments retirés par une Métropole (`remove` : paires [île, emplacement]), nommés d'après l'état. */
export function removedLabel(remove: unknown, view: GameView | null): string {
  if (!Array.isArray(remove)) return "";
  return remove
    .map((r) => {
      const [island, slot] = r as [number, number];
      const kind = view?.buildings.get(island)?.[slot];
      return `${kind ? buildingName(kind) : `emplacement ${slot + 1}`} de l'île ${island}`;
    })
    .join(", ");
}
