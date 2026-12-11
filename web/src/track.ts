// Piste du client C++ (client/src/track_view.cpp) en HTML : cartes des créatures, ordre du tour,
// une ligne par dieu (cases 1 à 10 et « +10 »), Apollon, prêtres et philosophes des autres, réserve.
// On mise en cliquant une case : seules les mises présentes dans la liste légale du serveur sont
// cliquables ; aucune règle n'est recalculée ici.
import type { Action, LegalActions } from "./actions";
import type { Art } from "./art";
import { playerColor } from "./board";
import { creatureEffect, creatureName, godName } from "./names";
import { h } from "./panels";
import { type GameView, actingGod, actor, currentPlayer } from "./state";

/** Les quatre dieux à lignes numérotées (Apollon a la sienne). */
export const ROW_GODS = ["zeus", "athena", "poseidon", "ares"] as const;
const FIGURINES = new Set(["minotaur", "medusa", "chiron", "polyphemus", "kraken"]);
const CARD_PRICES = [4, 3, 2];
/** Pions de chaque joueur (flottes, troupes) : la réserve affichée est ce qui n'est pas sur le plateau. */
export const STOCK = 8;

export interface TrackContext {
  view: GameView;
  seat: number;
  legal: LegalActions | null;
  armed: string | null; // dieu dont la case « +10 » est armée
  art: Art;
}

export interface TrackHandlers {
  bid(action: Action): void;
  arm(god: string | null): void;
  creature(slot: number): void;
}

/** Les dieux dans l'ordre du tirage du cycle, puis ceux qui ne jouent pas (en bas, grisés). */
export function rowGods(v: GameView): string[] {
  const rows = v.godsVisible.filter((g) => g !== "apollo");
  for (const g of ROW_GODS) if (!rows.includes(g)) rows.push(g);
  return rows.slice(0, 4);
}

/** Colonne d'une mise (au-delà de 10, le pion revient sur 1..10 et un marqueur va sur « +10 »). */
export const bidColumn = (amount: number): number => Math.min(10, Math.max(1, amount > 10 ? amount - 10 : amount));

/** Réserve d'un joueur : pions qui ne sont pas sur le plateau. */
export function reserveOf(v: GameView, player: number): { fleets: number; troops: number } {
  let fleets = 0;
  let troops = 0;
  for (const f of v.fleets) if (f.player === player) fleets += f.count;
  for (const t of v.troops.values()) if (t.player === player) troops += t.count;
  return { fleets: Math.max(0, STOCK - fleets), troops: Math.max(0, STOCK - troops) };
}

function disc(player: number, label: string, cls = "token"): HTMLElement {
  const d = h("span", { class: cls }, label);
  d.style.background = playerColor(player);
  return d;
}

function portrait(god: string, art: Art, dim: boolean, sub?: string): HTMLElement {
  const box = h("div", { class: `portrait${dim ? " dim" : ""}` });
  const url = art.url(god);
  if (url) {
    const img = h("div", { class: "art" });
    img.style.backgroundImage = `url("${url}")`;
    box.append(img);
  } else {
    box.append(h("span", { class: `god-disc god-${god}`, "aria-hidden": "true" }));
  }
  box.append(h("div", { class: "band" }), h("span", { class: "god-name" }, godName(god)));
  if (sub) box.append(h("span", { class: "god-sub" }, sub));
  return box;
}

function coins(price: number, art: Art): HTMLElement {
  const box = h("span", { class: "price", title: `${price} PO` });
  const url = art.url("icon_coin");
  if (url) {
    for (let k = 0; k < price; k++) {
      const c = h("img", { src: url, alt: "", class: "coin" });
      c.style.top = `${k * 16}px`;
      box.append(c);
    }
  } else box.append(h("span", { class: "coin-disc" }, String(price)));
  return box;
}

