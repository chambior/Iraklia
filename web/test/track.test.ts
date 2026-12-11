import { describe, expect, it } from "vitest";
import { type Action, LegalActions } from "../src/actions";
import { Art } from "../src/art";
import { parseState } from "../src/state";
import { STOCK, bidColumn, renderTrack, reserveOf, rowGods } from "../src/track";
import { demoState, scenes } from "./helpers";

const raw = demoState();
const S = scenes();

function track(patch: Record<string, unknown> = {}, legal: Action[] | null = null, opts: { seat?: number; armed?: string | null; art?: Art } = {}) {
  const view = parseState({ ...raw, ...patch });
  const calls: { bid: Action[]; arm: (string | null)[]; creature: number[] } = { bid: [], arm: [], creature: [] };
  const el = renderTrack(
    { view, seat: opts.seat ?? 1, legal: legal ? new LegalActions(legal) : null, armed: opts.armed ?? null, art: opts.art ?? new Art() },
    { bid: (a) => calls.bid.push(a), arm: (g) => calls.arm.push(g), creature: (s) => calls.creature.push(s) },
  );
  return { el, calls, view };
}

/** Mises légales fabriquées pour le joueur 1 (même forme que le serveur). */
const bids = (list: [string, number][]): Action[] => list.map(([god, amount]) => ({ _: "PlaceBid", player: 1, god, amount }));

