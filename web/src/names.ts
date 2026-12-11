// Noms français affichés. Les règles font foi dans docs/rules.md ; ce ne sont que des libellés.

export const GODS = ["zeus", "athena", "poseidon", "ares", "apollo"] as const;

const GOD_NAMES: Record<string, string> = {
  zeus: "Zeus",
  athena: "Athéna",
  poseidon: "Poséidon",
  ares: "Arès",
  apollo: "Apollon",
};

const GOD_COLORS: Record<string, string> = {
  zeus: "#9664d7",
  athena: "#e1e4f0",
  poseidon: "#3ca5cd",
  ares: "#da6234",
  apollo: "#f0d040",
};

const CREATURE_NAMES: Record<string, string> = {
  siren: "Sirène",
  pegasus: "Pégase",
  giant: "Géant",
  chimera: "Chimère",
  cyclops: "Cyclope",
  sphinx: "Sphinx",
  sylph: "Zéphyr",
  minotaur: "Minotaure",
  griffin: "Griffon",
  medusa: "Méduse",
  chiron: "Chiron",
  harpy: "Harpie",
  polyphemus: "Polyphème",
  fates: "Les Grées",
  satyr: "Pan",
  dryad: "Dryade",
  kraken: "Kraken",
};

const CREATURE_EFFECTS: Record<string, string> = {
  siren: "Retire une flotte isolée adverse et la remplace par une des nôtres.",
  pegasus: "Déplace des troupes d'une île à une autre, sans chaîne de flottes.",
  giant: "Détruit un bâtiment (pas une Métropole).",
  chimera: "Prend une carte de la défausse et applique son effet, puis remélange.",
  cyclops: "Remplace un de nos bâtiments par un autre type.",
  sphinx: "Revend flottes, troupes, Prêtres, Philosophes à 2 PO l'unité.",
  sylph: "Déplace nos flottes de 10 cases au total, sans Poséidon.",
  minotaur: "Compte comme 2 troupes pour défendre l'île et ne bat jamais en retraite.",
  griffin: "Vole la moitié des PO d'un joueur, qui montre sa fortune.",
  medusa: "Les troupes de l'île ne peuvent pas être déplacées.",
  chiron: "Protège l'île contre Pégase, Géant et Harpie.",
  harpy: "Retire une troupe du plateau (rendue à son propriétaire).",
  polyphemus: "Repousse les flottes adjacentes à l'île ; aucune flotte ne peut y accoster.",
  fates: "Touche de nouveau ses revenus.",
  satyr: "Vole un Philosophe au joueur de son choix.",
  dryad: "Vole un Prêtre au joueur de son choix.",
  kraken: "Détruit les flottes d'une case de mer (+1 case par PO de plus) et l'interdit.",
};

const BUILDING_NAMES: Record<string, string> = {
  port: "Port",
  fortress: "Forteresse",
  temple: "Temple",
  university: "Université",
  metropolis: "Métropole",
};

const PHASE_NAMES: Record<string, string> = {
  offerings: "Offrandes",
  actions: "Actions",
  finished: "Partie terminée",
};

export const godName = (id: string): string => GOD_NAMES[id] ?? id;
export const godColor = (id: string): string => GOD_COLORS[id] ?? "#888";
export const creatureName = (id: string): string => CREATURE_NAMES[id] ?? id;
export const creatureEffect = (id: string): string => CREATURE_EFFECTS[id] ?? "";
export const buildingName = (id: string): string => BUILDING_NAMES[id] ?? id;
export const buildingLetter = (id: string): string => (BUILDING_NAMES[id] ? id[0]!.toUpperCase() : "?");
export const phaseName = (id: string): string => PHASE_NAMES[id] ?? id;
/** Prix des cases de la piste des créatures, avant réductions (affichage seulement). */
export const TRACK_PRICES = [4, 3, 2] as const;
