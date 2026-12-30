// Identity of the public shell build. tools/recomp.py writes the real one next to the game code.
#include "port_engine.h"
const port_identity *port_engine_identity()
{
    static const port_identity identity{false, "", "", "", "", 0u};
    return &identity;
}
