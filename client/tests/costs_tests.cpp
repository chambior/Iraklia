// Prix de recrutement : mêmes tables que le serveur (vérifiées aussi côté Python, test_client_mirrors).
#include "costs.hpp"

#include <cstdio>
#include <cstdlib>

using namespace iraklia;

#define CHECK(c) do { if (!(c)) { std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); std::exit(1); } } while (0)

int main() {
    // La n-ième unité du tour coûte prices[n] : 1re gratuite pour les flottes (prix 0), puis 1, 2.
    CHECK(recruit_cost(kFleetPrices, 0, 1) == 0);
    CHECK(recruit_cost(kFleetPrices, 0, 2) == 1);
    CHECK(recruit_cost(kFleetPrices, 0, 3) == 3);
    CHECK(recruit_cost(kFleetPrices, 0, 4) == 6);
    CHECK(recruit_cost(kFleetPrices, 2, 1) == 2);
    CHECK(recruit_cost(kFleetPrices, 1, 3) == 6);
    CHECK(recruit_cost(kTroopPrices, 0, 4) == 9);
    CHECK(recruit_cost(kTroopPrices, 3, 1) == 4);
    CHECK(recruit_cost(kPriestPrices, 0, 2) == 4);
    CHECK(recruit_cost(kPhilosopherPrices, 1, 1) == 4);

    // Au-delà de ce que le tour permet, ou paramètres absurdes : pas de prix.
    CHECK(!recruit_cost(kFleetPrices, 0, 5));
    CHECK(!recruit_cost(kFleetPrices, 4, 1));
    CHECK(!recruit_cost(kPriestPrices, 1, 2));
    CHECK(!recruit_cost(kFleetPrices, -1, 1));
    CHECK(!recruit_cost(kFleetPrices, 0, 0));
    CHECK(!recruit_cost(kFleetPrices, 0, -3));
    CHECK(kBuildCost == 2);
    std::puts("ok");
}
