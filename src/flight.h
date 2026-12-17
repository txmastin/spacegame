#ifndef FLIGHT_H
#define FLIGHT_H

/* How the ship flies. All three are live code, switched from the pause menu.

   SIMPLE     the stick is a target velocity the ship eases into and out of:
              light momentum, damped, forgiving.
   HYBRID     the original model: thrust accumulates into a velocity that has to
              be braked off, while the nose snaps to whatever you aim with.
   NEWTONIAN  flies the hull itself -- thrust in ship-local axes and a turn rate
              that has to be cancelled the way any other momentum does.

   Under a pinned camera the two lighter models steer at a rate rather than
   snapping the nose to an aim device, and thrust in ship-local axes, since
   screen axes turn with the view there. */
typedef enum {
    FLIGHT_SIMPLE,
    FLIGHT_HYBRID,
    FLIGHT_NEWTONIAN,
    FLIGHT_MODEL_COUNT
} FlightModel;

FlightModel flight_model(void);
void        flight_set_model(FlightModel model);
void        flight_next_model(void);
const char* flight_model_name(void);

int flight_is_newtonian(void);
int flight_is_simple(void);

#endif // FLIGHT_H
