#include "flight.h"

/* The model the game boots into. */
static FlightModel model = FLIGHT_NEWTONIAN;

FlightModel flight_model(void) { return model; }

void flight_set_model(FlightModel m) { model = m; }

void flight_next_model(void) {
    model = (FlightModel)((model + 1) % FLIGHT_MODEL_COUNT);
}

const char* flight_model_name(void) {
    switch (model) {
        case FLIGHT_SIMPLE:    return "Simple";
        case FLIGHT_HYBRID:    return "Hybrid";
        case FLIGHT_NEWTONIAN: return "Newtonian";
        default:               return "Unknown";
    }
}

int flight_is_newtonian(void) { return model == FLIGHT_NEWTONIAN; }
int flight_is_simple(void)    { return model == FLIGHT_SIMPLE; }
