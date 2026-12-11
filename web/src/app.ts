// Interface du client web : connexion, salon, partie. Le client n'applique aucune règle : il affiche
// ce qu'il reçoit, propose les actions légales envoyées par le serveur, et reprend sa place avec son
// jeton après une coupure (voir docs/protocol.md).
import { LegalActions } from "./actions";
import { type Art, NO_ART } from "./art";
import { type Board, BoardError, type Tile, parseBoard, playerColor } from "./board";
import { renderBoard } from "./board_view";
import { Connection, type SocketFactory } from "./connection";
import { ActionController } from "./interaction";
import { Journal } from "./journal";
import { h, playerLabel, renderPanels } from "./panels";
import type { ClientMessage, ServerMessage } from "./protocol";
import { type GameView, StateError, currentPlayer, parseState } from "./state";
import { forgetSeat, loadSeat, saveSeat } from "./storage";
import { renderTrack } from "./track";
import { buildingName } from "./names";

export interface Timers {
  set(fn: () => void, ms: number): unknown;
  clear(handle: unknown): void;
}

export interface AppOptions {
  defaultUrl: string;
  storage: Storage;
  factory?: SocketFactory;
  timers?: Timers;
  /** Salon et nombre de joueurs pré-remplis (lien d'invitation `?salon=…&joueurs=…`). */
  initial?: { room?: string; players?: number };
  /** Adresse de la page, pour fabriquer le lien d'invitation. */
  pageUrl?: string;
  /** Titre de l'onglet (« à vous » quand c'est notre tour). */
  setTitle?: (title: string) => void;
  /** Illustrations facultatives (voir art.ts) ; sans elles, des formes. */
  art?: Art;
}

const ROOM_RE = /^[A-Za-z0-9_-]{1,32}$/;
/** Attente avant chaque nouvelle tentative de reconnexion (secondes), la dernière se répète. */
export const RECONNECT_DELAYS = [1, 2, 4, 8, 15];
const TITLE = "Iraklia";

const defaultTimers: Timers = {
  set: (fn, ms) => setTimeout(fn, ms),
  clear: (handle) => clearTimeout(handle as ReturnType<typeof setTimeout>),
};

export class App {
  private conn: Connection | null = null;
  private generation = 0; // chaque connexion a son numéro : les événements d'une ancienne sont ignorés
  private url = "";
  private roomName = "";
  private playerName = "";
  private players = 5;
  private board: Board | null = null;
  private view: GameView | null = null;
  private seat = 0;
  private seats: (string | null)[] = [];
  private usingToken = false; // la dernière demande de place utilisait un jeton
  private attempts = 0;
  private retryTimer: unknown = null;
  private readonly journal = new Journal();
  private readonly timers: Timers;

  private readonly status: HTMLElement;
  private readonly seatsEl: HTMLElement;
  private readonly boardEl: HTMLElement;
  private readonly panelsEl: HTMLElement;
  private readonly actionsEl: HTMLElement;
  private readonly journalEl: HTMLElement;
  private readonly roomBar: HTMLElement;
  private readonly trackEl: HTMLElement;
  private readonly tooltip: HTMLElement;
  private readonly connectWin: HTMLDetailsElement;
  private readonly art: Art;
  private readonly controller: ActionController;
  private readonly form: HTMLFormElement;

