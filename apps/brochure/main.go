// brochure — markdown reader/display for the Facade doc tree.
//
// One window: a ComboBox of docs, a Markdown pane. The human picks;
// the app only moves text. It never takes a seat and never drives
// anyone else's UI. Designed to be the companion app in the network
// beat: app on broker A, window via broker B (QUIC + PSK).
//
// Layers:
//   catalog  — pure: scan a doc root → []Doc
//   load     — pure: Doc → (title, body)
//   wire     — bind connect / vars / pick signal
//
// Script of record for the tour: apps/demonstrator/script.md.

package main

import (
	"bufio"
	"flag"
	"fmt"
	"os"
	"path/filepath"
	"sort"
	"strconv"
	"strings"

	facade "github.com/facade/bindings/go"
)

// Doc is one entry in the catalog. Key is the ComboBox token (no commas).
type Doc struct {
	Key   string
	Title string
	Path  string
}

// ── catalog (pure) ─────────────────────────────────────────────────

// scanDocs lists *.md under root (non-recursive) plus landing.md first.
// Keys are basenames; landing.md wins the "landing" key so it sorts first
// in the combo only because we prepend it — we do not sort landing away.
func scanDocs(root, landing string) []Doc {
	var out []Doc
	if landing != "" {
		if d, ok := docFromFile(landing, "landing"); ok {
			out = append(out, d)
		}
	}
	entries, err := os.ReadDir(root)
	if err != nil {
		return out
	}
	var names []string
	for _, e := range entries {
		if e.IsDir() {
			continue
		}
		name := e.Name()
		if !strings.HasSuffix(name, ".md") {
			continue
		}
		if landing != "" && filepath.Join(root, name) == landing {
			continue
		}
		names = append(names, name)
	}
	sort.Strings(names)
	for _, name := range names {
		path := filepath.Join(root, name)
		key := strings.TrimSuffix(name, ".md")
		if d, ok := docFromFile(path, key); ok {
			out = append(out, d)
		}
	}
	return out
}

func docFromFile(path, key string) (Doc, bool) {
	if key == "" || strings.Contains(key, ",") {
		key = strings.ReplaceAll(filepath.Base(path), ",", "_")
	}
	fallback := strings.TrimSuffix(filepath.Base(path), ".md")
	src, err := os.ReadFile(path)
	if err != nil {
		return Doc{}, false
	}
	return Doc{Key: key, Title: titleFromMarkdown(string(src), fallback), Path: path}, true
}

// loadDoc reads the file and extracts a display title.
func loadDoc(d Doc) (title, body string, err error) {
	src, err := os.ReadFile(d.Path)
	if err != nil {
		return d.Title, fmt.Sprintf("*Could not read %s: %v*", d.Path, err), nil
	}
	text := string(src)
	return titleFromMarkdown(text, d.Title), text, nil
}

// titleFromMarkdown prefers the first ATX heading; else the fallback.
func titleFromMarkdown(src, fallback string) string {
	sc := bufio.NewScanner(strings.NewReader(src))
	sc.Buffer(make([]byte, 1024*1024), 1024*1024)
	for sc.Scan() {
		line := strings.TrimSpace(sc.Text())
		if strings.HasPrefix(line, "# ") {
			return strings.TrimSpace(strings.TrimPrefix(line, "# "))
		}
	}
	return fallback
}

// comboOptions joins keys for the ComboBox options var (comma-separated).
func comboOptions(docs []Doc) string {
	keys := make([]string, len(docs))
	for i, d := range docs {
		keys[i] = d.Key
	}
	return strings.Join(keys, ",")
}

// indexOfKey maps a pick signal (index as decimal string, or a key) to i.
func indexOfKey(docs []Doc, pick string) int {
	pick = strings.TrimSpace(pick)
	if pick == "" {
		return 0
	}
	if n, err := strconv.Atoi(pick); err == nil {
		if n >= 0 && n < len(docs) {
			return n
		}
		return 0
	}
	for i, d := range docs {
		if d.Key == pick {
			return i
		}
	}
	return 0
}

