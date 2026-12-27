"""Jouer à Iraklia en ligne de commande, pour un joueur LLM (consignes : docs/llm-joueur.md).

    tools/llm rejoindre --serveur ws://127.0.0.1:39039 --salon test --pseudo Fable      (tools\\llm sous Windows)
    tools/llm attendre | etat | coups | jouer N | annuler | historique | carte | quitter

`tools/llm` lance ce fichier avec le Python du serveur (server/.venv), qui a les dépendances du réseau.

Le joueur ne voit jamais le protocole : l'état, les coups et ce qui s'est passé sont rendus en texte.
`rejoindre` lance un petit processus de fond qui garde la connexion (la place reste « en ligne », les
événements joués par les autres sont notés) ; les autres commandes lui parlent en local. Le jeton du
siège est gardé dans le dossier personnel (~/.iraklia-llm), jamais affiché.

Le réseau réutilise le protocole du serveur (server/src/iraklia/protocol.py) ; les coups légaux viennent
du cœur C++ par `iraklia-netbot` (bots/src/netbot_main.cpp, message `legal`), comme pour les netbots.
"""

from __future__ import annotations

import argparse
import asyncio
import json
import os
import secrets
import socket
import subprocess
import sys
import time
from pathlib import Path
from typing import Any

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "server" / "src"))

DOSSIER = Path(os.environ.get("IRAKLIA_LLM_DIR", str(Path.home() / ".iraklia-llm")))
ATTENTE_DEFAUT = 100.0  # s : sous la limite de 2 min d'une commande dans une session Claude Code
INACTIF_MAX = 6 * 3600.0  # s sans aucune commande : le processus de fond s'arrête (la place est gardée)

DIEUX = {"poseidon": "Poséidon", "ares": "Arès", "zeus": "Zeus", "athena": "Athéna", "apollo": "Apollon"}
BATIMENT_DU_DIEU = {"poseidon": "port", "ares": "fortress", "zeus": "temple", "athena": "university"}
BATIMENTS = {"port": "Port", "fortress": "Forteresse", "temple": "Temple", "university": "Université",
             "metropolis": "Métropole"}
UNITES = {"fleet": "flotte", "troop": "troupe", "priest": "Prêtre", "philosopher": "Philosophe"}
CREATURES = {
    "siren": "Sirène", "pegasus": "Pégase", "giant": "Géant", "chimera": "Chimère", "cyclops": "Cyclope",
    "sphinx": "Sphinx", "sylph": "Zéphyr", "minotaur": "Minotaure", "griffin": "Griffon", "medusa": "Méduse",
    "chiron": "Chiron", "harpy": "Harpie", "polyphemus": "Polyphème", "fates": "Les Grées", "satyr": "Pan",
    "dryad": "Dryade", "kraken": "Kraken",
}
EFFETS = {
    "siren": "remplace une flotte adverse isolée par une des tiennes",
    "pegasus": "déplace des troupes d'une île à une autre sans chaîne de flottes",
    "giant": "détruit un bâtiment (pas une Métropole)",
    "chimera": "rejoue une carte de la défausse, puis remélange",
    "cyclops": "change un de tes bâtiments en un autre type",
    "sphinx": "revend des pions ou des cartes, 2 PO pièce",
    "sylph": "10 pas d'une case pour tes flottes",
    "minotaur": "figurine : vaut 2 troupes en défense sur une île",
    "griffin": "vole la moitié de l'or d'un joueur",
    "medusa": "figurine : les troupes de l'île ne peuvent plus en partir",
    "chiron": "figurine : protège l'île de Pégase, du Géant et de la Harpie",
    "harpy": "retire une troupe d'une île",
    "polyphemus": "figurine : repousse les flottes du rivage d'une île, plus personne n'y accoste",
    "fates": "touche de nouveau tes revenus",
    "satyr": "vole un Philosophe",
    "dryad": "vole un Prêtre",
    "kraken": "détruit les flottes d'une case de mer, puis avance pour 1 PO par case",
}
PRIX_PISTE = (4, 3, 2)
PRIX_RECRUE = {"poseidon": (0, 1, 2, 3), "ares": (0, 2, 3, 4), "zeus": (0, 4), "athena": (0, 4)}
CATEGORIES = ["Offrandes", "Combat", "Métropole à fonder", "Recruter", "Construire", "Déplacer des flottes",
              "Déplacer des troupes", "Créatures", "Remplacer une créature", "Finir le tour"]
GROUPE_MAX = 60  # au-delà, une catégorie de coups est résumée (voir `coups --categorie`)


# --- carte ------------------------------------------------------------------------------------

Case = tuple[int, int]


def case(c: Any) -> str:
    return f"({c[0]},{c[1]})"


def paires(data: Any) -> dict[Any, Any]:
    """Dictionnaire du protocole : une liste de paires (ou `{}` quand il est vide)."""
    if not data:
        return {}
    return {tuple(k) if isinstance(k, list) else k: v for k, v in data}


class Carte:
    """La géométrie du plateau (docs/board.md) : cases de mer, îles, rivages."""

    def __init__(self, board: dict[str, Any]) -> None:
        self.joueurs = int(board["players"])
        self.mer: dict[Case, bool] = {}  # case de mer -> corne d'abondance
        self.terre: dict[Case, int] = {}
        for t in board["tiles"]:
            c = (int(t["x"]), int(t["y"]))
            if t["kind"] == "sea":
                self.mer[c] = bool(t.get("horn"))
            else:
                self.terre[c] = int(t["island"])
        self.iles: dict[int, dict[str, Any]] = {
            int(i["id"]): {"cases": [(int(x), int(y)) for x, y in i["tiles"]], "cornes": int(i["horns"])}
            for i in board["islands"]
        }

    @staticmethod
    def voisins(c: Case) -> list[Case]:
        x, y = c
        return [(x + 1, y), (x - 1, y), (x, y + 1), (x, y - 1), (x + 1, y + 1), (x - 1, y - 1)]

    def rivage(self, ile: int) -> list[Case]:
        """Les cases de mer qui bordent l'île."""
        bord = {v for c in self.iles[ile]["cases"] for v in self.voisins(c) if v in self.mer}
        return sorted(bord)

    def iles_voisines(self, c: Case) -> list[int]:
        return sorted({self.terre[v] for v in self.voisins(c) if v in self.terre})

    def texte(self) -> str:
        lignes = [f"Carte à {self.joueurs} joueurs. Une case de mer se note (x,y) ; ses 6 voisines sont (x±1,y), "
                  "(x,y±1), (x+1,y+1) et (x−1,y−1). Une île compte pour une seule case, quelle que soit sa taille.",
                  "", "Îles (cases de terre, cornes d'origine, cases de mer du rivage) :"]
        for ile, info in sorted(self.iles.items()):
            lignes.append(f"  île {ile} : {len(info['cases'])} case(s) {' '.join(case(c) for c in info['cases'])}, "
                          f"{info['cornes']} corne(s) ; rivage : {' '.join(case(c) for c in self.rivage(ile))}")
        cornes = [case(c) for c, corne in sorted(self.mer.items()) if corne]
        lignes += ["", f"Cornes d'abondance en mer (1 PO par cycle à qui y tient une flotte) : {' '.join(cornes)}",
                   "", "Plan (une ligne par y ; « ~ » mer, « ~* » mer avec corne, un nombre : l'île ; les voisines "
                   "d'une case sont ses deux côtés et les deux cases les plus proches des lignes du dessus et du "
                   "dessous) :"]
        toutes = list(self.mer) + list(self.terre)
        ys = sorted({c[1] for c in toutes})
        debut = min(2 * c[0] - c[1] for c in toutes)
        for y in ys:
            ligne = [" "] * 200
            for c in toutes:
                if c[1] != y:
                    continue
                mot = str(self.terre[c]) if c in self.terre else ("~*" if self.mer[c] else "~")
                col = (2 * c[0] - c[1] - debut) * 2
                ligne[col:col + len(mot)] = mot
            xs = sorted(c[0] for c in toutes if c[1] == y)
            lignes.append(f"  y={y:<2} {''.join(ligne).rstrip()}    (x de {xs[0]} à {xs[-1]})")
        return "\n".join(lignes)


# --- lecture de l'état ------------------------------------------------------------------------


