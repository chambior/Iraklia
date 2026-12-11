// Interface du jalon a : connexion, salon, aperçu de la carte. L'état de partie (jalon b) et les
// actions (jalon c) s'ajouteront ici. Le client n'applique aucune règle : il affiche ce qu'il reçoit.
import { BoardError, parseBoard } from "./board";
import { renderBoard } from "./board_view";
import { Connection, type SocketFactory } from "./connection";
import type { ServerMessage } from "./protocol";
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

  private readonly status: HTMLElement;
  private readonly seatsEl: HTMLElement;
  private readonly boardEl: HTMLElement;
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
      <main class="board-area"></main>`;
    this.form = root.querySelector("form")!;
    this.status = root.querySelector(".status")!;
    this.seatsEl = root.querySelector(".seats")!;
    this.boardEl = root.querySelector(".board-area")!;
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
          this.boardEl.replaceChildren(renderBoard(parseBoard(msg.board), { showStartOwners: true }));
        } catch (e) {
          if (!(e instanceof BoardError)) throw e;
          this.setStatus(`Carte invalide : ${e.message}`, true);
        }
        break;
      case "joined":
        saveSeat(this.options.storage, this.url, msg.room, {
          token: msg.token,
          seat: msg.seat,
          name: this.playerName,
          players: this.players,
        });
        this.setStatus(`Vous êtes le joueur ${msg.seat} du salon « ${msg.room} ».`);
        this.showSeats(msg.seats, msg.started);
        break;
      case "lobby":
        this.showSeats(msg.seats, msg.started);
        break;
      case "update":
        this.setStatus("La partie a commencé (affichage de l'état : jalon suivant).");
        break;
      case "error":
        this.setStatus(`Refusé par le serveur : ${msg.reason}`, true);
        break;
      case "pong":
        break;
    }
  }

  private showSeats(seats: (string | null)[], started: boolean): void {
    this.seatsEl.replaceChildren(
      ...seats.map((name, i) => {
        const li = document.createElement("li");
        li.textContent = `Joueur ${i + 1} : ${name ?? "(libre)"}`;
        return li;
      }),
    );
    if (started) this.setStatus("La partie a commencé.");
  }
}
