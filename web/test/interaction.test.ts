import { beforeEach, describe, expect, it } from "vitest";
import { type Action, LegalActions, hexKey } from "../src/actions";
import { type Board, type Tile, parseBoard } from "../src/board";
import { ActionController, removedLabel } from "../src/interaction";
import { parseState } from "../src/state";
import { demoState, mapJson, scenes } from "./helpers";

const S = scenes();

function setup(scene: string) {
  const s = S[scene]!;
  const board: Board = parseBoard(mapJson(s.players));
  const sent: Action[] = [];
  let changes = 0;
  const c = new ActionController((a) => sent.push(a), () => changes++);
  const panel = document.createElement("div");
  const view = parseState(demoState());
  const render = () => c.render(panel, view);
  c.setLegal(new LegalActions(s.actions));
  render();
  const tileOfIsland = (id: number): Tile => board.tiles.find((t) => t.land && t.island === id)!;
  const seaTile = (key: string): Tile => board.tiles.find((t) => !t.land && hexKey([t.x, t.y]) === key)!;
  const button = (text: string) => [...panel.querySelectorAll("button")].find((b) => b.textContent?.includes(text)) as HTMLButtonElement | undefined;
  return { s, board, c, sent, panel, render, tileOfIsland, seaTile, button, changes: () => changes };
}

describe("ActionController : offrandes", () => {
  it("pas de mode ni de liste déroulante : le panneau renvoie vers la piste", () => {
    const { c, panel } = setup("bids");
    expect(c.modes()).toEqual([]);
    expect(panel.textContent).toContain("cliquez une case de la piste d'un dieu");
    expect(panel.querySelector("select")).toBeNull();
  });

  it("n'envoie qu'une action à la fois, jusqu'à la prochaine liste ou un refus", () => {
    const { c, s, sent } = setup("bids");
    const apollo = new LegalActions(s.actions).bid("apollo", 0)!;
    c.playBid(apollo);
    c.playBid(apollo);
    expect(sent).toHaveLength(1);
    c.unlock(); // le serveur a refusé
    c.playBid(apollo);
    expect(sent).toHaveLength(2);
  });

  it("« +10 » s'arme et se désarme ; une nouvelle liste le désarme", () => {
    const { c, s } = setup("bids");
    c.arm("zeus");
    expect(c.armed).toBe("zeus");
    c.arm(null);
    expect(c.armed).toBeNull();
    c.arm("ares");
    c.setLegal(new LegalActions(s.actions));
    expect(c.armed).toBeNull();
  });
});