def acteur(vue: dict[str, Any]) -> int:
    """Le joueur qui doit décider (0 : personne, la partie est finie)."""
    if vue["phase"] == "finished":
        return 0
    if vue.get("pending_metropolis"):
        return int(vue["pending_metropolis"])
    if vue["phase"] == "offerings":
        if vue["displaced"]:
            return int(vue["displaced"][0])
        ordre = vue["turn_order"]
        return int(ordre[vue["bid_cursor"]]) if vue["bid_cursor"] < len(ordre) else 0
    bataille = vue["battle"]
    if bataille is not None and bataille.get("deciding"):
        return int(bataille["deciding"])
    ordre = vue["action_order"]
    return int(ordre[vue["action_cursor"]][0]) if vue["action_cursor"] < len(ordre) else 0


def dieu_en_cours(vue: dict[str, Any]) -> str | None:
    ordre = vue["action_order"]
    if vue["phase"] != "actions" or vue["action_cursor"] >= len(ordre):
        return None
    return str(ordre[vue["action_cursor"]][1])


class Lecture:
    """Ce qu'on lit dans la vue d'un joueur, avec la carte."""

    def __init__(self, carte: Carte, vue: dict[str, Any], moi: int, noms: list[str | None] | None = None) -> None:
        self.carte, self.vue, self.moi = carte, vue, moi
        self.noms = noms or []
        self.proprio: dict[int, int] = {int(k): int(v) for k, v in paires(vue["island_owner"]).items()}
        self.batiments: dict[int, list[str | None]] = {int(k): list(v) for k, v in paires(vue["buildings"]).items()}
        self.prosperite: dict[int, int] = {int(k): int(v) for k, v in paires(vue["extra_prosperity"]).items()}
        self.troupes: dict[int, tuple[int, int]] = {int(k): (int(v[0]), int(v[1]))
                                                    for k, v in paires(vue["troops"]).items()}
        self.flottes: dict[Case, tuple[int, int]] = {k: (int(v[0]), int(v[1]))
                                                     for k, v in paires(vue["fleets"]).items()}
        self.joueurs: dict[int, dict[str, Any]] = {int(p["id"]): p for p in vue["players"]}

    def j(self, joueur: int) -> str:
        if joueur == 0:
            return "personne"
        nom = self.noms[joueur - 1] if 0 < joueur <= len(self.noms) else None
        base = f"J{joueur}" + (f" {nom}" if nom else "")
        return base + " (toi)" if joueur == self.moi else base

    def iles_de(self, joueur: int) -> list[int]:
        return sorted(i for i, p in self.proprio.items() if p == joueur)

    def metropoles(self, joueur: int) -> int:
        return sum(1 for i in self.iles_de(joueur) if "metropolis" in self.batiments.get(i, []))

    def compte(self, joueur: int, batiment: str) -> int:
        return sum(self.batiments.get(i, []).count(batiment) for i in self.iles_de(joueur))

    def revenu(self, joueur: int) -> int:
        iles = sum(int(self.carte.iles[i]["cornes"]) + self.prosperite.get(i, 0) for i in self.iles_de(joueur))
        mer = sum(1 for c, (p, _) in self.flottes.items() if p == joueur and self.carte.mer.get(c))
        return iles + mer

    def reductions(self, joueur: int) -> int:
        """Réductions de Temple encore disponibles ce cycle (Métropoles comprises)."""
        temples = self.compte(joueur, "temple") + self.metropoles(joueur)
        return max(temples - int(self.joueurs[joueur].get("temples_used", 0)), 0)

    def prix_creature(self, emplacement: int) -> int:
        return max(PRIX_PISTE[emplacement] - self.reductions(self.moi), 1)

    def occupant_mer(self, c: Case) -> str:
        if c not in self.flottes:
            return "vide"
        p, n = self.flottes[c]
        return f"{n} flotte(s) de {self.j(p)}"

    def occupant_ile(self, ile: int) -> str:
        p = self.proprio.get(ile, 0)
        qui = "neutre" if p == 0 else f"à {self.j(p)}"
        n = self.troupes[ile][1] if ile in self.troupes else 0
        return f"{qui}, {n} troupe(s)"

    def batiments_ile(self, ile: int) -> str:
        return " ".join(f"{k + 1}:{BATIMENTS.get(b, b) if b else '—'}"
                        for k, b in enumerate(self.batiments.get(ile, [])))