  constructor(
    private readonly root: HTMLElement,
    private readonly options: AppOptions,
  ) {
    this.timers = options.timers ?? defaultTimers;
    root.innerHTML = `
      <div class="screen">
        <aside class="left">
          <details class="win connect-win" open><summary>Connexion</summary>
            <form class="connect">
              <label>Serveur <input name="url" required></label>
              <label>Salon <input name="room" value="salle" maxlength="32" required></label>
              <label>Nom <input name="name" maxlength="24"></label>
              <label>Joueurs
                <select name="players"><option>2</option><option>3</option><option>4</option><option>5</option></select>
              </label>
              <div class="buttons"><button type="submit" name="join">Rejoindre</button>
              <button type="button" name="preview">Voir la carte</button></div>
            </form>
            <div class="room-bar" hidden></div>
            <ul class="seats"></ul>
          </details>
          <p class="status" role="status"></p>
          <details class="win" open><summary>Actions</summary><div class="act"></div></details>
          <details class="win" open><summary>Partie</summary><div class="info"></div></details>
        </aside>
        <section class="track-area"></section>
        <main class="board-area"><div class="tooltip" hidden></div></main>
        <section class="journal-box"><h2>Journal</h2><ul class="journal" aria-live="polite"></ul></section>
      </div>`;
    this.form = root.querySelector("form")!;
    this.status = root.querySelector(".status")!;
    this.seatsEl = root.querySelector(".seats")!;
    this.boardEl = root.querySelector(".board-area")!;
    this.panelsEl = root.querySelector(".info")!;
    this.actionsEl = root.querySelector(".act")!;
    this.journalEl = root.querySelector(".journal")!;
    this.roomBar = root.querySelector(".room-bar")!;
    this.trackEl = root.querySelector(".track-area")!;
    this.tooltip = root.querySelector(".tooltip")!;
    this.connectWin = root.querySelector(".connect-win")!;
    this.art = options.art ?? NO_ART;
    root.querySelector(".screen")!.classList.toggle("with-art", !this.art.empty);
    const sea = this.art.url("terrain_sea");
    if (sea) this.boardEl.style.backgroundImage = `url("${sea}")`;
    this.controller = new ActionController(
      (action) => this.send({ type: "action", action }),
      () => this.redraw(),
    );
    this.setField("url", options.defaultUrl);
    this.setField("players", String(options.initial?.players ?? 5));
    if (options.initial?.room) this.setField("room", options.initial.room);
    this.form.addEventListener("submit", (e) => {
      e.preventDefault();
      void this.start("join");
    });
    this.form.querySelector<HTMLButtonElement>("button[name=preview]")!.addEventListener("click", () => void this.start("preview"));
    for (const name of ["url", "room"]) (this.form.elements.namedItem(name) as HTMLInputElement).addEventListener("input", () => this.offerResume());
    this.offerResume();
  }

  private field(name: string): string {
    return (this.form.elements.namedItem(name) as HTMLInputElement).value.trim();
  }

  private setField(name: string, value: string): void {
    (this.form.elements.namedItem(name) as HTMLInputElement).value = value;
  }

  private setStatus(text: string, error = false): void {
    this.status.textContent = text;
    this.status.classList.toggle("error", error);
  }

  /** Une place est gardée pour ce serveur et ce salon : on propose de la reprendre. */
  private offerResume(): void {
    const saved = loadSeat(this.options.storage, this.field("url"), this.field("room"));
    const join = this.form.querySelector<HTMLButtonElement>("button[name=join]")!;
    join.textContent = saved ? "Reprendre ma place" : "Rejoindre";
    if (saved) {
      this.setField("name", saved.name);
      this.setField("players", String(saved.players));
    }
  }

  private send(msg: ClientMessage): void {
    if (this.conn?.isOpen) this.conn.send(msg);
  }

  private resetGame(): void {
    this.seatsEl.replaceChildren();
    this.boardEl.replaceChildren();
    this.panelsEl.replaceChildren();
    this.actionsEl.replaceChildren();
    this.trackEl.replaceChildren();
    this.tooltip.hidden = true;
    this.journal.clear();
    this.journalEl.replaceChildren();
    this.controller.setLegal(null);
    this.board = null;
    this.view = null;
    this.seat = 0;
    this.seats = [];
    this.updateTitle();
  }

