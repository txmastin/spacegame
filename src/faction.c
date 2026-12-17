#include "faction.h"

const char* faction_name(Faction faction) {
    switch (faction) {
        case FACTION_MERCENARY_GUILD:  return "Mercenary Guild";
        case FACTION_PSIONIC_ORDER:    return "Psionic Order";
        case FACTION_BLACK_MARKET:     return "Black Market";
        case FACTION_HELION:           return "Helion Technologies";
        case FACTION_PORT_DEVELOPMENT: return "Port Development";
        case FACTION_PORT_AUTHORITY:   return "Port Authority";
        case FACTION_PIRATES:          return "Pirates";
        case FACTION_GOVERNOR:         return "The Governor";
        default:                       return "Nobody";
    }
}

const char* faction_the(Faction faction) {
    switch (faction) {
        case FACTION_MERCENARY_GUILD:  return "the Mercenary Guild";
        case FACTION_PSIONIC_ORDER:    return "the Psionic Order";
        case FACTION_BLACK_MARKET:     return "the black market";
        case FACTION_HELION:           return "Helion Technologies";
        case FACTION_PORT_DEVELOPMENT: return "Port Development";
        case FACTION_PORT_AUTHORITY:   return "the Port Authority";
        case FACTION_PIRATES:          return "the pirates";
        case FACTION_GOVERNOR:         return "the Governor";
        default:                       return "nobody";
    }
}
