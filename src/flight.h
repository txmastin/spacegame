#ifndef FLIGHT_H
#define FLIGHT_H

/* How the ship flies, in 3D: the flight computer's doing (ship.h) -- on,
   Assisted; off or not fitted, Newtonian -- switched from the pause menu or
   the fitting screen.
   ASSISTED   the computer flies the momentum with the thrust it has, up
              to a top speed it takes a while to reach; it brakes for you
              (slowly) when you let go, and trims away drift so the ship
              swings round onto where the nose points.
              A throttle lever asks it for a speed. The nose stops turning
              when you let go.
   NEWTONIAN  thrust adds to a velocity that keeps going until something
              opposes it, and a turn keeps going until you countersteer. */
typedef enum {
    FLIGHT_ASSISTED,
    FLIGHT_NEWTONIAN,
    FLIGHT_MODEL_COUNT
} FlightModel;

FlightModel flight_model(void);
void        flight_set_model(FlightModel model);
void        flight_next_model(void);
const char* flight_model_name(void);   // the computer: "On", "Off" or "None fitted"

int flight_is_newtonian(void);

#endif // FLIGHT_H