  private async start(mode: "join" | "preview"): Promise<void> {
    this.stopRetrying();
    this.disconnect();
    this.url = this.field("url");
    this.roomName = this.field("room");
    this.playerName = this.field("name");
    this.players = Number(this.field("players"));
    const saved = mode === "join" ? loadSeat(this.options.storage, this.url, this.roomName) : null;
    if (mode === "join") {
      if (!ROOM_RE.test(this.roomName)) return this.setStatus("Nom de salon invalide (lettres, chiffres, - _ ; 32 max).", true);
      if (!saved && (this.playerName.length < 1 || this.playerName.length > 24)) return this.setStatus("Le nom doit faire 1 à 24 caractères.", true);
    }
    this.resetGame();
    this.setStatus("Connexion…");
    if (!(await this.connect())) return;
    if (mode === "join") {
      this.join();
      this.setStatus(saved ? "Connecté, reprise de votre place…" : "Connecté, en attente d'une place…");
    } else {
      this.send({ type: "get_board", players: this.players });
      this.setStatus("Connecté.");
    }
  }

  /** Ouvre une connexion ; renvoie faux (et le dit) si elle échoue. */
  private async connect(): Promise<boolean> {
    const gen = ++this.generation;
    let opened = false;
    const conn = new Connection(
      this.url,
      {
        onMessage: (m) => {
          if (gen === this.generation) this.handle(m);
        },
        onClose: () => {
          if (gen === this.generation && opened) this.lost();
        },
        onProtocolError: (e) => this.setStatus(`Message du serveur illisible : ${e.message}`, true),
      },
      this.options.factory,
    );
    this.conn = conn;
    try {
      await conn.open();
    } catch (e) {
      if (gen === this.generation) this.setStatus((e as Error).message, true);
      return false;
    }
    opened = true;
    return gen === this.generation;
  }

  /** Demande sa place : avec le jeton gardé s'il y en a un, sinon une place libre. */
  private join(): void {
    const saved = loadSeat(this.options.storage, this.url, this.roomName);
    this.usingToken = saved !== null;
    this.send({
      type: "join",
      room: this.roomName,
      name: saved?.name ?? this.playerName,
      players: saved?.players ?? this.players,
      token: saved?.token,
    });
    this.send({ type: "get_board", players: saved?.players ?? this.players });
  }

  private disconnect(): void {
    this.generation++; // la fermeture qui suit n'est pas une coupure
    this.conn?.close();
    this.conn = null;
  }

  /** Connexion perdue en cours de route. */
  private lost(): void {
    this.controller.setLegal(null);
    if (this.seat === 0) {
      this.setStatus("Connexion fermée.", true);
      return;
    }
    this.scheduleRetry();
  }

  private scheduleRetry(): void {
    const delay = RECONNECT_DELAYS[Math.min(this.attempts, RECONNECT_DELAYS.length - 1)]!;
    this.attempts++;
    this.setStatus(`Connexion perdue — nouvelle tentative dans ${delay} s…`, true);
    this.retryTimer = this.timers.set(() => {
      this.retryTimer = null;
      void this.retry();
    }, delay * 1000);
  }

  private async retry(): Promise<void> {
    this.setStatus("Reconnexion…", true);
    if (!(await this.connect())) {
      this.scheduleRetry();
      return;
    }
    this.attempts = 0;
    this.join(); // avec le jeton : le serveur renvoie l'état de la partie
  }

  private stopRetrying(): void {
    if (this.retryTimer !== null) this.timers.clear(this.retryTimer);
    this.retryTimer = null;
    this.attempts = 0;
  }

  /** Quitter le salon : la place reste réservée, le jeton est gardé pour revenir. */
  quit(): void {
    this.stopRetrying();
    this.disconnect();
    this.resetGame();
    this.form.hidden = false;
    this.roomBar.hidden = true;
    this.connectWin.open = true;
    this.offerResume();
    this.setStatus("Vous avez quitté le salon ; votre place vous attend.");
  }

