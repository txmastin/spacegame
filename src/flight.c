#include "flight.h"
#include "ship.h"

/* The flight model is the flight computer: fitted and on, Assisted; off, or
   with none fitted, Newtonian. Every hull leaves the yard with one, on. */

FlightModel flight_model(void) {
    return ship_flight_computer_on() ? FLIGHT_ASSISTED : FLIGHT_NEWTONIAN;
}

void flight_set_model(FlightModel m) {
    if ((m == FLIGHT_ASSISTED) != (flight_model() == FLIGHT_ASSISTED)) ship_toggle_flight_computer();
}

void flight_next_model(void) { ship_toggle_flight_computer(); }

const char* flight_model_name(void) {
    if (!ship_has_flight_computer()) return "None fitted";
    return ship_flight_computer_on() ? "On" : "Off";
}

int flight_is_newtonian(void) { return flight_model() == FLIGHT_NEWTONIAN; }
