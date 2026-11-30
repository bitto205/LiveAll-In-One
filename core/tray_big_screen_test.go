//go:build windows

package core

import (
	"testing"
	"unsafe"

	"golang.org/x/sys/windows"
)

func TestBigScreenTrayUsesSavedNameAndOwnership(t *testing.T) {
	root := t.TempDir()
	store := NewConfigStore(root)
	status := map[string]int{"danmu": 16, "screen:first": 1}
	cfgMu.Lock()
	previous := cfg
	cfg = TrayConfig{Root: root, OverlayState: func(key string) int { return status[key] }}
	cfgMu.Unlock()
	t.Cleanup(func() {
		cfgMu.Lock()
		cfg = previous
		cfgMu.Unlock()
	})
	configure := func(secondName string) {
		t.Helper()
		layer := []any{map[string]any{"tool": "danmu"}}
		err := store.Set("overlay_big_screens", []any{
			map[string]any{"id": "first", "name": "大屏1", "layers": layer},
			map[string]any{"id": "second", "name": secondName, "layers": layer},
		})
		if err != nil {
			t.Fatal(err)
		}
	}
	const byPosition = 0x0400
	getSubMenu := user32.NewProc("GetSubMenu")
	getMenuState := user32.NewProc("GetMenuState")
	getMenuString := user32.NewProc("GetMenuStringW")
	assertMenu := func(secondName string, blocked bool) {
		t.Helper()
		menu, _, _ := procCreatePopup.Call()
		if menu == 0 {
			t.Fatal("CreatePopupMenu failed")
		}
		defer procDestroyMenu.Call(menu)
		commands := appendBigScreenMenus(menu)
		if commands[2000] != "screen:first" || commands[2001] != "screen:second" {
			t.Fatalf("wrong tray targets: %v", commands)
		}
		var name [64]uint16
		getMenuString.Call(menu, 1, uintptr(unsafe.Pointer(&name[0])), uintptr(len(name)), byPosition)
		if got := windows.UTF16ToString(name[:]); got != secondName {
			t.Fatalf("tray name is %q, want %q", got, secondName)
		}
		for position, wantDisabled := range []bool{false, blocked} {
			sub, _, _ := getSubMenu.Call(menu, uintptr(position))
			item, _, _ := getMenuState.Call(sub, 0, byPosition)
			if item == uintptr(0xffffffff) || (item&mfGray != 0) != wantDisabled {
				t.Fatalf("unexpected menu flags %#x for screen %d", item, position)
			}
		}
	}
	configure("大屏2")
	assertMenu("大屏2", true)
	configure("直播布局")
	delete(status, "danmu")
	delete(status, "screen:first")
	assertMenu("直播布局", false)
}