  private handle(msg: ServerMessage): void {
    switch (msg.type) {
      case "board":
        try {
          this.board = parseBoard(msg.board);
        } catch (e) {
          if (!(e instanceof BoardError)) throw e;
          this.setStatus(`Carte invalide : ${e.message}`, true);
          break;
        }
        this.redraw();
        break;
      case "joined":
        this.seat = msg.seat;
        this.roomName = msg.room;
        if (!this.usingToken || !this.playerName) this.playerName = msg.seats[msg.seat - 1] ?? this.playerName;
        saveSeat(this.options.storage, this.url, msg.room, {
          token: msg.token,
          seat: msg.seat,
          name: msg.seats[msg.seat - 1] ?? this.playerName,
          players: msg.seats.length,
        });
        this.setStatus(`Vous êtes le joueur ${msg.seat} du salon « ${msg.room} ».`);
        this.showRoomBar();
        this.showSeats(msg.seats, msg.started);
        break;
      case "lobby":
        this.showSeats(msg.seats, msg.started);
        break;
      case "update":
        this.onUpdate(msg.events, msg.state);
        break;
      case "legal":
        this.controller.setLegal(new LegalActions(msg.actions));
        break;
      case "error":
        this.onError(msg.reason);
        break;
      case "pong":
        break;
    }
  }

  private onUpdate(events: Parameters<Journal["add"]>[0], state: unknown): void {
    const first = this.view === null;
    try {
      this.view = parseState(state);
    } catch (e) {
      if (!(e instanceof StateError)) throw e;
      this.setStatus(`État illisible : ${e.message}`, true);
      return;
    }
    if (first && this.seat > 0) this.setStatus(`Partie en cours — vous êtes le joueur ${this.seat}.`);
    this.journal.add(events, (id) => playerLabel(id, { seat: this.seat, names: this.seats }));
    this.renderJournal();
    this.updateTitle();
    // Nouvel état : les anciens coups légaux ne valent plus ; on redemande si c'est à nous.
    this.controller.setLegal(null);
    if (this.seat > 0 && currentPlayer(this.view) === this.seat) this.send({ type: "legal_actions" });
  }

  private onError(reason: string): void {
    if (this.seat === 0 && this.usingToken) {
      // Jeton refusé (le serveur a redémarré, ou la place n'existe plus) : on l'oublie.
      forgetSeat(this.options.storage, this.url, this.roomName);
      this.usingToken = false;
      this.stopRetrying();
      this.offerResume();
      this.setStatus(`Votre ancienne place n'existe plus (${reason}). Rejoignez de nouveau le salon.`, true);
      this.form.hidden = false;
      this.roomBar.hidden = true;
      this.connectWin.open = true;
      this.disconnect();
      return;
    }
    this.setStatus(`Refusé par le serveur : ${reason}`, true);
    this.controller.unlock();
  }

  private showRoomBar(): void {
    this.form.hidden = true;
    this.connectWin.open = false;
    this.roomBar.hidden = false;
    const link = this.inviteLink();
    const quit = h("button", { type: "button", class: "secondary" }, "Quitter");
    quit.addEventListener("click", () => this.quit());
    const parts: (Node | string)[] = [`Salon « ${this.roomName} » — joueur ${this.seat} `];
    if (link) {
      const copy = h("button", { type: "button", title: link }, "Copier le lien d'invitation");
      copy.addEventListener("click", () => {
        void navigator.clipboard?.writeText(link).then(
          () => this.setStatus("Lien copié : envoyez-le aux autres joueurs."),
          () => this.setStatus(`Lien d'invitation : ${link}`),
        );
      });
      parts.push(copy, " ");
    }
    parts.push(quit);
    this.roomBar.replaceChildren(...parts);
  }

  /** Lien vers cette page avec le salon pré-rempli. */
  inviteLink(): string | null {
    if (!this.options.pageUrl) return null;
    const url = new URL(this.options.pageUrl);
    url.search = "";
    url.hash = "";
    url.searchParams.set("salon", this.roomName);
    url.searchParams.set("joueurs", String(this.seats.length || this.players));
    return url.toString();
  }

  private renderJournal(): void {
    // Comme le client C++ : du plus ancien au plus récent, la vue reste en bas.
    this.journalEl.replaceChildren(...this.journal.recent().slice(0, 80).reverse().map((line) => h("li", {}, line)));
    this.journalEl.scrollTop = this.journalEl.scrollHeight;
  }

