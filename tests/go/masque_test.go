package masque_test

import (
	"testing"

	masque "github.com/masque/bindings/go"
)

func TestConnectFail(t *testing.T) {
	_, err := masque.Connect("unix:///nonexistent.sock")
	if err == nil {
		t.Fatal("expected connect to fail")
	}
}

func TestConnectErrorString(t *testing.T) {
	_, err := masque.Connect("unix:///nonexistent.sock")
	if err == nil {
		t.Fatal("expected error")
	}
	if err.Error() == "" {
		t.Fatal("expected non-empty error string")
	}
}

func TestTagConstants(t *testing.T) {
	if masque.TagString != 1 {
		t.Errorf("TagString = %d, want 1", masque.TagString)
	}
	if masque.TagInt != 2 {
		t.Errorf("TagInt = %d, want 2", masque.TagInt)
	}
	if masque.TagFloat != 3 {
		t.Errorf("TagFloat = %d, want 3", masque.TagFloat)
	}
	if masque.TagBool != 4 {
		t.Errorf("TagBool = %d, want 4", masque.TagBool)
	}
}