function cardsRow(v: GameView, ctx: TrackContext, on: TrackHandlers): HTMLElement {
  const row = h("div", { class: "cards-row" });
  // Ordre du tour : colonne de pastilles, la personne qui joue entourée de vert.
  const cur = currentPlayer(v);
  const order = h("div", { class: "order", "aria-label": "Ordre du tour" });
  for (const p of v.turnOrder) {
    const d = disc(p, String(p), `token order-token${p === cur ? " now" : ""}`);
    order.append(d);
  }
  row.append(order);
  const offers = ctx.legal?.creatureOffers() ?? new Map();
  v.creatureTrack.forEach((id, slot) => {
    const card = h("button", { type: "button", class: `card${id ? "" : " empty"}`, "data-slot": String(slot) });
    card.disabled = !id || !offers.has(slot);
    if (id) {
      card.title = `${creatureName(id)} : ${creatureEffect(id)}`;
      const url = ctx.art.url(id);
      if (url) {
        const img = h("div", { class: "art" });
        img.style.backgroundImage = `url("${url}")`;
        card.append(img);
      }
      card.append(
        h("span", { class: "card-label" }, h("span", { class: "card-name" }, creatureName(id)), h("span", { class: `card-kind${FIGURINES.has(id) ? " figurine" : ""}` }, FIGURINES.has(id) ? "figurine" : "effet immédiat")),
      );
      card.addEventListener("click", () => on.creature(slot));
    } else card.append(h("span", { class: "card-empty" }, "vide"));
    card.append(coins(CARD_PRICES[slot] ?? 0, ctx.art));
    row.append(card);
  });
  const piles = h("div", { class: "piles" });
  piles.append(h("div", { class: "pile" }, h("span", { class: "pile-name" }, "Pioche"), h("span", { class: "num" }, String(v.creatureDraw))));
  const discard = h("div", { class: "pile", title: v.creatureDiscard.length ? v.creatureDiscard.map(creatureName).join(", ") : "Défausse vide" });
  discard.append(h("span", { class: "pile-name" }, "Défausse"), h("span", { class: "num" }, String(v.creatureDiscard.length)));
  piles.append(discard);
  row.append(piles);
  return row;
}

function godRow(god: string, v: GameView, ctx: TrackContext, on: TrackHandlers): HTMLElement {
  const inPlay = v.godsVisible.includes(god);
  const acting = actingGod(v) === god;
  const row = h("div", { class: `god-row god-${god}${acting ? " acting" : ""}${inPlay ? "" : " out"}`, "data-god": god });
  row.append(portrait(god, ctx.art, !inPlay));
  if (acting) row.append(h("span", { class: "acting-label" }, actor(v) === ctx.seat ? "À VOUS" : "joue"));
  if (!inPlay) return row;
  const bid = v.bids.get(god);
  const armed = ctx.armed === god;
  const cells = h("div", { class: "cells" });
  const tokenCol = bid ? bidColumn(bid.amount) : 0;
  const ghostCol = v.displaced?.god === god ? bidColumn(v.displaced.amount) : 0;
  for (let col = 1; col <= 10; col++) {
    const amount = armed ? 10 + col : col;
    const action = ctx.legal?.bid(god, amount);
    const cell = h("button", { type: "button", class: `cell${action ? " usable" : ""}`, "data-amount": String(amount), "aria-label": `Miser ${amount} sur ${godName(god)}` });
    cell.disabled = !action;
    if (action) cell.addEventListener("click", () => on.bid(action));
    if (col === tokenCol && bid) {
      cell.append(disc(bid.player, String(bid.amount), "token bid-token"));
    } else if (col === ghostCol && v.displaced) {
      cell.append(disc(v.displaced.player, String(v.displaced.amount), "token bid-token ghost"));
    } else cell.append(h("span", { class: "num" }, String(col)));
    cells.append(cell);
  }
  const plusOk = armed || (ctx.legal?.bids().find((b) => b.god === god)?.amounts.some((a) => a > 10) ?? false);
  const plus = h("button", { type: "button", class: `cell plus${armed ? " armed" : ""}${plusOk ? " usable" : ""}`, title: "Miser plus de 10 : cliquez « +10 » puis une case (mise = 10 + n)" });
  plus.disabled = !plusOk;
  plus.addEventListener("click", () => on.arm(armed ? null : god));
  if (bid && bid.amount > 10) plus.append(disc(bid.player, "+10", "token square"));
  else plus.append(h("span", { class: "num" }, "+10"));
  cells.append(plus);
  row.append(cells);
  return row;
}

