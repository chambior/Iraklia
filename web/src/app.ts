// Interface du jalon a : connexion, salon, aperçu de la carte. L'état de partie (jalon b) et les
// actions (jalon c) s'ajouteront ici. Le client n'applique aucune règle : il affiche ce qu'il reçoit.
import { LegalActions } from "./actions";
import { type Board, BoardError, type Tile, parseBoard } from "./board";
import { renderBoard } from "./board_view";
import { Connection, type SocketFactory } from "./connection";
import { ActionController } from "./interaction";
import { renderPanels } from "./panels";
import type { ServerMessage } from "./protocol";
import { type GameView, StateError, currentPlayer, parseState } from "./state";
import { saveSeat } from "./storage";

export interface AppOptions {
  defaultUrl: string;
  storage: Storage;
  factory?: SocketFactory;
}

const ROOM_RE = /^[A-Za-z0-9_-]{1,32}$/;

export class App {
  private conn: Connection | null = null;
  private url = "";
  private roomName = "";
  private playerName = "";
  private players = 5;
  private board: Board | null = null;
  private view: GameView | null = null;
  private seat = 0;
  private seats: (string | null)[] = [];

  private readonly status: HTMLElement;
  private readonly seatsEl: HTMLElement;
  private readonly boardEl: HTMLElement;
  private readonly panelsEl: HTMLElement;
  private readonly actionsEl: HTMLElement;
  private readonly controller: ActionController;
  private readonly form: HTMLFormElement;

  constructor(
    private readonly root: HTMLElement,
    private readonly options: AppOptions,
  ) {
    root.innerHTML = `
      <header><h1>Iraklia</h1></header>
      <form class="connect">
        <label>Serveur <input name="url" required></label>
        <label>Salon <input name="room" value="salle" maxlength="32" required></label>
        <label>Nom <input name="name" maxlength="24"></label>
        <label>Joueurs
          <select name="players"><option>2</option><option>3</option><option>4</option><option>5</option></select>
        </label>
        <button type="submit" name="join">Rejoindre</button>
        <button type="button" name="preview">Voir la carte</button>
      </form>
      <p class="status" role="status"></p>
      <ul class="seats"></ul>
      <div class="game">
        <main class="board-area"></main>
        <aside class="side"><div class="act"></div><div class="info"></div></aside>
      </div>`;
    this.form = root.querySelector("form")!;
    this.status = root.querySelector(".status")!;
    this.seatsEl = root.querySelector(".seats")!;
    this.boardEl = root.querySelector(".board-area")!;
    this.panelsEl = root.querySelector(".side .info")!;
    this.actionsEl = root.querySelector(".side .act")!;
    this.controller = new ActionController(
      (action) => this.conn?.send({ type: "action", action }),
      () => this.redraw(),
    );
    (this.form.elements.namedItem("url") as HTMLInputElement).value = options.defaultUrl;
    (this.form.elements.namedItem("players") as HTMLSelectElement).value = "5";
    this.form.addEventListener("submit", (e) => {
      e.preventDefault();
      void this.start("join");
    });
    this.form.querySelector<HTMLButtonElement>("button[name=preview]")!.addEventListener("click", () => void this.start("preview"));
  }

  private field(name: string): string {
    return (this.form.elements.namedItem(name) as HTMLInputElement).value.trim();
  }

  private setStatus(text: string, error = false): void {
    this.status.textContent = text;
    this.status.classList.toggle("error", error);
  }

  private async start(mode: "join" | "preview"): Promise<void> {
    this.conn?.close();
    this.url = this.field("url");
    this.roomName = this.field("room");
    this.playerName = this.field("name");
    this.players = Number(this.field("players"));
    if (mode === "join") {
      if (!ROOM_RE.test(this.roomName)) return this.setStatus("Nom de salon invalide (lettres, chiffres, - _ ; 32 max).", true);
      if (this.playerName.length < 1 || this.playerName.length > 24) return this.setStatus("Le nom doit faire 1 à 24 caractères.", true);
    }
    this.seatsEl.replaceChildren();
    this.boardEl.replaceChildren();
    this.panelsEl.replaceChildren();
    this.actionsEl.replaceChildren();
    this.controller.setLegal(null);
    this.board = null;
    this.view = null;
    this.seat = 0;
    this.seats = [];
    this.setStatus("Connexion…");
    const conn = new Connection(
      this.url,
      {
        onMessage: (m) => this.handle(m),
        onClose: () => this.setStatus("Connexion fermée.", true),
        onProtocolError: (e) => this.setStatus(`Message du serveur illisible : ${e.message}`, true),
      },
      this.options.factory,
    );
    this.conn = conn;
    try {
      await conn.open();
    } catch (e) {
      return this.setStatus((e as Error).message, true);
    }
    if (mode === "join") {
      conn.send({ type: "join", room: this.roomName, name: this.playerName, players: this.players });
      conn.send({ type: "get_board", players: this.players });
      this.setStatus("Connecté, en attente d'une place…");
    } else {
      conn.send({ type: "get_board", players: this.players });
      this.setStatus("Connecté.");
    }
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
        saveSeat(this.options.storage, this.url, msg.room, {
          token: msg.token,
          seat: msg.seat,
          name: this.playerName,
          players: this.players,
        });
        this.seat = msg.seat;
        this.setStatus(`Vous êtes le joueur ${msg.seat} du salon « ${msg.room} ».`);
        this.showSeats(msg.seats, msg.started);
        break;
      case "lobby":
        this.showSeats(msg.seats, msg.started);
        break;
      case "update":
        try {
          this.view = parseState(msg.state);
        } catch (e) {
          if (!(e instanceof StateError)) throw e;
          this.setStatus(`État illisible : ${e.message}`, true);
          break;
        }
        // Nouvel état : les anciens coups légaux ne valent plus ; on redemande si c'est à nous.
        this.controller.setLegal(null);
        if (this.seat > 0 && currentPlayer(this.view) === this.seat) this.conn?.send({ type: "legal_actions" });
        break;
      case "legal":
        this.controller.setLegal(new LegalActions(msg.actions));
        break;
      case "error":
        this.setStatus(`Refusé par le serveur : ${msg.reason}`, true);
        this.controller.unlock();
        break;
      case "pong":
        break;
    }
  }

  /** Redessine plateau et panneaux avec la carte et l'état connus. */
  private redraw(): void {
    if (!this.board) return;
    const options = this.view
      ? {
          view: this.view,
          highlights: this.controller.highlights(),
          onTileClick: (tile: Tile) => this.controller.clickTile(tile),
        }
      : { showStartOwners: true };
    this.boardEl.replaceChildren(renderBoard(this.board, options));
    if (this.view) {
      this.panelsEl.replaceChildren(renderPanels(this.view, { seat: this.seat, names: this.seats }));
      this.controller.render(this.actionsEl, this.view);
    }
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
  }
}
