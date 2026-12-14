package facade_test

import (
	"os"
	"path/filepath"
	"testing"

	facade "github.com/facade/bindings/go"
)

func TestConnectFail(t *testing.T) {
	_, err := facade.Connect("unix:///nonexistent.sock")
	if err == nil {
		t.Fatal("expected connect to fail")
	}
}

func TestConnectErrorString(t *testing.T) {
	_, err := facade.Connect("unix:///nonexistent.sock")
	if err == nil {
		t.Fatal("expected error")
	}
	if err.Error() == "" {
		t.Fatal("expected non-empty error string")
	}
}

func TestTagConstants(t *testing.T) {
	if facade.TagString != 1 {
		t.Errorf("TagString = %d, want 1", facade.TagString)
	}
	if facade.TagInt != 2 {
		t.Errorf("TagInt = %d, want 2", facade.TagInt)
	}
	if facade.TagFloat != 3 {
		t.Errorf("TagFloat = %d, want 3", facade.TagFloat)
	}
	if facade.TagBool != 4 {
		t.Errorf("TagBool = %d, want 4", facade.TagBool)
	}
}

func TestSendVarAndSignal(t *testing.T) {
	facadeHome := os.Getenv("FACADE_HOME")
	if facadeHome == "" {
		home, _ := os.UserHomeDir()
		facadeHome = filepath.Join(home, "dev", "Facade", "tmp", ".facade")
	}
	bindSock := filepath.Join(facadeHome, "sock", "facaded.sock")

	if _, err := os.Stat(bindSock); os.IsNotExist(err) {
		t.Skipf("facaded not running (socket %s not found)", bindSock)
	}

	uri := "unix://" + bindSock

	b, err := facade.Connect(uri)
	if err != nil {
		t.Skipf("facaded not running: %v", err)
	}
	defer b.Close()

	if err := b.Hello("go-send-test", false); err != nil {
		t.Fatalf("hello: %v", err)
	}

	bp, err := os.ReadFile("test.facade")
	if err != nil {
		t.Fatalf("read blueprint: %v", err)
	}
	if err := b.Register(string(bp)); err != nil {
		t.Fatalf("register: %v", err)
	}

	ackCh := make(chan bool, 1)
	b.OnAck(func(ok bool, msg string) {
		ackCh <- ok
	})

	var receivedSignals []string
	var receivedVars []string
	b.OnSignal("clicked", func(surfaceID uint16, name string, val any) {
		receivedSignals = append(receivedSignals, name)
	})
	b.OnSignal("typed", func(surfaceID uint16, name string, val any) {
		receivedSignals = append(receivedSignals, name)
	})
	b.OnVar("label_text", func(surfaceID uint16, name string, val any) {
		receivedVars = append(receivedVars, name)
	})
	b.OnVarAll(func(surfaceID uint16, name string, val any) {
		receivedVars = append(receivedVars, name)
	})

	gotSurface := false
	for i := 0; i < 50; i++ {
		b.Poll(200)
		if b.SurfaceID() != 0 {
			gotSurface = true
			break
		}
	}
	if !gotSurface {
		t.Fatal("OK_SURFACE not received")
	}

	if err := b.SendVarString("label_text", "from go"); err != nil {
		t.Fatalf("send_var_string: %v", err)
	}

	if err := b.SendSignalString("clicked", "test-click"); err != nil {
		t.Fatalf("send_signal_string: %v", err)
	}

	if err := b.SendVarInt("counter", 42); err != nil {
		t.Fatalf("send_var_int: %v", err)
	}

	if err := b.SendVarFloat("ratio", 3.14); err != nil {
		t.Fatalf("send_var_float: %v", err)
	}

	if err := b.SendVarBool("enabled", true); err != nil {
		t.Fatalf("send_var_bool: %v", err)
	}

	if err := b.SendSignalNone("ping"); err != nil {
		t.Fatalf("send_signal_none: %v", err)
	}

	b.Poll(500)

	t.Logf("surface_id=%d signals=%v", b.SurfaceID(), receivedSignals)
}
