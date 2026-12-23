"""Entraîne le réseau de valeur sur les positions de `iraklia-selfplay` et l'exporte pour le C++.

    nn/.venv/Scripts/python nn/train.py nn/data/v1.bin --out bots/weights/value-v1.bin
    nn/.venv/Scripts/python nn/train.py nouvelles.bin --init bots/weights/value-v6.bin --lr 3e-4 --out affine.bin

Le réseau (perceptron : ReLU entre les couches) prédit la part de victoire du joueur dont la
position est vue (sortie : logit ; le C++ applique la sigmoïde). Les derniers 10 % de chaque
fichier servent de validation : ce sont d'autres parties (les positions sont écrites partie par partie).
Format de sortie : voir bots/include/iraklia/bots/value_net.hpp.
"""

from __future__ import annotations

import argparse
import struct
import time
from pathlib import Path

import numpy as np
import torch
from torch import nn


def load(path: Path) -> tuple[int, np.ndarray]:
    with path.open("rb") as f:
        magic, version, width = f.read(4), *struct.unpack("<II", f.read(8))
    if magic != b"IRDS":
        raise SystemExit(f"{path} : ce n'est pas un fichier IRDS")
    data = np.fromfile(path, dtype=np.float32, offset=12)
    return version, data.reshape(-1, width)


def load_net(path: Path) -> tuple[int, list[tuple[np.ndarray, np.ndarray]]]:
    """Lit un réseau exporté (IRVN) : version de l'encodage, puis (poids, biais) de chaque couche."""
    data = path.read_bytes()
    if data[:4] != b"IRVN":
        raise SystemExit(f"{path} : ce n'est pas un réseau IRVN")
    version, count = struct.unpack_from("<II", data, 4)
    offset, layers = 12, []
    for _ in range(count):
        inputs, outputs = struct.unpack_from("<II", data, offset)
        offset += 8
        w = np.frombuffer(data, dtype="<f4", count=inputs * outputs, offset=offset).reshape(outputs, inputs)
        offset += 4 * inputs * outputs
        b = np.frombuffer(data, dtype="<f4", count=outputs, offset=offset)
        offset += 4 * outputs
        layers.append((w.copy(), b.copy()))
    return version, layers


def baseline(target: torch.Tensor, players: torch.Tensor) -> float:
    """Perte d'une prédiction constante : 1 / joueurs (ce qu'on sait sans regarder la position)."""
    p = (1.0 / players).clamp(1e-6, 1 - 1e-6)
    return float(nn.functional.binary_cross_entropy(p, target))


def hand_reference(
    hand: torch.Tensor, players: torch.Tensor, target: torch.Tensor, split: int
) -> tuple[float, torch.Tensor]:
    """Ce que vaut l'évaluation écrite à la main comme prédicteur : une régression logistique
    sur son avantage (une pente et un biais par nombre de joueurs), ajustée sur l'entraînement."""
    index = (players - 2).long()
    slope = torch.zeros(4, device=hand.device, requires_grad=True)
    bias = torch.zeros(4, device=hand.device, requires_grad=True)
    optimizer = torch.optim.LBFGS([slope, bias], max_iter=200)
    loss_fn = nn.BCEWithLogitsLoss()
    scale = hand[:split].abs().mean().clamp(min=1e-6)

    def closure() -> torch.Tensor:
        optimizer.zero_grad()
        loss = loss_fn(slope[index[:split]] * hand[:split] / scale + bias[index[:split]], target[:split])
        loss.backward()
        return loss

    optimizer.step(closure)
    with torch.no_grad():
        logits = slope[index] * hand / scale + bias[index]
        return float(loss_fn(logits[split:], target[split:])), logits.detach()