  private updateTitle(): void {
    const mine = this.view !== null && this.seat > 0 && currentPlayer(this.view) === this.seat;
    this.options.setTitle?.(mine ? `● À vous — ${TITLE}` : TITLE);
  }

  /** Redessine plateau et panneaux avec la carte et l'état connus. */
  private redraw(): void {
    if (!this.board) return;
    const options = this.view
      ? {
          view: this.view,
          highlights: this.controller.highlights(),
          onTileClick: (tile: Tile) => this.controller.clickTile(tile),
          onTileHover: (tile: Tile | null, e: MouseEvent) => this.hover(tile, e),
        }
      : { showStartOwners: true };
    this.boardEl.replaceChildren(renderBoard(this.board, { ...options, art: this.art }), this.tooltip);
    if (this.view) {
      this.panelsEl.replaceChildren(renderPanels(this.view, { seat: this.seat, names: this.seats }));
      this.controller.render(this.actionsEl, this.view);
      this.trackEl.replaceChildren(
        renderTrack(
          { view: this.view, seat: this.seat, legal: this.controller.legalActions, armed: this.controller.armed, art: this.art },
          {
            bid: (a) => this.controller.playBid(a),
            arm: (g) => this.controller.arm(g),
            creature: (slot) => this.controller.selectCreature(slot),
          },
        ),
      );
    }
  }

  /** Infobulle d'une île au survol : case, île, propriétaire, troupes, emplacements. */
  private hover(tile: Tile | null, e: MouseEvent): void {
    if (!tile || !tile.land || !this.view || !this.board) {
      this.tooltip.hidden = true;
      return;
    }
    const v = this.view;
    const owner = v.islandOwner.get(tile.island) ?? 0;
    const army = v.troops.get(tile.island);
    const name = (id: number) => playerLabel(id, { seat: this.seat, names: this.seats });
    const lines: Node[] = [h("div", {}, `(${tile.x}, ${tile.y})`), h("div", {}, `Île ${tile.island}`)];
    const own = h("div", { class: "owner" }, owner > 0 ? `Propriétaire : ${name(owner)}` : "Neutre");
    if (owner > 0) own.style.color = playerColor(owner);
    lines.push(own);
    if (army) lines.push(h("div", {}, `${army.count} troupe(s) de ${name(army.player)}`));
    const isl = this.board.islands.find((i) => i.id === tile.island);
    const slots = v.buildings.get(tile.island) ?? [];
    const here = isl?.tiles.findIndex((t) => t[0] === tile.x && t[1] === tile.y) ?? -1;
    const list = h("ul", { class: "slots" });
    slots.forEach((b, i) => list.append(h("li", { class: i === here ? "here" : "" }, b ? buildingName(b) : "emplacement libre")));
    lines.push(list);
    this.tooltip.replaceChildren(...lines);
    this.tooltip.hidden = false;
    const area = this.boardEl.getBoundingClientRect();
    this.tooltip.style.left = `${e.clientX - area.left + 16}px`;
    this.tooltip.style.top = `${e.clientY - area.top + 16}px`;
  }

  private showSeats(seats: (string | null)[], started: boolean): void {
    this.seats = seats;
    if (this.view) this.redraw();
    this.seatsEl.replaceChildren(
      ...seats.map((name, i) => {
        const li = document.createElement("li");
        li.textContent = `Joueur ${i + 1} : ${name ?? "(libre)"}`;
        return li;
      }),
    );
    if (started) this.setStatus(this.seat ? `Partie en cours — vous êtes le joueur ${this.seat}.` : "La partie a commencé.");
    else if (this.seat) {
      const free = seats.filter((s) => s === null).length;
      this.setStatus(
        free === 0
          ? `Vous êtes le joueur ${this.seat}. Le salon est complet : la partie démarre.`
          : `Vous êtes le joueur ${this.seat}. En attente de ${free} joueur(s) : la partie démarre quand le salon est plein.`,
      );
    }
  }
}