describe("ActionController : recrutement, déplacement, construction", () => {
  it("recruter une troupe : îles en surbrillance, un clic envoie l'action", () => {
    const { c, s, sent, tileOfIsland } = setup("troops");
    expect(c.modes()).toEqual(["recruit", "move", "build", "creature"]);
    const islands = new LegalActions(s.actions).recruitTroopIslands();
    expect(c.highlights().islands).toEqual(new Set(islands.keys()));
    const [island, action] = [...islands][0]!;
    c.clickTile(tileOfIsland(island));
    expect(sent).toEqual([action]);
    c.clickTile(tileOfIsland(island)); // occupé : pas de seconde action
    expect(sent).toHaveLength(1);
  });

  it("clic hors surbrillance : rien", () => {
    const { c, sent, board } = setup("troops");
    c.clickTile(board.tiles.find((t) => !t.land)!);
    expect(sent).toEqual([]);
  });

  it("déplacer des troupes : départ, arrivée, puis effectif quand il y a le choix", () => {
    const { c, s, sent, tileOfIsland, panel, render, button } = setup("troops");
    c.setMode("move");
    const moves = new LegalActions(s.actions).troopMoves();
    expect(c.highlights().islands).toEqual(new Set(moves.keys()));
    const [from, dests] = [...moves][0]!;
    c.clickTile(tileOfIsland(from));
    expect(c.highlights().selectedIsland).toBe(from);
    expect(c.highlights().islands).toEqual(new Set(dests.keys()));
    const [to, options] = [...dests].find(([, o]) => o.length > 1)!;
    c.clickTile(tileOfIsland(to));
    expect(sent).toEqual([]); // il faut choisir l'effectif
    render();
    expect(panel.textContent).toContain("Combien de troupe(s)");
    button(String(options[1]!.count))!.click();
    expect(sent).toEqual([options[1]!.action]);
  });

  it("un seul effectif possible : envoi direct", () => {
    const { c, s, sent, tileOfIsland } = setup("troops");
    c.setMode("move");
    const moves = new LegalActions(s.actions).troopMoves();
    const found = [...moves].flatMap(([from, dests]) => [...dests].filter(([, o]) => o.length === 1).map(([to, o]) => ({ from, to, o })))[0];
    if (!found) return; // pas de cas à un effectif dans cette situation
    c.clickTile(tileOfIsland(found.from));
    c.clickTile(tileOfIsland(found.to));
    expect(sent).toEqual([found.o[0]!.action]);
  });

  it("changer de départ, ou annuler, remet la sélection à zéro", () => {
    const { c, s, tileOfIsland, board } = setup("troops");
    c.setMode("move");
    const origins = [...new LegalActions(s.actions).troopMoves().keys()];
    c.clickTile(tileOfIsland(origins[0]!));
    c.clickTile(board.tiles.find((t) => !t.land)!); // clic dans le vide
    expect(c.highlights().selectedIsland).toBeNull();
    expect(c.highlights().islands).toEqual(new Set(origins));
  });

  it("déplacer des flottes : case de départ, case d'arrivée, chemin le plus court", () => {
    const { c, s, sent, seaTile } = setup("fleets");
    c.setMode("move");
    const moves = new LegalActions(s.actions).fleetMoves();
    const [from, dests] = [...moves][0]!;
    c.clickTile(seaTile(from));
    expect(c.highlights().selectedTile).toBe(from);
    expect(c.highlights().tiles).toEqual(new Set(dests.keys()));
    const [to, options] = [...dests][0]!;
    c.clickTile(seaTile(to));
    if (options.length === 1) expect(sent).toEqual([options[0]!.action]);
    else expect(sent).toEqual([]);
  });

  it("recruter une flotte sur une case de mer", () => {
    const { c, s, sent, seaTile } = setup("fleets");
    const cells = new LegalActions(s.actions).recruitFleetCells();
    expect(c.highlights().tiles).toEqual(new Set(cells.keys()));
    const [key, action] = [...cells][0]!;
    c.clickTile(seaTile(key));
    expect(sent).toEqual([action]);
  });

  it("construire : choisir l'île puis l'emplacement", () => {
    const { c, s, sent, tileOfIsland, panel, render, button } = setup("philosophers");
    c.setMode("build");
    const builds = new LegalActions(s.actions).builds();
    expect(c.highlights().islands).toEqual(new Set(builds.keys()));
    const [island, variants] = [...builds][0]!;
    c.clickTile(tileOfIsland(island));
    render();
    expect(c.highlights().selectedIsland).toBe(island);
    expect(panel.textContent).toContain(`Île ${island}`);
    button(`Emplacement ${Number(variants[0]!.slot) + 1}`)!.click();
    expect(sent).toEqual([variants[0]]);
  });
});

