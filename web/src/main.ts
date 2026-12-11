import { App } from "./app";
import "./style.css";

/** Adresse du serveur : en développement le port local du serveur ; sinon `ws(s)://<hôte>/ws` (reverse proxy). */
export function defaultServerUrl(loc: Location, dev: boolean): string {
  if (dev) return `ws://${loc.hostname}:39039`;
  const url = new URL("ws", loc.href);
  url.protocol = loc.protocol === "https:" ? "wss:" : "ws:";
  return url.toString();
}

const root = document.getElementById("app");
if (root) new App(root, { defaultUrl: defaultServerUrl(location, import.meta.env.DEV), storage: localStorage });
