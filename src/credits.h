#ifndef CREDITS_H
#define CREDITS_H

// The player's wallet. Missions pay into it, the hangar spends out of it.

void credits_init(int starting_amount);
int  credits_get(void);
void credits_add(int amount);

// Deducts `amount` if it is affordable. Returns 1 on success, 0 if too poor.
int  credits_spend(int amount);

#endif // CREDITS_H
