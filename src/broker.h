#ifndef BROKER_H
#define BROKER_H

/* The Commodity Broker in Halcyon: lots of goods bought and sold on paper,
   the broker holding them for you. Each price wanders a little every day
   (a random walk, drawn back gently toward its usual level), so what you
   hold gains or loses against what you paid. Saved with the world. */

#define BROKER_GOODS 8

typedef struct {
    float price[BROKER_GOODS];      // today's, per lot
    float yesterday[BROKER_GOODS];
    int   held[BROKER_GOODS];       // lots you own
    int   paid[BROKER_GOODS];       // what those lots cost you, in all
    unsigned rng;
    int   day;                      // the last day prices moved
} BrokerRecord;

void broker_init(unsigned seed);
void broker_daily(int today);       // the day's move (once a day)

const char* broker_name(int good);
int broker_price(int good);         // whole credits, today
int broker_change(int good);        // since yesterday
int broker_held(int good);
int broker_paid(int good);
int broker_gain(int good);          // what it would fetch now, less what you paid: + profit, - loss

int broker_buy(int good);           // one lot; 0 if you can't afford it
int broker_sell(int good);          // one lot; 0 if you hold none. Returns the credits had

#endif