def decrire_etat(carte: Carte, vue: dict[str, Any], moi: int, noms: list[str | None] | None = None,
                 or_suivi: list[int] | None = None, en_ligne: list[bool] | None = None,
                 salon: str = "") -> str:
    """L'état de la partie, en texte."""
    e = Lecture(carte, vue, moi, noms)
    n = len(vue["players"])
    but = 3 if n == 2 else 2
    phases = {"offerings": "offrandes (enchères)", "actions": "actions des dieux", "finished": "partie terminée"}
    out = [f"Partie{f' « {salon} »' if salon else ''} : {n} joueurs, cycle {vue['cycle']}, "
           f"phase : {phases.get(vue['phase'], vue['phase'])}. Victoire : {but} Métropoles à la fin d'un cycle."]
    qui = acteur(vue)
    if vue["phase"] == "finished":
        gagnants = ", ".join(e.j(w) for w in vue["winners"]) or "personne"
        out.append(f"PARTIE TERMINÉE. Gagnant(s) : {gagnants}.")
    elif qui == moi:
        out.append(f"Tu es {e.j(moi)}. C'EST À TOI DE JOUER.")
    else:
        out.append(f"Tu es {e.j(moi)}. C'est à {e.j(qui)} de jouer : pas à toi.")

    out.append("")
    out.append("Joueurs :")
    for p in sorted(e.joueurs):
        info = e.joueurs[p]
        if info["gold"] is not None:
            po = f"{info['gold']} PO"
        elif or_suivi and p <= len(or_suivi):
            po = f"environ {or_suivi[p - 1]} PO (or caché, estimé d'après ce qui s'est joué)"
        else:
            po = "or caché"
        flottes = sum(k for q, k in e.flottes.values() if q == p)
        troupes = sum(k for q, k in e.troupes.values() if q == p)
        batis = ", ".join(f"{e.compte(p, b)} {BATIMENTS[b]}" for b in ("port", "fortress", "temple", "university")
                          if e.compte(p, b))
        absent = " [déconnecté]" if en_ligne and p <= len(en_ligne) and not en_ligne[p - 1] else ""
        out.append(f"  {e.j(p)}{absent} : {po}, revenu {e.revenu(p)} PO par cycle, {info['priests']} Prêtre(s), "
                   f"{info['philosophers']} Philosophe(s), {e.metropoles(p)} Métropole(s), "
                   f"îles {' '.join(map(str, e.iles_de(p))) or 'aucune'}, {flottes}/8 flottes, {troupes}/8 troupes"
                   f"{', bâtiments : ' + batis if batis else ''}"
                   f"{f', {e.reductions(p)} réduction(s) de Temple disponible(s)' if e.reductions(p) else ''}")

    out.append("")
    out.append("Îles (emplacements de bâtiment numérotés ; la Métropole écrase les emplacements 1 et 2) :")
    figurines: dict[int, list[str]] = {}
    for f in vue["figurines"]:
        figurines.setdefault(int(f["island"]), []).append(f"{CREATURES.get(f['creature'], f['creature'])} "
                                                           f"(posée par {e.j(int(f['player']))})")
    for ile in sorted(carte.iles):
        info = carte.iles[ile]
        cornes = info["cornes"] + e.prosperite.get(ile, 0)
        out.append(f"  île {ile} ({len(info['cases'])} case(s), {cornes} PO par cycle) : {e.occupant_ile(ile)} ; "
                   f"bâtiments {e.batiments_ile(ile)}"
                   f"{' ; figurine : ' + ', '.join(figurines[ile]) if ile in figurines else ''}")

    out.append("")
    en_mer = [f"{case(c)} {e.j(p)} ×{k}{' sur une corne' if carte.mer.get(c) else ''}"
              for c, (p, k) in sorted(e.flottes.items())]
    out.append("Flottes : " + (" ; ".join(en_mer) if en_mer else "aucune"))
    libres = [case(c) for c, corne in sorted(carte.mer.items()) if corne and c not in e.flottes]
    out.append("Cornes en mer sans flotte : " + (" ".join(libres) if libres else "aucune"))
    if vue["kraken"] is not None:
        out.append(f"Kraken en {case(vue['kraken'])} : case interdite à toute flotte.")

    out.append("")
    visibles = ", ".join(DIEUX.get(g, g) for g in vue["gods_visible"])
    caches = f" (+{vue['gods_hidden']} caché(s), pour le cycle suivant)" if vue["gods_hidden"] else ""
    out.append(f"File des dieux de ce cycle, dans l'ordre où ils agiront : {visibles}{caches}, puis Apollon.")
    if vue["phase"] == "offerings":
        mises = []
        for g in vue["gods_visible"]:
            m = vue["bids"].get(g)
            mises.append(f"{DIEUX.get(g, g)} : " + (f"{e.j(int(m['player']))} à {m['amount']} PO" if m else "libre"))
        apollon = ", ".join(e.j(int(p)) for p in vue["apollo_order"]) or "personne"
        out.append("Enchères : " + " ; ".join(mises) + f" ; Apollon (gratuit) : {apollon}.")
        ordre = [("→ " if k == vue["bid_cursor"] and not vue["displaced"] else "") + e.j(int(p))
                 for k, p in enumerate(vue["turn_order"])]
        out.append("Ordre des mises (un pion par entrée) : " + ", ".join(ordre) + ".")
        if vue["displaced"]:
            d = vue["displaced"]
            out.append(f"{e.j(int(d[0]))} vient d'être délogé de {DIEUX.get(d[1], d[1])} et doit miser tout de suite "
                       "sur un autre dieu.")
        out.append(f"Tes {e.joueurs[moi]['priests']} Prêtre(s) réduisent d'autant ce que tu paieras (1 PO au moins "
                   "par offrande ; Apollon est gratuit). Tu ne peux pas miser plus que ton or.")
    elif vue["phase"] == "actions":
        ordre = []
        for k, (p, g) in enumerate(vue["action_order"]):
            marque = "(fait) " if k < vue["action_cursor"] else ("→ " if k == vue["action_cursor"] else "")
            ordre.append(f"{marque}{DIEUX.get(g, g)} : {e.j(int(p))}")
        out.append("Ordre des actions : " + " ; ".join(ordre) + ".")
        dieu = dieu_en_cours(vue)
        if dieu in PRIX_RECRUE and qui == moi:
            deja = int(vue["turn"]["recruited"])
            prix = PRIX_RECRUE[dieu]
            suite = "maximum atteint" if deja >= len(prix) else (
                f"la prochaine coûte {prix[deja]} PO" if prix[deja] else "la prochaine est gratuite")
            out.append(f"Tu joues {DIEUX[dieu]} : {deja} recrue(s) ce tour, {suite} ; bâtiment : "
                       f"{BATIMENTS[BATIMENT_DU_DIEU[dieu]]} (2 PO).")
    bataille = vue["battle"]
    if bataille is not None:
        lieu = f"l'île {bataille['where']}" if bataille["kind"] == "land" else f"la case {case(bataille['where'])}"
        out.append(f"COMBAT en cours sur {lieu} : {e.j(int(bataille['attacker']))} attaque avec "
                   f"{bataille['attackers']} unité(s) contre {e.j(int(bataille['defender']))}. "
                   f"À décider (retraite ou tenir) : {e.j(int(bataille['deciding'] or 0))}.")
    if vue.get("pending_metropolis"):
        out.append(f"{e.j(int(vue['pending_metropolis']))} a réuni les 4 types de bâtiments et doit fonder sa "
                   "Métropole avant toute autre action.")
    if vue.get("pending_clear_track"):
        out.append(f"{e.j(int(vue['pending_clear_track']))} a pris la dernière île d'un joueur et doit acheter les "
                   "créatures restantes.")

    out.append("")
    piste = []
    for k, c in enumerate(vue["creature_track"]):
        if c is None:
            piste.append(f"{PRIX_PISTE[k]} PO : vide")
        else:
            piste.append(f"{PRIX_PISTE[k]} PO : {CREATURES.get(c, c)} ({EFFETS.get(c, '?')})")
    out.append("Créatures à acheter : " + " ; ".join(piste) + ".")
    defausse = ", ".join(CREATURES.get(c, c) for c in vue["creature_discard"]) or "vide"
    out.append(f"Pioche : {vue['creature_draw']} carte(s). Défausse : {defausse}.")
    return "\n".join(out)


# --- coups --------------------------------------------------------------------------------------


def _retraits(retire: list[Any]) -> str:
    if not retire:
        return ""
    return " en retirant " + ", ".join(f"île {i} emplacement {s + 1}" for i, s in retire)


def _metropole(ile: Any, retire: list[Any]) -> str:
    if not ile:
        return ""
    return f" → les 4 types sont réunis : MÉTROPOLE sur l'île {ile}{_retraits(retire)}"


def decrire_effet(e: Lecture, effet: dict[str, Any]) -> str:
    """L'effet d'une créature, tel que le coup le jouerait."""
    sorte = effet["_"]
    if sorte == "NoEffect":
        return "sans effet (aucun effet possible, ou effet facultatif laissé de côté)"
    if sorte == "FatesEffect":
        return f"toucher de nouveau tes revenus (+{e.revenu(e.moi)} PO)"
    if sorte == "SirenEffect":
        c = tuple(effet["target"])
        reprise = f", en reprenant une de tes flottes en {case(effet['take_from'])}" if effet.get("take_from") else ""
        return f"remplacer en {case(c)} la flotte isolée ({e.occupant_mer(c)}) par une des tiennes{reprise}"
    if sorte == "PegasusEffect":
        d = int(effet["destination"])
        return (f"faire voler {effet['count']} troupe(s) de l'île {effet['origin']} vers l'île {d} "
                f"({e.occupant_ile(d)})")
    if sorte == "GiantEffect":
        i, s = int(effet["island"]), int(effet["slot"])
        b = e.batiments.get(i, [None] * (s + 1))[s]
        quoi = BATIMENTS.get(b or "", "le bâtiment")
        return f"détruire {quoi} sur l'île {i}, emplacement {s + 1} ({e.occupant_ile(i)})"
    if sorte == "CyclopsEffect":
        i, s = int(effet["island"]), int(effet["slot"])
        b = e.batiments.get(i, [None] * (s + 1))[s]
        return (f"changer ton {BATIMENTS.get(b or '', 'bâtiment')} (île {i}, emplacement {s + 1}) en "
                f"{BATIMENTS.get(effet['building'], effet['building'])}"
                f"{_metropole(effet.get('metropolis_island'), effet.get('remove', []))}")
    if sorte == "SphinxEffect":
        vendus = [f"une flotte en {case(c)}" for c in effet.get("fleets", [])]
        vendus += [f"une troupe de l'île {i}" for i in effet.get("troops", [])]
        if effet.get("priests"):
            vendus.append(f"{effet['priests']} Prêtre(s)")
        if effet.get("philosophers"):
            vendus.append(f"{effet['philosophers']} Philosophe(s)")
        return "revendre " + (", ".join(vendus) + " (2 PO pièce)" if vendus else "rien")
    if sorte == "HarpyEffect":
        i = int(effet["island"])
        return f"retirer une troupe de l'île {i} ({e.occupant_ile(i)})"
    if sorte == "GriffinEffect":
        return f"voler la moitié de l'or de {e.j(int(effet['target']))}"
    if sorte == "SatyrEffect":
        suite = f" → 4e Philosophe : MÉTROPOLE sur l'île {effet['metropolis_island']}" if effet.get(
            "metropolis_island") else ""
        return f"voler un Philosophe à {e.j(int(effet['target']))}{suite}"
    if sorte == "DryadEffect":
        return f"voler un Prêtre à {e.j(int(effet['target']))}"
    if sorte == "SylphEffect":
        pas = [f"{m['count']} flotte(s) {case(m['from'])}→{case(m['to'])}" for m in effet.get("moves", [])]
        if not pas:
            return "aucun pas"
        fin = tuple(effet["moves"][-1]["to"])
        combat = (f" ; ATTAQUE {e.occupant_mer(fin)}" if fin in e.flottes and e.flottes[fin][0] != e.moi else "")
        return f"{len(pas)} pas : " + ", ".join(pas) + combat
    if sorte == "FigurineEffect":
        i = int(effet["island"])
        return f"poser {CREATURES.get(effet['creature'], effet['creature'])} sur l'île {i} ({e.occupant_ile(i)})"
    if sorte == "PolyphemusEffect":
        i = int(effet["island"])
        pousses = [f"{case(o)} ({e.occupant_mer(tuple(o))})→{case(d) if d else 'DÉTRUITE'}"
                   for o, d in effet.get("pushes", [])]
        return (f"poser Polyphème sur l'île {i} ({e.occupant_ile(i)})"
                f"{' ; flottes repoussées : ' + ', '.join(pousses) if pousses else ' ; aucune flotte à repousser'}")
    if sorte == "KrakenEffect":
        cases = [tuple(effet["start"])] + [tuple(c) for c in effet.get("path", [])]
        touche = [f"{case(c)} ({e.occupant_mer(c)})" for c in cases]
        avance = f", {len(cases) - 1} PO de plus pour avancer" if len(cases) > 1 else ""
        return "Kraken : détruit les flottes en " + " puis ".join(touche) + avance + f" ; il reste en {case(cases[-1])}"
    if sorte == "ChimeraEffect":
        carte = CREATURES.get(effet["pick"], effet["pick"])
        return f"rejouer {carte} de la défausse : {decrire_effet(e, effet['effect'])}"
    return "effet non décrit"


