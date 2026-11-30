package core

import "testing"

func TestPatchActionsRefuseActiveCapture(t *testing.T) {
	h := &hub{}
	h.wantCapture.Store(true)
	for _, action := range []string{"route4.patch", "route4.unpatch", "route3.unpatch"} {
		if ok, message := h.runListenerAction(action); ok || message == "" {
			t.Fatalf("%s accepted during capture: ok=%v message=%q", action, ok, message)
		}
	}
}
