#include "credits.h"
#include "world.h"

void credits_init(int starting_amount) {
    world.player.credits = starting_amount;
}

int credits_get(void) {
    return world.player.credits;
}

void credits_add(int amount) {
    if (amount > 0) world.player.credits += amount;
}

/* A loan: the money spent whether you have it or not. Below zero, you owe,
   and whatever you earn goes to paying it off first (credits_add, as ever). */
void credits_borrow(int amount) {
    if (amount > 0) world.player.credits -= amount;
}

int credits_spend(int amount) {
    if (amount < 0 || amount > world.player.credits) return 0;
    world.player.credits -= amount;
    return 1;
}