def decrire_coup(e: Lecture, a: dict[str, Any]) -> tuple[str, str]:
    """(catégorie, description) d'un coup."""
    vue, sorte = e.vue, a["_"]
    dieu = dieu_en_cours(vue)
    deja = int(vue["turn"]["recruited"])

    def prix_recrue(nombre: int) -> str:
        prix = PRIX_RECRUE.get(dieu or "", ())
        total = sum(prix[deja + k] for k in range(nombre) if deja + k < len(prix))
        return "gratuit" if total == 0 else f"{total} PO"

    if sorte == "PlaceBid":
        if a["god"] == "apollo":
            return "Offrandes", "Te placer sur Apollon (gratuit : de l'or, mais aucune action ce tour)"
        return "Offrandes", f"Miser {a['amount']} PO sur {DIEUX.get(a['god'], a['god'])}"
    if sorte == "EndTurn":
        if a.get("apollo_island"):
            return "Finir le tour", (f"Finir ton tour d'Apollon et poser le marqueur de prospérité (+1 PO par cycle) "
                                     f"sur l'île {a['apollo_island']}")
        return "Finir le tour", f"Finir ton tour{f' ({DIEUX[dieu]})' if dieu in DIEUX else ''} et passer la main"
    if sorte == "Stand":
        return "Combat", "Tenir bon : le combat continue (nouvel assaut)"
    if sorte == "Retreat":
        vers = a.get("to")
        lieu = f"la case {case(vers)}" if isinstance(vers, list) else f"l'île {vers}"
        return "Combat", f"Battre en retraite vers {lieu}"
    if sorte == "FoundMetropolis":
        return "Métropole à fonder", (f"Fonder la Métropole sur l'île {a['metropolis_island']}"
                                      f"{_retraits(a.get('remove', []))}")
    if sorte == "RecruitFleets":
        ou = []
        for c in a["seas"]:
            c = tuple(c)
            ennemi = c in e.flottes and e.flottes[c][0] != e.moi
            ou.append(f"{case(c)}{' sur une corne' if e.carte.mer.get(c) else ''}"
                      + (f" : ATTAQUE {e.occupant_mer(c)}" if ennemi else
                         (f" (déjà {e.flottes[c][1]} à toi)" if c in e.flottes else "")))
        return "Recruter", f"Recruter {len(a['seas'])} flotte(s) en {', '.join(ou)} ({prix_recrue(len(a['seas']))})"
    if sorte == "RecruitTroops":
        iles = ", ".join(f"l'île {i}" for i in a["islands"])
        return "Recruter", f"Recruter {len(a['islands'])} troupe(s) sur {iles} ({prix_recrue(len(a['islands']))})"
    if sorte == "RecruitPriests":
        return "Recruter", f"Recruter {a['count']} Prêtre(s) ({prix_recrue(int(a['count']))})"
    if sorte == "RecruitPhilosophers":
        metro = "".join(f" → 4e Philosophe : MÉTROPOLE sur l'île {i}" for i in a.get("metropolis_islands", []))
        return "Recruter", f"Recruter {a['count']} Philosophe(s) ({prix_recrue(int(a['count']))}){metro}"
    if sorte == "Build":
        quoi = BATIMENTS.get(BATIMENT_DU_DIEU.get(dieu or "", ""), "bâtiment")
        return "Construire", (f"Construire : {quoi} sur l'île {a['island']}, emplacement {a['slot'] + 1} (2 PO)"
                              f"{_metropole(a.get('metropolis_island'), a.get('remove', []))}")
    if sorte == "MoveFleets":
        origine = tuple(a["origin"])
        chemin = [tuple(s["to"]) for s in a["steps"]]
        fin = chemin[-1]
        notes = []
        if e.carte.mer.get(origine) and e.flottes.get(origine, (0, 0))[1] <= a["count"]:
            notes.append("ABANDONNE la corne du départ")
        if e.carte.mer.get(fin):
            notes.append("arrive sur une corne")
        if fin in e.flottes and e.flottes[fin][0] != e.moi:
            notes.append(f"ATTAQUE {e.occupant_mer(fin)}")
        route = f" par {' '.join(case(c) for c in chemin[:-1])}" if len(chemin) > 1 else ""
        extras = [f"ramasse {s['pickup']} en {case(s['to'])}" for s in a["steps"] if s.get("pickup")]
        extras += [f"laisse {s['drop']} en {case(s['to'])}" for s in a["steps"] if s.get("drop")]
        return "Déplacer des flottes", (f"Déplacer {a['count']} flotte(s) de {case(origine)} à {case(fin)}{route} "
                                        f"(1 PO){' ; ' + ', '.join(extras) if extras else ''}"
                                        f"{' ; ' + ', '.join(notes) if notes else ''}")
    if sorte == "MoveTroops":
        o, d = int(a["origin"]), int(a["destination"])
        notes = [e.occupant_ile(d)]
        cible = e.proprio.get(d, 0)
        if cible != e.moi:
            notes.append("ATTAQUE" if d in e.troupes else "prise sans combat")
        if e.troupes.get(o, (0, 0))[1] <= a["count"]:
            notes.append(f"l'île {o} reste à toi mais sans troupe")
        return "Déplacer des troupes", (f"Déplacer {a['count']} troupe(s) de l'île {o} vers l'île {d} (1 PO) ; "
                                        + ", ".join(notes))
    if sorte == "BuyCreature":
        k = int(a["slot"])
        piste = vue["creature_track"]
        nom = piste[k] if k < len(piste) and piste[k] else "?"
        return "Créatures", (f"Acheter {CREATURES.get(nom, nom)} ({e.prix_creature(k)} PO) : "
                             f"{decrire_effet(e, a['effect'])}")
    if sorte == "ReplaceCreature":
        k = int(a["slot"])
        nom = vue["creature_track"][k]
        return "Remplacer une créature", (f"Défausser {CREATURES.get(nom, nom)} (case à {PRIX_PISTE[k]} PO) et la "
                                          "remplacer par la carte du dessus de la pioche (1 PO)")
    return "Finir le tour", "coup non décrit"


def _cle(vue: dict[str, Any], a: dict[str, Any], categorie: str, texte: str) -> tuple[Any, ...]:
    rang = CATEGORIES.index(categorie)
    if a["_"] == "PlaceBid":
        dieux = [*vue["gods_visible"], "apollo"]
        return (rang, dieux.index(a["god"]) if a["god"] in dieux else 9, int(a["amount"]), "")
    if a["_"] == "BuyCreature":
        return (rang, int(a["slot"]), 0, texte)
    return (rang, 0, 0, texte)


def ranger_coups(e: Lecture, actions: list[dict[str, Any]]) -> list[tuple[str, str, dict[str, Any]]]:
    """Les coups dans l'ordre où ils sont numérotés : (catégorie, description, action)."""
    decrits = [(*decrire_coup(e, a), a) for a in actions]
    decrits.sort(key=lambda d: _cle(e.vue, d[2], d[0], d[1]))
    return decrits


