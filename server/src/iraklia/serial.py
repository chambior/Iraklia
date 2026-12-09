"""Sérialisation du moteur vers des données MessagePack, et décodage (validé) des actions.

Format : un dataclass devient une map `{"_": NomDeClasse, champs...}`, une case `Hex` une liste
`[x, y]`, une énumération sa valeur, un tuple une liste. Un dictionnaire dont les clés sont des
entiers ou des cases devient une liste de paires `[clé, valeur]` (les clés de map doivent rester des
chaînes pour tous les langages). Voir docs/protocol.md.
"""

from __future__ import annotations

import dataclasses
import types
import typing
from enum import Enum
from typing import Any, get_args, get_origin, get_type_hints

from . import combat, creatures, engine, figurines, movement, moves
from .hexgrid import Hex
from .state import GameState

ACTION_CLASSES: dict[str, type] = {
    cls.__name__: cls
    for cls in (
        engine.PlaceBid,
        engine.EndTurn,
        moves.RecruitFleets,
        moves.RecruitTroops,
        moves.RecruitPriests,
        moves.RecruitPhilosophers,
        moves.Build,
        movement.MoveFleets,
        movement.MoveTroops,
        movement.FleetStep,
        combat.Retreat,
        combat.Stand,
        creatures.BuyCreature,
        creatures.ReplaceCreature,
        creatures.SirenEffect,
        creatures.PegasusEffect,
        creatures.GiantEffect,
        creatures.CyclopsEffect,
        creatures.SphinxEffect,
        creatures.HarpyEffect,
        creatures.GriffinEffect,
        creatures.FatesEffect,
        creatures.SatyrEffect,
        creatures.DryadEffect,
        creatures.SylphEffect,
        creatures.ChimeraEffect,
        figurines.FigurineEffect,
        figurines.PolyphemusEffect,
        figurines.KrakenEffect,
    )
}


class DecodeError(ValueError):
    """Données qui ne correspondent pas à l'action attendue."""


# --- encodage -------------------------------------------------------------------------------


def to_data(obj: Any) -> Any:
    """Convertit un objet du moteur en données MessagePack (voir l'en-tête du module)."""
    if dataclasses.is_dataclass(obj) and not isinstance(obj, type):
        data = {"_": type(obj).__name__}
        for f in dataclasses.fields(obj):
            data[f.name] = to_data(getattr(obj, f.name))
        return data
    if isinstance(obj, Enum):
        return obj.value
    if isinstance(obj, Hex):
        return [obj.x, obj.y]
    if isinstance(obj, tuple | list | set | frozenset):
        return [to_data(v) for v in obj]
    if isinstance(obj, dict):
        if all(isinstance(k, str | Enum) and isinstance(getattr(k, "value", k), str) for k in obj):
            return {str(getattr(k, "value", k)): to_data(v) for k, v in obj.items()}
        return [[to_data(k), to_data(v)] for k, v in obj.items()]
    return obj


def state_view(state: GameState, player: int | None) -> dict[str, Any]:
    """État vu par `player` (None = spectateur) : ni pioche, ni dieux cachés, PO des autres masqués.

    La carte n'est pas incluse : le client la demande avec `get_board`."""
    data: dict[str, Any] = {}
    for f in dataclasses.fields(state):
        if f.name == "board":
            continue
        data[f.name] = to_data(getattr(state, f.name))
    data["creature_draw"] = len(state.creature_draw)
    data["gods_hidden"] = len(state.gods_hidden)
    for entry in data["players"]:
        if entry["id"] != player:
            entry["gold"] = None
    return data


# --- décodage -------------------------------------------------------------------------------


def from_data(data: Any) -> Any:
    """Décode une action ou un de ses paramètres (map `{"_": ...}`)."""
    return _build(Any, data)


def _build(tp: Any, value: Any) -> Any:
    if tp is Any:
        return _build_dataclass(None, value)
    origin = get_origin(tp)
    if origin in (typing.Union, types.UnionType):
        args = get_args(tp)
        if value is None:
            if type(None) in args:
                return None
            raise DecodeError("valeur absente")
        options = [a for a in args if a is not type(None)]
        if all(dataclasses.is_dataclass(a) for a in options):
            return _build_dataclass(options, value)
        last: DecodeError | None = None
        for option in options:
            try:
                return _build(option, value)
            except DecodeError as exc:
                last = exc
        raise last or DecodeError("valeur invalide")
    if origin is tuple:
        args = get_args(tp)
        if not isinstance(value, list):
            raise DecodeError("liste attendue")
        if len(args) == 2 and args[1] is Ellipsis:
            return tuple(_build(args[0], v) for v in value)
        if len(args) != len(value):
            raise DecodeError(f"{len(args)} éléments attendus")
        return tuple(_build(a, v) for a, v in zip(args, value, strict=True))
    if tp is bool:
        if isinstance(value, bool):
            return value
        raise DecodeError("booléen attendu")
    if tp is int:
        if isinstance(value, int) and not isinstance(value, bool):
            return value
        raise DecodeError("entier attendu")
    if tp is str:
        if isinstance(value, str):
            return value
        raise DecodeError("chaîne attendue")
    if tp is Hex:
        if (
            isinstance(value, list)
            and len(value) == 2
            and all(isinstance(v, int) and not isinstance(v, bool) for v in value)
        ):
            return Hex(value[0], value[1])
        raise DecodeError("case [x, y] attendue")
    if isinstance(tp, type) and issubclass(tp, Enum):
        try:
            return tp(value)
        except ValueError as exc:
            raise DecodeError(f"{value!r} n'est pas un {tp.__name__}") from exc
    if isinstance(tp, type) and dataclasses.is_dataclass(tp):
        return _build_dataclass([tp], value)
    raise DecodeError(f"type non géré : {tp}")


def _build_dataclass(options: list[Any] | None, value: Any) -> Any:
    if not isinstance(value, dict) or not isinstance(value.get("_"), str):
        raise DecodeError("map {'_': nom, ...} attendue")
    name = value["_"]
    cls = ACTION_CLASSES.get(name)
    if cls is None or (options is not None and cls not in options):
        raise DecodeError(f"type inattendu : {name!r}")
    hints = get_type_hints(cls)
    known = {f.name: f for f in dataclasses.fields(cls)}
    extra = set(value) - set(known) - {"_"}
    if extra:
        raise DecodeError(f"champs inconnus pour {name} : {sorted(extra)}")
    kwargs: dict[str, Any] = {}
    for fname, f in known.items():
        if fname in value:
            try:
                kwargs[fname] = _build(hints[fname], value[fname])
            except DecodeError as exc:
                raise DecodeError(f"{name}.{fname} : {exc}") from exc
        elif f.default is dataclasses.MISSING and f.default_factory is dataclasses.MISSING:
            raise DecodeError(f"{name}.{fname} manquant")
    return cls(**kwargs)


def decode_action(data: Any) -> engine.Action:
    action = from_data(data)
    if type(action).__name__ not in {c.__name__ for c in typing.get_args(engine.Action)}:
        raise DecodeError(f"{type(action).__name__} n'est pas une action")
    return typing.cast(engine.Action, action)
