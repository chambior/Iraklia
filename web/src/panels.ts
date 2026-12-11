// Panneaux d'information d'une partie : tour, joueurs, offrandes, créatures. Tout vient de l'état
// envoyé par le serveur ; aucun texte venant du serveur n'est inséré comme HTML (textContent).
import { playerColor } from "./board";
import { creatureEffect, creatureName, godName, phaseName } from "./names";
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
  if (v.pendingMetropolis > 0) p.append(" (fonder la Métropole)");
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

/** Ordre des offrandes (avec la mise de chacun) ou ordre des actions, le joueur courant marqué « > ». */
function orderSection(v: GameView, ctx: PanelContext): HTMLElement | null {
  const list = h("ol", { class: "order-list" });
  if (v.phase === "offerings") {
    const byPlayer = new Map<number, string>();
    for (const [god, b] of v.bids) byPlayer.set(b.player, `${godName(god)} (${b.amount})`);
    for (const p of v.apolloOrder) if (!byPlayer.has(p)) byPlayer.set(p, "Apollon");
    v.turnOrder.forEach((p, i) => {
      const now = i === v.bidCursor && !v.displaced;
      const li = h("li", { class: now ? "now" : "", "data-player": String(p) }, swatch(p), playerLabel(p, ctx));
      const bid = byPlayer.get(p);
      if (bid) li.append(` : ${bid}`);
      list.append(li);
    });
    const sec = h("section", {}, h("h3", {}, "Ordre des offrandes"), list);
    if (v.displaced) sec.append(h("p", { class: "note" }, `${playerLabel(v.displaced.player, ctx)} a perdu ${godName(v.displaced.god)} (${v.displaced.amount} PO) et doit miser de nouveau.`));
    else sec.append(h("p", { class: "note" }, "Un joueur déplacé par une surenchère doit miser à nouveau."));
    return sec;
  }
  if (v.phase === "actions") {
    v.actionOrder.forEach((slot, i) => {
      list.append(h("li", { class: i === v.actionCursor ? "now" : "", "data-player": String(slot.player) }, swatch(slot.player), `${playerLabel(slot.player, ctx)} : ${godName(slot.god)}`));
    });
    return h("section", {}, h("h3", {}, "Ordre des actions"), list);
  }
  return null;
}

function figurinesSection(v: GameView, ctx: PanelContext): HTMLElement | null {
  if (v.figurines.length === 0) return null;
  const list = h("ul", { class: "figurines" });
  for (const f of v.figurines) {
    list.append(h("li", { title: creatureEffect(f.creature) }, swatch(f.player), `${creatureName(f.creature)} — île ${f.island} (${playerLabel(f.player, ctx)})`));
  }
  return h("section", {}, h("h3", {}, "Figurines"), list);
}

export function renderPanels(v: GameView, ctx: PanelContext): HTMLElement {
  const root = h("div", { class: "panels" });
  root.append(h("p", { class: "cycle" }, `Cycle ${v.cycle} - ${phaseName(v.phase).toLowerCase()}`), playersTable(v, ctx), turnLine(v, ctx));
  const order = orderSection(v, ctx);
  if (order) root.append(order);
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