def lister_coups(e: Lecture, coups: list[tuple[str, str, dict[str, Any]]], categorie: str | None = None,
                 filtre: str | None = None) -> str:
    """La liste numérotée (à partir de 1). Les mises d'un même dieu tiennent sur une ligne."""
    if not coups:
        return "Aucun coup à jouer."
    out: list[str] = []
    par_categorie: dict[str, list[int]] = {}
    for k, (cat, _, _) in enumerate(coups):
        par_categorie.setdefault(cat, []).append(k)
    complet = categorie is not None or filtre is not None
    for cat in CATEGORIES:
        indices = par_categorie.get(cat, [])
        if categorie is not None and categorie.lower() not in cat.lower():
            continue
        if filtre is not None:
            indices = [k for k in indices if filtre.lower() in coups[k][1].lower()]
        if not indices:
            continue
        out.append(f"{cat} :")
        if cat == "Offrandes":
            out += _lignes_mises(e, coups, indices)
            continue
        if cat == "Créatures":
            out += _lignes_creatures(e, coups, indices, complet)
            continue
        if len(indices) > GROUPE_MAX and not complet:
            out.append(f"  n° {indices[0] + 1} à {indices[-1] + 1} : {len(indices)} coups, par exemple :")
            indices_montres = indices[:8]
            out += [f"  {k + 1:>4}. {coups[k][1]}" for k in indices_montres]
            out.append(f"        … pour tout voir : coups --categorie \"{cat}\" (ou coups --filtre MOT)")
            continue
        out += [f"  {k + 1:>4}. {coups[k][1]}" for k in indices]
    return "\n".join(out) if out else "Aucun coup ne correspond."


def _lignes_mises(e: Lecture, coups: list[tuple[str, str, dict[str, Any]]], indices: list[int]) -> list[str]:
    out: list[str] = []
    par_dieu: dict[str, list[int]] = {}
    for k in indices:
        par_dieu.setdefault(coups[k][2]["god"], []).append(k)
    pretres = int(e.joueurs[e.moi]["priests"])
    for dieu, ks in par_dieu.items():
        if dieu == "apollo":
            out += [f"  {k + 1:>4}. {coups[k][1]}" for k in ks]
            continue
        tenu = e.vue["bids"].get(dieu)
        etat = f"tenu par {e.j(int(tenu['player']))} à {tenu['amount']} PO" if tenu else "libre"
        montants = [int(coups[k][2]["amount"]) for k in ks]
        suite = all(montants[i] + 1 == montants[i + 1] for i in range(len(montants) - 1))
        if len(ks) > 2 and suite:
            ecart = ks[0] + 1 - montants[0]
            formule = "n° = mise" if ecart == 0 else f"n° = mise {'+' if ecart > 0 else '−'} {abs(ecart)}"
            out.append(f"  {ks[0] + 1:>4} à {ks[-1] + 1}. Miser sur {DIEUX.get(dieu, dieu)} de {montants[0]} à "
                       f"{montants[-1]} PO ({formule}) ; {etat}"
                       f"{f' ; tu paieras la mise moins {pretres} (1 PO au moins)' if pretres else ''}")
        else:
            out += [f"  {k + 1:>4}. {coups[k][1]} ; {etat}" for k in ks]
    return out


def _lignes_creatures(e: Lecture, coups: list[tuple[str, str, dict[str, Any]]], indices: list[int],
                      complet: bool) -> list[str]:
    out: list[str] = []
    par_case: dict[int, list[int]] = {}
    for k in indices:
        par_case.setdefault(int(coups[k][2]["slot"]), []).append(k)
    for _, ks in sorted(par_case.items()):
        if len(ks) > GROUPE_MAX and not complet:
            nom = coups[ks[0]][1].split(" : ")[0]
            out.append(f"  n° {ks[0] + 1} à {ks[-1] + 1} : {nom}, {len(ks)} façons, par exemple :")
            out += [f"  {k + 1:>4}. {coups[k][1]}" for k in ks[:8]]
            out.append("        … pour tout voir : coups --categorie Créatures (ou coups --filtre MOT)")
        else:
            out += [f"  {k + 1:>4}. {coups[k][1]}" for k in ks]
    return out


# --- événements -----------------------------------------------------------------------------------


def decrire_evenement(ev: dict[str, Any], j: Any) -> str | None:
    """Une ligne de journal pour un événement du serveur (`j` : numéro de joueur -> nom)."""
    sorte = ev.get("_")

    def lieu(kind: Any, where: Any) -> str:
        return f"l'île {where}" if kind == "land" else f"la case {case(where)}"

    if sorte == "CycleStarted":
        dieux = ", ".join(DIEUX.get(g, g) for g in ev["gods"])
        creatures = ", ".join(f"{PRIX_PISTE[k]} PO {CREATURES.get(c, c)}" for k, c in enumerate(ev["creatures"]) if c)
        ordre = ", ".join(j(int(p)) for p in ev["turn_order"])
        return (f"=== Cycle {ev['cycle']} === dieux : {dieux} ; créatures : {creatures or 'aucune'} ; "
                f"ordre des mises : {ordre}")
    if sorte == "IncomeReceived":
        return f"{j(ev['player'])} reçoit {ev['amount']} PO de revenus"
    if sorte == "BidPlaced":
        if ev["god"] == "apollo":
            return f"{j(ev['player'])} se place sur Apollon"
        return f"{j(ev['player'])} mise {ev['amount']} PO sur {DIEUX.get(ev['god'], ev['god'])}"
    if sorte == "BidDisplaced":
        return f"{j(ev['player'])} est délogé de {DIEUX.get(ev['god'], ev['god'])} et doit miser ailleurs"
    if sorte == "OfferingsPaid":
        return "Offrandes payées : " + ", ".join(f"{j(int(p))} {c} PO" for p, c in ev["payments"])
    if sorte == "ActionsStarted":
        return "Ordre des actions : " + " ; ".join(f"{DIEUX.get(g, g)} {j(int(p))}" for p, g in ev["order"])
    if sorte == "ApolloIncome":
        ile = f" et pose un marqueur de prospérité sur l'île {ev['prosperity_island']}" if ev.get(
            "prosperity_island") else ""
        return f"{j(ev['player'])} (Apollon) reçoit {ev['amount']} PO{ile}"
    if sorte == "TurnEnded":
        return f"{j(ev['player'])} finit son tour"
    if sorte == "GameWon":
        return "PARTIE TERMINÉE. Gagnant(s) : " + ", ".join(j(int(p)) for p in ev["winners"])
    if sorte == "Recruited":
        return (f"{j(ev['player'])} recrute {ev['count']} {UNITES.get(ev['unit'], ev['unit'])}(s) "
                f"({ev['cost']} PO)")
    if sorte == "Built":
        return (f"{j(ev['player'])} construit : {BATIMENTS.get(ev['building'], ev['building'])} sur l'île "
                f"{ev['island']}, emplacement {ev['slot'] + 1} ({ev['cost']} PO)")
    if sorte == "MetropolisCreated":
        return f"{j(ev['player'])} fonde une MÉTROPOLE sur l'île {ev['island']}"
    if sorte == "FleetsMoved":
        chemin = " ".join(case(c) for c in ev["path"])
        return f"{j(ev['player'])} déplace des flottes de {case(ev['origin'])} par {chemin}"
    if sorte == "TroopsMoved":
        return (f"{j(ev['player'])} déplace {ev['count']} troupe(s) de l'île {ev['origin']} vers l'île "
                f"{ev['destination']}")
    if sorte == "IslandCaptured":
        return f"{j(ev['player'])} prend l'île {ev['island']} sans combat"
    if sorte == "BattleStarted":
        return (f"Combat sur {lieu(ev['kind'], ev['where'])} : {j(ev['attacker'])} attaque avec {ev['attackers']} "
                f"unité(s) contre {j(ev['defender'])}")
    if sorte == "AssaultResolved":
        bonus = f" + {ev['defense_bonus']} de bonus" if ev.get("defense_bonus") else ""
        return (f"  assaut : attaquant dé {ev['attacker_roll']} + {ev['attackers_before']} unité(s), défenseur dé "
                f"{ev['defender_roll']} + {ev['defenders_before']} unité(s){bonus} → il reste "
                f"{ev['attackers_left']} à l'attaquant, {ev['defenders_left']} au défenseur")
    if sorte == "RetreatOffered":
        return f"  {j(ev['player'])} peut battre en retraite"
    if sorte == "Retreated":
        vers = ev["to"]
        ou = f"la case {case(vers)}" if isinstance(vers, list) else f"l'île {vers}"
        return f"  {j(ev['player'])} bat en retraite vers {ou}"
    if sorte == "BattleEnded":
        if not ev.get("winner"):
            return "Combat terminé : les deux camps sont anéantis"
        return f"Combat terminé sur {lieu(ev['kind'], ev['where'])} : {j(ev['winner'])} l'emporte"
    if sorte == "CreatureBought":
        return f"{j(ev['player'])} achète {CREATURES.get(ev['creature'], ev['creature'])} ({ev['cost']} PO)"
    if sorte == "CreatureEffect":
        detail = str(ev.get("detail", "")).replace("Hex(x=", "(").replace(", y=", ",")
        return f"  effet de {CREATURES.get(ev['creature'], ev['creature'])} : {detail}"
    if sorte == "TrackReplaced":
        tiree = CREATURES.get(ev["drawn"], ev["drawn"]) if ev.get("drawn") else "rien (plus de cartes)"
        return (f"{j(ev['player'])} défausse {CREATURES.get(ev['discarded'], ev['discarded'])} de la piste "
                f"(case à {PRIX_PISTE[ev['slot']]} PO) ; arrive : {tiree}")
    if sorte == "FigurinesCancelled":
        return (f"Sur l'île {ev['island']}, {CREATURES.get(ev['placed'], ev['placed'])} et "
                f"{CREATURES.get(ev['removed'], ev['removed'])} s'annulent")
    if sorte == "TurnRewound":
        return f"{j(ev['player'])} annule {ev.get('undone', 1)} coup(s) : la partie revient en arrière"
    return f"(événement {sorte})"


