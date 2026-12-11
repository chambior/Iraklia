// Panneaux d'information d'une partie : tour, joueurs, offrandes, créatures. Tout vient de l'état
// envoyé par le serveur ; aucun texte venant du serveur n'est inséré comme HTML (textContent).
import { playerColor } from "./board";
import { TRACK_PRICES, creatureEffect, creatureName, godColor, godName, phaseName } from "./names";
import { type GameView, actingGod, currentPlayer } from "./state";

export interface PanelContext {
  seat: number; // notre numéro de joueur (0 = spectateur / inconnu)
  names: (string | null)[]; // noms par siège (index = joueur - 1)
}

type Child = Node | string;

export function h<K extends keyof HTMLElementTagNameMap>(
  tag: K,
  attrs: Record<string, string> = {},
  ...children: Child[]
): HTMLElementTagNameMap[K] {
  const e = document.createElement(tag);
  for (const [k, v] of Object.entries(attrs)) e.setAttribute(k, v);
  for (const c of children) e.append(c);
  return e;
}

export function playerLabel(id: number, ctx: PanelContext): string {
  const name = ctx.names[id - 1];
  const base = name ? name : `Joueur ${id}`;
  return id === ctx.seat ? `${base} (vous)` : base;
}

function swatch(player: number): HTMLElement {
  const s = h("span", { class: "swatch", "aria-hidden": "true" });
  s.style.background = playerColor(player);
  return s;
}

function turnLine(v: GameView, ctx: PanelContext): HTMLElement {
  if (v.phase === "finished") {
    const who = v.winners.map((w) => playerLabel(w, ctx)).join(", ");
    return h("p", { class: "turn finished" }, who ? `Victoire : ${who}` : "Partie terminée.");
  }
  const cur = currentPlayer(v);
  if (cur === null) return h("p", { class: "turn" }, "…");
  const mine = cur === ctx.seat;
  const p = h("p", { class: mine ? "turn mine" : "turn" });
  p.append(swatch(cur), mine ? "À vous de jouer" : `Au tour de ${playerLabel(cur, ctx)}`);
  const god = actingGod(v);
  if (v.phase === "actions" && god) p.append(` — ${godName(god)}`);
  if (v.battle?.deciding != null) p.append(" (retraite ou combat)");
  return p;
}

function playersTable(v: GameView, ctx: PanelContext): HTMLElement {
  const islands = new Map<number, number>();
  for (const owner of v.islandOwner.values()) islands.set(owner, (islands.get(owner) ?? 0) + 1);
  const cur = currentPlayer(v);
  const rows = v.players.map((p) =>
    h(
      "tr",
      { class: p.id === cur ? "current" : "", "data-player": String(p.id) },
      h("td", {}, swatch(p.id), playerLabel(p.id, ctx)),
      h("td", { class: "num", title: "Pièces d'or (PO)" }, p.gold === null ? "?" : String(p.gold)),
      h("td", { class: "num", title: "Prêtres" }, String(p.priests)),
      h("td", { class: "num", title: "Philosophes" }, String(p.philosophers)),
      h("td", { class: "num", title: "Îles possédées" }, String(islands.get(p.id) ?? 0)),
    ),
  );
  return h(
    "table",
    { class: "players" },
    h("thead", {}, h("tr", {}, h("th", {}, "Joueur"), h("th", {}, "PO"), h("th", {}, "Prêtres"), h("th", {}, "Philo."), h("th", {}, "Îles"))),
    h("tbody", {}, ...rows),
  );
}

function godsSection(v: GameView, ctx: PanelContext): HTMLElement {
  const sec = h("section", { class: "gods" }, h("h2", {}, v.phase === "offerings" ? "Offrandes" : "Dieux"));
  const order = new Map(v.actionOrder.map((s, i) => [s.god, i] as const));
  const gods = [...v.godsVisible, "apollo"];
  for (const god of gods) {
    const bid = v.bids.get(god);
    const row = h("div", { class: "god", "data-god": god });
    const dot = h("span", { class: "godmark", "aria-hidden": "true" });
    dot.style.background = godColor(god);
    row.append(dot, h("strong", {}, godName(god)));
    if (god === "apollo") {
      if (v.apolloOrder.length > 0) row.append(" : ", v.apolloOrder.map((p) => playerLabel(p, ctx)).join(" → "));
    } else if (bid) {
      row.append(" : ", swatch(bid.player), `${playerLabel(bid.player, ctx)} — ${bid.amount} PO`);
    } else if (v.displaced?.god === god) {
      row.append(" : perdu par ", playerLabel(v.displaced.player, ctx));
    }
    const pos = order.get(god);
    if (v.phase === "actions" && pos !== undefined) {
      const slot = v.actionOrder[pos]!;
      row.append(` (${pos + 1}ᵉ : ${playerLabel(slot.player, ctx)})`);
      if (pos === v.actionCursor) row.classList.add("acting");
    }
    sec.append(row);
  }
  if (v.godsHidden > 0) sec.append(h("p", { class: "note" }, `${v.godsHidden} dieu(x) face cachée`));
  if (v.displaced) {
    sec.append(
      h("p", { class: "note" }, `${playerLabel(v.displaced.player, ctx)} a perdu ${godName(v.displaced.god)} (${v.displaced.amount} PO) et doit miser de nouveau.`),
    );
  }
  return sec;
}

function creaturesSection(v: GameView): HTMLElement {
  const sec = h("section", { class: "creatures" }, h("h2", {}, "Créatures"));
  v.creatureTrack.forEach((c, i) => {
    const slot = h("div", { class: "track-slot", "data-slot": String(i) });
    slot.append(h("span", { class: "price" }, `${TRACK_PRICES[i] ?? "?"} PO`));
    if (c) {
      const name = h("span", { class: "creature", title: creatureEffect(c) }, creatureName(c));
      slot.append(name);
    } else slot.append(h("span", { class: "empty" }, "(vide)"));
    sec.append(slot);
  });
  sec.append(h("p", { class: "note" }, `Pioche : ${v.creatureDraw} · défausse : ${v.creatureDiscard.length}`));
  return sec;
}

function figurinesSection(v: GameView, ctx: PanelContext): HTMLElement | null {
  if (v.figurines.length === 0) return null;
  const list = h("ul", { class: "figurines" });
  for (const f of v.figurines) {
    list.append(h("li", { title: creatureEffect(f.creature) }, swatch(f.player), `${creatureName(f.creature)} — île ${f.island} (${playerLabel(f.player, ctx)})`));
  }
  return h("section", {}, h("h2", {}, "Figurines"), list);
}

export function renderPanels(v: GameView, ctx: PanelContext): HTMLElement {
  const root = h("div", { class: "panels" });
  root.append(h("h2", { class: "cycle" }, `Cycle ${v.cycle} — ${phaseName(v.phase)}`), turnLine(v, ctx), playersTable(v, ctx), godsSection(v, ctx), creaturesSection(v));
  const fig = figurinesSection(v, ctx);
  if (fig) root.append(fig);
  if (v.battle) {
    const b = v.battle;
    const where = b.kind === "sea" ? `en mer (${(b.where as readonly number[]).join(", ")})` : `sur l'île ${String(b.where)}`;
    root.append(
      h("p", { class: "battle-note" }, `Combat ${where} : ${playerLabel(b.attacker, ctx)} (${b.attackers}) contre ${playerLabel(b.defender, ctx)}.`),
    );
  }
  return root;
}
