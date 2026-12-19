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
    parser.add_argument("--init", type=Path, default=None,
                        help="réseau IRVN de départ (affinage) : ses tailles remplacent --hidden")
    args = parser.parse_args()
    start_layers = None
    if args.init is not None:
        init_version, start_layers = load_net(args.init)
        args.hidden = [w.shape[0] for w, _ in start_layers[:-1]]

    torch.manual_seed(args.seed)
    device = "cuda" if torch.cuda.is_available() else "cpu"
    versions, parts = set(), []
    for path in args.data:
        version, rows = load(path)
        versions.add(version)
        parts.append(rows)
    if len(versions) != 1:
        raise SystemExit(f"encodages différents : {versions}")
    if start_layers is not None and init_version not in versions:
        raise SystemExit(f"{args.init} : encodage {init_version}, données {versions}")
    # la validation prend la fin de chaque fichier (pas seulement celle du dernier) : tous les nombres
    # de joueurs et toutes les sources y sont représentés
    cuts = [int(len(part) * 0.9) for part in parts]
    rows = np.concatenate([part[:cut] for part, cut in zip(parts, cuts)] + [part[cut:] for part, cut in zip(parts, cuts)])
    features = rows[:, :-3]
    split = sum(cuts)
    # Demi-précision sur la carte : les valeurs sont des petits entiers ou des fractions simples, et le jeu de
    # données entier tient deux fois mieux dans la mémoire du GPU ; chaque lot repasse en float32.
    x = torch.from_numpy(features).to(device, dtype=torch.float16)
    y = torch.from_numpy(rows[:, -3].copy()).to(device)
    n = torch.from_numpy(rows[:, -2].copy()).to(device)
    hand = torch.from_numpy(rows[:, -1].copy()).to(device)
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
                if tuple(layer.weight.shape) != w.shape:
                    raise SystemExit(f"{args.init} : couche {w.shape}, attendu {tuple(layer.weight.shape)}")
                layer.weight.copy_(torch.from_numpy(w))
                layer.bias.copy_(torch.from_numpy(b))
    optimizer = torch.optim.AdamW(model.parameters(), lr=args.lr, weight_decay=args.weight_decay)
    schedule = torch.optim.lr_scheduler.CosineAnnealingLR(optimizer, T_max=args.epochs)
    loss_fn = nn.BCEWithLogitsLoss()

    print(f"perte d'une prédiction constante (1/joueurs) : entraînement {baseline(y[:split], n[:split]):.4f}, "
          f"validation {baseline(y[split:], n[split:]):.4f}")
    reference, hand_logits = hand_reference(hand, n, y, split)
    print(f"perte de l'évaluation écrite à la main (avantage, régression logistique par nombre de joueurs) : "
          f"validation {reference:.4f}")
    start = time.time()
    best_loss, best_state = float("inf"), {k: v.clone() for k, v in model.state_dict().items()}
    if start_layers is not None:  # le réseau de départ est la référence : l'affinage ne le dégrade pas
        model.eval()
        with torch.no_grad():
            best_loss = float(loss_fn(model(x[split:].float()).squeeze(1), y[split:]))
        print(f"réseau de départ : validation {best_loss:.4f}")
    for epoch in range(1, args.epochs + 1):
        model.train()
        order = torch.randperm(split, device=device)
        total = 0.0
        for i in range(0, split, args.batch):
            batch = order[i : i + args.batch]
            loss = loss_fn(model(x[batch].float()).squeeze(1), y[batch])
            optimizer.zero_grad()
            loss.backward()
            optimizer.step()
            total += float(loss.detach()) * len(batch)
        schedule.step()
        model.eval()
        with torch.no_grad():
            logits = model(x[split:].float()).squeeze(1)
            valid = float(loss_fn(logits, y[split:]))
        mark = ""
        if valid < best_loss:  # arrêt précoce : on garde la meilleure époque en validation
            best_loss, best_state, mark = valid, {k: v.clone() for k, v in model.state_dict().items()}, " *"
        print(f"époque {epoch:2d} : entraînement {total / split:.4f}, validation {valid:.4f}{mark}  ({time.time() - start:.0f} s)")
    model.load_state_dict(best_state)
    print(f"meilleure validation : {best_loss:.4f}")
    model.eval()
    with torch.no_grad():
        logits = model(x[split:].float()).squeeze(1)
        print("validation par nombre de joueurs (réseau / évaluation à la main / constante) :")
        for players in (2, 3, 4, 5):
            mask = n[split:] == players
            if int(mask.sum()) == 0:
                continue
            net_loss = float(loss_fn(logits[mask], y[split:][mask]))
            hand_loss = float(loss_fn(hand_logits[split:][mask], y[split:][mask]))
            print(f"  {players} joueurs : {net_loss:.4f} / {hand_loss:.4f} / {baseline(y[split:][mask], n[split:][mask]):.4f}"
                  f"  ({int(mask.sum())} positions)")

    linears = [m for m in model if isinstance(m, nn.Linear)]
    args.out.parent.mkdir(parents=True, exist_ok=True)
    with args.out.open("wb") as f:
        f.write(b"IRVN")
        f.write(struct.pack("<II", versions.pop(), len(linears)))
        for layer in linears:
            w = layer.weight.detach().cpu().numpy().astype("<f4")
            b = layer.bias.detach().cpu().numpy().astype("<f4")
            f.write(struct.pack("<II", w.shape[1], w.shape[0]))
            f.write(w.tobytes())
            f.write(b.tobytes())
    print(f"réseau écrit dans {args.out} ({args.out.stat().st_size // 1024} Kio)")


if __name__ == "__main__":
    main()