def main() -> None:
    parser = argparse.ArgumentParser()
    parser.add_argument("data", type=Path, nargs="+")
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--hidden", type=int, nargs="+", default=[256, 128])
    parser.add_argument("--epochs", type=int, default=12)
    parser.add_argument("--batch", type=int, default=4096)
    parser.add_argument("--lr", type=float, default=1e-3)
    parser.add_argument("--weight-decay", type=float, default=1e-4)
    parser.add_argument("--dropout", type=float, default=0.2)
    parser.add_argument("--seed", type=int, default=1)
    parser.add_argument("--soon", type=float, default=0.5,
                        help="poids de la cible à court terme (début du cycle suivant, professeur) dans la perte")
    parser.add_argument("--init", type=Path, default=None,
                        help="réseau IRVN de départ (affinage) : ses tailles remplacent --hidden")
    args = parser.parse_args()
    start_layers = None
    if args.init is not None:
        init_version, start_layers = load_net(args.init)
        args.hidden = [w.shape[0] for w, _ in start_layers[:-1]]

    torch.manual_seed(args.seed)
    device = "cuda" if torch.cuda.is_available() else "cpu"
    versions, parts, file_versions = set(), [], []
    for path in args.data:
        version, rows = load(path)
        versions.add(version)
        file_versions.append(version)
        parts.append(rows)
    # Chaque version prolonge la précédente (3 = 2 + entrées de menace). Encodage version 2 = version 1 suivie de valeurs en plus (bots/include/iraklia/bots/features.hpp) : des
    # positions de version 1 se complètent par des zéros, et un réseau de départ plus étroit s'élargit de même
    # (colonnes nulles : il calcule d'abord exactement comme avant).
    if not versions <= {1, 2, 3}:
        raise SystemExit(f"encodages inconnus : {versions}")
    # Colonnes de fin : cible finale, joueurs, avantage à la main ; en version 2, en plus, la cible à court terme
    # (part de victoire estimée au début du cycle suivant, ou valeur du professeur ; NaN si absente). Une position
    # du professeur n'a pas de cible finale (NaN).
    tails = [3 if v == 1 else 4 for v in file_versions]
    count = max(part.shape[1] - tail for part, tail in zip(parts, tails))
    parts = [np.concatenate([part[:, :-tail], np.zeros((len(part), count - (part.shape[1] - tail)), np.float32),
                             part[:, -tail:], np.full((len(part), 4 - tail), np.nan, np.float32)], axis=1)
             for part, tail in zip(parts, tails)]
    version = max(versions)
    if start_layers is not None and init_version > version:
        raise SystemExit(f"{args.init} : encodage {init_version}, données {versions}")
    # la validation prend la fin de chaque fichier (pas seulement celle du dernier) : tous les nombres
    # de joueurs et toutes les sources y sont représentés
    cuts = [int(len(part) * 0.9) for part in parts]
    rows = np.concatenate([part[:cut] for part, cut in zip(parts, cuts)] + [part[cut:] for part, cut in zip(parts, cuts)])
    features = rows[:, :-4]
    split = sum(cuts)
    # Demi-précision sur la carte : les valeurs sont des petits entiers ou des fractions simples, et le jeu de
    # données entier tient deux fois mieux dans la mémoire du GPU ; chaque lot repasse en float32.
    x = torch.from_numpy(features).to(device, dtype=torch.float16)
    y = torch.from_numpy(rows[:, -4].copy()).to(device)
    n = torch.from_numpy(rows[:, -3].copy()).to(device)
    hand = torch.from_numpy(rows[:, -2].copy()).to(device)
    soon = torch.from_numpy(rows[:, -1].copy()).to(device)
    has_y, has_soon = ~torch.isnan(y), ~torch.isnan(soon)
    y, soon = torch.nan_to_num(y), torch.nan_to_num(soon).clamp(0, 1)
    print(f"cible finale : {int(has_y.sum())} positions ; cible à court terme : {int(has_soon.sum())} "
          f"(dont {int((has_soon & ~has_y).sum())} du professeur)")
    # La validation et les références ne portent que sur les positions qui ont une cible finale.
    valid = torch.arange(split, len(rows), device=device)[has_y[split:]]
    train_y = torch.arange(split, device=device)[has_y[:split]]

    def loss_of(logits: torch.Tensor, index: torch.Tensor) -> torch.Tensor:
        """Entropie croisée sur la cible finale, plus `--soon` fois celle sur la cible à court terme."""
        raw = nn.functional.binary_cross_entropy_with_logits
        a, b = has_y[index].float(), has_soon[index].float()
        final = (raw(logits, y[index], reduction="none") * a).sum() / a.sum().clamp(min=1)
        short = (raw(logits, soon[index], reduction="none") * b).sum() / b.sum().clamp(min=1)
        return final + args.soon * short
    print(f"{len(rows)} positions, {features.shape[1]} valeurs, appareil : {device}")

    dims = [features.shape[1], *args.hidden, 1]
    layers: list[nn.Module] = []
    for i in range(len(dims) - 1):
        layers.append(nn.Linear(dims[i], dims[i + 1]))
        if i < len(dims) - 2:
            layers.append(nn.ReLU())
            if args.dropout > 0:
                layers.append(nn.Dropout(args.dropout))
    model = nn.Sequential(*layers).to(device)
    if start_layers is not None:
        with torch.no_grad():
            for layer, (w, b) in zip([m for m in model if isinstance(m, nn.Linear)], start_layers):
                if w.shape[0] == layer.weight.shape[0] and w.shape[1] < layer.weight.shape[1] and layer is model[0]:
                    w = np.concatenate([w, np.zeros((w.shape[0], layer.weight.shape[1] - w.shape[1]), np.float32)], axis=1)
                if tuple(layer.weight.shape) != w.shape:
                    raise SystemExit(f"{args.init} : couche {w.shape}, attendu {tuple(layer.weight.shape)}")
                layer.weight.copy_(torch.from_numpy(w))
                layer.bias.copy_(torch.from_numpy(b))
    optimizer = torch.optim.AdamW(model.parameters(), lr=args.lr, weight_decay=args.weight_decay)
    schedule = torch.optim.lr_scheduler.CosineAnnealingLR(optimizer, T_max=args.epochs)
    loss_fn = nn.BCEWithLogitsLoss()

    print(f"perte d'une prédiction constante (1/joueurs) : entraînement {baseline(y[train_y], n[train_y]):.4f}, "
          f"validation {baseline(y[valid], n[valid]):.4f}")
    keep = torch.cat([train_y, valid])  # l'évaluation à la main : seulement là où la cible finale existe
    reference, kept_logits = hand_reference(hand[keep], n[keep], y[keep], len(train_y))
    hand_logits = torch.zeros(len(rows), device=device)
    hand_logits[keep] = kept_logits
    print(f"perte de l'évaluation écrite à la main (avantage, régression logistique par nombre de joueurs) : "
          f"validation {reference:.4f}")
    start = time.time()
    best_loss, best_state = float("inf"), {k: v.clone() for k, v in model.state_dict().items()}
    if start_layers is not None:  # le réseau de départ est la référence : l'affinage ne le dégrade pas
        model.eval()
        with torch.no_grad():
            best_loss = float(loss_fn(model(x[valid].float()).squeeze(1), y[valid]))
        print(f"réseau de départ : validation {best_loss:.4f}")
    for epoch in range(1, args.epochs + 1):
        model.train()
        order = torch.randperm(split, device=device)
        total = 0.0
        for i in range(0, split, args.batch):
            batch = order[i : i + args.batch]
            loss = loss_of(model(x[batch].float()).squeeze(1), batch)
            optimizer.zero_grad()
            loss.backward()
            optimizer.step()
            total += float(loss.detach()) * len(batch)
        schedule.step()
        model.eval()
        with torch.no_grad():
            valid_loss = float(loss_fn(model(x[valid].float()).squeeze(1), y[valid]))
        mark = ""
        if valid_loss < best_loss:  # arrêt précoce : on garde la meilleure époque en validation
            best_loss, best_state, mark = valid_loss, {k: v.clone() for k, v in model.state_dict().items()}, " *"
        print(f"époque {epoch:2d} : entraînement {total / split:.4f}, validation {valid_loss:.4f}{mark}  ({time.time() - start:.0f} s)")
    model.load_state_dict(best_state)
    print(f"meilleure validation : {best_loss:.4f}")
    model.eval()
    with torch.no_grad():
        logits = model(x[valid].float()).squeeze(1)
        print("validation par nombre de joueurs (réseau / évaluation à la main / constante) :")
        for players in (2, 3, 4, 5):
            mask = n[valid] == players
            if int(mask.sum()) == 0:
                continue
            net_loss = float(loss_fn(logits[mask], y[valid][mask]))
            hand_loss = float(loss_fn(hand_logits[valid][mask], y[valid][mask]))
            print(f"  {players} joueurs : {net_loss:.4f} / {hand_loss:.4f} / {baseline(y[valid][mask], n[valid][mask]):.4f}"
                  f"  ({int(mask.sum())} positions)")

    linears = [m for m in model if isinstance(m, nn.Linear)]
    args.out.parent.mkdir(parents=True, exist_ok=True)
    with args.out.open("wb") as f:
        f.write(b"IRVN")
        f.write(struct.pack("<II", version, len(linears)))
        for layer in linears:
            w = layer.weight.detach().cpu().numpy().astype("<f4")
            b = layer.bias.detach().cpu().numpy().astype("<f4")
            f.write(struct.pack("<II", w.shape[1], w.shape[0]))
            f.write(w.tobytes())
            f.write(b.tobytes())
    print(f"réseau écrit dans {args.out} ({args.out.stat().st_size // 1024} Kio)")


if __name__ == "__main__":
    main()
