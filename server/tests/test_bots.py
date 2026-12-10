"""Des robots jouent contre le vrai serveur WebSocket : la partie doit avancer."""

import asyncio
import random

import pytest

from iraklia import server
from iraklia.bot import Bot


@pytest.mark.parametrize("count", [2, 3, 4, 5])
async def test_bots_play_several_cycles_on_every_map(count: int) -> None:
    hub_server = await server.start("127.0.0.1", 0)
    port = hub_server.sockets[0].getsockname()[1]
    url = f"ws://127.0.0.1:{port}"
    bots = [Bot(f"b{i}", random.Random(i)) for i in range(count)]
    tasks = [asyncio.create_task(b.run(url, "test", count)) for b in bots]
    try:
        for _ in range(100):  # jusqu'à 10 s
            await asyncio.sleep(0.1)
            cycles = [b.view["cycle"] for b in bots if b.view]
            if len(cycles) == count and min(cycles) >= 5:
                break
        assert {b.seat for b in bots} == set(range(1, count + 1))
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