function apolloRow(v: GameView, ctx: TrackContext, on: TrackHandlers): HTMLElement {
  const acting = actingGod(v) === "apollo";
  const row = h("div", { class: `god-row god-apollo${acting ? " acting" : ""}`, "data-god": "apollo" });
  row.append(portrait("apollo", ctx.art, false, "gratuit"));
  if (acting) row.append(h("span", { class: "acting-label" }, actor(v) === ctx.seat ? "À VOUS" : "joue"));
  const slots = h("div", { class: "apollo-slots" });
  const n = Math.max(4, v.apolloOrder.length);
  const action = ctx.legal?.bid("apollo", 0);
  for (let i = 0; i < n; i++) {
    const p = v.apolloOrder[i];
    const open = i === v.apolloOrder.length;
    const slot = h("button", { type: "button", class: `apollo-slot${open ? " open" : ""}${open && action ? " usable" : ""}`, "aria-label": `Apollon, place ${i + 1}` });
    slot.disabled = !(open && action);
    if (open && action) slot.addEventListener("click", () => on.bid(action));
    if (i === 0) slot.append(h("span", { class: "horn-mark", title: "Le premier gagne une corne d'abondance" }));
    slot.append(p !== undefined ? disc(p, String(p)) : h("span", { class: "num" }, String(i + 1)));
    slots.append(slot);
  }
  row.append(slots);
  return row;
}

function othersRow(v: GameView, ctx: TrackContext): HTMLElement {
  const row = h("div", { class: "others" });
  for (const p of v.players) {
    if (p.id === ctx.seat) continue;
    const cell = h("span", { class: "other", "data-player": String(p.id) }, disc(p.id, "", "dot"));
    cell.append(bust("icon_priest", ctx.art, "priest"), h("span", { class: "num priest" }, String(p.priests)));
    cell.append(bust("icon_philosopher", ctx.art, "philo"), h("span", { class: "num philo" }, String(p.philosophers)));
    row.append(cell);
  }
  return row;
}

function bust(id: string, art: Art, cls: string): HTMLElement {
  const url = art.url(id);
  return url ? h("img", { src: url, alt: "", class: `bust ${cls}` }) : h("span", { class: `bust ${cls}`, "aria-hidden": "true" });
}

function reserveRow(v: GameView, ctx: TrackContext): HTMLElement {
  const me = v.players.find((p) => p.id === ctx.seat);
  const res = reserveOf(v, ctx.seat);
  const color = playerColor(ctx.seat);
  const item = (icon: HTMLElement, value: string, name: string) =>
    h("span", { class: "res-item" }, icon, h("span", { class: "res-text" }, h("span", { class: "num res-value" }, value), h("span", { class: "res-name" }, name)));
  const emblem = (parts: string[], fallback: string) => {
    const e = h("span", { class: "emblem" });
    e.style.borderColor = color;
    const urls = parts.map((id) => ctx.art.url(id));
    if (urls[0]) {
      e.append(h("img", { src: urls[0], alt: "" }));
      if (urls[1]) e.append(tinted(urls[1], color));
    } else e.append(h("span", { class: `shape ${fallback}` }));
    return e;
  };
  const coin = ctx.art.url("icon_coin") ? h("img", { src: ctx.art.url("icon_coin")!, alt: "", class: "res-coin" }) : h("span", { class: "res-coin coin-disc" });
  const row = h("div", { class: "reserve" });
  row.append(
    item(coin, me?.gold != null ? String(me.gold) : "?", "PO"),
    item(emblem(["icon_ship_body", "icon_ship_sail"], "ship"), `${res.fleets}/${STOCK}`, "Flottes"),
    item(emblem(["icon_soldier_body", "icon_soldier_crest"], "helmet"), `${res.troops}/${STOCK}`, "Troupes"),
    item(bust("icon_priest", ctx.art, "priest big"), String(me?.priests ?? "?"), "Prêtres"),
    item(bust("icon_philosopher", ctx.art, "philo big"), String(me?.philosophers ?? "?"), "Philos."),
  );
  return row;
}

/** Calque d'une image claire teinté à la couleur du joueur (masque CSS). */
function tinted(url: string, color: string): HTMLElement {
  const t = h("span", { class: "tint" });
  t.style.background = color;
  t.style.maskImage = `url("${url}")`;
  t.style.setProperty("-webkit-mask-image", `url("${url}")`);
  return t;
}

export function renderTrack(ctx: TrackContext, on: TrackHandlers): HTMLElement {
  const v = ctx.view;
  const track = h("div", { class: "track" });
  track.append(cardsRow(v, ctx, on));
  for (const god of rowGods(v)) track.append(godRow(god, v, ctx, on));
  track.append(apolloRow(v, ctx, on));
  if (ctx.legal?.bids().length) {
    track.append(
      h("p", { class: "track-hint" }, ctx.armed ? "Case +10 armée : cliquez la case numérotée (mise = 10 + n)." : "Cliquez une case pour miser ; « +10 » puis une case pour miser jusqu'à 20."),
    );
  }
  if (ctx.seat > 0) {
    track.append(othersRow(v, ctx), reserveRow(v, ctx));
  }
  return track;
}
