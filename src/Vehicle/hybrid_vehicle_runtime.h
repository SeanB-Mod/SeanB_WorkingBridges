/* Hybrid vehicle routing. Native calls must retain their original lock boundaries.
   Include order preserves shared actor state and callback dependencies. */
#include "Routing/state.h"
#include "Routing/requests.h"
#include "Routing/traffic.h"
#include "Routing/ground.h"
#include "Routing/deck.h"
#include "Routing/session.h"
#include "Routing/progress.h"
#include "Routing/snapshot.h"
#include "Routing/prepare.h"
#include "Routing/reporting.h"
#include "Routing/bindings.h"