describe("piste", () => {
  it("lignes : les dieux du cycle dans l'ordre du tirage, puis ceux qui ne jouent pas, grisés ; puis Apollon", () => {
    const { el } = track({ gods_visible: ["poseidon", "zeus", "ares"] });
    expect([...el.querySelectorAll(".god-row")].map((r) => r.getAttribute("data-god"))).toEqual(["poseidon", "zeus", "ares", "athena", "apollo"]);
    expect(el.querySelector('.god-row[data-god="athena"]')!.classList.contains("out")).toBe(true);
    expect(el.querySelectorAll('.god-row[data-god="athena"] .cell')).toHaveLength(0);
    expect(rowGods(parseState({ ...raw, gods_visible: ["ares", "zeus", "poseidon", "athena"] }))).toEqual(["ares", "zeus", "poseidon", "athena"]);
  });

  it("chaque dieu en jeu a dix cases et « +10 » ; seules les mises légales sont cliquables", () => {
    const { el, calls } = track({}, bids([["zeus", 2], ["zeus", 3], ["apollo", 0]]));
    const cells = el.querySelectorAll<HTMLButtonElement>('.god-row[data-god="zeus"] .cell');
    expect(cells).toHaveLength(11);
    expect([...cells].filter((c) => !c.disabled).map((c) => c.dataset.amount)).toEqual(["2", "3"]);
    cells[2]!.click();
    expect(calls.bid).toEqual([{ _: "PlaceBid", player: 1, god: "zeus", amount: 3 }]);
    expect([...el.querySelectorAll<HTMLButtonElement>('.god-row[data-god="ares"] .cell')].every((c) => c.disabled)).toBe(true);
    expect(el.querySelector(".track-hint")!.textContent).toContain("Cliquez une case pour miser");
  });

  it("« +10 » : actif seulement si une mise au-delà de 10 est légale ; armé, les cases valent 10 + n", () => {
    const legal = bids([["ares", 4], ["ares", 13]]);
    const off = track({}, bids([["ares", 4]]));
    expect(off.el.querySelector<HTMLButtonElement>('.god-row[data-god="ares"] .plus')!.disabled).toBe(true);
    const on = track({}, legal);
    on.el.querySelector<HTMLButtonElement>('.god-row[data-god="ares"] .plus')!.click();
    expect(on.calls.arm).toEqual(["ares"]);
    const armed = track({}, legal, { armed: "ares" });
    const cells = [...armed.el.querySelectorAll<HTMLButtonElement>('.god-row[data-god="ares"] .cell:not(.plus)')];
    expect(cells.map((c) => c.dataset.amount)).toEqual(["11", "12", "13", "14", "15", "16", "17", "18", "19", "20"]);
    expect(cells.filter((c) => !c.disabled).map((c) => c.dataset.amount)).toEqual(["13"]);
    expect(armed.el.querySelector(".track-hint")!.textContent).toContain("+10 armée");
    armed.el.querySelector<HTMLButtonElement>('.god-row[data-god="ares"] .plus')!.click();
    expect(armed.calls.arm).toEqual([null]);
  });

  it("pions des mises : sur leur case, avec marqueur « +10 » au-delà de 10 ; joueur délogé en fantôme", () => {
    const { el } = track({ bids: { zeus: { _: "Bid", player: 3, amount: 14 } }, displaced: [2, "ares", 5] });
    const zeus = el.querySelector('.god-row[data-god="zeus"]')!;
    expect(zeus.querySelector('.cell[data-amount="4"] .bid-token')!.textContent).toBe("14");
    expect(zeus.querySelector(".plus .token")!.textContent).toBe("+10");
    expect(el.querySelector('.god-row[data-god="ares"] .ghost')!.textContent).toBe("5");
    expect(bidColumn(14)).toBe(4);
    expect(bidColumn(20)).toBe(10);
    expect(bidColumn(0)).toBe(1);
  });

  it("Apollon : quatre places au moins, les joueurs dans l'ordre, la première libre cliquable si légale", () => {
    const { el, calls } = track({ apollo_order: [4] }, bids([["apollo", 0]]));
    const slots = el.querySelectorAll<HTMLButtonElement>(".apollo-slot");
    expect(slots).toHaveLength(4);
    expect(slots[0]!.textContent).toBe("4");
    expect(slots[1]!.disabled).toBe(false);
    expect(slots[2]!.disabled).toBe(true);
    slots[1]!.click();
    expect(calls.bid[0]).toMatchObject({ god: "apollo", amount: 0 });
    expect(track({ apollo_order: [1, 2, 3, 4, 5] }).el.querySelectorAll(".apollo-slot")).toHaveLength(5);
  });

  it("ligne du dieu qui joue : contour et « À VOUS » ou « joue »", () => {
    const mine = track({ phase: "actions", action_order: [[1, "poseidon"]], action_cursor: 0 });
    const row = mine.el.querySelector('.god-row[data-god="poseidon"]')!;
    expect(row.classList.contains("acting")).toBe(true);
    expect(row.querySelector(".acting-label")!.textContent).toBe("À VOUS");
    const other = track({ phase: "actions", action_order: [[2, "apollo"]], action_cursor: 0 });
    expect(other.el.querySelector('.god-row[data-god="apollo"] .acting-label')!.textContent).toBe("joue");
  });

  it("cartes des créatures : nom, type, prix ; clic seulement si l'achat est légal ; pioche et défausse", () => {
    const offers = S.priests!.actions.filter((a) => a._ === "BuyCreature" && a.slot === 0).map((a) => ({ ...a, player: 1 }));
    const { el, calls } = track({ creature_track: ["minotaur", "siren", null], creature_discard: ["giant", "harpy"] }, offers);
    const cards = el.querySelectorAll<HTMLButtonElement>(".card");
    expect(cards[0]!.textContent).toContain("Minotaurefigurine");
    expect(cards[1]!.textContent).toContain("Sirèneeffet immédiat");
    expect(cards[2]!.textContent).toContain("vide");
    expect(cards[0]!.disabled).toBe(offers.length === 0);
    expect(cards[1]!.disabled).toBe(true);
    if (offers.length) {
      cards[0]!.click();
      expect(calls.creature).toEqual([0]);
    }
    expect([...el.querySelectorAll(".card .coin-disc")].map((c) => c.textContent)).toEqual(["4", "3", "2"]);
    const piles = el.querySelectorAll(".pile");
    expect(piles[0]!.textContent).toBe("Pioche12");
    expect(piles[1]!.textContent).toBe("Défausse2");
    expect(piles[1]!.getAttribute("title")).toBe("Géant, Harpie");
  });

  it("ordre du tour en pastilles, la personne qui joue entourée", () => {
    const { el } = track({ turn_order: [3, 1, 2], bid_cursor: 1 });
    const tokens = [...el.querySelectorAll(".order-token")];
    expect(tokens.map((t) => t.textContent)).toEqual(["3", "1", "2"]);
    expect(tokens[1]!.classList.contains("now")).toBe(true);
  });

  it("autres joueurs (prêtres, philosophes) et réserve du joueur", () => {
    const { el, view } = track({}, null, { seat: 2 });
    expect(el.querySelectorAll(".others .other")).toHaveLength(4);
    expect(el.querySelector('.others .other[data-player="3"] .philo.num')!.textContent).toBe("3");
    const res = reserveOf(view, 2);
    const values = [...el.querySelectorAll(".reserve .res-value")].map((v) => v.textContent);
    expect(values).toEqual(["19", `${res.fleets}/${STOCK}`, `${res.troops}/${STOCK}`, "2", "2"]);
    // joueur 2 : 4 + 2 flottes et 3 + 6 + 2 troupes sur le plateau de démonstration
    expect(res).toEqual({ fleets: 2, troops: 0 });
  });

  it("spectateur : ni réserve ni ligne des autres", () => {
    const { el } = track({}, null, { seat: 0 });
    expect(el.querySelector(".reserve")).toBeNull();
    expect(el.querySelector(".others")).toBeNull();
  });

  it("avec les illustrations : portraits, pièces et icônes viennent du dossier d'art", () => {
    const art = new Art({ files: ["zeus", "apollo", "icon_coin", "siren", "icon_ship_body", "icon_ship_sail", "icon_priest"] }, "art/");
    const { el } = track({}, null, { art });
    expect((el.querySelector('.god-row[data-god="zeus"] .art') as HTMLElement).style.backgroundImage).toContain("art/zeus.png");
    expect(el.querySelector('.god-row[data-god="ares"] .god-disc')).not.toBeNull(); // pas d'image : disque
    expect(el.querySelectorAll(".card .coin").length).toBe(9); // 4 + 3 + 2 pièces
    expect(el.querySelector(".reserve .tint")).not.toBeNull(); // voile teintée
  });
});