# --- processus de fond ----------------------------------------------------------------------------


def fichier(profil: str) -> Path:
    return DOSSIER / f"{profil}.json"


def lire(profil: str) -> dict[str, Any]:
    try:
        data: dict[str, Any] = json.loads(fichier(profil).read_text(encoding="utf-8"))
        return data
    except (OSError, ValueError):
        return {}


def ecrire(profil: str, data: dict[str, Any]) -> None:
    DOSSIER.mkdir(parents=True, exist_ok=True)
    chemin = fichier(profil)
    provisoire = chemin.with_suffix(".tmp")
    provisoire.write_text(json.dumps(data, ensure_ascii=False, indent=1), encoding="utf-8")
    if os.name != "nt":
        os.chmod(provisoire, 0o600)  # le jeton du siège ne regarde que ce compte
    os.replace(provisoire, chemin)


def cerveau_exe() -> Path | None:
    """`iraklia-netbot` le plus récent parmi les dossiers de compilation du dépôt."""
    noms = ["bin/Release/iraklia-netbot.exe", "bin/iraklia-netbot", "bin/Release/iraklia-netbot"]
    trouves = [d / n for d in ROOT.glob("build*") for n in noms if (d / n).is_file()]
    return max(trouves, key=lambda p: p.stat().st_mtime) if trouves else None


class Cerveau:
    """`iraklia-netbot` : une ligne JSON envoyée, une ligne JSON reçue. Ici il ne choisit aucun coup."""

    def __init__(self, exe: Path) -> None:
        options: dict[str, Any] = {}
        if os.name == "nt":
            options["creationflags"] = subprocess.CREATE_NO_WINDOW
        self.proc = subprocess.Popen([str(exe)], cwd=ROOT, stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                                     stderr=subprocess.DEVNULL, text=True, encoding="utf-8", **options)

    def ask(self, message: dict[str, Any]) -> dict[str, Any]:
        assert self.proc.stdin and self.proc.stdout
        self.proc.stdin.write(json.dumps(message) + "\n")
        self.proc.stdin.flush()
        line = self.proc.stdout.readline()
        if not line:
            raise RuntimeError("iraklia-netbot s'est arrêté")
        answer: dict[str, Any] = json.loads(line)
        return answer

    def close(self) -> None:
        try:
            if self.proc.stdin:
                self.proc.stdin.close()
            self.proc.wait(timeout=5)
        except (OSError, subprocess.TimeoutExpired):
            self.proc.kill()


