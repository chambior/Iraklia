"""Cinq robots jouent contre le vrai serveur WebSocket : la partie doit avancer."""

import asyncio
import random

from iraklia import server
from iraklia.bot import Bot


async def test_five_bots_play_several_cycles() -> None:
    hub_server = await server.start("127.0.0.1", 0)
    port = hub_server.sockets[0].getsockname()[1]
    url = f"ws://127.0.0.1:{port}"
    bots = [Bot(f"b{i}", random.Random(i)) for i in range(5)]
    tasks = [asyncio.create_task(b.run(url, "test")) for b in bots]
    try:
        for _ in range(100):  # jusqu'à 10 s
            await asyncio.sleep(0.1)
            cycles = [b.view["cycle"] for b in bots if b.view]
            if len(cycles) == 5 and min(cycles) >= 5:
                break
        assert {b.seat for b in bots} == {1, 2, 3, 4, 5}
        assert all(b.view is not None and b.view["cycle"] >= 5 for b in bots)
        # une vue ne contient que l'or du joueur lui-même
        for b in bots:
            assert b.view is not None
            golds = {p["id"]: p["gold"] for p in b.view["players"]}
            assert golds[b.seat] is not None
            assert all(g is None for pid, g in golds.items() if pid != b.seat)
    finally:
        for t in tasks:
            t.cancel()
        await asyncio.gather(*tasks, return_exceptions=True)
        hub_server.close()
        await hub_server.wait_closed()
