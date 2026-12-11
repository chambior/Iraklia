// Jeton de siège par salon et par serveur, gardé dans le navigateur pour reprendre sa place.
const PREFIX = "iraklia:seat:";

export interface SavedSeat {
  token: string;
  seat: number;
  name: string;
  players: number;
}

export function seatKey(url: string, room: string): string {
  return `${PREFIX}${url}#${room}`;
}

export function saveSeat(store: Storage, url: string, room: string, seat: SavedSeat): void {
  store.setItem(seatKey(url, room), JSON.stringify(seat));
}

export function loadSeat(store: Storage, url: string, room: string): SavedSeat | null {
  const raw = store.getItem(seatKey(url, room));
  if (raw === null) return null;
  try {
    const d = JSON.parse(raw) as Partial<SavedSeat>;
    if (typeof d.token === "string" && typeof d.seat === "number" && typeof d.name === "string" && typeof d.players === "number") {
      return { token: d.token, seat: d.seat, name: d.name, players: d.players };
    }
  } catch {
    // jeton illisible : on l'ignore
  }
  return null;
}

export function forgetSeat(store: Storage, url: string, room: string): void {
  store.removeItem(seatKey(url, room));
}