class Fond:
    """Le processus de fond : garde la connexion au serveur et répond aux commandes locales."""

    def __init__(self, profil: str) -> None:
        self.profil = profil
        self.cfg = lire(profil)
        self.siege = 0
        self.noms: list[str | None] = []
        self.en_ligne: list[bool] = []
        self.commencee = False
        self.regles: dict[str, Any] | None = None
        self.carte: Carte | None = None
        self.vue: dict[str, Any] | None = None
        self.version = 0  # change à chaque état reçu
        self.refus = 0  # change à chaque refus du serveur
        self.dernier_refus = ""
        self.journal: list[str] = []
        self.lu = 0  # lignes du journal déjà montrées au joueur
        self.coups: tuple[int, list[tuple[str, str, dict[str, Any]]], bool] | None = None
        self.cerveau: Cerveau | None = None
        self.en_attente: list[tuple[list[dict[str, Any]], dict[str, Any]]] = []
        self.ws: Any = None
        self.lien = "connexion en cours"
        self.change = asyncio.Condition()
        self.vu = time.monotonic()  # dernière commande locale
        self.arret = asyncio.Event()

    # --- serveur de jeu ---

    def j(self, joueur: Any) -> str:
        joueur = int(joueur)
        nom = self.noms[joueur - 1] if 0 < joueur <= len(self.noms) else None
        base = f"J{joueur}" + (f" {nom}" if nom else "")
        return base + " (toi)" if joueur == self.siege else base

    async def signaler(self) -> None:
        async with self.change:
            self.change.notify_all()

    def noter(self, evenements: Any, etat: dict[str, Any]) -> None:
        assert self.cerveau is not None
        self.cerveau.ask({"events": list(evenements), "state": etat, "observe": True})
        for ev in evenements:
            ligne = decrire_evenement(ev, self.j)
            if ligne:
                self.journal.append(ligne)
        if len(self.journal) > 3000:
            retire = len(self.journal) - 2000
            del self.journal[:retire]
            self.lu = max(self.lu - retire, 0)
        self.vue = etat
        self.version += 1

    async def jeu(self) -> None:
        from websockets.asyncio.client import connect

        from iraklia import protocol as proto

        while not self.arret.is_set():
            try:
                async with connect(self.cfg["url"], open_timeout=15) as ws:
                    self.ws = ws
                    assis = False  # sur cette connexion
                    places = int(self.cfg.get("players", 2))
                    arrivee = proto.Join(self.cfg["room"], self.cfg["name"], places, self.cfg.get("token"))
                    await ws.send(proto.encode(arrivee))
                    async for raw in ws:
                        if not isinstance(raw, bytes):
                            continue
                        msg = proto.decode(raw)
                        match msg:
                            case proto.Joined(seat=siege, token=jeton, seats=noms, started=commencee, rules=regles):
                                self.siege, self.noms = siege, list(noms)
                                self.commencee, self.regles = commencee, regles
                                self.cfg["token"], self.cfg["seat"] = jeton, siege
                                ecrire(self.profil, self.cfg)
                                self.lien, assis = "connecté", True
                                if self.carte is None:
                                    await ws.send(proto.encode(proto.GetBoard(len(noms))))
                            case proto.LobbyMessage(seats=noms, started=commencee, online=en_ligne):
                                self.noms, self.commencee = list(noms), commencee
                                self.en_ligne = list(en_ligne) if en_ligne else []
                            case proto.BoardMessage(board=donnees):
                                self.demarrer_cerveau(donnees)
                                for evenements, etat in self.en_attente:
                                    self.noter(evenements, etat)
                                self.en_attente.clear()
                            case proto.Update(events=evenements, state=etat):
                                self.commencee = True
                                if self.carte is None:
                                    self.en_attente.append((list(evenements), etat))
                                elif evenements or etat != self.vue:
                                    self.noter(evenements, etat)
                            case proto.Error(reason=raison):
                                self.dernier_refus = raison
                                self.refus += 1
                                if not assis:  # refusé à l'entrée du salon : inutile d'insister
                                    self.siege = 0
                                    self.lien = f"refusé par le serveur : {raison}"
                                    await self.signaler()
                                    return
                            case _:
                                pass
                        await self.signaler()
            except Exception as exc:  # coupure, serveur absent : on retente
                self.lien = f"déconnecté ({type(exc).__name__}), nouvelle tentative en cours"
            else:
                self.lien = "déconnecté, nouvelle tentative en cours"
            self.ws = None
            await self.signaler()
            try:
                await asyncio.wait_for(self.arret.wait(), timeout=3)
            except TimeoutError:
                pass

    def demarrer_cerveau(self, donnees: dict[str, Any]) -> None:
        exe = cerveau_exe()
        if exe is None:
            raise RuntimeError("iraklia-netbot introuvable : compilez les bots (voir docs/llm-joueur.md)")
        self.carte = Carte(donnees)
        self.cerveau = Cerveau(exe)
        self.cerveau.ask({"board": donnees, "seat": self.siege, "bot": "look", "rules": self.regles})

    # --- commandes locales ---

    def lecture(self) -> Lecture:
        assert self.carte is not None and self.vue is not None
        return Lecture(self.carte, self.vue, self.siege, self.noms)

    def nouvelles(self) -> str:
        """Ce qui s'est passé depuis la dernière fois qu'on l'a montré."""
        lignes = self.journal[self.lu:]
        self.lu = len(self.journal)
        if not lignes:
            return ""
        return "Depuis ton dernier appel :\n" + "\n".join("  " + ligne for ligne in lignes) + "\n\n"

    def situation(self) -> str:
        """Une ligne : à qui de jouer."""
        if self.vue is None:
            assis = ", ".join(f"J{k + 1} {n}" if n else f"J{k + 1} (libre)" for k, n in enumerate(self.noms))
            return (f"Tu es assis au siège {self.siege}. La partie n'a pas commencé : il manque des joueurs "
                    f"({assis}). Relance `attendre`.")
        e = self.lecture()
        if self.vue["phase"] == "finished":
            return "PARTIE TERMINÉE. Gagnant(s) : " + (", ".join(e.j(w) for w in self.vue["winners"]) or "personne")
        qui = acteur(self.vue)
        if qui == self.siege:
            quoi = "miser" if self.vue["phase"] == "offerings" else (
                "décider dans le combat" if self.vue["battle"] is not None else
                f"jouer {DIEUX.get(dieu_en_cours(self.vue) or '', 'ton tour')}")
            return f"C'EST À TOI DE JOUER (cycle {self.vue['cycle']}, {quoi}). Fais `etat` puis `coups`."
        return f"Ce n'est pas à toi : c'est à {e.j(qui)} de jouer (cycle {self.vue['cycle']}). Fais `attendre`."

    def calculer_coups(self) -> tuple[list[tuple[str, str, dict[str, Any]]], bool]:
        if self.coups is not None and self.coups[0] == self.version:
            return self.coups[1], self.coups[2]
        assert self.cerveau is not None
        reponse = self.cerveau.ask({"legal": True})
        if "actions" not in reponse:
            raise RuntimeError("cet iraklia-netbot ne sait pas lister les coups : recompilez les bots "
                               "(voir docs/llm-joueur.md)")
        actions = reponse["actions"] if int(reponse.get("player", 0)) == self.siege else []
        coups = ranger_coups(self.lecture(), actions)
        self.coups = (self.version, coups, bool(reponse.get("truncated")))
        return coups, bool(reponse.get("truncated"))

    def or_suivi(self) -> list[int] | None:
        if self.cerveau is None:
            return None
        return [int(g) for g in self.cerveau.ask({"legal": True}).get("gold", [])] or None

    async def attendre_que(self, condition: Any, duree: float) -> bool:
        async with self.change:
            try:
                await asyncio.wait_for(self.change.wait_for(condition), timeout=duree)
                return True
            except TimeoutError:
                return False

    async def envoyer(self, message: Any) -> str:
        """Envoie un message de jeu et rend ce qui en résulte."""
        from iraklia.protocol import encode

        if self.ws is None:
            return f"Pas de liaison avec le serveur ({self.lien}). Réessaie dans un instant."
        version, refus = self.version, self.refus
        await self.ws.send(encode(message))
        if not await self.attendre_que(lambda: self.version != version or self.refus != refus, 20):
            return "Le serveur n'a pas répondu. Fais `etat` pour voir où en est la partie."
        if self.refus != refus:
            return f"REFUSÉ par le serveur : {self.dernier_refus}\nRien n'a changé. Refais `coups`."
        return "Fait.\n\n" + self.nouvelles() + self.situation()

    async def commande(self, nom: str, args: dict[str, Any]) -> str:
        from iraklia.protocol import ActionMessage, Undo

        if nom == "statut":
            if self.siege == 0:
                return f"Pas encore assis : {self.lien}."
            return f"Liaison : {self.lien}.\n" + self.situation()
        if nom == "quitter":
            self.arret.set()
            return "Processus de fond arrêté. Ta place est gardée : `rejoindre` la reprend."
        if self.siege == 0:
            return f"Pas encore assis dans le salon : {self.lien}."
        if nom == "attendre":
            duree = float(args.get("max", ATTENTE_DEFAUT))
            pret = await self.attendre_que(
                lambda: self.vue is not None and (self.vue["phase"] == "finished" or acteur(self.vue) == self.siege),
                duree)
            fin = "" if pret else f"(Toujours rien pour toi après {duree:.0f} s : relance `attendre`.)\n"
            return self.nouvelles() + fin + self.situation()
        if self.vue is None or self.carte is None:
            return self.situation()
        if nom == "etat":
            texte = decrire_etat(self.carte, self.vue, self.siege, self.noms, self.or_suivi(), self.en_ligne,
                                 str(self.cfg.get("room", "")))
            lien = "" if self.lien == "connecté" else f"\n\nATTENTION, liaison : {self.lien}."
            return self.nouvelles() + texte + lien
        if nom == "carte":
            return self.carte.texte()
        if nom == "historique":
            lignes = self.journal[-int(args.get("n", 40)):]
            return "\n".join(lignes) if lignes else "Rien ne s'est encore passé."
        if nom == "coups":
            if self.vue["phase"] == "finished" or acteur(self.vue) != self.siege:
                return self.situation()
            coups, tronque = self.calculer_coups()
            entete = f"{len(coups)} coup(s) possible(s) (joue-en un avec `jouer N`) :\n"
            fin = ("\n\nRappel : après un coup, la liste change ; refais `coups` avant chaque `jouer`. Un tour de dieu "
                   "dure jusqu'à « Finir ton tour ».")
            if tronque:
                fin += "\n(La liste était trop longue : elle est incomplète.)"
            return entete + lister_coups(self.lecture(), coups, args.get("categorie"), args.get("filtre")) + fin
        if nom == "jouer":
            if self.vue["phase"] == "finished" or acteur(self.vue) != self.siege:
                return "Rien n'a été joué. " + self.situation()
            if self.coups is None or self.coups[0] != self.version:
                return ("Rien n'a été joué : la situation a changé depuis ta dernière liste. Refais `coups`, puis "
                        "`jouer N`.")
            coups = self.coups[1]
            n = int(args.get("n", 0))
            if not 1 <= n <= len(coups):
                return f"Rien n'a été joué : le coup {n} n'existe pas (1 à {len(coups)})."
            return f"Coup {n} : {coups[n - 1][1]}\n" + await self.envoyer(ActionMessage(coups[n - 1][2]))
        if nom == "annuler":
            return await self.envoyer(Undo(bool(args.get("tout"))))
        return f"Commande inconnue : {nom}"

    async def client(self, reader: asyncio.StreamReader, writer: asyncio.StreamWriter) -> None:
        try:
            demande = json.loads(await reader.readline())
            if demande.get("secret") != self.cfg["secret"]:
                reponse = {"ok": False, "text": "refusé"}
            else:
                self.vu = time.monotonic()
                try:
                    reponse = {"ok": True, "text": await self.commande(demande["cmd"], demande.get("args", {}))}
                except Exception as exc:  # une commande ne doit pas faire tomber le processus de fond
                    reponse = {"ok": False, "text": f"Erreur de l'outil : {type(exc).__name__} : {exc}"}
            writer.write((json.dumps(reponse) + "\n").encode("utf-8"))
            await writer.drain()
        except (OSError, ValueError):
            pass
        finally:
            writer.close()

    async def run(self) -> None:
        serveur = await asyncio.start_server(self.client, "127.0.0.1", 0)
        self.cfg["port"] = serveur.sockets[0].getsockname()[1]
        self.cfg["secret"] = secrets.token_hex(16)
        self.cfg["pid"] = os.getpid()
        ecrire(self.profil, self.cfg)
        partie = asyncio.create_task(self.jeu())
        while not self.arret.is_set():
            try:
                await asyncio.wait_for(self.arret.wait(), timeout=30)
            except TimeoutError:
                pass
            if time.monotonic() - self.vu > INACTIF_MAX or lire(self.profil).get("pid") != os.getpid():
                self.arret.set()  # plus personne ne s'en sert, ou un autre processus a pris le profil
        partie.cancel()
        serveur.close()
        if self.cerveau is not None:
            self.cerveau.close()
        cfg = lire(self.profil)
        if cfg.get("pid") == os.getpid():
            for cle in ("port", "secret", "pid"):
                cfg.pop(cle, None)
            ecrire(self.profil, cfg)


