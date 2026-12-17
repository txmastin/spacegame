#include "credits.h"

static int balance = 0;

void credits_init(int starting_amount) {
    balance = starting_amount;
}

int credits_get(void) {
    return balance;
}

void credits_add(int amount) {
    if (amount > 0) balance += amount;
}

int credits_spend(int amount) {
    if (amount < 0 || amount > balance) return 0;
    balance -= amount;
    return 1;
}