// ── wire ───────────────────────────────────────────────────────────

func main() {
	// Hand-rolled usage (not Go's default): double-dash flags like the
	// C tools, defaults spelled out, one runnable example. --help/-h
	// print this and exit 0 (flag.ErrHelp).
	flag.Usage = func() {
		fmt.Fprintf(os.Stderr, `brochure — markdown doc display for the Facade doc tree

Usage: brochure [options]

Options:
  --uri <uri>         bind URI (default: $FACADE_BROKER_URI or $FACADE_BIND_URI)
  --docs <dir>        doc tree root (default: facade/doc or $FACADE_DOC_DIR)
  --landing <file>    compelling preloaded doc (default: landing.md beside the binary)
  --blueprint <file>  blueprint file (default: brochure.face beside the binary)

Example:
  FACADE_BROKER_URI=unix://$FACADE_HOME/sock/facaded.sock \
    brochure --docs facade/doc --landing facade/doc/vision.md
`)
	}
	var (
		uri      = flag.String("uri", "", "bind URI (default: $FACADE_BROKER_URI)")
		docsRoot = flag.String("docs", "", "doc tree root (default: facade/doc or $FACADE_DOC_DIR)")
		landing  = flag.String("landing", "", "compelling preloaded doc (default: landing.md beside the binary)")
		bpPath   = flag.String("blueprint", "", "blueprint file (default: brochure.face beside the binary)")
	)
	flag.Parse()

	bindURI := *uri
	if bindURI == "" {
		bindURI = os.Getenv("FACADE_BROKER_URI")
	}
	if bindURI == "" {
		bindURI = os.Getenv("FACADE_BIND_URI")
	}
	if bindURI == "" {
		fmt.Fprintln(os.Stderr, "brochure: set FACADE_BROKER_URI or pass --uri unix://…/sock/facaded.sock")
		os.Exit(2)
	}

	exe, _ := os.Executable()
	exeDir := filepath.Dir(exe)
	// Prefer the in-tree location when running from apps/brochure/.
	selfDir, _ := os.Getwd()

	root := *docsRoot
	if root == "" {
		root = os.Getenv("FACADE_DOC_DIR")
	}
	if root == "" {
		for _, cand := range []string{
			filepath.Join(exeDir, "..", "..", "facade", "doc"),
			filepath.Join(selfDir, "..", "..", "facade", "doc"),
			filepath.Join(exeDir, "doc"),
		} {
			if st, err := os.Stat(cand); err == nil && st.IsDir() {
				root = cand
				break
			}
		}
	}
	if root == "" {
		fmt.Fprintln(os.Stderr, "brochure: cannot find facade/doc — pass --docs")
		os.Exit(2)
	}
	if abs, err := filepath.Abs(root); err == nil {
		root = abs
	}

	land := *landing
	if land == "" {
		for _, cand := range []string{
			filepath.Join(exeDir, "landing.md"),
			filepath.Join(selfDir, "landing.md"),
			filepath.Join(root, "after_the_tour.md"),
		} {
			if st, err := os.Stat(cand); err == nil && !st.IsDir() {
				land = cand
				break
			}
		}
	}

	bpFile := *bpPath
	if bpFile == "" {
		for _, cand := range []string{
			filepath.Join(exeDir, "brochure.face"),
			filepath.Join(selfDir, "brochure.face"),
		} {
			if st, err := os.Stat(cand); err == nil && !st.IsDir() {
				bpFile = cand
				break
			}
		}
	}
	if bpFile == "" {
		fmt.Fprintln(os.Stderr, "brochure: cannot find brochure.face — pass --blueprint")
		os.Exit(2)
	}

	// FilePicker opens in the current dir — make that the doc tree.
	if err := os.Chdir(root); err != nil {
		fmt.Fprintf(os.Stderr, "brochure: chdir %s: %v\n", root, err)
		os.Exit(2)
	}

	docs := scanDocs(root, land)
	if len(docs) == 0 {
		fmt.Fprintf(os.Stderr, "brochure: no *.md under %s\n", root)
		os.Exit(2)
	}

	bp, err := os.ReadFile(bpFile)
	if err != nil {
		fmt.Fprintf(os.Stderr, "brochure: blueprint: %v\n", err)
		os.Exit(1)
	}

	b, err := facade.Connect(bindURI)
	if err != nil {
		fmt.Fprintf(os.Stderr, "brochure: connect: %v\n", err)
		os.Exit(1)
	}
	defer b.Close()

	if err := b.Hello("brochure", false); err != nil {
		fmt.Fprintf(os.Stderr, "brochure: hello: %v\n", err)
		os.Exit(1)
	}
	if err := b.Register(string(bp)); err != nil {
		fmt.Fprintf(os.Stderr, "brochure: register: %v\n", err)
		os.Exit(1)
	}

	// Wait for a surface so the first vars land on a live binding.
	for i := 0; i < 50 && b.SurfaceID() == 0; i++ {
		_, _ = b.Poll(50)
	}

	// Last painted state — re-published on every surface-ready (face swap).
	var curTitle, curBody, curPick string
	show := func(title, body, pick string) {
		curTitle, curBody, curPick = title, body, pick
		_ = b.SendVarString("title", title)
		_ = b.SendVarString("body", body)
		_ = b.SendVarString("pick", pick)
	}

	push := func(i int) {
		if i < 0 || i >= len(docs) {
			i = 0
		}
		title, body, _ := loadDoc(docs[i])
		show(title, body, strconv.Itoa(i))
		fmt.Printf("brochure: open %s — %s\n", docs[i].Key, title)
	}

	_ = b.SendVarString("docs", comboOptions(docs))
	push(0)

	b.OnSurfaceReady(func(surfaceID uint16, reason uint8) {
		_ = b.SendVarString("docs", comboOptions(docs))
		_ = b.SendVarString("title", curTitle)
		_ = b.SendVarString("body", curBody)
		_ = b.SendVarString("pick", curPick)
	})

	b.OnSignal("pick", func(surfaceID uint16, name string, val any) {
		s := ""
		switch v := val.(type) {
		case string:
			s = v
		case int32:
			s = strconv.Itoa(int(v))
		case int:
			s = strconv.Itoa(v)
		default:
			s = fmt.Sprintf("%v", val)
		}
		push(indexOfKey(docs, s))
	})

	// FilePicker: human opens any .md (outside the catalog).
	b.OnSignal("open", func(surfaceID uint16, name string, val any) {
		path, _ := val.(string)
		if path == "" {
			return
		}
		d := Doc{Key: filepath.Base(path), Title: filepath.Base(path), Path: path}
		title, body, _ := loadDoc(d)
		show(title, body, curPick)
		fmt.Printf("brochure: open %s — %s\n", path, title)
	})

	// File▸Quit (menu) and last-window / disconnect all end the run loop.
	// Set a flag here — tearing down the bind from inside a Poll callback
	// re-enters the C library.
	running := true
	b.OnSignal("quit", func(surfaceID uint16, name string, val any) {
		fmt.Println("brochure: quit")
		running = false
	})

	// Last window closed → app exits (same rule as hello).
	b.OnSurfaceClosed(func(surfaceID uint16, reason uint8, remaining uint32, text string) {
		fmt.Printf("brochure: surface %d closed reason=%d remaining=%d\n",
			surfaceID, reason, remaining)
		if remaining == 0 {
			running = false
		}
	})
	b.OnDisconnected(func() {
		fmt.Println("brochure: disconnected")
		running = false
	})

	fmt.Printf("brochure: %d docs from %s\n", len(docs), root)
	fmt.Printf("brochure: bound to %s  surface=%d\n", bindURI, b.SurfaceID())

	for running {
		if _, err := b.Poll(200); err != nil {
			fmt.Fprintf(os.Stderr, "brochure: poll: %v\n", err)
			break
		}
		_, _ = b.Drain()
	}
}