# --- ligne de commande ----------------------------------------------------------------------------


def demander(profil: str, cmd: str, args: dict[str, Any], delai: float) -> str | None:
    """Envoie une commande au processus de fond ; None s'il ne répond pas."""
    cfg = lire(profil)
    if "port" not in cfg or "secret" not in cfg:
        return None
    try:
        with socket.create_connection(("127.0.0.1", int(cfg["port"])), timeout=3) as s:
            s.settimeout(delai)
            s.sendall((json.dumps({"secret": cfg["secret"], "cmd": cmd, "args": args}) + "\n").encode("utf-8"))
            donnees = b""
            while not donnees.endswith(b"\n"):
                morceau = s.recv(65536)
                if not morceau:
                    break
                donnees += morceau
        return str(json.loads(donnees)["text"])
    except (OSError, ValueError, KeyError):
        return None


def lancer_fond(profil: str) -> None:
    DOSSIER.mkdir(parents=True, exist_ok=True)
    journal = (DOSSIER / f"{profil}.log").open("a", encoding="utf-8")
    commande = [sys.executable, str(Path(__file__).resolve()), "--fond", profil]
    communs: dict[str, Any] = {"stdin": subprocess.DEVNULL, "stdout": journal, "stderr": journal, "cwd": str(ROOT)}
    if os.name == "nt":
        base = subprocess.CREATE_NO_WINDOW | subprocess.CREATE_NEW_PROCESS_GROUP
        try:  # hors du groupe de tâches de l'appelant, pour survivre à la fin de la commande
            subprocess.Popen(commande, creationflags=base | subprocess.CREATE_BREAKAWAY_FROM_JOB, **communs)
        except OSError:
            subprocess.Popen(commande, creationflags=base, **communs)
    else:
        subprocess.Popen(commande, start_new_session=True, **communs)


def assurer_fond(profil: str) -> bool:
    """Relance le processus de fond s'il ne répond plus (il reprend la place avec le jeton gardé)."""
    if demander(profil, "statut", {}, 5) is not None:
        return True
    cfg = lire(profil)
    if not cfg.get("room"):
        return False
    for cle in ("port", "secret", "pid"):
        cfg.pop(cle, None)
    ecrire(profil, cfg)
    lancer_fond(profil)
    limite = time.monotonic() + 20
    while time.monotonic() < limite:
        time.sleep(0.3)
        if demander(profil, "statut", {}, 5) is not None:
            return True
    return False


def rejoindre(args: argparse.Namespace) -> str:
    ancien = lire(args.profil)
    if demander(args.profil, "quitter", {}, 5) is not None:  # l'ancien processus de fond rend le profil
        limite = time.monotonic() + 10
        while "pid" in lire(args.profil) and time.monotonic() < limite:
            time.sleep(0.2)
    meme = (ancien.get("url"), ancien.get("room"), ancien.get("name")) == (args.serveur, args.salon, args.pseudo)
    cfg: dict[str, Any] = {"url": args.serveur, "room": args.salon, "name": args.pseudo, "players": args.joueurs}
    if meme and ancien.get("token") and not args.nouvelle_place:
        cfg["token"] = ancien["token"]  # même salon, même pseudo : on reprend sa place
    ecrire(args.profil, cfg)
    if cerveau_exe() is None:
        return "iraklia-netbot introuvable : compilez d'abord les bots (voir docs/llm-joueur.md)."
    if not assurer_fond(args.profil):
        return f"Le processus de fond n'a pas démarré (voir {DOSSIER / (args.profil + '.log')})."
    limite = time.monotonic() + 20
    texte = ""
    while time.monotonic() < limite:
        texte = demander(args.profil, "statut", {}, 5) or ""
        if not texte.startswith("Pas encore assis : connexion en cours"):
            break
        time.sleep(0.5)
    return f"Salon « {args.salon} » sur {args.serveur}, pseudo {args.pseudo}.\n{texte}"


def main() -> None:
    if hasattr(sys.stdout, "reconfigure"):
        sys.stdout.reconfigure(encoding="utf-8")
    if len(sys.argv) == 3 and sys.argv[1] == "--fond":
        asyncio.run(Fond(sys.argv[2]).run())
        return
    parser = argparse.ArgumentParser(description="Jouer à Iraklia en ligne de commande (pour un joueur LLM)")
    parser.add_argument("--profil", default=os.environ.get("IRAKLIA_LLM_PROFIL", "defaut"),
                        help="nom de la place gardée, pour plusieurs joueurs ou parties à la fois "
                             "(défaut : variable IRAKLIA_LLM_PROFIL, sinon « defaut »)")
    sub = parser.add_subparsers(dest="cmd", required=True)
    p = sub.add_parser("rejoindre", help="s'asseoir dans un salon (ou reprendre sa place)")
    p.add_argument("--serveur", default="ws://127.0.0.1:39039")
    p.add_argument("--salon", required=True)
    p.add_argument("--pseudo", required=True)
    p.add_argument("--joueurs", type=int, default=2, help="places du salon, s'il faut le créer (2 à 5)")
    p.add_argument("--nouvelle-place", action="store_true", help="ne pas reprendre la place gardée")
    sub.add_parser("etat", help="l'état de la partie")
    p = sub.add_parser("coups", help="la liste numérotée des coups possibles")
    p.add_argument("--categorie", help="seulement cette catégorie, en entier")
    p.add_argument("--filtre", help="seulement les coups dont la description contient ce texte")
    p = sub.add_parser("jouer", help="jouer le coup N de la dernière liste")
    p.add_argument("n", type=int)
    p = sub.add_parser("attendre", help="attendre son tour (ou la fin de la partie)")
    p.add_argument("--max", type=float, default=ATTENTE_DEFAUT, help="durée maximale de l'attente (s)")
    p = sub.add_parser("annuler", help="annuler son dernier coup du tour de dieu en cours")
    p.add_argument("--tout", action="store_true", help="tout le tour de dieu")
    p = sub.add_parser("historique", help="les derniers événements de la partie")
    p.add_argument("n", type=int, nargs="?", default=40)
    sub.add_parser("carte", help="la géométrie du plateau")
    sub.add_parser("quitter", help="arrêter le processus de fond (la place est gardée)")
    args = parser.parse_args()

    if args.cmd == "rejoindre":
        print(rejoindre(args))
        return
    if args.cmd == "quitter":
        print(demander(args.profil, "quitter", {}, 5) or "Aucun processus de fond ne tournait.")
        return
    if not assurer_fond(args.profil):
        sys.exit("Aucune place gardée : commence par `rejoindre --serveur … --salon … --pseudo …`.")
    params: dict[str, Any] = {}
    delai = 30.0
    if args.cmd == "coups":
        params = {"categorie": args.categorie, "filtre": args.filtre}
    elif args.cmd in ("jouer", "historique"):
        params = {"n": args.n}
    elif args.cmd == "attendre":
        params = {"max": args.max}
        delai = args.max + 15
    elif args.cmd == "annuler":
        params = {"tout": args.tout}
    texte = demander(args.profil, args.cmd, params, delai)
    if texte is None:
        sys.exit("Le processus de fond ne répond pas. Relance la commande.")
    print(texte)


if __name__ == "__main__":
    main()
