package main

import (
	"fmt"
	"os"
	"os/signal"
	"syscall"

	facade "github.com/facade/bindings/go"
)

func main() {
	uri := "unix:///home/facade/.facade/sock/facaded.sock"
	bp := `App[]
  Window[ title("Example") ]
    Box[ orientation("vertical") ]
      Label[ text("Hello from Go!") ]
      Button[ text("Click me") signal("click") ]`

	if len(os.Args) > 1 {
		uri = os.Args[1]
	}
	if len(os.Args) > 2 {
		bp = os.Args[2]
	}

	sigs := make(chan os.Signal, 1)
	signal.Notify(sigs, syscall.SIGINT, syscall.SIGTERM)

	b, err := facade.Connect(uri)
	if err != nil {
		fmt.Fprintf(os.Stderr, "connect: %v\n", err)
		os.Exit(1)
	}
	defer b.Close()

	if err := b.Hello("example-go", false); err != nil {
		fmt.Fprintf(os.Stderr, "hello: %v\n", err)
		os.Exit(1)
	}

	if err := b.Register(bp); err != nil {
		fmt.Fprintf(os.Stderr, "register: %v\n", err)
		os.Exit(1)
	}

	b.OnSignal("click", func(surfaceID uint16, name string, val any) {
		fmt.Printf("signal s%d: %s\n", surfaceID, name)
	})

	b.OnVarAll(func(surfaceID uint16, name string, val any) {
		fmt.Printf("var s%d: %s = %v\n", surfaceID, name, val)
	})

	b.OnFaceCrashed(func() {
		fmt.Println("face crashed!")
		os.Exit(1)
	})

	fmt.Println("connected, waiting for events...")

	go func() {
		<-sigs
		b.SendShutdown()
	}()

	for {
		b.Poll(100)
		b.Drain()
	}
}
