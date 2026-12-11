import { App } from "./app";
import { loadArt } from "./art";
import "./style.css";

/** Adresse du serveur : en développement le port local du serveur ; sinon `ws(s)://<hôte>/ws` (reverse proxy). */
export function defaultServerUrl(loc: Location, dev: boolean): string {
  if (dev) return `ws://${loc.hostname}:39039`;
  const url = new URL("ws", loc.href);
  url.protocol = loc.protocol === "https:" ? "wss:" : "ws:";
  return url.toString();
}

/** Salon et nombre de joueurs d'un lien d'invitation (`?salon=…&joueurs=…`). */
export function invitation(search: string): { room?: string; players?: number } {
  const params = new URLSearchParams(search);
  const room = params.get("salon") ?? undefined;
  const players = Number(params.get("joueurs"));
  return {
    ...(room && /^[A-Za-z0-9_-]{1,32}$/.test(room) ? { room } : {}),
    ...(players >= 2 && players <= 5 ? { players } : {}),
  };
}

const root = document.getElementById("app");
if (root) {
  const art = await loadArt();
  new App(root, {
    art,
    defaultUrl: defaultServerUrl(location, import.meta.env.DEV),
    storage: localStorage,
    initial: invitation(location.search),
    pageUrl: location.href,
    setTitle: (t) => (document.title = t),
  });
}