describe("ActionController : fin de tour, combat, créatures", () => {
  it("fin de tour simple", () => {
    const { button, sent } = setup("troops");
    button("Terminer le tour")!.click();
    expect(sent).toEqual([expect.objectContaining({ _: "EndTurn", apollo_island: null })]);
  });

  it("Apollon : choisir l'île à bénir", () => {
    const { panel, sent } = setup("apollo");
    const select = panel.querySelector<HTMLSelectElement>(".end-turn select")!;
    expect([...select.options].map((o) => o.textContent)).toEqual(["île 1", "île 2"]);
    select.value = "2";
    panel.querySelector<HTMLButtonElement>(".end-turn button")!.click();
    expect(sent).toEqual([expect.objectContaining({ _: "EndTurn", apollo_island: 2 })]);
  });

  it("combat : tenir bon ou battre en retraite", () => {
    const a = setup("battle");
    expect(a.panel.textContent).toContain("Un combat vous attend");
    a.button("Tenir bon")!.click();
    expect(a.sent[0]).toMatchObject({ _: "Stand" });
    const b = setup("battle");
    b.button("Battre en retraite vers l'île 7")!.click();
    expect(b.sent[0]).toMatchObject({ _: "Retreat", to: 7 });
  });

  it("clic sur une carte de la piste : mode créatures et carte choisie", () => {
    const { c, s, panel, render } = setup("priests");
    const slot = [...new LegalActions(s.actions).creatureOffers().keys()][0]!;
    c.selectCreature(slot);
    render();
    expect(c.modes()).toContain("creature");
    expect(panel.querySelector(`.creature-row[data-slot="${slot}"]`)!.classList.contains("selected")).toBe(true);
    c.selectCreature(99); // pas d'achat possible : rien ne change
    expect(c.creatureSlot).toBe(slot);
  });

  it("créatures : appeler, choisir un effet, remplacer une carte", () => {
    const { c, s, panel, sent, render } = setup("replace");
    c.setMode("creature");
    render();
    const rows = panel.querySelectorAll(".creature-row");
    expect(rows).toHaveLength(3);
    panel.querySelector<HTMLButtonElement>('.creature-row[data-slot="1"] button:last-of-type')!.click();
    expect(sent).toEqual([expect.objectContaining({ _: "ReplaceCreature", slot: 1 })]);
    // une situation avec des achats : chaque variante proposée est une action légale du serveur
    const buy = setup("priests");
    buy.c.setMode("creature");
    buy.render();
    const row = buy.panel.querySelector<HTMLElement>(".creature-row")!;
    const variants = new LegalActions(buy.s.actions).creatureOffers().get(Number(row.dataset.slot))!;
    row.querySelector<HTMLButtonElement>("button")!.click();
    expect(variants).toContainEqual(buy.sent[0]);
    expect(s).toBeDefined();
  });

  it("prêtres : un bouton par variante légale", () => {
    const { panel, sent } = setup("priests");
    const b = [...panel.querySelectorAll("button")].find((x) => x.textContent?.includes("prêtre"))!;
    b.click();
    expect(sent[0]).toMatchObject({ _: "RecruitPriests" });
  });
});

describe("ActionController : Métropole due", () => {
  it("seules les îles possibles sont en surbrillance ; un clic choisit l'île, puis on choisit les bâtiments retirés", () => {
    const { c, s, sent, tileOfIsland, panel, render } = setup("metropolis");
    const metro = new LegalActions(s.actions).foundMetropolis();
    expect(c.highlights().islands).toEqual(new Set(metro.keys()));
    render();
    expect(panel.textContent).toContain("fondez la Métropole");
    expect(panel.querySelectorAll(".found-metropolis button")).toHaveLength(s.actions.length);
    const [island, variants] = [...metro].find(([, v]) => v.length > 1)!;
    c.clickTile(tileOfIsland(island));
    render();
    expect(sent).toEqual([]);
    const buttons = panel.querySelectorAll<HTMLButtonElement>(".found-metropolis button");
    expect(buttons).toHaveLength(variants.length);
    expect(buttons[0]!.textContent).toContain(`Métropole sur l'île ${island} — retire :`);
    buttons[0]!.click();
    expect(sent).toEqual([variants[0]]);
  });

  it("bâtiments retirés nommés d'après l'état", () => {
    const view = parseState(demoState());
    expect(removedLabel([[2, 0], [4, 1]], view)).toBe("Forteresse de l'île 2, Port de l'île 4");
    expect(removedLabel([[13, 0]], view)).toBe("emplacement 1 de l'île 13");
    expect(removedLabel([], view)).toBe("");
  });
});

describe("ActionController : état", () => {
  let c: ActionController;
  let changes = 0;
  beforeEach(() => {
    changes = 0;
    c = new ActionController(() => undefined, () => changes++);
  });

  it("sans liste légale (pas notre tour) : rien à afficher ni à cliquer", () => {
    const panel = document.createElement("div");
    panel.textContent = "avant";
    c.setLegal(null);
    c.render(panel, null);
    expect(panel.childElementCount).toBe(0);
    expect(c.active).toBe(false);
    expect(c.highlights().islands.size).toBe(0);
    c.clickTile({ x: 0, y: 0, land: false, island: 0, horn: false });
    expect(changes).toBe(1);
  });

  it("une liste vide vaut « pas notre tour »", () => {
    c.setLegal(new LegalActions([]));
    expect(c.active).toBe(false);
  });
});
