#include "devices/canon_trigger/state.h"

namespace canon_trigger {

void resetTransientState(CanonTriggerState& state) {
  state.triggerPending = false;
  state.lastTriggerSucceeded = false;
  state.lastTriggerFailed = false;
  state.claimedPeerVisible = false;
}

void markTriggerQueued(CanonTriggerState& state) {
  state.triggerPending = true;
  state.lastTriggerSucceeded = false;
  state.lastTriggerFailed = false;
}

void markTriggerComplete(CanonTriggerState& state, bool succeeded) {
  state.triggerPending = false;
  state.lastTriggerSucceeded = succeeded;
  state.lastTriggerFailed = !succeeded;
  if (succeeded) {
    ++state.triggerCount;
  }
}

}  // namespace canon_trigger
