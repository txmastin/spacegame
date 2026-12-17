#ifndef FACTION_H
#define FACTION_H

/* The powers in the world. Names are placeholders, as in the design doc.
   (MissionFaction in mission.h is the narrower list of contract desks.) */
typedef enum {
    FACTION_NONE = -1,
    FACTION_MERCENARY_GUILD,
    FACTION_PSIONIC_ORDER,
    FACTION_BLACK_MARKET,
    FACTION_HELION,             // Helion Technologies
    FACTION_PORT_DEVELOPMENT,
    FACTION_PORT_AUTHORITY,
    FACTION_PIRATES,
    FACTION_GOVERNOR,
    FACTION_COUNT
} Faction;

const char* faction_name(Faction faction);

// The name as it reads mid-sentence: "the Psionic Order", "Helion Technologies",
// "the pirates".
const char* faction_the(Faction faction);

#endif // FACTION_H
