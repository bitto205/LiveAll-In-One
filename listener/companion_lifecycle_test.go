package listener

import (
	"encoding/json"
	"os"
	"path/filepath"
	"testing"

	"golang.org/x/sys/windows"
)

func TestCompanionPathBoundary(t *testing.T) {
	root := `D:\Companion`
	for _, image := range []string{`D:\Companion\Live.exe`, `D:\Companion\1.2\renderer.exe`} {
		if !pathInsideCompanion(root, image) {
			t.Fatalf("missed process %q", image)
		}
	}
	for _, image := range []string{`D:\Companion-old\Live.exe`, `D:\Other\Live.exe`, `E:\Companion\Live.exe`} {
		if pathInsideCompanion(root, image) {
			t.Fatalf("matched unrelated process %q", image)
		}
	}
}

func TestRunningCompanionPreventsPatchAndUnpatch(t *testing.T) {
	image, err := os.Executable()
	if err != nil {
		t.Fatal(err)
	}
	if err := requireCompanionStopped(filepath.Dir(image)); err == nil {
		t.Fatal("test process inside installation must prevent patching")
	}
	if err := requireCompanionStopped(t.TempDir()); err != nil {
		t.Fatalf("empty installation refused: %v", err)
	}
	root := t.TempDir()
	config, _ := json.Marshal(map[string]any{companionKey: filepath.Dir(image)})
	if err := os.WriteFile(filepath.Join(root, "config.json"), config, 0600); err != nil {
		t.Fatal(err)
	}
	if ok, _ := PatchCompanion(root); ok {
		t.Fatal("patch accepted running companion")
	}
	if ok, _ := UnpatchCompanion(root); ok {
		t.Fatal("unpatch accepted running companion")
	}
}

func TestCompleteCompanionFileReplacement(t *testing.T) {
	dir := t.TempDir()
	path := filepath.Join(dir, "index.js")
	if err := os.WriteFile(path, []byte("original"), 0600); err != nil {
		t.Fatal(err)
	}
	if err := replaceCompanionFile(path, []byte("replacement")); err != nil {
		t.Fatal(err)
	}
	data, err := os.ReadFile(path)
	if err != nil || string(data) != "replacement" {
		t.Fatalf("replacement=%q err=%v", data, err)
	}
	entries, _ := os.ReadDir(dir)
	if len(entries) != 1 {
		t.Fatal("temporary update file leaked")
	}
}

func TestLockedCompanionFilePreservesOriginal(t *testing.T) {
	dir := t.TempDir()
	path := filepath.Join(dir, "index.js")
	if err := os.WriteFile(path, []byte("original"), 0600); err != nil {
		t.Fatal(err)
	}
	name, err := windows.UTF16PtrFromString(path)
	if err != nil {
		t.Fatal(err)
	}
	handle, err := windows.CreateFile(name, windows.GENERIC_READ, windows.FILE_SHARE_READ,
		nil, windows.OPEN_EXISTING, windows.FILE_ATTRIBUTE_NORMAL, 0)
	if err != nil {
		t.Fatal(err)
	}
	defer windows.CloseHandle(handle)
	if err := replaceCompanionFile(path, []byte("replacement")); err == nil {
		t.Fatal("expected locked destination to reject replacement")
	}
	data, err := os.ReadFile(path)
	if err != nil || string(data) != "original" {
		t.Fatalf("locked file changed: %q err=%v", data, err)
	}
	entries, _ := os.ReadDir(dir)
	if len(entries) != 1 {
		t.Fatal("failed replacement leaked temporary file")
	}
}
