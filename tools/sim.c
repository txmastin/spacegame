/* Runs the world with no window: generates it, steps it through many days and
   prints what happened. For tuning rumors and artifacts.

     ./sim [days] [seed] [-v]

   -v prints every rumor as it starts. */

#include "../src/world.h"
#include "../src/station_map.h"
#include "../src/people.h"
#include "../src/clock.h"
#include "../src/daily.h"
#include "../src/rumor.h"
#include "../src/artifact.h"
#include "../src/network.h"
#include "../src/influence.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int main(int argc, char** argv) {
    int days = argc > 1 ? atoi(argv[1]) : 365;
    unsigned seed = argc > 2 ? (unsigned)strtoul(argv[2], NULL, 0) : 12345u;
    int verbose = argc > 3 && strcmp(argv[3], "-v") == 0;

    station_map_init();
    people_generate();
    clock_start();
    daily_start(seed);

    // Each rumor is judged when its slot is reused or the run ends, by kind.
    long started[4] = { 0 }, stayed_home[4] = { 0 }, over_half[4] = { 0 }, reach_sum[4] = { 0 };
    int nodes = network_node_count();
    Rumor last[RUMOR_MAX];
    memcpy(last, world.rumors, sizeof(last));

    long moves = 0;
    Holder before[ARTIFACT_COUNT];
    for (int a = 0; a < ARTIFACT_COUNT; a++) before[a] = artifact_state(a)->holder;

#define JUDGE(r) do {                                              \
        int k_ = (r).kind, reach_ = rumor_reach(&(r));             \
        started[k_]++; reach_sum[k_] += reach_;                    \
        if (reach_ == 1) stayed_home[k_]++;                        \
        if (reach_ * 2 > nodes) over_half[k_]++;                   \
    } while (0)

    for (int day = 0; day < days; day++) {
        daily_run_one();
        for (int i = 0; i < RUMOR_MAX; i++) {
            const Rumor* r = rumor_get(i);
            int is_new = r->live && (!last[i].live || last[i].day != r->day ||
                                     strcmp(last[i].text, r->text) != 0);
            if (is_new) {
                if (last[i].live) JUDGE(last[i]);
                if (verbose)
                    printf("day %3d  %-26s %s\n", r->day, network_node_name(r->origin), r->text);
            }
            last[i] = *r;
        }
        for (int a = 0; a < ARTIFACT_COUNT; a++) {
            const Holder* h = &artifact_state(a)->holder;
            if (h->kind != before[a].kind || h->id != before[a].id || h->station != before[a].station)
                moves++;
            before[a] = *h;
        }
    }
    for (int i = 0; i < RUMOR_MAX; i++) if (last[i].live) JUDGE(last[i]);

    static const char* const KIND[] = { "everyday", "artifact", "faction", "you" };
    printf("\n%d days, %d nodes, seed %u\n\n", days, nodes, seed);
    printf("%-10s %8s %14s %16s %10s\n", "rumors", "started", "never left", "over half map", "avg reach");
    for (int k = 0; k < 4; k++) {
        if (!started[k]) continue;
        printf("%-10s %8ld %13.0f%% %15.0f%% %10.1f\n", KIND[k], started[k],
               100.0 * stayed_home[k] / started[k], 100.0 * over_half[k] / started[k],
               (double)reach_sum[k] / started[k]);
    }

    int by_kind[HOLD_PLAYER + 1] = { 0 };
    for (int a = 0; a < ARTIFACT_COUNT; a++) by_kind[artifact_state(a)->holder.kind]++;
    printf("\nartifact moves: %ld (%.2f a day)\n", moves, (double)moves / days);
    printf("held by  people %d  shops %d  fences %d  pirates %d\n",
           by_kind[HOLD_PERSON], by_kind[HOLD_SHOP], by_kind[HOLD_FENCE], by_kind[HOLD_PIRATES]);

    int per_district[GEO_DISTRICT_COUNT] = { 0 };
    for (int a = 0; a < ARTIFACT_COUNT; a++) {
        int d = artifact_holder_district(&artifact_state(a)->holder);
        if (d >= 0) per_district[d]++;
    }
    printf("by district:");
    for (int d = 0; d < GEO_DISTRICT_COUNT; d++) printf("  %s %d", geo_district(d)->name, per_district[d]);

    int most = 0;
    for (int a = 1; a < ARTIFACT_COUNT; a++)
        if (artifact_state(a)->owners > artifact_state(most)->owners) most = a;
    printf("\nmost traveled: %s, %d owners\n", artifact_def(most)->name, artifact_state(most)->owners);

    printf("\ninfluence:");
    for (int f = 0; f < FACTION_COUNT; f++) printf("  %s %d", faction_name((Faction)f), influence_get((Faction)f));
    printf("\n");
    return 0;
}
